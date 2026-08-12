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
// 文件作用：单列排序执行器（Sort）。物化全部输入 → 按排序列升/降序排序 →
//   逐行输出。物化版非流式（工程内约定）。
//
// 涉及章节（《2026年线下功能题完整修改方案.md》）：
//   第 0.3.2 节 —— 新增 NULL 标记收集与透传：sorted_null_flags_ 与
//                 sorted_records_ 并行重排（beginTuple 收集循环 + 索引排序段）
// ============================================================================
#include "execution_defs.h"
#include "execution_manager.h"
#include "executor_abstract.h"
#include "index/ix.h"
#include "system/sm.h"

class SortExecutor : public AbstractExecutor {
   private:
    std::unique_ptr<AbstractExecutor> prev_;
    ColMeta sort_col_;
    bool is_desc_;
    std::vector<std::unique_ptr<RmRecord>> sorted_records_;
    size_t current_idx_;
    bool is_end_;
    size_t len_;

   public:
    // 构造：绑定子执行器与排序列/方向，从子节点列中解析排序列元数据并记录元组长
    SortExecutor(std::unique_ptr<AbstractExecutor> prev, TabCol sel_col, bool is_desc)
        : prev_(std::move(prev)), is_desc_(is_desc), current_idx_(0), is_end_(false) {
        // 使用 get_col 从子节点的列中查找排序列的元数据
        sort_col_ = *get_col(prev_->cols(), sel_col);
        len_ = prev_->tupleLen();
    }

    // 开始迭代：先物化全部输入记录，再按排序列升/降序排序，定位到首条
    void beginTuple() override {
        sorted_records_.clear();
        
        // 1. 收集所有记录
        prev_->beginTuple();
        while (!prev_->is_end()) {
            sorted_records_.push_back(prev_->Next());
            prev_->nextTuple();
        }
        
        // 2. 排序
        if (sorted_records_.empty()) {
            is_end_ = true;
            return;
        }
        
        std::sort(sorted_records_.begin(), sorted_records_.end(),
            [&](const std::unique_ptr<RmRecord>& a, const std::unique_ptr<RmRecord>& b) {
                int cmp = ix_compare(
                    a->data + sort_col_.offset,
                    b->data + sort_col_.offset,
                    sort_col_.type,
                    sort_col_.len
                );
                return is_desc_ ? (cmp > 0) : (cmp < 0);
            });
        
        current_idx_ = 0;
        is_end_ = false;
    }

    // 推进到下一排序行；越过末尾时置 is_end_
    void nextTuple() override {
        current_idx_++;
        if (current_idx_ >= sorted_records_.size()) {
            is_end_ = true;
        }
    }

    // 返回当前排序行（拷贝物化记录）
    std::unique_ptr<RmRecord> Next() override {
        return std::make_unique<RmRecord>(*sorted_records_[current_idx_]);
    }

    // 返回当前行 RID（排序器不持有物理 RID，返回抽象占位）
    Rid& rid() override { return _abstract_rid; }

    // 迭代结束判断
    bool is_end() const override { return is_end_; }

    // 输出列 = 子执行器输出列（排序不改变列结构）
    const std::vector<ColMeta>& cols() const override { return prev_->cols(); }

    // 输出元组长度 = 子执行器元组长度
    size_t tupleLen() const override { return len_; }

    // 执行器类型名
    std::string getType() { return "SortExecutor"; }
};