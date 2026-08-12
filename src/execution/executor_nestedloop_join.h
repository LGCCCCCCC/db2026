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
 * NestedLoopJoinExecutor: 嵌套循环连接（支持 INNER / LEFT / RIGHT / FULL JOIN）
 *
 * 内连接（INNER）：流式路径，与原实现完全一致
 *   for each tuple_r in left (外层):
 *       for each tuple_s in right (内层):
 *           if condition(r, s):
 *               output(r || s)
 *
 * 外连接（LEFT/RIGHT/FULL）：物化路径
 *   beginTuple 时物化左右两侧全部行；
 *   LEFT  : 输出所有左行，无匹配左行补空右
 *   RIGHT : 输出所有右行，无匹配右行补空左
 *   FULL  : LEFT + RIGHT 的并集
 *   占位行 = 全零填充（INT=0 / FLOAT=0.0 / CHAR=空格，等价 NULL 展示）
 */
class NestedLoopJoinExecutor : public AbstractExecutor {
   private:
    std::unique_ptr<AbstractExecutor> left_;    // 左儿子节点（外表/驱动表）
    std::unique_ptr<AbstractExecutor> right_;   // 右儿子节点（内表/被驱动表）
    size_t len_;                                // join后获得的每条记录的长度
    std::vector<ColMeta> cols_;                 // join后获得的记录的字段

    std::vector<Condition> fed_conds_;          // join条件
    JoinType join_type_;                        // 连接类型
    bool is_end_;

    // ===== 内连接（流式）状态 =====
    std::unique_ptr<RmRecord> left_rec_;        // 当前左表记录
    std::unique_ptr<RmRecord> right_rec_cache_; // 当前匹配的右表记录（缓存）

    // ===== 外连接（物化）状态 =====
    bool use_materialized_;                                  // 是否为外连接（物化路径）
    std::vector<std::unique_ptr<RmRecord>> left_rows_;       // 左表全部行
    std::vector<std::unique_ptr<RmRecord>> right_rows_;      // 右表全部行
    std::vector<bool> right_matched_;                        // 右行是否已被匹配（RIGHT/FULL 扫尾用）
    std::unique_ptr<RmRecord> null_left_;                    // 左占位行（全零）
    std::unique_ptr<RmRecord> null_right_;                   // 右占位行（全零）
    size_t left_idx_;                                        // 当前左行下标
    size_t right_idx_;                                       // 当前右行下标
    size_t unmatched_right_idx_;                             // 扫尾阶段右行下标
    bool left_row_matched_;                                  // 当前左行是否已有匹配
    int out_mode_;                                           // 0=none, 1=匹配对, 2=左+空右, 3=空左+右

   public:
    NestedLoopJoinExecutor(std::unique_ptr<AbstractExecutor> left, std::unique_ptr<AbstractExecutor> right,
                            std::vector<Condition> conds, JoinType join_type = INNER_JOIN) {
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
        join_type_ = join_type;
        use_materialized_ = (join_type_ != INNER_JOIN);
        left_idx_ = right_idx_ = unmatched_right_idx_ = 0;
        left_row_matched_ = false;
        out_mode_ = 0;
    }

    /**
     * beginTuple: 初始化
     *  内连接：原流式逻辑，找到第一条满足条件的记录
     *  外连接：物化左右两侧全部行，定位第一条输出
     */
    void beginTuple() override {
        is_end_ = false;
        left_idx_ = right_idx_ = unmatched_right_idx_ = 0;
        left_row_matched_ = false;
        out_mode_ = 0;

        if (!use_materialized_) {
            // ---- 内连接：原流式逻辑 ----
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
            find_next_match();
            return;
        }

        // ---- 外连接：物化左右两侧 ----
        left_rows_.clear();
        right_rows_.clear();
        left_->beginTuple();
        for (; !left_->is_end(); left_->nextTuple()) {
            auto rec = left_->Next();
            if (rec) left_rows_.push_back(std::move(rec));
        }
        right_->beginTuple();
        for (; !right_->is_end(); right_->nextTuple()) {
            auto rec = right_->Next();
            if (rec) right_rows_.push_back(std::move(rec));
        }

        // 占位行：RmRecord(int) 分配后不会清零，必须显式 memset 全零
        null_left_ = std::make_unique<RmRecord>(left_->tupleLen());
        null_right_ = std::make_unique<RmRecord>(right_->tupleLen());
        memset(null_left_->data, 0, null_left_->size);
        memset(null_right_->data, 0, null_right_->size);
        right_matched_.assign(right_rows_.size(), false);

        // 左表为空：
        //  LEFT   -> 无输出，直接结束
        //  RIGHT  -> 输出右表全部行（空左 + 右行）
        //  FULL   -> 输出右表全部行（空左 + 右行）
        if (left_rows_.empty() && join_type_ == LEFT_JOIN) {
            is_end_ = true;
            return;
        }
        locate_next_output();
    }

    void nextTuple() override {
        if (is_end_) return;

        if (use_materialized_) {
            // ---- 外连接：按已消费的输出类型推进指针 ----
            switch (out_mode_) {
                case 1:  // 匹配对已消费：继续找同一左行的下一个匹配
                    right_idx_++;
                    break;
                case 2:  // 左+空右已消费：移动到下一左行
                    left_idx_++;
                    right_idx_ = 0;
                    left_row_matched_ = false;
                    break;
                case 3:  // 空左+右已消费：扫尾右行下标 +1
                    unmatched_right_idx_++;
                    break;
                default:
                    break;
            }
            locate_next_output();
            return;
        }

        // ---- 内连接：原流式逻辑 ----
        right_->nextTuple();
        find_next_match();
    }

    std::unique_ptr<RmRecord> Next() override {
        if (is_end_) return nullptr;

        if (use_materialized_) {
            // ---- 外连接：按 out_mode_ 组装输出 ----
            if (out_mode_ == 0) return nullptr;
            auto join_rec = std::make_unique<RmRecord>(len_);
            switch (out_mode_) {
                case 1:  // 匹配对
                    memcpy(join_rec->data, left_rows_[left_idx_]->data, left_->tupleLen());
                    memcpy(join_rec->data + left_->tupleLen(), right_rows_[right_idx_]->data, right_->tupleLen());
                    break;
                case 2:  // 左行 + 空右（LEFT/FULL 补行）
                    memcpy(join_rec->data, left_rows_[left_idx_]->data, left_->tupleLen());
                    memcpy(join_rec->data + left_->tupleLen(), null_right_->data, right_->tupleLen());
                    break;
                case 3:  // 空左 + 右行（RIGHT/FULL 补行）
                    memcpy(join_rec->data, null_left_->data, left_->tupleLen());
                    memcpy(join_rec->data + left_->tupleLen(), right_rows_[unmatched_right_idx_]->data, right_->tupleLen());
                    break;
                default:
                    return nullptr;
            }
            return join_rec;
        }

        // ---- 内连接：原流式逻辑 ----
        if (!left_rec_ || !right_rec_cache_) return nullptr;
        auto join_rec = std::make_unique<RmRecord>(len_);
        memcpy(join_rec->data, left_rec_->data, left_->tupleLen());
        memcpy(join_rec->data + left_->tupleLen(), right_rec_cache_->data, right_->tupleLen());
        return join_rec;
    }
    
    bool is_end() const override { return is_end_; }
    
    size_t tupleLen() const override { return len_; }
    
    const std::vector<ColMeta> &cols() const override { return cols_; }

    Rid &rid() override { return _abstract_rid; }
    
    std::string getType() override { return "NestedLoopJoinExecutor"; }

   private:
    /**
     * 外连接：定位下一条输出（由 out_mode_ 指明输出类型）
     * 遍历顺序：外层 left（按序），内层 right（每左行从头扫）
     */
    void locate_next_output() {
        out_mode_ = 0;
        while (true) {
            if (left_idx_ < left_rows_.size()) {
                // 阶段1：当前左行继续找匹配
                while (right_idx_ < right_rows_.size()) {
                    if (eval_join_conds(left_rows_[left_idx_].get(), right_rows_[right_idx_].get())) {
                        right_matched_[right_idx_] = true;
                        left_row_matched_ = true;
                        out_mode_ = 1;   // 匹配对
                        return;
                    }
                    right_idx_++;
                }
                // 当前左行无任何匹配：LEFT/FULL 补空右
                if (!left_row_matched_ && (join_type_ == LEFT_JOIN || join_type_ == FULL_JOIN)) {
                    out_mode_ = 2;       // 左行 + 空右
                    return;
                }
                // 移动到下一左行
                left_idx_++;
                right_idx_ = 0;
                left_row_matched_ = false;
                continue;
            }
            // 阶段2：左表遍历完，RIGHT/FULL 扫尾输出未匹配右行
            if (join_type_ == RIGHT_JOIN || join_type_ == FULL_JOIN) {
                while (unmatched_right_idx_ < right_rows_.size()) {
                    if (!right_matched_[unmatched_right_idx_]) {
                        out_mode_ = 3;   // 空左 + 右行
                        return;
                    }
                    unmatched_right_idx_++;
                }
            }
            is_end_ = true;
            return;
        }
    }

    /**
     * 内连接：在当前位置开始，找到下一条满足所有join条件的记录对
     * 遍历顺序：外层 left，内层 right（原实现，保持不动）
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
     * 评估 join 条件（内连接与外连接共用）
     * left_rec 的列偏移从 0 开始
     * right_rec 的列偏移也从 0 开始（但在 cols_ 中被加了 left_->tupleLen() 的偏移）
     */
    bool eval_join_conds(const RmRecord* left_rec, const RmRecord* right_rec) {
        if (fed_conds_.empty()) return true;
        
        for (auto &cond : fed_conds_) {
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
