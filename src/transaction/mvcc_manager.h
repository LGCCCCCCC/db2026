/*
 * MVCC 版本管理器（简化可靠版本）
 *
 * 设计原则：
 *   - 版本链按时间追加（旧→新）
 *   - 每个版本有 txn_id（创建者）、begin_ts（提交时设置）、is_deleted 标志
 *   - 可见性：对事务 T(start_ts=S)，版本 V 可见当且仅当：
 *       V.creator == T.txn_id（自己写的）
 *       OR  (V.begin_ts != INVALID_TS  AND  V.begin_ts < S
 *            AND  V.creator 不在 T.active_at_begin)
 *   - 写写冲突：最新版本由活跃事务创建 OR 在 T.start_ts 之后才提交
 *
 * 时间戳语义（begin 和 commit 都用 alloc_commit_ts() 分配独立递增值）：
 *   begin 分配 start_ts，commit 分配 commit_ts。
 *   只要 begin 在 commit 之前，就有 commit_ts > start_ts，
 *   即 begin_ts < start_ts 严格等价于"在本事务快照之前已提交"。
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

/* 单个记录版本 */
struct RecordVersion {
    RmRecord    data;       // 版本数据；is_deleted==true 时为空（size=0）
    timestamp_t begin_ts;   // 提交时间戳；未提交 = INVALID_TS
    txn_id_t    creator;    // 创建此版本的事务
    bool        is_deleted; // true = 逻辑删除版本

    /* 默认构造：data(0) 避免野指针 */
    RecordVersion()
        : data(0), begin_ts(INVALID_TS),
          creator(INVALID_TXN_ID), is_deleted(false) {}

    RecordVersion(const RmRecord& d, txn_id_t cr, bool del = false)
        : data(d), begin_ts(INVALID_TS), creator(cr), is_deleted(del) {}
};

/* Rid 比较器 */
struct RidCompare {
    bool operator()(const Rid& a, const Rid& b) const {
        if (a.page_no != b.page_no) return a.page_no < b.page_no;
        return a.slot_no < b.slot_no;
    }
};

class MvccManager {
public:
    MvccManager() : next_ts_(1) {}

    /* ===== 时间戳 ===== */
    timestamp_t get_current_ts() const { return next_ts_.load(); }
    timestamp_t alloc_commit_ts() { return next_ts_.fetch_add(1); }

    /* ===== 活跃事务 ===== */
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

    /* ===== 版本链操作 ===== */

    /**
     * INSERT：追加未提交的新版本。
     */
    void create_version(const std::string& tab, const Rid& rid,
                        const RmRecord& data, txn_id_t txn_id) {
        std::lock_guard<std::mutex> lk(ver_latch_);
        ver_store_[tab][rid].emplace_back(data, txn_id, false);
    }

    /**
     * DELETE / UPDATE 前调用：检查写写冲突，并在版本链追加逻辑删除版本。
     * old_rec：旧记录数据，用于保存快照（可为 nullptr）。
     * 返回 false = 写写冲突，调用方必须 abort 当前事务。
     */
    bool mark_delete(const std::string& tab, const Rid& rid,
                     txn_id_t txn_id, timestamp_t start_ts,
                     const std::set<txn_id_t>& active_at_begin,
                     const RmRecord* old_rec = nullptr) {
        std::lock_guard<std::mutex> lk(ver_latch_);
        auto& chain = ver_store_[tab][rid];

        /* 找到当前"最新可写版本"并做冲突检测 */
        /* 从后往前，跳过已被其他事务删除（且已提交）的版本 */
        for (int i = (int)chain.size() - 1; i >= 0; i--) {
            auto& v = chain[i];

            /* 如果这个版本是当前事务自己创建的逻辑删除，不该是"最新可写版本"——
               说明记录已被本事务删过，不应再删；直接 break 出去走"无版本"路径 */
            if (v.creator == txn_id && v.is_deleted) {
                break;  // fall through to "no valid version" path
            }

            /* 如果是其他事务创建的逻辑删除版本 */
            if (v.is_deleted && v.creator != txn_id) {
                bool del_active = is_active_nolock(v.creator);
                if (del_active) return false;  // 其他事务正在删除 → 写写冲突
                /* 已提交的删除 → 跳过（记录已不存在，无可写版本） */
                break;
            }

            /* 普通版本（非逻辑删除） */
            if (v.creator == txn_id) {
                /* 自己创建的，可以直接覆盖/删除 */
                /* 追加逻辑删除版本 */
                RecordVersion del_ver;
                del_ver.creator    = txn_id;
                del_ver.is_deleted = true;
                chain.push_back(std::move(del_ver));
                return true;
            }

            /* 其他事务创建的普通版本 */
            if (is_active_nolock(v.creator)) {
                /* 另一个活跃事务创建，未提交 → 写写冲突 */
                return false;
            }
            /* 已提交版本：检查是否在本事务开始之后提交 */
            if (v.begin_ts == INVALID_TS) {
                /* 未提交（不该到这里，上面已处理活跃事务）→ 冲突 */
                return false;
            }
            if (v.begin_ts >= start_ts) {
                /* 在本事务开始之后提交 → 冲突 */
                return false;
            }
            if (active_at_begin.count(v.creator) && !is_active_nolock(v.creator)) {
                /* 开始时活跃，后来提交了 → 冲突 */
                return false;
            }
            /* 无冲突，追加逻辑删除版本 */
            RecordVersion del_ver;
            del_ver.creator    = txn_id;
            del_ver.is_deleted = true;
            chain.push_back(std::move(del_ver));
            return true;
        }

        /* 版本链为空，或找不到可写版本（记录是纯物理记录，没进过版本链） */
        /* 保存旧数据快照（begin_ts=0 表示比所有事务都早），再追加逻辑删除 */
        if (old_rec != nullptr) {
            RecordVersion snap(*old_rec, INVALID_TXN_ID, false);
            snap.begin_ts = 0;  // 预设为"在所有事务之前"
            chain.push_back(std::move(snap));
        }
        RecordVersion del_ver;
        del_ver.creator    = txn_id;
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
                }
            }
        }
    }

    /**
     * ABORT：移除事务创建的所有版本（版本链回退）。
     */
    void abort_versions(txn_id_t txn_id) {
        std::lock_guard<std::mutex> lk(ver_latch_);
        for (auto& [tab, rid_map] : ver_store_) {
            for (auto& [rid, chain] : rid_map) {
                chain.erase(
                    std::remove_if(chain.begin(), chain.end(),
                        [txn_id](const RecordVersion& v) {
                            return v.creator == txn_id;
                        }),
                    chain.end());
            }
        }
    }

    /* ===== 可见性查询 ===== */

    /**
     * 获取对事务 T 可见的版本。
     * 返回：
     *   0  = 无版本链信息，应从物理文件读
     *   1  = 找到可见版本，数据在 out_record
     *  -1  = 版本链存在，但记录对 T 不可见（已被删除）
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

        /* 从最新版本向旧版本遍历，找第一个对 T 可见的版本 */
        for (int i = (int)chain.size() - 1; i >= 0; i--) {
            const auto& v = chain[i];
            if (!version_visible(v, txn_id, start_ts, active_at_begin)) {
                continue;
            }
            /* 版本对 T 可见 */
            if (v.is_deleted) {
                return -1;  // 记录被删除
            }
            out_record = std::make_unique<RmRecord>(v.data);
            return 1;
        }

        /*
         * 没找到可见版本。
         * 如果版本链全是"比 start_ts 更新"的版本（快照之后才提交），
         * 那说明该记录在本事务的快照时刻处于版本链存在之前的状态——
         * 应 fallback 到物理文件读取。
         * 判断条件：版本链里最老的版本的 begin_ts >= start_ts（或未提交），
         * 表示所有版本都在快照之后。
         */
        bool all_newer = true;
        for (const auto& v : chain) {
            if (v.creator == txn_id) { all_newer = false; break; }
            if (v.begin_ts == INVALID_TS) continue;  // 未提交，视为"更新"
            if (v.begin_ts < start_ts && !active_at_begin.count(v.creator)) {
                all_newer = false;
                break;
            }
        }
        if (all_newer) {
            // 所有版本都比快照新：应看到版本链建立之前的状态
            // 如果版本链第一个版本是 snap（begin_ts=0, creator=INVALID），
            // 说明存在初始数据，但已被删除或被本链覆盖。
            // 返回 0 让调用方从物理文件读
            // 特殊情况：若有 snap（begin_ts=0）需要直接返回它
            for (const auto& v : chain) {
                if (v.creator == INVALID_TXN_ID && v.begin_ts == 0) {
                    if (v.is_deleted) return -1;
                    out_record = std::make_unique<RmRecord>(v.data);
                    return 1;
                }
            }
            return 0;
        }

        return -1;
    }

    bool is_visible(const std::string& tab, const Rid& rid,
                    txn_id_t txn_id, timestamp_t start_ts,
                    const std::set<txn_id_t>& active_at_begin) const {
        std::unique_ptr<RmRecord> dummy;
        return get_visible_version(tab, rid, txn_id, start_ts, active_at_begin, dummy) == 1;
    }

    /**
     * 返回对 txn_id 快照不可见的写入者（用于 SSI 读端依赖检测）。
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
            if (v.creator == INVALID_TXN_ID || v.creator == txn_id) continue;
            if (!version_visible(v, txn_id, start_ts, active_at_begin)) {
                result.insert(v.creator);
            }
        }
        return result;
    }

    /**
     * 返回某张表上对 txn_id 快照不可见的写入者（粗粒度，用于谓词读依赖）。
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
                if (v.creator == INVALID_TXN_ID || v.creator == txn_id) continue;
                if (!version_visible(v, txn_id, start_ts, active_at_begin)) {
                    result.insert(v.creator);
                }
            }
        }
        return result;
    }

private:
    bool is_active_nolock(txn_id_t id) const {
        std::lock_guard<std::mutex> lk(latch_);
        return active_txns_.count(id) > 0;
    }

    /**
     * 判断版本 v 是否对事务 T 可见。
     * 规则：
     *   1. v.creator == txn_id  → 始终可见（自己写的）
     *   2. v.creator == INVALID_TXN_ID，v.begin_ts==0  → 始终可见（初始快照）
     *   3. v.begin_ts == INVALID_TS  → 未提交，不可见（防脏读）
     *   4. v.begin_ts >= start_ts  → 在快照之后提交，不可见
     *   5. v.creator 在 active_at_begin 中  → 快照时仍活跃，不可见
     *   6. 其他  → 可见
     */
    bool version_visible(const RecordVersion& v,
                         txn_id_t txn_id, timestamp_t start_ts,
                         const std::set<txn_id_t>& active_at_begin) const {
        if (v.creator == txn_id) return true;
        if (v.creator == INVALID_TXN_ID) {
            // 初始快照版本：begin_ts=0 始终可见
            return (v.begin_ts == 0);
        }
        if (v.begin_ts == INVALID_TS) return false;   // 未提交
        if (v.begin_ts >= start_ts)   return false;   // 快照之后提交
        if (active_at_begin.count(v.creator)) return false;  // 快照时仍活跃
        return true;
    }

    mutable std::mutex latch_;       // 保护 active_txns_
    mutable std::mutex ver_latch_;   // 保护 ver_store_
    std::atomic<timestamp_t> next_ts_;
    std::set<txn_id_t> active_txns_;
    std::map<std::string, std::map<Rid, std::vector<RecordVersion>, RidCompare>> ver_store_;
};
