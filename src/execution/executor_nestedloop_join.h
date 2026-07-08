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
#include "system/sm.h"

class NestedLoopJoinExecutor : public AbstractExecutor {
private:
    std::unique_ptr<AbstractExecutor> left_;    // 左儿子节点（需要join的表）
    std::unique_ptr<AbstractExecutor> right_;   // 右儿子节点（需要join的表）
    std::vector<Condition> conds_;              // join条件
    std::vector<ColMeta> cols_;                 // join后获得的记录的字段
    size_t len_;                                // join后获得的每条记录的长度
    size_t left_len_;                           // 左表记录长度
    bool end_ = false;

    // 条件列缓存，在构造时预计算，避免每次比较都查找列元数据
    struct CondMeta {
        const ColMeta *lhs_col;
        const ColMeta *rhs_col;  // is_rhs_val为true时为nullptr
        bool is_rhs_val;
    };
    std::vector<CondMeta> cond_meta_;

public:
    NestedLoopJoinExecutor(std::unique_ptr<AbstractExecutor> left,std::unique_ptr<AbstractExecutor> right,std::vector<Condition> conds) {
        left_ = std::move(left);
        right_ = std::move(right);
        left_len_ = left_->tupleLen();
        len_ = left_len_ + right_->tupleLen();

        cols_ = left_->cols();
        auto right_cols = right_->cols();
        for (auto &col : right_cols)
            col.offset += left_len_;  // 右表列偏移量需加上左表长度
        cols_.insert(cols_.end(), right_cols.begin(), right_cols.end());

        end_ = false;
        conds_ = std::move(conds);

        // 预计算每个条件对应的列元数据
        for (auto &cond : conds_) 
        {
            CondMeta meta;
            meta.lhs_col = find_col(cond.lhs_col);
            if (!meta.lhs_col)
                throw ColumnNotFoundError(cond.lhs_col.tab_name + "." + cond.lhs_col.col_name);
            meta.is_rhs_val = cond.is_rhs_val;
            if (!cond.is_rhs_val) 
            {
                meta.rhs_col = find_col(cond.rhs_col);
                if (!meta.rhs_col)
                    throw ColumnNotFoundError(cond.rhs_col.tab_name + "." + cond.rhs_col.col_name);
            } 
            else 
                meta.rhs_col = nullptr;
            cond_meta_.push_back(meta);
        }
    }

    void beginTuple() override 
    {
        left_->beginTuple();
        end_ = left_->is_end();
        if (end_) return;
        right_->beginTuple();
        // 处理右表为空的情况
        if (right_->is_end()) nextTuple();
    }

    void nextTuple() override 
    {
        if (end_) return;
        while (true) 
        {
            // 1. 推进右表到下一条记录
            if (!right_->is_end()) 
            {
                right_->nextTuple();
                if (!right_->is_end()) return;  // 找到有效组合
            }
            // 2. 右表已遍历完，移动到下一个左表元组
            left_->nextTuple();
            if (left_->is_end()) 
            {
                end_ = true;
                return; 
            }
            // 3. 为新的左表元组重置右表
            right_->beginTuple();
            // 4. 右表非空则立即返回第一个组合，否则继续循环
            if (!right_->is_end()) return;
        }
    }

    std::unique_ptr<RmRecord> Next() override 
    {
        while (true) 
        {
            if (end_) return nullptr;  // 遍历结束
            // 1. 获取当前左右记录
            auto lrec = left_->Next();
            auto rrec = right_->Next();
            if (!lrec || !rrec) 
            { 
                nextTuple();
                continue; 
            }
            // 2. 拼接记录并检查条件
            auto rec = std::make_unique<RmRecord>(len_);
            memcpy(rec->data, lrec->data, left_len_);
            memcpy(rec->data + left_len_, rrec->data, rrec->size);
            if (all_conds_pass(rec.get())) return rec;  // 找到满足条件的记录
            nextTuple();  // 推进游标
        }
    }

    Rid &rid() override { return _abstract_rid; }

    bool is_end() const override { return end_; }

    size_t tupleLen() const override { return len_; }

    std::string getType() override { return "NestedLoopJoin"; }

    const std::vector<ColMeta> &cols() const override { return cols_; }

private:
    // 在 cols_ 中按表名和列名查找列元数据
    const ColMeta *find_col(const TabCol &target) const
    {
        for (const auto &col : cols_)
            if (col.tab_name == target.tab_name && col.name == target.col_name)
                return &col;
        return nullptr;
    }

    bool eval_cond(const CondMeta &meta, const Condition &cond, const RmRecord *rec) const
    {
        const char *lhs = rec->data + meta.lhs_col->offset;
        ColType lhs_type = meta.lhs_col->type;
        const char *rhs;
        ColType rhs_type;
        if (cond.is_rhs_val)
        {
            rhs = cond.rhs_val.raw->data;
            rhs_type = cond.rhs_val.type;
        }
        else
        {
            rhs = rec->data + meta.rhs_col->offset;
            rhs_type = meta.rhs_col->type;
        }

        // 处理数值比较
        if (lhs_type != TYPE_STRING && rhs_type != TYPE_STRING)
        {
            double l = (lhs_type == TYPE_INT)
                ? static_cast<double>(*reinterpret_cast<const int *>(lhs))
                : static_cast<double>(*reinterpret_cast<const float *>(lhs));
            double r = (rhs_type == TYPE_INT)
                ? static_cast<double>(*reinterpret_cast<const int *>(rhs))
                : static_cast<double>(*reinterpret_cast<const float *>(rhs));
            switch (cond.op) 
            {
                case OP_EQ: return l == r;
                case OP_NE: return l != r;
                case OP_LT: return l < r;
                case OP_GT: return l > r;
                case OP_LE: return l <= r;
                case OP_GE: return l >= r;
                default:    return false;
            }
        }

        // 处理字符串比较，去掉尾部 '\0' 填充后再比较
        auto strip_null = [](std::string &s) 
        {
            auto p = s.find_last_not_of('\0');
            s.erase(p != std::string::npos ? p + 1 : 0);
        };
        size_t llen = meta.lhs_col->len;
        size_t rlen = cond.is_rhs_val ? cond.rhs_val.raw->size : meta.rhs_col->len;
        std::string ls(lhs, llen), rs(rhs, rlen);
        strip_null(ls);
        strip_null(rs);
        int cmp = ls.compare(rs);
        switch (cond.op) 
        {
            case OP_EQ: return cmp == 0;
            case OP_NE: return cmp != 0;
            case OP_LT: return cmp < 0;
            case OP_GT: return cmp > 0;
            case OP_LE: return cmp <= 0;
            case OP_GE: return cmp >= 0;
            default:    return false;
        }
    }

    // 检查拼接记录是否满足所有join 条件
    bool all_conds_pass(const RmRecord *rec) const 
    {
        for (size_t i = 0; i < conds_.size(); i++)
            if (!eval_cond(cond_meta_[i], conds_[i], rec)) return false;
        return true;
    }
};

class IndexNestedLoopJoinExecutor : public AbstractExecutor {
private:
    std::unique_ptr<AbstractExecutor> left_;
    std::string right_tab_name_;
    std::string right_index_col_;
    TabCol left_key_col_;
    std::vector<Condition> conds_;
    std::vector<Condition> right_conds_;
    std::vector<ColMeta> cols_;
    std::vector<ColMeta> right_cols_;
    size_t len_;
    size_t left_len_;
    size_t right_len_;
    bool end_ = false;

    SmManager *sm_manager_;
    Context *context_;
    RmFileHandle *right_fh_;
    IndexMeta index_meta_;

    std::unique_ptr<RmRecord> left_rec_;
    std::vector<std::unique_ptr<RmRecord>> right_matches_;
    size_t right_pos_ = 0;
    std::unique_ptr<RmRecord> cur_record_;

    struct CondMeta {
        const ColMeta *lhs_col;
        const ColMeta *rhs_col;
        bool is_rhs_val;
    };
    std::vector<CondMeta> cond_meta_;

public:
    IndexNestedLoopJoinExecutor(std::unique_ptr<AbstractExecutor> left,
                                SmManager *sm_manager,
                                std::string right_tab_name,
                                std::string right_index_col,
                                TabCol left_key_col,
                                std::vector<Condition> conds,
                                std::vector<Condition> right_conds,
                                Context *context) {
        left_ = std::move(left);
        sm_manager_ = sm_manager;
        context_ = context;
        right_tab_name_ = std::move(right_tab_name);
        right_index_col_ = std::move(right_index_col);
        left_key_col_ = std::move(left_key_col);
        conds_ = std::move(conds);
        right_conds_ = std::move(right_conds);

        left_len_ = left_->tupleLen();
        TabMeta &right_tab = sm_manager_->db_.get_table(right_tab_name_);
        right_cols_ = right_tab.cols;
        right_len_ = right_cols_.back().offset + right_cols_.back().len;
        len_ = left_len_ + right_len_;
        right_fh_ = sm_manager_->fhs_.at(right_tab_name_).get();
        index_meta_ = *(right_tab.get_index_meta({right_index_col_}));

        cols_ = left_->cols();
        for (auto col : right_cols_) {
            col.offset += left_len_;
            cols_.push_back(col);
        }

        for (auto &cond : conds_) {
            CondMeta meta;
            meta.lhs_col = find_col(cond.lhs_col);
            if (!meta.lhs_col) {
                throw ColumnNotFoundError(cond.lhs_col.tab_name + "." + cond.lhs_col.col_name);
            }
            meta.is_rhs_val = cond.is_rhs_val;
            if (!cond.is_rhs_val) {
                meta.rhs_col = find_col(cond.rhs_col);
                if (!meta.rhs_col) {
                    throw ColumnNotFoundError(cond.rhs_col.tab_name + "." + cond.rhs_col.col_name);
                }
            } else {
                meta.rhs_col = nullptr;
            }
            cond_meta_.push_back(meta);
        }
    }

    void beginTuple() override {
        left_->beginTuple();
        if (left_->is_end()) {
            end_ = true;
            cur_record_ = nullptr;
            return;
        }
        left_rec_ = left_->Next();
        prepare_right_matches();
        fetch_next_record();
    }

    void nextTuple() override {
        if (end_) {
            return;
        }
        fetch_next_record();
    }

    std::unique_ptr<RmRecord> Next() override {
        if (end_ || !cur_record_) {
            return nullptr;
        }
        return std::make_unique<RmRecord>(*cur_record_);
    }

    Rid &rid() override { return _abstract_rid; }

    bool is_end() const override { return end_; }

    size_t tupleLen() const override { return len_; }

    std::string getType() override { return "IndexNestedLoopJoin"; }

    const std::vector<ColMeta> &cols() const override { return cols_; }

private:
    const ColMeta *find_col(const TabCol &target) const {
        for (const auto &col : cols_) {
            if (col.tab_name == target.tab_name && col.name == target.col_name) {
                return &col;
            }
        }
        return nullptr;
    }

    const ColMeta *find_left_col(const TabCol &target) const {
        for (const auto &col : left_->cols()) {
            if (col.tab_name == target.tab_name && col.name == target.col_name) {
                return &col;
            }
        }
        return nullptr;
    }

    const ColMeta *find_right_col(const std::string &col_name) const {
        for (const auto &col : right_cols_) {
            if (col.name == col_name) {
                return &col;
            }
        }
        return nullptr;
    }

    void write_index_key(char *dest) const {
        const ColMeta *left_col = find_left_col(left_key_col_);
        const ColMeta *right_col = find_right_col(right_index_col_);
        if (!left_col || !right_col || !left_rec_) {
            throw ColumnNotFoundError(left_key_col_.tab_name + "." + left_key_col_.col_name);
        }
        const char *src = left_rec_->data + left_col->offset;
        if (right_col->type == TYPE_INT) {
            int value = left_col->type == TYPE_FLOAT
                ? static_cast<int>(*reinterpret_cast<const float *>(src))
                : *reinterpret_cast<const int *>(src);
            memcpy(dest, &value, sizeof(int));
        } else if (right_col->type == TYPE_FLOAT) {
            float value = left_col->type == TYPE_INT
                ? static_cast<float>(*reinterpret_cast<const int *>(src))
                : *reinterpret_cast<const float *>(src);
            memcpy(dest, &value, sizeof(float));
        } else {
            memset(dest, 0, right_col->len);
            memcpy(dest, src, std::min(left_col->len, right_col->len));
        }
    }

    void prepare_right_matches() {
        right_matches_.clear();
        right_pos_ = 0;
        auto ih = sm_manager_->ihs_.at(
            sm_manager_->get_ix_manager()->get_index_name(right_tab_name_, index_meta_.cols)).get();
        std::vector<char> key(index_meta_.col_tot_len);
        write_index_key(key.data());
        auto lower = ih->lower_bound(key.data());
        auto upper = ih->upper_bound(key.data());
        IxScan scan(ih, lower, upper, sm_manager_->get_bpm());
        while (!scan.is_end()) {
            auto rid = scan.rid();
            auto rec = right_fh_->get_record(rid, context_);
            scan.next();
            if (right_conds_pass(rec.get())) {
                right_matches_.push_back(std::move(rec));
            }
        }
    }

    void fetch_next_record() {
        while (true) {
            while (right_pos_ < right_matches_.size()) {
                auto rec = std::make_unique<RmRecord>(len_);
                memcpy(rec->data, left_rec_->data, left_len_);
                memcpy(rec->data + left_len_, right_matches_[right_pos_]->data, right_len_);
                right_pos_++;
                if (all_conds_pass(rec.get())) {
                    cur_record_ = std::move(rec);
                    end_ = false;
                    return;
                }
            }

            left_->nextTuple();
            if (left_->is_end()) {
                end_ = true;
                cur_record_ = nullptr;
                return;
            }
            left_rec_ = left_->Next();
            prepare_right_matches();
        }
    }

    bool eval_value_cond(const ColMeta &col, const char *rec_data, const Condition &cond) const {
        const char *lhs = rec_data + col.offset;
        if (col.type != TYPE_STRING && cond.rhs_val.type != TYPE_STRING) {
            double l = col.type == TYPE_INT ? static_cast<double>(*reinterpret_cast<const int *>(lhs))
                                            : static_cast<double>(*reinterpret_cast<const float *>(lhs));
            double r = cond.rhs_val.type == TYPE_INT ? static_cast<double>(cond.rhs_val.int_val)
                                                     : static_cast<double>(cond.rhs_val.float_val);
            switch (cond.op) {
                case OP_EQ: return l == r;
                case OP_NE: return l != r;
                case OP_LT: return l < r;
                case OP_GT: return l > r;
                case OP_LE: return l <= r;
                case OP_GE: return l >= r;
                default:    return false;
            }
        }
        auto strip_null = [](std::string &s) {
            auto p = s.find_last_not_of('\0');
            s.erase(p != std::string::npos ? p + 1 : 0);
        };
        std::string ls(lhs, col.len);
        std::string rs(cond.rhs_val.raw->data, cond.rhs_val.raw->size);
        strip_null(ls);
        strip_null(rs);
        int cmp = ls.compare(rs);
        switch (cond.op) {
            case OP_EQ: return cmp == 0;
            case OP_NE: return cmp != 0;
            case OP_LT: return cmp < 0;
            case OP_GT: return cmp > 0;
            case OP_LE: return cmp <= 0;
            case OP_GE: return cmp >= 0;
            default:    return false;
        }
    }

    bool right_conds_pass(const RmRecord *rec) const {
        for (auto &cond : right_conds_) {
            if (!cond.is_rhs_val || cond.lhs_col.tab_name != right_tab_name_) {
                continue;
            }
            const ColMeta *col = find_right_col(cond.lhs_col.col_name);
            if (!col || !eval_value_cond(*col, rec->data, cond)) {
                return false;
            }
        }
        return true;
    }

    bool eval_cond(const CondMeta &meta, const Condition &cond, const RmRecord *rec) const {
        const char *lhs = rec->data + meta.lhs_col->offset;
        ColType lhs_type = meta.lhs_col->type;
        const char *rhs;
        ColType rhs_type;
        if (cond.is_rhs_val) {
            rhs = cond.rhs_val.raw->data;
            rhs_type = cond.rhs_val.type;
        } else {
            rhs = rec->data + meta.rhs_col->offset;
            rhs_type = meta.rhs_col->type;
        }
        if (lhs_type != TYPE_STRING && rhs_type != TYPE_STRING) {
            double l = lhs_type == TYPE_INT ? static_cast<double>(*reinterpret_cast<const int *>(lhs))
                                            : static_cast<double>(*reinterpret_cast<const float *>(lhs));
            double r = rhs_type == TYPE_INT ? static_cast<double>(*reinterpret_cast<const int *>(rhs))
                                            : static_cast<double>(*reinterpret_cast<const float *>(rhs));
            switch (cond.op) {
                case OP_EQ: return l == r;
                case OP_NE: return l != r;
                case OP_LT: return l < r;
                case OP_GT: return l > r;
                case OP_LE: return l <= r;
                case OP_GE: return l >= r;
                default:    return false;
            }
        }
        auto strip_null = [](std::string &s) {
            auto p = s.find_last_not_of('\0');
            s.erase(p != std::string::npos ? p + 1 : 0);
        };
        size_t llen = meta.lhs_col->len;
        size_t rlen = cond.is_rhs_val ? cond.rhs_val.raw->size : meta.rhs_col->len;
        std::string ls(lhs, llen), rs(rhs, rlen);
        strip_null(ls);
        strip_null(rs);
        int cmp = ls.compare(rs);
        switch (cond.op) {
            case OP_EQ: return cmp == 0;
            case OP_NE: return cmp != 0;
            case OP_LT: return cmp < 0;
            case OP_GT: return cmp > 0;
            case OP_LE: return cmp <= 0;
            case OP_GE: return cmp >= 0;
            default:    return false;
        }
    }

    bool all_conds_pass(const RmRecord *rec) const {
        for (size_t i = 0; i < conds_.size(); ++i) {
            if (!eval_cond(cond_meta_[i], conds_[i], rec)) {
                return false;
            }
        }
        return true;
    }
};
