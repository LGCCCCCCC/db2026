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
// 写意向预留（write-intent reservation）—— 真 No-Wait（对齐
// rmdb-guan-final_2 的 try_acquire_write_intents：冲突立即抛 DEADLOCK_PREVENTION）
//
// 目的：把"并发写同一热点行"的冲突检测提前到 batch 执行前，使冲突的失败代价降
// 为零 SQL 执行（零 decode、零 parse、零 plan），而不是在 MVCC 写写冲突处执行到
// 一半才 abort。
//
// 语义：
//   - 每个逻辑写热点由 key = hash(表名, WHERE等值参数值) 标识（行级粒度）。
//   - 一个 key 同一时刻只能被一个事务持有；后到者【不等待】（timeout=0，真
//     No-Wait）：key 被其他 owner 持有立即失败，调用方在 BEGIN 前中止本事务
//     （零 SQL 执行代价），tester 立即重试该事务。热点 key 的吞吐收敛到其
//     串行化速率（1 / 单事务临界区），与参考实现一致。
//   - 意向在【包含写操作的每个 batch】执行前按全局序获取，并【随事务持有】到
//     commit/abort 才释放（对齐 rmdb-guan-final_2 的事务级 try_acquire_write_intents：
//     BEGIN 时获取、commit/abort 时释放）；跨 batch 事务（Payment 的 BEGIN 批与
//     COMMIT 批分属两个往返）期间同 key 写者始终被串行化，避免在事务中途被
//     后来者抢占（逐 batch 释放会放大 mark_delete abort 风暴）。
//   - 跨 batch 的写写冲突仍由 MVCC mark_delete 链尾检测兜底（对齐 rmdb-newwww 的
//     纯 MVCC 语义），正确性不依赖意向。
//   - owner 语义：持有者用【连接级 session_owner】（跨 batch 统一归属），同一连接
//     内事务串行、幂等重入；不同连接 = 不同 owner → 冲突判定正常。释放时按同一
//     owner 精确匹配（IntentManager::release 校验 owner，混合 owner 会泄漏 key）。
//
// 为什么 0ms（真 No-Wait）而非 50ms 短等待（第六轮，云端 Payment p50 = 33s 的根因）：
//   - 50ms 死等 × tester 无限重试 = 每次成功累计 ~660 次 × 50ms ≈ 33s 级端到端
//     延迟（与云端 p50 实测吻合）；热点 key 排队被等待预算放大成 convoy。
//   - 0ms 把失败成本压到"一次 RTT + 零 SQL"：热点 key 高并发下与参考实现一致，
//     由 tester 立即重试自然收敛到 key 的串行化速率，不再有等待预算累积。
//   - 持有期由 P0-2 组提交（后台 writer 线程 + 等待窗摊薄 fdatasync）缩短，
//     而非靠后到者的等待预算。
//
// 无死锁：
//   - 所有获取者按 (shard, key) 全局序获取（排序去重）。若持锁者已持有 key x 又
//     等待 key y，则 x < y；欲持有更大的 y 必须先按序获得更小的 x——因此
//     "某人持有 y 又等待 x(x<y)"不可能发生 → 等待图无环。
//   - 获取意向【不持有 g_execute_mutex】，不会与执行路径形成环。
//   - timeout=0 不产生任何阻塞等待，天然无无限阻塞风险。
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

    // 按全局序获取一组意向 key，归属 owner_id，总等待不超过 timeout（真 No-Wait
    // 模式：默认 0ms，key 被其他 owner 持有立即失败）。任一 key 被【其他 owner】
    // 持有则立即失败并释放本调用已获得的 key，调用方应在执行任何 operation 前
    // 中止本事务（零 SQL 执行代价），tester 重试；timeout>0 时最多等待其释放
    // （同 key 写者在本 batch 内串行化），超时同样按失败处理。
    //
    // 【无死锁】所有获取者都按 (shard, key) 全局序获取：持锁者等待的 key 恒大于
    // 其已持的 key，"等待一个已持更小 key 的事务"不可能发生 → 等待图无环；
    // timeout=0 不产生任何阻塞等待，天然无无限阻塞风险。获取意向时【不持有
    // g_execute_mutex】。
    //
    // keys 允许重复/乱序，内部会排序去重（按 shard 序）。
    bool try_acquire(const std::vector<intent_key_t> &keys, uint64_t owner_id,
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
