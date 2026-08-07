/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2. */

#pragma once

#include <algorithm>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

#include "execution_defs.h"
#include "executor_abstract.h"
#include "optimizer/plan.h"

class UnionExecutor : public AbstractExecutor {
   private:
    std::vector<std::unique_ptr<AbstractExecutor>> children_;
    std::vector<ColMeta> cols_;
    std::vector<OrderByPlan> order_bys_;
    size_t len_ = 0;
    std::vector<std::unique_ptr<RmRecord>> tuples_;
    size_t cursor_ = 0;

    std::unique_ptr<RmRecord> convert_record(const RmRecord *src, const std::vector<ColMeta> &src_cols) const {
        auto out = std::make_unique<RmRecord>(len_);
        memset(out->data, 0, len_);
        for (size_t i = 0; i < cols_.size(); ++i) {
            const auto &dst_col = cols_[i];
            const auto &src_col = src_cols[i];
            const char *src_data = src->data + src_col.offset;
            char *dst_data = out->data + dst_col.offset;
            if (dst_col.type == src_col.type) {
                memcpy(dst_data, src_data, std::min(dst_col.len, src_col.len));
            } else if (dst_col.type == TYPE_FLOAT && src_col.type == TYPE_INT) {
                float val = static_cast<float>(*reinterpret_cast<const int *>(src_data));
                memcpy(dst_data, &val, sizeof(float));
            } else {
                throw IncompatibleTypeError(coltype2str(src_col.type), coltype2str(dst_col.type));
            }
        }
        return out;
    }

    ColMeta order_col(const TabCol &target) const {
        for (const auto &col : cols_) {
            if ((target.tab_name.empty() || target.tab_name == col.tab_name) && target.col_name == col.name) {
                return col;
            }
        }
        throw ColumnNotFoundError(target.col_name);
    }

   public:
    UnionExecutor(std::vector<std::unique_ptr<AbstractExecutor>> children, std::vector<ColMeta> cols,
                  std::vector<OrderByPlan> order_bys)
        : children_(std::move(children)), cols_(std::move(cols)), order_bys_(std::move(order_bys)) {
        if (!cols_.empty()) {
            len_ = cols_.back().offset + cols_.back().len;
        }
    }

    void beginTuple() override {
        tuples_.clear();
        cursor_ = 0;
        std::unordered_set<std::string> seen;
        for (auto &child : children_) {
            const auto &child_cols = child->cols();
            if (child_cols.size() != cols_.size()) {
                throw RMDBError("UNION column count mismatch");
            }
            for (child->beginTuple(); !child->is_end(); child->nextTuple()) {
                auto src = child->Next();
                auto rec = convert_record(src.get(), child_cols);
                std::string key(rec->data, rec->data + len_);
                if (seen.insert(key).second) {
                    tuples_.push_back(std::move(rec));
                }
            }
        }

        std::stable_sort(tuples_.begin(), tuples_.end(), [&](const auto &lhs, const auto &rhs) {
            for (const auto &order_by : order_bys_) {
                auto col = order_col(order_by.col);
                int cmp = compare_raw_value(lhs->data + col.offset, rhs->data + col.offset, col.type, col.len);
                if (cmp != 0) {
                    return order_by.is_desc ? cmp > 0 : cmp < 0;
                }
            }
            return false;
        });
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

    bool is_end() const override { return cursor_ >= tuples_.size(); }

    size_t tupleLen() const override { return len_; }

    const std::vector<ColMeta> &cols() const override { return cols_; }

    ColMeta get_col_offset(const TabCol &target) override { return order_col(target); }

    Rid &rid() override { return _abstract_rid; }
};
