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
#include <algorithm>

#include "execution_defs.h"
#include "execution_manager.h"
#include "executor_abstract.h"
#include "index/ix.h"
#include "optimizer/plan.h"
#include "system/sm.h"

class SortExecutor : public AbstractExecutor {
   private:
    std::unique_ptr<AbstractExecutor> prev_;
    std::vector<OrderByPlan> order_bys_;
    std::vector<ColMeta> sort_cols_;
    std::vector<ColMeta> cols_;
    size_t len_;
    int limit_ = -1;
    std::vector<std::unique_ptr<RmRecord>> tuples_;
    size_t cursor_ = 0;

   public:
    SortExecutor(std::unique_ptr<AbstractExecutor> prev, TabCol sel_cols, bool is_desc)
        : SortExecutor(std::move(prev), std::vector<OrderByPlan>{{sel_cols, is_desc}}, -1) {}

    SortExecutor(std::unique_ptr<AbstractExecutor> prev, std::vector<OrderByPlan> order_bys, int limit) {
        prev_ = std::move(prev);
        order_bys_ = std::move(order_bys);
        cols_ = prev_->cols();
        len_ = prev_->tupleLen();
        limit_ = limit;
        for (const auto &order : order_bys_) {
            sort_cols_.push_back(prev_->get_col_offset(order.col));
        }
    }

    void beginTuple() override { 
        tuples_.clear();
        cursor_ = 0;
        auto record_less = [&](const RmRecord *lhs, const RmRecord *rhs) {
            for (size_t i = 0; i < sort_cols_.size(); ++i) {
                const auto &col = sort_cols_[i];
                int cmp = compare_raw_value(lhs->data + col.offset, rhs->data + col.offset, col.type, col.len);
                if (cmp != 0) {
                    return order_bys_[i].is_desc ? cmp > 0 : cmp < 0;
                }
            }
            return false;
        };

        if (limit_ >= 0 && sort_cols_.empty()) {
            for (prev_->beginTuple(); !prev_->is_end(); prev_->nextTuple()) {
                auto record = prev_->Next();
                if (tuples_.size() < static_cast<size_t>(limit_)) {
                    tuples_.push_back(std::move(record));
                }
            }
            return;
        }

        if (limit_ >= 0) {
            struct RankedRecord {
                std::unique_ptr<RmRecord> record;
                size_t sequence = 0;
            };
            std::vector<RankedRecord> heap;
            heap.reserve(std::min<size_t>(static_cast<size_t>(limit_), 4096));
            auto ranked_less = [&](const RankedRecord &lhs, const RankedRecord &rhs) {
                if (record_less(lhs.record.get(), rhs.record.get())) {
                    return true;
                }
                if (record_less(rhs.record.get(), lhs.record.get())) {
                    return false;
                }
                return lhs.sequence < rhs.sequence;
            };

            size_t sequence = 0;
            for (prev_->beginTuple(); !prev_->is_end(); prev_->nextTuple(), ++sequence) {
                auto record = prev_->Next();
                if (limit_ == 0) {
                    continue;
                }
                RankedRecord candidate{std::move(record), sequence};
                if (heap.size() < static_cast<size_t>(limit_)) {
                    heap.push_back(std::move(candidate));
                    std::push_heap(heap.begin(), heap.end(), ranked_less);
                } else if (ranked_less(candidate, heap.front())) {
                    std::pop_heap(heap.begin(), heap.end(), ranked_less);
                    heap.back() = std::move(candidate);
                    std::push_heap(heap.begin(), heap.end(), ranked_less);
                }
            }
            std::sort(heap.begin(), heap.end(), ranked_less);
            tuples_.reserve(heap.size());
            for (auto &item : heap) {
                tuples_.push_back(std::move(item.record));
            }
            return;
        }

        for (prev_->beginTuple(); !prev_->is_end(); prev_->nextTuple()) {
            tuples_.push_back(prev_->Next());
        }
        if (!sort_cols_.empty()) {
            auto less = [&](const auto &lhs, const auto &rhs) {
                return record_less(lhs.get(), rhs.get());
            };
            std::stable_sort(tuples_.begin(), tuples_.end(), less);
        }
    }

    void nextTuple() override {
        if (cursor_ < tuples_.size()) {
            cursor_++;
        }
    }

    std::unique_ptr<RmRecord> Next() override {
        if (is_end()) {
            return nullptr;
        }
        return std::move(tuples_[cursor_]);
    }

    bool is_end() const override {
        return cursor_ >= tuples_.size() || (limit_ >= 0 && cursor_ >= static_cast<size_t>(limit_));
    }

    size_t tupleLen() const override { return len_; }

    const std::vector<ColMeta> &cols() const override { return cols_; }

    ColMeta get_col_offset(const TabCol &target) override { return *get_col(cols_, target); }

    Rid &rid() override { return _abstract_rid; }
};
