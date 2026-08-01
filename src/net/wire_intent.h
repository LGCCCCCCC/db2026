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
// 目的：把"并发写同一热点行"从"SI 写写冲突 → abort"改为"排队等待 → 都提交"，
// 对齐参考实现（rmdb-guan-final_base）的 acquire_write_intents / intent_shards_。
//
// 语义：
//   - 每个逻辑写热点由 key = hash(表名, WHERE等值参数值) 标识（行级粒度）。
//   - 一个 key 同一时刻只能被一个事务持有；后到者【阻塞等待】直到持有者提交/中止。
//   - 事务在【开启它的那个 batch】开始执行前，一次性按全局序获取本 batch 全部意向，
//     然后才 BEGIN 取 SI 快照 —— 保证其快照晚于任何前驱持有者的提交，从而不冲突。
//   - 意向随事务保持（跨多个 EXEC_BATCH），在事务 commit/abort 后释放。
//
// 死锁规避：
//   - 获取意向【不持有 g_execute_mutex】，因此不会与全局执行锁形成环。
//   - 同一 batch 内多个 key 按 (shard, key) 全局序获取，避免意向之间成环。
//   - wait 使用带超时的 wait_for，超时兜底放行（极端情况下退化为可能 abort，
//     但不永久挂起）。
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

    // 按全局序【No-Wait】获取一组意向 key，归属 owner_id。
    // 全部到手返回 true；任一 key 已被其它 owner 持有则【立即释放已占的、返回 false】，
    // 绝不阻塞。对齐参考实现 LockManager::try_acquire_write_intents 的语义：
    // 抢不到即让调用方 abort 重试，而不是傻等——这是消除云端 warmup 超时/卡顿的关键。
    // keys 允许重复/乱序，内部会排序去重（按 shard 序，避免与并发获取形成环）。
    bool acquire(const std::vector<intent_key_t> &keys, uint64_t owner_id) {
        if (keys.empty()) return true;
        std::vector<intent_key_t> ordered = keys;
        std::sort(ordered.begin(), ordered.end(), [](intent_key_t a, intent_key_t b) {
            size_t sa = shard_of(a), sb = shard_of(b);
            return sa == sb ? a < b : sa < sb;
        });
        ordered.erase(std::unique(ordered.begin(), ordered.end()), ordered.end());

        std::vector<intent_key_t> acquired;
        acquired.reserve(ordered.size());
        for (intent_key_t key : ordered) {
            Shard &sh = shards_[shard_of(key)];
            std::unique_lock<std::mutex> guard(sh.latch);
            auto it = sh.owners.find(key);
            if (it != sh.owners.end() && it->second != owner_id) {
                // 冲突：立刻回滚已占有的 key，返回失败（No-Wait）
                guard.unlock();
                for (intent_key_t k : acquired) {
                    Shard &s2 = shards_[shard_of(k)];
                    std::unique_lock<std::mutex> g2(s2.latch);
                    auto it2 = s2.owners.find(k);
                    if (it2 != s2.owners.end() && it2->second == owner_id) {
                        s2.owners.erase(it2);
                        g2.unlock();
                        s2.cv.notify_all();
                    }
                }
                return false;
            }
            sh.owners[key] = owner_id;
            acquired.push_back(key);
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
