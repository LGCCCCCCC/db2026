/* MVCC 版本管理器
 *
 * 设计思路：
 *   每条逻辑记录维护一条版本链（vector，按时间顺序从旧到新追加）。
 *   每个版本描述"从何时起该记录是什么值"：
 *
 *   struct Version {
 *       RmRecord  data;         // 该版本的数据
 *       timestamp_t begin_ts;   // 该版本从何时开始生效
 *                               //   - 未提交时 = INVALID_TS（用 txn_id 标识）
 *                               //   - 提交后 = commit_ts
 *       timestamp_t end_ts;     // 该版本在何时被下一版本取代（INVALID_TS=当前最新）
 *       txn_id_t    creator;    // 创建该版本的事务
 *       bool        is_deleted; // true = 该版本表示"记录不存在"（逻辑删除）
 *   };
 *
 * 可见性规则（MVCC 事务级快照）：
 *   事务 T（start_ts = S，active_at_begin = A）读某条记录时：
 *   遍历版本链（从新到旧），找第一个满足下列条件的版本：
 *
 *   1. 版本对 T 可见（begin 条件）：
 *      a. creator == T.txn_id                     → 自己写的，始终可见
 *      b. begin_ts <= S && creator 不在 A 中       → 快照前已提交
 *
 *   2. 版本未被 T 无法感知的操作删除（end 条件）：
 *      a. end_ts == INVALID_TS && creator_del 不是 T 或 T 看不到删除  → 仍有效
 *      其中"T 看不到删除"= 删除事务 D 未提交，或 D 的 end_ts > S，或 D 在 A 中
 *
 * 写写冲突：
 *   事务 T 想写记录 R 时，检查 R 的最新版本：
 *   - 若最新版本的 creator 是其他活跃事务（未提交） → 冲突
 *   - 若最新版本在 T.start_ts 之后才提交（begin_ts > S，或 creator 在 A 中且已提交）→ 冲突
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

// 单个记录版本
struct RecordVersion {
    RmRecord    data;           // 版本数据（is_deleted=true 时为空，size=0）
    timestamp_t begin_ts;       // 生效时间戳；未提交时 = INVALID_TS
    txn_id_t    creator;        // 创建此版本的事务
    bool        is_deleted;     // true = 逻辑删除版本（记录不存在）

    txn_id_t    deleted_by;     // 使此版本过期的事务
    timestamp_t delete_ts;      // 使此版本过期的提交时间戳（INVALID_TS=未提交/未删除）

    // 默认构造：用 size=0 初始化 RmRecord，避免野指针
    RecordVersion()
        : data(0),
          begin_ts(INVALID_TS), creator(INVALID_TXN_ID),
          is_deleted(false), deleted_by(INVALID_TXN_ID), delete_ts(INVALID_TS) {}

    RecordVersion(const RmRecord& d, txn_id_t cr, timestamp_t bts = INVALID_TS, bool del = false)
        : data(d), begin_ts(bts), creator(cr),
          is_deleted(del), deleted_by(INVALID_TXN_ID), delete_ts(INVALID_TS) {}
};

// Rid 比较器
struct RidCompare {
    bool operator()(const Rid& a, const Rid& b) const {
        if (a.page_no != b.page_no) return a.page_no < b.page_no;
        return a.slot_no < b.slot_no;
    }
};

class MvccManager {
public:
    MvccManager() : next_ts_(1) {}

    // ========== 时间戳 ==========

    timestamp_t get_current_ts() const { return next_ts_.load(); }

    timestamp_t alloc_commit_ts() { return next_ts_.fetch_add(1); }

    // ========== 活跃事务 ==========

    void add_active_txn(txn_id_t id) {
        std::lock_guard<std::mutex> lk(latch_);
        active_txns_.insert(id);
    }

    void remove_active_txn(txn_id_t id) {
        std::lock_guard<std::mutex> lk(latch_);
        active_txns_.erase(id);
    }

    bool is_txn_active(txn_id_t id) const {
        std::lock_guard<std::mutex> lk(latch_);
        return active_txns_.count(id) > 0;
    }

    std::set<txn_id_t> get_active_txns_snapshot() {
        std::lock_guard<std::mutex> lk(latch_);
        return active_txns_;
    }

    // ========== 版本链操作 ==========

    /**
     * INSERT：在版本链末尾追加一个新的未提交版本。
     */
    void create_version(const std::string& tab, const Rid& rid,
                        const RmRecord& data, txn_id_t txn_id) {
        std::lock_guard<std::mutex> lk(ver_latch_);
        RecordVersion v(data, txn_id);  // begin_ts = INVALID_TS（未提交）
        ver_store_[tab][rid].push_back(std::move(v));
    }

    /**
     * DELETE / UPDATE（旧版本标记）：
     *   在版本链末尾追加一个"逻辑删除"版本，同时在前一个有效版本上标记 deleted_by。
     *   调用前需传入旧记录数据（old_rec），以便其他事务仍能读取旧版本。
     *
     * 返回 false = 写写冲突，调用方必须 abort。
     */
    bool mark_delete(const std::string& tab, const Rid& rid,
                     txn_id_t txn_id, timestamp_t start_ts,
                     const std::set<txn_id_t>& active_at_begin,
                     const RmRecord* old_rec = nullptr) {
        std::lock_guard<std::mutex> lk(ver_latch_);
        auto& chain = ver_store_[tab][rid];

        // ---- 找到当前"最新有效版本"并检查写写冲突 ----
        // 从后往前找最新的未被删除的版本（即 deleted_by == INVALID）
        // 或找最后一个版本（代表当前记录状态）
        int latest_idx = -1;
        for (int i = (int)chain.size() - 1; i >= 0; i--) {
            // 跳过已被其他事务（已提交）删除的版本，它们不再是"当前版本"
            auto& v = chain[i];
            if (v.deleted_by != INVALID_TXN_ID && v.deleted_by != txn_id) {
                bool del_active = is_active_nolock(v.deleted_by);
                if (del_active) {
                    // 其他活跃事务已标记删除此版本 → 写写冲突
                    return false;
                }
                // 已提交的删除 → 跳过，继续往前找
                continue;
            }
            latest_idx = i;
            break;
        }

        if (latest_idx == -1) {
            // 版本链为空或全被已提交删除 → 视为老记录，直接允许（追加删除版本）
            if (old_rec) {
                // 追加一个"历史快照版本"（begin_ts=0，所有事务可见）
                RecordVersion snap(*old_rec, INVALID_TXN_ID, 0, false);
                snap.deleted_by = txn_id;
                chain.push_back(std::move(snap));
            }
            // 再追加当前事务的逻辑删除版本（占位，表示记录被删除）
            RecordVersion del_ver;
            del_ver.creator = txn_id;
            del_ver.is_deleted = true;
            chain.push_back(std::move(del_ver));
            return true;
        }

        auto& cur = chain[latest_idx];

        // ---- 冲突检查 ----
        if (cur.creator == txn_id) {
            // 自己的版本，直接标记删除
            cur.deleted_by = txn_id;
            // 追加逻辑删除版本
            RecordVersion del_ver;
            del_ver.creator = txn_id;
            del_ver.is_deleted = true;
            chain.push_back(std::move(del_ver));
            return true;
        }

        // 其他事务的版本
        if (cur.creator != INVALID_TXN_ID && is_active_nolock(cur.creator)) {
            // 另一个活跃事务创建，未提交 → 写写冲突
            return false;
        }

        // 检查是否在本事务开始后才提交
        if (cur.begin_ts == INVALID_TS) {
            return false;
        }
        // begin_ts == 0：snap 版本，不算冲突
        if (cur.begin_ts != 0 && cur.begin_ts >= start_ts) {
            // 在本事务 start_ts 时刻或之后提交 → 冲突
            return false;
        }
        if (cur.creator != INVALID_TXN_ID && active_at_begin.count(cur.creator)) {
            // 该事务在本事务开始时还活跃，后来提交了 → 冲突
            // （需确认该事务确实已提交）
            if (!is_active_nolock(cur.creator)) {
                return false;
            }
        }

        // ---- 无冲突，执行标记 ----
        // 1. 在 latest_idx 版本上记录 deleted_by
        cur.deleted_by = txn_id;
        // 2. 追加逻辑删除版本
        RecordVersion del_ver;
        del_ver.creator = txn_id;
        del_ver.is_deleted = true;
        chain.push_back(std::move(del_ver));
        return true;
    }

    /**
     * COMMIT：将事务的所有未提交版本打上 commit_ts。
     */
    void commit_versions(txn_id_t txn_id, timestamp_t commit_ts) {
        std::lock_guard<std::mutex> lk(ver_latch_);
        for (auto& [tab, rid_map] : ver_store_) {
            for (auto& [rid, chain] : rid_map) {
                for (auto& v : chain) {
                    if (v.creator == txn_id && v.begin_ts == INVALID_TS) {
                        v.begin_ts = commit_ts;
                    }
                    if (v.deleted_by == txn_id && v.delete_ts == INVALID_TS) {
                        v.delete_ts = commit_ts;
                    }
                }
            }
        }
    }

    /**
     * ABORT：清除事务的所有版本痕迹。
     *   - 移除该事务创建的版本（is_deleted 或普通版本）
     *   - 清除该事务在其他版本上的 deleted_by 标记
     */
    void abort_versions(txn_id_t txn_id) {
        std::lock_guard<std::mutex> lk(ver_latch_);
        for (auto& [tab, rid_map] : ver_store_) {
            for (auto& [rid, chain] : rid_map) {
                // 移除该事务创建的版本
                chain.erase(std::remove_if(chain.begin(), chain.end(),
                    [txn_id](const RecordVersion& v) { return v.creator == txn_id; }),
                    chain.end());
                // 清除该事务对其他版本的删除标记
                for (auto& v : chain) {
                    if (v.deleted_by == txn_id) {
                        v.deleted_by = INVALID_TXN_ID;
                        v.delete_ts  = INVALID_TS;
                    }
                }
            }
        }
    }

    // ========== 可见性查询 ==========

    /**
     * 获取对事务 T（txn_id, start_ts, active_at_begin）可见的记录版本。
     *
     * 返回值：
     *   0  = 版本链为空（从物理文件读）
     *   1  = 找到可见版本，数据在 out_record
     *  -1  = 找到版本链但记录对 T 不可见（已被删除或快照之外）
     */
    int get_visible_version(const std::string& tab, const Rid& rid,
                            txn_id_t txn_id, timestamp_t start_ts,
                            const std::set<txn_id_t>& active_at_begin,
                            std::unique_ptr<RmRecord>& out_record) const {
        std::lock_guard<std::mutex> lk(ver_latch_);
        auto it = ver_store_.find(tab);
        if (it == ver_store_.end()) return 0;
        auto rit = it->second.find(rid);
        if (rit == it->second.end()) return 0;
        const auto& chain = rit->second;
        if (chain.empty()) return 0;

        // 从最新版本向旧版本遍历
        for (int i = (int)chain.size() - 1; i >= 0; i--) {
            const auto& v = chain[i];

            // --- 步骤1：判断本版本的"创建"对 T 是否可见 ---
            bool create_visible = version_created_visible(v, txn_id, start_ts, active_at_begin);
            if (!create_visible) continue;

            // --- 步骤2：如果是逻辑删除版本，表示记录不存在 ---
            if (v.is_deleted) {
                return -1;  // 记录已被删除，对 T 不可见
            }

            // --- 步骤3：检查该版本是否已被某次"删除操作"取代 ---
            // 即 deleted_by 所代表的"后继版本"对 T 是否可见
            if (v.deleted_by == INVALID_TXN_ID) {
                // 未被任何事务标记删除 → 该版本仍然有效
                out_record = std::make_unique<RmRecord>(v.data);
                return 1;
            }
            if (v.deleted_by == txn_id) {
                // 被 T 自己标记删除 → 从 T 的角度看，后面会有 T 创建的逻辑删除版本
                // 继续往后找（找到的逻辑删除版本会返回 -1）
                continue;
            }
            // 被其他事务标记删除：检查该删除操作对 T 是否可见
            bool delete_visible = delete_op_visible(v, txn_id, start_ts, active_at_begin);
            if (delete_visible) {
                // 删除对 T 可见 → 继续往后找（会找到逻辑删除版本）
                continue;
            } else {
                // 删除对 T 不可见 → 该版本仍然有效
                out_record = std::make_unique<RmRecord>(v.data);
                return 1;
            }
        }

        // 没有找到可见版本
        return -1;
    }

    bool is_visible(const std::string& tab, const Rid& rid,
                    txn_id_t txn_id, timestamp_t start_ts,
                    const std::set<txn_id_t>& active_at_begin) const {
        std::unique_ptr<RmRecord> dummy;
        return get_visible_version(tab, rid, txn_id, start_ts, active_at_begin, dummy) == 1;
    }

    /**
     * 返回对 txn_id 不可见的写入者集合（用于 SSI 读端依赖检测）。
     * "不可见写入"= 在版本链上，某版本的 creator 或 deleted_by 是其他事务，
     *               且该操作对 txn_id 的快照不可见。
     */
    std::set<txn_id_t> get_invisible_writers(const std::string& tab, const Rid& rid,
                                              txn_id_t txn_id, timestamp_t start_ts,
                                              const std::set<txn_id_t>& active_at_begin) const {
        std::lock_guard<std::mutex> lk(ver_latch_);
        std::set<txn_id_t> result;
        auto it = ver_store_.find(tab);
        if (it == ver_store_.end()) return result;
        auto rit = it->second.find(rid);
        if (rit == it->second.end()) return result;

        for (const auto& v : rit->second) {
            // 检查 creator
            if (v.creator != INVALID_TXN_ID && v.creator != txn_id) {
                if (!version_created_visible_nolock(v, txn_id, start_ts, active_at_begin)) {
                    result.insert(v.creator);
                }
            }
            // 检查 deleted_by
            if (v.deleted_by != INVALID_TXN_ID && v.deleted_by != txn_id) {
                if (!delete_op_visible_nolock(v, txn_id, start_ts, active_at_begin)) {
                    // 不可见的删除操作 → 这个 deleted_by 事务是不可见的写入者
                    // 但"删除不可见"意味着该版本仍然有效，不是"写入不可见"
                    // 实际上我们只关心"写入了但快照看不到"的事务
                    // 即：begin_ts >= start_ts 或未提交
                    result.insert(v.deleted_by);
                }
            }
        }
        return result;
    }

    /**
     * 返回某张表上对 txn_id 不可见的写入者集合（粗粒度，用于谓词读依赖）。
     */
    std::set<txn_id_t> get_invisible_writers_for_table(
            const std::string& tab, txn_id_t txn_id,
            timestamp_t start_ts, const std::set<txn_id_t>& active_at_begin) const {
        std::lock_guard<std::mutex> lk(ver_latch_);
        std::set<txn_id_t> result;
        auto it = ver_store_.find(tab);
        if (it == ver_store_.end()) return result;

        for (const auto& [rid, chain] : it->second) {
            for (const auto& v : chain) {
                if (v.creator != INVALID_TXN_ID && v.creator != txn_id) {
                    if (!version_created_visible_nolock(v, txn_id, start_ts, active_at_begin)) {
                        result.insert(v.creator);
                    }
                }
                if (v.deleted_by != INVALID_TXN_ID && v.deleted_by != txn_id) {
                    if (!delete_op_visible_nolock(v, txn_id, start_ts, active_at_begin)) {
                        result.insert(v.deleted_by);
                    }
                }
            }
        }
        return result;
    }

private:
    // ---------- 内部辅助 ----------

    bool is_active_nolock(txn_id_t id) const {
        std::lock_guard<std::mutex> lk(latch_);
        return active_txns_.count(id) > 0;
    }

    /**
     * 判断版本 v 的"创建"对事务 T 是否可见。
     * 需要在持有 ver_latch_ 的情况下调用（不获取 latch_）。
     */
    bool version_created_visible(const RecordVersion& v,
                                  txn_id_t txn_id, timestamp_t start_ts,
                                  const std::set<txn_id_t>& active_at_begin) const {
        if (v.creator == txn_id) return true;
        if (v.creator == INVALID_TXN_ID) {
            // snap 版本（begin_ts=0）对所有事务可见
            return (v.begin_ts != INVALID_TS);
        }
        if (v.begin_ts == INVALID_TS) return false;     // 未提交
        if (v.begin_ts >= start_ts) return false;       // 在 start_ts 时刻或之后提交 → 不可见
        if (active_at_begin.count(v.creator)) return false;
        return true;
    }

    bool version_created_visible_nolock(const RecordVersion& v,
                                         txn_id_t txn_id, timestamp_t start_ts,
                                         const std::set<txn_id_t>& active_at_begin) const {
        return version_created_visible(v, txn_id, start_ts, active_at_begin);
    }

    bool delete_op_visible(const RecordVersion& v,
                            txn_id_t txn_id, timestamp_t start_ts,
                            const std::set<txn_id_t>& active_at_begin) const {
        if (v.deleted_by == INVALID_TXN_ID) return false;
        if (v.deleted_by == txn_id) return true;
        if (v.delete_ts == INVALID_TS) return false;
        if (v.delete_ts >= start_ts) return false;      // 删除在 start_ts 时刻或之后提交 → 不可见
        if (active_at_begin.count(v.deleted_by)) return false;
        return true;
    }

    bool delete_op_visible_nolock(const RecordVersion& v,
                                   txn_id_t txn_id, timestamp_t start_ts,
                                   const std::set<txn_id_t>& active_at_begin) const {
        return delete_op_visible(v, txn_id, start_ts, active_at_begin);
    }

    mutable std::mutex latch_;          // 保护 active_txns_
    mutable std::mutex ver_latch_;      // 保护 ver_store_
    std::atomic<timestamp_t> next_ts_;
    std::set<txn_id_t> active_txns_;

    // tab → (rid → version_chain)
    std::map<std::string,
             std::map<Rid, std::vector<RecordVersion>, RidCompare>> ver_store_;
};
