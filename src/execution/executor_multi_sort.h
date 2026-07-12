/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2. */

#pragma once
#include <string>
#include "execution_defs.h"
#include "execution_manager.h"
#include "executor_abstract.h"
#include "index/ix.h"
#include "system/sm.h"

/**
 * MultiSortExecutor: 支持多列排序
 * 按排序键列表顺序依次比较，支持每列独立的 ASC/DESC
 */
class MultiSortExecutor : public AbstractExecutor {
   private:
    std::unique_ptr<AbstractExecutor> prev_;
    std::vector<ColMeta> sort_cols_;   // 排序列的元数据
    std::vector<bool> is_descs_;       // 每列的排序方向
    std::vector<std::unique_ptr<RmRecord>> sorted_records_;
    size_t current_idx_;
    bool is_end_;
    size_t len_;

   public:
    MultiSortExecutor(std::unique_ptr<AbstractExecutor> prev, 
                     std::vector<TabCol> sel_cols, 
                     std::vector<bool> is_descs)
        : prev_(std::move(prev)), is_descs_(std::move(is_descs)), 
          current_idx_(0), is_end_(false) {
        // 查找每个排序列的元数据
        for (auto& sel_col : sel_cols) {
            sort_cols_.push_back(*get_col(prev_->cols(), sel_col));
        }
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
        
        // 2. 多列排序
        if (sorted_records_.empty()) {
            is_end_ = true;
            return;
        }
        
        std::sort(sorted_records_.begin(), sorted_records_.end(),
            [&](const std::unique_ptr<RmRecord>& a, const std::unique_ptr<RmRecord>& b) {
                for (size_t i = 0; i < sort_cols_.size(); i++) {
                    const auto& col = sort_cols_[i];
                    int cmp = ix_compare(
                        a->data + col.offset,
                        b->data + col.offset,
                        col.type,
                        col.len
                    );
                    if (cmp != 0) {
                        return is_descs_[i] ? (cmp > 0) : (cmp < 0);
                    }
                }
                return false;  // 完全相等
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

    std::string getType() { return "MultiSortExecutor"; }
};
