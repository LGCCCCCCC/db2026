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
// 文件作用：COUNT 索引聚合执行器（CountIndexAggregateExecutor）。当
//   "单表 COUNT + 索引首列有等值条件"时，不扫描数据文件，直接沿索引叶节点
//   统计命中条目数，O(log N + K) 替代全表哈希聚合（对应 planner 的
//   try_count_index_aggregate 改写）。
//
// 核心成员：
//   ih_ / index_col_names_ —— 目标索引句柄 / 索引列
//   conds_ —— 索引等值前缀条件
//   cols_ —— 输出列（COUNT 结果）
//
// 仅 MVCC 隔离级别下启用（planner 判定），执行期按索引键精确计数。
// ============================================================================

#include <cfloat>
#include <climits>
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

// COUNT 索引聚合执行器：在 [prefix+极小后缀, prefix+极大后缀] 范围内对索引条目
// 计数（不逐条取堆记录），替代全表哈希聚合的 O(N)（Post-crash checker 的
// EXEC_BATCH 校验查询瓶颈）。
//
// 适用形状（由规划器 try_index_aggregate_rewrite 保证）：
//   SELECT COUNT(col|*) FROM t WHERE <条件全部落在索引列上，且前导索引列有 EQ 条件>
// 前缀固定后，扫描范围恰好覆盖该分区，计数即答案。
//
// 可见性：无版本链（table_has_version_chains==false）时索引条目即提交数据，
// 直接计数；有版本链时逐条目 get_visible_version 判定 + 残余条件求值。
// COUNT 空结果返回 0（与 AggregateExecutor 一致），无 NULL 语义。
class CountIndexAggregateExecutor : public AbstractExecutor {
private:
    SmManager *sm_manager_;
    std::string tab_name_;
    std::vector<Condition> conds_;
    std::vector<std::string> index_col_names_;
    IndexMeta index_meta_;
    IxIndexHandle *ih_ = nullptr;
    RmFileHandle *fh_ = nullptr;
    std::vector<ColMeta> full_cols_;   // 表列元数据（记录布局偏移）
    std::vector<ColMeta> cols_;        // 输出列（单个 COUNT 列）
    size_t len_ = 0;

    // 等值前缀：索引从头开始连续匹配 op==EQ 右值条件的列
    std::string prefix_;
    int prefix_bytes_ = 0;
    std::vector<Condition> residual_conds_;    // 未被前缀消费的条件（需取记录求值）

    std::string min_key_;                      // prefix + 极小后缀（扫描下界）
    std::string max_key_;                      // prefix + 极大后缀（扫描上界）
    RmRecord output_tuple_;
    std::vector<bool> null_flags_{false};
    bool has_tuple_ = false;
    size_t cursor_ = 0;
    bool fast_no_chains_ = false;              // 本表无版本链：索引条目即提交数据

    // 索引流本次已访问的 rid 集合（仅在需要补充扫描时维护）：补充扫描用
    // "该 rid 是否已被索引流覆盖" 作为去重判据，而非物理存在性。
    // 原因：并发 DELETE 在 delete_entry（摘索引条目）到 delete_record（物理删除）
    // 之间存在窗口——行"物理仍在但索引条目已摘除"。此时若按 fh_->is_record
    // 判定，补充扫描会把这条本快照可见的行误判为"普通扫描已处理"而丢弃
    // （索引流漏读，MIN/COUNT 语义分叉的直接根因）；反之若索引流已访问过该 rid
    // 而物理删除在扫描后完成，按物理存在性判定又会重复计数。因此统一按
    // "索引流覆盖"集合去重（ visible_index_records 的 seen 语义）。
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

    // 补充记录：快照开始后其他事务删除并提交、本快照仍应可见（索引条目已移除），
    // 返回满足全部查询条件的 (rid, 可见记录)。与 SeqScan 的 get_visible_absent_records 语义一致。
    std::vector<std::pair<Rid, RmRecord>> collect_visible_absent() {
        if (!needs_collect_) {
            return {};
        }
        // is_present = "该 rid 已被索引流覆盖"（index_rids_ 去重），而非物理存在性。
        // 见 index_rids_ 成员注释：W2 窗口（索引已摘、物理仍在）的行必须补回，
        // 而索引流已访问过的行不得重复计数。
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

    // 在分区范围内统计可见且满足残余条件的条目数。
    int count_visible_entries() {
        Iid lower = ih_->lower_bound(min_key_.data());
        Iid upper = ih_->upper_bound(max_key_.data());
        IxScan scan(ih_, lower, upper, sm_manager_->get_bpm());

        const bool index_only = residual_conds_.empty() && fast_no_chains_;
        int count = 0;
        std::string cur;
        while (!scan.is_end()) {
            scan.current_key(&cur);
            if (prefix_bytes_ > 0 && memcmp(cur.data(), prefix_.data(), prefix_bytes_) != 0) {
                break;  // 已越过本分区范围
            }
            Rid rid = scan.rid();
            if (needs_collect_) {
                index_rids_.insert(rid_key(rid));
            }
            if (index_only) {
                // 无残余条件且无版本链：索引条目即提交数据，直接计数
                ++count;
                scan.next();
                continue;
            }
            std::unique_ptr<RmRecord> rec;
            if (fetch_visible_record(rid, rec) &&
                (residual_conds_.empty() ||
                 eval_conds_on_record(rec->data, full_cols_, residual_conds_))) {
                ++count;
            }
            scan.next();
        }

        // 补充：已删除但本快照仍可见的记录
        count += static_cast<int>(collect_visible_absent().size());
        return count;
    }

public:
    // 构造：解析表/索引元数据与索引句柄，收集"等值前缀"（prefix_，从索引头开始连续
    // 匹配 op==EQ 右值条件的列）与残余条件（residual_conds_），预构建 prefix+极值后缀
    // 的扫描键（min_key_/max_key_），输出列固定为单个 INT 类型 COUNT。
    CountIndexAggregateExecutor(SmManager *sm_manager, std::string tab_name,
                                std::vector<Condition> conds,
                                std::vector<std::string> index_col_names,
                                std::vector<TabCol> output_cols,
                                Context *context) {
        sm_manager_ = sm_manager;
        context_ = context;
        tab_name_ = std::move(tab_name);
        conds_ = std::move(conds);
        index_col_names_ = std::move(index_col_names);

        TabMeta &tab = sm_manager_->db_.get_table(tab_name_);
        index_meta_ = *tab.get_index_meta(index_col_names_);
        const std::string index_name =
            sm_manager_->get_ix_manager()->get_index_name(tab_name_, index_col_names_);
        ih_ = sm_manager_->ihs_.at(index_name).get();
        fh_ = sm_manager_->fhs_.at(tab_name_).get();
        full_cols_ = tab.cols;

        // 收集等值前缀，并标记被消费的条件
        std::vector<const Condition *> consumed;
        for (const auto &icol : index_meta_.cols) {
            auto cond_it = std::find_if(conds_.begin(), conds_.end(), [&](const Condition &c) {
                return c.is_rhs_val && c.op == OP_EQ && c.rhs_val.raw != nullptr &&
                       c.lhs_col.col_name == icol.name &&
                       (c.lhs_col.tab_name.empty() || c.lhs_col.tab_name == tab_name_);
            });
            if (cond_it == conds_.end()) {
                break;  // 前缀到此为止
            }
            prefix_.append(cond_it->rhs_val.raw->data, icol.len);
            consumed.push_back(&(*cond_it));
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

        // 输出列：COUNT 恒为 INT
        ColMeta output_col;
        output_col.tab_name = "";
        output_col.name = output_cols.empty() ? "count" : output_cols[0].col_name;
        output_col.offset = 0;
        output_col.type = TYPE_INT;
        output_col.len = sizeof(int);
        cols_.push_back(output_col);
        len_ = sizeof(int);

        output_tuple_ = RmRecord(static_cast<int>(len_));
        memset(output_tuple_.data, 0, len_);

        // 预构建 prefix + 极值后缀 的扫描键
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

    // 开始迭代：探测表级"无版本链"快速路径与未稳定条目状态，调用 count_visible_entries
    // 在分区范围内统计可见条目数（含补充删除行），把结果写回输出元组
    void beginTuple() override {
        cursor_ = 0;
        has_tuple_ = true;

        fast_no_chains_ = (context_ == nullptr || context_->mvcc_mgr_ == nullptr ||
                           !context_->mvcc_mgr_->table_has_version_chains(tab_name_));
        needs_collect_ = !fast_no_chains_ && context_ != nullptr && context_->mvcc_mgr_ != nullptr &&
                         context_->txn_ != nullptr &&
                         is_mvcc_level(context_->txn_->get_isolation_level()) &&
                         context_->mvcc_mgr_->table_has_unsettled_entries(tab_name_);
        if (needs_collect_) {
            index_rids_.clear();
        }

        int count = count_visible_entries();
        memcpy(output_tuple_.data, &count, sizeof(int));
    }

    // 推进（单行输出：首次推进后即进入结束态）
    void nextTuple() override {
        if (cursor_ == 0) {
            cursor_ = 1;
        }
    }

    // 迭代结束判断：单行输出，推进一次即结束
    bool is_end() const override { return !has_tuple_ || cursor_ > 0; }

    // 输出元组长度（INT 的 COUNT）
    size_t tupleLen() const override { return len_; }

    // 输出列元数据（单个 COUNT 列）
    const std::vector<ColMeta> &cols() const override { return cols_; }

    // 执行器类型名
    std::string getType() override { return "CountIndexAggregateExecutor"; }

    // 按 TabCol 查输出列元数据
    ColMeta get_col_offset(const TabCol &target) override { return *get_col(cols_, target); }

    // 当前行 RID（聚合器返回抽象占位）
    Rid &rid() override { return _abstract_rid; }

    // 返回当前输出元组（拷贝 COUNT 结果）
    std::unique_ptr<RmRecord> Next() override {
        if (is_end()) return nullptr;
        auto rec = std::make_unique<RmRecord>(static_cast<int>(len_));
        memcpy(rec->data, output_tuple_.data, len_);
        return rec;
    }

    // 返回 NULL 标记（COUNT 恒非 NULL）
    const std::vector<bool> *null_flags() const override { return &null_flags_; }
};
