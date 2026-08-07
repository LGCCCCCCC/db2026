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
#include "recovery/log_manager.h"

#include <algorithm>

class UpdateExecutor : public AbstractExecutor {
   private:
    TabMeta tab_;
    std::vector<Condition> conds_;
    RmFileHandle *fh_;
    std::vector<Rid> rids_;
    std::string tab_name_;
    std::vector<SetClause> set_clauses_;
    SmManager *sm_manager_;

    bool index_key_changed(const IndexMeta &index, const RmRecord *old_rec, const RmRecord *new_rec) const {
        auto old_key = make_index_key(index, old_rec);
        auto new_key = make_index_key(index, new_rec);
        return memcmp(old_key.data(), new_key.data(), index.col_tot_len) != 0;
    }

    bool is_index_column(const std::string &col_name) const {
        for (const auto &index : tab_.indexes) {
            for (const auto &col : index.cols) {
                if (col.name == col_name) {
                    return true;
                }
            }
        }
        return false;
    }

    bool touches_index_key() const {
        for (const auto &set_clause : set_clauses_) {
            if (is_index_column(set_clause.lhs.col_name)) {
                return true;
            }
        }
        return false;
    }

    std::unique_ptr<RmRecord> build_updated_record(const RmRecord *base_rec) {
        auto new_rec = std::make_unique<RmRecord>(*base_rec);
        for (auto &set_clause : set_clauses_) {
            auto col = tab_.get_col(set_clause.lhs.col_name);
            if (set_clause.rhs_is_col) {
                auto src_col = tab_.get_col(set_clause.rhs_col.col_name);
                memset(new_rec->data + col->offset, 0, col->len);
                memcpy(new_rec->data + col->offset, base_rec->data + src_col->offset,
                       std::min(col->len, src_col->len));
                continue;
            }
            if (set_clause.rhs_is_arith) {
                auto src_col = tab_.get_col(set_clause.rhs_col.col_name);
                if (col->type == TYPE_INT) {
                    int result = *reinterpret_cast<int *>(base_rec->data + src_col->offset);
                    for (const auto &term : set_clause.rhs_terms) {
                        result = term.op == '-' ? result - term.value.int_val : result + term.value.int_val;
                    }
                    memcpy(new_rec->data + col->offset, &result, sizeof(int));
                } else if (col->type == TYPE_FLOAT) {
                    float result = *reinterpret_cast<float *>(base_rec->data + src_col->offset);
                    for (const auto &term : set_clause.rhs_terms) {
                        result = term.op == '-' ? result - term.value.float_val : result + term.value.float_val;
                    }
                    memcpy(new_rec->data + col->offset, &result, sizeof(float));
                } else {
                    throw IncompatibleTypeError(coltype2str(col->type), coltype2str(src_col->type));
                }
                continue;
            }

            set_clause.rhs.init_raw(col->len);
            memcpy(new_rec->data + col->offset, set_clause.rhs.raw->data, col->len);
            set_clause.rhs.raw = nullptr;
        }
        return new_rec;
    }

    void write_update_log(const Rid &rid, const RmRecord &old_rec, const RmRecord &new_rec) {
        if (context_ != nullptr && context_->txn_ != nullptr && context_->log_mgr_ != nullptr) {
            UpdateLogRecord log(context_->txn_->get_transaction_id(), const_cast<RmRecord &>(old_rec),
                                const_cast<RmRecord &>(new_rec), rid, tab_name_);
            context_->log_mgr_->add_log_to_buffer(&log);
        }
    }

    std::unique_ptr<RmRecord> run_single_non_index_update() {
        const Rid &rid = rids_.front();
        std::unique_ptr<RmRecord> old_rec;
        if (context_ != nullptr && context_->txn_mgr_ != nullptr) {
            old_rec = context_->txn_mgr_->visible_record(context_->txn_, tab_name_, fh_, rid);
        } else {
            old_rec = fh_->get_record(rid, context_);
        }
        if (old_rec == nullptr || !eval_conds(tab_.cols, conds_, old_rec.get())) {
            return nullptr;
        }

        if (context_ != nullptr && context_->txn_mgr_ != nullptr) {
            context_->txn_mgr_->check_write_conflict(context_->txn_, tab_name_, rid);
            old_rec = context_->txn_mgr_->visible_record(context_->txn_, tab_name_, fh_, rid);
            if (old_rec == nullptr || !eval_conds(tab_.cols, conds_, old_rec.get())) {
                context_->txn_mgr_->release_write_owner(context_->txn_, tab_name_, rid);
                throw TransactionAbortException(
                    context_->txn_->get_transaction_id(), AbortReason::DEADLOCK_PREVENTION);
            }
        }

        auto new_rec = build_updated_record(old_rec.get());
        if (context_ != nullptr && context_->txn_ != nullptr && context_->txn_mgr_ != nullptr) {
            context_->txn_mgr_->register_update(context_->txn_, tab_name_, rid, *old_rec, *new_rec);
            context_->txn_->append_write_record(WType::UPDATE_TUPLE, tab_name_, rid, *old_rec, *new_rec);
        }
        write_update_log(rid, *old_rec, *new_rec);
        fh_->update_record(rid, new_rec->data, context_);
        return nullptr;
    }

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
    std::unique_ptr<RmRecord> Next() override {
    const bool index_key_touched = touches_index_key();
    if (!index_key_touched && rids_.size() == 1) {
        return run_single_non_index_update();
    }

    std::vector<std::pair<Rid, std::unique_ptr<RmRecord>>> old_records;
    std::vector<std::pair<Rid, std::unique_ptr<RmRecord>>> new_records;

    old_records.reserve(rids_.size());
    new_records.reserve(rids_.size());

    // 第一阶段：基于当前事务快照找出真正要更新的记录，并提前做写写冲突检测
    for (const auto &rid : rids_) {
        std::unique_ptr<RmRecord> old_rec;

        if (context_ != nullptr && context_->txn_mgr_ != nullptr) {
            old_rec = context_->txn_mgr_->visible_record(context_->txn_, tab_name_, fh_, rid);
        } else {
            old_rec = fh_->get_record(rid, context_);
        }

        if (old_rec == nullptr) {
            continue;
        }

        if (!eval_conds(tab_.cols, conds_, old_rec.get())) {
            continue;
        }

        if (context_ != nullptr && context_->txn_mgr_ != nullptr) {
            context_->txn_mgr_->check_write_conflict(context_->txn_, tab_name_, rid);
            old_rec = context_->txn_mgr_->visible_record(context_->txn_, tab_name_, fh_, rid);
            if (old_rec == nullptr || !eval_conds(tab_.cols, conds_, old_rec.get())) {
                context_->txn_mgr_->release_write_owner(context_->txn_, tab_name_, rid);
                throw TransactionAbortException(
                    context_->txn_->get_transaction_id(), AbortReason::DEADLOCK_PREVENTION);
            }
        }

        auto new_rec = build_updated_record(old_rec.get());

        old_records.emplace_back(rid, std::move(old_rec));
        new_records.emplace_back(rid, std::move(new_rec));
    }

    // 第二阶段：唯一索引检查
    std::vector<Rid> updating_rids;
    updating_rids.reserve(old_records.size());
    for (auto &entry : old_records) {
        updating_rids.push_back(entry.first);
    }

    std::vector<std::unique_lock<std::mutex>> unique_key_guards;
    if (index_key_touched) {
        std::vector<TransactionManager::UniqueIndexKey> locked_index_keys;
        locked_index_keys.reserve(tab_.indexes.size() * old_records.size() * 2);
        for (size_t index_no = 0; index_no < tab_.indexes.size(); ++index_no) {
            const auto &index = tab_.indexes[index_no];
            for (size_t row_no = 0; row_no < old_records.size(); ++row_no) {
                if (!index_key_changed(index, old_records[row_no].second.get(),
                                       new_records[row_no].second.get())) {
                    continue;
                }
                locked_index_keys.emplace_back(
                    index_no, make_index_key(index, old_records[row_no].second.get()));
                locked_index_keys.emplace_back(
                    index_no, make_index_key(index, new_records[row_no].second.get()));
            }
        }
        if (context_ != nullptr && context_->txn_ != nullptr && context_->txn_mgr_ != nullptr) {
            unique_key_guards = context_->txn_mgr_->lock_unique_keys(tab_name_, locked_index_keys);
        }

        for (size_t index_no = 0; index_no < tab_.indexes.size(); ++index_no) {
            auto &index = tab_.indexes[index_no];
            auto ih = sm_manager_->ihs_.at(
                sm_manager_->get_ix_manager()->get_index_name(tab_name_, index.cols)
            ).get();

            std::vector<std::vector<char>> keys;
            keys.reserve(new_records.size());

            for (size_t i = 0; i < new_records.size(); ++i) {
                auto &entry = new_records[i];
                keys.push_back(make_index_key(index, entry.second.get()));
                if (!index_key_changed(index, old_records[i].second.get(), entry.second.get())) {
                    continue;
                }

                if (context_ != nullptr && context_->txn_mgr_ != nullptr) {
                    context_->txn_mgr_->check_unique_conflict(
                        context_->txn_, tab_name_, fh_, ih, index, keys.back().data(), updating_rids
                    );
                } else {
                    check_unique_key_available(
                        ih, keys.back().data(), updating_rids,
                        context_ == nullptr ? nullptr : context_->txn_
                    );
                }
            }

            for (size_t i = 0; i < keys.size(); ++i) {
                for (size_t j = i + 1; j < keys.size(); ++j) {
                    if (memcmp(keys[i].data(), keys[j].data(), index.col_tot_len) == 0 &&
                        !rid_equal(new_records[i].first, new_records[j].first)) {
                        throw UniqueConstraintError();
                    }
                }
            }
        }
    }

    // 第三阶段：真正执行更新
    for (size_t i = 0; i < new_records.size(); ++i) {
        const Rid &rid = new_records[i].first;
        auto &old_rec = old_records[i].second;
        auto &new_rec = new_records[i].second;

        // 先登记 MVCC / SSI。这里如果 abort，还没有改索引和物理记录。
        if (context_ != nullptr && context_->txn_ != nullptr && context_->txn_mgr_ != nullptr) {
            context_->txn_mgr_->register_update(context_->txn_, tab_name_, rid, *old_rec, *new_rec);
            context_->txn_->append_write_record(WType::UPDATE_TUPLE, tab_name_, rid, *old_rec, *new_rec);
        }

        // WAL：日志必须在物理修改前写
        write_update_log(rid, *old_rec, *new_rec);

        struct ChangedIndex {
            IxIndexHandle *handle;
            std::vector<char> old_key;
            std::vector<char> new_key;
        };
        std::vector<ChangedIndex> changed_indexes;

        // 先增加新键。这样从旧值切换到新值时，索引中始终至少有一个
        // 能定位到该 RID 的键；若后续步骤失败，WriteRecord 保存的新旧
        // 记录可精确删除新键并恢复旧键。
        if (index_key_touched) {
            for (auto &index : tab_.indexes) {
                auto ih = sm_manager_->ihs_.at(
                    sm_manager_->get_ix_manager()->get_index_name(tab_name_, index.cols)
                ).get();

                auto old_key = make_index_key(index, old_rec.get());
                auto new_key = make_index_key(index, new_rec.get());
                if (memcmp(old_key.data(), new_key.data(), index.col_tot_len) == 0) {
                    continue;
                }

                ih->insert_entry(new_key.data(), rid, context_ == nullptr ? nullptr : context_->txn_);
                changed_indexes.push_back({ih, std::move(old_key), std::move(new_key)});
            }
        }

        // 新键已经存在后再发布堆记录，最后删除旧键。并发索引扫描即使
        // 落在切换窗口，也会由谓词复核过滤另一侧的临时键。
        fh_->update_record(rid, new_rec->data, context_);
        for (auto &entry : changed_indexes) {
            entry.handle->delete_entry(
                entry.old_key.data(), rid, context_ == nullptr ? nullptr : context_->txn_);
        }
    }

    return nullptr;
}
    Rid &rid() override { return _abstract_rid; }
};
