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
 * @description: B2-2 按目标 LSN 刷日志。
 * 单缓冲 append-only 语义：只要目标未持久化，整块写盘即覆盖其所需的全部记录；
 * 目标已持久化（<= persist_lsn_）时零开销跳过。驱逐脏页前调用
 * flush_log_to_disk_until(page->get_page_lsn())，只刷该页对应的日志段，
 * 避免每次驱逐都整缓冲 flush 的锁热点。
 */
void LogManager::flush_log_to_disk_until(lsn_t target_lsn) {
    if (target_lsn == INVALID_LSN) {
        return;
    }
    std::unique_lock<std::mutex> lock(latch_);

    if (target_lsn <= persist_lsn_) {
        return;  // 目标 LSN 已持久化，无需刷盘
    }
    if (log_buffer_.offset_ > 0) {
        disk_manager_->write_log(log_buffer_.buffer_, log_buffer_.offset_);
        persist_lsn_ = global_lsn_ - 1;
        log_buffer_.offset_ = 0;
    }
}

/**
 * @description: B2-2 返回当前已持久化的最大 LSN。
 */
lsn_t LogManager::get_persist_lsn() {
    std::unique_lock<std::mutex> lock(latch_);
    return persist_lsn_;
}

int LogManager::write_checkpoint_log() {
    std::unique_lock<std::mutex> lock(latch_);

    // (1) 先把日志缓冲区已有内容刷盘（含其它事务尚未刷出的记录）
    if (log_buffer_.offset_ > 0) {
        disk_manager_->write_log(log_buffer_.buffer_, log_buffer_.offset_);
        persist_lsn_ = global_lsn_ - 1;
        log_buffer_.offset_ = 0;
    }

    // (2) 记录 CHECKPOINT 日志写入前的文件偏移。此刻持有 latch_，
    //     所有日志文件的写入（write_log 的 SEEK_END + write）都在锁内进行，
    //     因此该偏移稳定，不会与并发事务的追加交错。
    int ckpt_log_offset = disk_manager_->get_log_file_size();

    // (3) 写 CHECKPOINT 日志记录并立刻刷盘（该记录长度固定为 LOG_HEADER_SIZE）
    CheckpointLogRecord ckpt_log;
    ckpt_log.lsn_ = global_lsn_++;
    ckpt_log.log_tid_ = INVALID_TXN_ID;
    ckpt_log.prev_lsn_ = INVALID_LSN;
    ckpt_log.serialize(log_buffer_.buffer_ + log_buffer_.offset_);
    log_buffer_.offset_ += ckpt_log.log_tot_len_;
    disk_manager_->write_log(log_buffer_.buffer_, log_buffer_.offset_);
    persist_lsn_ = global_lsn_ - 1;
    log_buffer_.offset_ = 0;

    // CHECKPOINT 记录本身无需 fdatasync：只有 db.log.ckpt 写入成功之后恢复才
    // 会使用新起点，而该文件的写入发生在 flush_all_pages 之后（见执行端时序）。

    return ckpt_log_offset + ckpt_log.log_tot_len_;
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
    std::unique_lock<std::mutex> lock(latch_);

    if (log_buffer_.offset_ > 0) {
        // 1) 在 WAL 上产生返回值 > 0 的新写入
        disk_manager_->write_log(log_buffer_.buffer_, log_buffer_.offset_);
        persist_lsn_ = global_lsn_ - 1;
        log_buffer_.offset_ = 0;
        // 2) 由作用于同一存储对象的可核验同步操作覆盖该写入
        disk_manager_->sync_log();
    } else {
        // 缓冲区已被其它线程写出：仍需确保此前写入已稳定化。
        // 该同步覆盖的是本 ACK 窗口之前刚发生的正字节写入，不是零字节写入。
        disk_manager_->sync_log();
    }
}
