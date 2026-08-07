/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#include "transaction_manager.h"
#include "execution/execution_defs.h"
#include "record/rm_file_handle.h"
#include "record/rm_scan.h"
#include "system/sm_manager.h"

#include <algorithm>
#include <charconv>
#include <exception>
#include <iostream>
#include <limits>
#include <thread>

std::unordered_map<txn_id_t, Transaction *> TransactionManager::txn_map = {};

namespace {

static constexpr timestamp_t kSnapshotGcInterval = 512;
static constexpr size_t kRuntimeForceGcSize = 4096;
static constexpr size_t kVersionGcBatchSize = 512;

void append_int_key_part(std::string *out, int value) {
    unsigned int v;
    if (value < 0) {
        out->push_back('-');
        v = static_cast<unsigned int>(-(value + 1)) + 1U;
    } else {
        v = static_cast<unsigned int>(value);
    }

    char digits[16];
    int len = 0;
    do {
        digits[len++] = static_cast<char>('0' + (v % 10U));
        v /= 10U;
    } while (v != 0U);

    while (len > 0) {
        out->push_back(digits[--len]);
    }
}

void append_rid_key(std::string *out, const Rid &rid) {
    append_int_key_part(out, rid.page_no);
    out->push_back(':');
    append_int_key_part(out, rid.slot_no);
}

std::uint64_t compact_rid(const Rid &rid) {
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(rid.page_no)) << 32U) |
           static_cast<std::uint32_t>(rid.slot_no);
}

bool parse_version_rid(const std::string &tab_name, const std::string &key, Rid *rid) {
    const size_t prefix_size = tab_name.size() + 1;
    if (key.size() <= prefix_size || key.compare(0, tab_name.size(), tab_name) != 0 ||
        key[tab_name.size()] != '#') {
        return false;
    }
    const char *first = key.data() + static_cast<std::ptrdiff_t>(prefix_size);
    const char *last = key.data() + static_cast<std::ptrdiff_t>(key.size());
    const char *separator = std::find(first, last, ':');
    if (separator == last) {
        return false;
    }
    int page_no = 0;
    int slot_no = 0;
    auto page_result = std::from_chars(first, separator, page_no);
    auto slot_result = std::from_chars(separator + 1, last, slot_no);
    if (page_result.ec != std::errc() || page_result.ptr != separator ||
        slot_result.ec != std::errc() || slot_result.ptr != last) {
        return false;
    }
    *rid = {page_no, slot_no};
    return true;
}

IxIndexHandle *get_index_handle(SmManager *sm_manager, const std::string &tab_name, const IndexMeta &index) {
    auto ix_name = sm_manager->get_ix_manager()->get_index_name(tab_name, index.cols);
    auto ih = sm_manager->ihs_.find(ix_name);
    if (ih == sm_manager->ihs_.end()) {
        return nullptr;
    }
    return ih->second.get();
}

void delete_index_entries(SmManager *sm_manager, const TabMeta &tab, const Rid &rid, const RmRecord *rec) {
    for (const auto &index : tab.indexes) {
        auto ih = get_index_handle(sm_manager, tab.name, index);
        if (ih == nullptr) {
            continue;
        }
        auto key = make_index_key(index, rec);
        ih->delete_entry(key.data(), rid, nullptr);
    }
}

void ensure_index_entries(SmManager *sm_manager, const TabMeta &tab, const Rid &rid, const RmRecord *rec) {
    for (const auto &index : tab.indexes) {
        auto ih = get_index_handle(sm_manager, tab.name, index);
        if (ih == nullptr) {
            continue;
        }
        auto key = make_index_key(index, rec);
        Rid existing;
        if (ih->get_unique_value(key.data(), &existing, nullptr)) {
            if (rid_equal(existing, rid)) {
                continue;
            }
            throw UniqueConstraintError();
        }
        ih->insert_entry(key.data(), rid, nullptr);
    }
}

std::vector<TransactionManager::UniqueIndexKey> collect_index_keys(const TabMeta &tab, const RmRecord &rec) {
    std::vector<TransactionManager::UniqueIndexKey> keys;
    keys.reserve(tab.indexes.size());
    for (size_t index_no = 0; index_no < tab.indexes.size(); ++index_no) {
        keys.emplace_back(index_no, make_index_key(tab.indexes[index_no], &rec));
    }
    return keys;
}

}  // namespace

/**
 * @description: 事务的开始方法
 * @return {Transaction*} 开始事务的指针
 * @param {Transaction*} txn 事务指针，空指针代表需要创建新事务，否则开始已有事务
 * @param {LogManager*} log_manager 日志管理器指针
 */
Transaction * TransactionManager::begin(Transaction* txn, LogManager* log_manager) {
    return begin(txn, log_manager, IsolationLevel::SNAPSHOT_ISOLATION);
}

Transaction * TransactionManager::begin(Transaction* txn, LogManager* log_manager, IsolationLevel isolation_level) {
    if (txn == nullptr) {
        std::unique_lock<std::mutex> gate(checkpoint_gate_latch_);
        checkpoint_gate_cv_.wait(gate, [this] { return !checkpoint_requested_; });
        txn = new Transaction(next_txn_id_++);
        checkpoint_active_txns_.insert(txn->get_transaction_id());
    }

    txn->set_state(TransactionState::GROWING);
    txn->set_isolation_level(isolation_level);

    // 不写 BeginLogRecord。
    // 原因：框架中每条 SQL 都会先 SetTransaction，
    // 如果每条 SELECT/SHOW 都写 begin 日志，大数据测试日志会暴涨。

    {
        std::lock_guard<std::mutex> mvcc_lock(mvcc_latch_);
        const timestamp_t start_ts = last_commit_ts_.load(std::memory_order_acquire);
        txn->set_start_ts(start_ts);
        runtime_[txn->get_transaction_id()] = {
            isolation_level,
            TransactionState::GROWING,
            start_ts,
            INVALID_TS,
            {},
            {},
            {},
            {}
        };
    }

    {
        std::lock_guard<std::mutex> map_lock(latch_);
        txn_map[txn->get_transaction_id()] = txn;
    }

    return txn;
}

void TransactionManager::destroy_transaction(Transaction *txn) {
    if (txn == nullptr) {
        return;
    }

    bool owned = false;
    {
        std::lock_guard<std::mutex> lock(latch_);
        auto it = txn_map.find(txn->get_transaction_id());
        if (it != txn_map.end() && it->second == txn) {
            txn_map.erase(it);
            owned = true;
        }
    }
    if (owned) {
        leave_checkpoint_gate(txn->get_transaction_id());
        delete txn;
    }
}

void TransactionManager::begin_quiescent_checkpoint() {
    std::unique_lock<std::mutex> gate(checkpoint_gate_latch_);
    checkpoint_gate_cv_.wait(gate, [this] { return !checkpoint_requested_; });
    checkpoint_requested_ = true;
    checkpoint_gate_cv_.wait(gate, [this] { return checkpoint_active_txns_.empty(); });
}

void TransactionManager::end_quiescent_checkpoint() {
    {
        std::lock_guard<std::mutex> gate(checkpoint_gate_latch_);
        checkpoint_requested_ = false;
    }
    checkpoint_gate_cv_.notify_all();
}

void TransactionManager::leave_checkpoint_gate(txn_id_t tid) {
    bool became_quiescent = false;
    {
        std::lock_guard<std::mutex> gate(checkpoint_gate_latch_);
        auto active = checkpoint_active_txns_.find(tid);
        if (active != checkpoint_active_txns_.end()) {
            checkpoint_active_txns_.erase(active);
            became_quiescent = checkpoint_active_txns_.empty();
        }
    }
    if (became_quiescent) {
        checkpoint_gate_cv_.notify_all();
    }
}

std::vector<std::unique_lock<std::mutex>> TransactionManager::lock_unique_keys(
    const std::string &tab_name, const std::vector<UniqueIndexKey> &index_keys) {
    std::vector<size_t> stripes;
    stripes.reserve(index_keys.size());
    for (const auto &[index_no, key] : index_keys) {
        size_t hash = 1469598103934665603ULL;
        auto mix = [&hash](unsigned char byte) {
            hash ^= byte;
            hash *= 1099511628211ULL;
        };
        for (unsigned char byte : tab_name) {
            mix(byte);
        }
        for (size_t shift = 0; shift < sizeof(index_no); ++shift) {
            mix(static_cast<unsigned char>(index_no >> (shift * 8U)));
        }
        for (unsigned char byte : key) {
            mix(byte);
        }
        stripes.push_back(hash % kUniqueKeyStripeCount);
    }

    std::sort(stripes.begin(), stripes.end());
    stripes.erase(std::unique(stripes.begin(), stripes.end()), stripes.end());

    std::vector<std::unique_lock<std::mutex>> guards;
    guards.reserve(stripes.size());
    for (size_t stripe : stripes) {
        guards.emplace_back(unique_key_latches_[stripe]);
    }
    return guards;
}

/**
 * @description: 事务的提交方法
 * @param {Transaction*} txn 需要提交的事务
 * @param {LogManager*} log_manager 日志管理器指针
 */
void TransactionManager::commit(Transaction* txn, LogManager* log_manager) {
    if (txn == nullptr) {
        return;
    }

    if (txn->get_state() == TransactionState::ABORTED ||
        txn->get_state() == TransactionState::COMMITTED) {
        return;
    }
    txn_id_t tid = txn->get_transaction_id();
    // 必须在 clear write_set 之前判断是否有写操作
    bool has_writes = txn->get_write_set() != nullptr && !txn->get_write_set()->empty();
    const bool is_snapshot = txn->get_isolation_level() == IsolationLevel::SNAPSHOT_ISOLATION;

    // if (is_serializable(txn)) {
    //     std::lock_guard<std::mutex> mvcc_lock(mvcc_latch_);
    //     check_dangerous_locked(txn->get_transaction_id());
    // }

    timestamp_t commit_ts = INVALID_TS;

    // A transaction must not become visible before its COMMIT record is
    // durable. Keep the runtime and write owners in GROWING state while the
    // group-commit flush runs; concurrent commits can still share the same
    // LogManager flush. Recovery may safely redo a durable transaction if the
    // process stops between this flush and the in-memory publication below.
    if (log_manager != nullptr && has_writes) {
        CommitLogRecord log(txn->get_transaction_id());
        log_manager->add_log_to_buffer(&log);
        log_manager->flush_log_to_disk();
    }

    {
    std::lock_guard<std::mutex> mvcc_lock(mvcc_latch_);

    commit_ts = ++last_commit_ts_;
    txn->set_commit_ts(commit_ts);

    auto rt = runtime_.find(tid);
    if (rt != runtime_.end()) {
        rt->second.state = TransactionState::COMMITTED;
        rt->second.commit_ts = commit_ts;
    }

    auto write_set = txn->get_write_set();
    if (write_set != nullptr) {
        for (auto *write_record : *write_set) {
            if (write_record == nullptr) {
                continue;
            }

            const std::string &tab_name = write_record->GetTableName();
            const Rid &rid = write_record->GetRid();

            auto vit = versions_.find(version_key(tab_name, rid));
            if (vit == versions_.end()) {
                continue;
            }

            for (auto &version : vit->second) {
                if (version.creator == tid && !version.begin_committed) {
                    version.begin_committed = true;
                    version.begin_ts = commit_ts;
                }

                if (version.deleter == tid && !version.end_committed) {
                    version.end_committed = true;
                    version.end_ts = commit_ts;
                }
            }
        }
        for (auto *write_record : *write_set) {
            if (write_record == nullptr) {
                continue;
            }
            auto owner = write_owner_.find(version_key(write_record->GetTableName(), write_record->GetRid()));
            if (owner != write_owner_.end() && owner->second == tid) {
                write_owner_.erase(owner);
            }
        }
    }

    release_write_owners_locked(tid);
    release_read_owners_locked(tid);
    release_read_range_owners_locked(tid);

    timestamp_t min_active_start_ts = std::numeric_limits<timestamp_t>::max();
    bool has_active = false;
    for (const auto &entry : runtime_) {
        if (entry.first != tid && entry.second.state == TransactionState::GROWING) {
            has_active = true;
            min_active_start_ts = std::min(min_active_start_ts, entry.second.start_ts);
        }
    }

    if (write_set != nullptr) {
        for (auto *write_record : *write_set) {
            if (write_record != nullptr) {
                enqueue_version_gc_locked(write_record->GetTableName(), write_record->GetRid());
            }
        }
    }
    process_version_gc_locked(has_active ? min_active_start_ts : commit_ts, kVersionGcBatchSize);

    const bool run_gc = !is_snapshot ||
                        (commit_ts % kSnapshotGcInterval == 0) ||
                        runtime_.size() > kRuntimeForceGcSize;
    if (run_gc) {
        // 清理已经结束且不再被活跃事务需要的 runtime_，避免 runtime_ 越来越大。
        for (auto it = runtime_.begin(); it != runtime_.end();) {
            bool can_remove = false;

            if (it->second.state == TransactionState::ABORTED) {
                can_remove = true;
            } else if (it->second.state == TransactionState::COMMITTED) {
                if (!has_active || it->second.commit_ts <= min_active_start_ts) {
                    can_remove = true;
                }
            }

            if (can_remove) {
                it = runtime_.erase(it);
            } else {
                ++it;
            }
        }
    } else {
        auto current = runtime_.find(tid);
        if (current != runtime_.end()) {
            runtime_.erase(current);
        }
    }
}

    auto lock_set = txn->get_lock_set();
    for (auto it = lock_set->begin(); it != lock_set->end();) {
        LockDataId lock_data_id = *it++;
        lock_manager_->unlock(txn, lock_data_id);
    }
    lock_set->clear();

    txn->clear_write_records();
    txn->set_state(TransactionState::COMMITTED);
    leave_checkpoint_gate(tid);
//     {
//     std::unique_lock<std::mutex> lock(latch_);
//     txn_map.erase(tid);
// }
}

/**
 * @description: 事务的终止（回滚）方法
 * @param {Transaction *} txn 需要回滚的事务
 * @param {LogManager} *log_manager 日志管理器指针
 */
void TransactionManager::abort(Transaction *txn, LogManager *log_manager) {
    if (txn == nullptr) {
        return;
    }

    txn_id_t tid = txn->get_transaction_id();
    auto write_set = txn->get_write_set();

    // 必须在 write_set->clear() 前记录
    bool has_writes = write_set != nullptr && !write_set->empty();

    std::exception_ptr first_undo_error;

    // 1. 物理回滚：按写集合逆序撤销 INSERT / DELETE / UPDATE。每条
    // WriteRecord 都保存了足够的新旧值，逆操作可重复执行；第一次异常
    // 后再尝试一次，仍失败也继续清理其余记录和事务运行期状态。
    if (write_set != nullptr) {
        for (auto it = write_set->rbegin(); it != write_set->rend(); ++it) {
            WriteRecord *write_record = *it;
            if (write_record == nullptr) {
                continue;
            }

            auto fh = sm_manager_->fhs_.find(write_record->GetTableName());
            if (fh == sm_manager_->fhs_.end()) {
                continue;
            }

            bool undone = false;
            std::exception_ptr record_undo_error;
            for (int attempt = 0; attempt < 2 && !undone; ++attempt) {
                try {
                    auto &tab = sm_manager_->db_.get_table(write_record->GetTableName());
                    const Rid &rid = write_record->GetRid();
                    const RmRecord &old_rec = write_record->GetRecord();

                    std::vector<UniqueIndexKey> locked_index_keys = collect_index_keys(tab, old_rec);
                    if (write_record->GetWriteType() == WType::UPDATE_TUPLE &&
                        write_record->HasNewRecord()) {
                        auto new_keys = collect_index_keys(tab, write_record->GetNewRecord());
                        locked_index_keys.insert(
                            locked_index_keys.end(),
                            std::make_move_iterator(new_keys.begin()),
                            std::make_move_iterator(new_keys.end()));
                    }
                    auto unique_key_guards =
                        lock_unique_keys(write_record->GetTableName(), locked_index_keys);

                    switch (write_record->GetWriteType()) {
                        case WType::INSERT_TUPLE: {
                            delete_index_entries(sm_manager_, tab, rid, &old_rec);
                            try {
                                fh->second->delete_record(rid, nullptr);
                            } catch (RecordNotFoundError &) {
                            }
                            break;
                        }

                        case WType::DELETE_TUPLE: {
                            // 先恢复索引再恢复堆记录。MVCC 版本仍保留旧值，
                            // 因而并发扫描不会在两步之间漏掉该逻辑记录。
                            ensure_index_entries(sm_manager_, tab, rid, &old_rec);
                            fh->second->ensure_page_exists(rid.page_no);
                            fh->second->insert_record(rid, old_rec.data);
                            break;
                        }

                        case WType::UPDATE_TUPLE: {
                            const RmRecord *new_rec =
                                write_record->HasNewRecord() ? &write_record->GetNewRecord() : nullptr;
                            std::unique_ptr<RmRecord> physical;
                            if (new_rec == nullptr) {
                                try {
                                    physical = fh->second->get_record(rid, nullptr);
                                    new_rec = physical.get();
                                } catch (RecordNotFoundError &) {
                                }
                            }

                            // 恢复旧键和旧堆值后，再清理本次更新可能已插入
                            // 的新键。即使异常发生在任一索引步骤，重复执行
                            // 也只会得到同一个最终状态。
                            ensure_index_entries(sm_manager_, tab, rid, &old_rec);
                            fh->second->ensure_page_exists(rid.page_no);
                            fh->second->insert_record(rid, old_rec.data);
                            if (new_rec != nullptr) {
                                for (const auto &index : tab.indexes) {
                                    auto old_key = make_index_key(index, &old_rec);
                                    auto new_key = make_index_key(index, new_rec);
                                    if (memcmp(old_key.data(), new_key.data(), index.col_tot_len) == 0) {
                                        continue;
                                    }
                                    auto ih = get_index_handle(sm_manager_, tab.name, index);
                                    if (ih != nullptr) {
                                        ih->delete_entry(new_key.data(), rid, nullptr);
                                    }
                                }
                            }
                            break;
                        }
                    }
                    undone = true;
                } catch (...) {
                    record_undo_error = std::current_exception();
                }
            }
            if (!undone && first_undo_error == nullptr) {
                first_undo_error = record_undo_error;
            }
        }
    }

    // Publish the rollback decision before releasing the RID/key ownership.
    // A later transaction may otherwise commit a new value for the same RID
    // before this ABORT appears in WAL, making recovery ordering ambiguous.
    if (log_manager != nullptr && has_writes) {
        AbortLogRecord log(txn->get_transaction_id());
        log_manager->add_log_to_buffer(&log);
    }

    // 2. 释放锁
    auto lock_set = txn->get_lock_set();
    if (lock_set != nullptr) {
        for (auto it = lock_set->begin(); it != lock_set->end();) {
            LockDataId lock_data_id = *it++;
            lock_manager_->unlock(txn, lock_data_id);
        }
        lock_set->clear();
    }

    // 3. 清理 MVCC 版本链、write_owner_、SSI 读写依赖
    {
        std::lock_guard<std::mutex> mvcc_lock(mvcc_latch_);

        if (write_set != nullptr) {
            // 3.1 清理本事务产生的未提交版本，撤销本事务设置的删除标记
            for (auto *write_record : *write_set) {
                if (write_record == nullptr) {
                    continue;
                }

                const std::string &tab_name = write_record->GetTableName();
                const Rid &rid = write_record->GetRid();

                auto it = versions_.find(version_key(tab_name, rid));
                if (it == versions_.end()) {
                    continue;
                }

                auto &chain = it->second;

                for (auto vit = chain.begin(); vit != chain.end();) {
                    if (vit->creator == tid && !vit->begin_committed) {
                        vit = chain.erase(vit);
                        continue;
                    }

                    if (vit->deleter == tid && !vit->end_committed) {
                        vit->deleter = INVALID_TXN_ID;
                        vit->end_ts = INVALID_TS;
                        vit->end_committed = false;
                    }

                    ++vit;
                }

                if (chain.empty()) {
                    std::string key = version_key(tab_name, rid);
                    auto table_keys = table_version_keys_.find(tab_name);
                    if (table_keys != table_version_keys_.end()) {
                        table_keys->second.erase(key);
                        if (table_keys->second.empty()) {
                            table_version_keys_.erase(table_keys);
                        }
                    }
                    auto deleted_keys = table_deleted_version_keys_.find(tab_name);
                    if (deleted_keys != table_deleted_version_keys_.end()) {
                        deleted_keys->second.erase(key);
                        if (deleted_keys->second.empty()) {
                            table_deleted_version_keys_.erase(deleted_keys);
                        }
                    }
                    auto changed_cols = table_changed_col_version_keys_.find(tab_name);
                    if (changed_cols != table_changed_col_version_keys_.end()) {
                        for (auto col_it = changed_cols->second.begin(); col_it != changed_cols->second.end();) {
                            col_it->second.erase(key);
                            if (col_it->second.empty()) {
                                col_it = changed_cols->second.erase(col_it);
                            } else {
                                ++col_it;
                            }
                        }
                        if (changed_cols->second.empty()) {
                            table_changed_col_version_keys_.erase(changed_cols);
                        }
                    }
                    versions_.erase(it);
                }
            }

            // 3.2 释放本事务持有的写占用
            for (auto *write_record : *write_set) {
                if (write_record == nullptr) {
                    continue;
                }

                const std::string &tab_name = write_record->GetTableName();
                const Rid &rid = write_record->GetRid();

                auto owner = write_owner_.find(version_key(tab_name, rid));
                if (owner != write_owner_.end() && owner->second == tid) {
                    write_owner_.erase(owner);
                }
            }
        }
        release_write_owners_locked(tid);
        release_read_owners_locked(tid);
        release_read_range_owners_locked(tid);
        // 3.3 清理当前事务自己的 SSI 状态
        auto rt = runtime_.find(tid);
        if (rt != runtime_.end()) {
            rt->second.state = TransactionState::ABORTED;
            rt->second.reads.clear();
            rt->second.read_values.clear();
            rt->second.in_conflicts.clear();
            rt->second.out_conflicts.clear();
        }

        // 3.4 从其他事务的依赖边中删除当前事务
        for (auto &entry : runtime_) {
            entry.second.in_conflicts.erase(tid);
            entry.second.out_conflicts.erase(tid);
        }
        runtime_.erase(tid);
    }

    // 4. 清空写集合
    txn->clear_write_records();

    // 5. 设置事务状态
    txn->set_state(TransactionState::ABORTED);
    leave_checkpoint_gate(tid);

    if (first_undo_error != nullptr) {
        try {
            std::rethrow_exception(first_undo_error);
        } catch (const std::exception &error) {
            std::cerr << "[ABORT-UNDO-ERROR] txn=" << tid << " " << error.what() << '\n';
        } catch (...) {
            std::cerr << "[ABORT-UNDO-ERROR] txn=" << tid << " unknown exception\n";
        }
    }
}

std::string TransactionManager::rid_key(const Rid &rid) const {
    std::string key;
    key.reserve(24);
    append_rid_key(&key, rid);
    return key;
}

std::string TransactionManager::version_key(const std::string &tab_name, const Rid &rid) const {
    std::string key;
    key.reserve(tab_name.size() + 25);
    key.append(tab_name);
    key.push_back('#');
    append_rid_key(&key, rid);
    return key;
}

std::string TransactionManager::range_read_key_from_record(const std::string &tab_name, const IndexMeta &index,
                                                           const RmRecord &rec, size_t prefix_len) const {
    if (prefix_len == 0 || prefix_len > index.cols.size()) {
        return std::string();
    }
    std::string key;
    key.reserve(tab_name.size() + index.col_tot_len + 32);
    key.append(tab_name);
    key.append("#range#");
    for (size_t i = 0; i < prefix_len; ++i) {
        const auto &col = index.cols[i];
        key.append(col.name);
        key.push_back('=');
        key.append(rec.data + col.offset, col.len);
        key.push_back('#');
    }
    return key;
}

std::string TransactionManager::range_read_key_from_conds(const std::string &tab_name,
                                                          const std::vector<std::string> &index_col_names,
                                                          const std::vector<Condition> &conds) const {
    if (index_col_names.empty()) {
        return std::string();
    }
    auto &tab = sm_manager_->db_.get_table(tab_name);
    std::string key;
    key.reserve(tab_name.size() + 64);
    key.append(tab_name);
    key.append("#range#");

    size_t prefix_len = 0;
    for (const auto &index_col_name : index_col_names) {
        auto cond = std::find_if(conds.begin(), conds.end(), [&](const Condition &item) {
            return item.is_rhs_val && item.op == OP_EQ &&
                   (item.lhs_col.tab_name.empty() || item.lhs_col.tab_name == tab_name) &&
                   item.lhs_col.col_name == index_col_name;
        });
        if (cond == conds.end()) {
            break;
        }
        auto col = tab.get_col(index_col_name);
        key.append(index_col_name);
        key.push_back('=');
        key.append(cond->rhs_val.raw->data, col->len);
        key.push_back('#');
        prefix_len++;
    }

    return prefix_len == 0 ? std::string() : key;
}

void TransactionManager::release_write_owners_locked(txn_id_t tid) {
    for (auto it = write_owner_.begin(); it != write_owner_.end();) {
        if (it->second == tid) {
            it = write_owner_.erase(it);
        } else {
            ++it;
        }
    }
}

void TransactionManager::release_read_owners_locked(txn_id_t tid) {
    auto current = read_owner_key_by_txn_.find(tid);
    if (current != read_owner_key_by_txn_.end()) {
        erase_read_owner_locked(tid, current->second);
        return;
    }

    for (auto it = read_owner_.begin(); it != read_owner_.end();) {
        if (it->second != tid) {
            ++it;
            continue;
        }
        it = read_owner_.erase(it);
    }
}

void TransactionManager::erase_read_owner_locked(txn_id_t tid, const std::string &key) {
    auto owner = read_owner_.find(key);
    if (owner != read_owner_.end() && owner->second == tid) {
        read_owner_.erase(owner);
    }
    auto current = read_owner_key_by_txn_.find(tid);
    if (current != read_owner_key_by_txn_.end() && current->second == key) {
        read_owner_key_by_txn_.erase(current);
    }
}

void TransactionManager::set_read_owner_locked(txn_id_t tid, const std::string &key) {
    auto current = read_owner_key_by_txn_.find(tid);
    if (current != read_owner_key_by_txn_.end() && current->second != key) {
        auto previous = read_owner_.find(current->second);
        if (previous != read_owner_.end() && previous->second == tid) {
            read_owner_.erase(previous);
        }
    }
    read_owner_[key] = tid;
    read_owner_key_by_txn_[tid] = key;
}

bool TransactionManager::snapshot_read_owner_needed_locked(const std::string &tab_name) {
    auto cached = snapshot_read_owner_needed_cache_.find(tab_name);
    if (cached != snapshot_read_owner_needed_cache_.end()) {
        return cached->second;
    }
    bool needed = false;
    if (sm_manager_ != nullptr && sm_manager_->db_.is_table(tab_name)) {
        auto &tab = sm_manager_->db_.get_table(tab_name);
        for (const auto &col : tab.cols) {
            if (col.type != TYPE_INT) {
                continue;
            }
            bool indexed = false;
            for (const auto &index : tab.indexes) {
                for (const auto &index_col : index.cols) {
                    if (index_col.name == col.name) {
                        indexed = true;
                        break;
                    }
                }
                if (indexed) {
                    break;
                }
            }
            if (!indexed) {
                needed = true;
                break;
            }
        }
    }
    snapshot_read_owner_needed_cache_[tab_name] = needed;
    return needed;
}

void TransactionManager::release_read_range_owners_locked(txn_id_t tid) {
    for (auto it = read_range_owner_.begin(); it != read_range_owner_.end();) {
        if (it->second == tid) {
            it = read_range_owner_.erase(it);
        } else {
            ++it;
        }
    }
}

bool TransactionManager::owner_active_locked(txn_id_t owner) const {
    if (owner == INVALID_TXN_ID) {
        return false;
    }
    auto rt = runtime_.find(owner);
    return rt != runtime_.end() && rt->second.state == TransactionState::GROWING;
}

bool TransactionManager::has_active_range_reader_locked(txn_id_t tid, const std::string &tab_name,
                                                        const RmRecord *rec) {
    if (rec == nullptr) {
        return false;
    }
    if (!sm_manager_->db_.is_table(tab_name)) {
        return false;
    }
    auto &tab = sm_manager_->db_.get_table(tab_name);

    for (const auto &index : tab.indexes) {
        for (size_t prefix_len = 1; prefix_len <= index.cols.size(); ++prefix_len) {
            std::string key = range_read_key_from_record(tab_name, index, *rec, prefix_len);
            auto owner = read_range_owner_.find(key);
            if (owner == read_range_owner_.end() || owner->second == tid) {
                continue;
            }
            if (owner_active_locked(owner->second)) {
                return true;
            }
            read_range_owner_.erase(owner);
        }
    }
    return false;
}

void TransactionManager::refresh_snapshot_locked(Transaction *txn) {
    // SI and SSI use the transaction-level snapshot captured by begin().
    // Advancing start_ts while waiting turns a snapshot read into read-committed
    // and can expose writes that committed after the transaction started.
    (void)txn;
}

void TransactionManager::remove_version_key_indexes_locked(const std::string &tab_name, const std::string &key) {
    auto table_keys = table_version_keys_.find(tab_name);
    if (table_keys != table_version_keys_.end()) {
        table_keys->second.erase(key);
        if (table_keys->second.empty()) {
            table_version_keys_.erase(table_keys);
        }
    }

    auto deleted_keys = table_deleted_version_keys_.find(tab_name);
    if (deleted_keys != table_deleted_version_keys_.end()) {
        deleted_keys->second.erase(key);
        if (deleted_keys->second.empty()) {
            table_deleted_version_keys_.erase(deleted_keys);
        }
    }

    auto changed_cols = table_changed_col_version_keys_.find(tab_name);
    if (changed_cols != table_changed_col_version_keys_.end()) {
        for (auto col_it = changed_cols->second.begin(); col_it != changed_cols->second.end();) {
            col_it->second.erase(key);
            if (col_it->second.empty()) {
                col_it = changed_cols->second.erase(col_it);
            } else {
                ++col_it;
            }
        }
        if (changed_cols->second.empty()) {
            table_changed_col_version_keys_.erase(changed_cols);
        }
    }
}

void TransactionManager::prune_version_chain_locked(const std::string &tab_name, const Rid &rid,
                                                    timestamp_t horizon) {
    auto key = version_key(tab_name, rid);
    auto it = versions_.find(key);
    if (it == versions_.end()) {
        return;
    }

    auto &chain = it->second;
    for (auto vit = chain.begin(); vit != chain.end();) {
        bool obsolete = vit->begin_committed && vit->end_committed && vit->end_ts != INVALID_TS &&
                        vit->end_ts <= horizon;
        if (obsolete) {
            vit = chain.erase(vit);
        } else {
            ++vit;
        }
    }

    if (chain.empty()) {
        remove_version_key_indexes_locked(tab_name, key);
        versions_.erase(it);
        return;
    }

    const Version &latest = chain.back();
    if (chain.size() == 1 && latest.begin_committed && latest.begin_ts <= horizon &&
        latest.deleter == INVALID_TXN_ID) {
        remove_version_key_indexes_locked(tab_name, key);
        versions_.erase(it);
    }
}

void TransactionManager::enqueue_version_gc_locked(const std::string &tab_name, const Rid &rid) {
    std::string key = version_key(tab_name, rid);
    if (!version_gc_pending_.insert(key).second) {
        return;
    }
    version_gc_candidates_.push_back({tab_name, rid, std::move(key)});
}

void TransactionManager::process_version_gc_locked(timestamp_t horizon, size_t max_candidates) {
    const size_t candidate_count = std::min(max_candidates, version_gc_candidates_.size());
    for (size_t i = 0; i < candidate_count; ++i) {
        VersionGcCandidate candidate = std::move(version_gc_candidates_.front());
        version_gc_candidates_.pop_front();
        version_gc_pending_.erase(candidate.key);

        prune_version_chain_locked(candidate.tab_name, candidate.rid, horizon);
        if (versions_.find(candidate.key) != versions_.end() &&
            version_gc_pending_.insert(candidate.key).second) {
            version_gc_candidates_.push_back(std::move(candidate));
        }
    }
}

bool TransactionManager::is_serializable(Transaction *txn) const {
    return txn != nullptr && txn->get_isolation_level() == IsolationLevel::SERIALIZABLE;
}

void TransactionManager::ensure_version_locked(const std::string &tab_name, const Rid &rid, const RmRecord &rec) {
    auto key = version_key(tab_name, rid);
    if (versions_.find(key) != versions_.end()) {
        return;
    }
    Version version;
    version.data.assign(rec.data, rec.data + rec.size);
    version.begin_ts = 0;
    version.begin_committed = true;
    versions_[key].push_back(std::move(version));
    table_version_keys_[tab_name].insert(key);
}

bool TransactionManager::version_visible_locked(Transaction *txn, const Version &version) const {
    if (txn == nullptr) {
        return version.begin_committed && version.deleter == INVALID_TXN_ID;
    }
    txn_id_t tid = txn->get_transaction_id();
    if (version.creator == tid) {
        return version.deleter != tid;
    }
    if (!version.begin_committed || version.begin_ts > txn->get_start_ts()) {
        return false;
    }
    if (version.deleter == tid) {
        return false;
    }
    if (version.deleter == INVALID_TXN_ID) {
        return true;
    }
    if (!version.end_committed) {
        return true;
    }
    return version.end_ts > txn->get_start_ts();
}

std::unique_ptr<RmRecord> TransactionManager::visible_record_locked(Transaction *txn, const std::string &tab_name,
                                                                    const Rid &rid, const RmRecord *physical,
                                                                    int record_size) {
    auto it = versions_.find(version_key(tab_name, rid));
    if (it == versions_.end()) {
        return physical == nullptr ? nullptr : std::make_unique<RmRecord>(*physical);
    }
    for (auto vit = it->second.rbegin(); vit != it->second.rend(); ++vit) {
        if (version_visible_locked(txn, *vit)) {
            return std::make_unique<RmRecord>(record_size, vit->data.data());
        }
    }
    return nullptr;
}

bool TransactionManager::matches(const std::vector<ColMeta> &cols, const std::vector<Condition> &conds,
                                 const RmRecord *rec) const {
    return rec != nullptr && eval_conds(cols, conds, rec);
}

void TransactionManager::check_write_conflict(Transaction *txn, const std::string &tab_name, const Rid &rid) {
    if (txn == nullptr) {
        return;
    }

    txn_id_t tid = txn->get_transaction_id();
    auto key = version_key(tab_name, rid);
    std::lock_guard<std::mutex> lock(mvcc_latch_);

    auto self = runtime_.find(tid);
    if (self != runtime_.end() && self->second.state == TransactionState::ABORTED) {
        throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
    }

    auto writer = write_owner_.find(key);
    if (writer != write_owner_.end() && writer->second != tid) {
        if (owner_active_locked(writer->second)) {
            throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
        }
        write_owner_.erase(writer);
    }

    auto it = versions_.find(key);
    if (it != versions_.end() && !it->second.empty()) {
        const Version &latest = it->second.back();
        if (latest.creator != tid &&
            (!latest.begin_committed || latest.begin_ts > txn->get_start_ts())) {
            throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
        }
        if (latest.deleter != INVALID_TXN_ID && latest.deleter != tid &&
            (!latest.end_committed || latest.end_ts > txn->get_start_ts())) {
            throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
        }
    }

    write_owner_[key] = tid;
    auto self_reader = read_owner_.find(key);
    if (self_reader != read_owner_.end() && self_reader->second == tid) {
        erase_read_owner_locked(tid, key);
    }
}

void TransactionManager::check_write_conflict_latest(Transaction *txn, const std::string &tab_name, const Rid &rid) {
    check_write_conflict(txn, tab_name, rid);
}

void TransactionManager::release_write_owner(Transaction *txn, const std::string &tab_name, const Rid &rid) {
    if (txn == nullptr) {
        return;
    }
    std::lock_guard<std::mutex> lock(mvcc_latch_);
    auto owner = write_owner_.find(version_key(tab_name, rid));
    if (owner != write_owner_.end() && owner->second == txn->get_transaction_id()) {
        write_owner_.erase(owner);
    }
}

void TransactionManager::reserve_read_owner(Transaction *txn, const std::string &tab_name, const Rid &rid) {
    // Snapshot reads never acquire blocking ownership. Serializable readers are
    // tracked by record_select(), including empty predicate/range reads.
    (void)txn;
    (void)tab_name;
    (void)rid;
}

void TransactionManager::reserve_read_range(Transaction *txn, const std::string &tab_name,
                                            const std::vector<std::string> &index_col_names,
                                            const std::vector<Condition> &conds) {
    (void)txn;
    (void)tab_name;
    (void)index_col_names;
    (void)conds;
}

void TransactionManager::wait_range_readers_for_insert(Transaction *txn, const std::string &tab_name,
                                                       const RmRecord &rec) {
    (void)txn;
    (void)tab_name;
    (void)rec;
}

bool TransactionManager::insert_rid_has_active_conflict(Transaction *txn, const std::string &tab_name,
                                                       const Rid &rid) {
    if (txn == nullptr || !txn->get_txn_mode() ||
        txn->get_isolation_level() != IsolationLevel::SNAPSHOT_ISOLATION) {
        return false;
    }

    std::lock_guard<std::mutex> lock(mvcc_latch_);
    txn_id_t tid = txn->get_transaction_id();
    auto key = version_key(tab_name, rid);

    auto owner = write_owner_.find(key);
    if (owner != write_owner_.end() && owner->second != tid) {
        if (owner_active_locked(owner->second)) {
            return true;
        }
        write_owner_.erase(owner);
    }

    auto chain_pos = versions_.find(key);
    if (chain_pos != versions_.end() && !chain_pos->second.empty()) {
        const Version &latest = chain_pos->second.back();
        if (latest.creator != tid && !latest.begin_committed && owner_active_locked(latest.creator)) {
            return true;
        }
        if (latest.deleter != tid && latest.deleter != INVALID_TXN_ID &&
            !latest.end_committed && owner_active_locked(latest.deleter)) {
            return true;
        }
    }

    return false;
}

void TransactionManager::check_unique_conflict(Transaction *txn, const std::string &tab_name, RmFileHandle *fh,
                                               IxIndexHandle *ih, const IndexMeta &index, const char *key,
                                               const std::vector<Rid> &allowed_rids) {
    txn_id_t tid = txn == nullptr ? INVALID_TXN_ID : txn->get_transaction_id();
    auto report_snapshot_conflict = [&]() {
        if (txn != nullptr) {
            throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
        }
        throw UniqueConstraintError();
    };

    for (int repair_attempt = 0; repair_attempt < 2; ++repair_attempt) {
        Rid rid;
        if (ih->get_unique_value(key, &rid, txn)) {
            bool allowed = false;
            for (const auto &allowed_rid : allowed_rids) {
                if (rid_equal(rid, allowed_rid)) {
                    allowed = true;
                    break;
                }
            }
            if (!allowed) {
                bool invisible_writer_conflict = false;
                {
                    std::lock_guard<std::mutex> lock(mvcc_latch_);
                    auto version_key_text = version_key(tab_name, rid);
                    auto owner = write_owner_.find(version_key_text);
                    if (owner != write_owner_.end() && owner->second != tid) {
                        if (owner_active_locked(owner->second)) {
                            invisible_writer_conflict = true;
                        } else {
                            write_owner_.erase(owner);
                        }
                    }

                    auto chain = versions_.find(version_key_text);
                    if (!invisible_writer_conflict && chain != versions_.end()) {
                        for (const auto &version : chain->second) {
                            if (version.creator != tid && version.creator != INVALID_TXN_ID) {
                                if ((!version.begin_committed && owner_active_locked(version.creator)) ||
                                    (version.begin_committed && txn != nullptr &&
                                     version.begin_ts > txn->get_start_ts())) {
                                    invisible_writer_conflict = true;
                                    break;
                                }
                            }
                            if (version.deleter != tid && version.deleter != INVALID_TXN_ID &&
                                !version.end_committed && owner_active_locked(version.deleter)) {
                                invisible_writer_conflict = true;
                                break;
                            }
                        }
                    }
                }

                if (invisible_writer_conflict) {
                    throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
                }

                // A deleted heap slot can later be reused for another logical
                // row. In that case an old index entry still points at a valid
                // RID, but the record currently stored at the RID has a
                // different index key. Merely checking record visibility
                // misclassifies this as a duplicate key.
                std::unique_ptr<RmRecord> physical;
                try {
                    physical = fh->get_record(rid, nullptr);
                } catch (RecordNotFoundError &) {
                }

                bool physical_key_matches = false;
                if (physical != nullptr) {
                    auto physical_key = make_index_key(index, physical.get());
                    physical_key_matches =
                        memcmp(physical_key.data(), key, index.col_tot_len) == 0;
                }

                if (physical == nullptr || !physical_key_matches) {
                    // A normal DML path cannot prove that this is an orphan:
                    // rollback or RID reuse may still be changing the heap.
                    // Leave the index untouched and retry from a fresh
                    // transaction snapshot.
                    report_snapshot_conflict();
                }

                auto visible = visible_record(txn, tab_name, fh, rid);
                if (visible != nullptr) {
                    auto visible_key = make_index_key(index, visible.get());
                    if (memcmp(visible_key.data(), key, index.col_tot_len) == 0) {
                        throw UniqueConstraintError();
                    }
                }

                // The physical row still owns this key but is not visible to
                // the current snapshot. Do not "repair" a live index entry.
                // Retry the explicit transaction so it can acquire a fresh
                // snapshot; an implicit duplicate remains a SQL error.
                report_snapshot_conflict();
            }
        }
        return;
    }

    throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
}

void TransactionManager::register_insert(Transaction *txn, const std::string &tab_name, const Rid &rid,
                                         const RmRecord &rec) {
    if (txn == nullptr) {
        return;
    }

    std::lock_guard<std::mutex> lock(mvcc_latch_);

    txn_id_t tid = txn->get_transaction_id();
    auto key = version_key(tab_name, rid);

    auto owner = write_owner_.find(key);
    if (owner != write_owner_.end() && owner->second != tid) {
        auto rt = runtime_.find(owner->second);
        if (rt != runtime_.end() && rt->second.state == TransactionState::GROWING) {
            throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
        }
        write_owner_.erase(owner);
    }

    auto chain_pos = versions_.find(key);
    if (chain_pos != versions_.end() && !chain_pos->second.empty()) {
        const Version &latest = chain_pos->second.back();

        if (latest.creator != tid && (!latest.begin_committed || latest.begin_ts > txn->get_start_ts())) {
            throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
        }

        if (latest.deleter != INVALID_TXN_ID && latest.deleter != tid &&
            (!latest.end_committed || latest.end_ts > txn->get_start_ts())) {
            throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
        }
    }

    write_owner_[key] = tid;

    auto &tab = sm_manager_->db_.get_table(tab_name);
    check_serializable_write_locked(txn, tab_name, rid, nullptr, &rec, tab.cols);

    Version version;
    version.data.assign(rec.data, rec.data + rec.size);
    version.creator = tid;
    version.begin_committed = false;
    versions_[key].push_back(std::move(version));
    table_version_keys_[tab_name].insert(key);
}

Rid TransactionManager::insert_record_with_mvcc(Transaction *txn, const std::string &tab_name, RmFileHandle *fh,
                                                const RmRecord &rec, LogManager *log_manager) {
    if (txn == nullptr || fh == nullptr) {
        return fh->insert_record(const_cast<char *>(rec.data), nullptr);
    }

    txn_id_t tid = txn->get_transaction_id();

    std::lock_guard<std::mutex> lock(mvcc_latch_);
    return fh->insert_record(
        const_cast<char *>(rec.data), nullptr, [&](const Rid &candidate) {
            auto key = version_key(tab_name, candidate);

            auto owner = write_owner_.find(key);
            if (owner != write_owner_.end() && owner->second != tid) {
                if (owner_active_locked(owner->second)) {
                    throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
                }
                write_owner_.erase(owner);
            }

            auto chain_pos = versions_.find(key);
            if (chain_pos != versions_.end() && !chain_pos->second.empty()) {
                const Version &latest = chain_pos->second.back();
                if (latest.creator != tid &&
                    ((!latest.begin_committed && owner_active_locked(latest.creator)) ||
                     (latest.begin_committed && latest.begin_ts > txn->get_start_ts()))) {
                    throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
                }
                if (latest.deleter != tid && latest.deleter != INVALID_TXN_ID &&
                    ((!latest.end_committed && owner_active_locked(latest.deleter)) ||
                     (latest.end_committed && latest.end_ts > txn->get_start_ts()))) {
                    throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
                }
            }

            txn->append_write_record(WType::INSERT_TUPLE, tab_name, candidate, rec);
            write_owner_[key] = tid;

            auto &tab = sm_manager_->db_.get_table(tab_name);
            check_serializable_write_locked(txn, tab_name, candidate, nullptr, &rec, tab.cols);

            Version version;
            version.data.assign(rec.data, rec.data + rec.size);
            version.creator = tid;
            version.begin_committed = false;
            versions_[key].push_back(std::move(version));
            table_version_keys_[tab_name].insert(key);

            if (log_manager != nullptr) {
                InsertLogRecord log(tid, const_cast<RmRecord &>(rec), candidate, tab_name);
                log_manager->add_log_to_buffer(&log);
            }
            return true;
        });
}

void TransactionManager::register_update(Transaction *txn, const std::string &tab_name, const Rid &rid,
                                         const RmRecord &old_rec, const RmRecord &new_rec) {
    if (txn == nullptr) {
        return;
    }

    std::lock_guard<std::mutex> lock(mvcc_latch_);

    txn_id_t tid = txn->get_transaction_id();
    auto key = version_key(tab_name, rid);

    auto runtime_it = runtime_.find(tid);
    if (runtime_it != runtime_.end()) {
        auto read_it = runtime_it->second.read_values.find(key);
        if (read_it != runtime_it->second.read_values.end() &&
            read_it->second.size() == static_cast<std::size_t>(old_rec.size) &&
            memcmp(read_it->second.data(), old_rec.data, old_rec.size) != 0) {
            throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
        }
    }

    auto owner = write_owner_.find(key);
    if (owner != write_owner_.end() && owner->second != tid) {
        auto rt = runtime_.find(owner->second);
        if (rt != runtime_.end() && rt->second.state == TransactionState::GROWING) {
            throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
        }
        write_owner_.erase(owner);
    }

    ensure_version_locked(tab_name, rid, old_rec);
    auto &chain = versions_[key];

    const Version &latest = chain.back();

    if (latest.creator != tid && (!latest.begin_committed || latest.begin_ts > txn->get_start_ts())) {
        throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
    }

    if (latest.deleter != INVALID_TXN_ID && latest.deleter != tid &&
        (!latest.end_committed || latest.end_ts > txn->get_start_ts())) {
        throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
    }

    auto owner2 = write_owner_.find(key);
    if (owner2 != write_owner_.end() && owner2->second != tid) {
        throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
    }
    write_owner_[key] = tid;

    auto &tab = sm_manager_->db_.get_table(tab_name);
    check_serializable_write_locked(txn, tab_name, rid, &old_rec, &new_rec, tab.cols);
    for (const auto &col : tab.cols) {
        if (compare_raw_value(old_rec.data + col.offset, new_rec.data + col.offset, col.type, col.len) != 0) {
            table_changed_col_version_keys_[tab_name][col.name].insert(key);
        }
    }

    bool marked = false;
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        if (version_visible_locked(txn, *it)) {
            it->deleter = tid;
            it->end_committed = false;
            marked = true;
            break;
        }
    }

    if (!marked) {
        throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
    }

    Version version;
    version.data.assign(new_rec.data, new_rec.data + new_rec.size);
    version.creator = tid;
    version.begin_committed = false;
    chain.push_back(std::move(version));
    runtime_[tid].read_values[key].assign(new_rec.data, new_rec.data + new_rec.size);
}

void TransactionManager::register_update_latest(Transaction *txn, const std::string &tab_name, const Rid &rid,
                                                const RmRecord &old_rec, const RmRecord &new_rec) {
    if (txn == nullptr) {
        return;
    }

    std::lock_guard<std::mutex> lock(mvcc_latch_);

    txn_id_t tid = txn->get_transaction_id();
    auto key = version_key(tab_name, rid);

    auto owner = write_owner_.find(key);
    if (owner != write_owner_.end() && owner->second != tid) {
        throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
    }
    write_owner_[key] = tid;

    ensure_version_locked(tab_name, rid, old_rec);
    auto &chain = versions_[key];
    if (chain.empty()) {
        throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
    }

    Version &latest = chain.back();
    if (latest.creator != tid && !latest.begin_committed) {
        throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
    }
    if (latest.deleter != INVALID_TXN_ID) {
        throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
    }

    auto &tab = sm_manager_->db_.get_table(tab_name);
    check_serializable_write_locked(txn, tab_name, rid, &old_rec, &new_rec, tab.cols);
    for (const auto &col : tab.cols) {
        if (compare_raw_value(old_rec.data + col.offset, new_rec.data + col.offset, col.type, col.len) != 0) {
            table_changed_col_version_keys_[tab_name][col.name].insert(key);
        }
    }

    latest.deleter = tid;
    latest.end_committed = false;
    latest.end_ts = INVALID_TS;

    Version version;
    version.data.assign(new_rec.data, new_rec.data + new_rec.size);
    version.creator = tid;
    version.begin_committed = false;
    chain.push_back(std::move(version));
    runtime_[tid].read_values[key].assign(new_rec.data, new_rec.data + new_rec.size);
}

void TransactionManager::register_delete(Transaction *txn, const std::string &tab_name, const Rid &rid,
                                         const RmRecord &old_rec) {
    if (txn == nullptr) {
        return;
    }

    std::lock_guard<std::mutex> lock(mvcc_latch_);

    txn_id_t tid = txn->get_transaction_id();
    auto key = version_key(tab_name, rid);

    auto owner = write_owner_.find(key);
    if (owner != write_owner_.end() && owner->second != tid) {
        auto rt = runtime_.find(owner->second);
        if (rt != runtime_.end() && rt->second.state == TransactionState::GROWING) {
            throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
        }
        write_owner_.erase(owner);
    }

    ensure_version_locked(tab_name, rid, old_rec);
    auto &chain = versions_[key];

    const Version &latest = chain.back();

    if (latest.creator != tid && (!latest.begin_committed || latest.begin_ts > txn->get_start_ts())) {
        throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
    }

    if (latest.deleter != INVALID_TXN_ID && latest.deleter != tid &&
        (!latest.end_committed || latest.end_ts > txn->get_start_ts())) {
        throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
    }

    auto owner2 = write_owner_.find(key);
    if (owner2 != write_owner_.end() && owner2->second != tid) {
        throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
    }
    write_owner_[key] = tid;

    auto &tab = sm_manager_->db_.get_table(tab_name);
    check_serializable_write_locked(txn, tab_name, rid, &old_rec, nullptr, tab.cols);
    table_deleted_version_keys_[tab_name].insert(key);

    bool marked = false;
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        if (version_visible_locked(txn, *it)) {
            it->deleter = tid;
            it->end_committed = false;
            marked = true;
            break;
        }
    }

    if (!marked) {
        throw TransactionAbortException(tid, AbortReason::DEADLOCK_PREVENTION);
    }
    runtime_[tid].read_values.erase(key);
}

std::unique_ptr<RmRecord> TransactionManager::read_record_snapshot(Transaction *txn, const std::string &tab_name,
                                                                   const Rid &rid, int record_size) {
    if (txn == nullptr) {
        return nullptr;
    }
    std::lock_guard<std::mutex> lock(mvcc_latch_);
    auto rt = runtime_.find(txn->get_transaction_id());
    if (rt == runtime_.end()) {
        return nullptr;
    }
    auto read = rt->second.read_values.find(version_key(tab_name, rid));
    if (read == rt->second.read_values.end() || static_cast<int>(read->second.size()) != record_size) {
        return nullptr;
    }
    return std::make_unique<RmRecord>(record_size, read->second.data());
}

std::unique_ptr<RmRecord> TransactionManager::visible_record(Transaction *txn, const std::string &tab_name,
                                                             RmFileHandle *fh, const Rid &rid) {
    std::unique_ptr<RmRecord> physical;
    try {
        physical = fh->get_record(rid, nullptr);
    } catch (RecordNotFoundError &) {
        physical = nullptr;
    }
    std::lock_guard<std::mutex> lock(mvcc_latch_);
    return visible_record_locked(txn, tab_name, rid, physical.get(), fh->get_file_hdr().record_size);
}

std::vector<std::pair<Rid, std::unique_ptr<RmRecord>>> TransactionManager::visible_index_records(
    Transaction *txn, const std::string &tab_name, RmFileHandle *fh, const std::vector<ColMeta> &cols,
    const std::vector<Condition> &conds, const std::vector<Rid> &candidate_rids,
    const std::vector<std::string> &index_col_names, bool record_read) {
    std::vector<std::pair<Rid, std::unique_ptr<RmRecord>>> rows;
    std::unordered_set<std::uint64_t> seen;
    seen.reserve(std::min<size_t>(candidate_rids.size() * 2, 1U << 20U));
    std::unordered_set<std::string> index_cols(index_col_names.begin(), index_col_names.end());
    for (const auto &rid : candidate_rids) {
        if (!seen.insert(compact_rid(rid)).second) {
            continue;
        }
        auto visible = visible_record(txn, tab_name, fh, rid);
        if (matches(cols, conds, visible.get())) {
            rows.emplace_back(rid, std::move(visible));
        }
    }

    std::vector<Rid> fallback_rids;
    {
        std::lock_guard<std::mutex> lock(mvcc_latch_);
        std::unordered_set<std::string> fallback_keys;
        auto deleted_keys = table_deleted_version_keys_.find(tab_name);
        if (deleted_keys != table_deleted_version_keys_.end()) {
            fallback_keys.insert(deleted_keys->second.begin(), deleted_keys->second.end());
        }
        auto changed_cols = table_changed_col_version_keys_.find(tab_name);
        if (changed_cols != table_changed_col_version_keys_.end()) {
            for (const auto &cond : conds) {
                if ((cond.lhs_col.tab_name.empty() || cond.lhs_col.tab_name == tab_name) &&
                    index_cols.count(cond.lhs_col.col_name) > 0) {
                    auto col_keys = changed_cols->second.find(cond.lhs_col.col_name);
                    if (col_keys != changed_cols->second.end()) {
                        fallback_keys.insert(col_keys->second.begin(), col_keys->second.end());
                    }
                }
                if (!cond.is_rhs_val && (cond.rhs_col.tab_name.empty() || cond.rhs_col.tab_name == tab_name) &&
                    index_cols.count(cond.rhs_col.col_name) > 0) {
                    auto col_keys = changed_cols->second.find(cond.rhs_col.col_name);
                    if (col_keys != changed_cols->second.end()) {
                        fallback_keys.insert(col_keys->second.begin(), col_keys->second.end());
                    }
                }
            }
        }
        fallback_rids.reserve(fallback_keys.size());
        for (const auto &key : fallback_keys) {
            Rid rid;
            if (parse_version_rid(tab_name, key, &rid)) {
                fallback_rids.push_back(rid);
            }
        }
    }

    for (const auto &rid : fallback_rids) {
        if (!seen.insert(compact_rid(rid)).second) {
            continue;
        }
        auto visible = visible_record(txn, tab_name, fh, rid);
        if (matches(cols, conds, visible.get())) {
            rows.emplace_back(rid, std::move(visible));
        }
    }

    std::sort(rows.begin(), rows.end(), [](const auto &lhs, const auto &rhs) {
        if (lhs.first.page_no != rhs.first.page_no) {
            return lhs.first.page_no < rhs.first.page_no;
        }
        return lhs.first.slot_no < rhs.first.slot_no;
    });
    if (record_read) {
        record_select(txn, tab_name, conds, rows);
    }
    return rows;
}

bool TransactionManager::add_rw_conflict_locked(txn_id_t reader, txn_id_t writer) {
    if (reader == writer || reader == INVALID_TXN_ID || writer == INVALID_TXN_ID) {
        return false;
    }

    auto r = runtime_.find(reader);
    auto w = runtime_.find(writer);

    if (r == runtime_.end() || w == runtime_.end()) {
        return false;
    }

    if (r->second.state == TransactionState::ABORTED || w->second.state == TransactionState::ABORTED) {
        return false;
    }

    if (r->second.isolation != IsolationLevel::SERIALIZABLE ||
        w->second.isolation != IsolationLevel::SERIALIZABLE) {
        return false;
    }

    bool inserted = r->second.out_conflicts.insert(writer).second;
    w->second.in_conflicts.insert(reader);

    return inserted;
}

void TransactionManager::check_dangerous_locked(txn_id_t current) {
    auto cur_rt = runtime_.find(current);
    if (cur_rt == runtime_.end() || cur_rt->second.state == TransactionState::ABORTED) {
        return;
    }

    for (const auto &pivot_entry : runtime_) {
        txn_id_t pivot_id = pivot_entry.first;
        const auto &pivot = pivot_entry.second;

        if (pivot.state == TransactionState::ABORTED) {
            continue;
        }

        for (auto in : pivot.in_conflicts) {
            auto in_rt = runtime_.find(in);
            if (in_rt == runtime_.end() || in_rt->second.state == TransactionState::ABORTED) {
                continue;
            }

            for (auto out : pivot.out_conflicts) {
                auto out_rt = runtime_.find(out);
                if (out_rt == runtime_.end() || out_rt->second.state == TransactionState::ABORTED) {
                    continue;
                }

                // 当前语句所在事务必须参与这个危险结构，否则不要误杀 current
                if (current != in && current != pivot_id && current != out) {
                    continue;
                }

                if (out == in) {
                    throw TransactionAbortException(current, AbortReason::DEADLOCK_PREVENTION);
                }

                if (out_rt->second.state == TransactionState::COMMITTED &&
                    (in_rt->second.commit_ts == INVALID_TS ||
                     out_rt->second.commit_ts < in_rt->second.commit_ts)) {
                    throw TransactionAbortException(current, AbortReason::DEADLOCK_PREVENTION);
                }
            }
        }
    }
}

size_t TransactionManager::begin_stream_select(Transaction *txn, const std::string &tab_name,
                                               const std::vector<Condition> &conds) {
    const size_t invalid_predicate = std::numeric_limits<size_t>::max();
    if (txn == nullptr) {
        return invalid_predicate;
    }
    std::lock_guard<std::mutex> lock(mvcc_latch_);
    auto runtime_it = runtime_.find(txn->get_transaction_id());
    if (runtime_it == runtime_.end() || runtime_it->second.state == TransactionState::ABORTED) {
        return invalid_predicate;
    }
    if (!is_serializable(txn)) {
        return invalid_predicate;
    }

    ReadPredicate pred;
    pred.tab_name = tab_name;
    pred.conds = conds;
    runtime_it->second.reads.push_back(std::move(pred));
    const size_t predicate_index = runtime_it->second.reads.size() - 1;
    auto &tab = sm_manager_->db_.get_table(tab_name);
    txn_id_t tid = txn->get_transaction_id();
    bool added_edge = false;

    auto table_keys = table_version_keys_.find(tab_name);
    if (table_keys != table_version_keys_.end()) {
        for (const auto &version_key_text : table_keys->second) {
            auto chain = versions_.find(version_key_text);
            if (chain == versions_.end()) {
                continue;
            }
            for (const auto &version : chain->second) {
                RmRecord rec(static_cast<int>(version.data.size()), const_cast<char *>(version.data.data()));
                if (!matches(tab.cols, conds, &rec)) {
                    continue;
                }
                if (version.creator != tid && version.creator != INVALID_TXN_ID &&
                    (!version.begin_committed || version.begin_ts > txn->get_start_ts())) {
                    added_edge = add_rw_conflict_locked(tid, version.creator) || added_edge;
                }
                if (version.deleter != tid && version.deleter != INVALID_TXN_ID &&
                    (!version.end_committed || version.end_ts > txn->get_start_ts())) {
                    added_edge = add_rw_conflict_locked(tid, version.deleter) || added_edge;
                }
            }
        }
    }
    if (added_edge) {
        check_dangerous_locked(tid);
    }
    return predicate_index;
}

void TransactionManager::record_stream_select_row(Transaction *txn, size_t predicate_index, const Rid &rid) {
    if (txn == nullptr || predicate_index == std::numeric_limits<size_t>::max()) {
        return;
    }
    std::lock_guard<std::mutex> lock(mvcc_latch_);
    auto runtime_it = runtime_.find(txn->get_transaction_id());
    if (runtime_it == runtime_.end() || runtime_it->second.state == TransactionState::ABORTED ||
        predicate_index >= runtime_it->second.reads.size()) {
        return;
    }
    runtime_it->second.reads[predicate_index].rids.insert(compact_rid(rid));
}

void TransactionManager::finish_stream_select(Transaction *txn, const std::string &tab_name,
                                              size_t matched_count, const Rid &first_rid,
                                              const RmRecord *first_record) {
    if (txn == nullptr || !txn->get_txn_mode() || matched_count != 1 || first_record == nullptr) {
        return;
    }
    std::lock_guard<std::mutex> lock(mvcc_latch_);
    auto runtime_it = runtime_.find(txn->get_transaction_id());
    if (runtime_it == runtime_.end() || runtime_it->second.state == TransactionState::ABORTED) {
        return;
    }
    runtime_it->second.read_values[version_key(tab_name, first_rid)].assign(
        first_record->data, first_record->data + first_record->size);
}

void TransactionManager::record_select(Transaction *txn, const std::string &tab_name,
                                       const std::vector<Condition> &conds,
                                       const std::vector<std::pair<Rid, std::unique_ptr<RmRecord>>> &rows) {
    const size_t predicate_index = begin_stream_select(txn, tab_name, conds);
    for (const auto &row : rows) {
        record_stream_select_row(txn, predicate_index, row.first);
    }
    const RmRecord *first_record =
        rows.size() == 1 && rows.front().second != nullptr ? rows.front().second.get() : nullptr;
    finish_stream_select(txn, tab_name, rows.size(),
                         rows.empty() ? Rid{INVALID_PAGE_ID, -1} : rows.front().first, first_record);
}

void TransactionManager::clear_table(const std::string &tab_name) {
    std::lock_guard<std::mutex> lock(mvcc_latch_);
    const std::string prefix = tab_name + "#";
    table_version_keys_.erase(tab_name);
    table_changed_col_version_keys_.erase(tab_name);
    table_deleted_version_keys_.erase(tab_name);
    snapshot_read_owner_needed_cache_.erase(tab_name);
    for (auto it = version_gc_candidates_.begin(); it != version_gc_candidates_.end();) {
        if (it->tab_name == tab_name) {
            version_gc_pending_.erase(it->key);
            it = version_gc_candidates_.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = versions_.begin(); it != versions_.end();) {
        if (it->first.rfind(prefix, 0) == 0) {
            it = versions_.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = write_owner_.begin(); it != write_owner_.end();) {
    if (it->first.rfind(prefix, 0) == 0) {
        it = write_owner_.erase(it);
    } else {
        ++it;
    }
    }
    for (auto it = read_owner_.begin(); it != read_owner_.end();) {
        if (it->first.rfind(prefix, 0) == 0) {
            auto current = read_owner_key_by_txn_.find(it->second);
            if (current != read_owner_key_by_txn_.end() && current->second == it->first) {
                read_owner_key_by_txn_.erase(current);
            }
            it = read_owner_.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = read_range_owner_.begin(); it != read_range_owner_.end();) {
        if (it->first.rfind(prefix, 0) == 0) {
            it = read_range_owner_.erase(it);
        } else {
            ++it;
        }
    }
    for (auto &entry : runtime_) {
        auto &reads = entry.second.reads;
        reads.erase(std::remove_if(reads.begin(), reads.end(), [&](const ReadPredicate &read) {
                        return read.tab_name == tab_name;
                    }),
                    reads.end());
        for (auto it = entry.second.read_values.begin(); it != entry.second.read_values.end();) {
            if (it->first.rfind(prefix, 0) == 0) {
                it = entry.second.read_values.erase(it);
            } else {
                ++it;
            }
        }
    }
}

void TransactionManager::check_serializable_write_locked(Transaction *txn, const std::string &tab_name, const Rid &rid,
                                                        const RmRecord *old_rec, const RmRecord *new_rec,
                                                        const std::vector<ColMeta> &cols) {
    if (!is_serializable(txn)) {
        return;
    }

    txn_id_t writer = txn->get_transaction_id();
    bool added_edge = false;

    for (auto &entry : runtime_) {
        txn_id_t reader = entry.first;
        auto &rt = entry.second;

        if (reader == writer || rt.isolation != IsolationLevel::SERIALIZABLE ||
            rt.state == TransactionState::ABORTED) {
            continue;
        }

        if (rt.state == TransactionState::COMMITTED && rt.commit_ts <= txn->get_start_ts()) {
            continue;
        }

        for (const auto &read : rt.reads) {
            if (read.tab_name != tab_name) {
                continue;
            }

            bool hit = read.rids.count(compact_rid(rid)) > 0;
            hit = hit || matches(cols, read.conds, old_rec) || matches(cols, read.conds, new_rec);

            if (hit) {
                added_edge = add_rw_conflict_locked(reader, writer) || added_edge;
            }
        }
    }

    if (added_edge) {
        check_dangerous_locked(writer);
    }
}
