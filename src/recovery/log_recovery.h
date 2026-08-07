#pragma once

#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "log_manager.h"
#include "storage/disk_manager.h"
#include "system/sm_manager.h"

class RecoveryManager {
public:
    RecoveryManager(DiskManager* disk_manager,
                    BufferPoolManager* buffer_pool_manager,
                    SmManager* sm_manager) {
        disk_manager_ = disk_manager;
        buffer_pool_manager_ = buffer_pool_manager;
        sm_manager_ = sm_manager;
    }

    void analyze();
    void redo();
    void undo();

    lsn_t max_lsn() const { return max_lsn_; }
    txn_id_t max_txn_id() const { return max_txn_id_; }

private:
    struct LogMeta {
        std::int64_t offset = 0;
        std::uint32_t length = 0;
        LogType type = LogType::begin;
        txn_id_t tid = INVALID_TXN_ID;
    };

    struct CommittedWriteMeta {
        std::uint64_t record_key = 0;
    };

    std::int64_t read_checkpoint_offset();
    std::shared_ptr<LogRecord> deserialize_log_record(const char *data, std::size_t length);
    std::shared_ptr<LogRecord> read_log_record(const LogMeta &meta);
    void remember_committed_write(const std::string &table_name, const Rid &rid);
    void finalize_committed_writes();
    bool has_committed_write(const std::string &table_name, const Rid &rid) const;
    void rebuild_delete_touched_indexes();
    void finish_recovery();

    std::string table_name_from_log(const char* table_name, size_t table_name_size) {
        return std::string(table_name, table_name_size);
    }

    RmFileHandle* get_table_file(const std::string& table_name) {
        return sm_manager_->fhs_.at(table_name).get();
    }

private:
    DiskManager* disk_manager_;
    BufferPoolManager* buffer_pool_manager_;
    SmManager* sm_manager_;

    std::vector<LogMeta> logs_;

    std::set<txn_id_t> undo_list_;
    std::set<txn_id_t> redo_list_;
    std::set<std::pair<std::string, std::size_t>> delete_touched_indexes_;
    std::unordered_map<std::string, std::uint16_t> recovery_table_ids_;
    std::vector<CommittedWriteMeta> committed_writes_;
    std::int64_t checkpoint_offset_ = 0;
    lsn_t max_lsn_ = INVALID_LSN;
    txn_id_t max_txn_id_ = INVALID_TXN_ID;

};
