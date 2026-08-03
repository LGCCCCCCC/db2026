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
// 写意向预留（write-intent reservation）—— 路线 A
//
// 目的：把"并发写同一热点行"的冲突检测前置到事务开始前（BEGIN 取 SI 快照之前），
// 命中即快速中止让 tester 重试，避免在事务中途因 SI 写写冲突才中止浪费执行。
// 对齐参考实现（rmdb-guan-final_2）的 try_acquire_write_intents / intent_shards_。
//
// 语义：
//   - 每个逻辑写热点由 key = hash(表名, WHERE等值参数值) 标识（行级粒度）。
//   - 一个 key 同一时刻只能被一个事务持有；冲突时在预算内有界等待持有者 release，
//     超预算才整体放弃（abort 重试）。
//   - 事务在【每个 batch】开始执行前，按全局序补取本 batch 新增的意向（已持有的跳过），
//     然后才执行本批 operation —— 拿到全部意向的事务其快照晚于任何前驱持有者的提交，
//     从而在写写冲突检测中不冲突。
//   - 意向随事务保持（跨多个 EXEC_BATCH），在事务 commit/abort 后释放。
//
// 为什么"有界等待"而不是 No-Wait / 无限阻塞：
//   - No-Wait 在热点下会把冲突全部转成 abort 重试风暴：探针实测 16 writer 全打同一
//     warehouse 行时 abort:commit ≈ 93:1（126k 次 abort / 30s），重试本身浪费带宽与
//     CPU，磁盘被 abort 刷盘占满，成功事务的 fsync 被拖慢，吞吐进一步恶化。
//   - 无限阻塞排队则危险：多事务互相持有部分 key（如 NewOrder 的 1 district +
//     10 stock）若不在同一全局序上互相等待，会形成 wait-for 环，单请求延迟被拉到
//     秒级，直接导致评测 60s 响应超时。
//   - 因此改为【有界等待】：冲突 key 在预算内排队等持有者 release（release 时
//     notify_all），超预算仍 abort 兜底。既有界的减 abort，又保证任何请求的总等待
//     不超过预算（默认 800ms，远小于 60s 响应超时）。
//
// 死锁规避（有界等待同样成立）：
//   - 获取意向【不持有 g_execute_mutex】，因此不会与全局执行锁形成环。
//   - 同一 batch 内多个 key 按 (shard, key) 全局序获取；等待只针对"当前 key"的
//     shard cv（wait_for 期间不持有任何其他 latch），且等待者已持有的 key 全部
//     按序排在冲突 key 之前 → 所有等待边都指向更大序的 key → 无 wait-for 环。
//   - 冲突回滚（超预算放弃）按升序加锁，先释放当前 shard latch 再回滚，无 ABBA。
// ============================================================================

#include <array>
#include <cstdint>
#include <condition_variable>
#include <mutex>
#include <unordered_map>
#include <vector>
#include <algorithm>
#include <chrono>

namespace wire {

using intent_key_t = uint64_t;

class IntentManager {
public:
    static constexpr size_t kShardCount = 64;

    // 有界等待获取一组意向 key（按 (shard, key) 全局序），归属 owner_id。
    // 任一 key 已被其他 owner 持有 → 在预算 timeout 内排队等待其释放（release 时
    // 由 cv notify_all 唤醒重试），而不是立即 abort；超预算仍未获得 → 释放本批次
    // 已获取的全部 key 并返回 false，调用方据此中止本事务（tester 收到
    // TRANSACTION_ABORT 后重试）。
    //
    // 等待安全性：
    //   - 只等"当前 key"所在 shard 的 cv；wait_for 期间不持有任何其他 latch。
    //   - 等待者已持有的 key 全部按全局序排在冲突 key 之前，因此不存在
    //     wait-for 环（所有等待边都指向更大序的 key）。
    //   - 超预算回滚与主循环同为升序加锁，且先释放当前 shard latch 再回滚 → 无 ABBA。
    bool acquire(const std::vector<intent_key_t> &keys, uint64_t owner_id,
                 std::chrono::microseconds timeout = std::chrono::milliseconds(800)) {
        if (keys.empty()) return true;
        std::vector<intent_key_t> ordered = keys;
        std::sort(ordered.begin(), ordered.end(), [](intent_key_t a, intent_key_t b) {
            size_t sa = shard_of(a), sb = shard_of(b);
            return sa == sb ? a < b : sa < sb;
        });
        ordered.erase(std::unique(ordered.begin(), ordered.end()), ordered.end());

        std::vector<intent_key_t> got;
        got.reserve(ordered.size());
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        for (intent_key_t key : ordered) {
            Shard &sh = shards_[shard_of(key)];
            // 【重要】guard 必须在 wait 循环外只建一次：cv.wait_for 返回时 guard
            // 已重新持有该 shard 的锁，若在循环内每轮新建 unique_lock 对同一把
            // std::mutex 二次 lock，会触发线程自死锁（非递归 mutex）→ 60s 无响应。
            std::unique_lock<std::mutex> guard(sh.latch);
            for (;;) {
                auto it = sh.owners.find(key);
                if (it == sh.owners.end() || it->second == owner_id) {
                    sh.owners.emplace(key, owner_id);
                    got.push_back(key);
                    break;   // guard 出作用域释放本 shard latch，进入下一 key
                }
                // 被其他 owner 持有：有界等待。wait_for 期间自动释放本 shard latch，
                // 等待者之间不会互相卡死；被 release 唤醒或步长超时后重查。
                if (std::chrono::steady_clock::now() >= deadline) {
                    guard.unlock();   // 先释放当前 latch 再回滚，消除 ABBA（同原 No-Wait 修复）
                    for (intent_key_t g : got) {
                        Shard &gs = shards_[shard_of(g)];
                        std::unique_lock<std::mutex> gg(gs.latch);
                        auto gi = gs.owners.find(g);
                        if (gi != gs.owners.end() && gi->second == owner_id) gs.owners.erase(gi);
                    }
                    return false;
                }
                sh.cv.wait_for(guard, std::chrono::microseconds(500));
            }
        }
        return true;
    }

    // 释放 owner_id 持有的一组意向 key。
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
                guard.unlock();
                sh.cv.notify_all();
            }
        }
    }

private:
    struct Shard {
        std::mutex latch;
        std::condition_variable cv;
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
