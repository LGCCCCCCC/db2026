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

#include <limits>
#include <set>

#include "execution_defs.h"
#include "execution_manager.h"
#include "executor_abstract.h"
#include "index/ix.h"
#include "system/sm.h"

class IndexScanExecutor : public AbstractExecutor {
   private:
    std::string tab_name_;                      // 表名称
    TabMeta tab_;                               // 表的元数据
    std::vector<Condition> conds_;              // 扫描条件
    RmFileHandle *fh_;                          // 表的数据文件句柄
    std::vector<ColMeta> cols_;                 // 需要读取的字段
    size_t len_;                                // 选取出来的一条记录的长度
    std::vector<Condition> fed_conds_;          // 扫描条件，和conds_字段相同

    std::vector<std::string> index_col_names_;  // index scan涉及到的索引包含的字段
    IndexMeta index_meta_;                      // index scan涉及到的索引元数据

    Rid rid_;
    std::unique_ptr<RecScan> scan_;
    bool end_ = false;
    bool use_mvcc_ = false;
    bool use_mvcc_index_ = false;
    bool mvcc_predicate_recorded_ = false;
    std::vector<TxnRecord> mvcc_records_;
    size_t mvcc_pos_ = 0;
    std::set<TxnRidKey> mvcc_read_rids_;
    std::unique_ptr<RmRecord> cur_record_ = nullptr;

    SmManager *sm_manager_;

   public:
    IndexScanExecutor(SmManager *sm_manager, std::string tab_name, std::vector<Condition> conds, std::vector<std::string> index_col_names,
                    Context *context) {
        sm_manager_ = sm_manager;
        context_ = context;
        tab_name_ = std::move(tab_name);
        tab_ = sm_manager_->db_.get_table(tab_name_);
        conds_ = std::move(conds);
        // index_no_ = index_no;
        index_col_names_ = index_col_names; 
        index_meta_ = *(tab_.get_index_meta(index_col_names_));
        fh_ = sm_manager_->fhs_.at(tab_name_).get();
        cols_ = tab_.cols;
        len_ = cols_.back().offset + cols_.back().len;
        std::map<CompOp, CompOp> swap_op = {
            {OP_EQ, OP_EQ}, {OP_NE, OP_NE}, {OP_LT, OP_GT}, {OP_GT, OP_LT}, {OP_LE, OP_GE}, {OP_GE, OP_LE},
        };

        for (auto &cond : conds_) {
            if (cond.lhs_col.tab_name != tab_name_) {
                // lhs is on other table, now rhs must be on this table
                assert(!cond.is_rhs_val && cond.rhs_col.tab_name == tab_name_);
                // swap lhs and rhs
                std::swap(cond.lhs_col, cond.rhs_col);
                cond.op = swap_op.at(cond.op);
            }
        }
        fed_conds_ = conds_;
    }

    void beginTuple() override {
        use_mvcc_ = context_ != nullptr && context_->txn_ != nullptr && context_->txn_->use_mvcc();
        use_mvcc_index_ = false;
        mvcc_predicate_recorded_ = false;
        mvcc_read_rids_.clear();
        if (use_mvcc_ && !TransactionManager::can_use_mvcc_index_scan(context_->txn_, tab_name_)) {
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
            TransactionManager::record_predicate_read(context_->txn_, tab_name_, fed_conds_, read_rids, cols_);
            mvcc_pos_ = 0;
            if (mvcc_records_.empty()) {
                end_ = true;
                cur_record_ = nullptr;
                return;
            }
            rid_ = mvcc_records_[mvcc_pos_].rid;
            _abstract_rid = rid_;
            cur_record_ = std::make_unique<RmRecord>(*mvcc_records_[mvcc_pos_].record);
            end_ = false;
            return;
        }
        if (use_mvcc_) {
            use_mvcc_index_ = true;
        }
        auto ih = sm_manager_->ihs_.at(sm_manager_->get_ix_manager()->get_index_name(tab_name_, index_meta_.cols)).get();
        std::vector<char> lower_key(index_meta_.col_tot_len);
        std::vector<char> upper_key(index_meta_.col_tot_len);
        int key_offset = 0;
        for (auto &col : index_meta_.cols) {
            set_min_key(lower_key.data() + key_offset, col);
            set_max_key(upper_key.data() + key_offset, col);
            key_offset += col.len;
        }

        bool has_index_cond = false;
        bool lower_strict = false;
        bool upper_strict = false;
        key_offset = 0;
        for (int i = 0; i < index_meta_.col_num; ++i) {
            auto &col = index_meta_.cols[i];
            const Condition *eq_cond = nullptr;
            const Condition *lower_cond = nullptr;
            const Condition *upper_cond = nullptr;
            for (auto &cond : conds_) {
                if (!cond.is_rhs_val || cond.lhs_col.tab_name != tab_name_ || cond.lhs_col.col_name != col.name) {
                    continue;
                }
                if (cond.op == OP_EQ) {
                    eq_cond = &cond;
                } else if (cond.op == OP_GT || cond.op == OP_GE) {
                    lower_cond = &cond;
                } else if (cond.op == OP_LT || cond.op == OP_LE) {
                    upper_cond = &cond;
                }
            }

            if (eq_cond != nullptr) {
                auto raw = value_to_raw(col, eq_cond->rhs_val);
                memcpy(lower_key.data() + key_offset, raw.data(), col.len);
                memcpy(upper_key.data() + key_offset, raw.data(), col.len);
                has_index_cond = true;
                key_offset += col.len;
                continue;
            }

            if (lower_cond != nullptr) {
                auto raw = value_to_raw(col, lower_cond->rhs_val);
                memcpy(lower_key.data() + key_offset, raw.data(), col.len);
                lower_strict = lower_cond->op == OP_GT;
                if (lower_strict) {
                    set_remaining_key(lower_key.data(), i + 1, true);
                }
                has_index_cond = true;
            }
            if (upper_cond != nullptr) {
                auto raw = value_to_raw(col, upper_cond->rhs_val);
                memcpy(upper_key.data() + key_offset, raw.data(), col.len);
                upper_strict = upper_cond->op == OP_LT;
                if (upper_strict) {
                    set_remaining_key(upper_key.data(), i + 1, false);
                }
                has_index_cond = true;
            }
            break;
        }

        Iid lower;
        Iid upper;
        if (has_index_cond) {
            int key_cmp = compare_index_key(lower_key.data(), upper_key.data());
            if (key_cmp > 0 || (key_cmp == 0 && lower_strict && upper_strict)) {
                lower = ih->leaf_end();
                upper = lower;
            } else {
                lower = lower_strict ? ih->upper_bound(lower_key.data()) : ih->lower_bound(lower_key.data());
                upper = upper_strict ? ih->lower_bound(upper_key.data()) : ih->upper_bound(upper_key.data());
            }
        } else {
            lower = ih->leaf_begin();
            upper = ih->leaf_end();
        }
        scan_ = std::make_unique<IxScan>(ih, lower, upper, sm_manager_->get_bpm());
        nextTuple();
    }

    void nextTuple() override {
        if (use_mvcc_ && !use_mvcc_index_) {
            mvcc_pos_++;
            if (mvcc_pos_ >= mvcc_records_.size()) {
                end_ = true;
                cur_record_ = nullptr;
                return;
            }
            rid_ = mvcc_records_[mvcc_pos_].rid;
            _abstract_rid = rid_;
            cur_record_ = std::make_unique<RmRecord>(*mvcc_records_[mvcc_pos_].record);
            end_ = false;
            return;
        }
        end_ = true;
        while (!scan_->is_end()) {
            Rid cur = scan_->rid();
            sql_profile_scan(tab_name_, true);
            scan_->next();
            std::unique_ptr<RmRecord> rec;
            if (use_mvcc_index_) {
                TxnRecord txn_record;
                if (!TransactionManager::get_visible_record_by_rid(context_->txn_, sm_manager_, tab_name_, cur,
                                                                    txn_record)) {
                    continue;
                }
                rec = std::make_unique<RmRecord>(*txn_record.record);
            } else {
                rec = fh_->get_record(cur, context_);
            }
            if (match_record(rec.get())) {
                rid_ = cur;
                _abstract_rid = cur;
                if (use_mvcc_index_) {
                    mvcc_read_rids_.insert({cur.page_no, cur.slot_no});
                }
                // 谓词匹配时记录已经取出，留给Next()直接复用，避免同一行按rid重复get_record
                cur_record_ = std::move(rec);
                end_ = false;
                return;
            }
        }
        if (use_mvcc_index_ && !mvcc_predicate_recorded_) {
            TransactionManager::record_predicate_read(context_->txn_, tab_name_, fed_conds_, mvcc_read_rids_, cols_);
            mvcc_predicate_recorded_ = true;
        }
    }

    std::unique_ptr<RmRecord> Next() override {
        if (end_) return nullptr;
        sql_profile_return(tab_name_);
        return std::make_unique<RmRecord>(*cur_record_);
    }

    Rid &rid() override { return rid_; }

    bool is_end() const override { return end_; }

    size_t tupleLen() const override { return len_; }

    std::string getType() override { return "IndexScanExecutor"; }

    const std::vector<ColMeta> &cols() const override { return cols_; }

   private:
    void set_min_key(char *dest, const ColMeta &col) const {
        memset(dest, 0, col.len);
        if (col.type == TYPE_INT) {
            int value = std::numeric_limits<int>::min();
            memcpy(dest, &value, sizeof(int));
        } else if (col.type == TYPE_FLOAT) {
            float value = std::numeric_limits<float>::lowest();
            memcpy(dest, &value, sizeof(float));
        }
    }

    void set_max_key(char *dest, const ColMeta &col) const {
        if (col.type == TYPE_INT) {
            int value = std::numeric_limits<int>::max();
            memcpy(dest, &value, sizeof(int));
        } else if (col.type == TYPE_FLOAT) {
            float value = std::numeric_limits<float>::max();
            memcpy(dest, &value, sizeof(float));
        } else {
            memset(dest, 0xff, col.len);
        }
    }

    void set_remaining_key(char *key, int start_col, bool use_max) const {
        int offset = 0;
        for (int i = 0; i < index_meta_.col_num; ++i) {
            if (i >= start_col) {
                if (use_max) {
                    set_max_key(key + offset, index_meta_.cols[i]);
                } else {
                    set_min_key(key + offset, index_meta_.cols[i]);
                }
            }
            offset += index_meta_.cols[i].len;
        }
    }

    std::vector<char> value_to_raw(const ColMeta &col, const Value &val) const {
        std::vector<char> raw(col.len);
        if (col.type == TYPE_INT) {
            int value = val.type == TYPE_FLOAT ? static_cast<int>(val.float_val) : val.int_val;
            memcpy(raw.data(), &value, sizeof(int));
        } else if (col.type == TYPE_FLOAT) {
            float value = val.type == TYPE_INT ? static_cast<float>(val.int_val) : val.float_val;
            memcpy(raw.data(), &value, sizeof(float));
        } else {
            memset(raw.data(), 0, col.len);
            if ((int)val.str_val.size() > col.len) {
                throw StringOverflowError();
            }
            memcpy(raw.data(), val.str_val.c_str(), val.str_val.size());
        }
        return raw;
    }

    int compare_index_key(const char *lhs, const char *rhs) const {
        int offset = 0;
        for (auto &col : index_meta_.cols) {
            int cmp = ix_compare(lhs + offset, rhs + offset, col.type, col.len);
            if (cmp != 0) {
                return cmp;
            }
            offset += col.len;
        }
        return 0;
    }

    bool eval_cond(const ColMeta &col, const char *rec_data, const Condition &cond) const {
        const char *lhs = rec_data + col.offset;
        if (col.type != TYPE_STRING && cond.rhs_val.type != TYPE_STRING) {
            double l = (col.type == TYPE_INT)
                ? static_cast<double>(*reinterpret_cast<const int *>(lhs))
                : static_cast<double>(*reinterpret_cast<const float *>(lhs));
            double r = (cond.rhs_val.type == TYPE_INT)
                ? static_cast<double>(cond.rhs_val.int_val)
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
        strip_null(ls);
        std::string rs(cond.rhs_val.raw->data, cond.rhs_val.raw->size);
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

    bool match_record(const RmRecord *rec) const {
        for (const auto &cond : fed_conds_) {
            if (!cond.is_rhs_val || cond.lhs_col.tab_name != tab_name_) continue;
            const ColMeta *col = nullptr;
            for (const auto &c : cols_) {
                if (c.name == cond.lhs_col.col_name) {
                    col = &c;
                    break;
                }
            }
            if (!col || !eval_cond(*col, rec->data, cond)) return false;
        }
        return true;
    }
};
