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
// 目的：把"并发写同一热点行"从"SI 写写冲突 → abort"改为"No-Wait 预留 → 大多提交"，
// 对齐参考实现（rmdb-guan-final_2）的 try_acquire_write_intents / intent_shards_。
//
// 语义：
//   - 每个逻辑写热点由 key = hash(表名, WHERE等值参数值) 标识（行级粒度）。
//   - 一个 key 同一时刻只能被一个事务持有。
//   - 事务在【开启它的那个 batch】开始执行前，一次性按全局序 try_acquire 本 batch
//     全部意向，然后才 BEGIN 取 SI 快照 —— 保证其快照晚于任何已持意向者的提交，
//     从而不冲突。
//   - No-Wait（全有或全无）：任一 key 已被【其他】事务持有 → 不获取任何意向，
//     立即返回 false；调用方按事务中止处理，tester 会重试该事务（对齐参考实现
//     try_acquire_write_intents："A conflict is reported to the caller before it
//     creates an SI snapshot"）。
//   - 意向随事务保持（跨多个 EXEC_BATCH），在事务 commit/abort 后释放。
//
// 为什么 No-Wait 而非阻塞等待：
//   - 阻塞等待会在云端 warmup / 极端热点下造成长尾延迟与请求超时（历史教训：
//     曾因热点行排队等待导致阶段卡死/超时）。
//   - 官方 harness 对中止事务会重试，No-Wait 的冲突代价仅是重试；重试时前驱多已
//     提交、意向空闲，成功率很高。
//   - 全部获取者都按 (shard, key) 全局序获取，且意向只是“避免 WW 冲突中止”的
//     性能优化，冲突后由 SI 写写冲突检测兜底正确性。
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

    // No-Wait 获取一组意向 key（全有或全无），归属 owner_id。对齐参考实现
    // LockManager::try_acquire_write_intents：
    //   - keys 按 (shard, key) 全局序排序去重后逐个检查（避免意向之间成环）。
    //   - 任一 key 已被【其他】owner 持有 → 撤销本 owner 本轮已获取的全部意向，
    //     立即返回 false（调用方按事务中止处理，tester 会重试该事务）。
    //   - 全部空闲 → 全部占有并返回 true。
    // 不阻塞、无超时——绝不会因热点行排队而挂起连接，也不会在极端热点下制造
    // 长尾等待/请求超时。冲突后的正确性由 SI 写写冲突检测兜底。
    bool try_acquire(const std::vector<intent_key_t> &keys, uint64_t owner_id) {
        if (keys.empty()) return true;
        std::vector<intent_key_t> ordered = keys;
        std::sort(ordered.begin(), ordered.end(), [](intent_key_t a, intent_key_t b) {
            size_t sa = shard_of(a), sb = shard_of(b);
            return sa == sb ? a < b : sa < sb;
        });
        ordered.erase(std::unique(ordered.begin(), ordered.end()), ordered.end());

        std::vector<intent_key_t> acquired;  // 本轮已获取的意向（冲突时全部撤销）
        for (intent_key_t key : ordered) {
            Shard &sh = shards_[shard_of(key)];
            std::unique_lock<std::mutex> guard(sh.latch);
            auto it = sh.owners.find(key);
            if (it != sh.owners.end() && it->second != owner_id) {
                guard.unlock();  // 必须先释放本 shard 锁，release 可能重入本 shard
                release(acquired, owner_id);
                return false;
            }
            if (it == sh.owners.end()) {
                sh.owners.emplace(key, owner_id);
            }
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
            std::lock_guard<std::mutex> guard(sh.latch);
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
