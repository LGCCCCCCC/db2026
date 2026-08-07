/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#include "log_recovery.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <malloc.h>
#include <set>
#include <utility>
#include <vector>

#include "execution/execution_defs.h"
#include "record/rm_scan.h"

namespace {

constexpr std::uint32_t kMaxWalRecordBytes = 64 * 1024;
constexpr std::size_t kMaxWalTableNameBytes = 1024;
using RecoveryIndexSet = std::set<std::pair<std::string, std::size_t>>;

template <typename T>
bool read_field(const char *data, std::size_t length, std::size_t *offset, T *value) {
    if (data == nullptr || offset == nullptr || value == nullptr ||
        *offset > length || sizeof(T) > length - *offset) {
        return false;
    }
    memcpy(value, data + *offset, sizeof(T));
    *offset += sizeof(T);
    return true;
}

bool skip_record(const char *data, std::size_t length, std::size_t *offset, int *record_size) {
    int size = 0;
    if (!read_field(data, length, offset, &size) ||
        size <= 0 || size > RM_MAX_RECORD_SIZE ||
        *offset > length || static_cast<std::size_t>(size) > length - *offset) {
        return false;
    }
    *offset += static_cast<std::size_t>(size);
    if (record_size != nullptr) {
        *record_size = size;
    }
    return true;
}

IxIndexHandle *get_index_handle(SmManager *sm_manager, const std::string &tab_name,
                                const IndexMeta &index) {
    auto ix_name = sm_manager->get_ix_manager()->get_index_name(tab_name, index.cols);
    auto ih = sm_manager->ihs_.find(ix_name);
    return ih == sm_manager->ihs_.end() ? nullptr : ih->second.get();
}

std::unique_ptr<RmRecord> physical_record(RmFileHandle *fh, const Rid &rid) {
    if (fh == nullptr) {
        return nullptr;
    }
    try {
        return fh->get_record(rid, nullptr);
    } catch (RecordNotFoundError &) {
        return nullptr;
    } catch (PageNotExistError &) {
        return nullptr;
    }
}

bool same_record(const RmRecord *lhs, const RmRecord *rhs) {
    return lhs != nullptr && rhs != nullptr && lhs->size == rhs->size &&
           memcmp(lhs->data, rhs->data, lhs->size) == 0;
}

std::uint64_t pack_recovery_record_key(std::uint16_t table_id, const Rid &rid) {
    if (rid.page_no < 0 || rid.slot_no < 0 ||
        rid.slot_no > std::numeric_limits<std::uint16_t>::max()) {
        throw InternalError("invalid RID while tracking committed recovery writes");
    }
    return (static_cast<std::uint64_t>(table_id) << 48U) |
           (static_cast<std::uint64_t>(static_cast<std::uint32_t>(rid.page_no)) << 16U) |
           static_cast<std::uint16_t>(rid.slot_no);
}

bool skip_rebuilt_index(const RecoveryIndexSet &rebuild_indexes,
                        const std::string &table_name, std::size_t index_no) {
    return rebuild_indexes.count({table_name, index_no}) != 0;
}

bool same_index_key(const IndexMeta &index, const RmRecord *lhs, const RmRecord *rhs) {
    if (lhs == nullptr || rhs == nullptr) {
        return false;
    }
    auto lhs_key = make_index_key(index, lhs);
    auto rhs_key = make_index_key(index, rhs);
    return memcmp(lhs_key.data(), rhs_key.data(), index.col_tot_len) == 0;
}

void delete_index_entries(SmManager *sm_manager, const TabMeta &tab, const Rid &rid,
                          const RmRecord *rec, const RmRecord *different_from,
                          const RecoveryIndexSet &rebuild_indexes) {
    if (rec == nullptr) {
        return;
    }
    for (std::size_t index_no = 0; index_no < tab.indexes.size(); ++index_no) {
        const auto &index = tab.indexes[index_no];
        if (skip_rebuilt_index(rebuild_indexes, tab.name, index_no) ||
            same_index_key(index, rec, different_from)) {
            continue;
        }
        auto *ih = get_index_handle(sm_manager, tab.name, index);
        if (ih == nullptr) {
            continue;
        }
        auto key = make_index_key(index, rec);
        ih->delete_entry(key.data(), rid, nullptr);
    }
}

void ensure_index_entries(SmManager *sm_manager, RmFileHandle *fh, const TabMeta &tab,
                          const Rid &rid, const RmRecord *rec,
                          const RmRecord *different_from,
                          const RecoveryIndexSet &rebuild_indexes) {
    if (rec == nullptr) {
        return;
    }
    for (std::size_t index_no = 0; index_no < tab.indexes.size(); ++index_no) {
        const auto &index = tab.indexes[index_no];
        if (skip_rebuilt_index(rebuild_indexes, tab.name, index_no) ||
            same_index_key(index, rec, different_from)) {
            continue;
        }
        auto *ih = get_index_handle(sm_manager, tab.name, index);
        if (ih == nullptr) {
            continue;
        }

        auto key = make_index_key(index, rec);
        Rid existing;
        if (ih->get_unique_value(key.data(), &existing, nullptr)) {
            if (rid_equal(existing, rid)) {
                continue;
            }

            // An interrupted index update can leave a key pointing to a slot
            // that has since been reused. Remove only a proven stale pair.
            auto existing_record = physical_record(fh, existing);
            bool existing_owns_key = false;
            if (existing_record != nullptr) {
                auto existing_key = make_index_key(index, existing_record.get());
                existing_owns_key =
                    memcmp(existing_key.data(), key.data(), index.col_tot_len) == 0;
            }
            if (existing_owns_key) {
                throw InternalError("recovery found a duplicate live index key");
            }
            ih->delete_entry(key.data(), existing, nullptr);
        }
        ih->insert_entry(key.data(), rid, nullptr);
    }
}

void restore_record(RmFileHandle *fh, const Rid &rid, const RmRecord &rec) {
    fh->ensure_page_exists(rid.page_no);
    if (physical_record(fh, rid) != nullptr) {
        fh->update_record(rid, rec.data, nullptr);
    } else {
        fh->insert_record(rid, rec.data);
    }
}

}  // namespace

std::int64_t RecoveryManager::read_checkpoint_offset() {
    std::ifstream restart_file(RESTART_FILE_NAME);
    std::int64_t offset = 0;
    if (!restart_file.is_open() || !(restart_file >> offset)) {
        return -1;
    }

    const std::int64_t log_size = disk_manager_->get_file_size(LOG_FILE_NAME);
    if (offset < 0 || log_size < 0 || offset > log_size) {
        return -1;
    }
    return offset;
}

std::shared_ptr<LogRecord> RecoveryManager::deserialize_log_record(const char *data,
                                                                   std::size_t length) {
    if (data == nullptr || length < static_cast<std::size_t>(LOG_HEADER_SIZE) ||
        length > kMaxWalRecordBytes) {
        return nullptr;
    }

    LogType type;
    std::uint32_t declared_length = 0;
    memcpy(&type, data + OFFSET_LOG_TYPE, sizeof(type));
    memcpy(&declared_length, data + OFFSET_LOG_TOT_LEN, sizeof(declared_length));
    if (declared_length != length ||
        type < LogType::UPDATE || type > LogType::CHECKPOINT) {
        return nullptr;
    }

    if (type == LogType::begin || type == LogType::commit ||
        type == LogType::ABORT || type == LogType::CHECKPOINT) {
        if (length != static_cast<std::size_t>(LOG_HEADER_SIZE)) {
            return nullptr;
        }
    } else {
        std::size_t offset = OFFSET_LOG_DATA;
        int old_record_size = 0;
        int new_record_size = 0;
        if (!skip_record(data, length, &offset, &old_record_size)) {
            return nullptr;
        }
        if (type == LogType::UPDATE &&
            !skip_record(data, length, &offset, &new_record_size)) {
            return nullptr;
        }

        Rid rid;
        std::size_t table_name_size = 0;
        if (!read_field(data, length, &offset, &rid) ||
            !read_field(data, length, &offset, &table_name_size) ||
            table_name_size == 0 || table_name_size > kMaxWalTableNameBytes ||
            offset > length || table_name_size != length - offset) {
            return nullptr;
        }

        std::string table_name(data + offset, table_name_size);
        if (!sm_manager_->db_.is_table(table_name)) {
            return nullptr;
        }
        auto *fh = sm_manager_->fhs_.at(table_name).get();
        const auto file_hdr = fh->get_file_hdr();
        if (old_record_size != file_hdr.record_size ||
            (type == LogType::UPDATE && new_record_size != file_hdr.record_size) ||
            rid.page_no <= RM_FILE_HDR_PAGE ||
            rid.slot_no < 0 || rid.slot_no >= file_hdr.num_records_per_page) {
            return nullptr;
        }

        // A durable WAL record may legitimately refer to a newly allocated page
        // that had not reached the heap file before SIGKILL. REDO extends the
        // file with ensure_page_exists(), so the current physical EOF is not a
        // validity boundary for a logged RID.
    }

    std::shared_ptr<LogRecord> rec;
    switch (type) {
        case LogType::begin:
            rec = std::make_shared<BeginLogRecord>();
            break;
        case LogType::commit:
            rec = std::make_shared<CommitLogRecord>();
            break;
        case LogType::ABORT:
            rec = std::make_shared<AbortLogRecord>();
            break;
        case LogType::INSERT:
            rec = std::make_shared<InsertLogRecord>();
            break;
        case LogType::DELETE:
            rec = std::make_shared<DeleteLogRecord>();
            break;
        case LogType::UPDATE:
            rec = std::make_shared<UpdateLogRecord>();
            break;
        case LogType::CHECKPOINT:
            rec = std::make_shared<CheckpointLogRecord>();
            break;
        default:
            return nullptr;
    }

    try {
        rec->deserialize(data);
    } catch (...) {
        return nullptr;
    }
    return rec;
}

std::shared_ptr<LogRecord> RecoveryManager::read_log_record(const LogMeta &meta) {
    if (meta.length < static_cast<std::uint32_t>(LOG_HEADER_SIZE) ||
        meta.length > kMaxWalRecordBytes) {
        throw InternalError("invalid WAL metadata during recovery");
    }
    std::vector<char> buffer(meta.length);
    if (disk_manager_->read_log(buffer.data(), static_cast<int>(buffer.size()), meta.offset) !=
        static_cast<int>(buffer.size())) {
        throw InternalError("WAL changed while recovery was running");
    }
    auto record = deserialize_log_record(buffer.data(), buffer.size());
    if (record == nullptr || record->log_type_ != meta.type || record->log_tid_ != meta.tid) {
        throw InternalError("invalid WAL record during recovery");
    }
    return record;
}

void RecoveryManager::remember_committed_write(const std::string &table_name, const Rid &rid) {
    auto table = recovery_table_ids_.find(table_name);
    if (table == recovery_table_ids_.end()) {
        if (recovery_table_ids_.size() >=
            static_cast<std::size_t>(std::numeric_limits<std::uint16_t>::max())) {
            throw InternalError("too many tables while tracking recovery writes");
        }
        const auto table_id = static_cast<std::uint16_t>(recovery_table_ids_.size() + 1);
        table = recovery_table_ids_.emplace(table_name, table_id).first;
    }
    committed_writes_.push_back({pack_recovery_record_key(table->second, rid)});
}

void RecoveryManager::finalize_committed_writes() {
    std::sort(committed_writes_.begin(), committed_writes_.end(),
              [](const CommittedWriteMeta &lhs, const CommittedWriteMeta &rhs) {
                  return lhs.record_key < rhs.record_key;
              });
    committed_writes_.erase(
        std::unique(committed_writes_.begin(), committed_writes_.end(),
                    [](const CommittedWriteMeta &lhs, const CommittedWriteMeta &rhs) {
                        return lhs.record_key == rhs.record_key;
                    }),
        committed_writes_.end());
}

bool RecoveryManager::has_committed_write(const std::string &table_name, const Rid &rid) const {
    auto table = recovery_table_ids_.find(table_name);
    if (table == recovery_table_ids_.end()) {
        return false;
    }
    const std::uint64_t key = pack_recovery_record_key(table->second, rid);
    auto entry = std::lower_bound(
        committed_writes_.begin(), committed_writes_.end(), key,
        [](const CommittedWriteMeta &candidate, std::uint64_t value) {
            return candidate.record_key < value;
        });
    return entry != committed_writes_.end() && entry->record_key == key;
}

void RecoveryManager::analyze() {
    logs_.clear();
    undo_list_.clear();
    redo_list_.clear();
    delete_touched_indexes_.clear();
    recovery_table_ids_.clear();
    committed_writes_.clear();
    max_lsn_ = INVALID_LSN;
    max_txn_id_ = INVALID_TXN_ID;

    checkpoint_offset_ = read_checkpoint_offset();
    const std::int64_t file_size = disk_manager_->get_file_size(LOG_FILE_NAME);
    if (file_size <= 0) {
        return;
    }

    // The checkpoint gate blocks new transactions and waits for every existing
    // transaction to finish before publishing restart_file. Still verify the
    // persisted pointer and record before treating it as a durable baseline.
    std::int64_t scan_start = 0;
    if (checkpoint_offset_ >= 0 &&
        checkpoint_offset_ <= file_size - LOG_HEADER_SIZE) {
        char checkpoint_header[LOG_HEADER_SIZE] = {};
        const int checkpoint_bytes =
            disk_manager_->read_log(checkpoint_header, LOG_HEADER_SIZE, checkpoint_offset_);
        if (checkpoint_bytes == LOG_HEADER_SIZE) {
            LogType checkpoint_type;
            std::uint32_t checkpoint_length = 0;
            memcpy(&checkpoint_type, checkpoint_header + OFFSET_LOG_TYPE,
                   sizeof(checkpoint_type));
            memcpy(&checkpoint_length, checkpoint_header + OFFSET_LOG_TOT_LEN,
                   sizeof(checkpoint_length));
            if (checkpoint_type == LogType::CHECKPOINT &&
                checkpoint_length == static_cast<std::uint32_t>(LOG_HEADER_SIZE)) {
                auto checkpoint =
                    deserialize_log_record(checkpoint_header, sizeof(checkpoint_header));
                if (checkpoint != nullptr && checkpoint->lsn_ != INVALID_LSN &&
                    checkpoint->log_tid_ == INVALID_TXN_ID &&
                    checkpoint->prev_lsn_ == INVALID_LSN) {
                    scan_start = checkpoint_offset_;
                }
            }
        }
    }

    std::fprintf(stderr,
                 "[RECOVERY-ANALYZE] file_size=%lld checkpoint=%lld scan_start=%lld\n",
                 static_cast<long long>(file_size),
                 static_cast<long long>(checkpoint_offset_),
                 static_cast<long long>(scan_start));

    std::int64_t offset = scan_start;
    bool torn_tail = false;
    const char *torn_tail_reason = nullptr;
    std::vector<char> buffer;
    buffer.reserve(kMaxWalRecordBytes);
    while (offset < file_size) {
        const std::int64_t remaining = file_size - offset;
        if (remaining < LOG_HEADER_SIZE) {
            torn_tail = true;
            torn_tail_reason = "partial header";
            break;
        }

        char header[LOG_HEADER_SIZE] = {};
        if (disk_manager_->read_log(header, LOG_HEADER_SIZE, offset) != LOG_HEADER_SIZE) {
            throw InternalError("failed to read a complete WAL header");
        }

        std::uint32_t log_len = 0;
        memcpy(&log_len, header + OFFSET_LOG_TOT_LEN, sizeof(log_len));
        if (log_len < static_cast<std::uint32_t>(LOG_HEADER_SIZE) ||
            log_len > kMaxWalRecordBytes) {
            throw InternalError("invalid complete WAL record length at offset " +
                                std::to_string(offset));
        }
        if (log_len > static_cast<std::uint64_t>(remaining)) {
            torn_tail = true;
            torn_tail_reason = "partial payload";
            break;
        }

        buffer.resize(log_len);
        if (disk_manager_->read_log(buffer.data(), static_cast<int>(buffer.size()), offset) !=
            static_cast<int>(buffer.size())) {
            throw InternalError("failed to read a complete WAL record");
        }
        auto rec = deserialize_log_record(buffer.data(), buffer.size());
        if (rec == nullptr) {
            throw InternalError("complete WAL record failed validation at offset " +
                                std::to_string(offset));
        }
        if (rec->lsn_ == INVALID_LSN ||
            (max_lsn_ != INVALID_LSN && rec->lsn_ <= max_lsn_)) {
            throw InternalError("non-monotonic complete WAL record at offset " +
                                std::to_string(offset));
        }

        LogMeta meta{offset, log_len, rec->log_type_, rec->log_tid_};
        logs_.push_back(meta);
        const txn_id_t tid = rec->log_tid_;
        if (rec->lsn_ != INVALID_LSN) {
            max_lsn_ = std::max(max_lsn_, rec->lsn_);
        }
        if (tid != INVALID_TXN_ID) {
            max_txn_id_ = std::max(max_txn_id_, tid);
        }
        switch (rec->log_type_) {
            case LogType::begin:
                undo_list_.insert(tid);
                break;
            case LogType::commit:
                undo_list_.erase(tid);
                redo_list_.insert(tid);
                break;
            case LogType::ABORT:
                redo_list_.erase(tid);
                undo_list_.insert(tid);
                break;
            case LogType::INSERT:
            case LogType::UPDATE:
                undo_list_.insert(tid);
                break;
            case LogType::DELETE: {
                undo_list_.insert(tid);
                auto delete_log = std::static_pointer_cast<DeleteLogRecord>(rec);
                const std::string table_name =
                    table_name_from_log(delete_log->table_name_, delete_log->table_name_size_);
                const auto &tab = sm_manager_->db_.get_table(table_name);
                for (std::size_t index_no = 0; index_no < tab.indexes.size(); ++index_no) {
                    delete_touched_indexes_.insert({table_name, index_no});
                }
                break;
            }
            case LogType::CHECKPOINT:
                break;
        }
        offset += log_len;
    }

    if (torn_tail) {
        std::fprintf(stderr,
                     "[RECOVERY-WAL-TAIL] file_size=%lld scan_start=%lld truncate=%lld "
                     "discarded=%lld last_lsn=%lld reason=%s\n",
                     static_cast<long long>(file_size), static_cast<long long>(scan_start),
                     static_cast<long long>(offset),
                     static_cast<long long>(file_size - offset),
                     static_cast<long long>(max_lsn_),
                     torn_tail_reason == nullptr ? "unknown" : torn_tail_reason);
        disk_manager_->truncate_log(offset);
    }
}

void RecoveryManager::redo() {
    const std::size_t committed_dml_count = static_cast<std::size_t>(std::count_if(
        logs_.begin(), logs_.end(), [this](const LogMeta &meta) {
            return redo_list_.count(meta.tid) != 0 &&
                   (meta.type == LogType::INSERT || meta.type == LogType::DELETE ||
                    meta.type == LogType::UPDATE);
        }));
    committed_writes_.reserve(committed_dml_count);

    for (const auto &meta : logs_) {
        if (redo_list_.count(meta.tid) == 0 ||
            (meta.type != LogType::INSERT && meta.type != LogType::DELETE &&
             meta.type != LogType::UPDATE)) {
            continue;
        }

        auto rec = read_log_record(meta);
        if (rec->log_type_ == LogType::INSERT) {
            auto log = std::static_pointer_cast<InsertLogRecord>(rec);
            std::string table_name = table_name_from_log(log->table_name_, log->table_name_size_);
            auto *fh = get_table_file(table_name);
            auto &tab = sm_manager_->db_.get_table(table_name);
            auto current = physical_record(fh, log->rid_);
            if (current != nullptr && !same_record(current.get(), &log->insert_value_)) {
                delete_index_entries(sm_manager_, tab, log->rid_, current.get(),
                                     &log->insert_value_, delete_touched_indexes_);
            }
            restore_record(fh, log->rid_, log->insert_value_);
            ensure_index_entries(sm_manager_, fh, tab, log->rid_, &log->insert_value_,
                                 nullptr, delete_touched_indexes_);
            remember_committed_write(table_name, log->rid_);
        } else if (rec->log_type_ == LogType::DELETE) {
            auto log = std::static_pointer_cast<DeleteLogRecord>(rec);
            std::string table_name = table_name_from_log(log->table_name_, log->table_name_size_);
            auto *fh = get_table_file(table_name);
            auto &tab = sm_manager_->db_.get_table(table_name);
            auto current = physical_record(fh, log->rid_);
            delete_index_entries(sm_manager_, tab, log->rid_, &log->delete_value_,
                                 nullptr, delete_touched_indexes_);
            delete_index_entries(sm_manager_, tab, log->rid_, current.get(),
                                 nullptr, delete_touched_indexes_);
            if (current != nullptr) {
                fh->delete_record(log->rid_, nullptr);
            }
            remember_committed_write(table_name, log->rid_);
        } else {
            auto log = std::static_pointer_cast<UpdateLogRecord>(rec);
            std::string table_name = table_name_from_log(log->table_name_, log->table_name_size_);
            auto *fh = get_table_file(table_name);
            auto &tab = sm_manager_->db_.get_table(table_name);
            auto current = physical_record(fh, log->rid_);
            delete_index_entries(sm_manager_, tab, log->rid_, &log->old_value_,
                                 &log->new_value_, delete_touched_indexes_);
            delete_index_entries(sm_manager_, tab, log->rid_, current.get(),
                                 &log->new_value_, delete_touched_indexes_);
            restore_record(fh, log->rid_, log->new_value_);
            ensure_index_entries(sm_manager_, fh, tab, log->rid_, &log->new_value_,
                                 &log->old_value_, delete_touched_indexes_);
            remember_committed_write(table_name, log->rid_);
        }
    }
    finalize_committed_writes();
}

void RecoveryManager::rebuild_delete_touched_indexes() {
    auto *ix_manager = sm_manager_->get_ix_manager();
    for (const auto &[table_name, index_no] : delete_touched_indexes_) {
        auto &tab = sm_manager_->db_.get_table(table_name);
        if (index_no >= tab.indexes.size()) {
            throw InternalError("recovery index metadata changed during rebuild");
        }

        const IndexMeta index = tab.indexes[index_no];
        const std::string index_name =
            ix_manager->get_index_name(table_name, index.cols);
        // Keep the temporary basename shorter than every valid target index
        // name. Rebuilds run sequentially during startup, so one reserved
        // hidden basename is sufficient and cannot collide with a SQL table.
        const std::string temporary_table_name = ".";
        const std::string temporary_index_name =
            ix_manager->get_index_name(temporary_table_name, index.cols);

        if (ix_manager->exists(temporary_table_name, index.cols)) {
            ix_manager->destroy_index(temporary_table_name, index.cols);
        }
        ix_manager->create_index(temporary_table_name, index.cols);
        auto rebuilt = ix_manager->open_index(temporary_table_name, index.cols);

        std::uint64_t row_count = 0;
        try {
            auto *fh = get_table_file(table_name);
            std::vector<char> key(index.col_tot_len);
            for (RmScan scan(fh); !scan.is_end(); scan.next()) {
                auto record = fh->get_record(scan.rid(), nullptr);
                int key_offset = 0;
                for (const auto &column : index.cols) {
                    memcpy(key.data() + key_offset,
                           record->data + column.offset, column.len);
                    key_offset += column.len;
                }
                rebuilt->insert_entry(key.data(), scan.rid(), nullptr);
                ++row_count;
            }
            ix_manager->close_index(rebuilt.get());
            rebuilt.reset();
        } catch (...) {
            if (rebuilt != nullptr) {
                try {
                    ix_manager->close_index(rebuilt.get());
                } catch (...) {
                }
                rebuilt.reset();
            }
            try {
                if (ix_manager->exists(temporary_table_name, index.cols)) {
                    ix_manager->destroy_index(temporary_table_name, index.cols);
                }
            } catch (...) {
            }
            throw;
        }

        auto current = sm_manager_->ihs_.find(index_name);
        if (current == sm_manager_->ihs_.end()) {
            throw InternalError("recovery index handle missing during rebuild");
        }
        ix_manager->close_index(current->second.get());
        sm_manager_->ihs_.erase(current);

        if (std::rename(temporary_index_name.c_str(), index_name.c_str()) != 0) {
            // Keep the database usable if the atomic replacement itself
            // fails; the old index file is still present.
            sm_manager_->ihs_[index_name] =
                ix_manager->open_index(table_name, index.cols);
            throw UnixError();
        }
        disk_manager_->sync_directory(".");
        sm_manager_->ihs_[index_name] =
            ix_manager->open_index(table_name, index.cols);

        std::fprintf(stderr,
                     "[RECOVERY-INDEX-REBUILD] table=%s index=%s rows=%llu\n",
                     table_name.c_str(), index_name.c_str(),
                     static_cast<unsigned long long>(row_count));
        malloc_trim(0);
    }
}

void RecoveryManager::undo() {
    for (auto it = logs_.rbegin(); it != logs_.rend(); ++it) {
        if (undo_list_.count(it->tid) == 0 ||
            (it->type != LogType::INSERT && it->type != LogType::DELETE &&
             it->type != LogType::UPDATE)) {
            continue;
        }

        auto rec = read_log_record(*it);
        if (rec->log_type_ == LogType::INSERT) {
            auto log = std::static_pointer_cast<InsertLogRecord>(rec);
            std::string table_name =
                table_name_from_log(log->table_name_, log->table_name_size_);
            auto *fh = get_table_file(table_name);
            auto &tab = sm_manager_->db_.get_table(table_name);
            auto current = physical_record(fh, log->rid_);
            if (has_committed_write(table_name, log->rid_)) {
                continue;
            }
            delete_index_entries(sm_manager_, tab, log->rid_, &log->insert_value_,
                                 nullptr, delete_touched_indexes_);
            if (same_record(current.get(), &log->insert_value_)) {
                delete_index_entries(sm_manager_, tab, log->rid_, current.get(),
                                     nullptr, delete_touched_indexes_);
                fh->delete_record(log->rid_, nullptr);
            }
        } else if (rec->log_type_ == LogType::DELETE) {
            auto log = std::static_pointer_cast<DeleteLogRecord>(rec);
            std::string table_name =
                table_name_from_log(log->table_name_, log->table_name_size_);
            auto *fh = get_table_file(table_name);
            auto &tab = sm_manager_->db_.get_table(table_name);
            auto current = physical_record(fh, log->rid_);
            if (has_committed_write(table_name, log->rid_)) {
                continue;
            }
            delete_index_entries(sm_manager_, tab, log->rid_, current.get(),
                                 &log->delete_value_, delete_touched_indexes_);
            restore_record(fh, log->rid_, log->delete_value_);
            ensure_index_entries(sm_manager_, fh, tab, log->rid_, &log->delete_value_,
                                 nullptr, delete_touched_indexes_);
        } else if (rec->log_type_ == LogType::UPDATE) {
            auto log = std::static_pointer_cast<UpdateLogRecord>(rec);
            std::string table_name =
                table_name_from_log(log->table_name_, log->table_name_size_);
            auto *fh = get_table_file(table_name);
            auto &tab = sm_manager_->db_.get_table(table_name);
            auto current = physical_record(fh, log->rid_);
            if (has_committed_write(table_name, log->rid_)) {
                continue;
            }
            delete_index_entries(sm_manager_, tab, log->rid_, &log->new_value_,
                                 &log->old_value_, delete_touched_indexes_);
            delete_index_entries(sm_manager_, tab, log->rid_, current.get(),
                                 &log->old_value_, delete_touched_indexes_);
            restore_record(fh, log->rid_, log->old_value_);
            ensure_index_entries(sm_manager_, fh, tab, log->rid_, &log->old_value_,
                                 &log->new_value_, delete_touched_indexes_);
        }
    }
    finish_recovery();
}

void RecoveryManager::finish_recovery() {
    rebuild_delete_touched_indexes();

    for (auto &entry : sm_manager_->fhs_) {
        buffer_pool_manager_->flush_all_pages(entry.second->GetFd());
        entry.second->flush_file_hdr();
        disk_manager_->sync_file(entry.second->GetFd());
    }
    for (auto &entry : sm_manager_->ihs_) {
        buffer_pool_manager_->flush_all_pages(entry.second->GetFd());
        entry.second->flush_file_hdr();
        disk_manager_->sync_file(entry.second->GetFd());
    }

    std::vector<LogMeta>().swap(logs_);
    undo_list_.clear();
    redo_list_.clear();
    delete_touched_indexes_.clear();
    recovery_table_ids_.clear();
    std::vector<CommittedWriteMeta>().swap(committed_writes_);
    malloc_trim(0);
}
