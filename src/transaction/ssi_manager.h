// ============================================================================
// 文件头注释（2026 备赛注释工程：仅增加注释，未改动任何代码）
// ----------------------------------------------------------------------------
// 文件作用：SSI（Serializable Snapshot Isolation）管理器。记录每个事务的读集合
//   （点读 + 谓词/范围读）与写集合，在读/写操作时检测 rw 反依赖并判定 SSI
//   危险结构（Tin ->rw Tpivot ->rw Tout，区间重叠且 Tout 提交早于/等于 Tin），
//   回滚冲突事务，实现可串行化快照隔离。判定约定详见下方模块说明。
// ============================================================================

/* SSI (Serializable Snapshot Isolation) 管理器
 *
 * 职责：
 *   1. 记录每个事务的读集合（点读）和谓词读集合（范围/全表读）
 *   2. 记录每个事务的写集合
 *   3. 在读/写操作时检测 rw 反依赖并判断 SSI 危险结构
 *
 * SSI 危险结构：
 *   Tin ->rw Tpivot ->rw Tout
 *   其中执行区间存在重叠，且 Tin==Tout 或 Tout 提交早于 Tin。
 *
 * 约定：本题固定以"当前语句所在事务"为回滚对象。
 */

#pragma once

#include <map>
#include <set>
#include <vector>
#include <mutex>
#include <string>
#include <algorithm>
#include <functional>

#include "common/config.h"
#include "common/common.h"
#include "record/rm_defs.h"
#include "defs.h"

// Rid 的偏序用于 set/map
struct SsiRidCompare {
    bool operator()(const Rid& a, const Rid& b) const {
        if (a.page_no != b.page_no) return a.page_no < b.page_no;
        return a.slot_no < b.slot_no;
    }
};

// 谓词读记录
struct PredicateRead {
    std::string tab_name;
    std::vector<Condition> conditions;  // 查询条件（空 = 全表扫描）
};

class SsiManager {
public:
    SsiManager() = default;

    // ========== 读集合管理 ==========

    /** 清除指定表的所有 SSI 记录（用于 DROP TABLE） */
    void clear_table(const std::string& tab_name) {
        std::lock_guard<std::mutex> lock(latch_);
        // 清理 read_sets_ 和 record_readers_ 中涉及该表的条目
        for (auto& [txn_id, recs] : read_sets_) {
            for (auto it = recs.begin(); it != recs.end(); ) {
                if (it->first == tab_name) it = recs.erase(it);
                else ++it;
            }
        }
        for (auto it = record_readers_.begin(); it != record_readers_.end(); ) {
            if (it->first.first == tab_name) it = record_readers_.erase(it);
            else ++it;
        }
        // 清理 write_sets_ 中涉及该表的条目
        for (auto& [txn_id, recs] : write_sets_) {
            for (auto it = recs.begin(); it != recs.end(); ) {
                if (it->first == tab_name) it = recs.erase(it);
                else ++it;
            }
        }
        // 清理 predicate_reads_ 中涉及该表的条目
        for (auto& [txn_id, preds] : predicate_reads_) {
            preds.erase(
                std::remove_if(preds.begin(), preds.end(),
                    [&tab_name](const PredicateRead& pr) { return pr.tab_name == tab_name; }),
                preds.end());
        }
    }

    /** 记录事务读了某条记录（点读） */
    void add_read_record(txn_id_t txn_id, const std::string& tab_name, const Rid& rid) {
        std::lock_guard<std::mutex> lock(latch_);
        if (aborted_txns_.count(txn_id)) return;
        read_sets_[txn_id].insert({tab_name, rid});
        record_readers_[{tab_name, rid}].insert(txn_id);
    }

    /** 记录事务的谓词读（范围读/全表扫描，包括结果为空的情况） */
    void add_predicate_read(txn_id_t txn_id, const std::string& tab_name,
                            const std::vector<Condition>& conditions) {
        std::lock_guard<std::mutex> lock(latch_);
        if (aborted_txns_.count(txn_id)) return;
        PredicateRead pr;
        pr.tab_name = tab_name;
        pr.conditions = conditions;
        predicate_reads_[txn_id].push_back(pr);
    }

    // ========== 写集合管理 ==========

    /** 记录事务写了某条记录 */
    void add_write_record(txn_id_t txn_id, const std::string& tab_name, const Rid& rid) {
        std::lock_guard<std::mutex> lock(latch_);
        if (aborted_txns_.count(txn_id)) return;
        write_sets_[txn_id].insert({tab_name, rid});
    }

    /** 注册事务开始时间戳（用于区间重叠判断） */
    void register_txn_start(txn_id_t txn_id, timestamp_t start_ts) {
        std::lock_guard<std::mutex> lock(latch_);
        txn_start_ts_[txn_id] = start_ts;
    }

    // ========== rw 反依赖检测入口 ==========

    /**
     * 写操作时：检查是否有其他 SER 事务读过被写记录（或其谓词覆盖被写记录）
     * → 建立 reader ->rw current_writer
     *
     * @param pred_matcher 回调：判断本次写入的记录是否满足给定谓词条件
     *                     （由执行器提供，使用表元数据精确匹配）
     * @return true = 形成 SSI 危险结构，需要 abort 当前事务
     */
    bool on_write(txn_id_t writer_txn_id, const std::string& tab_name, const Rid& rid,
                  const std::function<bool(const std::vector<Condition>&)>& pred_matcher) {
        std::lock_guard<std::mutex> lock(latch_);
        if (aborted_txns_.count(writer_txn_id)) return false;

        // 检查1：其他事务的点读（直接读过这条记录）
        auto rec_key = std::make_pair(tab_name, rid);
        auto readers_it = record_readers_.find(rec_key);
        if (readers_it != record_readers_.end()) {
            auto readers_copy = readers_it->second;
            for (txn_id_t reader_id : readers_copy) {
                if (reader_id == writer_txn_id) continue;
                if (aborted_txns_.count(reader_id)) continue;
                add_rw_dep_nolock(reader_id, writer_txn_id);
                if (check_dangerous_structure_nolock(writer_txn_id)) {
                    return true;
                }
            }
        }

        // 检查2：其他事务的谓词读（仅当本次写入的记录确实满足该谓词时才建立依赖）
        for (auto& [reader_id, preds] : predicate_reads_) {
            if (reader_id == writer_txn_id) continue;
            if (aborted_txns_.count(reader_id)) continue;

            bool matched = false;
            for (auto& pr : preds) {
                if (pr.tab_name != tab_name) continue;
                // 空条件 = 全表扫描谓词，恒匹配
                if (pr.conditions.empty()) {
                    matched = true;
                    break;
                }
                if (pred_matcher && !pred_matcher(pr.conditions)) continue;  // 记录不满足谓词，跳过
                matched = true;
                break;
            }
            if (matched) {
                add_rw_dep_nolock(reader_id, writer_txn_id);
                if (check_dangerous_structure_nolock(writer_txn_id)) {
                    return true;
                }
            }
        }

        return false;
    }

    /**
     * 读操作时：检查是否有其他 SER 事务已写入（但对本事务快照不可见）会改变本次读结果
     * → 建立 current_reader ->rw writer
     *
     * @param reader_txn_id     当前读事务
     * @param tab_name          读的表
     * @param invisible_writers 对本事务快照不可见的写入者集合（由 MvccManager 提供）
     * @return true = 形成 SSI 危险结构，需要 abort 当前事务
     */
    bool on_read(txn_id_t reader_txn_id, const std::string& tab_name,
                 const std::set<txn_id_t>& invisible_writers) {
        std::lock_guard<std::mutex> lock(latch_);
        if (aborted_txns_.count(reader_txn_id)) return false;

        for (txn_id_t writer_id : invisible_writers) {
            if (writer_id == reader_txn_id) continue;
            if (aborted_txns_.count(writer_id)) continue;

            add_rw_dep_nolock(reader_txn_id, writer_id);
            if (check_dangerous_structure_nolock(reader_txn_id)) {
                return true;
            }
        }
        return false;
    }

    // ========== 事务生命周期管理 ==========

    /**
     * 事务提交：记录提交时间戳。
     * 读集合和谓词读保留，供后续并发事务的 on_write 检测 rw 依赖。
     * 当没有任何活跃 rw 依赖边引用该事务时，GC 会清理这些集合。
     */
    void commit_txn(txn_id_t txn_id, timestamp_t commit_ts) {
        std::lock_guard<std::mutex> lock(latch_);

        // 关键优化：判断该事务是否携带任何 SSI 跟踪状态（读集合 / 谓词读 / 写集合 / rw 依赖边）。
        // SSI 的 add_read_record / add_predicate_read / add_write_record / on_* 仅由 SERIALIZABLE
        // 级别的执行路径调用，因此只有 SER 事务才可能拥有这些状态。
        // 非 SER 事务（默认 REPEATABLE_READ / 2PL、快照隔离等）不会参与危险结构检测，
        // 无需保留其提交记录与 start_ts。直接清理并返回，避免在“纯提交”大数据装载
        // （百万级事务）下 committed_txns_ 与 txn_start_ts_ 无限增长导致内存膨胀 / 装载阶段崩溃。
        // 注意：必须在 erase(write_sets_) 之前判断，否则仅写未读的 SER 事务会被误判。
        bool has_ssi_state =
            read_sets_.count(txn_id) > 0 ||
            predicate_reads_.count(txn_id) > 0 ||
            write_sets_.count(txn_id) > 0 ||
            rw_in_edges_.count(txn_id) > 0 ||
            rw_out_edges_.count(txn_id) > 0;

        // 清理写集合（写操作已持久化到 MVCC 版本链，不再需要）
        write_sets_.erase(txn_id);

        if (!has_ssi_state) {
            txn_start_ts_.erase(txn_id);
            return;
        }

        committed_txns_[txn_id] = commit_ts;

        // 读集合（read_sets_、record_readers_）和谓词读（predicate_reads_）
        // 保留，供后续并发事务的 on_write 使用。
        // rw 依赖图边也保留，供危险结构检测使用。
    }

    /**
     * 事务回滚/中止：清理所有相关状态
     */
    void cleanup_txn(txn_id_t txn_id) {
        std::lock_guard<std::mutex> lock(latch_);
        aborted_txns_.insert(txn_id);
        txn_start_ts_.erase(txn_id);

        // 清理读集合
        auto rs_it = read_sets_.find(txn_id);
        if (rs_it != read_sets_.end()) {
            for (auto& rec_key : rs_it->second) {
                auto rr_it = record_readers_.find(rec_key);
                if (rr_it != record_readers_.end()) {
                    rr_it->second.erase(txn_id);
                    if (rr_it->second.empty()) record_readers_.erase(rr_it);
                }
            }
            read_sets_.erase(rs_it);
        }

        // 清理写集合
        write_sets_.erase(txn_id);

        // 清理谓词读
        predicate_reads_.erase(txn_id);

        // 清理 rw 依赖图中涉及该事务的所有边
        auto in_it = rw_in_edges_.find(txn_id);
        if (in_it != rw_in_edges_.end()) {
            for (txn_id_t src : in_it->second) {
                rw_out_edges_[src].erase(txn_id);
                if (rw_out_edges_[src].empty()) rw_out_edges_.erase(src);
            }
            rw_in_edges_.erase(in_it);
        }
        auto out_it = rw_out_edges_.find(txn_id);
        if (out_it != rw_out_edges_.end()) {
            for (txn_id_t dst : out_it->second) {
                rw_in_edges_[dst].erase(txn_id);
                if (rw_in_edges_[dst].empty()) rw_in_edges_.erase(dst);
            }
            rw_out_edges_.erase(out_it);
        }

        // 定期 GC：清理不再被 rw 边引用的已提交事务的读集合
        ++gc_counter_;
        if (gc_counter_ >= 50) {
            gc_counter_ = 0;
            gc_nolock();
        }
    }

private:
    // ========== 内部工具函数（调用前需持有 latch_）==========

    // 登记一条 rw 反依赖边：reader --rw--> writer（出边/入边双向维护）
    void add_rw_dep_nolock(txn_id_t reader, txn_id_t writer) {
        rw_out_edges_[reader].insert(writer);
        rw_in_edges_[writer].insert(reader);
    }

    // 读取事务 start_ts（未登记返回 INVALID_TS，调用方按"保守并发"处理）
    timestamp_t get_start_ts_nolock(txn_id_t txn_id) const {
        auto it = txn_start_ts_.find(txn_id);
        return (it != txn_start_ts_.end()) ? it->second : INVALID_TS;
    }

    // 读取事务 commit_ts（未提交返回 INVALID_TS）
    timestamp_t get_commit_ts_nolock(txn_id_t txn_id) const {
        auto it = committed_txns_.find(txn_id);
        return (it != committed_txns_.end()) ? it->second : INVALID_TS;
    }

    /**
     * 检查三个事务的执行区间 [start_ts, commit_ts/+∞] 是否两两有重叠。
     * 若任意一对完全串行（A 先提交后 B 才开始），则无重叠，返回 false。
     */
    bool are_concurrent(txn_id_t a, txn_id_t b) const {
        timestamp_t sa = get_start_ts_nolock(a);
        timestamp_t sb = get_start_ts_nolock(b);
        // 若 start_ts 未知（可能已被 GC 清理），保守认为并发
        if (sa == INVALID_TS || sb == INVALID_TS) return true;

        timestamp_t ca = get_commit_ts_nolock(a);
        timestamp_t cb = get_commit_ts_nolock(b);

        // A 完全早于 B：A 已提交 且 A.commit_ts < B.start_ts
        auto serial = [](timestamp_t c_first, timestamp_t s_second) -> bool {
            return c_first != INVALID_TS && c_first < s_second;
        };

        if (serial(ca, sb)) return false;  // A 在 B 开始前提交
        if (serial(cb, sa)) return false;  // B 在 A 开始前提交
        return true;                       // 区间重叠（并发）
    }

    /**
     * 检查 SSI 危险结构：Tin ->rw Tpivot ->rw Tout
     * 条件：(Tin==Tout 或 Tout 提交早于 Tin) 且 Tpivot 分别与 Tin、Tout 并发
     * current_txn 是触发新依赖的事务（也是回滚对象）。
     */
    bool check_dangerous_structure_nolock(txn_id_t current_txn) {
        auto in_it  = rw_in_edges_.find(current_txn);
        auto out_it = rw_out_edges_.find(current_txn);

        // 模式1：current 是 Tpivot → Tin ->rw current ->rw Tout
        if (in_it != rw_in_edges_.end() && out_it != rw_out_edges_.end()) {
            for (txn_id_t tin : in_it->second) {
                if (aborted_txns_.count(tin)) continue;
                for (txn_id_t tout : out_it->second) {
                    if (aborted_txns_.count(tout)) continue;
                    if (tin == tout || is_tout_before_tin(tout, tin)) {
                        // 标准 SSI：pivot 分别与 Tin、Tout 并发即可（不要求 Tin 与 Tout 并发）
                        if (are_concurrent(tin, current_txn) && are_concurrent(current_txn, tout)) return true;
                    }
                }
            }
        }

        // 模式2：current 是 Tout → Tin ->rw Tpivot ->rw current
        if (in_it != rw_in_edges_.end()) {
            for (txn_id_t pivot : in_it->second) {
                if (aborted_txns_.count(pivot)) continue;
                auto p_in = rw_in_edges_.find(pivot);
                if (p_in == rw_in_edges_.end()) continue;
                for (txn_id_t tin : p_in->second) {
                    if (aborted_txns_.count(tin)) continue;
                    if (tin == current_txn || is_tout_before_tin(current_txn, tin)) {
                        if (are_concurrent(tin, pivot) && are_concurrent(pivot, current_txn)) return true;
                    }
                }
            }
        }

        // 模式3：current 是 Tin → current ->rw Tpivot ->rw Tout
        if (out_it != rw_out_edges_.end()) {
            for (txn_id_t pivot : out_it->second) {
                if (aborted_txns_.count(pivot)) continue;
                auto p_out = rw_out_edges_.find(pivot);
                if (p_out == rw_out_edges_.end()) continue;
                for (txn_id_t tout : p_out->second) {
                    if (aborted_txns_.count(tout)) continue;
                    if (tout == current_txn || is_tout_before_tin(tout, current_txn)) {
                        if (are_concurrent(current_txn, pivot) && are_concurrent(pivot, tout)) return true;
                    }
                }
            }
        }

        return false;
    }

    /** tout 提交早于 tin（或 tout 已提交而 tin 未提交）*/
    bool is_tout_before_tin(txn_id_t tout, txn_id_t tin) const {
        bool tout_c = committed_txns_.count(tout) > 0;
        bool tin_c  = committed_txns_.count(tin)  > 0;
        if (!tout_c) return false;
        if (!tin_c)  return true;
        return committed_txns_.at(tout) < committed_txns_.at(tin);
    }

    /** GC：清理不再被 rw 边引用的已提交事务的读集合和元数据（需持有 latch_）*/
    void gc_nolock() {
        std::set<txn_id_t> in_graph;
        for (auto& [a, bs] : rw_out_edges_) {
            in_graph.insert(a);
            for (auto b : bs) in_graph.insert(b);
        }

        for (auto it = committed_txns_.begin(); it != committed_txns_.end(); ) {
            txn_id_t tid = it->first;
            if (!in_graph.count(tid)) {
                // 清理读集合
                auto rs = read_sets_.find(tid);
                if (rs != read_sets_.end()) {
                    for (auto& k : rs->second) {
                        auto rr = record_readers_.find(k);
                        if (rr != record_readers_.end()) {
                            rr->second.erase(tid);
                            if (rr->second.empty()) record_readers_.erase(rr);
                        }
                    }
                    read_sets_.erase(rs);
                }
                predicate_reads_.erase(tid);
                txn_start_ts_.erase(tid);
                it = committed_txns_.erase(it);
            } else {
                ++it;
            }
        }

        for (auto it = aborted_txns_.begin(); it != aborted_txns_.end(); ) {
            if (!in_graph.count(*it)) it = aborted_txns_.erase(it);
            else ++it;
        }
    }

private:
    mutable std::mutex latch_;

    std::map<txn_id_t, std::set<std::pair<std::string, Rid>>> read_sets_;
    std::map<std::pair<std::string, Rid>, std::set<txn_id_t>> record_readers_;
    std::map<txn_id_t, std::set<std::pair<std::string, Rid>>> write_sets_;
    std::map<txn_id_t, std::vector<PredicateRead>> predicate_reads_;

    std::map<txn_id_t, std::set<txn_id_t>> rw_out_edges_;
    std::map<txn_id_t, std::set<txn_id_t>> rw_in_edges_;

    std::map<txn_id_t, timestamp_t> committed_txns_;
    std::set<txn_id_t> aborted_txns_;
    std::map<txn_id_t, timestamp_t> txn_start_ts_;

    int gc_counter_ = 0;
};
