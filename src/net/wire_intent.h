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
// 目的：把"并发写同一热点行"从"SI 写写冲突 → abort"改为"提前声明 → 冲突方 abort"，
// 对齐参考实现（rmdb-guan-final_2）的 try_acquire_write_intents / intent_shards_。
//
// 语义：
//   - 每个逻辑写热点由 key = hash(表名, WHERE等值参数值) 标识（行级粒度）。
//   - 一个 key 同一时刻只能被一个事务持有；后到者【No-Wait】抢占，冲突立即失败，
//     由调用方在 BEGIN 前中止本事务（零 SQL 执行代价），tester 重试后成功。
//   - 事务在【开启它的那个 batch】开始执行前，一次性按全局序 No-Wait 获取本 batch
//     全部意向，然后才 BEGIN 取 SI 快照。
//   - 意向随事务保持（跨多个 EXEC_BATCH），在事务 commit/abort 后释放。
//
// 为什么必须 No-Wait 而非阻塞：
//   - 阻塞排队的最坏等待 = 单 key 上限 × key 数（10s × 5 ≈ 50s），叠加云端正式库
//     更慢的 batch 执行后轻松突破 60s 响应截止 → warmup 超时；
//   - 排队一旦超过单 key 上限，事务跳过意向继续执行，随后在 MVCC 写写冲突处 abort
//     （已执行多步 SQL，代价高），tester 重试后再次排队 → abort 循环，60s 内永远
//     提交不了；
//   - 参考实现（rmdb-guan-final_2，云端通过）采用 No-Wait：冲突在 BEGIN 前零代价
//     abort，真实负载（50 仓库热点轮盘）下同 key 并发低，重试迅速成功。
//
// 无死锁：
//   - 获取意向【不持有 g_execute_mutex】，因此不会与全局执行锁形成环。
//   - 同一 batch 内多个 key 按 (shard, key) 全局序获取，避免意向之间成环。
//   - No-Wait 不等待，天然无环。
// ============================================================================

#include <array>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <vector>
#include <algorithm>

namespace wire {

using intent_key_t = uint64_t;

class IntentManager {
public:
    static constexpr size_t kShardCount = 64;

    // 按全局序【No-Wait】抢占一组意向 key，归属 owner_id。对齐参考实现
    // LockManager::try_acquire_write_intents：任一 key 已被【其他 owner】持有即立即失败，
    // 释放本调用已占有的 key 并返回 false。调用方应在执行任何 operation 前中止本事务
    // （零 SQL 执行代价），tester 重试后成功。
    //
    // 【为什么必须 No-Wait 而非阻塞】阻塞排队的最坏等待 = 单 key 上限 × key 数
    // （10s × 5 ≈ 50s），叠加云端正式库更慢的 batch 执行后突破 60s 响应截止 → warmup
    // 超时；且排队一旦超过单 key 上限，事务跳过意向继续执行，随后在 MVCC 写写冲突处
    // abort（已执行多步 SQL，代价高），tester 重试后再次排队 → abort 循环，永远提交不了。
    // 参考实现（rmdb-guan-final_2，云端通过）采用 No-Wait：真实负载（50 仓库热点轮盘）
    // 下同 key 并发低，重试迅速成功。
    //
    // 【无死锁】所有获取者都按 (shard, key) 全局序获取，不会形成环；No-Wait 不等待，
    // 天然无环。获取意向时【不持有 g_execute_mutex】。
    //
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
            auto it = sh.owners.find(key);
            if (it != sh.owners.end() && it->second != owner_id) {
                // 冲突：释放本次已占有的 key，返回失败（调用方中止本事务并释放会话意向）。
                guard.unlock();
                release(ordered, owner_id);
                return false;
            }
            sh.owners[key] = owner_id;   // 抢占到手，占有它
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
            }
        }
    }

private:
    struct Shard {
        std::mutex latch;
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
