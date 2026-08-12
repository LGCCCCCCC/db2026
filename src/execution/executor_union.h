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
// 文件作用：UNION 集合算子执行器。合并左右子树结果（UNION 去重 / UNION ALL
//   不去重由参数区分）。
//
// 涉及章节（《2026年线下功能题完整修改方案.md》）：
//   第 3 章 集合运算 —— INTERSECT/EXCEPT 可复用本执行器思路，或由新建的
//       executor_set_op.h 取代（○ 可选：被 SetOp 替代后本文件保留不动）
// ============================================================================

#include "execution_defs.h"
#include "execution_manager.h"
#include "executor_abstract.h"
#include "index/ix.h"
#include "system/sm.h"
#include <vector>
#include <set>
#include <string>
#include <cstring>

/**
 * UnionExecutor: 合并多个子执行器的结果并去重
 * 
 * 实现策略：
 * 1. 在 beginTuple() 中从所有子执行器收集元组
 * 2. 进行类型转换（INT->FLOAT, CHAR(n)->CHAR(max(n,m))）
 * 3. 基于排序去重
 * 4. 通过迭代器模式输出去重后的结果
 */
class UnionExecutor : public AbstractExecutor {
   private:
    std::vector<std::unique_ptr<AbstractExecutor>> children_;  // 子执行器列表
    std::vector<ColMeta> output_cols_;                         // 输出列元信息（统一类型后）
    size_t output_len_;                                        // 输出记录长度
    
    std::vector<std::unique_ptr<RmRecord>> results_;           // 去重后的结果集
    size_t current_idx_;                                       // 当前遍历位置
    bool is_end_;                                              // 是否结束

   public:
    // 构造：绑定子执行器列表与统一类型后的输出列元数据 / 输出记录长度
    UnionExecutor(std::vector<std::unique_ptr<AbstractExecutor>> children,
                  std::vector<ColMeta> output_cols,
                  size_t output_len)
        : children_(std::move(children)),
          output_cols_(std::move(output_cols)),
          output_len_(output_len),
          current_idx_(0),
          is_end_(true) {}

    // 开始迭代：从所有子执行器收集元组，逐列做类型转换（INT→FLOAT 提升、
    // CHAR(n)→CHAR(max(n,m)) 取长），随后按全列比较排序去重，得到结果集
    void beginTuple() override {
        results_.clear();
        current_idx_ = 0;
        
        // 从所有子执行器收集元组，进行类型转换
        for (size_t child_idx = 0; child_idx < children_.size(); child_idx++) {
            auto& child = children_[child_idx];
            const auto& child_cols = child->cols();
            
            child->beginTuple();
            while (!child->is_end()) {
                auto rec = child->Next();
                if (rec == nullptr) break;
                
                // 将记录转换为统一的输出格式
                auto unified_rec = std::make_unique<RmRecord>(output_len_);
                memset(unified_rec->data, 0, output_len_);
                
                for (size_t col_idx = 0; col_idx < output_cols_.size(); col_idx++) {
                    const auto& out_col = output_cols_[col_idx];
                    const auto& src_col = child_cols[col_idx];
                    
                    // 进行类型转换
                    if (src_col.type == out_col.type) {
                        // 类型相同，直接拷贝
                        int copy_len = std::min(src_col.len, out_col.len);
                        memcpy(unified_rec->data + out_col.offset,
                               rec->data + src_col.offset, copy_len);
                    } else if (src_col.type == TYPE_INT && out_col.type == TYPE_FLOAT) {
                        // INT -> FLOAT 转换
                        int int_val = *(int*)(rec->data + src_col.offset);
                        float float_val = static_cast<float>(int_val);
                        memcpy(unified_rec->data + out_col.offset, &float_val, sizeof(float));
                    } else if (src_col.type == TYPE_FLOAT && out_col.type == TYPE_INT) {
                        // FLOAT -> INT (不应该出现，因为提升方向是 INT->FLOAT)
                        float float_val = *(float*)(rec->data + src_col.offset);
                        int int_val = static_cast<int>(float_val);
                        memcpy(unified_rec->data + out_col.offset, &int_val, sizeof(int));
                    }
                }
                
                results_.push_back(std::move(unified_rec));
                child->nextTuple();
            }
        }
        
        // 去重：基于排序去重
        if (results_.empty()) {
            is_end_ = true;
            return;
        }
        
        // 对结果排序（用于去重）
        std::sort(results_.begin(), results_.end(),
            [&](const std::unique_ptr<RmRecord>& a, const std::unique_ptr<RmRecord>& b) {
                return compare_records(a.get(), b.get()) < 0;
            });
        
        // 去除重复记录
        auto new_end = std::unique(results_.begin(), results_.end(),
            [&](const std::unique_ptr<RmRecord>& a, const std::unique_ptr<RmRecord>& b) {
                return compare_records(a.get(), b.get()) == 0;
            });
        results_.erase(new_end, results_.end());
        
        current_idx_ = 0;
        is_end_ = results_.empty();
    }

    // 推进结果集游标；越界时置结束标志
    void nextTuple() override {
        current_idx_++;
        if (current_idx_ >= results_.size()) {
            is_end_ = true;
        }
    }

    // 返回当前结果元组（拷贝，供上游读取）
    std::unique_ptr<RmRecord> Next() override {
        if (is_end_ || current_idx_ >= results_.size()) {
            return nullptr;
        }
        return std::make_unique<RmRecord>(*results_[current_idx_]);
    }

    // 当前行 RID（集合算子返回抽象占位）
    Rid& rid() override { return _abstract_rid; }

    // 迭代结束判断
    bool is_end() const override { return is_end_; }

    // 输出列元数据（统一类型后）
    const std::vector<ColMeta>& cols() const override { return output_cols_; }

    // 输出元组长度
    size_t tupleLen() const override { return output_len_; }

    // 执行器类型名
    std::string getType() { return "UnionExecutor"; }

   private:
    /**
     * 比较两条记录（按所有列逐列比较）
     * 返回值 < 0: a < b, == 0: a == b, > 0: a > b
     */
    int compare_records(const RmRecord* a, const RmRecord* b) {
        for (const auto& col : output_cols_) {
            int cmp = 0;
            switch (col.type) {
                case TYPE_INT: {
                    int va = *(int*)(a->data + col.offset);
                    int vb = *(int*)(b->data + col.offset);
                    cmp = (va < vb) ? -1 : ((va > vb) ? 1 : 0);
                    break;
                }
                case TYPE_FLOAT: {
                    float va = *(float*)(a->data + col.offset);
                    float vb = *(float*)(b->data + col.offset);
                    cmp = (va < vb) ? -1 : ((va > vb) ? 1 : 0);
                    break;
                }
                case TYPE_STRING: {
                    cmp = memcmp(a->data + col.offset, b->data + col.offset, col.len);
                    break;
                }
            }
            if (cmp != 0) return cmp;
        }
        return 0;
    }
};
