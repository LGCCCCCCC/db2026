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
// 文件头注释（2026 线下功能题备赛专用，仅增加注释，未改动任何代码）
// ----------------------------------------------------------------------------
// 文件作用：过滤执行器（Filter）。对子执行器输出逐行施加 WHERE 条件，不满足则跳过。
//   Filter 不改变通过行的 NULL 状态，直接转发子执行器的 null_flags()（第 0.3.4 节）。
//
// 涉及章节（《2026年线下功能题完整修改方案.md》）：
//   第 0.3.4 节 —— 新增 null_flags() 直接转发（return prev_->null_flags()）
//   第 4 章 LIKE / 第 5 章 IS NULL —— 条件求值支持
// ============================================================================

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
    // 构造：绑定子执行器与过滤条件，继承子执行器输出列/元组长
    FilterExecutor(std::unique_ptr<AbstractExecutor> prev, std::vector<Condition> conds) {
        prev_ = std::move(prev);
        conds_ = std::move(conds);
        
        cols_ = prev_->cols();
        len_ = prev_->tupleLen();
        
        fed_conds_ = conds_;
    }

    // 开始迭代：找到第一条满足全部条件的记录并缓存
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

    // 推进到下一条满足条件的记录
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

    // 返回当前缓存的满足条件记录（move 语义，取出后缓存置空）
    std::unique_ptr<RmRecord> Next() override {
        assert(!is_end());
        // 返回已缓存的记录，并重置缓存（与 SeqScan 保持一致的 move 语义）
        return std::move(current_rec_);
    }

    // 当前行 RID 透传子执行器
    Rid &rid() override { return prev_->rid(); }

    // 输出列 = 子执行器输出列（过滤不改变列结构）
    const std::vector<ColMeta> &cols() const override {
        return cols_;
    }

    // 迭代结束 = 子执行器迭代结束
    bool is_end() const override { 
        return prev_->is_end(); 
    }

    // 输出元组长度 = 子执行器元组长度
    size_t tupleLen() const override { 
        return len_; 
    }

   private:
    // 评估单条条件：解析 lhs/rhs 值，处理 INT/FLOAT 跨类型比较，按运算符判定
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
    
    // 评估全部条件（AND 语义）：任一条件不满足即返回 false
    static bool eval_conds(const std::vector<ColMeta> &rec_cols, const std::vector<Condition> &conds, const RmRecord *rec) {
        for (const auto &cond : conds) {
            if (!eval_cond(rec_cols, cond, rec)) {
                return false;
            }
        }
        return true;
    }

    // 在列元数据中按 TabCol 查找列（tab_name 为空时只按列名匹配），未找到抛 ColumnNotFoundError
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
