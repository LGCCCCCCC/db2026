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

// 重启文件名（存储最新检查点位置）
static const std::string CHECKPOINT_FILE = "checkpoint.meta";

/**
 * @description: analyze阶段
 * 从最近检查点（或日志文件开头）开始扫描，确定 redo_list 和 undo_list
 */
void RecoveryManager::analyze() {
    redo_list_.clear();
    undo_list_.clear();
    log_entries_.clear();
    
    // 检查日志文件是否存在
    if (disk_manager_->GetLogFd() == -1) {
        return;  // 没有日志文件，不需要恢复
    }
    
    // 尝试读取检查点位置
    int start_offset = 0;
    std::ifstream checkpoint_file(CHECKPOINT_FILE);
    if (checkpoint_file.is_open()) {
        checkpoint_file >> start_offset;
        checkpoint_file.close();
    }
    
    // 从 start_offset 开始扫描日志
    int offset = start_offset;
    char header_buf[LOG_HEADER_SIZE];
    
    while (true) {
        // 读取日志头
        int bytes_read = disk_manager_->read_log(header_buf, LOG_HEADER_SIZE, offset);
        if (bytes_read < LOG_HEADER_SIZE) break;
        
        // 解析日志头
        LogRecord header;
        header.deserialize(header_buf);
        
        // 检查日志是否有效（log_tot_len 合理）
        if (header.log_tot_len_ == 0 || header.log_tot_len_ > LOG_BUFFER_SIZE) break;
        
        // 读取完整日志记录
        char* log_buf = new char[header.log_tot_len_];
        bytes_read = disk_manager_->read_log(log_buf, header.log_tot_len_, offset);
        if (bytes_read < (int)header.log_tot_len_) {
            delete[] log_buf;
            break;
        }
        
        // 根据日志类型处理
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
                undo_list_.erase(header.log_tid_);
                std::cerr << "RECOVERY analyze: ABORT txn=" << header.log_tid_ << std::endl;
                break;
            }
            case LogType::CHECKPOINT: {
                std::cerr << "RECOVERY analyze: CHECKPOINT" << std::endl;
                break;
            }
            default: {
                LogEntry entry;
                entry.offset = offset;
                entry.log_type = header.log_type_;
                entry.txn_id = header.log_tid_;
                entry.log_tot_len = header.log_tot_len_;
                log_entries_.push_back(entry);
                std::cerr << "RECOVERY analyze: " << LogTypeStr[header.log_type_] 
                          << " txn=" << header.log_tid_ << " offset=" << offset << std::endl;
                break;
            }
        }
        
        offset += header.log_tot_len_;
        delete[] log_buf;
    }
}

/**
 * @description: redo阶段
 * 正向扫描日志，重做 redo_list 中事务的所有操作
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
                    
                    if (sm_manager_->db_.is_table(tab_name)) {
                        auto fh = sm_manager_->fhs_.at(tab_name).get();
                        // 确保目标页面存在
                        while (log_rec.rid_.page_no >= fh->get_file_hdr().num_pages) {
                            fh->create_new_page_handle();
                        }
                        fh->insert_record(log_rec.rid_, log_rec.insert_value_.data);
                        // 刷文件头确保 num_pages 持久化
                        fh->flush_file_hdr();
                    }
                    break;
                }
                case LogType::DELETE: {
                    DeleteLogRecord log_rec;
                    log_rec.deserialize(log_buf);
                    
                    std::string tab_name(log_rec.table_name_, log_rec.table_name_size_);
                    
                    if (sm_manager_->db_.is_table(tab_name)) {
                        auto fh = sm_manager_->fhs_.at(tab_name).get();
                        fh->delete_record(log_rec.rid_, nullptr);
                    }
                    break;
                }
                case LogType::UPDATE: {
                    UpdateLogRecord log_rec;
                    log_rec.deserialize(log_buf);
                    
                    std::string tab_name(log_rec.table_name_, log_rec.table_name_size_);
                    
                    if (sm_manager_->db_.is_table(tab_name)) {
                        auto fh = sm_manager_->fhs_.at(tab_name).get();
                        fh->update_record(log_rec.rid_, log_rec.new_value_.data, nullptr);
                    }
                    break;
                }
                default:
                    break;
            }
        } catch (std::exception& e) {
            std::cerr << "Recovery REDO warning: " << e.what() << std::endl;
        }
        
        delete[] log_buf;
    }
}

/**
 * @description: undo阶段
 * 反向扫描日志，撤销 undo_list 中事务的所有操作
 */
void RecoveryManager::undo() {
    // 反向遍历日志条目
    for (int i = log_entries_.size() - 1; i >= 0; i--) {
        auto& entry = log_entries_[i];
        
        // 只 undo 未提交事务的操作
        if (undo_list_.find(entry.txn_id) == undo_list_.end()) continue;
        
        // 读取完整日志记录
        char* log_buf = new char[entry.log_tot_len];
        disk_manager_->read_log(log_buf, entry.log_tot_len, entry.offset);
        
        try {
            switch (entry.log_type) {
                case LogType::INSERT: {
                    InsertLogRecord log_rec;
                    log_rec.deserialize(log_buf);
                    
                    std::string tab_name(log_rec.table_name_, log_rec.table_name_size_);
                    
                    if (sm_manager_->db_.is_table(tab_name)) {
                        auto fh = sm_manager_->fhs_.at(tab_name).get();
                        fh->delete_record(log_rec.rid_, nullptr);
                    }
                    break;
                }
                case LogType::DELETE: {
                    DeleteLogRecord log_rec;
                    log_rec.deserialize(log_buf);
                    
                    std::string tab_name(log_rec.table_name_, log_rec.table_name_size_);
                    
                    if (sm_manager_->db_.is_table(tab_name)) {
                        auto fh = sm_manager_->fhs_.at(tab_name).get();
                        fh->insert_record(log_rec.rid_, log_rec.delete_value_.data);
                    }
                    break;
                }
                case LogType::UPDATE: {
                    UpdateLogRecord log_rec;
                    log_rec.deserialize(log_buf);
                    
                    std::string tab_name(log_rec.table_name_, log_rec.table_name_size_);
                    
                    if (sm_manager_->db_.is_table(tab_name)) {
                        auto fh = sm_manager_->fhs_.at(tab_name).get();
                        fh->update_record(log_rec.rid_, log_rec.old_value_.data, nullptr);
                    }
                    break;
                }
                default:
                    break;
            }
        } catch (std::exception& e) {
            std::cerr << "Recovery UNDO warning: " << e.what() << std::endl;
        }
        
        delete[] log_buf;
    }
    
    // 清空恢复状态
    log_entries_.clear();
    redo_list_.clear();
    undo_list_.clear();
}
