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
//   - 一个 key 同一时刻只能被一个事务持有；后到者 No-Wait 失败（整体放弃，abort 重试）。
//   - 事务在【开启它的那个 batch】开始执行前，一次性按全局序获取本 batch 全部意向，
//     然后才 BEGIN 取 SI 快照 —— 拿到全部意向的事务其快照晚于任何前驱持有者的提交，
//     从而在写写冲突检测中不冲突。
//   - 意向随事务保持（跨多个 EXEC_BATCH），在事务 commit/abort 后释放。
//
// 为什么 No-Wait 而不是阻塞排队：
//   - 阻塞等待在 hotspot 下，多事务互相持有部分 key（如 NewOrder 的 1 district +
//     10 stock）会彼此在 wait_for 上互相等待；超时跳过又造成部分 key 幽灵持有，
//     单请求延迟被拉到秒级，直接导致评测 60s 响应超时。
//   - No-Wait 保证每个请求毫秒级响应，冲突由 tester 快速重试消化 —— 参考实现
//     （已通过云端测试）正是采用 try_acquire_write_intents 的 No-Wait 语义。
//
// 死锁规避：
//   - 获取意向【不持有 g_execute_mutex】，因此不会与全局执行锁形成环。
//   - 同一 batch 内多个 key 按 (shard, key) 全局序获取；冲突时按序回滚已获取的 key。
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

    // No-Wait 获取一组意向 key（按 (shard, key) 全局序），归属 owner_id。
    // 对齐参考实现 LockManager::try_acquire_write_intents：
    //   - 任一 key 已被其他 owner 持有 → 释放本批次已获取的全部 key 并返回 false，
    //     调用方据此立即中止本事务（tester 收到 TRANSACTION_ABORT 后快速重试）。
    //   - 绝不阻塞、绝无超时等待：hotspot 下多事务互相持有部分 key 时阻塞等待会
    //     互相拖到秒级（乃至 60s 响应超时），No-Wait 保证每个请求毫秒级响应。
    // keys 允许重复/乱序，内部会排序去重（按 shard 序）。
    bool acquire(const std::vector<intent_key_t> &keys, uint64_t owner_id) {
        if (keys.empty()) return true;
        std::vector<intent_key_t> ordered = keys;
        std::sort(ordered.begin(), ordered.end(), [](intent_key_t a, intent_key_t b) {
            size_t sa = shard_of(a), sb = shard_of(b);
            return sa == sb ? a < b : sa < sb;
        });
        ordered.erase(std::unique(ordered.begin(), ordered.end()), ordered.end());

        std::vector<intent_key_t> got;
        got.reserve(ordered.size());
        for (intent_key_t key : ordered) {
            Shard &sh = shards_[shard_of(key)];
            std::unique_lock<std::mutex> guard(sh.latch);
            auto it = sh.owners.find(key);
            if (it != sh.owners.end() && it->second != owner_id) {
                // 冲突：必须【先释放当前 shard 的 latch】再回滚本批次已获取的 key。
                //
                // 若持 guard 直接去锁 got 里的 shard，会形成与主循环（升序加锁）相反的
                // 降序加锁序：
                //   线程A 主循环持 shard_j 等 shard_i；线程B 回滚路径持 shard_i 等 shard_j
                //   → ABBA 交叉死锁，全体争抢同一批 shard 的请求全部卡死（进程存活但无响应）。
                //   若冲突 key 与已抢 key 落在同一 shard，还会对同一 std::mutex 二次 lock
                //   （非递归 → 线程自锁）。
                // 冲突 key 尚未写入 owners（它属于他人），释放 guard 不影响回滚正确性；
                // 回滚时 gg 对 got 内的 key 仍校验 owner_id，即使被并发线程抢先获取也不会误删。
                guard.unlock();
                for (intent_key_t g : got) {
                    Shard &gs = shards_[shard_of(g)];
                    std::unique_lock<std::mutex> gg(gs.latch);
                    auto gi = gs.owners.find(g);
                    if (gi != gs.owners.end() && gi->second == owner_id) gs.owners.erase(gi);
                }
                return false;
            }
            if (it == sh.owners.end()) sh.owners.emplace(key, owner_id);
            got.push_back(key);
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
