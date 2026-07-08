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

#include <set>

#include "execution_defs.h"
#include "execution_manager.h"
#include "executor_abstract.h"
#include "index/ix.h"
#include "system/sm.h"

class SeqScanExecutor : public AbstractExecutor {
private:
    std::string tab_name_;              // 表的名称
    std::vector<Condition> conds_;      // scan的条件
    RmFileHandle *fh_;                  // 表的数据文件句柄
    std::vector<ColMeta> cols_;         // scan后生成的记录的字段
    size_t len_;                        // scan后生成的每条记录的长度
    std::unique_ptr<RecScan> scan_;     // table_iterator
    bool end_ = false;
    bool use_mvcc_ = false;
    bool use_mvcc_direct_ = false;
    std::vector<TxnRecord> mvcc_records_;
    size_t mvcc_pos_ = 0;
    std::set<TxnRidKey> mvcc_direct_read_rids_;
    std::unique_ptr<RmRecord> cur_record_ = nullptr;
    SmManager *sm_manager_;

public:
    SeqScanExecutor(SmManager *sm_manager, std::string tab_name,
                    std::vector<Condition> conds, Context *context) {
        sm_manager_ = sm_manager;
        tab_name_ = std::move(tab_name);
        conds_ = std::move(conds);
        TabMeta &tab = sm_manager_->db_.get_table(tab_name_);
        fh_ = sm_manager_->fhs_.at(tab_name_).get();
        cols_ = tab.cols;
        len_ = cols_.back().offset + cols_.back().len;
        context_ = context;
    }

    void beginTuple() override {
        use_mvcc_ = context_ != nullptr && context_->txn_ != nullptr && context_->txn_->use_mvcc();
        use_mvcc_direct_ = false;
        mvcc_direct_read_rids_.clear();
        bool can_use_direct = !use_mvcc_ ||
            TransactionManager::can_use_mvcc_index_scan(context_->txn_, tab_name_);
        if (use_mvcc_ && can_use_direct) {
            use_mvcc_direct_ = true;
            scan_ = std::make_unique<RmScan>(fh_);
            nextTuple();
            return;
        }
        if (use_mvcc_) {
            TransactionManager::ensure_table_snapshot(context_->txn_, sm_manager_, tab_name_);
            mvcc_records_.clear();
            std::set<TxnRidKey> read_rids;
            for (auto &record : context_->txn_->get_visible_records(tab_name_)) {
                sql_profile_scan(tab_name_, false, true);
                if (record.record != nullptr && match_record(record.record.get())) {
                    read_rids.insert({record.rid.page_no, record.rid.slot_no});
                    mvcc_records_.push_back(record);
                }
            }
            TransactionManager::record_predicate_read(context_->txn_, tab_name_, conds_, read_rids, cols_);
            mvcc_pos_ = 0;
            if (mvcc_records_.empty()) {
                end_ = true;
                cur_record_ = nullptr;
                return;
            }
            _abstract_rid = mvcc_records_[mvcc_pos_].rid;
            cur_record_ = std::make_unique<RmRecord>(*mvcc_records_[mvcc_pos_].record);
            end_ = false;
            return;
        }
        scan_ = std::make_unique<RmScan>(fh_);
        nextTuple();  // 直接推进到第一条满足条件的记录
    }

    void nextTuple() override {
        if (use_mvcc_direct_) {
            end_ = true;
            while (!scan_->is_end())
            {
                Rid cur = scan_->rid();
                auto rec = fh_->get_record(cur, context_);
                sql_profile_scan(tab_name_, false);
                scan_->next();
                if (match_record(rec.get()))
                {
                    _abstract_rid = cur;
                    mvcc_direct_read_rids_.insert({cur.page_no, cur.slot_no});
                    cur_record_ = std::move(rec);
                    end_ = false;
                    return;
                }
            }
            TransactionManager::record_predicate_read(context_->txn_, tab_name_, conds_,
                                                      mvcc_direct_read_rids_, cols_);
            cur_record_ = nullptr;
            return;
        }
        if (use_mvcc_) {
            mvcc_pos_++;
            if (mvcc_pos_ >= mvcc_records_.size()) {
                end_ = true;
                cur_record_ = nullptr;
                return;
            }
            _abstract_rid = mvcc_records_[mvcc_pos_].rid;
            cur_record_ = std::make_unique<RmRecord>(*mvcc_records_[mvcc_pos_].record);
            end_ = false;
            return;
        }
        end_ = true;  // 先假设已结束，找到匹配记录后再重置
        while (!scan_->is_end())
        {
            Rid cur = scan_->rid();
            auto rec = fh_->get_record(cur, context_);
            sql_profile_scan(tab_name_, false);
            scan_->next();
            if (match_record(rec.get()))
            {
                _abstract_rid = cur;
                // 谓词匹配时记录已经取出，留给Next()直接复用，避免同一行按rid重复get_record
                cur_record_ = std::move(rec);
                end_ = false;
                return;
            }
        }
    }

    std::unique_ptr<RmRecord> Next() override
    {
        if (end_) return nullptr;
        sql_profile_return(tab_name_);
        return std::make_unique<RmRecord>(*cur_record_);
    }

    Rid &rid() override { return _abstract_rid; }

    bool is_end() const override { return end_; }

    size_t tupleLen() const override { return len_; }

    std::string getType() override { return "SeqScanExecutor"; }

    const std::vector<ColMeta> &cols() const override { return cols_; }

private:
    bool eval_cond(const ColMeta &col, const char *rec_data, const Condition &cond) const 
    {
        const char *lhs = rec_data + col.offset;

        // 处理数值比较
        if (col.type != TYPE_STRING && cond.rhs_val.type != TYPE_STRING) 
        {
            // 提取列值
            double l = (col.type == TYPE_INT)
                ? static_cast<double>(*reinterpret_cast<const int *>(lhs))
                : static_cast<double>(*reinterpret_cast<const float *>(lhs));
            // 提取条件值
            double r = (cond.rhs_val.type == TYPE_INT)
                ? static_cast<double>(cond.rhs_val.int_val)
                : static_cast<double>(cond.rhs_val.float_val);
            // 统一比较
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
        std::string ls(lhs, col.len);
        strip_null(ls);
        std::string rs(cond.rhs_val.raw->data, cond.rhs_val.raw->size);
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

    // 检查一条记录是否满足所有 where 条件
    bool match_record(const RmRecord *rec) const 
    {
        for (const auto &cond : conds_) 
        {
            // 跳过列与列比较（当前不支持）以及不属于本表的条件
            if (!cond.is_rhs_val || cond.lhs_col.tab_name != tab_name_) continue;
            const ColMeta *col = nullptr;
            for (const auto &c : cols_)
                if (c.name == cond.lhs_col.col_name) 
                {
                    col = &c;
                    break; 
                }
            if (!col || !eval_cond(*col, rec->data, cond)) return false;
        }
        return true;
    }
};
