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
#include "execution_defs.h"
#include "execution_manager.h"
#include "executor_abstract.h"
#include "index/ix.h"
#include "system/sm.h"
#include <algorithm>

/**
 * SortMergeJoinExecutor: 排序归并连接（等值连接）
 * 流程：物化左右两侧 → 按连接键排序 → 双指针归并（同键段交叉积，逐对过滤残余条件）
 * 支持多连接键（多列等值条件）。
 */
class SortMergeJoinExecutor : public AbstractExecutor {
   private:
    std::unique_ptr<AbstractExecutor> left_;
    std::unique_ptr<AbstractExecutor> right_;
    std::vector<Condition> fed_conds_;        // 全部连接条件（含残余非等值条件）
    size_t len_;
    std::vector<ColMeta> cols_;               // 输出列（左右合并）
    size_t left_len_;
    bool is_end_;

    // 连接键：左右各自偏移 + 类型
    struct JoinKey {
        size_t left_offset;
        size_t right_offset;
        ColType type;
        int len;
    };
    std::vector<JoinKey> join_keys_;

    std::vector<std::unique_ptr<RmRecord>> left_rows_;
    std::vector<std::unique_ptr<RmRecord>> right_rows_;
    std::vector<std::unique_ptr<RmRecord>> output_rows_;  // 物化全部输出
    size_t out_idx_;

   public:
    SortMergeJoinExecutor(std::unique_ptr<AbstractExecutor> left, std::unique_ptr<AbstractExecutor> right,
                          std::vector<Condition> conds)
        : left_(std::move(left)), right_(std::move(right)), fed_conds_(std::move(conds)) {
        left_len_ = left_->tupleLen();
        len_ = left_len_ + right_->tupleLen();
        cols_ = left_->cols();
        auto right_cols = right_->cols();
        for (auto& col : right_cols) {
            col.offset += left_len_;
        }
        cols_.insert(cols_.end(), right_cols.begin(), right_cols.end());
        is_end_ = false;
        out_idx_ = 0;

        // 提取等值连接键：列-列、OP_EQ 的条件
        for (const auto& cond : fed_conds_) {
            if (cond.is_rhs_val || cond.op != OP_EQ) continue;
            JoinKey key;
            // 判断条件两侧哪边属于左表（左表列 offset < left_len_ 无需判断，用 tab 列匹配更稳：
            // 直接按"列是否存在于左表输出列"判断）
            auto left_cols = left_->cols();
            bool lhs_in_left = std::any_of(left_cols.begin(), left_cols.end(),
                [&](const ColMeta& c) { return c.name == cond.lhs_col.col_name &&
                                              (cond.lhs_col.tab_name.empty() || c.tab_name == cond.lhs_col.tab_name); });
            const ColMeta* lmeta = nullptr;
            const ColMeta* rmeta = nullptr;
            if (lhs_in_left) {
                lmeta = &*get_col(left_cols, cond.lhs_col);
                rmeta = &*get_col(right_->cols(), cond.rhs_col);
            } else {
                lmeta = &*get_col(left_cols, cond.rhs_col);
                rmeta = &*get_col(right_->cols(), cond.lhs_col);
            }
            key.left_offset = lmeta->offset;
            key.right_offset = rmeta->offset;
            key.type = lmeta->type;
            key.len = lmeta->len;
            join_keys_.push_back(key);
        }
    }

    void beginTuple() override {
        is_end_ = false;
        out_idx_ = 0;
        output_rows_.clear();
        left_rows_.clear();
        right_rows_.clear();

        // 1. 物化两侧
        left_->beginTuple();
        while (!left_->is_end()) {
            auto rec = left_->Next();
            if (rec) left_rows_.push_back(std::move(rec));
            left_->nextTuple();
        }
        right_->beginTuple();
        while (!right_->is_end()) {
            auto rec = right_->Next();
            if (rec) right_rows_.push_back(std::move(rec));
            right_->nextTuple();
        }

        // 2. 按连接键排序
        auto cmp_left = [&](const std::unique_ptr<RmRecord>& a, const std::unique_ptr<RmRecord>& b) {
            for (auto& k : join_keys_) {
                int c = ix_compare(a->data + k.left_offset, b->data + k.left_offset, k.type, k.len);
                if (c != 0) return c < 0;
            }
            return false;
        };
        auto cmp_right = [&](const std::unique_ptr<RmRecord>& a, const std::unique_ptr<RmRecord>& b) {
            for (auto& k : join_keys_) {
                int c = ix_compare(a->data + k.right_offset, b->data + k.right_offset, k.type, k.len);
                if (c != 0) return c < 0;
            }
            return false;
        };
        std::sort(left_rows_.begin(), left_rows_.end(), cmp_left);
        std::sort(right_rows_.begin(), right_rows_.end(), cmp_right);

        // 3. 归并生成全部输出
        if (join_keys_.empty()) {
            // 无等值连接键（如自然连接退化）：退化为笛卡尔积过滤
            for (auto& l : left_rows_) {
                for (auto& r : right_rows_) {
                    if (eval_join_conds(l.get(), r.get())) push_output(l.get(), r.get());
                }
            }
        } else {
            size_t i = 0, j = 0;
            while (i < left_rows_.size() && j < right_rows_.size()) {
                int c = cmp_left_right(left_rows_[i].get(), right_rows_[j].get());
                if (c < 0) { ++i; continue; }
                if (c > 0) { ++j; continue; }
                // 右侧同键段 [j_begin, j_end)
                size_t j_begin = j;
                while (j < right_rows_.size() &&
                       cmp_left_right(left_rows_[i].get(), right_rows_[j].get()) == 0) ++j;
                size_t j_end = j;
                // 左侧同键段 [i_begin, i_end)
                size_t i_begin = i;
                while (i < left_rows_.size() &&
                       cmp_left_right(left_rows_[i].get(), right_rows_[j_begin].get()) == 0) ++i;
                size_t i_end = i;
                // 交叉积，逐对过滤残余条件
                for (size_t ii = i_begin; ii < i_end; ++ii) {
                    for (size_t jj = j_begin; jj < j_end; ++jj) {
                        if (eval_join_conds(left_rows_[ii].get(), right_rows_[jj].get())) {
                            push_output(left_rows_[ii].get(), right_rows_[jj].get());
                        }
                    }
                }
            }
        }

        if (output_rows_.empty()) is_end_ = true;
    }

    void nextTuple() override {
        ++out_idx_;
        if (out_idx_ >= output_rows_.size()) is_end_ = true;
    }

    std::unique_ptr<RmRecord> Next() override {
        return std::make_unique<RmRecord>(*output_rows_[out_idx_]);
    }

    bool is_end() const override { return is_end_; }

    size_t tupleLen() const override { return len_; }

    const std::vector<ColMeta>& cols() const override { return cols_; }

    Rid& rid() override { return _abstract_rid; }

    std::string getType() override { return "SortMergeJoinExecutor"; }

   private:
    void push_output(const RmRecord* l, const RmRecord* r) {
        auto rec = std::make_unique<RmRecord>(len_);
        memcpy(rec->data, l->data, left_len_);
        memcpy(rec->data + left_len_, r->data, right_->tupleLen());
        output_rows_.push_back(std::move(rec));
    }

    // 比较左行与右行连接键：<0 左小，0 相等，>0 左大
    int cmp_left_right(const RmRecord* l, const RmRecord* r) {
        for (auto& k : join_keys_) {
            int c = ix_compare(l->data + k.left_offset, r->data + k.right_offset, k.type, k.len);
            if (c != 0) return c;
        }
        return 0;
    }

    bool eval_join_conds(const RmRecord* left_rec, const RmRecord* right_rec) {
        if (fed_conds_.empty()) return true;
        for (auto& cond : fed_conds_) {
            char *lhs_data = nullptr;
            ColType lhs_type;
            int lhs_len;
            char *rhs_data = nullptr;
            ColType rhs_type;
            int rhs_len;

            auto lhs_it = get_col(cols_, cond.lhs_col);
            lhs_type = lhs_it->type;
            lhs_len = lhs_it->len;
            if (lhs_it->offset < (int)left_len_) {
                lhs_data = left_rec->data + lhs_it->offset;
            } else {
                lhs_data = const_cast<char*>(right_rec->data) + (lhs_it->offset - left_len_);
            }

            if (cond.is_rhs_val) {
                rhs_type = cond.rhs_val.type;
                rhs_data = cond.rhs_val.raw->data;
                rhs_len = cond.rhs_val.raw->size;
            } else {
                auto rhs_it = get_col(cols_, cond.rhs_col);
                rhs_type = rhs_it->type;
                rhs_len = rhs_it->len;
                if (rhs_it->offset < (int)left_len_) {
                    rhs_data = left_rec->data + rhs_it->offset;
                } else {
                    rhs_data = const_cast<char*>(right_rec->data) + (rhs_it->offset - left_len_);
                }
            }

            int cmp;
            if (lhs_type == rhs_type) {
                cmp = ix_compare(lhs_data, rhs_data, lhs_type, lhs_len);
            } else if ((lhs_type == TYPE_INT && rhs_type == TYPE_FLOAT) ||
                       (lhs_type == TYPE_FLOAT && rhs_type == TYPE_INT)) {
                float lv = (lhs_type == TYPE_INT) ? (float)(*(int*)lhs_data) : *(float*)lhs_data;
                float rv = (rhs_type == TYPE_INT) ? (float)(*(int*)rhs_data) : *(float*)rhs_data;
                cmp = (lv < rv) ? -1 : ((lv > rv) ? 1 : 0);
            } else {
                throw IncompatibleTypeError(coltype2str(lhs_type), coltype2str(rhs_type));
            }

            switch (cond.op) {
                case OP_EQ: if (cmp != 0) return false; break;
                case OP_NE: if (cmp == 0) return false; break;
                case OP_LT: if (cmp >= 0) return false; break;
                case OP_GT: if (cmp <= 0) return false; break;
                case OP_LE: if (cmp > 0) return false; break;
                case OP_GE: if (cmp < 0) return false; break;
                default: throw InternalError("Unknown CompOp");
            }
        }
        return true;
    }
};
