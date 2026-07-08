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

#include <fstream>
#include <vector>

int RecoveryManager::get_checkpoint_offset() {
    if (!disk_manager_->is_file(RESTART_FILE_NAME)) {
        return 0;
    }
    std::ifstream ifs(RESTART_FILE_NAME);
    int offset = 0;
    ifs >> offset;
    // 使用||而非&&：文件读取失败或offset无效时均应返回0从头恢复
    if (!ifs.good() || offset < 0) {
        return 0;
    }
    int log_size = disk_manager_->get_file_size(LOG_FILE_NAME);
    if (offset < 0 || offset > log_size) {
        return 0;
    }
    return offset;
}

std::unique_ptr<LogRecord> RecoveryManager::parse_log_record(const char *data) {
    auto log_type = *reinterpret_cast<const LogType *>(data + OFFSET_LOG_TYPE);
    std::unique_ptr<LogRecord> log;
    switch (log_type) {
        case LogType::begin:
            log = std::make_unique<BeginLogRecord>();
            break;
        case LogType::commit:
            log = std::make_unique<CommitLogRecord>();
            break;
        case LogType::ABORT:
            log = std::make_unique<AbortLogRecord>();
            break;
        case LogType::INSERT:
            log = std::make_unique<InsertLogRecord>();
            break;
        case LogType::DELETE:
            log = std::make_unique<DeleteLogRecord>();
            break;
        case LogType::UPDATE:
            log = std::make_unique<UpdateLogRecord>();
            break;
        case LogType::CHECKPOINT:
            log = std::make_unique<CheckpointLogRecord>();
            break;
        default:
            return nullptr;
    }
    log->deserialize(data);
    return log;
}

bool RecoveryManager::is_record(const std::string &tab_name, const Rid &rid) {
    if (!sm_manager_->db_.is_table(tab_name)) {
        return false;
    }
    auto fh = sm_manager_->fhs_.at(tab_name).get();
    if (rid.page_no <= RM_FILE_HDR_PAGE || rid.page_no >= fh->get_file_hdr().num_pages ||
        rid.slot_no < 0 || rid.slot_no >= fh->get_file_hdr().num_records_per_page) {
        return false;
    }
    return fh->is_record(rid);
}

void RecoveryManager::redo_insert(const InsertLogRecord *log) {
    if (!sm_manager_->db_.is_table(log->table_name_)) {
        return;
    }
    auto fh = sm_manager_->fhs_.at(log->table_name_).get();
    if (is_record(log->table_name_, log->rid_)) {
        fh->update_record(log->rid_, log->insert_value_.data, nullptr);
    } else {
        fh->insert_record(log->rid_, log->insert_value_.data);
    }
}

void RecoveryManager::redo_delete(const DeleteLogRecord *log) {
    if (is_record(log->table_name_, log->rid_)) {
        sm_manager_->fhs_.at(log->table_name_)->delete_record(log->rid_, nullptr);
    }
}

void RecoveryManager::redo_update(const UpdateLogRecord *log) {
    if (!sm_manager_->db_.is_table(log->table_name_)) {
        return;
    }
    auto fh = sm_manager_->fhs_.at(log->table_name_).get();
    if (is_record(log->table_name_, log->rid_)) {
        fh->update_record(log->rid_, log->new_value_.data, nullptr);
    } else {
        fh->insert_record(log->rid_, log->new_value_.data);
    }
}

void RecoveryManager::undo_insert(const InsertLogRecord *log) {
    if (is_record(log->table_name_, log->rid_)) {
        sm_manager_->fhs_.at(log->table_name_)->delete_record(log->rid_, nullptr);
    }
}

void RecoveryManager::undo_delete(const DeleteLogRecord *log) {
    if (!sm_manager_->db_.is_table(log->table_name_)) {
        return;
    }
    auto fh = sm_manager_->fhs_.at(log->table_name_).get();
    if (is_record(log->table_name_, log->rid_)) {
        fh->update_record(log->rid_, log->delete_value_.data, nullptr);
    } else {
        fh->insert_record(log->rid_, log->delete_value_.data);
    }
}

void RecoveryManager::undo_update(const UpdateLogRecord *log) {
    if (!sm_manager_->db_.is_table(log->table_name_)) {
        return;
    }
    auto fh = sm_manager_->fhs_.at(log->table_name_).get();
    if (is_record(log->table_name_, log->rid_)) {
        fh->update_record(log->rid_, log->old_value_.data, nullptr);
    } else {
        fh->insert_record(log->rid_, log->old_value_.data);
    }
}

/**
 * @description: analyze阶段，需要获得脏页表（DPT）和未完成的事务列表（ATT）
 */
void RecoveryManager::analyze() {
    logs_.clear();
    committed_txns_.clear();
    active_txns_.clear();

    int offset = get_checkpoint_offset();
    int log_size = disk_manager_->get_file_size(LOG_FILE_NAME);
    while (offset + LOG_HEADER_SIZE <= log_size) {
        char header[LOG_HEADER_SIZE];
        int read_size = disk_manager_->read_log(header, LOG_HEADER_SIZE, offset);
        if (read_size < LOG_HEADER_SIZE) {
            break;
        }
        auto log_tot_len = *reinterpret_cast<uint32_t *>(header + OFFSET_LOG_TOT_LEN);
        if (log_tot_len < LOG_HEADER_SIZE || offset + static_cast<int>(log_tot_len) > log_size ||
            log_tot_len > LOG_BUFFER_SIZE) {
            break;
        }
        std::vector<char> data(log_tot_len);
        memcpy(data.data(), header, LOG_HEADER_SIZE);
        int body_size = static_cast<int>(log_tot_len) - LOG_HEADER_SIZE;
        if (body_size > 0) {
            read_size = disk_manager_->read_log(data.data() + LOG_HEADER_SIZE, body_size,
                                                offset + LOG_HEADER_SIZE);
            if (read_size < body_size) {
                break;
            }
        }
        auto log = parse_log_record(data.data());
        if (log == nullptr) {
            break;
        }

        switch (log->log_type_) {
            case LogType::begin:
                active_txns_.insert(log->log_tid_);
                break;
            case LogType::INSERT:
            case LogType::DELETE:
            case LogType::UPDATE:
                if (committed_txns_.count(log->log_tid_) == 0) {
                    active_txns_.insert(log->log_tid_);
                }
                break;
            case LogType::commit:
                active_txns_.erase(log->log_tid_);
                committed_txns_.insert(log->log_tid_);
                break;
            case LogType::ABORT:
                active_txns_.erase(log->log_tid_);
                break;
            case LogType::CHECKPOINT:
                break;
        }
        logs_.push_back(std::move(log));
        offset += log_tot_len;
    }
    // 保存有效日志末尾偏移，供undo()完成后更新检查点使用
    analyzed_end_offset_ = offset;
}

/**
 * @description: 重做所有未落盘的操作
 */
void RecoveryManager::redo() {
    for (auto &log : logs_) {
        if (committed_txns_.count(log->log_tid_) == 0) {
            continue;
        }
        switch (log->log_type_) {
            case LogType::INSERT:
                redo_insert(static_cast<InsertLogRecord *>(log.get()));
                break;
            case LogType::DELETE:
                redo_delete(static_cast<DeleteLogRecord *>(log.get()));
                break;
            case LogType::UPDATE:
                redo_update(static_cast<UpdateLogRecord *>(log.get()));
                break;
            default:
                break;
        }
    }
}

/**
 * @description: 回滚未完成的事务
 */
void RecoveryManager::undo() {
    for (auto it = logs_.rbegin(); it != logs_.rend(); ++it) {
        auto &log = *it;
        if (active_txns_.count(log->log_tid_) == 0) {
            continue;
        }
        switch (log->log_type_) {
            case LogType::INSERT:
                undo_insert(static_cast<InsertLogRecord *>(log.get()));
                break;
            case LogType::DELETE:
                undo_delete(static_cast<DeleteLogRecord *>(log.get()));
                break;
            case LogType::UPDATE:
                undo_update(static_cast<UpdateLogRecord *>(log.get()));
                break;
            default:
                break;
        }
    }
    sm_manager_->rebuild_indexes();
    sm_manager_->flush_db();
    // 恢复完成后将RESTART_FILE更新到已分析的日志末尾，
    // 防止下次恢复重新处理本次已处理的旧日志记录。
    std::ofstream ofs(RESTART_FILE_NAME);
    ofs << analyzed_end_offset_;
    ofs.flush();
}
