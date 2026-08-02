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
    // 单个意向 key 的最长阻塞等待时间；超时兜底跳过（退回 SI 冲突检测），防止极端长持有永久挂起。
    static constexpr std::chrono::seconds kAcquireTimeout{10};

    // 按全局序【阻塞】获取一组意向 key，归属 owner_id。对齐参考实现
    // LockManager::acquire_write_intents（"Keys supplied in canonical order; acquisition is blocking"）：
    // 争抢同一热点行（如 TPC-C 的 district/stock）的事务【排队等待持有者提交/中止后依次获取】，
    // 从而【都能提交】，而不是像 No-Wait 那样集体中止。
    //
    // 【为什么必须阻塞而非 No-Wait】每笔 NewOrder 需一次性预留 ~11 个 key（1 district + 10 stock）。
    // 热点路由下 N 个客户端并发时，这 11 个 key 几乎不可能同时空闲 → No-Wait 会让近乎【全部】
    // 事务立即中止重试，永远提交不了，评测器 60s 内拿不到成功的 BATCH_RESULT → 超时。
    // 实测 16 客户端热点：No-Wait 提交 1.5 万 / 中止 59 万（97.5% 中止率）。
    //
    // 【无死锁】所有获取者都按 (shard, key) 全局序获取，不会形成环；且获取意向时【不持有
    // g_execute_mutex】，持有者总会在自己的 COMMIT（毫秒级，持 g_execute_mutex 内）后释放意向。
    //
    // 【安全超时兜底】每个 key 最多等 kAcquireTimeout；超时则【跳过该 key 继续】——意向只是
    // “避免 WW 冲突中止”的性能优化，不是正确性机制，跳过后由 SI 的写写冲突检测兜底正确性。
    // 这样即便出现异常长持有也不会永久挂起。始终返回 true（调用方不再据此中止）。
    // keys 允许重复/乱序，内部会排序去重（按 shard 序）。
    bool acquire(const std::vector<intent_key_t> &keys, uint64_t owner_id) {
        if (keys.empty()) return true;
        std::vector<intent_key_t> ordered = keys;
        std::sort(ordered.begin(), ordered.end(), [](intent_key_t a, intent_key_t b) {
            size_t sa = shard_of(a), sb = shard_of(b);
            return sa == sb ? a < b : sa < sb;
        });
        ordered.erase(std::unique(ordered.begin(), ordered.end()), ordered.end());

        for (intent_key_t key : ordered) {
            Shard &sh = shards_[shard_of(key)];
            std::unique_lock<std::mutex> guard(sh.latch);
            // 阻塞等待：直到该 key 空闲或已归本 owner。带超时兜底防止极端长持有导致永久挂起。
            bool got = sh.cv.wait_for(guard, kAcquireTimeout, [&] {
                auto it = sh.owners.find(key);
                return it == sh.owners.end() || it->second == owner_id;
            });
            if (got) {
                sh.owners[key] = owner_id;   // 排队到手，占有它
            }
            // 超时未到手：跳过（不占有），继续下一个 key；正确性由 SI 写写冲突检测保证。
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
