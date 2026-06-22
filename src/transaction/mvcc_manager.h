/* MVCC 版本管理�?
 * 管理记录的多版本，支持快照读、写写冲突检�?
 *
 * 设计：每条记录维护一条版本链（按时间追加）�?
 * 可见性规则（事务级快照隔离）�?
 *   对事务T(start_ts=S, active_at_begin=A)，版本V可见当且仅当�?
 *     V.created_by == T  （自己写的，始终可见�?
 *   OR
 *     V.create_ts != INVALID_TS  AND
 *     V.create_ts <= S           AND
 *     V.created_by 不在 A �?    （快照前已提交）
 *   �?V 未被以下删除操作覆盖�?
 *     V.deleted_by == T （被T自己删除�?
 *     OR V.delete_ts != INVALID_TS AND V.delete_ts <= S AND V.deleted_by 不在 A �?
 *
 * 时间戳规则：
 *   - begin 时：start_ts = get_current_ts()（不递增，仅读取当前值）
 *   - commit 时：commit_ts = alloc_commit_ts()（递增分配�?
 *   因此 "commit_ts < start_ts" 表示"在本事务开始之前已提交"（可见）
 */

#pragma once

#include <map>
#include <vector>
#include <set>
#include <mutex>
#include <atomic>
#include <memory>
#include <string>
#include <cstring>
#include <algorithm>
#include <unordered_map>
#include <limits>
#include <functional>
#include <utility>

#include "common/config.h"
#include "record/rm_defs.h"
#include "defs.h"

// 记录版本
struct RecordVersion {
    RmRecord data;              // 记录数据
    timestamp_t create_ts;      // 创建时间�?(提交后设�? 未提交时=INVALID_TS)
    timestamp_t delete_ts;      // 删除时间�?(INVALID_TS=未删�?
    txn_id_t created_by;        // 创建此版本的事务ID
    txn_id_t deleted_by;        // 标记删除此版本的事务ID (INVALID_TXN_ID=未删�?

    RecordVersion() : data(0), create_ts(INVALID_TS), delete_ts(INVALID_TS),
                      created_by(INVALID_TXN_ID), deleted_by(INVALID_TXN_ID) {}

    RecordVersion(const RmRecord& rec, txn_id_t creator)
        : data(rec), create_ts(INVALID_TS), delete_ts(INVALID_TS),
          created_by(creator), deleted_by(INVALID_TXN_ID) {}
};

// Rid 比较�?(用于 map �?key)
struct RidCompare {
    bool operator()(const Rid& a, const Rid& b) const {
        if (a.page_no != b.page_no) return a.page_no < b.page_no;
        return a.slot_no < b.slot_no;
    }
};

class MvccManager {
public:
    MvccManager() : next_ts_(1), total_version_count_(0) {}

    // ========== 时间戳管�?==========

    // 获取当前时间戳（用于事务 begin 时的快照，不递增�?
    timestamp_t get_current_ts() {
        return next_ts_.load();
    }

    // 分配新的提交时间戳（用于 commit，递增�?
    timestamp_t alloc_commit_ts() {
        return next_ts_.fetch_add(1);
    }

    // ========== 活跃事务管理 ==========

    void add_active_txn(txn_id_t txn_id) {
        std::lock_guard<std::mutex> lock(latch_);
        active_txns_.insert(txn_id);
    }

    // 注册活跃事务及其 start_ts（用�?GC 水位计算�?
    void add_active_txn_with_ts(txn_id_t txn_id, timestamp_t start_ts) {
        std::lock_guard<std::mutex> lock(latch_);
        active_txns_.insert(txn_id);
        txn_start_ts_[txn_id] = start_ts;
    }

    void remove_active_txn(txn_id_t txn_id) {
        std::lock_guard<std::mutex> lock(latch_);
        active_txns_.erase(txn_id);
        txn_start_ts_.erase(txn_id);
        aborting_txns_.erase(txn_id);
    }

    // 标记事务正在 aborting（其他事务检�?is_active_realtime 时会排除 aborting 事务�?
    // 这确保在 abort 过程中，其他事务不会将正在回滚的事务视为冲突�?
    void mark_aborting(txn_id_t txn_id) {
        std::lock_guard<std::mutex> lock(latch_);
        aborting_txns_.insert(txn_id);
    }

    // 获取所有活跃事务中最小的 start_ts（用�?GC 安全水位�?
    // 如无活跃事务返回 INVALID_TS
    timestamp_t get_min_active_start_ts() const {
        std::lock_guard<std::mutex> lock(latch_);
        if (txn_start_ts_.empty()) return INVALID_TS;
        timestamp_t min_ts = std::numeric_limits<timestamp_t>::max();
        for (auto& [tid, ts] : txn_start_ts_) {
            if (ts < min_ts) min_ts = ts;
        }
        return min_ts;
    }

    bool is_txn_active(txn_id_t txn_id) const {
        std::lock_guard<std::mutex> lock(latch_);
        return active_txns_.count(txn_id) > 0;
    }

    // 获取当前活跃事务集合的快�?
    std::set<txn_id_t> get_active_txns_snapshot() {
        std::lock_guard<std::mutex> lock(latch_);
        return active_txns_;
    }

    // ========== 表级清理 ==========

    // 清除指定表的所有版本信息（用于 DROP TABLE�?
    void clear_table_versions(const std::string& tab_name) {
        std::lock_guard<std::mutex> lock(version_latch_);
        auto it = version_store_.find(tab_name);
        if (it != version_store_.end()) {
            size_t removed = 0;
            for (auto& [rid, versions] : it->second) {
                removed += versions.size();
            }
            version_store_.erase(it);
            if (removed > 0) {
                total_version_count_.fetch_sub(removed, std::memory_order_relaxed);
            }
        }
        deleted_rids_.erase(tab_name);
    }

    // ========== 版本链管�?==========

    // INSERT: 创建新版本，同时维护反向索引（供 commit_versions 快速定位）
    void create_version(const std::string& tab_name, const Rid& rid,
                       const RmRecord& data, txn_id_t txn_id) {
        std::lock_guard<std::mutex> lock(version_latch_);
        RecordVersion ver(data, txn_id);
        version_store_[tab_name][rid].push_back(ver);
        // 维护反向索引：txn_id → [(tab_name, rid)]
        txn_versions_[txn_id].emplace_back(tab_name, rid);
        total_version_count_.fetch_add(1, std::memory_order_relaxed);
    }

    // 检测到写写冲突时调用：在仍持有 version_latch_ 的临界区内立即把当前事务
    // 标记为 aborting，并返回 false。
    //
    // 作用：mark_delete / check_insert_conflict 全程持有同一把全局 version_latch_，
    // 因此所有写写冲突检测是串行执行的。交叉更新场景下（T1 改 A、T2 改 B，再各自
    // 交叉去改对方记录），若不在此处立即标记 aborting，先检测到冲突的事务在释放
    // version_latch_ 后、真正进入 abort() 之前，另一个事务可能把它仍当作活跃冲突方，
    // 导致两个事务同时回滚。这里在持锁期间标记 aborting，可保证后一次（被 latch 串行化的）
    // 冲突检测看到本事务即将回滚，从而只回滚“执行该冲突写语句的当前事务”，另一个事务成功。
    // 注意：调用点未持有 latch_（is_active_realtime lambda 已释放），可在此安全加锁。
    bool ww_conflict_abort(txn_id_t txn_id) {
        std::lock_guard<std::mutex> al(latch_);
        aborting_txns_.insert(txn_id);
        return false;
    }

    // DELETE / UPDATE 前：标记旧版本被当前事务删除
    // old_data 用于在版本链为空时保存旧数据快照
    // 返回 false = 写写冲突（调用方需 abort 当前事务）
    bool mark_delete(const std::string& tab_name, const Rid& rid,
                    txn_id_t txn_id, timestamp_t start_ts,
                    const std::set<txn_id_t>& active_at_begin,
                    const RmRecord* old_data = nullptr) {
        std::lock_guard<std::mutex> lock(version_latch_);
        auto& versions = version_store_[tab_name][rid];

        // 实时检查活跃性（排除正在 aborting 的事务）
        auto is_active_realtime = [&](txn_id_t tid) -> bool {
            std::lock_guard<std::mutex> al(latch_);
            return active_txns_.count(tid) > 0 && aborting_txns_.count(tid) == 0;
        };

        if (versions.empty()) {
            // 版本链为空（纯物理数据），创建占位快照
            if (old_data != nullptr) {
                RecordVersion placeholder(*old_data, INVALID_TXN_ID);
                placeholder.create_ts = 0;  // 表示在所有事务之前已存在
                placeholder.deleted_by = txn_id;
                versions.push_back(placeholder);
                // 维护反向索引
                txn_versions_[txn_id].emplace_back(tab_name, rid);
                deleted_rids_[tab_name].insert(rid);
                total_version_count_.fetch_add(1, std::memory_order_relaxed);
            }
            return true;
        }

        // 从最新版本向旧版本检查写写冲突
        for (int i = (int)versions.size() - 1; i >= 0; i--) {
            auto& ver = versions[i];

            // 跳过自己创建后又自己删除的版本（同一事务内多次 UPDATE 的中间版本）
            if (ver.created_by == txn_id && ver.deleted_by == txn_id) {
                continue;
            }

            // 自己创建的且尚未删除的版本 —— 标记删除即可（同一事务内再次 UPDATE）
            if (ver.created_by == txn_id && ver.deleted_by == INVALID_TXN_ID) {
                ver.deleted_by = txn_id;
                deleted_rids_[tab_name].insert(rid);
                return true;
            }

            // 跳过已被其他事务提交删除的版本，但需要检测冲突
            if (ver.deleted_by != INVALID_TXN_ID && ver.deleted_by != txn_id) {
                if (is_active_realtime(ver.deleted_by)) {
                    // 其他活跃事务正在删除该记录 → 写写冲突
                    // 采用 No-Wait 死锁预防策略：写请求被拒绝则立即中止当前事务
                    return ww_conflict_abort(txn_id);
                }
                // 删除者已不活跃或正在 aborting：检查是否真的提交了
                if (ver.delete_ts == INVALID_TS) {
                    // 删除者已 abort（未提交的删除，但删除者已不活跃）
                    // 该删除标记等价于不存在，清除后按正常版本处理
                    ver.deleted_by = INVALID_TXN_ID;
                    // 不 continue，落到下面的正常版本逻辑
                } else {
                    // 其他事务已提交删除：检查删除是否在本事务开始之后发生
                    if (ver.delete_ts >= start_ts) {
                        return ww_conflict_abort(txn_id);
                    }
                    // 检查该删除事务是否在本事务开始时还活跃（后来提交了）
                    if (active_at_begin.count(ver.deleted_by)) {
                        return ww_conflict_abort(txn_id);
                    }
                    continue;  // 已提交且在本事务快照之前的删除，跳过
                }
            }

            // 其他事务创建的版本：检查活跃性（实时）
            if (ver.created_by != INVALID_TXN_ID && ver.created_by != txn_id &&
                is_active_realtime(ver.created_by)) {
                // 另一个活跃事务未提交的写入 → 写写冲突
                return ww_conflict_abort(txn_id);
            }

            // 如果版本未提交（create_ts==INVALID）且创建者已不活跃，说明创建者已 abort
            // 该版本等价于不存在，跳过继续检查旧版本
            if (ver.create_ts == INVALID_TS && ver.created_by != INVALID_TXN_ID &&
                ver.created_by != txn_id && !is_active_realtime(ver.created_by)) {
                continue;  // 已 abort 的事务的未提交版本，跳过
            }

            // 已提交版本：检查是否在本事务开始之后提交（或同时提交）
            if (ver.create_ts != INVALID_TS && ver.create_ts != 0 && ver.create_ts >= start_ts) {
                return ww_conflict_abort(txn_id);
            }

            // active_at_begin：开始时活跃、之后提交（create_ts 必须有效才是真的提交）
            if (ver.created_by != INVALID_TXN_ID &&
                ver.create_ts != INVALID_TS &&
                active_at_begin.count(ver.created_by) &&
                !is_active_realtime(ver.created_by)) {
                return ww_conflict_abort(txn_id);
            }

            // 无冲突，标记删除
            ver.deleted_by = txn_id;
            // 维护反向索引（该版本由其他事务创建，deleted_by 是本事务）
            txn_versions_[txn_id].emplace_back(tab_name, rid);
            deleted_rids_[tab_name].insert(rid);
            return true;
        }

        // 版本链中没有可标记的版本（全是自己删的中间版本或已 abort 的版本）
        // 此时需要标记最后一个存活的版本（版本链底部的已提交旧版本）
        // 如果走到这里说明版本链中全是自己操作的记录，无冲突
        return true;
    }

    /**
     * INSERT 写写冲突检测：检查新插入�?rid 是否与其他活跃事务的 DELETE 冲突�?
     * �?INSERT 分配到一�?rid 后，若该 rid 存在版本链且有活跃事务标记了删除�?
     * 则说明该 DELETE 事务尚未提交，INSERT 不应该复用这个位�?�?写写冲突�?
     * 返回 false = 有冲突，需�?abort�?
     */
    bool check_insert_conflict(const std::string& tab_name, const Rid& rid,
                               txn_id_t txn_id, timestamp_t start_ts,
                               const std::set<txn_id_t>& active_at_begin) {
        // 快速路径：若全局无任何版本信息，不可能有冲突
        if (total_version_count_.load(std::memory_order_relaxed) == 0) {
            return true;
        }
        std::lock_guard<std::mutex> lock(version_latch_);
        auto tab_it = version_store_.find(tab_name);
        if (tab_it == version_store_.end()) return true;  // 没有版本信息，无冲突
        auto rid_it = tab_it->second.find(rid);
        if (rid_it == tab_it->second.end()) return true;  // 该 rid 没有版本链，无冲突
        auto& versions = rid_it->second;
        if (versions.empty()) return true;

        // 检查版本链中是否有其他活跃事务�?DELETE 标记
        for (int i = (int)versions.size() - 1; i >= 0; i--) {
            auto& ver = versions[i];
            if (ver.deleted_by != INVALID_TXN_ID && ver.deleted_by != txn_id) {
                // 检查删除者是否仍活跃（排除正�?aborting 的事务）
                std::lock_guard<std::mutex> al(latch_);
                if (active_txns_.count(ver.deleted_by) && aborting_txns_.count(ver.deleted_by) == 0) {
                    aborting_txns_.insert(txn_id);  // 立即标记自己 aborting，避免交叉冲突双 abort
                    return false;  // 其他活跃事务正在删除此位置 → 冲突
                }
            }
            // 检查是否有其他活跃事务的未提交创建
            if (ver.created_by != INVALID_TXN_ID && ver.created_by != txn_id) {
                if (ver.create_ts == INVALID_TS) {
                    // 未提交的创建 �?检查是否活跃（排除正在 aborting 的事务）
                    std::lock_guard<std::mutex> al(latch_);
                    if (active_txns_.count(ver.created_by) && aborting_txns_.count(ver.created_by) == 0) {
                        aborting_txns_.insert(txn_id);  // 立即标记自己 aborting，避免交叉冲突双 abort
                        return false;  // 其他活跃事务在此位置有未提交写入 → 冲突
                    }
                }
            }
        }
        return true;  // 无冲�?
    }

    // COMMIT: 使用反向索引快速定位当前事务创�?删除的版本，避免 O(全量) 遍历
    void commit_versions(txn_id_t txn_id, timestamp_t commit_ts) {
        // 在持�?version_latch_ 时检查是否有并发活跃事务
        std::lock_guard<std::mutex> lock(version_latch_);

        bool no_concurrent_txns;
        {
            std::lock_guard<std::mutex> al(latch_);
            // 检查是否只剩提交者自己（或无人）在活跃事务列表中
            // 因为 commit_versions 现在在 remove_active_txn 之前调用，
            // 所以提交者自己仍在 active_txns_ 中，需要排除自己
            no_concurrent_txns = (active_txns_.size() <= 1 &&
                                  (active_txns_.empty() || active_txns_.count(txn_id) > 0));
        }

        // 通过反向索引快速定位该事务操作过的 (tab_name, rid)
        auto txn_it = txn_versions_.find(txn_id);
        if (txn_it != txn_versions_.end()) {
            for (auto& [tab_name, rid] : txn_it->second) {
                auto tab_it = version_store_.find(tab_name);
                if (tab_it == version_store_.end()) continue;
                auto rid_it = tab_it->second.find(rid);
                if (rid_it == tab_it->second.end()) continue;

                // 更新时间�?
                for (auto& ver : rid_it->second) {
                    if (ver.created_by == txn_id && ver.create_ts == INVALID_TS) {
                        ver.create_ts = commit_ts;
                    }
                    if (ver.deleted_by == txn_id && ver.delete_ts == INVALID_TS) {
                        ver.delete_ts = commit_ts;
                    }
                }

                // 无并发事务时立即清理版本链，防止 version_store_ 无限增长
                if (no_concurrent_txns) {
                    auto& versions = rid_it->second;
                    if (!versions.empty()) {
                        const auto& latest = versions.back();
                        if (latest.delete_ts != INVALID_TS) {
                            // 最新版本已提交删除，整条从 map 移除
                            size_t removed = versions.size();
                            tab_it->second.erase(rid_it);
                            total_version_count_.fetch_sub(removed, std::memory_order_relaxed);
                            // 同步清理删除索引
                            auto di = deleted_rids_.find(tab_name);
                            if (di != deleted_rids_.end()) {
                                di->second.erase(rid);
                                if (di->second.empty()) deleted_rids_.erase(di);
                            }
                        } else if (versions.size() > 1) {
                            // 只保留最新版本
                            size_t removed = versions.size() - 1;
                            RecordVersion latest_copy = versions.back();
                            versions.clear();
                            versions.push_back(std::move(latest_copy));
                            total_version_count_.fetch_sub(removed, std::memory_order_relaxed);
                        }
                    }
                }
            }
            txn_versions_.erase(txn_it);  // 清理反向索引
        } else {
            // 没有反向索引信息（兼容旧数据），回退到全量遍�?
            for (auto& [tab_name, rid_map] : version_store_) {
                for (auto& [rid, versions] : rid_map) {
                    for (auto& ver : versions) {
                        if (ver.created_by == txn_id && ver.create_ts == INVALID_TS) {
                            ver.create_ts = commit_ts;
                        }
                        if (ver.deleted_by == txn_id && ver.delete_ts == INVALID_TS) {
                            ver.delete_ts = commit_ts;
                        }
                    }
                }
            }
        }
    }

    // GC: 清理对所有当前活跃事务都不可见的旧版本
    // 在每次事务 commit 后调用，传入当前最小活跃事务的 start_ts
    void gc_versions(timestamp_t min_active_start_ts) {
        std::lock_guard<std::mutex> lock(version_latch_);
        size_t total_removed = 0;
        for (auto& [tab_name, rid_map] : version_store_) {
            for (auto& [rid, versions] : rid_map) {
                if (versions.empty()) continue;

                // 找到最新的、对所有活跃事务都可见的已提交版本的索引
                // 该版本之前的所有旧版本都可以安全删除
                int keep_from = -1;  // -1 表示还没找到
                for (int i = (int)versions.size() - 1; i >= 0; --i) {
                    const auto& ver = versions[i];
                    if (ver.create_ts == INVALID_TS) continue;  // 未提交，跳过
                    if (ver.create_ts < min_active_start_ts) {
                        keep_from = i;  // 保留这条及之后的版本
                        break;
                    }
                }

                if (keep_from > 0) {
                    // 删除 keep_from 之前的所有旧版本
                    total_removed += keep_from;
                    versions.erase(versions.begin(), versions.begin() + keep_from);
                } else if (keep_from == 0) {
                    // 第一条就是最旧的可见版本，之前没有更旧的，什么都不删
                } else {
                    // keep_from == -1：所有版本都是未提交，或所有版本的 create_ts >= min_ts
                    // 什么都不删
                }

                // 额外清理：如果版本链只有已提交删除的版本，且对所有活跃事务不可见
                // 可以将整个版本链清空（记录已物理删除且不再需要历史版本）
                if (!versions.empty()) {
                    bool all_deleted_and_invisible = true;
                    for (auto& ver : versions) {
                        // 有未提交版本，不能清理
                        if (ver.create_ts == INVALID_TS) { all_deleted_and_invisible = false; break; }
                        // 有对活跃事务可见的版本，不能清空
                        if (ver.create_ts >= min_active_start_ts) { all_deleted_and_invisible = false; break; }
                        // 该版本未被删除，说明记录仍存在，不能清空
                        if (ver.delete_ts == INVALID_TS) { all_deleted_and_invisible = false; break; }
                        // 删除时间戳对活跃事务可见
                        if (ver.delete_ts >= min_active_start_ts) { all_deleted_and_invisible = false; break; }
                    }
                    if (all_deleted_and_invisible) {
                        total_removed += versions.size();
                        versions.clear();
                    }
                }
            }
            // 清理空的 rid 条目
            for (auto it = rid_map.begin(); it != rid_map.end(); ) {
                if (it->second.empty()) {
                    it = rid_map.erase(it);
                } else {
                    ++it;
                }
            }
        }
        if (total_removed > 0) {
            total_version_count_.fetch_sub(total_removed, std::memory_order_relaxed);
        }
    }

    // ABORT: 撤销事务的所有版本修改，使用反向索引快速定位
    void abort_versions(txn_id_t txn_id) {
        std::lock_guard<std::mutex> lock(version_latch_);

        auto txn_it = txn_versions_.find(txn_id);
        if (txn_it != txn_versions_.end()) {
            for (auto& [tab_name, rid] : txn_it->second) {
                auto tab_it = version_store_.find(tab_name);
                if (tab_it == version_store_.end()) continue;
                auto rid_it = tab_it->second.find(rid);
                if (rid_it == tab_it->second.end()) continue;
                auto& versions = rid_it->second;
                // 移除该事务创建的版本
                size_t old_size = versions.size();
                versions.erase(
                    std::remove_if(versions.begin(), versions.end(),
                        [txn_id](const RecordVersion& v) { return v.created_by == txn_id; }),
                    versions.end());
                size_t removed = old_size - versions.size();
                if (removed > 0) {
                    total_version_count_.fetch_sub(removed, std::memory_order_relaxed);
                }
                // 清除该事务的删除标记
                bool still_has_delete = false;
                for (auto& ver : versions) {
                    if (ver.deleted_by == txn_id) {
                        ver.deleted_by = INVALID_TXN_ID;
                        ver.delete_ts = INVALID_TS;
                    }
                    if (ver.deleted_by != INVALID_TXN_ID || ver.delete_ts != INVALID_TS) {
                        still_has_delete = true;
                    }
                }
                // 如果该 rid 的版本链中不再有任何删除标记，从 deleted_rids_ 中移除
                if (!still_has_delete) {
                    auto di = deleted_rids_.find(tab_name);
                    if (di != deleted_rids_.end()) {
                        di->second.erase(rid);
                        if (di->second.empty()) deleted_rids_.erase(di);
                    }
                }
            }
            txn_versions_.erase(txn_it);
        } else {
            // 兼容回退：全量遍�?
            for (auto& [tab_name, rid_map] : version_store_) {
                for (auto& [rid, versions] : rid_map) {
                    versions.erase(
                        std::remove_if(versions.begin(), versions.end(),
                            [txn_id](const RecordVersion& v) { return v.created_by == txn_id; }),
                        versions.end());
                    for (auto& ver : versions) {
                        if (ver.deleted_by == txn_id) {
                            ver.deleted_by = INVALID_TXN_ID;
                            ver.delete_ts = INVALID_TS;
                        }
                    }
                }
            }
        }
    }

    // ========== 可见性判�?==========

    /**
     * 获取对事务T可见的记录版�?
     * 返回: 0=无版本链(从物理文件读), 1=可见(数据在out_record�?, -1=不可�?
     */
    int get_visible_version(const std::string& tab_name, const Rid& rid,
                           txn_id_t txn_id, timestamp_t start_ts,
                           const std::set<txn_id_t>& active_at_begin,
                           std::unique_ptr<RmRecord>& out_record) {
        // 快速路径：若全局无任何版本信息，直接返回"无版本链"
        if (total_version_count_.load(std::memory_order_relaxed) == 0) {
            return 0;
        }
        std::lock_guard<std::mutex> lock(version_latch_);
        auto it = version_store_.find(tab_name);
        if (it == version_store_.end()) {
            return 0;
        }
        auto rid_it = it->second.find(rid);
        if (rid_it == it->second.end()) {
            return 0;
        }
        auto& versions = rid_it->second;
        if (versions.empty()) return 0;
        return compute_visible_nolock(versions, txn_id, start_ts, active_at_begin, out_record);
    }

    /**
     * 收集本表"物理上已不存在但对当前事务快照仍可见"的记录。
     * 用于补充 SeqScan：当其他事务删除并提交了某记录，物理 slot 已释放，
     * 但当前事务（旧快照）按 MVCC 规则仍应看到该记录。
     *
     * @param is_present 回调：判断某 rid 是否物理存在（物理存在的由普通扫描负责）
     */
    std::vector<std::pair<Rid, RmRecord>> get_visible_absent_records(
            const std::string& tab_name, txn_id_t txn_id,
            timestamp_t start_ts, const std::set<txn_id_t>& active_at_begin,
            const std::function<bool(const Rid&)>& is_present) {
        // 快速路径：若全局无任何版本信息，无需扫描
        if (total_version_count_.load(std::memory_order_relaxed) == 0) {
            return {};
        }
        std::lock_guard<std::mutex> lock(version_latch_);
        std::vector<std::pair<Rid, RmRecord>> result;
        auto di = deleted_rids_.find(tab_name);
        if (di == deleted_rids_.end()) return result;  // 本表无任何删除，快速返回
        auto it = version_store_.find(tab_name);
        if (it == version_store_.end()) return result;
        for (const Rid& rid : di->second) {
            if (is_present(rid)) continue;  // 物理存在，普通扫描已处理
            auto rid_it = it->second.find(rid);
            if (rid_it == it->second.end()) continue;
            auto& versions = rid_it->second;
            if (versions.empty()) continue;
            std::unique_ptr<RmRecord> rec;
            int vis = compute_visible_nolock(versions, txn_id, start_ts, active_at_begin, rec);
            if (vis == 1 && rec != nullptr) {
                result.emplace_back(rid, *rec);
            }
        }
        return result;
    }

    /**
     * 收集本表中"物理存在但 MVCC 可见版本与物理数据不同"的记录（索引键被并发 UPDATE 修改）。
     * 用于补充 IndexScan：当并发事务 UPDATE 修改了索引键字段但未提交时，
     * 旧索引条目已被移除（新索引条目已插入），索引扫描无法通过旧键定位到该记录。
     * 此函数返回的是 MVCC 可见的旧版本数据，调用方需过滤谓词并归并到结果集中。
     *
     * @param is_present 回调：判断某 rid 是否物理存在
     * @param get_physical 回调：获取某 rid 的物理记录数据（用于比较是否与 MVCC 版本不同）
     */
    std::vector<std::pair<Rid, RmRecord>> get_visible_updated_records(
            const std::string& tab_name, txn_id_t txn_id,
            timestamp_t start_ts, const std::set<txn_id_t>& active_at_begin,
            const std::function<bool(const Rid&)>& is_present,
            const std::function<std::unique_ptr<RmRecord>(const Rid&)>& get_physical) {
        // 快速路径：若全局无任何版本信息，无需扫描
        if (total_version_count_.load(std::memory_order_relaxed) == 0) {
            return {};
        }
        // 第一阶段：在持有 version_latch_ 时，收集所有候选 rid 及其 MVCC 可见版本
        // 不在锁内做 I/O，避免持锁时间过长
        std::vector<std::pair<Rid, RmRecord>> candidates;
        {
            std::lock_guard<std::mutex> lock(version_latch_);
            auto it = version_store_.find(tab_name);
            if (it == version_store_.end()) return {};

            for (auto& [rid, versions] : it->second) {
                if (versions.empty()) continue;
                if (!is_present(rid)) continue;

                std::unique_ptr<RmRecord> mvcc_rec;
                int vis = compute_visible_nolock(versions, txn_id, start_ts, active_at_begin, mvcc_rec);
                if (vis != 1 || mvcc_rec == nullptr) continue;

                candidates.emplace_back(rid, *mvcc_rec);
            }
        }

        // 第二阶段：在释放 version_latch_ 后，比较物理数据（可能涉及 I/O）
        std::vector<std::pair<Rid, RmRecord>> result;
        for (auto& [rid, mvcc_rec] : candidates) {
            auto phys_rec = get_physical(rid);
            if (phys_rec == nullptr) continue;
            if (mvcc_rec.size != phys_rec->size ||
                memcmp(mvcc_rec.data, phys_rec->data, mvcc_rec.size) != 0) {
                result.emplace_back(rid, std::move(mvcc_rec));
            }
        }
        return result;
    }

private:
    /**
     * 在给定版本链上计算对事务T的可见性（需持有 version_latch_）
     * 返回: 1=可见(out_record), -1=不可见
     */
    int compute_visible_nolock(const std::vector<RecordVersion>& versions,
                               txn_id_t txn_id, timestamp_t start_ts,
                               const std::set<txn_id_t>& active_at_begin,
                               std::unique_ptr<RmRecord>& out_record) {
        // 从最新版本向旧版本遍历
        for (int i = (int)versions.size() - 1; i >= 0; i--) {
            const auto& ver = versions[i];

            // 规则A：自己创建的版本
            if (ver.created_by == txn_id) {
                if (ver.deleted_by == txn_id) {
                    // 自己创建后又自己删除（同一事务内多次 UPDATE 的中间版本）
                    // 需要继续向旧版本查找，不能直接返回 -1
                    continue;
                }
                if (ver.deleted_by == INVALID_TXN_ID) {
                    out_record = std::make_unique<RmRecord>(ver.data);
                    return 1;
                }
                // deleted_by 是其他事务（不应发生，但保守处理返回可见）
                out_record = std::make_unique<RmRecord>(ver.data);
                return 1;
            }

            // 规则B：其他事务创建的版本，判断是否在快照内
            bool create_visible = false;
            if (ver.created_by == INVALID_TXN_ID) {
                create_visible = (ver.create_ts == 0);
            } else if (ver.create_ts == INVALID_TS) {
                create_visible = false;
            } else if (ver.create_ts >= start_ts) {
                create_visible = false;
            } else if (active_at_begin.count(ver.created_by)) {
                create_visible = false;
            } else {
                create_visible = true;
            }

            if (!create_visible) continue;

            // 版本创建可见，再检查是否被删除
            if (ver.deleted_by == INVALID_TXN_ID) {
                out_record = std::make_unique<RmRecord>(ver.data);
                return 1;
            }
            if (ver.deleted_by == txn_id) {
                return -1;  // 被本事务删除
            }
            // 被其他事务删除，检查删除是否可见
            bool delete_visible = false;
            if (ver.delete_ts == INVALID_TS) {
                delete_visible = false;
            } else if (ver.delete_ts >= start_ts) {
                delete_visible = false;
            } else if (active_at_begin.count(ver.deleted_by)) {
                delete_visible = false;
            } else {
                delete_visible = true;
            }

            if (!delete_visible) {
                out_record = std::make_unique<RmRecord>(ver.data);
                return 1;
            }
            return -1;
        }
        return -1;  // 版本链非空但没有可见版本
    }

public:

    bool is_visible(const std::string& tab_name, const Rid& rid,
                   txn_id_t txn_id, timestamp_t start_ts,
                   const std::set<txn_id_t>& active_at_begin) {
        std::unique_ptr<RmRecord> dummy;
        int result = get_visible_version(tab_name, rid, txn_id, start_ts, active_at_begin, dummy);
        return result == 1;
    }

    /**
     * 返回�?txn_id 快照不可见的写入者集合（用于 SSI 读端依赖检测）
     */
    std::set<txn_id_t> get_invisible_writers(const std::string& tab_name, const Rid& rid,
                                              txn_id_t txn_id, timestamp_t start_ts,
                                              const std::set<txn_id_t>& active_at_begin) {
        std::lock_guard<std::mutex> lock(version_latch_);
        std::set<txn_id_t> writers;
        auto it = version_store_.find(tab_name);
        if (it == version_store_.end()) return writers;
        auto rid_it = it->second.find(rid);
        if (rid_it == it->second.end()) return writers;

        for (const auto& ver : rid_it->second) {
            // 检查创建�?
            if (ver.created_by != INVALID_TXN_ID && ver.created_by != txn_id) {
                bool invisible = false;
                if (ver.create_ts == INVALID_TS) {
                    invisible = true;
                } else if (ver.create_ts >= start_ts || active_at_begin.count(ver.created_by)) {
                    invisible = true;
                }
                if (invisible) writers.insert(ver.created_by);
            }
            // 检查删除�?
            if (ver.deleted_by != INVALID_TXN_ID && ver.deleted_by != txn_id) {
                bool invisible = false;
                if (ver.delete_ts == INVALID_TS) {
                    invisible = true;
                } else if (ver.delete_ts >= start_ts || active_at_begin.count(ver.deleted_by)) {
                    invisible = true;
                }
                if (invisible) writers.insert(ver.deleted_by);
            }
        }
        return writers;
    }

    /**
     * 返回某张表上�?txn_id 快照不可见的写入者集合（谓词读依赖）�?
     * @param rec_matcher 可选回调：判断某条版本数据是否落在当前查询谓词范围内�?
     *                    只有写入的记录会改变本次查询结果时才建立依赖。传 nullptr 表示不过滤�?
     */
    std::set<txn_id_t> get_invisible_writers_for_table(
            const std::string& tab_name, txn_id_t txn_id,
            timestamp_t start_ts, const std::set<txn_id_t>& active_at_begin,
            const std::function<bool(const char*)>& rec_matcher = nullptr) {
        std::lock_guard<std::mutex> lock(version_latch_);
        std::set<txn_id_t> writers;
        auto it = version_store_.find(tab_name);
        if (it == version_store_.end()) return writers;

        for (const auto& [rid, versions] : it->second) {
            for (const auto& ver : versions) {
                // 该版本的数据是否落在查询谓词范围内（不匹配则该写入不影响本次查询结果�?
                bool matches = (rec_matcher == nullptr) ? true : rec_matcher(ver.data.data);
                if (!matches) continue;
                if (ver.created_by != INVALID_TXN_ID && ver.created_by != txn_id) {
                    bool invisible = false;
                    if (ver.create_ts == INVALID_TS) {
                        invisible = true;
                    } else if (ver.create_ts >= start_ts || active_at_begin.count(ver.created_by)) {
                        invisible = true;
                    }
                    if (invisible) writers.insert(ver.created_by);
                }
                if (ver.deleted_by != INVALID_TXN_ID && ver.deleted_by != txn_id) {
                    bool invisible = false;
                    if (ver.delete_ts == INVALID_TS) {
                        invisible = true;
                    } else if (ver.delete_ts >= start_ts || active_at_begin.count(ver.deleted_by)) {
                        invisible = true;
                    }
                    if (invisible) writers.insert(ver.deleted_by);
                }
            }
        }
        return writers;
    }

private:
    bool is_active_nolock(txn_id_t txn_id) const {
        std::lock_guard<std::mutex> lock(latch_);
        return active_txns_.count(txn_id) > 0;
    }

    mutable std::mutex latch_;
    std::atomic<timestamp_t> next_ts_;
    std::atomic<size_t> total_version_count_;  // 版本链总条目数，用于快速跳过无版本记录
    std::set<txn_id_t> active_txns_;
    std::set<txn_id_t> aborting_txns_;  // 正在 aborting 的事务（冲突检测时视为不活跃）
    std::unordered_map<txn_id_t, timestamp_t> txn_start_ts_;  // 活跃事务 start_ts 映射

    std::map<std::string, std::map<Rid, std::vector<RecordVersion>, RidCompare>> version_store_;
    // 反向索引：txn_id �?[(tab_name, rid)]，供 commit_versions 快速定�?
    std::unordered_map<txn_id_t, std::vector<std::pair<std::string, Rid>>> txn_versions_;
    // 删除索引：tab_name �?被标记删除过�?rid 集合（供补充扫描快速定位物理缺失记录）
    std::map<std::string, std::set<Rid, RidCompare>> deleted_rids_;
    mutable std::mutex version_latch_;
};
