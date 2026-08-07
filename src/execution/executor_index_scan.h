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

#include <limits>

#include "execution_defs.h"
#include "execution_manager.h"
#include "executor_abstract.h"
#include "index/ix.h"
#include "optimizer/plan.h"
#include "system/sm.h"
#include "transaction/transaction_manager.h"

class IndexScanExecutor : public AbstractExecutor {
   private:
    std::string tab_name_;                      // 表名称
    TabMeta tab_;                               // 表的元数据
    std::vector<Condition> conds_;              // 扫描条件
    RmFileHandle *fh_;                          // 表的数据文件句柄
    std::vector<ColMeta> cols_;                 // 需要读取的字段
    size_t len_;                                // 选取出来的一条记录的长度
    std::vector<Condition> fed_conds_;          // 扫描条件，和conds_字段相同

    std::vector<std::string> index_col_names_;  // index scan涉及到的索引包含的字段
    IndexMeta index_meta_;                      // index scan涉及到的索引元数据

    Rid rid_;
    std::unique_ptr<RecScan> scan_;
    std::vector<Rid> rids_;
    std::vector<std::unique_ptr<RmRecord>> rows_;
    size_t cursor_ = 0;
    std::vector<OrderByPlan> order_bys_;
    int limit_ = -1;

    SmManager *sm_manager_;

    void fill_min_key_part(char *dest, const ColMeta &col) {
        if (col.type == TYPE_INT) {
            *reinterpret_cast<int *>(dest) = std::numeric_limits<int>::min();
        } else if (col.type == TYPE_FLOAT) {
            *reinterpret_cast<float *>(dest) = -std::numeric_limits<float>::max();
        } else {
            memset(dest, 0, col.len);
        }
    }

    void fill_max_key_part(char *dest, const ColMeta &col) {
        if (col.type == TYPE_INT) {
            *reinterpret_cast<int *>(dest) = std::numeric_limits<int>::max();
        } else if (col.type == TYPE_FLOAT) {
            *reinterpret_cast<float *>(dest) = std::numeric_limits<float>::max();
        } else {
            memset(dest, 0xff, col.len);
        }
    }

    const Condition *find_bound_cond(const std::string &col_name, CompOp op) const {
        auto pos = std::find_if(fed_conds_.begin(), fed_conds_.end(), [&](const Condition &item) {
            return item.is_rhs_val && item.op == op && item.lhs_col.tab_name == tab_name_ &&
                   item.lhs_col.col_name == col_name;
        });
        return pos == fed_conds_.end() ? nullptr : &(*pos);
    }

    bool has_eq_cond(const std::string &col_name) const {
        return find_bound_cond(col_name, OP_EQ) != nullptr;
    }

    bool can_use_index_order() const {
        if (order_bys_.size() != 1) {
            return false;
        }
        const auto &order_col = order_bys_.front().col;
        if (order_col.tab_name != tab_name_) {
            return false;
        }
        auto order_pos = std::find(index_col_names_.begin(), index_col_names_.end(), order_col.col_name);
        if (order_pos == index_col_names_.end()) {
            return false;
        }
        for (auto it = index_col_names_.begin(); it != order_pos; ++it) {
            if (!has_eq_cond(*it)) {
                return false;
            }
        }
        return true;
    }

    void append_ordered_candidate(const Rid &candidate,
                                  std::vector<std::pair<Rid, std::unique_ptr<RmRecord>>> *ordered_rows) {
        std::unique_ptr<RmRecord> rec;
        if (context_ != nullptr && context_->txn_mgr_ != nullptr) {
            rec = context_->txn_mgr_->visible_record(context_->txn_, tab_name_, fh_, candidate);
        } else {
            rec = fh_->get_record(candidate, context_);
        }
        if (rec != nullptr && eval_conds(cols_, fed_conds_, rec.get())) {
            ordered_rows->emplace_back(candidate, std::move(rec));
        }
    }

    bool ordered_limit_reached(size_t row_count) const {
        return limit_ >= 0 && row_count >= static_cast<size_t>(limit_);
    }

   public:
    IndexScanExecutor(SmManager *sm_manager, std::string tab_name, std::vector<Condition> conds, std::vector<std::string> index_col_names,
                      Context *context)
        : IndexScanExecutor(sm_manager, std::move(tab_name), std::move(conds), std::move(index_col_names),
                            std::vector<OrderByPlan>(), -1, context) {}

    IndexScanExecutor(SmManager *sm_manager, std::string tab_name, std::vector<Condition> conds,
                      std::vector<std::string> index_col_names, std::vector<OrderByPlan> order_bys, int limit,
                      Context *context) {
        sm_manager_ = sm_manager;
        context_ = context;
        tab_name_ = std::move(tab_name);
        tab_ = sm_manager_->db_.get_table(tab_name_);
        conds_ = std::move(conds);
        // index_no_ = index_no;
        index_col_names_ = index_col_names;
        index_meta_ = *(tab_.get_index_meta(index_col_names_));
        fh_ = sm_manager_->fhs_.at(tab_name_).get();
        cols_ = tab_.cols;
        len_ = cols_.back().offset + cols_.back().len;
        std::map<CompOp, CompOp> swap_op = {
            {OP_EQ, OP_EQ}, {OP_NE, OP_NE}, {OP_LT, OP_GT}, {OP_GT, OP_LT}, {OP_LE, OP_GE}, {OP_GE, OP_LE},
        };

        for (auto &cond : conds_) {
            if (cond.lhs_col.tab_name != tab_name_) {
                // lhs is on other table, now rhs must be on this table
                assert(!cond.is_rhs_val && cond.rhs_col.tab_name == tab_name_);
                // swap lhs and rhs
                std::swap(cond.lhs_col, cond.rhs_col);
                cond.op = swap_op.at(cond.op);
            }
        }
        fed_conds_ = conds_;
        order_bys_ = std::move(order_bys);
        limit_ = limit;
    }

    void beginTuple() override {
        rids_.clear();
        rows_.clear();
        cursor_ = 0;

        std::vector<char> key(index_meta_.col_tot_len);
        int offset = 0;
        bool all_eq = true;
        for (const auto &index_col_name : index_col_names_) {
            auto cond = std::find_if(fed_conds_.begin(), fed_conds_.end(), [&](const Condition &item) {
                return item.is_rhs_val && item.op == OP_EQ && item.lhs_col.tab_name == tab_name_ &&
                       item.lhs_col.col_name == index_col_name;
            });
            if (cond == fed_conds_.end()) {
                all_eq = false;
                break;
            }
            auto col = tab_.get_col(index_col_name);
            memcpy(key.data() + offset, cond->rhs_val.raw->data, col->len);
            offset += col->len;
        }

        std::string ix_name = sm_manager_->get_ix_manager()->get_index_name(tab_name_, index_col_names_);
        auto ih = sm_manager_->ihs_.at(ix_name).get();
        std::vector<Rid> candidates;
        if (all_eq) {
            Rid rid;
            if (index_col_names_.size() == index_meta_.cols.size() &&
                ih->get_unique_value(key.data(), &rid, context_ == nullptr ? nullptr : context_->txn_)) {
                candidates.push_back(rid);
            } else if (index_col_names_.size() != index_meta_.cols.size()) {
                ih->get_value(key.data(), &candidates, context_ == nullptr ? nullptr : context_->txn_);
            }
        } else {
            if (context_ != nullptr && context_->txn_mgr_ != nullptr && context_->record_select_) {
                context_->txn_mgr_->reserve_read_range(context_->txn_, tab_name_, index_col_names_, fed_conds_);
            }

            // Keep leaf positions stable while deriving bounds and copying RIDs.
            auto index_read_guard = ih->acquire_read_guard();
            Iid lower = ih->leaf_begin();
            Iid upper = ih->leaf_end();
            CompOp lower_op = OP_GE;
            CompOp upper_op = OP_LE;

            std::vector<char> lower_key(index_meta_.col_tot_len);
            std::vector<char> upper_key(index_meta_.col_tot_len);
            int key_offset = 0;
            for (const auto &index_col : index_meta_.cols) {
                fill_min_key_part(lower_key.data() + key_offset, index_col);
                fill_max_key_part(upper_key.data() + key_offset, index_col);
                key_offset += index_col.len;
            }

            bool matched_prefix = false;
            bool closed_prefix = false;
            key_offset = 0;
            for (size_t col_idx = 0; col_idx < index_meta_.cols.size(); ++col_idx) {
                const auto &index_col = index_meta_.cols[col_idx];
                const Condition *eq = find_bound_cond(index_col.name, OP_EQ);
                if (eq != nullptr && !closed_prefix) {
                    memcpy(lower_key.data() + key_offset, eq->rhs_val.raw->data, index_col.len);
                    memcpy(upper_key.data() + key_offset, eq->rhs_val.raw->data, index_col.len);
                    matched_prefix = true;
                    key_offset += index_col.len;
                    continue;
                }

                const Condition *gt = find_bound_cond(index_col.name, OP_GT);
                const Condition *ge = find_bound_cond(index_col.name, OP_GE);
                const Condition *lt = find_bound_cond(index_col.name, OP_LT);
                const Condition *le = find_bound_cond(index_col.name, OP_LE);
                const Condition *best_lower = nullptr;
                if (gt != nullptr) {
                    best_lower = gt;
                }
                if (ge != nullptr && (best_lower == nullptr ||
                                      compare_raw_value(ge->rhs_val.raw->data, best_lower->rhs_val.raw->data,
                                                        index_col.type, index_col.len) > 0)) {
                    best_lower = ge;
                }
                const Condition *best_upper = nullptr;
                if (lt != nullptr) {
                    best_upper = lt;
                }
                if (le != nullptr && (best_upper == nullptr ||
                                      compare_raw_value(le->rhs_val.raw->data, best_upper->rhs_val.raw->data,
                                                        index_col.type, index_col.len) < 0)) {
                    best_upper = le;
                }

                if (!closed_prefix && (best_lower != nullptr || best_upper != nullptr)) {
                    if (best_lower != nullptr) {
                        memcpy(lower_key.data() + key_offset, best_lower->rhs_val.raw->data, index_col.len);
                        lower_op = best_lower->op;
                        if (lower_op == OP_GT) {
                            int suffix_offset = key_offset + index_col.len;
                            for (size_t i = col_idx + 1; i < index_meta_.cols.size(); ++i) {
                                fill_max_key_part(lower_key.data() + suffix_offset, index_meta_.cols[i]);
                                suffix_offset += index_meta_.cols[i].len;
                            }
                        }
                    }
                    if (best_upper != nullptr) {
                        memcpy(upper_key.data() + key_offset, best_upper->rhs_val.raw->data, index_col.len);
                        upper_op = best_upper->op;
                        if (upper_op == OP_LT) {
                            int suffix_offset = key_offset + index_col.len;
                            for (size_t i = col_idx + 1; i < index_meta_.cols.size(); ++i) {
                                fill_min_key_part(upper_key.data() + suffix_offset, index_meta_.cols[i]);
                                suffix_offset += index_meta_.cols[i].len;
                            }
                        }
                    }
                    matched_prefix = true;
                    closed_prefix = true;
                    break;
                }

                closed_prefix = true;
                break;
            }
            if (!matched_prefix) {
                return;
            }
            lower = (lower_op == OP_GT) ? ih->upper_bound(lower_key.data()) : ih->lower_bound(lower_key.data());
            upper = (upper_op == OP_LT) ? ih->lower_bound(upper_key.data()) : ih->upper_bound(upper_key.data());
            const bool empty_range =
                ih->range_is_empty(lower_key.data(), upper_key.data(), lower, upper);
            if (can_use_index_order()) {
                if (limit_ == 0) {
                    return;
                }
                if (!empty_range) {
                    if (order_bys_.front().is_desc) {
                        for (IxReverseScan scan(ih, lower, upper, sm_manager_->get_bpm()); !scan.is_end();
                             scan.next()) {
                            candidates.push_back(scan.rid());
                        }
                    } else {
                        for (IxScan scan(ih, lower, upper, sm_manager_->get_bpm()); !scan.is_end(); scan.next()) {
                            candidates.push_back(scan.rid());
                        }
                    }
                }
                // The guard is needed only while B+ tree cursors are live.
                // Heap reads, MVCC reconstruction and predicate evaluation
                // must not hold off structural index writers.
                index_read_guard.unlock();
                std::vector<std::pair<Rid, std::unique_ptr<RmRecord>>> ordered_rows;
                for (const auto &candidate : candidates) {
                    append_ordered_candidate(candidate, &ordered_rows);
                    if (ordered_limit_reached(ordered_rows.size())) {
                        break;
                    }
                }
                if (context_ != nullptr && context_->txn_mgr_ != nullptr && context_->record_select_) {
                    context_->txn_mgr_->record_select(context_->txn_, tab_name_, fed_conds_, ordered_rows);
                }
                for (auto &row : ordered_rows) {
                    rids_.push_back(row.first);
                    rows_.push_back(std::move(row.second));
                }
                if (!rids_.empty()) {
                    rid_ = rids_[0];
                }
                return;
            }
            if (!empty_range) {
                for (IxScan scan(ih, lower, upper, sm_manager_->get_bpm()); !scan.is_end(); scan.next()) {
                    candidates.push_back(scan.rid());
                }
            }
        }

        if (context_ != nullptr && context_->txn_mgr_ != nullptr) {
            if (all_eq && candidates.size() == 1 && context_->record_select_) {
                context_->txn_mgr_->reserve_read_owner(context_->txn_, tab_name_, candidates.front());
            }
            auto visible = context_->txn_mgr_->visible_index_records(
                context_->txn_, tab_name_, fh_, cols_, fed_conds_, candidates, index_col_names_,
                context_->record_select_);
            for (auto &row : visible) {
                rids_.push_back(row.first);
                rows_.push_back(std::move(row.second));
            }
            if (!rids_.empty()) {
                rid_ = rids_[0];
            }
            return;
        }

        for (const auto &candidate : candidates) {
            auto rec = fh_->get_record(candidate, context_);
            if (eval_conds(cols_, fed_conds_, rec.get())) {
                rids_.push_back(candidate);
                rows_.push_back(std::move(rec));
            }
        }
        if (!rids_.empty()) {
            rid_ = rids_[0];
        }
    }

    void nextTuple() override {
        if (cursor_ < rids_.size()) {
            cursor_++;
        }
        if (!is_end()) {
            rid_ = rids_[cursor_];
        }
    }

    std::unique_ptr<RmRecord> Next() override {
        if (is_end()) {
            return nullptr;
        }
        return std::move(rows_[cursor_]);
    }

    bool try_fast_count(size_t *count) override {
        if (context_ != nullptr && context_->txn_mgr_ != nullptr && context_->record_select_) {
            return false;
        }
        beginTuple();
        *count = rids_.size();
        return true;
    }

    bool is_end() const override { return cursor_ >= rids_.size(); }

    size_t tupleLen() const override { return len_; }

    const std::vector<ColMeta> &cols() const override { return cols_; }

    ColMeta get_col_offset(const TabCol &target) override { return *get_col(cols_, target); }

    Rid &rid() override { return rid_; }
};
