/* MVCC 版本管理器
 * 管理记录的多版本，支持快照读、写写冲突检测
 * 
 * 可见性规则（事务级快照隔离）：
 *   对事务T，某条记录的可见版本是满足 commit_ts <= T.start_ts 的最新已提交版本，
 *   再叠加 T 自己当前事务内尚未提交的写入。
 */

#pragma once

#include <map>
#include <vector>
#include <set>
#include <mutex>
#include <atomic>
#include <memory>
#include <string>
#include <algorithm>

#include "common/config.h"
#include "record/rm_defs.h"
#include "defs.h"

// 记录版本
struct RecordVersion {
    RmRecord data;              // 记录数据（对于 DELETE 标记版本，data 为旧记录的拷贝）
    timestamp_t create_ts;      // 创建时间戳 (提交后设置；未提交时=INVALID_TS)
    timestamp_t delete_ts;      // 删除时间戳 (INVALID_TS=未删除)
    txn_id_t created_by;        // 创建此版本的事务ID
    txn_id_t deleted_by;        // 标记删除此版本的事务ID (INVALID_TXN_ID=未被标记删除)
    bool is_delete_marker;      // 是否是逻辑删除标记（旧数据快照）

    RecordVersion()
        : create_ts(INVALID_TS), delete_ts(INVALID_TS),
          created_by(INVALID_TXN_ID), deleted_by(INVALID_TXN_ID),
          is_delete_marker(false) {}

    RecordVersion(const RmRecord& rec, txn_id_t creator, bool del_marker = false)
        : data(rec), create_ts(INVALID_TS), delete_ts(INVALID_TS),
          created_by(creator), deleted_by(INVALID_TXN_ID),
          is_delete_marker(del_marker) {}
};

// Rid 比较器 (用于 map 的 key)
struct RidCompare {
    bool operator()(const Rid& a, const Rid& b) const {
        if (a.page_no != b.page_no) return a.page_no < b.page_no;
        return a.slot_no < b.slot_no;
    }
};

class MvccManager {
public:
    MvccManager() : next_ts_(1) {}

    // ========== 时间戳管理 ==========

    // 获取当前时间戳（用于事务 begin 时的快照）
    timestamp_t get_current_ts() {
        return next_ts_.load();
    }

    // 分配新的提交时间戳（原子递增）
    timestamp_t alloc_commit_ts() {
        return next_ts_.fetch_add(1);
    }

    // ========== 活跃事务管理 ==========

    void add_active_txn(txn_id_t txn_id) {
        std::lock_guard<std::mutex> lock(latch_);
        active_txns_.insert(txn_id);
    }

    void remove_active_txn(txn_id_t txn_id) {
        std::lock_guard<std::mutex> lock(latch_);
        active_txns_.erase(txn_id);
    }

    bool is_txn_active(txn_id_t txn_id) const {
        std::lock_guard<std::mutex> lock(latch_);
        return active_txns_.count(txn_id) > 0;
    }

    // 获取当前活跃事务集合的快照（BEGIN 时调用）
    std::set<txn_id_t> get_active_txns_snapshot() {
        std::lock_guard<std::mutex> lock(latch_);
        return active_txns_;
    }

    // ========== 版本链管理 ==========

    /**
     * INSERT: 创建新版本
     * 在物理插入完成后调用，将记录数据注册到版本链。
     */
    void create_version(const std::string& tab_name, const Rid& rid,
                        const RmRecord& data, txn_id_t txn_id) {
        std::lock_guard<std::mutex> lock(version_latch_);
        RecordVersion ver(data, txn_id, false);
        version_store_[tab_name][rid].push_back(ver);
    }

    /**
     * DELETE / UPDATE 前：标记旧版本被当前事务删除，同时保存旧数据快照（用于多版本读）。
     * 
     * 返回 true  = 成功（无冲突）
     * 返回 false = 写写冲突，调用方需 abort 当前事务
     *
     * 写写冲突规则：
     *   1. 另一个活跃（未提交）事务已经修改（or 删除）了该记录 → 冲突
     *   2. 该记录在当前事务开始之后已被其他事务提交修改 → 冲突（基于旧快照写）
     */
    bool mark_delete(const std::string& tab_name, const Rid& rid,
                     txn_id_t txn_id, timestamp_t start_ts,
                     const std::set<txn_id_t>& active_at_begin,
                     const RmRecord* old_data = nullptr) {
        std::lock_guard<std::mutex> lock(version_latch_);
        auto& versions = version_store_[tab_name][rid];

        // ----- 情形1：版本链为空，说明是事务开始前就存在的老记录 -----
        // 直接把旧数据保存为 delete_marker，供快照读使用
        if (versions.empty()) {
            if (old_data != nullptr) {
                // 保存旧版本数据，create_ts=0 表示在所有事务之前已存在
                RecordVersion snap(*old_data, INVALID_TXN_ID, true);
                snap.create_ts = 0;
                snap.deleted_by = txn_id;
                versions.push_back(snap);
            }
            return true;
        }

        // ----- 情形2：检查最新版本（版本链最后一个非删除版本）-----
        for (int i = (int)versions.size() - 1; i >= 0; i--) {
            auto& ver = versions[i];

            // 跳过已由其他已提交事务物理删除的版本
            if (ver.deleted_by != INVALID_TXN_ID && ver.deleted_by != txn_id) {
                bool other_active = is_txn_active_nolock(ver.deleted_by);
                if (other_active) {
                    // 另一个活跃事务已经在修改/删除该版本 → 写写冲突
                    return false;
                }
                // 已提交的删除，继续向下寻找更早的版本
                continue;
            }

            // 找到当前"最新有效版本"
            if (ver.created_by == txn_id) {
                // 自己创建的版本，可以直接标记删除
                ver.deleted_by = txn_id;
                return true;
            }

            // 其他事务创建的版本
            if (ver.created_by != INVALID_TXN_ID && is_txn_active_nolock(ver.created_by)) {
                // 由另一个活跃事务创建但未提交 → 写写冲突
                return false;
            }

            // 已提交（或初始）版本：检查是否在当前事务快照之后提交
            // create_ts == 0 表示初始记录（在所有事务之前存在），对所有事务可见
            if (ver.create_ts != INVALID_TS && ver.create_ts != 0 && ver.create_ts > start_ts) {
                // 在当前事务开始之后由其他事务提交 → 基于旧快照写，冲突
                return false;
            }

            // 兼容：检查 active_at_begin（开始时仍活跃的事务在开始后才提交）
            if (ver.created_by != INVALID_TXN_ID &&
                active_at_begin.count(ver.created_by) &&
                !is_txn_active_nolock(ver.created_by)) {
                // 该事务在当前事务开始时还活跃，随后提交了 → 冲突
                return false;
            }

            // 可以修改，保存旧数据快照
            if (old_data != nullptr && ver.create_ts != INVALID_TS) {
                // 旧数据已在版本链中，直接标记
            } else if (old_data != nullptr) {
                // 旧数据还没有独立快照版本，追加 delete_marker
                RecordVersion snap(*old_data, INVALID_TXN_ID, true);
                snap.create_ts = (ver.create_ts != INVALID_TS) ? ver.create_ts : 0;
                snap.delete_ts = INVALID_TS;
                snap.deleted_by = txn_id;
                // 在当前版本后追加 snap，然后标记当前版本
                ver.deleted_by = txn_id;
                versions.insert(versions.begin() + i, snap);
                return true;
            }
            ver.deleted_by = txn_id;
            return true;
        }

        // 如果版本链中找不到可见版本（所有版本都被其他事务删除），
        // 仍然允许本事务写（幂等情形），可能是旧物理数据
        if (old_data != nullptr) {
            RecordVersion snap(*old_data, INVALID_TXN_ID, true);
            snap.create_ts = 0;
            snap.deleted_by = txn_id;
            versions.push_back(snap);
        }
        return true;
    }

    /**
     * COMMIT: 将事务的所有未提交版本设置提交时间戳
     */
    void commit_versions(txn_id_t txn_id, timestamp_t commit_ts) {
        std::lock_guard<std::mutex> lock(version_latch_);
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

    /**
     * ABORT: 撤销事务的所有版本修改
     *   - 移除该事务创建的版本
     *   - 清除该事务对其他版本的删除标记
     */
    void abort_versions(txn_id_t txn_id) {
        std::lock_guard<std::mutex> lock(version_latch_);
        for (auto& [tab_name, rid_map] : version_store_) {
            for (auto& [rid, versions] : rid_map) {
                // 移除该事务创建的版本
                versions.erase(
                    std::remove_if(versions.begin(), versions.end(),
                        [txn_id](const RecordVersion& v) {
                            return v.created_by == txn_id && !v.is_delete_marker;
                        }),
                    versions.end());

                // 清除该事务的删除标记（包括它在 is_delete_marker 版本上打的标记）
                for (auto& ver : versions) {
                    if (ver.deleted_by == txn_id) {
                        ver.deleted_by = INVALID_TXN_ID;
                        ver.delete_ts = INVALID_TS;
                    }
                }

                // 移除该事务创建的 delete_marker 快照（created_by==INVALID 且 deleted_by 已被清）
                // 只移除专门为该事务保存的 snapshot（通过 mark_delete 追加的 snap）
                versions.erase(
                    std::remove_if(versions.begin(), versions.end(),
                        [txn_id](const RecordVersion& v) {
                            // 特殊标记：is_delete_marker && created_by==INVALID_TXN_ID 且 deleted_by==INVALID（已清）
                            // 这类版本是 mark_delete 时追加的快照，回滚后可以移除
                            // 但要注意不能移除"初始记录"类型的，通过判断：如果在版本链中出现且没有任何事务
                            // 需要它，可以移除。简化处理：只有 deleted_by 被清为 INVALID 的 delete_marker 才移除
                            return v.is_delete_marker &&
                                   v.created_by == INVALID_TXN_ID &&
                                   v.deleted_by == INVALID_TXN_ID &&
                                   v.delete_ts == INVALID_TS;
                        }),
                    versions.end());
            }
        }
    }

    // ========== 可见性判断 ==========

    /**
     * 获取对事务T可见的记录版本（MVCC 事务级快照）
     *
     * 可见条件（按优先级从高到低）：
     *   A. 该版本由事务T自己创建，且未被自己删除 → 可见（自写可见）
     *   B. 该版本由事务T自己创建，且已被自己删除 → 不可见（自删不可见）
     *   C. 该版本由其他事务创建：
     *      - create_ts <= T.start_ts 且该事务不在 active_at_begin → 已提交且在快照前 → 检查是否被删除
     *      - 否则 → 不可见
     *   D. 版本被删除（delete_ts <= T.start_ts 且删除事务不在 active_at_begin）→ 不可见
     *      版本被T自己删除 → 不可见
     *
     * @return 0=无版本链信息(从物理文件读), 1=可见(数据在out_record中), -1=不可见(已删除或快照外)
     */
    int get_visible_version(const std::string& tab_name, const Rid& rid,
                            txn_id_t txn_id, timestamp_t start_ts,
                            const std::set<txn_id_t>& active_at_begin,
                            std::unique_ptr<RmRecord>& out_record) {
        std::lock_guard<std::mutex> lock(version_latch_);
        auto it = version_store_.find(tab_name);
        if (it == version_store_.end()) {
            return 0;  // 无版本链信息，从物理文件读
        }
        auto rid_it = it->second.find(rid);
        if (rid_it == it->second.end()) {
            return 0;  // 无版本链信息
        }
        auto& versions = rid_it->second;
        if (versions.empty()) return 0;

        // 从最新版本向旧版本遍历，找到第一个对当前事务可见的版本
        for (int i = (int)versions.size() - 1; i >= 0; i--) {
            const auto& ver = versions[i];

            // ---- A/B: 自己创建的版本 ----
            if (ver.created_by == txn_id && !ver.is_delete_marker) {
                if (ver.deleted_by == INVALID_TXN_ID) {
                    // 自己创建且未删除 → 可见
                    out_record = std::make_unique<RmRecord>(ver.data);
                    return 1;
                }
                if (ver.deleted_by == txn_id) {
                    // 自己删除了自己创建的版本 → 继续找旧版本（逻辑上已不存在）
                    continue;
                }
                // 被其他事务标记删除（不可能，因为写写冲突会阻止）
                out_record = std::make_unique<RmRecord>(ver.data);
                return 1;
            }

            // ---- 跳过 delete_marker（这类版本只用于给其他事务提供旧版本数据）----
            // delete_marker 中保存的是旧数据，通过下面的逻辑判断
            if (ver.is_delete_marker) {
                // delete_marker 的可见性：
                //   - 该 marker 的 create_ts <= start_ts（该版本对本事务可见）
                //   - 且该 marker 被删除（deleted_by != INVALID）但删除未提交或提交在 start_ts 之后
                //     → 说明删除操作对本事务不可见，旧数据仍然可见
                //   - 或 deleted_by == txn_id → 本事务自己删除了它，不可见
                if (ver.deleted_by == txn_id) {
                    continue;  // 本事务删除的快照，不可见
                }

                // 检查 marker 本身是否在快照内
                bool marker_visible_create = false;
                if (ver.created_by == INVALID_TXN_ID) {
                    // 初始记录（create_ts=0），始终认为创建可见
                    marker_visible_create = (ver.create_ts <= start_ts);
                } else {
                    // 其他事务创建
                    if (ver.create_ts == INVALID_TS) {
                        marker_visible_create = false;  // 未提交
                    } else {
                        marker_visible_create = (ver.create_ts <= start_ts) &&
                                                !active_at_begin.count(ver.created_by);
                    }
                }
                if (!marker_visible_create) continue;

                // 检查 marker 上的删除是否对本事务可见
                if (ver.deleted_by == INVALID_TXN_ID) {
                    // 没有被删除（不应该出现，delete_marker 必须有 deleted_by）
                    continue;
                }
                bool delete_committed_before_snap = false;
                if (ver.delete_ts != INVALID_TS && ver.delete_ts <= start_ts &&
                    !active_at_begin.count(ver.deleted_by)) {
                    delete_committed_before_snap = true;
                }
                if (is_txn_active_nolock(ver.deleted_by)) {
                    // 删除者仍活跃（未提交） → 旧数据对本事务可见
                    out_record = std::make_unique<RmRecord>(ver.data);
                    return 1;
                }
                if (!delete_committed_before_snap) {
                    // 删除尚未在本事务快照内提交 → 旧数据对本事务可见
                    out_record = std::make_unique<RmRecord>(ver.data);
                    return 1;
                }
                // 删除在快照内已提交 → 记录已被删除，不可见
                continue;
            }

            // ---- C: 其他事务创建的普通版本 ----
            if (ver.create_ts == INVALID_TS) {
                // 未提交的版本 → 不可见（防止脏读）
                continue;
            }
            // create_ts <= start_ts 且不在 active_at_begin → 快照前已提交 → 可见
            // 注意：create_ts == start_ts 时也满足 <= 条件，表示在快照时刻已提交
            if (ver.create_ts > start_ts) {
                // 快照之后才提交 → 不可见
                continue;
            }
            if (ver.created_by != INVALID_TXN_ID && active_at_begin.count(ver.created_by)) {
                // 事务开始时该创建者还活跃 → 不可见（避免读到当时未提交数据）
                continue;
            }

            // 版本创建对本事务可见，再检查是否被删除
            if (ver.deleted_by == INVALID_TXN_ID) {
                // 未被删除 → 可见
                out_record = std::make_unique<RmRecord>(ver.data);
                return 1;
            }
            if (ver.deleted_by == txn_id) {
                // 被本事务删除 → 不可见
                return -1;
            }
            // 被其他事务删除：检查删除是否在快照内已提交
            if (ver.delete_ts == INVALID_TS) {
                // 删除未提交 → 仍然可见
                out_record = std::make_unique<RmRecord>(ver.data);
                return 1;
            }
            if (ver.delete_ts > start_ts) {
                // 删除在快照之后提交 → 仍然可见
                out_record = std::make_unique<RmRecord>(ver.data);
                return 1;
            }
            if (active_at_begin.count(ver.deleted_by)) {
                // 删除者在快照时还活跃 → 仍然可见
                out_record = std::make_unique<RmRecord>(ver.data);
                return 1;
            }
            // 删除在快照内已提交 → 不可见
            return -1;
        }

        // 版本链中没有任何对本事务可见的版本
        return -1;
    }

    /**
     * 简化版可见性检查（不返回数据）
     */
    bool is_visible(const std::string& tab_name, const Rid& rid,
                    txn_id_t txn_id, timestamp_t start_ts,
                    const std::set<txn_id_t>& active_at_begin) {
        std::unique_ptr<RmRecord> dummy;
        int result = get_visible_version(tab_name, rid, txn_id, start_ts, active_at_begin, dummy);
        return result == 1;
    }

    /**
     * 检查某条记录的最新版本是否在当前事务快照之后被其他事务修改
     * （用于 SSI 的读端依赖检测：检查快照不可见但已存在的写入）
     * 
     * 返回写入该记录的事务ID集合（这些写入对当前事务快照不可见）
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
            if (ver.is_delete_marker) {
                // 检查删除者是否对本事务不可见
                if (ver.deleted_by != INVALID_TXN_ID && ver.deleted_by != txn_id) {
                    bool invisible = false;
                    if (is_txn_active_nolock(ver.deleted_by)) {
                        invisible = true;  // 活跃（未提交）→ 快照不可见
                    } else if (ver.delete_ts != INVALID_TS &&
                               (ver.delete_ts > start_ts || active_at_begin.count(ver.deleted_by))) {
                        invisible = true;  // 快照后提交
                    }
                    if (invisible) writers.insert(ver.deleted_by);
                }
                continue;
            }
            // 普通版本：检查创建者是否对本事务不可见
            if (ver.created_by != INVALID_TXN_ID && ver.created_by != txn_id) {
                bool invisible = false;
                if (ver.create_ts == INVALID_TS) {
                    invisible = true;  // 未提交
                } else if (ver.create_ts > start_ts || active_at_begin.count(ver.created_by)) {
                    invisible = true;  // 快照后提交
                }
                if (invisible) writers.insert(ver.created_by);
            }
        }
        return writers;
    }

    /**
     * 检查某张表上是否有对本事务快照不可见的写入者
     * （粗粒度，用于谓词读的依赖检测）
     */
    std::set<txn_id_t> get_invisible_writers_for_table(
            const std::string& tab_name, txn_id_t txn_id,
            timestamp_t start_ts, const std::set<txn_id_t>& active_at_begin) {
        std::lock_guard<std::mutex> lock(version_latch_);
        std::set<txn_id_t> writers;
        auto it = version_store_.find(tab_name);
        if (it == version_store_.end()) return writers;

        for (const auto& [rid, versions] : it->second) {
            for (const auto& ver : versions) {
                txn_id_t writer = ver.is_delete_marker ? ver.deleted_by : ver.created_by;
                if (writer == INVALID_TXN_ID || writer == txn_id) continue;
                bool invisible = false;
                timestamp_t ts = ver.is_delete_marker ? ver.delete_ts : ver.create_ts;
                if (ts == INVALID_TS) {
                    invisible = true;
                } else if (ts > start_ts || active_at_begin.count(writer)) {
                    invisible = true;
                }
                if (invisible) writers.insert(writer);
            }
        }
        return writers;
    }

private:
    // 不加外层 latch_ 的 is_txn_active（在持有 version_latch_ 时调用，避免死锁）
    bool is_txn_active_nolock(txn_id_t txn_id) const {
        std::lock_guard<std::mutex> lock(latch_);
        return active_txns_.count(txn_id) > 0;
    }

    mutable std::mutex latch_;              // 保护 active_txns_
    std::atomic<timestamp_t> next_ts_;      // 下一个可用的时间戳

    std::set<txn_id_t> active_txns_;        // 活跃事务集合

    // 版本存储: table_name → (rid → version_chain)
    std::map<std::string, std::map<Rid, std::vector<RecordVersion>, RidCompare>> version_store_;
    mutable std::mutex version_latch_;      // 保护 version_store_
};
