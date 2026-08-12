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

/**
 * SemiJoinExecutor: 半连接 / 反连接
 *   Semi（is_anti_=false）：对每个左表行，右表存在匹配即输出该左行（存在性天然去重）
 *   Anti（is_anti_=true） ：对每个左表行，右表无匹配才输出该左行
 * 输出只含左表列（右表列不参与输出）。
 */
class SemiJoinExecutor : public AbstractExecutor {
   private:
    std::unique_ptr<AbstractExecutor> left_;    // 左表（驱动）
    std::unique_ptr<AbstractExecutor> right_;   // 右表（探测）
    std::vector<Condition> fed_conds_;          // 连接条件
    bool is_anti_;                              // 是否为反连接
    size_t len_;                                // 输出记录长度（= 左表长度）
    std::vector<ColMeta> cols_;                 // 输出列（只含左表列）
    std::vector<ColMeta> eval_cols_;            // 条件求值用（左右合并列，右列 offset 已平移）
    size_t left_len_;                           // 左表 tupleLen
    bool is_end_;
    std::unique_ptr<RmRecord> current_rec_;     // 缓存当前输出

   public:
    SemiJoinExecutor(std::unique_ptr<AbstractExecutor> left, std::unique_ptr<AbstractExecutor> right,
                     std::vector<Condition> conds, bool is_anti)
        : left_(std::move(left)), right_(std::move(right)),
          fed_conds_(std::move(conds)), is_anti_(is_anti) {
        left_len_ = left_->tupleLen();
        len_ = left_len_;
        cols_ = left_->cols();
        // 求值用列集合：左表列原偏移，右表列偏移 + left_len_
        eval_cols_ = cols_;
        auto right_cols = right_->cols();
        for (auto& col : right_cols) {
            col.offset += left_len_;
        }
        eval_cols_.insert(eval_cols_.end(), right_cols.begin(), right_cols.end());
        is_end_ = false;
    }

    void beginTuple() override {
        is_end_ = false;
        current_rec_ = nullptr;
        left_->beginTuple();
        advance();
    }

    void nextTuple() override {
        if (is_end_) return;
        current_rec_ = nullptr;
        left_->nextTuple();
        advance();
    }

    std::unique_ptr<RmRecord> Next() override {
        return std::move(current_rec_);
    }

    bool is_end() const override { return is_end_; }

    size_t tupleLen() const override { return len_; }

    const std::vector<ColMeta>& cols() const override { return cols_; }

    Rid& rid() override { return _abstract_rid; }

    std::string getType() override { return is_anti_ ? "AntiJoinExecutor" : "SemiJoinExecutor"; }

   private:
    // 对每个左行：Semi 找到第一个匹配即输出；Anti 右表无匹配才输出
    void advance() {
        while (!left_->is_end()) {
            auto left_raw = left_->Next();
            std::unique_ptr<RmRecord> left_rec;
            if (left_raw) left_rec = std::make_unique<RmRecord>(*left_raw);  // Next 为 move 语义，需拷贝
            if (!left_rec) { is_end_ = true; return; }

            bool matched = false;
            right_->beginTuple();  // 每个左行重置右表扫描
            while (!right_->is_end()) {
                auto right_rec = right_->Next();
                if (right_rec && eval_join_conds(left_rec.get(), right_rec.get())) {
                    matched = true;
                    break;  // Semi：存在性即止（防右表多行重复放大）
                }
                right_->nextTuple();
            }

            if (is_anti_ ? !matched : matched) {
                current_rec_ = std::move(left_rec);
                return;
            }
            left_->nextTuple();
        }
        is_end_ = true;
        current_rec_ = nullptr;
    }

    // 求值连接条件（左右两记录 + 合并列集合，逻辑同模块 1 NLJ）
    bool eval_join_conds(const RmRecord* left_rec, const RmRecord* right_rec) {
        if (fed_conds_.empty()) return true;
        for (auto& cond : fed_conds_) {
            char *lhs_data = nullptr;
            ColType lhs_type;
            int lhs_len;
            char *rhs_data = nullptr;
            ColType rhs_type;
            int rhs_len;

            auto lhs_it = get_col(eval_cols_, cond.lhs_col);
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
                auto rhs_it = get_col(eval_cols_, cond.rhs_col);
                rhs_type = rhs_it->type;
                rhs_len = rhs_it->len;
                if (rhs_it->offset < (int)left_len_) {
                    rhs_data = left_rec->data + rhs_it->offset;
                } else {
                    rhs_data = const_cast<char*>(right_rec->data) + (rhs_it->offset - left_len_);
                }
            }

            int cmp = compare_values(lhs_data, lhs_type, lhs_len, rhs_data, rhs_type, rhs_len);
            if (!eval_cond(cmp, cond.op)) return false;
        }
        return true;
    }

    int compare_values(const char *lhs_data, ColType lhs_type, int lhs_len,
                       const char *rhs_data, ColType rhs_type, int rhs_len) {
        if (lhs_type == rhs_type) {
            return ix_compare(lhs_data, rhs_data, lhs_type, lhs_len);
        }
        if ((lhs_type == TYPE_INT && rhs_type == TYPE_FLOAT) ||
            (lhs_type == TYPE_FLOAT && rhs_type == TYPE_INT)) {
            float lhs_val = (lhs_type == TYPE_INT) ? (float)(*(int*)lhs_data) : *(float*)lhs_data;
            float rhs_val = (rhs_type == TYPE_INT) ? (float)(*(int*)rhs_data) : *(float*)rhs_data;
            return (lhs_val < rhs_val) ? -1 : ((lhs_val > rhs_val) ? 1 : 0);
        }
        throw IncompatibleTypeError(coltype2str(lhs_type), coltype2str(rhs_type));
    }

    bool eval_cond(int cmp, CompOp op) {
        switch (op) {
            case OP_EQ: return cmp == 0;
            case OP_NE: return cmp != 0;
            case OP_LT: return cmp < 0;
            case OP_GT: return cmp > 0;
            case OP_LE: return cmp <= 0;
            case OP_GE: return cmp >= 0;
            default: throw InternalError("Unknown CompOp");
        }
    }
};
