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
#include "record/rm_file_handle.h"
#include "record/rm_scan.h"
#include "system/sm_manager.h"

std::unordered_map<txn_id_t, Transaction *> TransactionManager::txn_map = {};
std::mutex TransactionManager::mvcc_latch_;
std::unordered_map<std::string, std::map<TxnRidKey, TxnRecord>> TransactionManager::committed_records_ = {};
std::unordered_map<std::string, std::map<TxnRidKey, txn_id_t>> TransactionManager::active_writers_ = {};
std::unordered_map<std::string, std::map<TxnRidKey, timestamp_t>> TransactionManager::last_write_ts_ = {};
std::unordered_map<std::string, std::map<TxnRidKey, TxnRecord>> TransactionManager::last_write_records_ = {};
std::unordered_map<std::string, std::map<TxnRidKey, TxnRecord>> TransactionManager::last_write_old_records_ = {};
std::set<txn_id_t> TransactionManager::aborting_txns_ = {};
std::map<txn_id_t, std::set<txn_id_t>> TransactionManager::rw_edges_ = {};

namespace {
void make_index_key(const IndexMeta &index, const RmRecord &rec, std::vector<char> &key) {
    key.resize(index.col_tot_len);
    int offset = 0;
    for (auto &col : index.cols) {
        memcpy(key.data() + offset, rec.data + col.offset, col.len);
        offset += col.len;
    }
}

void delete_index_entries(SmManager *sm_manager, const std::string &tab_name, const RmRecord &rec, Transaction *txn) {
    TabMeta &tab = sm_manager->db_.get_table(tab_name);
    for (auto &index : tab.indexes) {
        std::vector<char> key;
        make_index_key(index, rec, key);
        auto ih = sm_manager->ihs_.at(sm_manager->get_ix_manager()->get_index_name(tab_name, index.cols)).get();
        ih->delete_entry(key.data(), txn);
    }
}

void insert_index_entries(SmManager *sm_manager, const std::string &tab_name,
                          const RmRecord &rec, const Rid &rid, Transaction *txn) {
    TabMeta &tab = sm_manager->db_.get_table(tab_name);
    for (auto &index : tab.indexes) {
        std::vector<char> key;
        make_index_key(index, rec, key);
        auto ih = sm_manager->ihs_.at(sm_manager->get_ix_manager()->get_index_name(tab_name, index.cols)).get();
        ih->insert_entry(key.data(), rid, txn);
    }
}

bool txn_inserted_record(Transaction *txn, const std::string &tab_name, const TxnRidKey &key) {
    if (txn == nullptr) {
        return false;
    }
    auto ws = txn->get_write_set();
    for (auto write_record : *ws) {
        if (write_record == nullptr || write_record->GetWriteType() != WType::INSERT_TUPLE ||
            write_record->GetTableName() != tab_name) {
            continue;
        }
        auto rid = write_record->GetRid();
        if (key == TxnRidKey{rid.page_no, rid.slot_no}) {
            return true;
        }
    }
    return false;
}

bool eval_mvcc_cond(const ColMeta &col, const char *rec_data, const Condition &cond) {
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
}

bool TransactionManager::record_match_conds(const RmRecord &record, const std::vector<ColMeta> &cols,
                                            const std::vector<Condition> &conds) {
    for (auto &cond : conds) {
        if (!cond.is_rhs_val) {
            continue;
        }
        const ColMeta *col = nullptr;
        for (auto &c : cols) {
            if (c.tab_name == cond.lhs_col.tab_name && c.name == cond.lhs_col.col_name) {
                col = &c;
                break;
            }
        }
        if (col == nullptr || !eval_mvcc_cond(*col, record.data, cond)) {
            return false;
        }
    }
    return true;
}

bool TransactionManager::record_match_index(const RmRecord &lhs, const RmRecord &rhs, const IndexMeta &index) {
    for (auto &col : index.cols) {
        if (memcmp(lhs.data + col.offset, rhs.data + col.offset, col.len) != 0) {
            return false;
        }
    }
    return true;
}

bool TransactionManager::record_match_conflict_key(const RmRecord &lhs, const RmRecord &rhs, const TabMeta &tab) {
    if (!tab.indexes.empty()) {
        for (auto &index : tab.indexes) {
            if (record_match_index(lhs, rhs, index)) {
                return true;
            }
        }
        return false;
    }
    if (tab.cols.empty()) {
        return false;
    }
    auto &col = tab.cols.front();
    return memcmp(lhs.data + col.offset, rhs.data + col.offset, col.len) == 0;
}

void TransactionManager::add_rw_edge(Transaction *stmt_txn, txn_id_t from, txn_id_t to) {
    if (from == to) {
        return;
    }
    auto inserted = rw_edges_[from].insert(to).second;
    if (!inserted) {
        return;
    }
    if (rw_edges_[to].count(from) != 0 && stmt_txn != nullptr) {
        aborting_txns_.insert(stmt_txn->get_transaction_id());
        throw TransactionAbortException(stmt_txn->get_transaction_id(), AbortReason::DEADLOCK_PREVENTION);
    }
}

void TransactionManager::ensure_table_committed_locked(SmManager *sm_manager, const std::string &tab_name) {
    if (committed_records_.count(tab_name) != 0 || sm_manager == nullptr || !sm_manager->db_.is_table(tab_name)) {
        return;
    }
    std::map<TxnRidKey, TxnRecord> records;
    auto fh = sm_manager->fhs_.at(tab_name).get();
    for (RmScan scan(fh); !scan.is_end(); scan.next()) {
        Rid rid = scan.rid();
        auto rec = fh->get_record(rid, nullptr);
        TxnRidKey key{rid.page_no, rid.slot_no};
        auto active_tab = active_writers_.find(tab_name);
        if (active_tab != active_writers_.end()) {
            auto active_it = active_tab->second.find(key);
            if (active_it != active_tab->second.end()) {
                auto txn_it = txn_map.find(active_it->second);
                if (txn_it == txn_map.end() || txn_it->second == nullptr) {
                    continue;
                }
                if (txn_inserted_record(txn_it->second, tab_name, key)) {
                    continue;
                }
                auto old_tab = txn_it->second->get_local_old_records().find(tab_name);
                if (old_tab == txn_it->second->get_local_old_records().end()) {
                    continue;
                }
                auto old_it = old_tab->second.find(key);
                if (old_it == old_tab->second.end() || old_it->second.deleted ||
                    old_it->second.record == nullptr) {
                    continue;
                }
                records[key] = old_it->second;
                continue;
            }
        }
        TxnRecord txn_record;
        txn_record.rid = rid;
        txn_record.record = std::make_shared<RmRecord>(*rec);
        txn_record.deleted = false;
        records[key] = std::move(txn_record);
    }
    auto active_tab = active_writers_.find(tab_name);
    if (active_tab != active_writers_.end()) {
        for (auto &active_entry : active_tab->second) {
            if (records.count(active_entry.first) != 0) {
                continue;
            }
            auto txn_it = txn_map.find(active_entry.second);
            if (txn_it == txn_map.end() || txn_it->second == nullptr) {
                continue;
            }
            if (txn_inserted_record(txn_it->second, tab_name, active_entry.first)) {
                continue;
            }
            auto old_tab = txn_it->second->get_local_old_records().find(tab_name);
            if (old_tab == txn_it->second->get_local_old_records().end()) {
                continue;
            }
            auto old_it = old_tab->second.find(active_entry.first);
            if (old_it == old_tab->second.end() || old_it->second.deleted ||
                old_it->second.record == nullptr) {
                continue;
            }
            records[active_entry.first] = old_it->second;
        }
    }
    committed_records_[tab_name] = std::move(records);
}

std::map<TxnRidKey, TxnRecord> TransactionManager::build_table_snapshot_locked(SmManager *sm_manager,
                                                                               const std::string &tab_name,
                                                                               timestamp_t start_ts) {
    ensure_table_committed_locked(sm_manager, tab_name);
    std::map<TxnRidKey, TxnRecord> records = committed_records_[tab_name];
    auto ts_tab = last_write_ts_.find(tab_name);
    if (ts_tab == last_write_ts_.end()) {
        return records;
    }
    auto old_tab = last_write_old_records_.find(tab_name);
    for (auto &ts_entry : ts_tab->second) {
        if (ts_entry.second <= start_ts) {
            continue;
        }
        if (old_tab != last_write_old_records_.end()) {
            auto old_it = old_tab->second.find(ts_entry.first);
            if (old_it != old_tab->second.end() && old_it->second.record != nullptr && !old_it->second.deleted) {
                records[ts_entry.first] = old_it->second;
                continue;
            }
        }
        records.erase(ts_entry.first);
    }
    return records;
}

void TransactionManager::init_transaction_snapshot(Transaction *txn, SmManager *sm_manager) {
    if (txn == nullptr || !txn->use_mvcc() || sm_manager == nullptr) {
        return;
    }
    std::scoped_lock lock(mvcc_latch_);
    for (auto &tab_name : sm_manager->db_.get_table_names()) {
        if (!txn->has_snapshot(tab_name)) {
            txn->set_snapshot_records(tab_name,
                                      build_table_snapshot_locked(sm_manager, tab_name, txn->get_start_ts()));
        }
    }
}

void TransactionManager::ensure_table_snapshot(Transaction *txn, SmManager *sm_manager, const std::string &tab_name) {
    if (txn == nullptr || !txn->use_mvcc() || txn->has_snapshot(tab_name)) {
        return;
    }
    std::scoped_lock lock(mvcc_latch_);
    txn->set_snapshot_records(tab_name, build_table_snapshot_locked(sm_manager, tab_name, txn->get_start_ts()));
}

bool TransactionManager::can_use_mvcc_index_scan(Transaction *txn, const std::string &tab_name) {
    if (txn == nullptr || !txn->use_mvcc()) {
        return true;
    }
    std::scoped_lock lock(mvcc_latch_);
    txn_id_t txn_id = txn->get_transaction_id();
    auto active_tab = active_writers_.find(tab_name);
    if (active_tab != active_writers_.end()) {
        for (auto &entry : active_tab->second) {
            if (entry.second != txn_id) {
                return false;
            }
        }
    }
    auto ts_tab = last_write_ts_.find(tab_name);
    if (ts_tab != last_write_ts_.end()) {
        for (auto &entry : ts_tab->second) {
            if (entry.second > txn->get_start_ts()) {
                return false;
            }
        }
    }
    return true;
}

bool TransactionManager::get_visible_record_by_rid(Transaction *txn, SmManager *sm_manager,
                                                   const std::string &tab_name, const Rid &rid,
                                                   TxnRecord &record) {
    if (txn == nullptr || !txn->use_mvcc() || sm_manager == nullptr) {
        return false;
    }

    TxnRidKey key{rid.page_no, rid.slot_no};
    {
        std::scoped_lock lock(mvcc_latch_);
        auto local_it = txn->get_local_records().find(tab_name);
        if (local_it != txn->get_local_records().end()) {
            auto rec_it = local_it->second.find(key);
            if (rec_it != local_it->second.end()) {
                if (rec_it->second.deleted || rec_it->second.record == nullptr) {
                    return false;
                }
                record = rec_it->second;
                return true;
            }
        }

        auto active_tab = active_writers_.find(tab_name);
        if (active_tab != active_writers_.end()) {
            auto active_it = active_tab->second.find(key);
            if (active_it != active_tab->second.end() && active_it->second != txn->get_transaction_id()) {
                auto txn_it = txn_map.find(active_it->second);
                if (txn_it == txn_map.end() || txn_it->second == nullptr) {
                    return false;
                }
                auto old_tab = txn_it->second->get_local_old_records().find(tab_name);
                if (old_tab == txn_it->second->get_local_old_records().end()) {
                    return false;
                }
                auto old_it = old_tab->second.find(key);
                if (old_it == old_tab->second.end() || old_it->second.deleted || old_it->second.record == nullptr) {
                    return false;
                }
                record = old_it->second;
                return true;
            }
        }

        auto ts_tab = last_write_ts_.find(tab_name);
        if (ts_tab != last_write_ts_.end()) {
            auto ts_it = ts_tab->second.find(key);
            if (ts_it != ts_tab->second.end() && ts_it->second > txn->get_start_ts()) {
                auto old_tab = last_write_old_records_.find(tab_name);
                if (old_tab == last_write_old_records_.end()) {
                    return false;
                }
                auto old_it = old_tab->second.find(key);
                if (old_it == old_tab->second.end() || old_it->second.deleted || old_it->second.record == nullptr) {
                    return false;
                }
                record = old_it->second;
                return true;
            }
        }
    }

    auto fh = sm_manager->fhs_.at(tab_name).get();
    auto rec = fh->get_record(rid, nullptr);
    record.rid = rid;
    record.record = std::make_shared<RmRecord>(*rec);
    record.deleted = false;
    return true;
}

void TransactionManager::record_write(Transaction *txn, const std::string &tab_name, const Rid &rid,
                                      const RmRecord &record, bool deleted, const RmRecord *old_record) {
    if (txn == nullptr || !txn->use_mvcc()) {
        return;
    }
    std::scoped_lock lock(mvcc_latch_);
    TxnRidKey key{rid.page_no, rid.slot_no};
    active_writers_[tab_name][key] = txn->get_transaction_id();
    if (old_record != nullptr) {
        txn->put_local_old_record(tab_name, rid, *old_record);
    }
    txn->put_local_record(tab_name, rid, record, deleted);
}

bool TransactionManager::should_track_write(Transaction *txn, const std::string &tab_name) {
    if (txn == nullptr || !txn->use_mvcc()) {
        return false;
    }
    if (txn->get_txn_mode()) {
        return true;
    }
    std::scoped_lock lock(mvcc_latch_);
    if (committed_records_.count(tab_name) != 0 || last_write_ts_.count(tab_name) != 0 ||
        last_write_records_.count(tab_name) != 0 || last_write_old_records_.count(tab_name) != 0) {
        return true;
    }
    txn_id_t txn_id = txn->get_transaction_id();
    for (auto &entry : txn_map) {
        Transaction *other = entry.second;
        if (other == nullptr || other->get_transaction_id() == txn_id ||
            other->get_state() == TransactionState::COMMITTED ||
            other->get_state() == TransactionState::ABORTED) {
            continue;
        }
        return true;
    }
    return false;
}

void TransactionManager::check_insert_conflict(Transaction *txn, const std::string &tab_name,
                                               const RmRecord &record, const TabMeta &tab) {
    if (txn == nullptr || !txn->use_mvcc()) {
        return;
    }
    std::scoped_lock lock(mvcc_latch_);

    for (auto &entry : txn_map) {
        Transaction *other = entry.second;
        if (other == nullptr || other == txn || other->get_state() == TransactionState::COMMITTED ||
            other->get_state() == TransactionState::ABORTED) {
            continue;
        }
        auto local_it = other->get_local_records().find(tab_name);
        if (local_it != other->get_local_records().end()) {
            for (auto &record_entry : local_it->second) {
                if (record_entry.second.record == nullptr) {
                    continue;
                }
                if (record_match_conflict_key(record, *record_entry.second.record, tab)) {
                    aborting_txns_.insert(txn->get_transaction_id());
                    throw TransactionAbortException(txn->get_transaction_id(), AbortReason::DEADLOCK_PREVENTION);
                }
            }
        }
        auto old_it = other->get_local_old_records().find(tab_name);
        if (old_it != other->get_local_old_records().end()) {
            for (auto &record_entry : old_it->second) {
                if (record_entry.second.record == nullptr) {
                    continue;
                }
                if (record_match_conflict_key(record, *record_entry.second.record, tab)) {
                    aborting_txns_.insert(txn->get_transaction_id());
                    throw TransactionAbortException(txn->get_transaction_id(), AbortReason::DEADLOCK_PREVENTION);
                }
            }
        }
    }

    auto ts_tab = last_write_ts_.find(tab_name);
    auto rec_tab = last_write_records_.find(tab_name);
    auto old_tab = last_write_old_records_.find(tab_name);
    if (ts_tab == last_write_ts_.end()) {
        return;
    }
    for (auto &ts_entry : ts_tab->second) {
        if (ts_entry.second <= txn->get_start_ts()) {
            continue;
        }
        if (rec_tab != last_write_records_.end()) {
            auto rec_it = rec_tab->second.find(ts_entry.first);
            if (rec_it != rec_tab->second.end() && rec_it->second.record != nullptr &&
                record_match_conflict_key(record, *rec_it->second.record, tab)) {
                aborting_txns_.insert(txn->get_transaction_id());
                throw TransactionAbortException(txn->get_transaction_id(), AbortReason::DEADLOCK_PREVENTION);
            }
        }
        if (old_tab != last_write_old_records_.end()) {
            auto old_rec_it = old_tab->second.find(ts_entry.first);
            if (old_rec_it != old_tab->second.end() && old_rec_it->second.record != nullptr &&
                record_match_conflict_key(record, *old_rec_it->second.record, tab)) {
                aborting_txns_.insert(txn->get_transaction_id());
                throw TransactionAbortException(txn->get_transaction_id(), AbortReason::DEADLOCK_PREVENTION);
            }
        }
    }
}

void TransactionManager::check_write_conflict(Transaction *txn, const std::string &tab_name, const Rid &rid) {
    if (txn == nullptr || !txn->use_mvcc()) {
        return;
    }
    TxnRidKey key{rid.page_no, rid.slot_no};
    std::scoped_lock lock(mvcc_latch_);
    if (aborting_txns_.count(txn->get_transaction_id()) != 0) {
        throw TransactionAbortException(txn->get_transaction_id(), AbortReason::DEADLOCK_PREVENTION);
    }
    auto active_tab = active_writers_.find(tab_name);
    if (active_tab != active_writers_.end()) {
        auto active_it = active_tab->second.find(key);
        if (active_it != active_tab->second.end() && active_it->second != txn->get_transaction_id()) {
            aborting_txns_.insert(txn->get_transaction_id());
            throw TransactionAbortException(txn->get_transaction_id(), AbortReason::DEADLOCK_PREVENTION);
        }
    }

    auto ts_tab = last_write_ts_.find(tab_name);
    if (ts_tab != last_write_ts_.end()) {
        auto ts_it = ts_tab->second.find(key);
        if (ts_it != ts_tab->second.end() && ts_it->second > txn->get_start_ts()) {
            aborting_txns_.insert(txn->get_transaction_id());
            throw TransactionAbortException(txn->get_transaction_id(), AbortReason::DEADLOCK_PREVENTION);
        }
    }
    active_writers_[tab_name][key] = txn->get_transaction_id();
}

void TransactionManager::record_predicate_read(Transaction *txn, const std::string &tab_name,
                                               const std::vector<Condition> &conds,
                                               const std::set<TxnRidKey> &rids,
                                               const std::vector<ColMeta> &cols) {
    if (txn == nullptr || txn->get_isolation_level() != IsolationLevel::SERIALIZABLE) {
        return;
    }
    std::scoped_lock lock(mvcc_latch_);
    TxnPredicateRead read;
    read.tab_name = tab_name;
    read.conds = conds;
    read.rids = rids;
    txn->append_predicate_read(read);

    if (txn_map.empty()) {
        return;
    }
    for (auto &entry : txn_map) {
        Transaction *other = entry.second;
        if (other == nullptr || other == txn || other->get_isolation_level() != IsolationLevel::SERIALIZABLE ||
            other->get_state() == TransactionState::ABORTED) {
            continue;
        }
        bool invisible = other->get_state() != TransactionState::COMMITTED ||
                         other->get_commit_ts() > txn->get_start_ts();
        if (!invisible) {
            continue;
        }
        auto &local_records = other->get_local_records();
        auto local_it = local_records.find(tab_name);
        if (local_it == local_records.end()) {
            continue;
        }
        for (auto &write_entry : local_it->second) {
            if (conds.empty() || rids.count(write_entry.first) != 0 ||
                (write_entry.second.record != nullptr &&
                 record_match_conds(*write_entry.second.record, cols, conds))) {
                add_rw_edge(txn, txn->get_transaction_id(), other->get_transaction_id());
                continue;
            }
        }
    }
}

void TransactionManager::check_serializable_write(Transaction *txn, const std::string &tab_name,
                                                  const Rid &rid, const RmRecord *old_record,
                                                  const RmRecord *new_record,
                                                  const std::vector<ColMeta> &cols) {
    if (txn == nullptr || txn->get_isolation_level() != IsolationLevel::SERIALIZABLE) {
        return;
    }
    std::scoped_lock lock(mvcc_latch_);
    TxnRidKey key{rid.page_no, rid.slot_no};
    for (auto &entry : txn_map) {
        Transaction *reader = entry.second;
        if (reader == nullptr || reader == txn || reader->get_isolation_level() != IsolationLevel::SERIALIZABLE ||
            reader->get_state() == TransactionState::ABORTED) {
            continue;
        }
        for (auto &read : reader->get_predicate_reads()) {
            if (read.tab_name != tab_name) {
                continue;
            }
            bool affects = read.rids.count(key) != 0;
            if (!affects && old_record != nullptr) {
                affects = record_match_conds(*old_record, cols, read.conds);
            }
            if (!affects && new_record != nullptr) {
                affects = record_match_conds(*new_record, cols, read.conds);
            }
            if (affects) {
                add_rw_edge(txn, reader->get_transaction_id(), txn->get_transaction_id());
            }
        }
    }
}

void TransactionManager::clear_table_runtime(const std::string &tab_name) {
    std::scoped_lock lock(mvcc_latch_);
    committed_records_.erase(tab_name);
    active_writers_.erase(tab_name);
    last_write_ts_.erase(tab_name);
    last_write_records_.erase(tab_name);
    last_write_old_records_.erase(tab_name);
    for (auto &entry : txn_map) {
        Transaction *txn = entry.second;
        if (txn == nullptr) {
            continue;
        }
        txn->get_local_records().erase(tab_name);
        txn->get_local_old_records().erase(tab_name);
    }
}

bool TransactionManager::has_active_transaction(txn_id_t ignore_txn_id) {
    for (auto &entry : txn_map) {
        Transaction *txn = entry.second;
        if (txn == nullptr || txn->get_transaction_id() == ignore_txn_id) {
            continue;
        }
        if (txn->get_state() != TransactionState::COMMITTED &&
            txn->get_state() != TransactionState::ABORTED) {
            return true;
        }
    }
    return false;
}

void TransactionManager::cleanup_txn_runtime_locked(Transaction *txn, bool erase_edges) {
    if (txn == nullptr) {
        return;
    }
    aborting_txns_.erase(txn->get_transaction_id());
    for (auto &tab_entry : active_writers_) {
        for (auto it = tab_entry.second.begin(); it != tab_entry.second.end();) {
            if (it->second == txn->get_transaction_id()) {
                it = tab_entry.second.erase(it);
            } else {
                ++it;
            }
        }
    }
    if (erase_edges) {
        rw_edges_.erase(txn->get_transaction_id());
        for (auto &entry : rw_edges_) {
            entry.second.erase(txn->get_transaction_id());
        }
    }
}

/**
 * @description: 事务的开始方法
 * @return {Transaction*} 开始事务的指针
 * @param {Transaction*} txn 事务指针，空指针代表需要创建新事务，否则开始已有事务
 * @param {LogManager*} log_manager 日志管理器指针
 */
Transaction * TransactionManager::begin(Transaction* txn, LogManager* log_manager) {
    // Todo:
    // 1. 判断传入事务参数是否为空指针
    // 2. 如果为空指针，创建新事务
    // 3. 把开始事务加入到全局事务表中
    // 4. 返回当前事务指针
    // 如果需要支持MVCC请在上述过程中添加代码
    // begin只改next_txn_id_/next_timestamp_/txn_map，均由latch_保护（commit也持latch_），
    // 不触碰mvcc_latch_保护的全局结构，无需抢mvcc_latch_
    std::scoped_lock lock(latch_);
    if(txn==nullptr)
        txn = new Transaction(next_txn_id_++);

    txn->set_start_ts(next_timestamp_++);
    txn_map.emplace(txn->get_transaction_id(), txn);
     
    std::cout<< "Transaction begin, txn_id: " << txn->get_transaction_id() << std::endl;
    return txn;
}

void TransactionManager::write_begin_log(Transaction *txn, LogManager *log_manager) {
    if (txn == nullptr || log_manager == nullptr || txn->get_prev_lsn() != INVALID_LSN) {
        return;
    }
    BeginLogRecord begin_log(txn->get_transaction_id());
    log_manager->add_log_to_buffer(&begin_log);
    txn->set_prev_lsn(begin_log.lsn_);
}

/**
 * @description: 事务的提交方法
 * @param {Transaction*} txn 需要提交的事务
 * @param {LogManager*} log_manager 日志管理器指针
 */
void TransactionManager::commit(Transaction* txn, LogManager* log_manager) {
    // Todo:
    // 1. 如果存在未提交的写操作，提交所有的写操作
    // 2. 释放所有锁
    // 3. 释放事务相关资源，eg.锁集
    // 4. 把事务日志刷入磁盘中
    // 5. 更新事务状态
    // 如果需要支持MVCC请在上述过程中添加代码
    std::scoped_lock lock(latch_);
    if(txn==nullptr)
        return;
    bool release_txn = true;
    txn_id_t txn_id = txn->get_transaction_id();

    timestamp_t commit_ts = next_timestamp_++;
    txn->set_commit_ts(commit_ts);
    // 非MVCC事务从不注册active_writers_/rw_edges_/local_records（写入点均有use_mvcc守卫），
    // 跳过MVCC记账与cleanup，避免每次提交抢全局mvcc_latch_
    if (txn->use_mvcc()) {
        std::scoped_lock mvcc_lock(mvcc_latch_);
        for (auto &tab_entry : txn->get_local_records()) {
            bool has_committed_cache = committed_records_.count(tab_entry.first) != 0;
            for (auto &record_entry : tab_entry.second) {
                if (has_committed_cache) {
                    if (record_entry.second.deleted) {
                        committed_records_[tab_entry.first].erase(record_entry.first);
                    } else {
                        committed_records_[tab_entry.first][record_entry.first] = record_entry.second;
                    }
                }
                last_write_ts_[tab_entry.first][record_entry.first] = commit_ts;
                last_write_records_[tab_entry.first][record_entry.first] = record_entry.second;
                auto old_tab = txn->get_local_old_records().find(tab_entry.first);
                if (old_tab != txn->get_local_old_records().end()) {
                    auto old_it = old_tab->second.find(record_entry.first);
                    if (old_it != old_tab->second.end()) {
                        last_write_old_records_[tab_entry.first][record_entry.first] = old_it->second;
                    } else {
                        last_write_old_records_[tab_entry.first].erase(record_entry.first);
                    }
                } else {
                    last_write_old_records_[tab_entry.first].erase(record_entry.first);
                }
            }
        }
        cleanup_txn_runtime_locked(txn, release_txn);
        txn->set_state(TransactionState::COMMITTED);
    } else {
        txn->set_state(TransactionState::COMMITTED);
    }

    auto ws=txn->get_write_set();
    if (log_manager != nullptr) {
        CommitLogRecord commit_log(txn->get_transaction_id(), txn->get_prev_lsn());
        log_manager->add_log_to_buffer(&commit_log);
        txn->set_prev_lsn(commit_log.lsn_);
        log_manager->flush_log_to_disk();
    }

    while(ws->size()>0)
    {
        auto rec=ws->back();
        ws->pop_back();
        delete rec;
    }

    auto locks=txn->get_lock_set();
    std::vector<LockDataId> lock_ids(locks->begin(), locks->end());
    for(auto &lock:lock_ids)
        lock_manager_->unlock(txn, lock);

    ws->clear();
    locks->clear();
    txn->clear_snapshot_records();
    if (release_txn) {
        txn->clear_runtime_records();
        txn_map.erase(txn_id);
        delete txn;
    }

    std::cout<<"Transaction commit, txn_id: "<<txn_id<<std::endl;
}

/**
 * @description: 事务的终止（回滚）方法
 * @param {Transaction *} txn 需要回滚的事务
 * @param {LogManager} *log_manager 日志管理器指针
 */
void TransactionManager::abort(Transaction * txn, LogManager *log_manager) {
    // Todo:
    // 1. 回滚所有写操作
    // 2. 释放所有锁
    // 3. 清空事务相关资源，eg.锁集
    // 4. 把事务日志刷入磁盘中
    // 5. 更新事务状态
    // 如果需要支持MVCC请在上述过程中添加代码
    std::scoped_lock lock(latch_);
    if(txn==nullptr)
        return;
    bool release_txn = true;
    txn_id_t txn_id = txn->get_transaction_id();

    auto ws = txn->get_write_set();
    std::map<std::string, std::set<TxnRidKey>> inserted_records;
    for (auto write_record : *ws) {
        if (write_record == nullptr || write_record->GetWriteType() != WType::INSERT_TUPLE) {
            continue;
        }
        auto rid = write_record->GetRid();
        inserted_records[write_record->GetTableName()].insert({rid.page_no, rid.slot_no});
    }
    // 记录undo触碰的记录页，abort结束后只定向刷这些页（恢复流程跳过带ABORT记录的事务，
    // 磁盘必须反映undo后的状态；索引页无需刷，恢复时rebuild_indexes全量重建）
    std::map<std::string, std::set<int>> touched_pages;
    while(ws->size()>0)
    {
        auto write_record = ws->back();
        ws->pop_back();
        auto tab_name = write_record->GetTableName();
        auto rid = write_record->GetRid();
        TxnRidKey key{rid.page_no, rid.slot_no};
        bool inserted_in_txn = inserted_records[tab_name].count(key) != 0;
        auto fh = sm_manager_->fhs_.at(tab_name).get();
        touched_pages[tab_name].insert(rid.page_no);

        switch(write_record->GetWriteType()) {
            case WType::INSERT_TUPLE:
            {
                if (fh->is_record(rid)) {
                    auto rec = fh->get_record(rid, nullptr);
                    delete_index_entries(sm_manager_, tab_name, *rec, txn);
                    fh->delete_record(rid, nullptr);
                }
                break;
            }
            case WType::DELETE_TUPLE:
            {
                if (inserted_in_txn) {
                    break;
                }
                auto &rec = write_record->GetRecord();
                if (fh->is_record(rid)) {
                    fh->update_record(rid, rec.data, nullptr);
                } else {
                    fh->insert_record(rid, rec.data);
                    insert_index_entries(sm_manager_, tab_name, rec, rid, txn);
                }
                break;
            }
            case WType::UPDATE_TUPLE:
            {
                if (inserted_in_txn) {
                    break;
                }
                auto old_rec = write_record->GetRecord();
                if (fh->is_record(rid)) {
                    auto cur_rec = fh->get_record(rid, nullptr);
                    delete_index_entries(sm_manager_, tab_name, *cur_rec, txn);
                    fh->update_record(rid, old_rec.data, nullptr);
                    insert_index_entries(sm_manager_, tab_name, old_rec, rid, txn);
                } else {
                    fh->insert_record(rid, old_rec.data);
                    insert_index_entries(sm_manager_, tab_name, old_rec, rid, txn);
                }
                break;
            }
        }
        delete write_record;
    }

    if (txn->use_mvcc()) {
        std::scoped_lock mvcc_lock(mvcc_latch_);
        cleanup_txn_runtime_locked(txn, true);
        txn->set_state(TransactionState::ABORTED);
    } else {
        txn->set_state(TransactionState::ABORTED);
    }

    auto locks=txn->get_lock_set();
    std::vector<LockDataId> lock_ids(locks->begin(), locks->end());
    for(auto &lock:lock_ids)
        lock_manager_->unlock(txn, lock);

    ws->clear();
    locks->clear();
    txn->clear_snapshot_records();

    if (log_manager != nullptr) {
        // 先写ABORT日志并刷盘，再flush_db写脏页，保证WAL协议：
        // 若崩溃发生在flush_db之后，恢复时能看到ABORT记录，避免对已撤销事务重复undo
        AbortLogRecord abort_log(txn->get_transaction_id(), txn->get_prev_lsn());
        log_manager->add_log_to_buffer(&abort_log);
        txn->set_prev_lsn(abort_log.lsn_);
        log_manager->flush_log_to_disk();
    }
    // 定向刷盘：只刷本事务undo触碰过的记录页（含file_hdr），
    // 代替原先的全库flush_db，开销从O(全库脏页)降到O(事务足迹)
    if (sm_manager_ != nullptr) {
        for (auto &entry : touched_pages) {
            sm_manager_->flush_table_pages(entry.first, entry.second);
        }
    }
    if (release_txn) {
        txn->clear_runtime_records();
        txn_map.erase(txn_id);
        delete txn;
    }

    std::cout<<"Transaction abort, txn_id: "<<txn_id<<std::endl;
}
