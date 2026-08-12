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
 * DistinctExecutor: DISTINCT 去重（排序去重）
 * 物化全部输入 → 按全列排序 → 相邻相同只保留一条
 */
class DistinctExecutor : public AbstractExecutor {
   private:
    std::unique_ptr<AbstractExecutor> prev_;
    std::vector<ColMeta> cols_;
    size_t len_;
    std::vector<std::unique_ptr<RmRecord>> records_;
    size_t idx_;
    bool is_end_;

    // 全列比较
    static int cmp_records(const RmRecord& a, const RmRecord& b, const std::vector<ColMeta>& cols) {
        for (const auto& c : cols) {
            int cmp = ix_compare(a.data + c.offset, b.data + c.offset, c.type, c.len);
            if (cmp != 0) return cmp;
        }
        return 0;
    }

   public:
    DistinctExecutor(std::unique_ptr<AbstractExecutor> prev)
        : prev_(std::move(prev)), idx_(0), is_end_(false) {
        cols_ = prev_->cols();
        len_ = prev_->tupleLen();
    }

    void beginTuple() override {
        records_.clear();
        prev_->beginTuple();
        while (!prev_->is_end()) {
            auto rec = prev_->Next();
            if (rec) records_.push_back(std::move(rec));
            prev_->nextTuple();
        }
        // 全列排序
        std::sort(records_.begin(), records_.end(),
            [&](const std::unique_ptr<RmRecord>& a, const std::unique_ptr<RmRecord>& b) {
                return cmp_records(*a, *b, cols_) < 0;
            });
        // 原地去重（相邻相同只保留一条）
        // 注意1：比较必须用已保留序列的"最后一个"（write-1），而非下一个待写槽位（write）。
        // 注意2：必须用"拷贝"而非 move。若用 move，被移出的源槽位变为 nullptr，
        //        当 write 追上该槽位时解引用空指针导致 SIGSEGV。
        auto write = records_.begin() + 1;
        for (auto read = records_.begin() + 1; read != records_.end(); ++read) {
            if (cmp_records(**(write - 1), **read, cols_) != 0) {
                if (write != read) *write = std::make_unique<RmRecord>(**read);
                ++write;
            }
        }
        records_.erase(write, records_.end());
        idx_ = 0;
        is_end_ = records_.empty();
    }

    void nextTuple() override {
        ++idx_;
        if (idx_ >= records_.size()) is_end_ = true;
    }

    std::unique_ptr<RmRecord> Next() override {
        return std::make_unique<RmRecord>(*records_[idx_]);
    }

    bool is_end() const override { return is_end_; }
    size_t tupleLen() const override { return len_; }
    const std::vector<ColMeta>& cols() const override { return cols_; }
    Rid& rid() override { return _abstract_rid; }
    std::string getType() override { return "DistinctExecutor"; }
};
