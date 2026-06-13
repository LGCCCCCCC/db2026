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

#include <map>
#include <set>
#include <vector>
#include <unordered_map>
#include "log_manager.h"
#include "storage/disk_manager.h"
#include "system/sm_manager.h"
#include "record/rm_file_handle.h"

// 日志条目（用于 redo/undo 阶段）
struct LogEntry {
    int offset;           // 日志在文件中的偏移
    LogType log_type;     // 操作类型
    txn_id_t txn_id;      // 事务ID
    uint32_t log_tot_len; // 日志总长度
};

class RedoLogsInPage {
public:
    RedoLogsInPage() { table_file_ = nullptr; }
    RmFileHandle* table_file_;
    std::vector<lsn_t> redo_logs_;
};

class RecoveryManager {
public:
    RecoveryManager(DiskManager* disk_manager, BufferPoolManager* buffer_pool_manager, SmManager* sm_manager) {
        disk_manager_ = disk_manager;
        buffer_pool_manager_ = buffer_pool_manager;
        sm_manager_ = sm_manager;
    }

    void analyze();
    void redo();
    void undo();
    // 恢复完成后重建所有索引，确保索引与数据文件完全一致
    void rebuild_indexes();

private:
    // 确保记录文件中 target_page_no 对应的页面存在，正确处理 pin/unpin
    void ensure_page_exists(RmFileHandle* fh, int target_page_no);
    LogBuffer buffer_;
    DiskManager* disk_manager_;
    BufferPoolManager* buffer_pool_manager_;
    SmManager* sm_manager_;
    
    // 恢复过程中的状态
    std::set<txn_id_t> redo_list_;       // 已提交事务（需要redo）
    std::set<txn_id_t> undo_list_;       // 未提交事务（需要undo）
    std::vector<LogEntry> log_entries_;   // 所有操作日志条目
};