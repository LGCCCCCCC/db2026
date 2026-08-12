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
#include <unordered_map>

/**
 * HashJoinExecutor: 哈希连接（等值连接）
 * build：右表（内表）按连接键建哈希表（键 -> 右行列表）
 * probe：左表逐行算键，命中后过滤残余条件输出
 * 支持多列等值连接键。
 */
class HashJoinExecutor : public AbstractExecutor {
   private:
    std::unique_ptr<AbstractExecutor> left_;
    std::unique_ptr<AbstractExecutor> right_;
    std::vector<Condition> fed_conds_;        // 全部连接条件（含残余非等值条件）
    size_t len_;
    std::vector<ColMeta> cols_;               // 输出列（左右合并）
    size_t left_len_;
    bool is_end_;

    // 等值连接键（左列 / 右列元信息）
    struct HashKeyCol {
        size_t left_offset;
        size_t right_offset;
        ColType type;
        int len;
    };
    std::vector<HashKeyCol> key_cols_;

    // 哈希键：连接键各列定长字节拼成的字符串
    struct KeyHash {
        size_t operator()(const std::string& s) const { return std::hash<std::string>()(s); }
    };
    std::unordered_map<std::string, std::vector<std::unique_ptr<RmRecord>>, KeyHash> hash_table_;

    // 输出物化
    std::vector<std::unique_ptr<RmRecord>> output_rows_;
    size_t out_idx_;

   public:
    HashJoinExecutor(std::unique_ptr<AbstractExecutor> left, std::unique_ptr<AbstractExecutor> right,
                     std::vector<Condition> conds)
        : left_(std::move(left)), right_(std::move(right)), fed_conds_(std::move(conds)) {
        left_len_ = left_->tupleLen();
        len_ = left_len_ + right_->tupleLen();
        cols_ = left_->cols();
        auto right_cols = right_->cols();
        for (auto& col : right_cols) col.offset += left_len_;
        cols_.insert(cols_.end(), right_cols.begin(), right_cols.end());
        is_end_ = false;
        out_idx_ = 0;

        // 提取等值连接键：列-列、OP_EQ 的条件
        auto left_cols = left_->cols();
        auto right_cols2 = right_->cols();
        for (const auto& cond : fed_conds_) {
            if (cond.is_rhs_val || cond.op != OP_EQ) continue;  // 只支持等值列-列键
            bool lhs_in_left = std::any_of(left_cols.begin(), left_cols.end(),
                [&](const ColMeta& c) { return c.name == cond.lhs_col.col_name &&
                                               (cond.lhs_col.tab_name.empty() || c.tab_name == cond.lhs_col.tab_name); });
            HashKeyCol kc;
            if (lhs_in_left) {
                auto lc = get_col(left_cols, cond.lhs_col);
                auto rc = get_col(right_cols2, cond.rhs_col);
                kc.left_offset = lc->offset; kc.right_offset = rc->offset;
                kc.type = lc->type; kc.len = lc->len;
            } else {
                auto lc = get_col(left_cols, cond.rhs_col);
                auto rc = get_col(right_cols2, cond.lhs_col);
                kc.left_offset = lc->offset; kc.right_offset = rc->offset;
                kc.type = lc->type; kc.len = lc->len;
            }
            key_cols_.push_back(kc);
        }
    }

    void beginTuple() override {
        is_end_ = false;
        out_idx_ = 0;
        output_rows_.clear();
        hash_table_.clear();

        // build：右表（内表）建哈希
        right_->beginTuple();
        while (!right_->is_end()) {
            auto rec = right_->Next();
            if (rec) {
                std::string key = build_hash_key(rec.get(), false);
                hash_table_[key].push_back(std::move(rec));
            }
            right_->nextTuple();
        }

        // probe：左表逐行匹配
        left_->beginTuple();
        while (!left_->is_end()) {
            auto rec = left_->Next();
            if (rec) {
                std::string key = build_hash_key(rec.get(), true);
                auto it = hash_table_.find(key);
                if (it != hash_table_.end()) {
                    for (auto& r : it->second) {
                        if (eval_join_conds(rec.get(), r.get())) {
                            push_output(rec.get(), r.get());
                        }
                    }
                }
            }
            left_->nextTuple();
        }

        if (output_rows_.empty()) is_end_ = true;
    }

    void nextTuple() override {
        ++out_idx_;
        if (out_idx_ >= output_rows_.size()) is_end_ = true;
    }

    std::unique_ptr<RmRecord> Next() override {
        return std::make_unique<RmRecord>(*output_rows_[out_idx_]);
    }

    bool is_end() const override { return is_end_; }
    size_t tupleLen() const override { return len_; }
    const std::vector<ColMeta>& cols() const override { return cols_; }
    Rid& rid() override { return _abstract_rid; }
    std::string getType() override { return "HashJoinExecutor"; }

   private:
    std::string build_hash_key(const RmRecord* rec, bool is_left) {
        std::string key;
        for (auto& kc : key_cols_) {
            size_t off = is_left ? kc.left_offset : kc.right_offset;
            key.append(rec->data + off, kc.len);
        }
        return key;
    }

    void push_output(const RmRecord* l, const RmRecord* r) {
        auto rec = std::make_unique<RmRecord>(len_);
        memcpy(rec->data, l->data, left_len_);
        memcpy(rec->data + left_len_, r->data, right_->tupleLen());
        output_rows_.push_back(std::move(rec));
    }

    bool eval_join_conds(const RmRecord* left_rec, const RmRecord* right_rec) {
        if (fed_conds_.empty()) return true;
        for (auto& cond : fed_conds_) {
            char *lhs_data, *rhs_data;
            ColType lhs_type, rhs_type;
            int lhs_len, rhs_len;
            auto lhs_it = get_col(cols_, cond.lhs_col);
            lhs_type = lhs_it->type; lhs_len = lhs_it->len;
            lhs_data = (lhs_it->offset < (int)left_len_)
                ? left_rec->data + lhs_it->offset
                : const_cast<char*>(right_rec->data) + (lhs_it->offset - left_len_);
            if (cond.is_rhs_val) {
                rhs_type = cond.rhs_val.type;
                rhs_data = cond.rhs_val.raw->data;
                rhs_len = cond.rhs_val.raw->size;
            } else {
                auto rhs_it = get_col(cols_, cond.rhs_col);
                rhs_type = rhs_it->type; rhs_len = rhs_it->len;
                rhs_data = (rhs_it->offset < (int)left_len_)
                    ? left_rec->data + rhs_it->offset
                    : const_cast<char*>(right_rec->data) + (rhs_it->offset - left_len_);
            }
            int cmp;
            if (lhs_type == rhs_type) {
                cmp = ix_compare(lhs_data, rhs_data, lhs_type, lhs_len);
            } else if ((lhs_type == TYPE_INT && rhs_type == TYPE_FLOAT) ||
                       (lhs_type == TYPE_FLOAT && rhs_type == TYPE_INT)) {
                float lv = (lhs_type == TYPE_INT) ? (float)(*(int*)lhs_data) : *(float*)lhs_data;
                float rv = (rhs_type == TYPE_INT) ? (float)(*(int*)rhs_data) : *(float*)rhs_data;
                cmp = (lv < rv) ? -1 : ((lv > rv) ? 1 : 0);
            } else {
                throw IncompatibleTypeError(coltype2str(lhs_type), coltype2str(rhs_type));
            }
            switch (cond.op) {
                case OP_EQ: if (cmp != 0) return false; break;
                case OP_NE: if (cmp == 0) return false; break;
                case OP_LT: if (cmp >= 0) return false; break;
                case OP_GT: if (cmp <= 0) return false; break;
                case OP_LE: if (cmp > 0) return false; break;
                case OP_GE: if (cmp < 0) return false; break;
                default: throw InternalError("Unknown CompOp");
            }
        }
        return true;
    }
};
