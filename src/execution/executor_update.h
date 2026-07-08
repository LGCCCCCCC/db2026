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

class UpdateExecutor : public AbstractExecutor {
   private:
    TabMeta tab_;
    std::vector<Condition> conds_;
    RmFileHandle *fh_;
    std::vector<Rid> rids_;
    std::vector<TxnRecord> records_;
    std::string tab_name_;
    std::vector<SetClause> set_clauses_;
    SmManager *sm_manager_;

   public:
    UpdateExecutor(SmManager *sm_manager, const std::string &tab_name, std::vector<SetClause> set_clauses,
                   std::vector<Condition> conds, std::vector<Rid> rids, Context *context) {
        sm_manager_ = sm_manager;
        tab_name_ = tab_name;
        set_clauses_ = set_clauses;
        tab_ = sm_manager_->db_.get_table(tab_name);
        fh_ = sm_manager_->fhs_.at(tab_name).get();
        conds_ = conds;
        rids_ = rids;
        context_ = context;
    }

    UpdateExecutor(SmManager *sm_manager, const std::string &tab_name, std::vector<SetClause> set_clauses,
                   std::vector<Condition> conds, std::vector<Rid> rids, std::vector<TxnRecord> records,
                   Context *context) {
        sm_manager_ = sm_manager;
        tab_name_ = tab_name;
        set_clauses_ = set_clauses;
        tab_ = sm_manager_->db_.get_table(tab_name);
        fh_ = sm_manager_->fhs_.at(tab_name).get();
        conds_ = conds;
        rids_ = rids;
        records_ = std::move(records);
        context_ = context;
    }
    std::unique_ptr<RmRecord> Next() override {
        if(rids_.empty())
            return nullptr; 

        for(size_t rid_idx = 0; rid_idx < rids_.size(); ++rid_idx)
        {
            auto &rid = rids_[rid_idx];
            TransactionManager::check_write_conflict(context_ == nullptr ? nullptr : context_->txn_, tab_name_, rid);
            std::unique_ptr<RmRecord> rec;
            if (rid_idx < records_.size() && records_[rid_idx].record != nullptr) {
                rec = std::make_unique<RmRecord>(*records_[rid_idx].record);
            } else {
                rec = fh_->get_record(rid, context_);
            }
            auto old_rec = *rec;

            // 处理clause
            for(const auto &clause : set_clauses_)
            {
                auto col = tab_.get_col(clause.lhs.col_name);
                auto val = clause.rhs;
                if (clause.is_rhs_expr)
                {
                    auto rhs_col = tab_.get_col(clause.rhs_col.col_name);
                    if (rhs_col->type == TYPE_STRING || val.type == TYPE_STRING)
                        throw IncompatibleTypeError(coltype2str(rhs_col->type), coltype2str(val.type));
                    bool use_float = rhs_col->type == TYPE_FLOAT || val.type == TYPE_FLOAT;
                    double lhs_val = rhs_col->type == TYPE_INT
                                     ? static_cast<double>(*(int *)(rec->data + rhs_col->offset))
                                     : static_cast<double>(*(float *)(rec->data + rhs_col->offset));
                    double rhs_val = val.type == TYPE_INT
                                     ? static_cast<double>(val.int_val)
                                     : static_cast<double>(val.float_val);
                    double new_val = clause.rhs_add ? lhs_val + rhs_val : lhs_val - rhs_val;
                    if (use_float)
                        val.set_float(static_cast<float>(new_val));
                    else
                        val.set_int(static_cast<int>(new_val));
                }

                if (col->type!=val.type)
                {
                    if (col->type == TYPE_INT && val.type == TYPE_FLOAT)
                    {
                        val.int_val = static_cast<int>(val.float_val);
                        if (val.float_val != val.int_val) // 检查是否有精度损失
                            throw IncompatibleTypeError(coltype2str(col->type), coltype2str(val.type));
                    }
                    else if(col->type == TYPE_FLOAT && val.type == TYPE_INT)
                        val.float_val = static_cast<float>(val.int_val);
                    else
                        throw IncompatibleTypeError(coltype2str(col->type), coltype2str(val.type));
                }

                // 更新记录
                if(col->type == TYPE_INT)
                    *(int *)(rec->data + col->offset) = val.int_val;
                else if(col->type == TYPE_FLOAT)
                    *(float *)(rec->data + col->offset) = val.float_val;
                else if(col->type == TYPE_STRING) {
                    if ((int)val.str_val.size() > col->len)
                        throw StringOverflowError();
                    memset(rec->data + col->offset, 0, col->len);
                    memcpy(rec->data + col->offset, val.str_val.c_str(), val.str_val.size());
                }
                else
                    throw IncompatibleTypeError(coltype2str(col->type), coltype2str(val.type));
            }

            std::vector<std::vector<char>> old_keys;
            std::vector<std::vector<char>> new_keys;
            std::vector<bool> key_changed;
            bool has_key_changed = false;
            old_keys.reserve(tab_.indexes.size());
            new_keys.reserve(tab_.indexes.size());
            key_changed.reserve(tab_.indexes.size());
            for (auto &index : tab_.indexes) {
                std::vector<char> old_key(index.col_tot_len);
                std::vector<char> new_key(index.col_tot_len);
                int offset = 0;
                for (auto &col : index.cols) {
                    memcpy(old_key.data() + offset, old_rec.data + col.offset, col.len);
                    memcpy(new_key.data() + offset, rec->data + col.offset, col.len);
                    offset += col.len;
                }
                bool changed = memcmp(old_key.data(), new_key.data(), index.col_tot_len) != 0;
                has_key_changed = has_key_changed || changed;
                old_keys.push_back(std::move(old_key));
                new_keys.push_back(std::move(new_key));
                key_changed.push_back(changed);
            }

            if (has_key_changed) {
                TransactionManager::check_insert_conflict(context_ == nullptr ? nullptr : context_->txn_,
                                                          tab_name_, *rec, tab_);
            }
            for (size_t i = 0; i < tab_.indexes.size(); ++i) {
                if (!key_changed[i]) {
                    continue;
                }
                auto &index = tab_.indexes[i];
                auto ih = sm_manager_->ihs_.at(sm_manager_->get_ix_manager()->get_index_name(tab_name_, index.cols)).get();
                std::vector<Rid> result;
                if (ih->get_value(new_keys[i].data(), &result, context_->txn_)) {
                    for (auto &found_rid : result) {
                        if (found_rid != rid) {
                            throw IndexEntryExistsError();
                        }
                    }
                }
            }

            TransactionManager::check_serializable_write(context_ == nullptr ? nullptr : context_->txn_,
                                                         tab_name_, rid, &old_rec, rec.get(), tab_.cols);
            if (context_ != nullptr && context_->txn_ != nullptr && context_->log_mgr_ != nullptr) {
                UpdateLogRecord log(context_->txn_->get_transaction_id(), context_->txn_->get_prev_lsn(),
                                    old_rec, *rec, rid, tab_name_);
                context_->log_mgr_->add_log_to_buffer(&log);
                context_->txn_->set_prev_lsn(log.lsn_);
            }

            for (size_t i = 0; i < tab_.indexes.size(); ++i) {
                if (!key_changed[i]) {
                    continue;
                }
                auto &index = tab_.indexes[i];
                auto ih = sm_manager_->ihs_.at(sm_manager_->get_ix_manager()->get_index_name(tab_name_, index.cols)).get();
                ih->delete_entry(old_keys[i].data(), context_->txn_);
                if (ih->insert_entry(new_keys[i].data(), rid, context_->txn_) == IX_NO_PAGE) {
                    ih->insert_entry(old_keys[i].data(), rid, context_->txn_);
                    for (size_t j = 0; j < i; ++j) {
                        if (!key_changed[j]) {
                            continue;
                        }
                        auto &rollback_index = tab_.indexes[j];
                        auto rollback_ih = sm_manager_->ihs_.at(
                            sm_manager_->get_ix_manager()->get_index_name(tab_name_, rollback_index.cols)).get();
                        rollback_ih->delete_entry(new_keys[j].data(), context_->txn_);
                        rollback_ih->insert_entry(old_keys[j].data(), rid, context_->txn_);
                    }
                    throw IndexEntryExistsError();
                }
            }

            // 更新记录文件
            fh_->update_record(rid, rec->data, context_);
            if (context_ != nullptr && context_->txn_ != nullptr) {
                context_->txn_->append_write_record(new WriteRecord(WType::UPDATE_TUPLE, tab_name_, rid, old_rec));
                if (TransactionManager::should_track_write(context_->txn_, tab_name_)) {
                    TransactionManager::record_write(context_->txn_, tab_name_, rid, *rec, false, &old_rec);
                }
            }
        }
        return nullptr;
    }

    Rid &rid() override { return _abstract_rid; }
};
