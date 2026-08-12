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
// 文件头注释（2026 备赛注释工程：仅增加注释，未改动任何代码）
// ----------------------------------------------------------------------------
// 文件作用：MIN/MAX 索引聚合执行器（MinMaxIndexAggregateExecutor）。当
//   "单表 MIN/MAX + 聚合列之前所有索引列均有等值条件"时，利用 B+ 树有序性，
//   MAX 取该区间最右键、MIN 取最左键，O(log N) 求解（对应 planner 的
//   try_minmax_index_aggregate 改写）。
//
// 核心成员：
//   agg_col_ —— 聚合列（必须是指数中第一个非等值前缀列）
//   agg_type_ —— AGG_MIN / AGG_MAX
//   ih_ —— 目标索引句柄
//
// 仅 MVCC 隔离级别下启用（planner 判定）；执行期对索引键区间首尾求值。
// ============================================================================

#include <float.h>
#include <limits.h>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

#include "execution_defs.h"
#include "execution_manager.h"
#include "executor_abstract.h"
#include "index/ix.h"
#include "system/sm.h"
#include "transaction/mvcc_manager.h"
#include "transaction/txn_defs.h"

// MIN/MAX 索引聚合执行器：利用复合索引的有序性以 O(log N + k) 求解，
// 替代全表哈希聚合的 O(N)（Post-crash checker 的 EXEC_BATCH 校验查询瓶颈）。
//
// 适用形状（由规划器 try_index_aggregate_rewrite 保证）：
//   SELECT MIN/MAX(agg_col) FROM t WHERE <前导索引列全部 op==EQ 右值条件>
// 其中 agg_col 是复合索引中紧跟在等值前缀之后的首列。等值前缀固定后，
// 剩余索引列（含 agg_col）按字典序排列，因此：
//   - MIN：从 lower_bound(prefix + 极小后缀) 正向取第一个前缀匹配条目；
//   - MAX：从 predecessor(prefix + 极大后缀, inclusive=true) 逐次取前驱，
//          第一个前缀匹配条目即最大值。
//
// 可见性：无版本链（table_has_version_chains==false）时索引条目即提交数据，
// 直接按索引键取极值，无需取堆记录；有版本链时逐条目 get_visible_version 判定。
//
// 空结果语义：SQL MIN/MAX 对空集返回 NULL，通过 null_flags_ 旁路传给线协议层
// （绝不能伪造 0：Delivery 会把空分区误判成存在一笔 o_id=0 的待配送订单）。
class MinMaxIndexAggregateExecutor : public AbstractExecutor {
private:
    SmManager *sm_manager_;
    std::string tab_name_;
    std::vector<Condition> conds_;
    std::vector<std::string> index_col_names_;
    IndexMeta index_meta_;
    IxIndexHandle *ih_ = nullptr;
    RmFileHandle *fh_ = nullptr;
    std::vector<ColMeta> full_cols_;   // 表列元数据（记录布局偏移）
    ColMeta agg_input_col_;            // 被聚合列的表列元数据
    ColMeta output_col_;               // 输出列（offset=0）
    std::vector<ColMeta> cols_;
    size_t len_ = 0;
    AggType agg_type_ = AGG_MAX;

    // 等值前缀：索引中位于被聚合列之前的列，均要求 op==EQ 右值条件
    std::string prefix_;                       // 前缀字节（按索引列顺序拼接）
    int prefix_bytes_ = 0;
    std::vector<Condition> residual_conds_;    // 未被前缀消费的条件（需取记录求值）
    int agg_index_offset_ = 0;                 // 被聚合列在索引键中的偏移
    int agg_index_len_ = 0;                    // 被聚合列在索引键中的长度

    std::string min_key_;                      // prefix + 极小后缀（搜索下界）
    std::string max_key_;                      // prefix + 极大后缀（搜索上界）
    RmRecord output_tuple_;
    std::vector<bool> null_flags_{false};
    bool has_tuple_ = false;
    bool found_value_ = false;
    size_t cursor_ = 0;
    bool fast_no_chains_ = false;              // 本表无版本链：索引条目即提交数据

    // 索引流本次已访问的 rid 集合（仅在需要补充扫描时维护）：补充扫描用
    // "该 rid 是否已被索引流覆盖" 作为去重判据，而非物理存在性。
    // 原因：并发 DELETE 在 delete_entry（摘索引条目）到 delete_record（物理删除）
    // 之间存在窗口——行"物理仍在但索引条目已摘除"。此时若按 fh_->is_record
    // 判定，补充扫描会把这条本快照可见的行误判为"普通扫描已处理"而丢弃，
    // MIN 会漏掉真正的极小值返回偏大结果（Delivery earliest-order 交叉校验
    // MIN vs COUNT 分叉的直接根因）；反之若索引流已访问过该 rid 而物理删除在
    // 扫描后完成，按物理存在性判定又会重复计数。因此统一按"索引流覆盖"集合
    // 去重（ visible_index_records 的 seen 语义）。
    std::unordered_set<uint64_t> index_rids_;
    bool needs_collect_ = false;               // 需要补充扫描（有版本链且有未稳定条目）

    // 把 (page_no, slot_no) 打包成 64 位唯一键（索引流覆盖集合去重用）
    static uint64_t rid_key(const Rid &r) {
        return (static_cast<uint64_t>(static_cast<uint32_t>(r.page_no)) << 32) |
               static_cast<uint32_t>(r.slot_no);
    }

    // 取 rid 的 MVCC 可见版本；不可见返回 false。
    bool fetch_visible_record(const Rid &rid, std::unique_ptr<RmRecord> &out) {
        if (fast_no_chains_) {
            try {
                out = fh_->get_record(rid, context_);
            } catch (...) {
                return false;
            }
            return out != nullptr;
        }
        if (context_ == nullptr || context_->mvcc_mgr_ == nullptr || context_->txn_ == nullptr ||
            !is_mvcc_level(context_->txn_->get_isolation_level())) {
            try {
                out = fh_->get_record(rid, context_);
            } catch (...) {
                return false;
            }
            return out != nullptr;
        }
        std::unique_ptr<RmRecord> ver;
        int result = context_->mvcc_mgr_->get_visible_version(
            tab_name_, rid,
            context_->txn_->get_transaction_id(),
            context_->txn_->get_start_ts(),
            context_->txn_->get_active_at_begin(),
            ver);
        if (result == 0) {
            try {
                out = fh_->get_record(rid, context_);
            } catch (...) {
                return false;
            }
            return out != nullptr;
        }
        if (result == 1 && ver != nullptr) {
            out = std::move(ver);
            return true;
        }
        return false;
    }

    // 条目可见且满足残余条件时返回 true，并把可见记录放到 out。
    bool entry_ok(const Rid &rid, std::unique_ptr<RmRecord> &out) {
        if (!fetch_visible_record(rid, out)) return false;
        if (!residual_conds_.empty() &&
            !eval_conds_on_record(out->data, full_cols_, residual_conds_)) {
            return false;
        }
        return true;
    }

    // 把极值字节写入输出元组的聚合列偏移处
    void write_output(const char *value_bytes) {
        memcpy(output_tuple_.data + output_col_.offset, value_bytes, agg_input_col_.len);
    }

    // 值比较：slot 是否小于/大于当前输出（用于将补充记录归并进极值）
    bool value_less_than_output(const char *slot) const {
        if (agg_input_col_.type == TYPE_INT) {
            int l, r;
            memcpy(&l, slot, sizeof(int));
            memcpy(&r, output_tuple_.data + output_col_.offset, sizeof(int));
            return l < r;
        }
        if (agg_input_col_.type == TYPE_FLOAT) {
            float l, r;
            memcpy(&l, slot, sizeof(float));
            memcpy(&r, output_tuple_.data + output_col_.offset, sizeof(float));
            return l < r;
        }
        return memcmp(slot, output_tuple_.data + output_col_.offset, agg_input_col_.len) < 0;
    }

    bool value_greater_than_output(const char *slot) const {
        if (agg_input_col_.type == TYPE_INT) {
            int l, r;
            memcpy(&l, slot, sizeof(int));
            memcpy(&r, output_tuple_.data + output_col_.offset, sizeof(int));
            return l > r;
        }
        if (agg_input_col_.type == TYPE_FLOAT) {
            float l, r;
            memcpy(&l, slot, sizeof(float));
            memcpy(&r, output_tuple_.data + output_col_.offset, sizeof(float));
            return l > r;
        }
        return memcmp(slot, output_tuple_.data + output_col_.offset, agg_input_col_.len) > 0;
    }

    // 补充记录：快照开始后其他事务删除并提交、本快照仍应可见（索引条目已移除），
    // 返回满足全部查询条件的 (rid, 可见记录)。与 SeqScan 的 get_visible_absent_records 语义一致。
    std::vector<std::pair<Rid, RmRecord>> collect_visible_absent() {
        if (!needs_collect_) {
            return {};
        }
        // is_present = "该 rid 已被索引流覆盖"（index_rids_ 去重），而非物理存在性。
        // 见 index_rids_ 成员注释：W2 窗口（索引已摘、物理仍在）的行必须补回，
        // 而索引流已访问过的行不得重复归并。
        return context_->mvcc_mgr_->get_visible_absent_records(
            tab_name_,
            context_->txn_->get_transaction_id(),
            context_->txn_->get_start_ts(),
            context_->txn_->get_active_at_begin(),
            [this](const Rid& r) { return index_rids_.count(rid_key(r)) > 0; },
            [this](const char* data) {
                return conds_.empty() || eval_conds_on_record(data, full_cols_, conds_);
            });
    }

    // 正向扫描取 MIN：第一个前缀匹配且可见的条目即为分区最小值。
    // 注意：索引中找到候选后不能直接返回 —— 快照开始后被其他事务删除提交的记录
    // （索引条目已移除，无法经索引定位）可能更小，必须与补充记录归并。
    bool find_min_value() {
        Iid lower = ih_->lower_bound(min_key_.data());
        Iid upper = ih_->upper_bound(max_key_.data());
        IxScan scan(ih_, lower, upper, sm_manager_->get_bpm());

        const bool index_only = residual_conds_.empty() && fast_no_chains_;
        bool has = false;
        std::string cur;
        while (!scan.is_end()) {
            scan.current_key(&cur);
            if (prefix_bytes_ > 0 && memcmp(cur.data(), prefix_.data(), prefix_bytes_) != 0) {
                break;  // 已越过本分区范围
            }
            if (index_only) {
                // 无残余条件且无版本链：索引键本身即提交值，无需取堆记录
                write_output(cur.data() + agg_index_offset_);
                has = true;
                break;  // 有序扫描，第一个条目即最小值；fast_no_chains_ 时补充记录必为空
            }
            Rid rid = scan.rid();
            if (needs_collect_) {
                index_rids_.insert(rid_key(rid));
            }
            std::unique_ptr<RmRecord> rec;
            if (entry_ok(rid, rec)) {
                write_output(rec->data + agg_input_col_.offset);
                has = true;
                break;  // 索引按 (prefix, agg_col, ...) 递增，第一个可见条目即最小值
            }
            scan.next();
        }

        // 补充：已删除但本快照仍可见的记录（其索引条目已移除，无法经索引定位），
        // 可能比索引中找到的候选更小，必须归并。
        for (const auto &pr : collect_visible_absent()) {
            const char *val = pr.second.data + agg_input_col_.offset;
            if (!has || value_less_than_output(val)) {
                write_output(val);
                has = true;
            }
        }
        return has;
    }

    // 逆序取 MAX：从 prefix+极大后缀 逐次取前驱，第一个前缀匹配即分区最大值。
    bool find_max_value() {
        const bool index_only = residual_conds_.empty() && fast_no_chains_;
        bool has = false;
        std::string search_key = max_key_;
        std::string cand;
        Rid rid;
        bool inclusive = true;
        while (ih_->predecessor(search_key.data(), &cand, &rid, inclusive)) {
            inclusive = false;  // 后续迭代严格取更小的前驱
            if (prefix_bytes_ > 0 && memcmp(cand.data(), prefix_.data(), prefix_bytes_) != 0) {
                break;  // 前驱已离开本分区：更小的键全部属于更早分区
            }
            if (needs_collect_) {
                index_rids_.insert(rid_key(rid));
            }
            if (index_only) {
                write_output(cand.data() + agg_index_offset_);
                has = true;
                break;  // 逆序第一个前缀匹配条目即最大值；fast_no_chains_ 时补充记录必为空
            }
            std::unique_ptr<RmRecord> rec;
            if (entry_ok(rid, rec)) {
                write_output(rec->data + agg_input_col_.offset);
                has = true;
                break;  // 逆序第一个可见条目即最大值
            }
            search_key = cand;
        }

        // 补充：已删除但本快照仍可见的记录，可能比索引中的候选更大，必须归并
        for (const auto &pr : collect_visible_absent()) {
            const char *val = pr.second.data + agg_input_col_.offset;
            if (!has || value_greater_than_output(val)) {
                write_output(val);
                has = true;
            }
        }
        return has;
    }

public:
    // 构造：解析表/索引元数据与索引句柄，定位被聚合列在索引键中的偏移
    // （agg_index_offset_），收集"等值前缀"（prefix_）与残余条件，预构建
    // prefix+极值后缀 的搜索键（min_key_/max_key_），输出列类型与被聚合列一致。
    MinMaxIndexAggregateExecutor(SmManager *sm_manager, std::string tab_name,
                                 std::vector<Condition> conds,
                                 std::vector<std::string> index_col_names,
                                 TabCol agg_col, AggType agg_type,
                                 std::vector<TabCol> output_cols,
                                 Context *context) {
        sm_manager_ = sm_manager;
        context_ = context;
        tab_name_ = std::move(tab_name);
        conds_ = std::move(conds);
        index_col_names_ = std::move(index_col_names);
        agg_type_ = agg_type;

        TabMeta &tab = sm_manager_->db_.get_table(tab_name_);
        index_meta_ = *tab.get_index_meta(index_col_names_);
        const std::string index_name =
            sm_manager_->get_ix_manager()->get_index_name(tab_name_, index_col_names_);
        ih_ = sm_manager_->ihs_.at(index_name).get();
        fh_ = sm_manager_->fhs_.at(tab_name_).get();
        full_cols_ = tab.cols;
        agg_input_col_ = *get_col(full_cols_, agg_col);

        // 定位被聚合列在索引键中的偏移
        agg_index_offset_ = 0;
        for (const auto &icol : index_meta_.cols) {
            if (icol.name == agg_col.col_name) break;
            agg_index_offset_ += icol.len;
        }
        agg_index_len_ = agg_input_col_.len;

        // 收集等值前缀，并标记被消费的条件
        std::vector<const Condition *> consumed;
        int offset = 0;
        for (const auto &icol : index_meta_.cols) {
            if (icol.name == agg_col.col_name) break;
            auto cond_it = std::find_if(conds_.begin(), conds_.end(), [&](const Condition &c) {
                return c.is_rhs_val && c.op == OP_EQ && c.rhs_val.raw != nullptr &&
                       c.lhs_col.col_name == icol.name &&
                       (c.lhs_col.tab_name.empty() || c.lhs_col.tab_name == tab_name_);
            });
            if (cond_it == conds_.end()) {
                throw InternalError("MinMaxIndexAggregate: missing EQ cond on index prefix column");
            }
            prefix_.append(cond_it->rhs_val.raw->data, icol.len);
            consumed.push_back(&(*cond_it));
            offset += icol.len;
        }
        prefix_bytes_ = static_cast<int>(prefix_.size());

        // 残余条件：未被前缀消费的
        for (const auto &c : conds_) {
            bool is_consumed = false;
            for (const auto *cc : consumed) {
                if (&c == cc) {
                    is_consumed = true;
                    break;
                }
            }
            if (!is_consumed) residual_conds_.push_back(c);
        }

        // 输出列：类型与被聚合列一致（COUNT 由 CountIndexAggregateExecutor 单独处理）
        output_col_.tab_name = "";
        output_col_.name = output_cols.empty() ? agg_col.col_name : output_cols[0].col_name;
        output_col_.offset = 0;
        output_col_.type = agg_input_col_.type;
        output_col_.len = agg_input_col_.len;
        cols_.push_back(output_col_);
        len_ = static_cast<size_t>(output_col_.len);

        output_tuple_ = RmRecord(static_cast<int>(len_));
        memset(output_tuple_.data, 0, len_);

        // 预构建 prefix + 极值后缀 的搜索键
        min_key_.assign(index_meta_.col_tot_len, '\0');
        max_key_.assign(index_meta_.col_tot_len, '\0');
        if (prefix_bytes_ > 0) {
            memcpy(min_key_.data(), prefix_.data(), prefix_bytes_);
            memcpy(max_key_.data(), prefix_.data(), prefix_bytes_);
        }
        int off = prefix_bytes_;
        for (const auto &icol : index_meta_.cols) {
            if (off + icol.len > index_meta_.col_tot_len) break;
            if (icol.type == TYPE_INT) {
                int vmin = INT32_MIN, vmax = INT32_MAX;
                memcpy(min_key_.data() + off, &vmin, sizeof(int));
                memcpy(max_key_.data() + off, &vmax, sizeof(int));
            } else if (icol.type == TYPE_FLOAT) {
                float fmin = -FLT_MAX, fmax = FLT_MAX;
                memcpy(min_key_.data() + off, &fmin, sizeof(float));
                memcpy(max_key_.data() + off, &fmax, sizeof(float));
            } else {  // TYPE_STRING
                memset(min_key_.data() + off, 0, icol.len);
                memset(max_key_.data() + off, 0xff, icol.len);
            }
            off += icol.len;
        }
    }

    // 开始迭代：探测"无版本链"快速路径与未稳定条目状态，按 AGG_MIN / AGG_MAX 分别
    // 调用 find_min_value / find_max_value 求极值；空结果置 NULL 标志（不能伪造 0）
    void beginTuple() override {
        cursor_ = 0;
        has_tuple_ = true;
        found_value_ = false;
        null_flags_[0] = false;
        memset(output_tuple_.data, 0, len_);

        fast_no_chains_ = (context_ == nullptr || context_->mvcc_mgr_ == nullptr ||
                           !context_->mvcc_mgr_->table_has_version_chains(tab_name_));
        needs_collect_ = !fast_no_chains_ && context_ != nullptr && context_->mvcc_mgr_ != nullptr &&
                         context_->txn_ != nullptr &&
                         is_mvcc_level(context_->txn_->get_isolation_level()) &&
                         context_->mvcc_mgr_->table_has_unsettled_entries(tab_name_);
        if (needs_collect_) {
            index_rids_.clear();
        }

        if (agg_type_ == AGG_MIN) {
            found_value_ = find_min_value();
        } else if (agg_type_ == AGG_MAX) {
            found_value_ = find_max_value();
        }
        // 空结果：MIN/MAX 必须返回 NULL，不能伪造 0
        if (!found_value_) {
            null_flags_[0] = true;
        }
    }

    // 推进（单行输出：首次推进后即进入结束态）
    void nextTuple() override {
        if (cursor_ == 0) {
            cursor_ = 1;
        }
    }

    // 迭代结束判断：单行输出，推进一次即结束
    bool is_end() const override { return !has_tuple_ || cursor_ > 0; }

    // 输出元组长度（与被聚合列类型一致）
    size_t tupleLen() const override { return len_; }

    // 输出列元数据（单个极值列）
    const std::vector<ColMeta> &cols() const override { return cols_; }

    // 执行器类型名
    std::string getType() override { return "MinMaxIndexAggregateExecutor"; }

    // 按 TabCol 查输出列元数据
    ColMeta get_col_offset(const TabCol &target) override { return *get_col(cols_, target); }

    // 当前行 RID（聚合器返回抽象占位）
    Rid &rid() override { return _abstract_rid; }

    // 返回当前输出元组（拷贝极值结果）
    std::unique_ptr<RmRecord> Next() override {
        if (is_end()) return nullptr;
        auto rec = std::make_unique<RmRecord>(static_cast<int>(len_));
        memcpy(rec->data, output_tuple_.data, len_);
        return rec;
    }

    // 返回 NULL 标记（空结果 MIN/MAX 为 NULL）
    const std::vector<bool> *null_flags() const override { return &null_flags_; }
};
