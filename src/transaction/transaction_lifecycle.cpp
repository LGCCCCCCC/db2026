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

#include "common/index_runtime.h"
#include "record/rm_file_handle.h"
#include "transaction_page_state.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

using rmdb::transaction_page_state::BumpVisibilityEpoch;
using rmdb::transaction_page_state::MarkDirtySlot;
using rmdb::transaction_page_state::AddActiveMeta;
using rmdb::transaction_page_state::AddDeletedMeta;
using rmdb::transaction_page_state::AdvanceMaxCommittedMetaTs;
using rmdb::transaction_page_state::RemoveDeletedMeta;
using rmdb::transaction_page_state::RemoveUncommittedMeta;

template <typename Fn>
class ScopeExit {
   public:
    explicit ScopeExit(Fn fn) : fn_(std::move(fn)) {}
    ScopeExit(const ScopeExit &) = delete;
    ScopeExit &operator=(const ScopeExit &) = delete;
    ~ScopeExit() { fn_(); }

   private:
    Fn fn_;
};

void delete_index_entries_bound(const std::vector<rmdb::IndexBinding> &bindings, const RmRecord &record,
                                const Rid &rid, Transaction *txn) {
    std::vector<std::string> key_scratch(bindings.size());
    for (size_t i = 0; i < bindings.size(); ++i) {
        const auto &binding = bindings[i];
        key_scratch[i].resize(binding.meta->col_tot_len);
        char *key = rmdb::build_index_key_into(*binding.meta, record.data, rid, &key_scratch[i]);
        binding.ih->delete_entry(key, txn);
    }
}

void delete_index_entries(SmManager *sm_manager, const TabMeta &tab, const std::string &tab_name,
                          const RmRecord &record, const Rid &rid, Transaction *txn) {
    auto bindings = rmdb::bind_table_indexes(sm_manager, tab_name, tab);
    delete_index_entries_bound(bindings, record, rid, txn);
}

void delete_changed_old_index_entries_bound(const std::vector<rmdb::IndexBinding> &bindings,
                                            const RmRecord &old_record, const RmRecord &new_record, const Rid &rid,
                                            Transaction *txn) {
    std::vector<std::string> old_key_scratch(bindings.size());
    std::vector<std::string> new_key_scratch(bindings.size());
    for (size_t i = 0; i < bindings.size(); ++i) {
        const auto &binding = bindings[i];
        old_key_scratch[i].resize(binding.meta->col_tot_len);
        new_key_scratch[i].resize(binding.meta->col_tot_len);
        char *old_key = rmdb::build_index_key_into(*binding.meta, old_record.data, rid, &old_key_scratch[i]);
        char *new_key = rmdb::build_index_key_into(*binding.meta, new_record.data, rid, &new_key_scratch[i]);
        if (memcmp(old_key, new_key, binding.meta->col_tot_len) != 0) {
            binding.ih->delete_entry(old_key, txn);
        }
    }
}

void delete_changed_old_index_entries(SmManager *sm_manager, const TabMeta &tab, const std::string &tab_name,
                                      const RmRecord &old_record, const RmRecord &new_record, const Rid &rid,
                                      Transaction *txn) {
    auto bindings = rmdb::bind_table_indexes(sm_manager, tab_name, tab);
    delete_changed_old_index_entries_bound(bindings, old_record, new_record, rid, txn);
}

void delete_changed_new_index_entries_bound(const std::vector<rmdb::IndexBinding> &bindings,
                                            const RmRecord &old_record, const RmRecord &new_record, const Rid &rid,
                                            Transaction *txn) {
    std::vector<std::string> old_key_scratch(bindings.size());
    std::vector<std::string> new_key_scratch(bindings.size());
    for (size_t i = 0; i < bindings.size(); ++i) {
        const auto &binding = bindings[i];
        old_key_scratch[i].resize(binding.meta->col_tot_len);
        new_key_scratch[i].resize(binding.meta->col_tot_len);
        char *old_key = rmdb::build_index_key_into(*binding.meta, old_record.data, rid, &old_key_scratch[i]);
        char *new_key = rmdb::build_index_key_into(*binding.meta, new_record.data, rid, &new_key_scratch[i]);
        if (memcmp(old_key, new_key, binding.meta->col_tot_len) != 0) {
            binding.ih->delete_entry(new_key, txn);
        }
    }
}

void release_locks(LockManager *lock_manager, Transaction *txn) {
    if (lock_manager == nullptr || txn == nullptr) {
        return;
    }
    lock_manager->unlock_all(txn);
}

}  // namespace

TransactionDrainGuard::~TransactionDrainGuard() {
    reset();
}

TransactionDrainGuard::TransactionDrainGuard(TransactionDrainGuard &&other) noexcept : manager_(other.manager_) {
    other.manager_ = nullptr;
}

TransactionDrainGuard &TransactionDrainGuard::operator=(TransactionDrainGuard &&other) noexcept {
    if (this != &other) {
        reset();
        manager_ = other.manager_;
        other.manager_ = nullptr;
    }
    return *this;
}

void TransactionDrainGuard::reset() {
    if (manager_ != nullptr) {
        manager_->ReleaseTransactionDrain();
        manager_ = nullptr;
    }
}

Transaction *TransactionManager::begin(Transaction *txn, LogManager *log_manager,
                                       IsolationLevel isolation_level) {
    static const std::vector<lock_data_key_t> kNoIntents;
    return begin(txn, log_manager, isolation_level, kNoIntents);
}

Transaction *TransactionManager::begin(Transaction *txn, LogManager *log_manager,
                                       IsolationLevel isolation_level,
                                       const std::vector<lock_data_key_t> &write_intents) {
    {
        std::unique_lock<std::mutex> admission_lock(lifecycle_state_.admission_mutex);
        lifecycle_state_.admission_cv.wait(admission_lock, [&] { return !lifecycle_state_.admission_blocked; });
        ++lifecycle_state_.active_transaction_count;
    }

    try {
        if (txn == nullptr) {
            txn = new Transaction(lifecycle_state_.next_txn_id++, isolation_level);
        } else {
            txn->set_isolation_level(isolation_level);
        }
        txn->set_state(TransactionState::GROWING);
        txn->set_start_ts(lifecycle_state_.next_timestamp++);
        if (lock_manager_ != nullptr && !write_intents.empty() &&
            !lock_manager_->try_acquire_write_intents(txn, write_intents)) {
            const txn_id_t aborted_txn = txn->get_transaction_id();
            delete txn;
            txn = nullptr;
            throw TransactionAbortException(aborted_txn, AbortReason::DEADLOCK_PREVENTION,
                                            AbortSubReason::RECORD_LOCK_CONFLICT);
        }
        txn->set_read_ts(lifecycle_state_.last_commit_ts.load());
        txn->set_commit_ts(INVALID_TS);
        txn->set_watermark_registered(true);
        txn->set_gc_ready(false);
        txn->set_admission_active(true);
        txn->set_ssi_metadata_released(isolation_level != IsolationLevel::SERIALIZABLE);
        if (txn->watermark_registered()) {
            lifecycle_state_.running_txns.AddTxn(txn->get_read_ts());
        }

        if (log_manager != nullptr) {
            BeginLogRecord log_record(txn->get_transaction_id());
            txn->set_prev_lsn(log_manager->add_log_to_buffer(&log_record));
        }
        transaction_registry_.Insert(txn);
        return txn;
    } catch (...) {
        if (txn != nullptr) {
            if (lock_manager_ != nullptr) lock_manager_->release_write_intents(txn);
            txn->set_admission_active(false);
        }
        CancelTransactionAdmissionReservation();
        throw;
    }
}

Transaction *TransactionManager::begin_read_only(IsolationLevel isolation_level) {
    if (isolation_level != IsolationLevel::SNAPSHOT_ISOLATION) {
        throw InternalError("Lightweight read-only transactions require snapshot isolation");
    }
    {
        std::unique_lock<std::mutex> admission_lock(lifecycle_state_.admission_mutex);
        lifecycle_state_.admission_cv.wait(admission_lock, [&] { return !lifecycle_state_.admission_blocked; });
        ++lifecycle_state_.active_transaction_count;
    }
    Transaction *txn = nullptr;
    try {
        txn = new Transaction(INVALID_TXN_ID, isolation_level);
        timestamp_t read_ts = lifecycle_state_.last_commit_ts.load(std::memory_order_acquire);
        txn->set_state(TransactionState::GROWING);
        txn->set_start_ts(read_ts);
        txn->set_read_ts(read_ts);
        txn->set_commit_ts(INVALID_TS);
        txn->set_lightweight_read_only(true);
        txn->set_watermark_registered(true);
        txn->set_gc_ready(false);
        txn->set_admission_active(true);
        txn->set_ssi_metadata_released(true);
        lifecycle_state_.running_txns.AddTxn(read_ts);
        return txn;
    } catch (...) {
        delete txn;
        CancelTransactionAdmissionReservation();
        throw;
    }
}

void TransactionManager::PromoteToWrite(Transaction *txn, LogManager *log_manager) {
    if (txn == nullptr || !txn->is_lightweight_read_only()) {
        return;
    }
    if (txn->get_isolation_level() != IsolationLevel::SNAPSHOT_ISOLATION ||
        txn->get_state() != TransactionState::GROWING) {
        throw InternalError("Only a growing SI snapshot can be promoted to write");
    }
    txn_id_t txn_id = lifecycle_state_.next_txn_id++;
    lsn_t begin_lsn = INVALID_LSN;
    if (log_manager != nullptr) {
        BeginLogRecord log_record(txn_id);
        begin_lsn = log_manager->add_log_to_buffer(&log_record);
    }
    txn->set_transaction_id(txn_id);
    txn->set_prev_lsn(begin_lsn);
    transaction_registry_.Insert(txn);
    txn->set_lightweight_read_only(false);
}

TransactionDrainGuard TransactionManager::BlockNewTransactionsAndWait() {
    std::unique_lock<std::mutex> admission_lock(lifecycle_state_.admission_mutex);
    lifecycle_state_.admission_cv.wait(admission_lock, [&] { return !lifecycle_state_.admission_blocked; });
    lifecycle_state_.admission_blocked = true;
    lifecycle_state_.admission_cv.wait(admission_lock, [&] { return lifecycle_state_.active_transaction_count == 0; });
    return TransactionDrainGuard(this);
}

TransactionDrainGuard TransactionManager::TryBlockNewTransactionsIfIdle() {
    std::lock_guard<std::mutex> admission_lock(lifecycle_state_.admission_mutex);
    if (lifecycle_state_.admission_blocked || lifecycle_state_.active_transaction_count != 0) {
        return {};
    }
    lifecycle_state_.admission_blocked = true;
    return TransactionDrainGuard(this);
}

TransactionDrainGuard TransactionManager::BlockNewTransactionsAndWaitFor(std::chrono::milliseconds timeout) {
    std::unique_lock<std::mutex> admission_lock(lifecycle_state_.admission_mutex);
    if (lifecycle_state_.admission_blocked) {
        return {};
    }
    lifecycle_state_.admission_blocked = true;
    if (!lifecycle_state_.admission_cv.wait_for(admission_lock, timeout, [&] { return lifecycle_state_.active_transaction_count == 0; })) {
        lifecycle_state_.admission_blocked = false;
        admission_lock.unlock();
        lifecycle_state_.admission_cv.notify_all();
        return {};
    }
    return TransactionDrainGuard(this);
}

size_t TransactionManager::ActiveTransactionCount() const {
    std::lock_guard<std::mutex> admission_lock(lifecycle_state_.admission_mutex);
    return lifecycle_state_.active_transaction_count;
}

void TransactionManager::FinishTransactionAdmission(Transaction *txn) {
    if (txn == nullptr || !txn->admission_active()) {
        return;
    }
    txn->set_admission_active(false);
    CancelTransactionAdmissionReservation();
}

void TransactionManager::CancelTransactionAdmissionReservation() {
    std::lock_guard<std::mutex> admission_lock(lifecycle_state_.admission_mutex);
    if (lifecycle_state_.active_transaction_count == 0) {
        throw InternalError("Transaction admission count underflow");
    }
    --lifecycle_state_.active_transaction_count;
    lifecycle_state_.admission_cv.notify_all();
}

void TransactionManager::ReleaseTransactionDrain() {
    std::lock_guard<std::mutex> admission_lock(lifecycle_state_.admission_mutex);
    lifecycle_state_.admission_blocked = false;
    lifecycle_state_.admission_cv.notify_all();
}

std::vector<CheckpointTxnInfo> TransactionManager::CollectActiveTxnCheckpointInfo(Transaction *exclude_txn) {
    return transaction_registry_.WithAllShared([&](const TransactionRegistry::AllView &transactions) {
        std::vector<CheckpointTxnInfo> active_txns;
        active_txns.reserve(transactions.Size());
        transactions.ForEach([&](txn_id_t txn_id, Transaction *txn) {
            if (txn == nullptr || txn == exclude_txn || txn->get_state() != TransactionState::GROWING) {
                return;
            }
            active_txns.push_back(CheckpointTxnInfo{txn_id, txn->get_prev_lsn()});
        });
        return active_txns;
    });
}

void TransactionManager::commit(Transaction* txn, LogManager* log_manager) {
    if (txn == nullptr) {
        return;
    }
    if (txn->is_lightweight_read_only()) {
        timestamp_t commit_ts = lifecycle_state_.last_commit_ts.load(std::memory_order_acquire);
        txn->set_commit_ts(commit_ts);
        txn->set_state(TransactionState::COMMITTED);
        if (txn->watermark_registered()) {
            lifecycle_state_.running_txns.FinishTxn(txn->get_read_ts(), commit_ts);
            txn->set_watermark_registered(false);
        }
        FinishTransactionAdmission(txn);
        delete txn;
        return;
    }
    bool admission_finished = false;
    ScopeExit completion_guard([&] {
        if (!admission_finished &&
            (txn->get_state() == TransactionState::COMMITTED || txn->get_state() == TransactionState::ABORTED)) {
            FinishTransactionAdmission(txn);
        }
    });
    auto &write_set = txn->get_write_set();
    const bool has_writes = !write_set.empty();

    struct PendingCommitTuple {
        std::string tab_name;
        Rid rid;
        bool is_deleted;
        bool publish_version;
        size_t write_sequence;
    };
    struct PendingCommitSlot {
        slot_offset_t slot;
        bool is_deleted;
        bool publish_version;
    };
    struct CommitPageBatch {
        std::string tab_name;
        page_id_t page_no;
        std::shared_ptr<TableVersionInfo> table_info;
        std::shared_ptr<PageVersionInfo> page_info;
        std::vector<PendingCommitSlot> slots;
    };

    std::vector<PendingCommitTuple> pending_tuples;
    pending_tuples.reserve(write_set.size());
    size_t write_sequence = 0;
    for (auto &write_record : write_set) {
        const std::string &tab_name = write_record.GetTableName();
        const Rid &rid = write_record.GetRid();
        WType write_type = write_record.GetWriteType();
        pending_tuples.push_back(PendingCommitTuple{
            tab_name, rid, write_type == WType::DELETE_TUPLE, write_type != WType::INSERT_TUPLE, write_sequence++});
    }
    std::sort(pending_tuples.begin(), pending_tuples.end(), [](const auto &lhs, const auto &rhs) {
        if (lhs.tab_name != rhs.tab_name) {
            return lhs.tab_name < rhs.tab_name;
        }
        if (lhs.rid.page_no != rhs.rid.page_no) {
            return lhs.rid.page_no < rhs.rid.page_no;
        }
        if (lhs.rid.slot_no != rhs.rid.slot_no) {
            return lhs.rid.slot_no < rhs.rid.slot_no;
        }
        return lhs.write_sequence < rhs.write_sequence;
    });
    size_t compacted_count = 0;
    for (size_t i = 0; i < pending_tuples.size(); ++i) {
        PendingCommitTuple &pending = pending_tuples[i];
        if (compacted_count > 0 && pending_tuples[compacted_count - 1].tab_name == pending.tab_name &&
            pending_tuples[compacted_count - 1].rid == pending.rid) {
            PendingCommitTuple &compacted = pending_tuples[compacted_count - 1];
            compacted.is_deleted = pending.is_deleted;
            compacted.publish_version = compacted.publish_version || pending.publish_version;
            continue;
        }
        if (compacted_count != i) {
            pending_tuples[compacted_count] = std::move(pending);
        }
        ++compacted_count;
    }
    pending_tuples.resize(compacted_count);

    std::vector<CommitPageBatch> page_batches;
    for (const auto &pending : pending_tuples) {
        if (page_batches.empty() || page_batches.back().tab_name != pending.tab_name ||
            page_batches.back().page_no != pending.rid.page_no) {
            auto table_info = GetOrCreateTableVersionInfo(pending.tab_name);
            auto page_info = GetOrCreatePageVersionInfoOnTable(
                table_info, pending.tab_name, pending.rid.page_no);
            page_batches.push_back(CommitPageBatch{
                pending.tab_name, pending.rid.page_no, std::move(table_info), std::move(page_info), {}});
        }
        slot_offset_t slot = static_cast<slot_offset_t>(pending.rid.slot_no);
        if (pending.rid.slot_no < 0 || !page_batches.back().page_info->CanTrackSlot(slot)) {
            throw InternalError("Tuple metadata slot is out of range");
        }
        page_batches.back().slots.push_back(PendingCommitSlot{slot, pending.is_deleted, pending.publish_version});
    }

    // SetTupleMeta lazily allocates per-page arrays.  Perform that allocation
    // before the commit record becomes durable and before taking a publication
    // ticket: a bad_alloc here can still abort normally, whereas one after a
    // ticket would strand every later committer behind the ticket frontier.
    for (auto &batch : page_batches) {
        std::unique_lock<std::shared_mutex> page_lock(batch.page_info->mutex_);
        batch.page_info->EnsureTupleMetaStorage();
    }

    if (log_manager != nullptr && has_writes) {
        CommitLogRecord log_record(txn->get_transaction_id());
        log_record.prev_lsn_ = txn->get_prev_lsn();
        lsn_t commit_lsn = log_manager->add_log_to_buffer(&log_record);
        txn->set_prev_lsn(commit_lsn);
        // Publish tuple metadata only after the commit log is durable.
        log_manager->flush_log_to_disk_until_group(commit_lsn + log_record.log_tot_len_ - 1);
    }

    // A durable commit may prepare its independent page-version batches in
    // parallel.  The ticket frontier keeps the externally visible commit
    // sequence contiguous: readers only advance their snapshot at the short
    // publication step below, after every earlier ticket has prepared.
    uint64_t publish_ticket = 0;
    timestamp_t commit_version = INVALID_TS;
    {
        // Keep the ticket and the logical timestamp paired.  begin/abort may
        // consume timestamp values between commits, but committed versions
        // must still be published in monotonically increasing order.
        std::lock_guard<std::mutex> lock(lifecycle_state_.commit_publish_mutex);
        publish_ticket = lifecycle_state_.next_commit_ticket.fetch_add(1, std::memory_order_relaxed);
        commit_version = lifecycle_state_.next_timestamp++;
    }
    txn->set_commit_ts(commit_version);
    for (auto &batch : page_batches) {
        std::unique_lock<std::shared_mutex> page_lock(batch.page_info->mutex_);
        BumpVisibilityEpoch(batch.page_info);
        for (const auto &[slot, is_deleted, publish_version] : batch.slots) {
            TupleMeta *current_meta = batch.page_info->GetMutableTupleMeta(slot);
            bool had_meta = current_meta != nullptr;
            bool was_uncommitted = had_meta && current_meta->ts_ >= TXN_START_ID;
            bool was_deleted = had_meta && current_meta->is_deleted_;
            if (!had_meta) {
                Rid rid{batch.page_no, static_cast<int>(slot)};
                MarkDirtySlot(batch.table_info, batch.page_info, rid);
                AddActiveMeta(batch.page_info);
            }
            if (was_uncommitted) {
                RemoveUncommittedMeta(batch.page_info);
            }
            if (!was_deleted && is_deleted) {
                AddDeletedMeta(batch.page_info);
            } else if (was_deleted && !is_deleted) {
                RemoveDeletedMeta(batch.page_info);
            }
            batch.page_info->SetTupleMeta(slot, TupleMeta{commit_version, is_deleted});
            if (publish_version) {
                VersionUndoLink *version = batch.page_info->GetMutableVersion(slot);
                if (version == nullptr) {
                    continue;
                }
                version->in_progress_ = false;
            }
        }
        AdvanceMaxCommittedMetaTs(batch.page_info, commit_version);
        BumpVisibilityEpoch(batch.page_info);
    }

    {
        std::unique_lock<std::mutex> lock(lifecycle_state_.commit_publish_mutex);
        lifecycle_state_.commit_publish_cv.wait(lock, [&] {
            return publish_ticket == lifecycle_state_.next_publish_ticket;
        });
        // The transaction remains registry-owned until the later GC hand-off;
        // TransactionState is atomic.  Do not take the registry-wide latch in
        // the visibility publication path: SSI graph edits and GC can safely
        // observe this completed state through their normal registry guards.
        txn->set_state(TransactionState::COMMITTED);
        lifecycle_state_.last_commit_ts.store(commit_version, std::memory_order_release);
        if (txn->watermark_registered()) {
            lifecycle_state_.running_txns.FinishTxn(txn->get_read_ts(), commit_version);
            txn->set_watermark_registered(false);
        }
        ++lifecycle_state_.next_publish_ticket;
    }
    lifecycle_state_.commit_publish_cv.notify_all();

    // Once the durable commit is visible it cannot be rolled back.  Keep the
    // reservation until its index retirement is complete, and make the
    // exceptional path release liveness-critical resources even when index
    // maintenance itself reports an error.
    bool post_publish_resources_released = false;
    ScopeExit post_publish_cleanup([&] {
        if (post_publish_resources_released) {
            return;
        }
        try {
            if (lock_manager_ != nullptr) {
                lock_manager_->release_write_intents(txn);
            }
            release_locks(lock_manager_, txn);
            FinishTransactionAdmission(txn);
            admission_finished = true;
        } catch (...) {
            // A committed transaction must never keep a client handler pinned
            // in a cleanup exception.  The original failure is propagated and
            // recovery remains the authority for any failed index repair.
        }
    });

    for (auto &write_record : write_set) {
        const std::string tab_name = write_record.GetTableName();
        Rid rid = write_record.GetRid();
        if (write_record.GetWriteType() == WType::DELETE_TUPLE) {
            RmRecord &old_record = write_record.GetRecord();
            auto bindings = rmdb::bind_table_indexes(sm_manager_, tab_name, sm_manager_->db_.get_table(tab_name));
            for (const auto &binding : bindings) {
                RecordSnapshotIndexRetirement(tab_name, *binding.meta, rid, txn->get_commit_ts());
            }
            delete_index_entries(sm_manager_, sm_manager_->db_.get_table(tab_name), tab_name, old_record, rid, txn);
        } else if (write_record.GetWriteType() == WType::UPDATE_TUPLE) {
            if (!write_record.IndexKeysChanged()) {
                continue;
            }
            RmRecord &old_record = write_record.GetRecord();
            auto current = sm_manager_->fhs_.at(tab_name)->get_record(rid, nullptr);
            auto bindings = rmdb::bind_table_indexes(sm_manager_, tab_name, sm_manager_->db_.get_table(tab_name));
            std::vector<std::string> old_key_scratch(bindings.size());
            std::vector<std::string> new_key_scratch(bindings.size());
            for (size_t i = 0; i < bindings.size(); ++i) {
                const auto &binding = bindings[i];
                old_key_scratch[i].resize(binding.meta->col_tot_len);
                new_key_scratch[i].resize(binding.meta->col_tot_len);
                char *old_key = rmdb::build_index_key_into(*binding.meta, old_record.data, rid, &old_key_scratch[i]);
                char *new_key = rmdb::build_index_key_into(*binding.meta, current->data, rid, &new_key_scratch[i]);
                if (memcmp(old_key, new_key, binding.meta->col_tot_len) != 0) {
                    RecordSnapshotIndexRetirement(tab_name, *binding.meta, rid, txn->get_commit_ts());
                }
            }
            delete_changed_old_index_entries(sm_manager_, sm_manager_->db_.get_table(tab_name), tab_name,
                                             old_record, *current, rid, txn);
        }
    }

    std::vector<RetiredTuple> retired_tuples;
    retired_tuples.reserve(pending_tuples.size());
    for (const auto &pending : pending_tuples) {
        retired_tuples.push_back(RetiredTuple{pending.tab_name, pending.rid});
    }
    EnqueueRetiredTuples(txn->get_commit_ts(), std::move(retired_tuples));

    txn->clear_write_records();
    if (txn->get_isolation_level() != IsolationLevel::SERIALIZABLE) {
        txn->clear_serializable_state();
        txn->set_ssi_metadata_released(true);
    }
    if (lock_manager_ != nullptr) lock_manager_->release_write_intents(txn);
    release_locks(lock_manager_, txn);
    FinishTransactionAdmission(txn);
    admission_finished = true;
    txn->set_gc_ready(true);
    post_publish_resources_released = true;
    QueueFinishedTransactionForGc(txn);
}

/**
 * @description: 事务的终止（回滚）方法
 * @param {Transaction *} txn 需要回滚的事务
 * @param {LogManager} *log_manager 日志管理器指针
 */
void TransactionManager::abort(Transaction * txn, LogManager *log_manager) {
    if (txn == nullptr) {
        return;
    }
    if (txn->is_lightweight_read_only()) {
        txn->set_state(TransactionState::ABORTED);
        if (txn->watermark_registered()) {
            lifecycle_state_.running_txns.FinishTxn(
                txn->get_read_ts(), lifecycle_state_.last_commit_ts.load(std::memory_order_acquire));
            txn->set_watermark_registered(false);
        }
        FinishTransactionAdmission(txn);
        delete txn;
        return;
    }
    bool admission_finished = false;
    ScopeExit completion_guard([&] {
        if (!admission_finished &&
            (txn->get_state() == TransactionState::COMMITTED || txn->get_state() == TransactionState::ABORTED)) {
            FinishTransactionAdmission(txn);
        }
    });
    struct AbortTableCache {
        TabMeta *tab = nullptr;
        RmFileHandle *fh = nullptr;
        std::vector<rmdb::IndexBinding> index_bindings;
    };
    std::unordered_map<std::string, AbortTableCache> table_cache;
    auto get_table_cache = [&](const std::string &tab_name) -> AbortTableCache & {
        auto cache_iter = table_cache.find(tab_name);
        if (cache_iter != table_cache.end()) {
            return cache_iter->second;
        }
        AbortTableCache cache;
        cache.tab = &sm_manager_->db_.get_table(tab_name);
        cache.fh = sm_manager_->fhs_.at(tab_name).get();
        cache.index_bindings = rmdb::bind_table_indexes(sm_manager_, tab_name, *cache.tab);
        auto inserted = table_cache.emplace(tab_name, std::move(cache));
        return inserted.first->second;
    };
    auto &write_set = txn->get_write_set();
    while (!write_set.empty()) {
        WriteRecord write_record = std::move(write_set.back());
        write_set.pop_back();
        const std::string tab_name = write_record.GetTableName();
        auto &table = get_table_cache(tab_name);
        Rid rid = write_record.GetRid();

        if (write_record.GetWriteType() == WType::INSERT_TUPLE) {
            auto inserted = table.fh->get_record(rid, nullptr);
            delete_index_entries_bound(table.index_bindings, *inserted, rid, txn);
            table.fh->delete_record(rid, nullptr);
            UpdateTupleMeta(tab_name, rid, std::nullopt);
            UpdateVersionLink(tab_name, rid, std::nullopt);
        } else if (write_record.GetWriteType() == WType::DELETE_TUPLE) {
            auto version_link = GetVersionLink(tab_name, rid);
            if (version_link.has_value() && version_link->prev_.IsValid()) {
                auto undo_log = GetUndoLog(version_link->prev_);
                UpdateTupleMeta(tab_name, rid, TupleMeta{undo_log.ts_, undo_log.is_deleted_});
                UpdateVersionLink(tab_name, rid, VersionUndoLink::FromOptionalUndoLink(
                    undo_log.prev_version_.IsValid() ? std::optional<UndoLink>(undo_log.prev_version_) : std::nullopt));
            } else {
                UpdateTupleMeta(tab_name, rid, std::nullopt);
                UpdateVersionLink(tab_name, rid, std::nullopt);
            }
        } else if (write_record.GetWriteType() == WType::UPDATE_TUPLE) {
            RmRecord &old_record = write_record.GetRecord();
            if (write_record.IndexKeysChanged()) {
                auto current = table.fh->get_record(rid, nullptr);
                delete_changed_new_index_entries_bound(table.index_bindings, old_record, *current, rid, txn);
            }
            table.fh->update_record(rid, old_record.data, nullptr);
            auto version_link = GetVersionLink(tab_name, rid);
            if (version_link.has_value() && version_link->prev_.IsValid()) {
                auto undo_log = GetUndoLog(version_link->prev_);
                UpdateTupleMeta(tab_name, rid, TupleMeta{undo_log.ts_, undo_log.is_deleted_});
                UpdateVersionLink(tab_name, rid, VersionUndoLink::FromOptionalUndoLink(
                    undo_log.prev_version_.IsValid() ? std::optional<UndoLink>(undo_log.prev_version_) : std::nullopt));
            } else {
                UpdateTupleMeta(tab_name, rid, std::nullopt);
                UpdateVersionLink(tab_name, rid, std::nullopt);
            }
        }
    }
    auto finish_abort = [&] {
        txn->set_state(TransactionState::ABORTED);
        if (txn->watermark_registered()) {
            lifecycle_state_.running_txns.FinishTxn(
                txn->get_read_ts(), lifecycle_state_.last_commit_ts.load(std::memory_order_acquire));
            txn->set_watermark_registered(false);
        }
    };
    if (txn->get_isolation_level() == IsolationLevel::SERIALIZABLE) {
        transaction_registry_.WithAllExclusive([&](TransactionRegistry::AllView transactions) {
            txn->set_commit_ts(lifecycle_state_.next_timestamp++);
            finish_abort();
            transactions.ForEach([&](txn_id_t, Transaction *other) {
                if (other != nullptr && other != txn) {
                    other->remove_rw_dependency(txn->get_transaction_id());
                }
            });
            txn->clear_serializable_state();
            txn->set_ssi_metadata_released(true);
        });
    } else {
        // SI never participates in the SSI dependency graph. Its state is atomic so
        // checkpoint/SSI/GC readers can observe completion without serializing every
        // hot-path abort on the registry-wide exclusive latch.
        txn->set_commit_ts(INVALID_TS);
        finish_abort();
    }
    // Once the in-memory write set has been undone, do not let an I/O failure
    // retain its locks or an admission slot.  An abort record is an optimisation
    // for recovery; without a durable one the existing BEGIN/DML records remain
    // an uncommitted transaction and recovery will undo them again.
    if (lock_manager_ != nullptr) lock_manager_->release_write_intents(txn);
    release_locks(lock_manager_, txn);
    FinishTransactionAdmission(txn);
    admission_finished = true;

    auto queue_for_gc = [&] {
        txn->set_gc_ready(true);
        QueueFinishedTransactionForGc(txn);
    };
    try {
        if (log_manager != nullptr) {
            AbortLogRecord log_record(txn->get_transaction_id());
            log_record.prev_lsn_ = txn->get_prev_lsn();
            lsn_t abort_lsn = log_manager->add_log_to_buffer(&log_record);
            log_manager->flush_log_to_disk_until_group(abort_lsn + log_record.log_tot_len_ - 1);
        }
    } catch (...) {
        // The transaction is already logically aborted, unlocked and no longer
        // contributes to a checkpoint/reset drain.  Retire the registry entry
        // before propagating the WAL failure to the request layer.
        queue_for_gc();
        throw;
    }
    queue_for_gc();
}
