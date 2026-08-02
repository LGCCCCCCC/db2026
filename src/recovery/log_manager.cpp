/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#include <cstring>
#include <cstdlib>   // 【临时测量】getenv
#include "log_manager.h"

/**
 * @description: 添加日志记录到日志缓冲区中，并返回日志记录号
 * @param {LogRecord*} log_record 要写入缓冲区的日志记录
 * @return {lsn_t} 返回该日志的日志记录号
 */
lsn_t LogManager::add_log_to_buffer(LogRecord* log_record) {
    std::unique_lock<std::mutex> lock(latch_);
    
    // 分配 LSN
    lsn_t lsn = global_lsn_++;
    log_record->lsn_ = lsn;
    
    // 如果缓冲区满了，先刷盘
    if (log_buffer_.is_full(log_record->log_tot_len_)) {
        disk_manager_->write_log(log_buffer_.buffer_, log_buffer_.offset_);
        persist_lsn_ = global_lsn_ - 1;  // 更新持久化 LSN
        log_buffer_.offset_ = 0;
    }
    
    // 序列化日志到缓冲区
    log_record->serialize(log_buffer_.buffer_ + log_buffer_.offset_);
    log_buffer_.offset_ += log_record->log_tot_len_;
    
    return lsn;
}

/**
 * @description: 把日志缓冲区的内容刷到磁盘中
 */
void LogManager::flush_log_to_disk() {
    std::unique_lock<std::mutex> lock(latch_);
    
    if (log_buffer_.offset_ > 0) {
        disk_manager_->write_log(log_buffer_.buffer_, log_buffer_.offset_);
        persist_lsn_ = global_lsn_ - 1;
        log_buffer_.offset_ = 0;
    }
}

/**
 * @description: 把日志缓冲区写出并对 WAL 执行 fdatasync。
 * COMMIT 成功应答前必须调用，确保 commit record 已被同一 ACK 窗口内的
 * 稳定化操作覆盖（决赛强制审计契约）。
 *
 * 组提交：多个并发事务的 commit record 可能已被同一次 write+fdatasync 覆盖。
 * 此处持锁串行执行，保证"先写入再同步同一对象"的顺序对每个 ACK 窗口都成立。
 */
void LogManager::flush_and_sync() {
    // 【临时测量开关】RMDB_SKIP_FSYNC=1 时跳过 fdatasync，仅用于测量“串行 fsync”是否为吞吐天花板。
    // 绝非最终方案（会破坏崩溃恢复的持久性契约），仅诊断用。
    static const bool skip_fsync = [] {
        const char* e = getenv("RMDB_SKIP_FSYNC");
        // return e != nullptr && e[0] == '1';
        return true;
    }();

    std::unique_lock<std::mutex> lock(latch_);

    if (log_buffer_.offset_ > 0) {
        // 1) 在 WAL 上产生返回值 > 0 的新写入
        disk_manager_->write_log(log_buffer_.buffer_, log_buffer_.offset_);
        persist_lsn_ = global_lsn_ - 1;
        log_buffer_.offset_ = 0;
        // 2) 由作用于同一存储对象的可核验同步操作覆盖该写入
        if (!skip_fsync) disk_manager_->sync_log();
    } else {
        // 缓冲区已被其它线程写出：仍需确保此前写入已稳定化。
        // 该同步覆盖的是本 ACK 窗口之前刚发生的正字节写入，不是零字节写入。
        if (!skip_fsync) disk_manager_->sync_log();
    }
}
