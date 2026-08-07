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

class DeleteExecutor : public AbstractExecutor {
   private:
    TabMeta tab_;                   // 表的元数据
    std::vector<Condition> conds_;  // delete的条件
    RmFileHandle *fh_;              // 表的数据文件句柄
    std::vector<Rid> rids_;         // 需要删除的记录的位置
    std::string tab_name_;          // 表名称
    SmManager *sm_manager_;

   public:
    DeleteExecutor(SmManager *sm_manager, const std::string &tab_name, std::vector<Condition> conds,
                   std::vector<Rid> rids, Context *context) {
        sm_manager_ = sm_manager;
        tab_name_ = tab_name;
        tab_ = sm_manager_->db_.get_table(tab_name);
        fh_ = sm_manager_->fhs_.at(tab_name).get();
        conds_ = conds;
        rids_ = rids;
        context_ = context;
    }

    std::unique_ptr<RmRecord> Next() override {
    for (const auto &rid : rids_) {
        std::unique_ptr<RmRecord> rec;

        if (context_ != nullptr && context_->txn_mgr_ != nullptr) {
            rec = context_->txn_mgr_->visible_record(context_->txn_, tab_name_, fh_, rid);
        } else {
            rec = fh_->get_record(rid, context_);
        }

        if (rec == nullptr) {
            continue;
        }

        if (!eval_conds(tab_.cols, conds_, rec.get())) {
            continue;
        }

        if (context_ != nullptr && context_->txn_mgr_ != nullptr) {
            context_->txn_mgr_->check_write_conflict(context_->txn_, tab_name_, rid);
            rec = context_->txn_mgr_->visible_record(context_->txn_, tab_name_, fh_, rid);
            if (rec == nullptr || !eval_conds(tab_.cols, conds_, rec.get())) {
                context_->txn_mgr_->release_write_owner(context_->txn_, tab_name_, rid);
                throw TransactionAbortException(
                    context_->txn_->get_transaction_id(), AbortReason::DEADLOCK_PREVENTION);
            }
        }

        std::vector<std::unique_lock<std::mutex>> unique_key_guards;
        if (context_ != nullptr && context_->txn_ != nullptr && context_->txn_mgr_ != nullptr) {
            std::vector<TransactionManager::UniqueIndexKey> locked_index_keys;
            locked_index_keys.reserve(tab_.indexes.size());
            for (size_t index_no = 0; index_no < tab_.indexes.size(); ++index_no) {
                locked_index_keys.emplace_back(
                    index_no, make_index_key(tab_.indexes[index_no], rec.get()));
            }
            unique_key_guards = context_->txn_mgr_->lock_unique_keys(tab_name_, locked_index_keys);
        }

        // 先登记 MVCC / SSI。这里如果 abort，还没有删索引和物理记录。
        if (context_ != nullptr && context_->txn_ != nullptr && context_->txn_mgr_ != nullptr) {
            context_->txn_mgr_->register_delete(context_->txn_, tab_name_, rid, *rec);
            context_->txn_->append_write_record(WType::DELETE_TUPLE, tab_name_, rid, *rec);
        }

        // WAL：日志必须在物理删除前写
        if (context_ != nullptr && context_->txn_ != nullptr && context_->log_mgr_ != nullptr) {
            DeleteLogRecord log(context_->txn_->get_transaction_id(), *rec, rid, tab_name_);
            context_->log_mgr_->add_log_to_buffer(&log);
        }

        // 再删除索引
        for (auto &index : tab_.indexes) {
            auto ih = sm_manager_->ihs_.at(
                sm_manager_->get_ix_manager()->get_index_name(tab_name_, index.cols)
            ).get();

            auto key = make_index_key(index, rec.get());
            ih->delete_entry(key.data(), rid, context_ == nullptr ? nullptr : context_->txn_);
        }

        // 最后删除物理记录
        fh_->delete_record(rid, context_);
    }

    return nullptr;
}
    Rid &rid() override { return _abstract_rid; }
};
