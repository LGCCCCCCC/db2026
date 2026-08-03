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
#include "transaction/transaction.h"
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
    MvccManager() : next_ts_(1) {}

    /**
     * 判断一个空闲物理槽位 (tab_name, rid) 是否可以被新的 INSERT 安全复用。
     *
     * 【为什么需要】整个 MVCC 层用物理 Rid 作为版本链的 key，即把 Rid 当作记录的逻辑身份。
     * 但 delete_record 会立即 Bitmap::reset 释放槽位，insert_record 又总是抓第一个空闲槽，
     * 于是"删除提交 → 槽位立刻被并发 INSERT 复用"会让 Rid 身份漂移：
     * 事务 T1 删除记录 X（释放槽 R）并提交后，并发 INSERT 用槽 R 写入新记录 Y，
     * 此时"X 曾存在于 R 且被删除"这一事实通过 Rid 不再可追溯 ——
     * 旧快照事务 T2 的 DELETE X 会因 is_present(R)==true 被 get_visible_absent_records 跳过，
     * 既读不到 X，也不会调用 mark_delete，从而漏判本应成立的跨事务写写冲突。
     * 在 TPC-C 下表现为 Delivery 重复领取同一笔已配送订单（双重配送）。
     *
     * 【安全条件】版本链不存在，或链上所有版本都在当前水位（最老活跃事务的 start_ts）
     * 之前完全稳定 —— 即该链对所有活跃事务都不可见，无人再依赖它区分身份。
     * 满足条件时顺带清理该槽位的版本链及 deleted_rids_/dirty_rids_ 登记，
     * 使复用后的新插入从一条干净的链开始。
     *
     * 【锁序】调用方（insert_record）已持有 RmFileHandle::latch_，本函数再加 version_latch_，
     * 内部 get_min_active_start_ts() 再加 latch_。即 RM.latch_ → version_latch_ → latch_，
     * 与 mark_delete / check_insert_conflict 的 version_latch_ → latch_ 一致。
     * 为此 get_visible_absent_records / get_visible_updated_records 已改为两阶段，
     * 不再在持 version_latch_ 时回调 is_present()（那会锁 RM.latch_ 形成反向锁序死锁）。
     *
     * @return true = 可安全复用；false = 仍有活跃快照依赖该槽位的版本链，必须跳过
     */
    bool is_rid_reusable(const std::string& tab_name, const Rid& rid) {
        std::lock_guard<std::mutex> lock(version_latch_);
        auto tab_it = version_store_.find(tab_name);
        if (tab_it == version_store_.end()) return true;  // 本表无版本信息，安全
        auto rid_it = tab_it->second.find(rid);
        if (rid_it == tab_it->second.end() || rid_it->second.empty()) return true;  // 无版本链，安全

        // 水位：所有活跃事务中最小的 start_ts。无活跃事务时任何已提交链都不再被需要。
        timestamp_t watermark = get_min_active_start_ts();
        if (watermark != INVALID_TS && !chain_all_settled_before(rid_it->second, watermark)) {
            return false;  // 仍有活跃快照需要这条链来识别该 Rid 的身份，禁止复用
        }

        // 该版本链对所有活跃事务均不可见：清理后复用
        tab_it->second.erase(rid_it);
        auto di = deleted_rids_.find(tab_name);
        if (di != deleted_rids_.end()) {
            di->second.erase(rid);
            if (di->second.empty()) deleted_rids_.erase(di);
        }
        auto dri = dirty_rids_.find(tab_name);
        if (dri != dirty_rids_.end()) {
            dri->second.erase(rid);
            if (dri->second.empty()) dirty_rids_.erase(dri);
        }
        return true;
    }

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

    // 语句级快照刷新（SI 显式事务）：把事务快照推进到"当前时间戳 + 当前活跃集"。
    //
    // 为什么需要：BEGIN 批里分配的快照（begin() 仅读取 next_ts_ 当前值、不递增）在多语句
    // 排队等待全局执行锁 g_execute_mutex 期间已过时——排队时并发事务持续提交、next_ts_ 推进。
    // 过时快照下，热点行（warehouse/district）UPDATE 的 mark_delete 会把"快照之后提交"的
    // 版本误判为 WW 冲突而 abort 风暴（原版 tpcc-tester 实测成功率 ~1%、TPS 3.5）。
    // 在每条语句真正开始执行（已取得 g_execute_mutex、位于队首）时刷新：
    //   - 语句内读到的是最新已提交数据（RMW 如 w_ytd = w_ytd + $1 基于最新值求值，不丢更新）；
    //   - 写写冲突只针对 in-flight 未提交写者（真并发写），已提交版本不再触发冲突。
    // 锁序：仅取 latch_（同 add_active_txn_with_ts），不取 version_latch_，与
    // mark_delete/commit_versions 的 version_latch_ → latch_ 顺序不冲突。
    void refresh_snapshot(Transaction *txn) {
        if (txn == nullptr) return;
        std::lock_guard<std::mutex> lock(latch_);
        txn->set_start_ts(next_ts_.load());
        txn->set_active_at_begin(active_txns_);
        txn_start_ts_[txn->get_transaction_id()] = txn->get_start_ts();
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

    // 判断一条版本链是否"完全稳定"：所有版本都在给定水位(watermark)之前提交，
    // 且不存在未提交的创建/删除、也不存在 >= 水位的近期提交。
    // 稳定的版本链对【所有】当前活跃事务的可见结果完全一致（都等于物理最新已提交数据），
    // 因此无需再做补充扫描（既不会漏读被并发 UPDATE 移动索引键的记录，
    // 也不会漏读被并发 DELETE 的记录）。用于跳过海量"历史静止行"（如批量装载后从未被
    // 并发事务触碰的行），把补充扫描的代价从 O(表全量) 降到 O(近期被写入的行)。
    // watermark 应为当前所有活跃事务 start_ts 的最小值（get_min_active_start_ts）。
    static bool chain_all_settled_before(const std::vector<RecordVersion>& versions,
                                         timestamp_t watermark) {
        for (const auto& ver : versions) {
            // 未提交的创建：可能是并发事务的写入，不能跳过
            if (ver.create_ts == INVALID_TS) return false;
            // 近期提交的创建（>= 水位）：可能对部分活跃事务不可见，不能跳过
            // create_ts == 0 是"先于所有事务存在"的占位，视为最旧，安全
            if (ver.create_ts != 0 && ver.create_ts >= watermark) return false;
            // 删除标记
            if (ver.deleted_by != INVALID_TXN_ID) {
                if (ver.delete_ts == INVALID_TS) return false;      // 未提交删除
                if (ver.delete_ts >= watermark) return false;       // 近期删除
            }
        }
        return true;
    }

    // ========== 表级清理 ==========

    // 清除指定表的所有版本信息（用于 DROP TABLE�?
    void clear_table_versions(const std::string& tab_name) {
        std::lock_guard<std::mutex> lock(version_latch_);
        version_store_.erase(tab_name);
        deleted_rids_.erase(tab_name);
    }

    // ========== 版本链管�?==========

    // INSERT/UPDATE: 创建新版本，同时维护反向索引（供 commit_versions 快速定位）。
    //
    // register_dirty=false 仅用于 INSERT：新行的索引项已由 InsertExecutor 写入 B+ 树，
    // 索引流自身（get_mvcc_record → compute_visible）就能完成快照可见性判定，既不会漏读
    // 也不需要补充扫描把 MVCC 旧版本补回结果集。不登记可避免 order_line/orders/new_orders
    // 等"只插不更新"大表在持续负载下 dirty_rids_ 无界膨胀——否则每次索引扫描的补充扫描
    // 都要遍历 O(dirty) 个脏行（并持全局 version_latch_），长窗口测量中某个扫到该表的
    // EXEC_BATCH 会超过评测 60s 响应预算（表现为 RMDB-BENCHMARK-TIMEOUT）。
    //
    // UPDATE 必须登记（默认 true）：索引键可能被并发修改，旧键条目已从索引摘除，
    // 补充扫描需要按 MVCC 旧版本把该行补回结果集，否则旧快照会漏读。
    void create_version(const std::string& tab_name, const Rid& rid,
                       const RmRecord& data, txn_id_t txn_id,
                       bool register_dirty = true) {
        std::lock_guard<std::mutex> lock(version_latch_);
        RecordVersion ver(data, txn_id);
        version_store_[tab_name][rid].push_back(ver);
        // 维护反向索引：txn_id �?[(tab_name, rid)]
        txn_versions_[txn_id].emplace_back(tab_name, rid);
        if (register_dirty) {
            // 登记脏行：该 rid 版本链新增了未提交版本，补充扫描需要考虑它
            dirty_rids_[tab_name].insert(rid);
        }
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
        std::lock_guard<std::mutex> lock(version_latch_);
        auto tab_it = version_store_.find(tab_name);
        if (tab_it == version_store_.end()) return true;  // 没有版本信息，无冲突
        auto rid_it = tab_it->second.find(rid);
        if (rid_it == tab_it->second.end()) return true;  // �?rid 没有版本链，无冲�?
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
        // 持续并发（32 客户端热点负载）下 active_txns_ 恒 > 1，上面的 no_concurrent_txns
        // 快速清理几乎永不触发 → 热点行（单一 district / 热点 stock）的版本链在长窗口
        // 测量内无界增长，每次索引扫描都要 O(链长) 遍历，配合 g_execute_mutex 全库串行
        // 放大，表现为“运行约 90s 后单笔 EXEC_BATCH 响应超时（进程存活）”。
        // 这里按水位裁剪：create_ts < watermark 的版本对所有活跃快照均不可见（与
        // gc_versions 的 keep_from 判定一致），可安全删除。事务自身刚提交的版本
        // create_ts = commit_ts > watermark 必然保留；并发未提交版本 create_ts ==
        // INVALID_TS 不满足 < watermark，也保留；create_ts == 0 的占位版本若为链首
        // （keep_from == 0）则不动，避免误清空。
        timestamp_t watermark = get_min_active_start_ts();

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
                    // 无其他活跃事务：本事务刚提交的版本对任何并发快照均可见（唯一活跃者即
                    // 提交者自己，且即将退场），MVCC 可见结果 == 物理数据 → 同步摘除脏登记，
                    // 使 dirty_rids_ 不会残留"已完全提交但永不重新写入"的历史行。
                    {
                        auto dri = dirty_rids_.find(tab_name);
                        if (dri != dirty_rids_.end()) {
                            dri->second.erase(rid);
                            if (dri->second.empty()) dirty_rids_.erase(dri);
                        }
                    }
                    auto& versions = rid_it->second;
                    if (!versions.empty()) {
                        const auto& latest = versions.back();
                        if (latest.delete_ts != INVALID_TS) {
                            // 最新版本已提交删除，整条从 map 移除
                            tab_it->second.erase(rid_it);
                            // 同步清理删除索引
                            auto di = deleted_rids_.find(tab_name);
                            if (di != deleted_rids_.end()) {
                                di->second.erase(rid);
                                if (di->second.empty()) deleted_rids_.erase(di);
                            }
                        } else if (versions.size() > 1) {
                            // 只保留最新版�?
                            RecordVersion latest_copy = versions.back();
                            versions.clear();
                            versions.push_back(std::move(latest_copy));
                        }
                    }
                    continue;  // 已激进清理，无需再按水位裁剪
                }

                // 并发场景按水位裁剪（见上方说明）：只保留最新一个“水位前已提交”版本
                // 及其后的版本，使热点行版本链长度收敛到 O(水位窗口内的提交数)。
                if (watermark != INVALID_TS) {
                    auto& versions = rid_it->second;
                    if (versions.size() > 1) {
                        int keep_from = -1;
                        for (int i = (int)versions.size() - 1; i >= 0; --i) {
                            if (versions[i].create_ts == INVALID_TS) continue;  // 未提交，跳过
                            if (versions[i].create_ts < watermark) { keep_from = i; break; }
                        }
                        if (keep_from > 0) {
                            versions.erase(versions.begin(), versions.begin() + keep_from);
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

    // GC: 清理对所有当前活跃事务都不可见的旧版本，并压缩脏行/删除集合。
    // 在每次事务 commit 后周期调用（每 5000 次提交），传入当前最小活跃事务的 start_ts。
    //
    // 只遍历 dirty_rids_ ∪ deleted_rids_（"近期有活跃写"的行），不再全量遍历
    // version_store_：version_store_ 会随 INSERT 单调增长（行的版本链是 Rid 身份的一部分，
    // 必须保留直到槽位被复用），全量遍历的 O(全库版本数) 成本在长窗口测量下会周期性
    // 放大成秒级停顿，叠加 g_execute_mutex 串行放大，正是 TPC-C measurement 超时的诱因之一。
    // 对每个被访问的行做：水位裁剪旧版本 + 完全删除链的整链清理 + 完全稳定链的
    // 脏集合摘除，使补充扫描（get_visible_updated_records / get_visible_absent_records）
    // 的遍历规模收敛到"当前水位窗口内仍有活跃写"的行。
    void gc_versions(timestamp_t min_active_start_ts) {
        std::lock_guard<std::mutex> lock(version_latch_);
        const timestamp_t watermark = min_active_start_ts;

        // ---- 1) 脏行集合：裁剪版本链，并摘除已完全稳定的行 ----
        for (auto tab_it = dirty_rids_.begin(); tab_it != dirty_rids_.end(); ) {
            auto vs_it = version_store_.find(tab_it->first);
            std::set<Rid, RidCompare> snapshot = tab_it->second;  // 快照遍历，避免迭代时改原集合
            for (const Rid& rid : snapshot) {
                if (vs_it == version_store_.end()) { tab_it->second.erase(rid); continue; }
                auto rid_it = vs_it->second.find(rid);
                if (rid_it == vs_it->second.end() || rid_it->second.empty()) {
                    if (rid_it != vs_it->second.end()) vs_it->second.erase(rid_it);  // 摘除空链残留
                    tab_it->second.erase(rid);   // 版本链已被清理，行不再脏
                    continue;
                }
                auto& versions = rid_it->second;

                // 水位裁剪旧版本（与 commit_versions 的 keep_from 判定一致）
                if (watermark != INVALID_TS && versions.size() > 1) {
                    int keep_from = -1;
                    for (int i = (int)versions.size() - 1; i >= 0; --i) {
                        if (versions[i].create_ts == INVALID_TS) continue;  // 未提交，跳过
                        if (versions[i].create_ts < watermark) { keep_from = i; break; }
                    }
                    if (keep_from > 0) {
                        versions.erase(versions.begin(), versions.begin() + keep_from);
                    }
                }

                // 全链均为"已提交且水位前"的删除 → 对所有活跃事务均不可见 → 整链清理
                bool all_deleted_and_invisible = true;
                for (const auto& ver : versions) {
                    if (ver.create_ts == INVALID_TS) { all_deleted_and_invisible = false; break; }
                    if (ver.create_ts != 0 && ver.create_ts >= watermark) { all_deleted_and_invisible = false; break; }
                    if (ver.delete_ts == INVALID_TS) { all_deleted_and_invisible = false; break; }
                    if (ver.delete_ts >= watermark) { all_deleted_and_invisible = false; break; }
                }
                if (all_deleted_and_invisible) {
                    vs_it->second.erase(rid_it);
                    tab_it->second.erase(rid);
                    auto di = deleted_rids_.find(tab_it->first);
                    if (di != deleted_rids_.end()) {
                        di->second.erase(rid);
                        if (di->second.empty()) deleted_rids_.erase(di);
                    }
                    continue;
                }

                // 完全稳定：所有活跃快照的可见结果 == 物理数据 → 无需补充扫描，摘除脏登记
                if (watermark != INVALID_TS && chain_all_settled_before(versions, watermark)) {
                    tab_it->second.erase(rid);
                }
            }
            if (tab_it->second.empty()) { tab_it = dirty_rids_.erase(tab_it); }
            else { ++tab_it; }
        }

        // ---- 2) 删除集合：整链已删除的清理，已稳定删除标记的摘除 ----
        for (auto tab_it = deleted_rids_.begin(); tab_it != deleted_rids_.end(); ) {
            auto vs_it = version_store_.find(tab_it->first);
            std::set<Rid, RidCompare> snapshot = tab_it->second;
            for (const Rid& rid : snapshot) {
                if (vs_it == version_store_.end()) { tab_it->second.erase(rid); continue; }
                auto rid_it = vs_it->second.find(rid);
                if (rid_it == vs_it->second.end() || rid_it->second.empty()) {
                    if (rid_it != vs_it->second.end()) vs_it->second.erase(rid_it);  // 摘除空链残留
                    tab_it->second.erase(rid);
                    continue;
                }
                auto& versions = rid_it->second;
                bool all_deleted_and_invisible = true;
                for (const auto& ver : versions) {
                    if (ver.create_ts == INVALID_TS) { all_deleted_and_invisible = false; break; }
                    if (ver.create_ts != 0 && ver.create_ts >= watermark) { all_deleted_and_invisible = false; break; }
                    if (ver.delete_ts == INVALID_TS) { all_deleted_and_invisible = false; break; }
                    if (ver.delete_ts >= watermark) { all_deleted_and_invisible = false; break; }
                }
                if (all_deleted_and_invisible) {
                    vs_it->second.erase(rid_it);
                    tab_it->second.erase(rid);
                    auto dri = dirty_rids_.find(tab_it->first);
                    if (dri != dirty_rids_.end()) {
                        dri->second.erase(rid);
                        if (dri->second.empty()) dirty_rids_.erase(dri);
                    }
                    continue;
                }
                // 删除已完全稳定（所有 delete_ts < 水位）：对所有活跃快照均不可见 → 摘除
                if (watermark != INVALID_TS && chain_all_settled_before(versions, watermark)) {
                    tab_it->second.erase(rid);
                }
            }
            if (tab_it->second.empty()) { tab_it = deleted_rids_.erase(tab_it); }
            else { ++tab_it; }
        }
    }

    // ABORT: 撤销事务的所有版本修改，使用反向索引快速定�?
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
                versions.erase(
                    std::remove_if(versions.begin(), versions.end(),
                        [txn_id](const RecordVersion& v) { return v.created_by == txn_id; }),
                    versions.end());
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
                // 如果�?rid 的版本链中不再有任何删除标记，从 deleted_rids_ 中移�?
                if (!still_has_delete) {
                    auto di = deleted_rids_.find(tab_name);
                    if (di != deleted_rids_.end()) {
                        di->second.erase(rid);
                        if (di->second.empty()) deleted_rids_.erase(di);
                    }
                }
                // 版本链已空：本事务创建的版本移除后无残留 → 直接摘除该 rid 的版本链
                // 与脏登记（无链即允许槽位复用，与 is_rid_reusable 语义一致）。
                if (versions.empty()) {
                    tab_it->second.erase(rid_it);
                    auto dri = dirty_rids_.find(tab_name);
                    if (dri != dirty_rids_.end()) {
                        dri->second.erase(rid);
                        if (dri->second.empty()) dirty_rids_.erase(dri);
                    }
                    continue;
                }
                // 版本链已完全稳定（abort 撤销后所有版本/删除均在水位前提交）：
                // 对活跃快照的可见结果 == 物理数据，不再需要补充扫描 → 摘除脏登记。
                {
                    timestamp_t wm = get_min_active_start_ts();
                    if (wm != INVALID_TS && chain_all_settled_before(versions, wm)) {
                        auto dri = dirty_rids_.find(tab_name);
                        if (dri != dirty_rids_.end()) {
                            dri->second.erase(rid);
                            if (dri->second.empty()) dirty_rids_.erase(dri);
                        }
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
            const std::function<bool(const Rid&)>& is_present,
            const std::function<bool(const char*)>& rec_matcher = {}) {
        // 水位：删除已在水位前提交的记录，对所有活跃事务都不可见（compute_visible 必返回 -1），
        // 无需再做 is_present() 缓冲池访问，直接跳过。避免 deleted_rids_ 积压时的 O(全量) 开销。
        timestamp_t watermark = get_min_active_start_ts();

        // 第一阶段：持 version_latch_ 只做版本链计算，收集候选 (rid, 可见旧版本)。
        // 注意：is_present 回调会锁 RmFileHandle::latch_，绝不能在持 version_latch_ 时调用——
        // 否则与 InsertExecutor 的 slot 复用检查（RM.latch_ → version_latch_）形成反向锁序死锁。
        std::vector<std::pair<Rid, RmRecord>> candidates;
        {
            std::lock_guard<std::mutex> lock(version_latch_);
            auto di = deleted_rids_.find(tab_name);
            if (di == deleted_rids_.end()) return {};  // 本表无任何删除，快速返回
            auto it = version_store_.find(tab_name);
            if (it == version_store_.end()) return {};
            auto& del_set = di->second;
            for (auto rit = del_set.begin(); rit != del_set.end(); ) {
                const Rid& rid = *rit;
                auto rid_it = it->second.find(rid);
                if (rid_it == it->second.end() || rid_it->second.empty()) {
                    rit = del_set.erase(rit);  // 版本链已清理，删除标记不再需要
                    continue;
                }
                auto& versions = rid_it->second;
                // 剪枝+惰性删除：删除已在水位前提交的行对所有活跃事务不可见（compute_visible 必返回 -1），
                // 未来对所有事务也不可见，可安全从 del_set 移除（省去后续 is_present I/O 及遍历）。
                if (watermark != INVALID_TS && chain_all_settled_before(versions, watermark)) {
                    rit = del_set.erase(rit);
                    continue;
                }
                ++rit;
                std::unique_ptr<RmRecord> rec;
                int vis = compute_visible_nolock(versions, txn_id, start_ts, active_at_begin, rec);
                if (vis == 1 && rec != nullptr) {
                    // 谓词过滤（做 I/O 前）：MVCC 可见版本不满足查询谓词的行，
                    // 调用方本就会丢弃，这里提前跳过，避免对整表 dirty/deleted 行做无谓 I/O。
                    if (rec_matcher && !rec_matcher(rec->data)) continue;
                    candidates.emplace_back(rid, *rec);
                }
            }
            if (del_set.empty()) deleted_rids_.erase(di);
        }

        // 第二阶段：锁外过滤物理已存在的 rid（普通扫描已处理它们）。
        std::vector<std::pair<Rid, RmRecord>> result;
        for (auto& pr : candidates) {
            if (is_present(pr.first)) continue;  // 物理存在，普通扫描已处理
            result.emplace_back(pr.first, std::move(pr.second));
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
            const std::function<std::unique_ptr<RmRecord>(const Rid&)>& get_physical,
            const std::function<bool(const char*)>& rec_matcher = {}) {
        // 第一阶段：在持有 version_latch_ 时，收集所有候选 rid 及其 MVCC 可见版本
        // 不在锁内做 I/O，避免持锁时间过长
        // 水位：所有活跃事务中最小的 start_ts。版本链完全稳定在水位之前的行，
        // 对所有活跃事务的可见结果都等于物理最新数据，无需补充扫描。
        timestamp_t watermark = get_min_active_start_ts();

        std::vector<std::pair<Rid, RmRecord>> candidates;
        {
            std::lock_guard<std::mutex> lock(version_latch_);
            auto dit = dirty_rids_.find(tab_name);
            if (dit == dirty_rids_.end()) return {};  // 本表无任何近期写入，快速返回
            auto it = version_store_.find(tab_name);
            if (it == version_store_.end()) return {};

            // 只遍历“脏行”集合（近期被写入的 rid），而非整表 version_store_。
            // 遍历中对已完全稳定的行做惰性删除，使集合规模收敛到真正活跃的行。
            auto& dirty_set = dit->second;
            for (auto rit = dirty_set.begin(); rit != dirty_set.end(); ) {
                const Rid& rid = *rit;
                auto rid_it = it->second.find(rid);
                if (rid_it == it->second.end() || rid_it->second.empty()) {
                    // 版本链已被清理（GC/abort），该行不再脏
                    rit = dirty_set.erase(rit);
                    continue;
                }
                auto& versions = rid_it->second;
                // 完全稳定的行：对所有活跃事务可见结果一致，无需补充扫描，且未来也不会再脏 → 删除
                if (watermark != INVALID_TS && chain_all_settled_before(versions, watermark)) {
                    rit = dirty_set.erase(rit);
                    continue;
                }
                ++rit;
                // is_present 会锁 RmFileHandle::latch_，不能在持 version_latch_ 时调用
                // （与 InsertExecutor slot 复用检查形成反向锁序死锁），移到第二阶段锁外做。
                std::unique_ptr<RmRecord> mvcc_rec;
                int vis = compute_visible_nolock(versions, txn_id, start_ts, active_at_begin, mvcc_rec);
                if (vis != 1 || mvcc_rec == nullptr) continue;
                // 谓词过滤（做 phase-2 I/O 前）：MVCC 可见版本不满足查询谓词的行会被调用方丢弃，
                // 这里提前跳过。对热点更新表（如 stock，索引列从不改）的点查，
                // 这把补充扫描代价从 O(全表 dirty 行) 降到 O(匹配谓词的行)≈O(1)，
                // 消除“每次点查都对全部近期更新行做 get_physical I/O”的规模化瓶颈。
                if (rec_matcher && !rec_matcher(mvcc_rec->data)) continue;
                candidates.emplace_back(rid, *mvcc_rec);
            }
            if (dirty_set.empty()) dirty_rids_.erase(dit);
        }

        // 第二阶段：在释放 version_latch_ 后，比较物理数据（可能涉及 I/O）
        std::vector<std::pair<Rid, RmRecord>> result;
        for (auto& [rid, mvcc_rec] : candidates) {
            if (!is_present(rid)) continue;  // 物理缺失（被删）由 absent 路径负责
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

    // 诊断：返回 MVCC 结构规模摘要（脏行/删除集合分表大小、版本链总数、最长链、水位）。
    // 仅用于性能诊断日志（RMDB_MVCC_STATS=1 时随慢操作打印），便于定位补充扫描遍历规模
    // 与版本链长度是否随测量时长无界增长。
    std::string debug_stats() {
        std::lock_guard<std::mutex> lock(version_latch_);
        std::string s = "dirty{";
        bool first = true;
        size_t dirty_total = 0, del_total = 0, vers_total = 0, max_chain = 0;
        for (const auto& [tab, set] : dirty_rids_) {
            if (!first) s += ",";
            s += tab + ":" + std::to_string(set.size());
            dirty_total += set.size();
            first = false;
        }
        s += "} del{";
        first = true;
        for (const auto& [tab, set] : deleted_rids_) {
            if (!first) s += ",";
            s += tab + ":" + std::to_string(set.size());
            del_total += set.size();
            first = false;
        }
        s += "} vers=";
        for (const auto& [tab, rmap] : version_store_) {
            vers_total += rmap.size();
            for (const auto& [rid, vv] : rmap) {
                if (vv.size() > max_chain) max_chain = vv.size();
            }
        }
        s += std::to_string(vers_total) + " maxchain=" + std::to_string(max_chain) +
             " dirty_sum=" + std::to_string(dirty_total) +
             " del_sum=" + std::to_string(del_total) +
             " wm=" + (get_min_active_start_ts() == INVALID_TS ? std::string("INVALID")
                        : std::to_string(get_min_active_start_ts()));
        return s;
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
    std::set<txn_id_t> active_txns_;
    std::set<txn_id_t> aborting_txns_;  // 正在 aborting 的事务（冲突检测时视为不活跃）
    std::unordered_map<txn_id_t, timestamp_t> txn_start_ts_;  // 活跃事务 start_ts 映射

    std::map<std::string, std::map<Rid, std::vector<RecordVersion>, RidCompare>> version_store_;
    // 反向索引：txn_id �?[(tab_name, rid)]，供 commit_versions 快速定�?
    std::unordered_map<txn_id_t, std::vector<std::pair<std::string, Rid>>> txn_versions_;
    // 删除索引：tab_name �?被标记删除过�?rid 集合（供补充扫描快速定位物理缺失记录）
    std::map<std::string, std::set<Rid, RidCompare>> deleted_rids_;
    // 脏行索引：tab_name → 版本链“可能尚未稳定”的 rid 集合。仅 UPDATE/DELETE 产生的新版本
    // 会登记（INSERT 不登记：新行索引项已在 B+ 树，索引流自身完成可见性判定，见
    // create_version 的 register_dirty 说明）。get_visible_updated_records 只遍历本集合而非
    // 整表 version_store_，把补充扫描代价从 O(表全量) 降到 O(近期被写入的行)。遍历时对已
    // 完全稳定（所有版本都在水位前提交）的行做惰性删除——水位只增不减，稳定的行未来对所有
    // 事务都可见，不会再产生补充读需求，删除是安全的；gc_versions 每 5000 次提交对全部
    // 脏行再做一轮主动收敛，避免"不扫描就不清理"造成补充扫描规模随测量时长单调膨胀
    // （order_line/orders/new_orders 等只插不更新大表在 Delivery 扫描时 O(几十万) 超时）。
    std::map<std::string, std::set<Rid, RidCompare>> dirty_rids_;
    mutable std::mutex version_latch_;
};
