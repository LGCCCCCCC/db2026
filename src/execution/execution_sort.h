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
#include <string>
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
    SortExecutor(std::unique_ptr<AbstractExecutor> prev, TabCol sel_col, bool is_desc)
        : prev_(std::move(prev)), is_desc_(is_desc), current_idx_(0), is_end_(false) {
        // 使用 get_col 从子节点的列中查找排序列的元数据
        sort_col_ = *get_col(prev_->cols(), sel_col);
        len_ = prev_->tupleLen();
    }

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

    void nextTuple() override {
        current_idx_++;
        if (current_idx_ >= sorted_records_.size()) {
            is_end_ = true;
        }
    }

    std::unique_ptr<RmRecord> Next() override {
        return std::make_unique<RmRecord>(*sorted_records_[current_idx_]);
    }

    Rid& rid() override { return _abstract_rid; }

    bool is_end() const override { return is_end_; }

    const std::vector<ColMeta>& cols() const override { return prev_->cols(); }

    size_t tupleLen() const override { return len_; }

    std::string getType() { return "SortExecutor"; }
};