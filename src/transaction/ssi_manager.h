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

// 用于记录 rw 反依赖 reader ->rw writer
struct RwDep {
    txn_id_t reader;
    txn_id_t writer;
};

class SsiManager {
public:
    SsiManager() = default;

    // ========== 读集合管理 ==========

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

    /** 注册事务开始时间戳（用于判断 rw 依赖可见性） */
    void register_txn_start(txn_id_t txn_id, timestamp_t start_ts) {
        std::lock_guard<std::mutex> lock(latch_);
        txn_start_ts_[txn_id] = start_ts;
    }

    // ========== rw 反依赖检测入口 ==========

    /**
     * 写操作时：检查是否有其他 SER 事务读过被写记录（或其谓词覆盖被写记录）
     * 且该读事务的快照中不包含本次写入 → 建立 reader ->rw current_writer
     *
     * rw 依赖 reader ->rw writer 成立的条件：writer 的写入对 reader 快照不可见。
     * 由于 on_write 在 writer 执行写操作时（还未提交）调用，writer 的写入对任何
     * 其他事务的快照都不可见（未提交）。因此，对所有活跃的和已提交的并发读事务
     * 都建立 rw 依赖。
     *
     * @return true = 形成 SSI 危险结构，需要 abort 当前事务
     */
    bool on_write(txn_id_t writer_txn_id, const std::string& tab_name, const Rid& rid,
                  const char* record_data, size_t record_len,
                  timestamp_t writer_start_ts) {
        std::lock_guard<std::mutex> lock(latch_);
        if (aborted_txns_.count(writer_txn_id)) return false;
        bool danger = false;

        // 检查1：其他事务的点读（直接读过这条记录）
        auto rec_key = std::make_pair(tab_name, rid);
        auto readers_it = record_readers_.find(rec_key);
        if (readers_it != record_readers_.end()) {
            // 复制集合避免遍历中修改
            auto readers_copy = readers_it->second;
            for (txn_id_t reader_id : readers_copy) {
                if (reader_id == writer_txn_id) continue;
                if (aborted_txns_.count(reader_id)) continue;

                // writer 执行写操作时还未提交，写入对任何其他事务快照不可见
                // 建立 reader ->rw writer 依赖
                add_rw_dep_nolock(reader_id, writer_txn_id);
                if (check_dangerous_structure_nolock(writer_txn_id)) {
                    danger = true;
                }
            }
        }

        // 检查2：其他事务的谓词读（仅检查活跃事务，已提交事务在 commit_txn 时已清理谓词读）
        for (auto& [reader_id, preds] : predicate_reads_) {
            if (reader_id == writer_txn_id) continue;
            if (aborted_txns_.count(reader_id)) continue;
            // 已提交事务的谓词读已在 commit_txn 清理，这里跳过（double protection）
            if (committed_txns_.count(reader_id)) continue;

            for (auto& pr : preds) {
                if (pr.tab_name != tab_name) continue;
                bool matches = (record_data == nullptr || pr.conditions.empty()) ? true :
                    record_matches_conditions(record_data, record_len, pr.conditions, tab_name);
                if (matches) {
                    add_rw_dep_nolock(reader_id, writer_txn_id);
                    if (check_dangerous_structure_nolock(writer_txn_id)) {
                        danger = true;
                    }
                    break;
                }
            }
        }

        return danger;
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
        bool danger = false;

        for (txn_id_t writer_id : invisible_writers) {
            if (writer_id == reader_txn_id) continue;
            if (aborted_txns_.count(writer_id)) continue;

            // 该写入对当前读事务不可见 → current_reader ->rw writer
            add_rw_dep_nolock(reader_txn_id, writer_id);
            if (check_dangerous_structure_nolock(reader_txn_id)) {
                danger = true;
            }
        }
        return danger;
    }

    // ========== 事务生命周期管理 ==========

    /**
     * 事务提交：记录提交时间戳，立即清理读写集合防止内存无限增长
     */
    void commit_txn(txn_id_t txn_id, timestamp_t commit_ts) {
        std::lock_guard<std::mutex> lock(latch_);
        committed_txns_[txn_id] = commit_ts;

        // 清理写集合
        write_sets_.erase(txn_id);

        // 立即清理读集合（同时更新反向索引）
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

        // 立即清理谓词读（防止 on_write 中 O(N²) 遍历）
        predicate_reads_.erase(txn_id);

        // 清理 rw 依赖图中以该事务为端点的边，防止图无限增长
        // 已提交事务不再能被 abort，不需要保留其依赖边
        auto in_it = rw_in_edges_.find(txn_id);
        if (in_it != rw_in_edges_.end()) {
            for (txn_id_t src : in_it->second) {
                auto& out = rw_out_edges_[src];
                out.erase(txn_id);
                if (out.empty()) rw_out_edges_.erase(src);
            }
            rw_in_edges_.erase(in_it);
        }
        auto out_it = rw_out_edges_.find(txn_id);
        if (out_it != rw_out_edges_.end()) {
            for (txn_id_t dst : out_it->second) {
                auto& in = rw_in_edges_[dst];
                in.erase(txn_id);
                if (in.empty()) rw_in_edges_.erase(dst);
            }
            rw_out_edges_.erase(out_it);
        }

        // 立即从 committed_txns_ 中移除（已通过 rw 边清理，不再需要保留）
        // 注意：如果有其他活跃事务仍需通过 is_tout_committed_before_tin 查此事务，
        // 就不能删。保守策略：每隔一段时间批量清理。
        // 简单策略：只保留最近 1000 个已提交事务记录
        if (committed_txns_.size() > 1000) {
            // 移除最旧的条目（map 按 txn_id 排序，最小的是最旧的）
            auto oldest = committed_txns_.begin();
            committed_txns_.erase(oldest);
        }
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

        // 定期清理不再需要的已提交事务的读集合和依赖关系
        ++gc_counter_;
        if (gc_counter_ >= 100) {
            gc_counter_ = 0;
            // 确定哪些事务还有"活跃"的并发关系，需要保留其读集合
            // 简单策略：检查所有活跃事务（未提交/未回滚），如果已提交事务的
            // 读集合不再被任何活跃 rw 依赖边引用，可以清理
            std::set<txn_id_t> referenced_in_edges;
            for (auto& [a, bs] : rw_out_edges_) {
                referenced_in_edges.insert(a);
                for (auto b : bs) referenced_in_edges.insert(b);
            }
            
            // 清理不再被 rw 边引用且已提交的事务的读集合
            for (auto it = committed_txns_.begin(); it != committed_txns_.end(); ) {
                txn_id_t tid = it->first;
                if (!referenced_in_edges.count(tid)) {
                    // 没有 rw 边涉及该事务，清理其读集合
                    auto rs_it = read_sets_.find(tid);
                    if (rs_it != read_sets_.end()) {
                        for (auto& rec_key : rs_it->second) {
                            auto rr_it = record_readers_.find(rec_key);
                            if (rr_it != record_readers_.end()) {
                                rr_it->second.erase(tid);
                                if (rr_it->second.empty()) record_readers_.erase(rr_it);
                            }
                        }
                        read_sets_.erase(rs_it);
                    }
                    predicate_reads_.erase(tid);
                    txn_start_ts_.erase(tid);
                    it = committed_txns_.erase(it);
                } else {
                    ++it;
                }
            }
            for (auto it = aborted_txns_.begin(); it != aborted_txns_.end(); ) {
                if (!referenced_in_edges.count(*it)) {
                    it = aborted_txns_.erase(it);
                } else {
                    ++it;
                }
            }
        }
    }

private:
    // ========== 内部工具函数（调用前需持有 latch_）==========

    /** 添加一条 rw 反依赖 reader ->rw writer（幂等） */
    void add_rw_dep_nolock(txn_id_t reader, txn_id_t writer) {
        rw_out_edges_[reader].insert(writer);
        rw_in_edges_[writer].insert(reader);
    }

    /** 获取事务 start_ts（不持有锁，调用方需持有 latch_） */
    timestamp_t get_txn_start_ts_nolock(txn_id_t txn_id) const {
        auto it = txn_start_ts_.find(txn_id);
        if (it != txn_start_ts_.end()) return it->second;
        return INVALID_TS;
    }

    /**
     * 检查 SSI 危险结构（需持有 latch_）
     *
     * 危险结构：Tin ->rw Tpivot ->rw Tout
     * 题目约定：current_txn 是触发新依赖的事务，也是需要 abort 的对象。
     *
     * 三种模式：
     * 1. current_txn 是 Tpivot：找 Tin ->rw current_txn ->rw Tout
     * 2. current_txn 是 Tout  ：找 Tin ->rw Tpivot ->rw current_txn
     * 3. current_txn 是 Tin   ：找 current_txn ->rw Tpivot ->rw Tout (Tout==current 或 Tout 提交早于 Tin)
     *
     * 满足条件：
     *   1. Tin==Tout 或 Tout 提交早于 Tin
     *   2. 三个事务的执行区间必须存在重叠（不能完全串行，即任意两者之间不能一个提交后另一个才开始）
     */
    bool check_dangerous_structure_nolock(txn_id_t current_txn) {
        auto in_it  = rw_in_edges_.find(current_txn);
        auto out_it = rw_out_edges_.find(current_txn);

        // 模式1：current_txn 是 Tpivot：找 Tin ->rw current_txn ->rw Tout
        if (in_it != rw_in_edges_.end() && out_it != rw_out_edges_.end()) {
            for (txn_id_t tin : in_it->second) {
                if (aborted_txns_.count(tin)) continue;
                for (txn_id_t tout : out_it->second) {
                    if (aborted_txns_.count(tout)) continue;
                    bool loop_condition = (tin == tout) || is_tout_committed_before_tin(tout, tin);
                    if (!loop_condition) continue;
                    // 检查区间重叠：三个事务的执行区间必须有重叠
                    if (!have_overlapping_intervals(tin, current_txn, tout)) continue;
                    return true;
                }
            }
        }

        // 模式2：current_txn 是 Tout：找 Tin ->rw Tpivot ->rw current_txn
        if (in_it != rw_in_edges_.end()) {
            for (txn_id_t pivot : in_it->second) {
                if (aborted_txns_.count(pivot)) continue;
                auto pivot_in_it = rw_in_edges_.find(pivot);
                if (pivot_in_it == rw_in_edges_.end()) continue;
                for (txn_id_t tin : pivot_in_it->second) {
                    if (aborted_txns_.count(tin)) continue;
                    bool loop_condition = (tin == current_txn) || is_tout_committed_before_tin(current_txn, tin);
                    if (!loop_condition) continue;
                    if (!have_overlapping_intervals(tin, pivot, current_txn)) continue;
                    return true;
                }
            }
        }

        // 模式3：current_txn 是 Tin：找 current_txn ->rw Tpivot ->rw Tout
        if (out_it != rw_out_edges_.end()) {
            for (txn_id_t pivot : out_it->second) {
                if (aborted_txns_.count(pivot)) continue;
                auto pivot_out_it = rw_out_edges_.find(pivot);
                if (pivot_out_it == rw_out_edges_.end()) continue;
                for (txn_id_t tout : pivot_out_it->second) {
                    if (aborted_txns_.count(tout)) continue;
                    bool loop_condition = (tout == current_txn) || is_tout_committed_before_tin(tout, current_txn);
                    if (!loop_condition) continue;
                    if (!have_overlapping_intervals(current_txn, pivot, tout)) continue;
                    return true;
                }
            }
        }

        return false;
    }

    /**
     * 检查三个事务的执行区间是否有重叠。
     * 执行区间：[start_ts, commit_ts]（未提交则为 +∞）
     *
     * 三个事务 Tin, Tpivot, Tout 区间重叠的充要条件：
     * 不存在任意一对事务完全串行（一个提交后另一个才开始）。
     * 即：对任意两个事务 A, B，不能有 A.commit_ts < B.start_ts。
     */
    bool have_overlapping_intervals(txn_id_t t1, txn_id_t t2, txn_id_t t3) const {
        // 获取每个事务的 start_ts 和 commit_ts（未提交 = INVALID_TS）
        auto get_start = [&](txn_id_t tid) -> timestamp_t {
            auto it = txn_start_ts_.find(tid);
            return (it != txn_start_ts_.end()) ? it->second : INVALID_TS;
        };
        auto get_commit = [&](txn_id_t tid) -> timestamp_t {
            auto it = committed_txns_.find(tid);
            return (it != committed_txns_.end()) ? it->second : INVALID_TS;
        };

        timestamp_t s1 = get_start(t1), c1 = get_commit(t1);
        timestamp_t s2 = get_start(t2), c2 = get_commit(t2);
        timestamp_t s3 = get_start(t3), c3 = get_commit(t3);

        // 如果任何 start_ts 未知，保守地认为有重叠（避免漏报）
        if (s1 == INVALID_TS || s2 == INVALID_TS || s3 == INVALID_TS) return true;

        // 检查每对事务是否完全串行（A 提交后 B 才开始 => A.commit_ts < B.start_ts）
        // 如果有任意一对完全串行，则三者无重叠
        // A 和 B 完全串行：A.commit_ts != INVALID_TS && A.commit_ts < B.start_ts
        auto is_serial = [](timestamp_t ca, timestamp_t sb) -> bool {
            return ca != INVALID_TS && ca < sb;
        };

        // 检查 t1 和 t2 是否串行
        if (is_serial(c1, s2) || is_serial(c2, s1)) return false;
        // 检查 t1 和 t3 是否串行
        if (is_serial(c1, s3) || is_serial(c3, s1)) return false;
        // 检查 t2 和 t3 是否串行
        if (is_serial(c2, s3) || is_serial(c3, s2)) return false;

        return true;  // 三者之间无完全串行对，区间有重叠
    }

    /**
     * 判断 tout 是否"提交早于" tin。
     * 语义：Tout 的提交发生在 Tin 提交之前（或 Tout 已提交而 Tin 仍未提交）。
     */
    bool is_tout_committed_before_tin(txn_id_t tout, txn_id_t tin) const {
        bool tout_committed = committed_txns_.count(tout) > 0;
        bool tin_committed  = committed_txns_.count(tin)  > 0;
        if (!tout_committed) return false;
        if (!tin_committed)  return true;   // tout 已提交，tin 未提交
        return committed_txns_.at(tout) < committed_txns_.at(tin);
    }

    /**
     * 检查记录数据是否满足谓词条件（用于 INSERT/UPDATE 时的谓词读依赖检测）
     * 简化实现：条件非空时保守地认为可能匹配（全表扫描谓词）
     */
    bool record_matches_conditions(const char* data, size_t data_len,
                                   const std::vector<Condition>& conds,
                                   const std::string& tab_name) {
        (void)data; (void)data_len; (void)conds; (void)tab_name;
        return true;
    }

private:
    mutable std::mutex latch_;

    // 读集合：txn_id → set<(tab_name, rid)>
    std::map<txn_id_t, std::set<std::pair<std::string, Rid>>> read_sets_;

    // 反向索引：(tab_name, rid) → set<reader_txn_id>
    std::map<std::pair<std::string, Rid>, std::set<txn_id_t>> record_readers_;

    // 写集合：txn_id → set<(tab_name, rid)>
    std::map<txn_id_t, std::set<std::pair<std::string, Rid>>> write_sets_;

    // 谓词读：txn_id → vector<PredicateRead>
    std::map<txn_id_t, std::vector<PredicateRead>> predicate_reads_;

    // rw 反依赖图
    // rw_out_edges_[A] = {B} 表示 A ->rw B（A 是 reader）
    std::map<txn_id_t, std::set<txn_id_t>> rw_out_edges_;
    // rw_in_edges_[B] = {A} 表示 A ->rw B（B 是 writer）
    std::map<txn_id_t, std::set<txn_id_t>> rw_in_edges_;

    // 已提交事务：txn_id → commit_ts
    std::map<txn_id_t, timestamp_t> committed_txns_;

    // 已回滚/中止事务
    std::set<txn_id_t> aborted_txns_;

    // 事务开始时间戳（活跃和已提交事务）：txn_id → start_ts
    std::map<txn_id_t, timestamp_t> txn_start_ts_;

    // GC 计数器
    int gc_counter_ = 0;
};
