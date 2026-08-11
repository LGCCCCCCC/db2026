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

#include "serializable_metadata_retention.h"
#include "transaction_page_state.h"

#include <algorithm>
#include <vector>

namespace {

constexpr size_t kTxnGcBatchLimit = 512;
constexpr size_t kRetiredTupleGcBatchLimit = 4096;

using rmdb::transaction_page_state::BumpVisibilityEpoch;
using rmdb::transaction_page_state::ClearDirtySlotIfEmpty;
using rmdb::transaction_page_state::RemoveActiveMeta;
using rmdb::transaction_page_state::RemoveDeletedMeta;
using rmdb::transaction_page_state::RemoveVersionLink;
using rmdb::atomic_counter::DecrementPositive;
using rmdb::atomic_counter::Increment;

}  // namespace

void TransactionManager::EnqueueRetiredTuples(timestamp_t commit_ts, std::vector<RetiredTuple> tuples) {
    if (tuples.empty()) {
        return;
    }
    RetiredTransaction retired{commit_ts, std::move(tuples)};
    const size_t tuple_count = retired.tuples.size();
    std::lock_guard<std::mutex> gc_lock(gc_state_.queue_mutex);
    auto insert_pos = std::upper_bound(
        gc_state_.retired_batches.begin(), gc_state_.retired_batches.end(), commit_ts,
        [](timestamp_t ts, const RetiredTransaction &entry) { return ts < entry.commit_ts; });
    gc_state_.retired_batches.insert(insert_pos, std::move(retired));
    Increment(gc_state_.retired_tuple_count, tuple_count, std::memory_order_release);
}

bool TransactionManager::ReclaimRetiredTuple(timestamp_t commit_ts, const RetiredTuple &retired) {
    auto table_info = GetTableVersionInfo(retired.tab_name);
    if (table_info == nullptr) {
        return true;
    }
    auto page_info = GetPageVersionInfoOnTable(table_info, retired.rid.page_no);
    if (page_info == nullptr) {
        return true;
    }

    if (retired.rid.slot_no < 0) {
        return true;
    }
    const slot_offset_t slot = static_cast<slot_offset_t>(retired.rid.slot_no);

    UndoLink released_link{};
    auto clear_retired_state = [&](const VersionUndoLink *stored_version, bool is_deleted) {
        BumpVisibilityEpoch(page_info);
        page_info->ClearTupleMeta(slot);
        RemoveActiveMeta(page_info);
        if (is_deleted) {
            RemoveDeletedMeta(page_info);
        }

        if (stored_version != nullptr) {
            released_link = stored_version->prev_;
            page_info->ClearVersion(slot);
            RemoveVersionLink(page_info);
        }
        ClearDirtySlotIfEmpty(table_info, page_info, retired.rid);
        page_info->ReleaseTupleMetaStorageIfEmpty();
        page_info->ReleaseVersionStorageIfEmpty();
        BumpVisibilityEpoch(page_info);
    };

    bool needs_physical_delete = false;
    {
        std::unique_lock<std::shared_mutex> page_lock(page_info->mutex_);
        const TupleMeta *stored_meta = page_info->GetTupleMeta(slot);
        if (stored_meta == nullptr || stored_meta->ts_ != commit_ts || stored_meta->ts_ >= TXN_START_ID) {
            return true;
        }

        const VersionUndoLink *stored_version = page_info->GetVersion(slot);
        if (stored_version != nullptr && stored_version->in_progress_) {
            return false;
        }

        needs_physical_delete = stored_meta->is_deleted_;
        if (!needs_physical_delete) {
            clear_retired_state(stored_version, false);
        }
    }

    if (needs_physical_delete) {
        // Deleting the heap slot cannot be made atomic with the metadata recheck by
        // dropping page_info->mutex_: another transaction may reuse the RID in that
        // window.  It also cannot wait for the heap write latch while holding the
        // metadata latch because visibility readers take those latches in the reverse
        // order. Reclaim physical storage only at an idle admission boundary; busy
        // workloads leave the tombstone for WAL maintenance to drain as a batch.
        auto drain_guard = TryBlockNewTransactionsIfIdle();
        if (!drain_guard) {
            // Keep the committed DELETE metadata as the authoritative tombstone.
            // WAL reset and clean shutdown already scan and physicalize these rows
            // under a full admission drain, so this retired-queue entry need not be
            // retried on every subsequent commit.
            return true;
        }

        // Visibility readers keep the heap page read-latched while consulting this page's
        // metadata. Never invert that order by waiting for the heap write latch while holding
        // page_info->mutex_: it deadlocks readers and prevents index reader epochs from draining.
        if (sm_manager_ != nullptr) {
            auto fh_iter = sm_manager_->fhs_.find(retired.tab_name);
            if (fh_iter != sm_manager_->fhs_.end() && fh_iter->second != nullptr) {
                try {
                    if (fh_iter->second->is_record(retired.rid)) {
                        // The logical DELETE and its commit record are durable before the tuple is retired.
                        fh_iter->second->delete_record(retired.rid, nullptr);
                    }
                } catch (...) {
                    return false;
                }
            }
        }

        std::unique_lock<std::shared_mutex> page_lock(page_info->mutex_);
        const TupleMeta *stored_meta = page_info->GetTupleMeta(slot);
        if (stored_meta == nullptr || stored_meta->ts_ != commit_ts || stored_meta->ts_ >= TXN_START_ID ||
            !stored_meta->is_deleted_) {
            throw InternalError("Retired tuple metadata changed during physical reclamation");
        }
        const VersionUndoLink *stored_version = page_info->GetVersion(slot);
        if (stored_version != nullptr && stored_version->in_progress_) {
            throw InternalError("Retired tuple became active during physical reclamation");
        }
        clear_retired_state(stored_version, true);
    }

    if (released_link.IsValid()) {
        ReleaseUndoReference(released_link);
    }
    return true;
}

void TransactionManager::QueueFinishedTransactionForGc(Transaction *txn) {
    if (txn == nullptr) {
        return;
    }
    if (!txn->gc_ready() ||
        (txn->get_state() != TransactionState::COMMITTED &&
         txn->get_state() != TransactionState::ABORTED)) {
        return;
    }
    {
        std::lock_guard<std::mutex> gc_lock(gc_state_.queue_mutex);
        gc_state_.finished_transactions.push_back(txn->get_transaction_id());
    }
    GarbageCollection();
}

void TransactionManager::GarbageCollectFinishedTransactions() {
    std::deque<txn_id_t> candidates;
    {
        std::lock_guard<std::mutex> gc_lock(gc_state_.queue_mutex);
        size_t attempts = std::min(gc_state_.finished_transactions.size(), kTxnGcBatchLimit);
        for (size_t i = 0; i < attempts; ++i) {
            candidates.push_back(gc_state_.finished_transactions.front());
            gc_state_.finished_transactions.pop_front();
        }
    }
    if (candidates.empty()) {
        return;
    }

    std::vector<Transaction *> releasable;
    std::deque<txn_id_t> retry;
    transaction_registry_.WithAllExclusive([&](TransactionRegistry::AllView transactions) {
        SerializableMetadataRetention ssi_retention(transactions);

        while (!candidates.empty()) {
            txn_id_t txn_id = candidates.front();
            candidates.pop_front();

            auto *txn = transactions.Find(txn_id);
            if (txn == nullptr) {
                continue;
            }
            if (!txn->gc_ready() ||
                (txn->get_state() != TransactionState::COMMITTED &&
                 txn->get_state() != TransactionState::ABORTED)) {
                continue;
            }

            if (txn->GetUndoReferenceCount() == 0 && txn->GetUndoLogNum() > 0) {
                auto undo_logs = txn->TakeUndoLogs();
                for (const auto &undo_log : undo_logs) {
                    const UndoLink &predecessor = undo_log.prev_version_;
                    if (!predecessor.IsValid() || predecessor.prev_txn_ == txn_id) {
                        continue;
                    }
                    auto *predecessor_txn = transactions.Find(predecessor.prev_txn_);
                    if (predecessor_txn == nullptr) {
                        throw InternalError("Undo predecessor transaction is missing during GC");
                    }
                    predecessor_txn->ReleaseUndoReference();
                }
            }

            ssi_retention.ReleaseIfSafe(txn_id, txn, transactions);

            bool undo_released = txn->GetUndoReferenceCount() == 0 && txn->GetUndoLogNum() == 0;
            if (undo_released && txn->ssi_metadata_released()) {
                releasable.push_back(txn);
                transactions.Erase(txn_id);
            } else {
                retry.push_back(txn_id);
            }
        }
    });

    if (!retry.empty()) {
        std::lock_guard<std::mutex> gc_lock(gc_state_.queue_mutex);
        while (!retry.empty()) {
            gc_state_.finished_transactions.push_back(retry.front());
            retry.pop_front();
        }
    }

    for (auto *txn : releasable) {
        delete txn;
    }
}

void TransactionManager::GarbageCollection() {
    std::unique_lock<std::mutex> run_lock(gc_state_.run_mutex, std::try_to_lock);
    if (!run_lock.owns_lock()) {
        return;
    }

    const timestamp_t watermark = GetWatermark();
    snapshot_index_history_.Purge(watermark);
    std::vector<RetiredTransaction> ready;
    size_t ready_tuple_count = 0;
    {
        std::lock_guard<std::mutex> gc_lock(gc_state_.queue_mutex);
        while (!gc_state_.retired_batches.empty() &&
               gc_state_.retired_batches.front().commit_ts <= watermark) {
            size_t next_count = gc_state_.retired_batches.front().tuples.size();
            if (!ready.empty() && ready_tuple_count + next_count > kRetiredTupleGcBatchLimit) {
                break;
            }
            ready_tuple_count += next_count;
            ready.push_back(std::move(gc_state_.retired_batches.front()));
            gc_state_.retired_batches.pop_front();
            DecrementPositive(gc_state_.retired_tuple_count, "Retired tuple count", next_count,
                              std::memory_order_release, std::memory_order_relaxed);
        }
    }

    std::vector<RetiredTransaction> retry;
    for (auto &retired_txn : ready) {
        RetiredTransaction failed{retired_txn.commit_ts, {}};
        for (const auto &retired : retired_txn.tuples) {
            if (!ReclaimRetiredTuple(retired_txn.commit_ts, retired)) {
                failed.tuples.push_back(retired);
            }
        }
        if (!failed.tuples.empty()) {
            retry.push_back(std::move(failed));
        }
    }
    for (auto &failed : retry) {
        EnqueueRetiredTuples(failed.commit_ts, std::move(failed.tuples));
    }

    GarbageCollectFinishedTransactions();
}

void TransactionManager::PhysicalizeCommittedDeletes() {
    if (sm_manager_ == nullptr) {
        return;
    }

    std::vector<std::pair<std::string, std::shared_ptr<TableVersionInfo>>> tables;
    {
        std::shared_lock<std::shared_mutex> version_lock(version_state_.mutex);
        tables.reserve(version_state_.tables.size());
        for (const auto &table_entry : version_state_.tables) {
            if (table_entry.second != nullptr) {
                tables.push_back(table_entry);
            }
        }
    }

    std::vector<std::pair<std::string, Rid>> deletes;
    for (const auto &table_entry : tables) {
        const auto &tab_name = table_entry.first;
        const auto &table_info = table_entry.second;
        std::shared_lock<std::shared_mutex> table_lock(table_info->mutex_);
        for (const auto &page_entry : table_info->pages_) {
            auto page_info = page_entry.second;
            if (page_info == nullptr) {
                continue;
            }
            std::shared_lock<std::shared_mutex> page_lock(page_info->mutex_);
            for (slot_offset_t slot = 0; slot < page_info->slot_count_; ++slot) {
                const TupleMeta *meta = page_info->GetTupleMeta(slot);
                if (meta != nullptr && meta->is_deleted_ && meta->ts_ < TXN_START_ID) {
                    deletes.push_back({tab_name, Rid{page_entry.first, static_cast<int>(slot)}});
                }
            }
        }
    }

    for (const auto &entry : deletes) {
        const std::string &tab_name = entry.first;
        Rid rid = entry.second;
        auto fh_iter = sm_manager_->fhs_.find(tab_name);
        if (fh_iter == sm_manager_->fhs_.end() || fh_iter->second == nullptr) {
            throw InternalError("Cannot physicalize DELETE for unopened table " + tab_name);
        }
        if (fh_iter->second->is_record(rid)) {
            fh_iter->second->delete_record(rid, nullptr);
        }
        UpdateTupleMeta(tab_name, rid, std::nullopt);
        UpdateVersionLink(tab_name, rid, std::nullopt);
    }
}
