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
// 文件作用：嵌套循环连接执行器（NLJ）。左表为外表/驱动表，右表为内表/被驱动表，
//   逐行评估 join 条件（eval_join_conds），拼接输出左列+右列。
//
// 涉及章节（《2026年线下功能题完整修改方案.md》）：
//   第 1 章  外连接     —— 整文件重写：支持 INNER/LEFT/RIGHT/FULL + NULL 标记（概率最高）
//   第 4 章  LIKE       —— eval_join_conds 在 compare_values 前按 cond.op == OP_LIKE 拦截
//   第 5 章  IS NULL    —— 支持 IS NULL / IS NOT NULL 条件求值
// ============================================================================
#include "execution_defs.h"
#include "execution_manager.h"
#include "executor_abstract.h"
#include "index/ix.h"
#include "system/sm.h"

/**
 * NestedLoopJoinExecutor: 嵌套循环连接
 * 
 * 执行逻辑（左表为外表/驱动表，右表为内表/被驱动表）：
 * for each tuple_r in left (外层):
 *     for each tuple_s in right (内层):
 *         if condition(r, s):
 *             output(r || s)
 */
class NestedLoopJoinExecutor : public AbstractExecutor {
   private:
    std::unique_ptr<AbstractExecutor> left_;    // 左儿子节点（外表/驱动表）
    std::unique_ptr<AbstractExecutor> right_;   // 右儿子节点（内表/被驱动表）
    size_t len_;                                // join后获得的每条记录的长度
    std::vector<ColMeta> cols_;                 // join后获得的记录的字段

    std::vector<Condition> fed_conds_;          // join条件
    bool is_end_;
    
    std::unique_ptr<RmRecord> left_rec_;        // 当前左表记录
    std::unique_ptr<RmRecord> right_rec_cache_; // 当前匹配的右表记录（缓存）

   public:
    // 构造：绑定左右子执行器与 join 条件；拼接输出列（右列 offset 前移左表元组长），
    // 输出元组长 = 左 + 右
    NestedLoopJoinExecutor(std::unique_ptr<AbstractExecutor> left, std::unique_ptr<AbstractExecutor> right, 
                            std::vector<Condition> conds) {
        left_ = std::move(left);
        right_ = std::move(right);
        len_ = left_->tupleLen() + right_->tupleLen();
        cols_ = left_->cols();
        auto right_cols = right_->cols();
        for (auto &col : right_cols) {
            col.offset += left_->tupleLen();
        }
        cols_.insert(cols_.end(), right_cols.begin(), right_cols.end());
        is_end_ = false;
        fed_conds_ = std::move(conds);
    }

    /**
     * beginTuple: 初始化并找到第一条满足条件的记录
     */
    void beginTuple() override {
        is_end_ = false;
        left_->beginTuple();
        if (left_->is_end()) {
            is_end_ = true;
            return;
        }
        left_rec_ = left_->Next();
        if (!left_rec_) {
            is_end_ = true;
            return;
        }
        right_->beginTuple();
        
        // 找到第一条满足条件的记录
        find_next_match();
    }

    // 推进：内表指针下移，继续寻找下一条匹配
    void nextTuple() override {
        if (is_end_) return;
        
        // 移动内表指针
        right_->nextTuple();
        
        // 继续查找下一条匹配
        find_next_match();
    }

    // 返回当前匹配行（左列 + 右列拼接，使用缓存的右表记录）
    std::unique_ptr<RmRecord> Next() override {
        if (is_end_) return nullptr;
        if (!left_rec_ || !right_rec_cache_) return nullptr;
        
        // 拼接左右记录（使用缓存的右表记录）
        auto join_rec = std::make_unique<RmRecord>(len_);
        memcpy(join_rec->data, left_rec_->data, left_->tupleLen());
        memcpy(join_rec->data + left_->tupleLen(), right_rec_cache_->data, right_->tupleLen());
        
        return join_rec;
    }
    
    // 迭代结束判断
    bool is_end() const override { return is_end_; }
    
    // 输出元组长度 = 左表 + 右表
    size_t tupleLen() const override { return len_; }
    
    // 输出列 = 左列 + 右列（右列已偏移）
    const std::vector<ColMeta> &cols() const override { return cols_; }

    // 当前行 RID（连接器返回抽象占位）
    Rid &rid() override { return _abstract_rid; }
    
    // 执行器类型名
    std::string getType() override { return "NestedLoopJoinExecutor"; }

   private:
    /**
     * 在当前位置开始，找到下一条满足所有join条件的记录对
     * 遍历顺序：外层 left，内层 right
     */
    void find_next_match() {
        while (!is_end_) {
            // 遍历右表
            while (!right_->is_end()) {
                auto right_rec = right_->Next();
                if (right_rec && eval_join_conds(left_rec_.get(), right_rec.get())) {
                    right_rec_cache_ = std::move(right_rec);  // 缓存匹配的右表记录
                    return;  // 找到匹配
                }
                right_->nextTuple();
            }
            
            // 右表遍历完，移动左表到下一行
            left_->nextTuple();
            if (left_->is_end()) {
                is_end_ = true;
                return;
            }
            left_rec_ = left_->Next();
            if (!left_rec_) {
                is_end_ = true;
                return;
            }
            // 重置右表扫描
            right_->beginTuple();
        }
    }
    
    /**
     * 评估 join 条件
     * left_rec 的列偏移从 0 开始
     * right_rec 的列偏移也从 0 开始（但在 cols_ 中被加了 left_->tupleLen() 的偏移）
     */
    bool eval_join_conds(const RmRecord* left_rec, const RmRecord* right_rec) {
        if (fed_conds_.empty()) return true;
        
        for (auto &cond : fed_conds_) {
            // 从合并的 cols_ 中查找左右列
            char *lhs_data = nullptr;
            ColType lhs_type;
            int lhs_len;
            char *rhs_data = nullptr;
            ColType rhs_type;
            int rhs_len;
            
            // 查找 lhs 列
            auto lhs_it = get_col(cols_, cond.lhs_col);
            lhs_type = lhs_it->type;
            lhs_len = lhs_it->len;
            if (lhs_it->offset < (int)left_->tupleLen()) {
                lhs_data = left_rec->data + lhs_it->offset;
            } else {
                lhs_data = const_cast<char*>(right_rec->data) + (lhs_it->offset - left_->tupleLen());
            }
            
            if (cond.is_rhs_val) {
                rhs_type = cond.rhs_val.type;
                rhs_data = cond.rhs_val.raw->data;
                rhs_len = cond.rhs_val.raw->size;
            } else {
                auto rhs_it = get_col(cols_, cond.rhs_col);
                rhs_type = rhs_it->type;
                rhs_len = rhs_it->len;
                if (rhs_it->offset < (int)left_->tupleLen()) {
                    rhs_data = left_rec->data + rhs_it->offset;
                } else {
                    rhs_data = const_cast<char*>(right_rec->data) + (rhs_it->offset - left_->tupleLen());
                }
            }
            
            int cmp = compare_values(lhs_data, lhs_type, lhs_len, rhs_data, rhs_type, rhs_len);
            if (!eval_cond(cmp, cond.op)) {
                return false;
            }
        }
        return true;
    }
    
    // 跨类型值比较：同类型走 ix_compare；INT/FLOAT 互相提升为 float 比较；否则抛异常
    int compare_values(const char *lhs_data, ColType lhs_type, int lhs_len,
                      const char *rhs_data, ColType rhs_type, int rhs_len) {
        if (lhs_type == rhs_type) {
            return ix_compare(lhs_data, rhs_data, lhs_type, lhs_len);
        }
        
        // INT 和 FLOAT 之间的比较
        if ((lhs_type == TYPE_INT && rhs_type == TYPE_FLOAT) ||
            (lhs_type == TYPE_FLOAT && rhs_type == TYPE_INT)) {
            float lhs_val, rhs_val;
            if (lhs_type == TYPE_INT) {
                lhs_val = static_cast<float>(*(int*)lhs_data);
            } else {
                lhs_val = *(float*)lhs_data;
            }
            if (rhs_type == TYPE_INT) {
                rhs_val = static_cast<float>(*(int*)rhs_data);
            } else {
                rhs_val = *(float*)rhs_data;
            }
            return (lhs_val < rhs_val) ? -1 : ((lhs_val > rhs_val) ? 1 : 0);
        }
        
        throw IncompatibleTypeError(coltype2str(lhs_type), coltype2str(rhs_type));
    }
    
    // 比较结果按运算符判定；未知运算符抛异常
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
