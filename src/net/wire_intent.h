/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#pragma once

// ============================================================================
// 写意向预留（write-intent reservation）—— 路线 A（等待式，对齐 rmdb-a2a07）
//
// 目的：把"并发写同一热点行"从"SI 写写冲突 → abort → 整批重试"的负反馈循环，
// 改为"同 key 的 RMW（读改写）事务在 BEGIN 前串行化"：后到者等待前一事务
// COMMIT/ABORT 释放后再获取，随后 BEGIN 取到包含该前驱提交的新快照，一次成功。
// 对齐参考实现 rmdb-a2a07 的 wire_reserve_batch_snapshot_reads +
// lock_snapshot_read_keys（16384 分片等待式预锁，事务级持锁到 commit/abort）。
//
// 语义：
//   - 每个逻辑写热点由 key = hash(表名, WHERE等值参数值) 标识（行级粒度）。
//   - 一个 key 同一时刻只能被一个事务持有；后到者【等待】至多 timeout_ms，
//     超时仍未获得时由调用方在 BEGIN 前中止本事务（零 SQL 执行代价），
//     tester 重试后成功。
//   - 事务在【开启它的那个 batch】开始执行前，一次性按全局序等待获取本 batch
//     全部意向，然后才 BEGIN 取 SI 快照（快照必晚于所有同 key 前驱的提交）。
//   - 意向随事务保持（跨多个 EXEC_BATCH），在事务 commit/abort 后释放。
//
// 为什么等待而非 No-Wait：
//   - No-Wait 下热点 key 的并发写者大部分立即 TRANSACTION_ABORT，tester 重试整个
//     批；重试要重新 decode + 拼 bound_sql + clone/plan → 服务线程被"注定失败的
//     批"占满（云端 Payment 失败时 CPU 平均 634%），正常批响应被排队饿死 → 60s
//     响应截止超时。
//   - 等待式把同 key RMW 串行化：每个 Payment 在第一个尝试即成功（等前驱 commit
//     后取新快照），零 abort、零重试、零浪费；等待时长 = 前驱事务持锁时长（TPC-C
//     事务毫秒级，32 客户端同 key 队列最坏约几百毫秒），远小于 60s 响应截止。
//
// 无死锁：
//   - 所有获取者按 (shard, key) 全局序获取（排序去重）。若持锁者已持有 key x 又
//     等待 key y，则 x < y；欲持有更大的 y 必须先按序获得更小的 x——因此
//     "某人持有 y 又等待 x(x<y)"不可能发生 → 等待图无环。
//   - 获取意向【不持有 g_execute_mutex】，不会与执行路径形成环。
//   - 超时兜底：任何等待不超过 timeout_ms，超时立即释放已获意向并返回失败，
//     调用方 TRANSACTION_ABORT（tester 重试），不会无限阻塞。
// ============================================================================

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace wire {

using intent_key_t = uint64_t;

class IntentManager {
public:
    static constexpr size_t kShardCount = 64;

    // 按全局序【等待】获取一组意向 key，归属 owner_id，总等待不超过 timeout。
    // 任一 key 被【其他 owner】持有则阻塞等待其释放（同 key RMW 事务在 BEGIN 前
    // 串行化，取快照必晚于前驱提交）；超时则释放本调用已获得的 key 并返回 false，
    // 调用方应在执行任何 operation 前中止本事务（零 SQL 执行代价），tester 重试。
    //
    // 【为什么等待而非 No-Wait】No-Wait 下热点 key 的并发写者大部分立即 abort，
    // 重试整个批（decode + 拼 bound_sql + clone/plan）把服务线程占满（云端 Payment
    // 失败时 CPU 634%），正常批响应被排队饿死 → 60s 响应截止超时；等待式让每个
    // RMW 事务一次成功，零 abort、零重试、零浪费（对齐 rmdb-a2a07 的
    // lock_snapshot_read_keys 等待式预锁）。
    //
    // 【无死锁】所有获取者都按 (shard, key) 全局序获取：持锁者等待的 key 恒大于
    // 其已持的 key，"等待一个已持更小 key 的事务"不可能发生 → 等待图无环；
    // timeout 兜底防止持锁事务异常长跑造成无限阻塞。获取意向时【不持有
    // g_execute_mutex】。
    //
    // keys 允许重复/乱序，内部会排序去重（按 shard 序）。
    bool acquire_wait(const std::vector<intent_key_t> &keys, uint64_t owner_id,
                      std::chrono::milliseconds timeout) {
        if (keys.empty()) return true;
        std::vector<intent_key_t> ordered = keys;
        std::sort(ordered.begin(), ordered.end(), [](intent_key_t a, intent_key_t b) {
            size_t sa = shard_of(a), sb = shard_of(b);
            return sa == sb ? a < b : sa < sb;
        });
        ordered.erase(std::unique(ordered.begin(), ordered.end()), ordered.end());

        const auto deadline = std::chrono::steady_clock::now() + timeout;
        std::vector<intent_key_t> acquired;
        acquired.reserve(ordered.size());
        for (intent_key_t key : ordered) {
            Shard &sh = shards_[shard_of(key)];
            std::unique_lock<std::mutex> guard(sh.latch);
            while (true) {
                auto it = sh.owners.find(key);
                if (it == sh.owners.end() || it->second == owner_id) {
                    sh.owners[key] = owner_id;   // 抢占到手，占有它
                    acquired.push_back(key);
                    break;
                }
                // key 被其他 owner 持有：等待其释放（cv 唤醒后重查谓词）。
                if (std::chrono::steady_clock::now() >= deadline) {
                    guard.unlock();
                    release(acquired, owner_id);
                    return false;
                }
                sh.cv.wait_until(guard, deadline);
            }
        }
        return true;
    }

    // 释放 owner_id 持有的一组意向 key，并唤醒该分片上等待同一 key 的后续事务。
    void release(const std::vector<intent_key_t> &keys, uint64_t owner_id) {
        if (keys.empty()) return;
        std::vector<intent_key_t> ordered = keys;
        std::sort(ordered.begin(), ordered.end());
        ordered.erase(std::unique(ordered.begin(), ordered.end()), ordered.end());
        for (intent_key_t key : ordered) {
            Shard &sh = shards_[shard_of(key)];
            std::unique_lock<std::mutex> guard(sh.latch);
            auto it = sh.owners.find(key);
            if (it != sh.owners.end() && it->second == owner_id) {
                sh.owners.erase(it);
                sh.cv.notify_all();
            }
        }
    }

private:
    struct Shard {
        std::mutex latch;
        std::condition_variable cv;                         // 等待 key 释放的唤醒信号
        std::unordered_map<intent_key_t, uint64_t> owners;  // key -> owner txn_id
    };

    static size_t shard_of(intent_key_t key) {
        // 高位混洗后取模，减少同 shard 碰撞
        return (key ^ (key >> 33)) % kShardCount;
    }

    std::array<Shard, kShardCount> shards_;
};

// FNV-1a 64 位哈希，用于把 (表名 + 参数字面量) 折叠成 intent_key_t。
inline intent_key_t intent_hash_init() { return 1469598103934665603ULL; }
inline intent_key_t intent_hash_bytes(intent_key_t h, const char *data, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        h ^= static_cast<unsigned char>(data[i]);
        h *= 1099511628211ULL;
    }
    return h;
}
inline intent_key_t intent_hash_str(intent_key_t h, const std::string &s) {
    return intent_hash_bytes(h, s.data(), s.size());
}

}  // namespace wire
