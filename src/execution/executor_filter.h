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

class FilterExecutor : public AbstractExecutor {
   private:
    std::unique_ptr<AbstractExecutor> prev_;
    std::vector<Condition> conds_;
    std::vector<ColMeta> cols_;
    
    size_t len_;
    std::vector<Condition> fed_conds_;
    std::unique_ptr<RmRecord> current_rec_;  // 缓存当前满足条件的记录

   public:
    FilterExecutor(std::unique_ptr<AbstractExecutor> prev, std::vector<Condition> conds) {
        prev_ = std::move(prev);
        conds_ = std::move(conds);
        
        cols_ = prev_->cols();
        len_ = prev_->tupleLen();
        
        fed_conds_ = conds_;
    }

    void beginTuple() override {
        prev_->beginTuple();
        current_rec_ = nullptr;
        while (!prev_->is_end()) {
            auto rec = prev_->Next();
            if (rec != nullptr && eval_conds(cols_, fed_conds_, rec.get())) {
                current_rec_ = std::move(rec);
                return;
            }
            prev_->nextTuple();
        }
    }

    void nextTuple() override {
        assert(!is_end());
        current_rec_ = nullptr;
        prev_->nextTuple();
        while (!prev_->is_end()) {
            auto rec = prev_->Next();
            if (rec != nullptr && eval_conds(cols_, fed_conds_, rec.get())) {
                current_rec_ = std::move(rec);
                return;
            }
            prev_->nextTuple();
        }
    }

    std::unique_ptr<RmRecord> Next() override {
        assert(!is_end());
        // 返回已缓存的记录，并重置缓存（与 SeqScan 保持一致的 move 语义）
        return std::move(current_rec_);
    }

    Rid &rid() override { return prev_->rid(); }

    const std::vector<ColMeta> &cols() const override {
        return cols_;
    }

    bool is_end() const override { 
        return prev_->is_end(); 
    }

    size_t tupleLen() const override { 
        return len_; 
    }

   private:
    static bool eval_cond(const std::vector<ColMeta> &rec_cols, const Condition &cond, const RmRecord *rec) {
        auto lhs_col = get_col(rec_cols, cond.lhs_col);
        char *lhs = rec->data + lhs_col->offset;
        char *rhs;
        ColType rhs_type;
        
        if (cond.is_rhs_val) {
            rhs_type = cond.rhs_val.type;
            rhs = cond.rhs_val.raw->data;
        } else {
            auto rhs_col = get_col(rec_cols, cond.rhs_col);
            rhs_type = rhs_col->type;
            rhs = rec->data + rhs_col->offset;
        }
        
        int cmp;
        
        // 处理类型不匹配的情况：支持 INT 和 FLOAT 之间的比较
        if (rhs_type != lhs_col->type) {
            if (lhs_col->type == TYPE_FLOAT && rhs_type == TYPE_INT) {
                // 左边是 FLOAT，右边是 INT：将右边转换为 FLOAT
                float lhs_val = *(float *)lhs;
                float rhs_val = (float)(*(int *)rhs);
                cmp = (lhs_val < rhs_val) ? -1 : ((lhs_val > rhs_val) ? 1 : 0);
            } else if (lhs_col->type == TYPE_INT && rhs_type == TYPE_FLOAT) {
                // 左边是 INT，右边是 FLOAT：将左边转换为 FLOAT
                float lhs_val = (float)(*(int *)lhs);
                float rhs_val = *(float *)rhs;
                cmp = (lhs_val < rhs_val) ? -1 : ((lhs_val > rhs_val) ? 1 : 0);
            } else {
                // 其他类型不匹配的情况，抛出错误
                throw InternalError("Type mismatch in condition evaluation: cannot compare " + 
                                  coltype2str(lhs_col->type) + " with " + coltype2str(rhs_type));
            }
        } else {
            // 类型匹配，使用原有的比较逻辑
            cmp = ix_compare(lhs, rhs, rhs_type, lhs_col->len);
        }
        
        switch (cond.op) {
            case OP_EQ: return cmp == 0;
            case OP_NE: return cmp != 0;
            case OP_LT: return cmp < 0;
            case OP_GT: return cmp > 0;
            case OP_LE: return cmp <= 0;
            case OP_GE: return cmp >= 0;
            default:
                throw InternalError("Unexpected op type");
        }
    }
    
    static bool eval_conds(const std::vector<ColMeta> &rec_cols, const std::vector<Condition> &conds, const RmRecord *rec) {
        for (const auto &cond : conds) {
            if (!eval_cond(rec_cols, cond, rec)) {
                return false;
            }
        }
        return true;
    }

    static std::vector<ColMeta>::const_iterator get_col(const std::vector<ColMeta> &rec_cols, const TabCol &target) {
        auto pos = std::find_if(rec_cols.begin(), rec_cols.end(), [&](const ColMeta &col) {
            return col.name == target.col_name &&
                   (target.tab_name.empty() || col.tab_name == target.tab_name);
        });
        if (pos == rec_cols.end()) {
            throw ColumnNotFoundError(target.tab_name + '.' + target.col_name);
        }
        return pos;
    }
};
