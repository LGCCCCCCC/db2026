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
#include <cstring>
#include "index/ix.h"

// 重启文件名（存储最新检查点之后的扫描起始偏移）
static const std::string CHECKPOINT_FILE = "checkpoint.meta";

// ============================================================
// 辅助函数：根据记录数据向指定索引插入或删除 key
// ============================================================

static void insert_into_indexes(SmManager* sm_manager,
                                 const std::string& tab_name,
                                 const Rid& rid,
                                 const char* rec_data) {
    if (!sm_manager->db_.is_table(tab_name)) return;
    TabMeta& tab = sm_manager->db_.get_table(tab_name);
    for (auto& index : tab.indexes) {
        auto ih_it = sm_manager->ihs_.find(
            sm_manager->get_ix_manager()->get_index_name(tab_name, index.cols));
        if (ih_it == sm_manager->ihs_.end()) continue;
        auto* ih = ih_it->second.get();
        char* key = new char[index.col_tot_len];
        int offset = 0;
        for (int i = 0; i < index.col_num; ++i) {
            memcpy(key + offset, rec_data + index.cols[i].offset, index.cols[i].len);
            offset += index.cols[i].len;
        }
        try { ih->insert_entry(key, rid, nullptr); } catch (...) {}
        delete[] key;
    }
}

static void delete_from_indexes(SmManager* sm_manager,
                                  const std::string& tab_name,
                                  const char* rec_data) {
    if (!sm_manager->db_.is_table(tab_name)) return;
    TabMeta& tab = sm_manager->db_.get_table(tab_name);
    for (auto& index : tab.indexes) {
        auto ih_it = sm_manager->ihs_.find(
            sm_manager->get_ix_manager()->get_index_name(tab_name, index.cols));
        if (ih_it == sm_manager->ihs_.end()) continue;
        auto* ih = ih_it->second.get();
        char* key = new char[index.col_tot_len];
        int offset = 0;
        for (int i = 0; i < index.col_num; ++i) {
            memcpy(key + offset, rec_data + index.cols[i].offset, index.cols[i].len);
            offset += index.cols[i].len;
        }
        try { ih->delete_entry(key, nullptr); } catch (...) {}
        delete[] key;
    }
}

// ============================================================
// analyze 阶段
// ============================================================

/**
 * @description: analyze阶段
 * 从最近检查点（或日志文件开头）开始扫描，确定 redo_list 和 undo_list
 *
 * 静态检查点语义：创建检查点时所有事务均已停止，脏页已全部刷盘。
 * checkpoint.meta 中存储的是 CHECKPOINT 日志记录之后第一条日志的偏移。
 * 因此从该偏移开始扫描时，undo_list 初始为空（无活跃事务）。
 */
void RecoveryManager::analyze() {
    redo_list_.clear();
    undo_list_.clear();
    log_entries_.clear();

    // 检查日志文件是否存在/已打开
    if (disk_manager_->GetLogFd() == -1) {
        return;
    }

    // 尝试从 checkpoint.meta 读取扫描起始偏移
    int start_offset = 0;
    {
        std::ifstream ckpt_in(CHECKPOINT_FILE);
        if (ckpt_in.is_open()) {
            ckpt_in >> start_offset;
            ckpt_in.close();
            std::cerr << "RECOVERY analyze: using checkpoint, start_offset=" << start_offset << std::endl;
        } else {
            std::cerr << "RECOVERY analyze: no checkpoint file, scanning from beginning" << std::endl;
        }
    }

    // 从 start_offset 开始顺序扫描日志文件
    int offset = start_offset;
    char header_buf[LOG_HEADER_SIZE];

    while (true) {
        // 读取日志头
        int bytes_read = disk_manager_->read_log(header_buf, LOG_HEADER_SIZE, offset);
        if (bytes_read < LOG_HEADER_SIZE) break;

        // 反序列化日志头（只用于取 log_type、log_tot_len、log_tid）
        LogRecord header;
        header.deserialize(header_buf);

        // 有效性检查
        if (header.log_tot_len_ < LOG_HEADER_SIZE ||
            header.log_tot_len_ > LOG_BUFFER_SIZE) {
            std::cerr << "RECOVERY analyze: invalid log at offset=" << offset
                      << " tot_len=" << header.log_tot_len_ << ", stopping." << std::endl;
            break;
        }

        switch (header.log_type_) {
            case LogType::begin: {
                undo_list_.insert(header.log_tid_);
                std::cerr << "RECOVERY analyze: BEGIN txn=" << header.log_tid_ << std::endl;
                break;
            }
            case LogType::commit: {
                undo_list_.erase(header.log_tid_);
                redo_list_.insert(header.log_tid_);
                std::cerr << "RECOVERY analyze: COMMIT txn=" << header.log_tid_ << std::endl;
                break;
            }
            case LogType::ABORT: {
                // ABORT 说明该事务在崩溃前已经回滚完成，无需再处理
                undo_list_.erase(header.log_tid_);
                std::cerr << "RECOVERY analyze: ABORT txn=" << header.log_tid_ << std::endl;
                break;
            }
            case LogType::CHECKPOINT: {
                // 扫描过程中遇到 CHECKPOINT 记录，静态检查点下此处不需要特殊处理
                std::cerr << "RECOVERY analyze: CHECKPOINT at offset=" << offset << std::endl;
                break;
            }
            default: {
                // INSERT / DELETE / UPDATE：记录到 log_entries_ 供 redo/undo 使用
                LogEntry entry;
                entry.offset    = offset;
                entry.log_type  = header.log_type_;
                entry.txn_id    = header.log_tid_;
                entry.log_tot_len = header.log_tot_len_;
                log_entries_.push_back(entry);
                std::cerr << "RECOVERY analyze: " << LogTypeStr[header.log_type_]
                          << " txn=" << header.log_tid_
                          << " offset=" << offset << std::endl;
                break;
            }
        }

        offset += header.log_tot_len_;
    }

    std::cerr << "RECOVERY analyze done: redo_list_.size()=" << redo_list_.size()
              << " undo_list_.size()=" << undo_list_.size()
              << " log_entries_.size()=" << log_entries_.size() << std::endl;
}

// ============================================================
// redo 阶段
// ============================================================

/**
 * @description: redo阶段
 * 正向重放 redo_list 中（已提交事务）的所有操作。
 * 同时维护索引，使索引与数据文件保持一致。
 */
void RecoveryManager::redo() {
    for (auto& entry : log_entries_) {
        // 只 redo 已提交事务的操作
        if (redo_list_.find(entry.txn_id) == redo_list_.end()) continue;

        // 读取完整日志记录
        char* log_buf = new char[entry.log_tot_len];
        disk_manager_->read_log(log_buf, entry.log_tot_len, entry.offset);

        try {
            switch (entry.log_type) {
                case LogType::INSERT: {
                    InsertLogRecord log_rec;
                    log_rec.deserialize(log_buf);
                    std::string tab_name(log_rec.table_name_, log_rec.table_name_size_);
                    if (!sm_manager_->db_.is_table(tab_name)) break;

                    auto* fh = sm_manager_->fhs_.at(tab_name).get();
                    // 确保目标页面存在
                    while (log_rec.rid_.page_no >= fh->get_file_hdr().num_pages) {
                        fh->create_new_page_handle();
                    }
                    // 幂等插入：如果该 slot 已有记录就跳过
                    try {
                        fh->insert_record(log_rec.rid_, log_rec.insert_value_.data);
                    } catch (...) {
                        // 已存在则忽略，继续维护索引
                    }
                    // 维护索引
                    insert_into_indexes(sm_manager_, tab_name,
                                        log_rec.rid_, log_rec.insert_value_.data);
                    fh->flush_file_hdr();
                    std::cerr << "RECOVERY redo INSERT txn=" << entry.txn_id << std::endl;
                    break;
                }
                case LogType::DELETE: {
                    DeleteLogRecord log_rec;
                    log_rec.deserialize(log_buf);
                    std::string tab_name(log_rec.table_name_, log_rec.table_name_size_);
                    if (!sm_manager_->db_.is_table(tab_name)) break;

                    auto* fh = sm_manager_->fhs_.at(tab_name).get();
                    // 先删索引，再删记录（幂等：删除不存在的 key 时忽略异常）
                    delete_from_indexes(sm_manager_, tab_name, log_rec.delete_value_.data);
                    try {
                        fh->delete_record(log_rec.rid_, nullptr);
                    } catch (...) {}
                    std::cerr << "RECOVERY redo DELETE txn=" << entry.txn_id << std::endl;
                    break;
                }
                case LogType::UPDATE: {
                    UpdateLogRecord log_rec;
                    log_rec.deserialize(log_buf);
                    std::string tab_name(log_rec.table_name_, log_rec.table_name_size_);
                    if (!sm_manager_->db_.is_table(tab_name)) break;

                    auto* fh = sm_manager_->fhs_.at(tab_name).get();
                    // 删除旧索引 key，更新记录，插入新索引 key
                    delete_from_indexes(sm_manager_, tab_name, log_rec.old_value_.data);
                    try {
                        fh->update_record(log_rec.rid_, log_rec.new_value_.data, nullptr);
                    } catch (...) {}
                    insert_into_indexes(sm_manager_, tab_name,
                                        log_rec.rid_, log_rec.new_value_.data);
                    std::cerr << "RECOVERY redo UPDATE txn=" << entry.txn_id << std::endl;
                    break;
                }
                default:
                    break;
            }
        } catch (std::exception& e) {
            std::cerr << "RECOVERY redo warning: " << e.what() << std::endl;
        }

        delete[] log_buf;
    }
    std::cerr << "RECOVERY redo done." << std::endl;
}

// ============================================================
// undo 阶段
// ============================================================

/**
 * @description: undo阶段
 * 反向撤销 undo_list 中（未提交事务）的所有操作。
 * 同时维护索引，使索引与数据文件保持一致。
 */
void RecoveryManager::undo() {
    // 反向遍历 log_entries_（从最新到最旧）
    for (int i = static_cast<int>(log_entries_.size()) - 1; i >= 0; --i) {
        auto& entry = log_entries_[i];

        // 只 undo 未提交事务的操作
        if (undo_list_.find(entry.txn_id) == undo_list_.end()) continue;

        // 读取完整日志记录
        char* log_buf = new char[entry.log_tot_len];
        disk_manager_->read_log(log_buf, entry.log_tot_len, entry.offset);

        try {
            switch (entry.log_type) {
                case LogType::INSERT: {
                    // undo INSERT = 删除该记录
                    InsertLogRecord log_rec;
                    log_rec.deserialize(log_buf);
                    std::string tab_name(log_rec.table_name_, log_rec.table_name_size_);
                    if (!sm_manager_->db_.is_table(tab_name)) break;

                    auto* fh = sm_manager_->fhs_.at(tab_name).get();
                    // 先删索引，再删记录
                    delete_from_indexes(sm_manager_, tab_name, log_rec.insert_value_.data);
                    try {
                        fh->delete_record(log_rec.rid_, nullptr);
                    } catch (...) {}
                    std::cerr << "RECOVERY undo INSERT txn=" << entry.txn_id << std::endl;
                    break;
                }
                case LogType::DELETE: {
                    // undo DELETE = 重新插入记录
                    DeleteLogRecord log_rec;
                    log_rec.deserialize(log_buf);
                    std::string tab_name(log_rec.table_name_, log_rec.table_name_size_);
                    if (!sm_manager_->db_.is_table(tab_name)) break;

                    auto* fh = sm_manager_->fhs_.at(tab_name).get();
                    // 确保目标页面存在
                    while (log_rec.rid_.page_no >= fh->get_file_hdr().num_pages) {
                        fh->create_new_page_handle();
                    }
                    try {
                        fh->insert_record(log_rec.rid_, log_rec.delete_value_.data);
                    } catch (...) {}
                    // 维护索引
                    insert_into_indexes(sm_manager_, tab_name,
                                        log_rec.rid_, log_rec.delete_value_.data);
                    fh->flush_file_hdr();
                    std::cerr << "RECOVERY undo DELETE txn=" << entry.txn_id << std::endl;
                    break;
                }
                case LogType::UPDATE: {
                    // undo UPDATE = 恢复旧值
                    UpdateLogRecord log_rec;
                    log_rec.deserialize(log_buf);
                    std::string tab_name(log_rec.table_name_, log_rec.table_name_size_);
                    if (!sm_manager_->db_.is_table(tab_name)) break;

                    auto* fh = sm_manager_->fhs_.at(tab_name).get();
                    // 先删新索引 key，恢复旧记录，再插入旧索引 key
                    delete_from_indexes(sm_manager_, tab_name, log_rec.new_value_.data);
                    try {
                        fh->update_record(log_rec.rid_, log_rec.old_value_.data, nullptr);
                    } catch (...) {}
                    insert_into_indexes(sm_manager_, tab_name,
                                        log_rec.rid_, log_rec.old_value_.data);
                    std::cerr << "RECOVERY undo UPDATE txn=" << entry.txn_id << std::endl;
                    break;
                }
                default:
                    break;
            }
        } catch (std::exception& e) {
            std::cerr << "RECOVERY undo warning: " << e.what() << std::endl;
        }

        delete[] log_buf;
    }

    // 清空恢复状态
    log_entries_.clear();
    redo_list_.clear();
    undo_list_.clear();
    std::cerr << "RECOVERY undo done." << std::endl;
}
