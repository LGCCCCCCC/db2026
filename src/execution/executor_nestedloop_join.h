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

#include <unordered_map>

#include "execution_defs.h"
#include "execution_manager.h"
#include "executor_abstract.h"
#include "index/ix.h"
#include "system/sm.h"

class NestedLoopJoinExecutor : public AbstractExecutor {
   private:
    std::unique_ptr<AbstractExecutor> left_;    // 左儿子节点（需要join的表）
    std::unique_ptr<AbstractExecutor> right_;   // 右儿子节点（需要join的表）
    size_t len_;                                // join后获得的每条记录的长度
    std::vector<ColMeta> cols_;                 // join后获得的记录的字段

    struct EqualityKey {
        ColMeta left;
        ColMeta right;
    };

    std::vector<Condition> fed_conds_;          // join条件
    std::vector<std::unique_ptr<RmRecord>> build_rows_;
    std::unordered_map<std::string, std::vector<const RmRecord *>> hash_;
    std::vector<EqualityKey> active_keys_;
    AbstractExecutor *probe_ = nullptr;
    std::unique_ptr<RmRecord> probe_record_;
    const std::vector<const RmRecord *> *probe_matches_ = nullptr;
    size_t match_cursor_ = 0;
    std::unique_ptr<RmRecord> nested_left_;
    std::unique_ptr<RmRecord> current_;
    bool build_left_ = true;
    bool nested_mode_ = false;
    bool end_ = true;
    static constexpr size_t kMaxHashRowsBytes = 24ULL * 1024 * 1024;
    static constexpr size_t kMaxHashTotalBytes = 64ULL * 1024 * 1024;

    static const ColMeta *find_executor_col(const std::vector<ColMeta> &cols, const TabCol &target) {
        auto pos = std::find_if(cols.begin(), cols.end(), [&](const ColMeta &col) {
            return col.tab_name == target.tab_name && col.name == target.col_name;
        });
        return pos == cols.end() ? nullptr : &(*pos);
    }

    std::vector<EqualityKey> equality_keys() const {
        std::vector<EqualityKey> keys;
        const auto &left_cols = left_->cols();
        const auto &right_cols = right_->cols();
        for (const auto &cond : fed_conds_) {
            if (cond.is_rhs_val || cond.op != OP_EQ) {
                continue;
            }
            const ColMeta *lhs_left = find_executor_col(left_cols, cond.lhs_col);
            const ColMeta *rhs_right = find_executor_col(right_cols, cond.rhs_col);
            if (lhs_left != nullptr && rhs_right != nullptr) {
                keys.push_back({*lhs_left, *rhs_right});
                continue;
            }
            const ColMeta *rhs_left = find_executor_col(left_cols, cond.rhs_col);
            const ColMeta *lhs_right = find_executor_col(right_cols, cond.lhs_col);
            if (rhs_left != nullptr && lhs_right != nullptr) {
                keys.push_back({*rhs_left, *lhs_right});
            }
        }
        return keys;
    }

    static void append_key(std::string *key, const RmRecord *record, const ColMeta &column) {
        if (column.type == TYPE_FLOAT) {
            float value = 0;
            memcpy(&value, record->data + column.offset, sizeof(value));
            if (value == 0.0F) {
                value = 0.0F;
            }
            key->append(reinterpret_cast<const char *>(&value), sizeof(value));
            return;
        }
        key->append(record->data + column.offset, column.len);
    }

    static std::string make_key(const RmRecord *record, const std::vector<EqualityKey> &keys, bool left_side) {
        std::string key;
        size_t key_size = 0;
        for (const auto &item : keys) {
            key_size += static_cast<size_t>(left_side ? item.left.len : item.right.len);
        }
        key.reserve(key_size);
        for (const auto &item : keys) {
            append_key(&key, record, left_side ? item.left : item.right);
        }
        return key;
    }

    std::unique_ptr<RmRecord> make_joined(const RmRecord *left_record, const RmRecord *right_record) {
        auto joined = std::make_unique<RmRecord>(static_cast<int>(len_));
        memcpy(joined->data, left_record->data, left_->tupleLen());
        memcpy(joined->data + left_->tupleLen(), right_record->data, right_->tupleLen());
        if (!eval_conds(cols_, fed_conds_, joined.get())) {
            return nullptr;
        }
        return joined;
    }

    bool materialize_build_side(AbstractExecutor *child) {
        build_rows_.clear();
        const size_t row_bytes = child->tupleLen() + sizeof(RmRecord) + sizeof(std::unique_ptr<RmRecord>) + 16;
        size_t bytes = 0;
        for (child->beginTuple(); !child->is_end(); child->nextTuple()) {
            auto record = child->Next();
            if (record == nullptr || row_bytes > kMaxHashRowsBytes ||
                bytes > kMaxHashRowsBytes - row_bytes) {
                build_rows_.clear();
                return false;
            }
            bytes += row_bytes;
            build_rows_.push_back(std::move(record));
        }
        return true;
    }

    bool build_hash(bool build_left) {
        hash_.clear();
        build_left_ = build_left;
        size_t estimated_bytes = build_rows_.size() *
                                 ((build_left ? left_->tupleLen() : right_->tupleLen()) +
                                  sizeof(RmRecord) + sizeof(std::unique_ptr<RmRecord>) + 16);
        const size_t max_buckets = kMaxHashTotalBytes / sizeof(void *);
        hash_.reserve(std::min(build_rows_.size() * 2, max_buckets));
        estimated_bytes += hash_.bucket_count() * sizeof(void *);

        for (const auto &record : build_rows_) {
            std::string key = make_key(record.get(), active_keys_, build_left_);
            const size_t old_bucket_count = hash_.bucket_count();
            auto [bucket, inserted] = hash_.try_emplace(std::move(key));
            if (inserted) {
                estimated_bytes += sizeof(*bucket) + bucket->first.capacity() + 32;
                if (hash_.bucket_count() > old_bucket_count) {
                    estimated_bytes += (hash_.bucket_count() - old_bucket_count) * sizeof(void *);
                }
            }
            const size_t old_capacity = bucket->second.capacity();
            bucket->second.push_back(record.get());
            estimated_bytes +=
                (bucket->second.capacity() - old_capacity) * sizeof(const RmRecord *);
            if (estimated_bytes > kMaxHashTotalBytes) {
                hash_.clear();
                build_rows_.clear();
                return false;
            }
        }
        return true;
    }

    bool prepare_hash_side(AbstractExecutor *child, bool build_left) {
        return materialize_build_side(child) && build_hash(build_left);
    }

    void advance_hash() {
        current_.reset();
        while (true) {
            while (probe_matches_ != nullptr && match_cursor_ < probe_matches_->size()) {
                const RmRecord *build = (*probe_matches_)[match_cursor_++];
                auto joined = make_joined(build_left_ ? build : probe_record_.get(),
                                          build_left_ ? probe_record_.get() : build);
                if (joined != nullptr) {
                    current_ = std::move(joined);
                    end_ = false;
                    return;
                }
            }
            probe_matches_ = nullptr;
            probe_record_.reset();

            if (probe_ == nullptr || probe_->is_end()) {
                end_ = true;
                return;
            }
            probe_record_ = probe_->Next();
            probe_->nextTuple();
            if (probe_record_ == nullptr) {
                continue;
            }
            auto match = hash_.find(make_key(probe_record_.get(), active_keys_, !build_left_));
            if (match == hash_.end()) {
                continue;
            }
            probe_matches_ = &match->second;
            match_cursor_ = 0;
        }
    }

    void advance_nested() {
        current_.reset();
        while (true) {
            if (nested_left_ == nullptr) {
                if (left_->is_end()) {
                    end_ = true;
                    return;
                }
                nested_left_ = left_->Next();
                left_->nextTuple();
                right_->beginTuple();
            }
            while (!right_->is_end()) {
                auto right_record = right_->Next();
                right_->nextTuple();
                auto joined = make_joined(nested_left_.get(), right_record.get());
                if (joined != nullptr) {
                    current_ = std::move(joined);
                    end_ = false;
                    return;
                }
            }
            nested_left_.reset();
        }
    }

   public:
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
        fed_conds_ = std::move(conds);

    }

    void beginTuple() override {
        build_rows_.clear();
        hash_.clear();
        active_keys_ = equality_keys();
        probe_ = nullptr;
        probe_record_.reset();
        probe_matches_ = nullptr;
        match_cursor_ = 0;
        nested_left_.reset();
        current_.reset();
        nested_mode_ = active_keys_.empty();
        end_ = false;

        if (!nested_mode_) {
            if (prepare_hash_side(left_.get(), true)) {
                if (build_rows_.empty()) {
                    end_ = true;
                    return;
                }
                probe_ = right_.get();
            } else if (prepare_hash_side(right_.get(), false)) {
                if (build_rows_.empty()) {
                    end_ = true;
                    return;
                }
                probe_ = left_.get();
            } else {
                build_rows_.clear();
                hash_.clear();
                nested_mode_ = true;
            }
        }

        if (nested_mode_) {
            left_->beginTuple();
            advance_nested();
        } else {
            probe_->beginTuple();
            advance_hash();
        }
    }

    void nextTuple() override {
        if (nested_mode_) {
            advance_nested();
        } else {
            advance_hash();
        }
    }

    std::unique_ptr<RmRecord> Next() override {
        if (is_end()) {
            return nullptr;
        }
        return std::move(current_);
    }

    bool is_end() const override { return end_; }

    size_t tupleLen() const override { return len_; }

    const std::vector<ColMeta> &cols() const override { return cols_; }

    ColMeta get_col_offset(const TabCol &target) override { return *get_col(cols_, target); }

    Rid &rid() override { return _abstract_rid; }
};
