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

    // ========== rw 反依赖检测入口 ==========

    /**
     * 写操作时：检查是否有其他 SER 事务读过被写记录（或其谓词覆盖被写记录）
     * 且该读事务的快照中不包含本次写入 → 建立 reader ->rw current_writer
     *
     * 同时针对 UPDATE，需要同时传入旧记录和新记录，调用两次或由外部处理。
     * 这里的参数 check_fn 用于检查记录是否满足某个谓词（可选）。
     *
     * @param writer_txn_id  当前写操作所在的事务
     * @param tab_name       表名
     * @param rid            被写记录的 Rid
     * @param record_data    被写记录的数据（用于谓词匹配），nullptr 则跳过谓词检查
     * @param writer_start_ts 写事务的开始时间戳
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
            for (txn_id_t reader_id : readers_it->second) {
                if (reader_id == writer_txn_id) continue;
                if (aborted_txns_.count(reader_id)) continue;
                // 该读事务读过这条记录，如果写入对读事务快照不可见，建立依赖
                // （不可见性由外部调用方保证只在写入对读事务不可见时才调用本函数）
                add_rw_dep_nolock(reader_id, writer_txn_id);
                if (check_dangerous_structure_nolock(writer_txn_id)) {
                    danger = true;
                }
            }
        }

        // 检查2：其他事务的谓词读（范围读）
        for (auto& [reader_id, preds] : predicate_reads_) {
            if (reader_id == writer_txn_id) continue;
            if (aborted_txns_.count(reader_id)) continue;

            for (auto& pr : preds) {
                if (pr.tab_name != tab_name) continue;
                // 检查被写记录是否满足谓词
                bool matches = false;
                if (record_data == nullptr || pr.conditions.empty()) {
                    // 全表扫描谓词 or 无法检查 → 保守认为匹配
                    matches = true;
                } else {
                    matches = record_matches_conditions(record_data, record_len,
                                                        pr.conditions, tab_name);
                }
                if (matches) {
                    add_rw_dep_nolock(reader_id, writer_txn_id);
                    if (check_dangerous_structure_nolock(writer_txn_id)) {
                        danger = true;
                    }
                    break;  // 同一 reader 对同一表只建一次依赖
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
     * 事务提交：记录提交时间戳，保留读写集和依赖供并发检测使用
     */
    void commit_txn(txn_id_t txn_id, timestamp_t commit_ts) {
        std::lock_guard<std::mutex> lock(latch_);
        committed_txns_[txn_id] = commit_ts;
    }

    /**
     * 事务回滚/中止：清理所有相关状态
     *   - 读集合、写集合、谓词读全部清理
     *   - 从 rw 依赖图中移除所有涉及该事务的边
     *   - 后续危险结构检测不再受其影响
     */
    void cleanup_txn(txn_id_t txn_id) {
        std::lock_guard<std::mutex> lock(latch_);
        aborted_txns_.insert(txn_id);

        // 清理读集合
        auto rs_it = read_sets_.find(txn_id);
        if (rs_it != read_sets_.end()) {
            for (auto& rec_key : rs_it->second) {
                auto rr_it = record_readers_.find(rec_key);
                if (rr_it != record_readers_.end()) {
                    rr_it->second.erase(txn_id);
                }
            }
            read_sets_.erase(rs_it);
        }

        // 清理写集合
        write_sets_.erase(txn_id);

        // 清理谓词读
        predicate_reads_.erase(txn_id);

        // 清理 rw 依赖图
        auto in_it = rw_in_edges_.find(txn_id);
        if (in_it != rw_in_edges_.end()) {
            for (txn_id_t src : in_it->second) {
                rw_out_edges_[src].erase(txn_id);
            }
            rw_in_edges_.erase(in_it);
        }
        auto out_it = rw_out_edges_.find(txn_id);
        if (out_it != rw_out_edges_.end()) {
            for (txn_id_t dst : out_it->second) {
                rw_in_edges_[dst].erase(txn_id);
            }
            rw_out_edges_.erase(out_it);
        }
    }

private:
    // ========== 内部工具函数（调用前需持有 latch_）==========

    /** 添加一条 rw 反依赖 reader ->rw writer（幂等） */
    void add_rw_dep_nolock(txn_id_t reader, txn_id_t writer) {
        rw_out_edges_[reader].insert(writer);
        rw_in_edges_[writer].insert(reader);
    }

    /**
     * 检查 SSI 危险结构（需持有 latch_）
     *
     * 危险结构：Tin ->rw Tpivot ->rw Tout
     * 条件：
     *   (1) 三个事务的执行区间存在重叠（通过"至少一个仍活跃或提交时间存在交叉"近似）
     *   (2) Tin == Tout（成环），或 Tout 提交早于 Tin
     *
     * 本题约定 current_txn 为新增依赖的事务（即可能被 abort 的对象）。
     * 检查以 current_txn 为 pivot/tin/tout 的三种模式。
     */
    bool check_dangerous_structure_nolock(txn_id_t current_txn) {
        // 模式1：current_txn 作为 Tpivot
        //        找所有 Tin ->rw current_txn ->rw Tout
        {
            auto in_it = rw_in_edges_.find(current_txn);
            auto out_it = rw_out_edges_.find(current_txn);
            if (in_it != rw_in_edges_.end() && out_it != rw_out_edges_.end()) {
                for (txn_id_t tin : in_it->second) {
                    if (aborted_txns_.count(tin)) continue;
                    for (txn_id_t tout : out_it->second) {
                        if (aborted_txns_.count(tout)) continue;
                        if (tin == tout) return true;  // 成环
                        if (is_tout_before_tin(tout, tin)) return true;
                    }
                }
            }
        }
        // 模式2：current_txn 作为 Tout
        //        找所有 Tin ->rw Tpivot ->rw current_txn
        {
            auto in_it = rw_in_edges_.find(current_txn);
            if (in_it != rw_in_edges_.end()) {
                for (txn_id_t pivot : in_it->second) {
                    if (aborted_txns_.count(pivot)) continue;
                    auto pivot_in_it = rw_in_edges_.find(pivot);
                    if (pivot_in_it == rw_in_edges_.end()) continue;
                    for (txn_id_t tin : pivot_in_it->second) {
                        if (aborted_txns_.count(tin)) continue;
                        if (tin == current_txn) return true;  // 成环
                        if (is_tout_before_tin(current_txn, tin)) return true;
                    }
                }
            }
        }
        // 模式3：current_txn 作为 Tin
        //        找所有 current_txn ->rw Tpivot ->rw Tout，且 Tout == current_txn 或 Tout 提交早于 current_txn
        {
            auto out_it = rw_out_edges_.find(current_txn);
            if (out_it != rw_out_edges_.end()) {
                for (txn_id_t pivot : out_it->second) {
                    if (aborted_txns_.count(pivot)) continue;
                    auto pivot_out_it = rw_out_edges_.find(pivot);
                    if (pivot_out_it == rw_out_edges_.end()) continue;
                    for (txn_id_t tout : pivot_out_it->second) {
                        if (aborted_txns_.count(tout)) continue;
                        if (tout == current_txn) return true;  // 成环
                        if (is_tout_before_tin(tout, current_txn)) return true;
                    }
                }
            }
        }
        return false;
    }

    /**
     * 判断 tout 是否提交早于 tin（即 tout 的提交时间戳 < tin 的提交时间戳）
     * 或 tout 已提交而 tin 仍活跃（tout 早于 tin 提交）
     */
    bool is_tout_before_tin(txn_id_t tout, txn_id_t tin) const {
        bool tout_committed = committed_txns_.count(tout) > 0;
        bool tin_committed = committed_txns_.count(tin) > 0;

        if (tout_committed && !tin_committed) {
            // tout 已提交，tin 还未提交 → tout 提交早于 tin
            return true;
        }
        if (tout_committed && tin_committed) {
            // 都已提交，比较提交时间戳
            return committed_txns_.at(tout) < committed_txns_.at(tin);
        }
        return false;
    }

    /**
     * 检查记录数据是否满足谓词条件（用于 INSERT/UPDATE 时的谓词读依赖检测）
     * 使用 tab_cols 进行偏移计算（需要调用方提供，这里简化为只检查空条件=全表匹配）
     */
    bool record_matches_conditions(const char* data, size_t data_len,
                                   const std::vector<Condition>& conds,
                                   const std::string& tab_name) {
        // 简化实现：条件非空时保守地认为可能匹配
        // 精确实现需要表元数据（ColMeta）来计算偏移，由执行器层传入匹配函数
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
};
