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

class InsertExecutor : public AbstractExecutor {
   private:
    TabMeta tab_;                   // 表的元数据
    std::vector<Value> values_;     // 需要插入的数据
    RmFileHandle *fh_;              // 表的数据文件句柄
    std::string tab_name_;          // 表名称
    Rid rid_;                       // 插入的位置，由于系统默认插入时不指定位置，因此当前rid_在插入后才赋值
    SmManager *sm_manager_;

   public:
    InsertExecutor(SmManager *sm_manager, const std::string &tab_name, std::vector<Value> values, Context *context) {
        sm_manager_ = sm_manager;
        tab_ = sm_manager_->db_.get_table(tab_name);
        values_ = values;
        tab_name_ = tab_name;
        if (values.size() != tab_.cols.size()) {
            throw InvalidValueCountError();
        }
        fh_ = sm_manager_->fhs_.at(tab_name).get();
        context_ = context;
    };

    std::unique_ptr<RmRecord> Next() override {
    // Make record buffer
    RmRecord rec(fh_->get_file_hdr().record_size);

    for (size_t i = 0; i < values_.size(); i++) {
        auto &col = tab_.cols[i];
        auto &val = values_[i];

        if (col.type == TYPE_FLOAT && val.type == TYPE_INT) {
            val.set_float(static_cast<float>(val.int_val));
        }

        if (col.type != val.type) {
            throw IncompatibleTypeError(coltype2str(col.type), coltype2str(val.type));
        }

        val.init_raw(col.len);
        memcpy(rec.data + col.offset, val.raw->data, col.len);
    }

    if (context_ != nullptr && context_->txn_ != nullptr && context_->txn_mgr_ != nullptr) {
        context_->txn_mgr_->wait_range_readers_for_insert(context_->txn_, tab_name_, rec);
    }

    std::vector<IxIndexHandle *> index_handles;
    std::vector<std::vector<char>> index_keys;
    std::vector<TransactionManager::UniqueIndexKey> locked_index_keys;
    index_handles.reserve(tab_.indexes.size());
    index_keys.reserve(tab_.indexes.size());
    locked_index_keys.reserve(tab_.indexes.size());
    for (size_t index_no = 0; index_no < tab_.indexes.size(); ++index_no) {
        const auto &index = tab_.indexes[index_no];
        index_handles.push_back(sm_manager_->ihs_.at(
            sm_manager_->get_ix_manager()->get_index_name(tab_name_, index.cols)).get());
        index_keys.push_back(make_index_key(index, &rec));
        locked_index_keys.emplace_back(index_no, index_keys.back());
    }

    std::vector<std::unique_lock<std::mutex>> unique_key_guards;
    if (context_ != nullptr && context_->txn_ != nullptr && context_->txn_mgr_ != nullptr) {
        unique_key_guards = context_->txn_mgr_->lock_unique_keys(tab_name_, locked_index_keys);
    }

    for (size_t i = 0; i < index_handles.size(); ++i) {
        if (context_ != nullptr && context_->txn_mgr_ != nullptr) {
            context_->txn_mgr_->check_unique_conflict(
                context_->txn_, tab_name_, fh_, index_handles[i], tab_.indexes[i],
                index_keys[i].data(), {});
        } else {
            check_unique_key_available(
                index_handles[i], index_keys[i].data(), {}, context_ == nullptr ? nullptr : context_->txn_);
        }
    }

    if (context_ != nullptr && context_->txn_ != nullptr && context_->txn_mgr_ != nullptr) {
        rid_ = context_->txn_mgr_->insert_record_with_mvcc(
            context_->txn_, tab_name_, fh_, rec, context_->log_mgr_);
    } else {
        rid_ = fh_->insert_record(rec.data, context_);
        if (context_ != nullptr && context_->txn_ != nullptr) {
            context_->txn_->append_write_record(WType::INSERT_TUPLE, tab_name_, rid_, rec);
        }
        if (context_ != nullptr && context_->txn_ != nullptr && context_->log_mgr_ != nullptr) {
            InsertLogRecord log(context_->txn_->get_transaction_id(), rec, rid_, tab_name_);
            context_->log_mgr_->add_log_to_buffer(&log);
        }
    }

    for (size_t i = 0; i < index_handles.size(); ++i) {
        try {
            index_handles[i]->insert_entry(
                index_keys[i].data(), rid_, context_ == nullptr ? nullptr : context_->txn_);
        } catch (UniqueConstraintError &) {
            if (context_ != nullptr && context_->txn_ != nullptr && context_->txn_mgr_ != nullptr) {
                throw TransactionAbortException(
                    context_->txn_->get_transaction_id(), AbortReason::DEADLOCK_PREVENTION);
            }
            throw;
        }
    }

    return nullptr;
}
    Rid &rid() override { return rid_; }
};
