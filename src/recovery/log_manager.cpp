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
 * @description: 添加日志记录到待刷缓冲区中，并返回日志记录号
 * @param {LogRecord*} log_record 要写入缓冲区的日志记录
 * @return {lsn_t} 返回该日志的日志记录号
 *
 * 组提交（对齐参考实现 rmdb-newwww）：只追加 pending_buffer_，不碰磁盘。
 * 缓冲区满时解锁后调用 flush_log_to_disk() 交给组提交 leader/follower 落盘，
 * 其余线程仍可继续追加并共享同一次 write+fdatasync。
 */
lsn_t LogManager::add_log_to_buffer(LogRecord* log_record) {
    std::unique_lock<std::mutex> lock(latch_);

    if (flush_error_ != nullptr) {
        std::rethrow_exception(flush_error_);
    }

    const size_t record_size = log_record->log_tot_len_;
    while (!pending_buffer_.empty() &&
           (record_size > LOG_BUFFER_SIZE ||
            pending_buffer_.size() > LOG_BUFFER_SIZE - record_size)) {
        // 两个组提交缓冲都要有界。提前落盘未提交的 WAL 是安全的：
        // 事务可见性仍等待 COMMIT 发布。
        lock.unlock();
        flush_log_to_disk();
        lock.lock();
        if (flush_error_ != nullptr) {
            std::rethrow_exception(flush_error_);
        }
    }

    log_record->lsn_ = global_lsn_.fetch_add(1);
    const size_t old_size = pending_buffer_.size();
    pending_buffer_.resize(old_size + record_size);
    log_record->serialize(pending_buffer_.data() + old_size);
    last_appended_lsn_ = log_record->lsn_;

    return log_record->lsn_;
}

/**
 * @description: 把待刷日志缓冲区的内容写到磁盘并 fdatasync（组提交）。
 *
 * 语义：
 *   - target_lsn = 调用时刻 last_appended_lsn_；若 persist_lsn_ >= target_lsn，
 *     说明此前已有一次组提交覆盖了它，直接早退（零同步）。
 *   - 否则在 flush_cv_ 上竞争：首个线程成为 leader，把 pending_buffer_ 换入
 *     flush_buffer_ 后在【锁外】执行 write_log + sync_log；其余线程作为
 *     follower 等待 leader 完成并共享同一次 fdatasync。
 *   - leader 返回前更新 persist_lsn_ = flush_lsn 并唤醒所有等待者。
 */
void LogManager::flush_log_to_disk() {
    std::unique_lock<std::mutex> lock(latch_);

    if (flush_error_ != nullptr) {
        std::rethrow_exception(flush_error_);
    }

    const lsn_t target_lsn = last_appended_lsn_;
    if (target_lsn == INVALID_LSN || persist_lsn_ >= target_lsn) {
        return;
    }

    while (persist_lsn_ < target_lsn) {
        if (flush_error_ != nullptr) {
            std::rethrow_exception(flush_error_);
        }

        if (flush_in_progress_) {
            flush_cv_.wait(lock, [this, target_lsn] {
                return flush_error_ != nullptr || !flush_in_progress_ ||
                       persist_lsn_ >= target_lsn;
            });
            continue;
        }

        // 只有 leader 写 WAL。leader 在 fdatasync 等待期间，其他事务仍可
        // 向 pending_buffer_ 追加，并共享下一次同步。
        flush_buffer_.clear();
        flush_buffer_.swap(pending_buffer_);
        const lsn_t flush_lsn = last_appended_lsn_;
        flush_in_progress_ = true;

        lock.unlock();
        try {
            // 先正字节写入，再对同一存储对象 fdatasync（决赛持久化审计契约）
            disk_manager_->write_log(flush_buffer_.data(),
                                     static_cast<int>(flush_buffer_.size()));
            disk_manager_->sync_log();
        } catch (...) {
            lock.lock();
            flush_error_ = std::current_exception();
            flush_in_progress_ = false;
            flush_cv_.notify_all();
            std::rethrow_exception(flush_error_);
        }
        lock.lock();

        persist_lsn_ = flush_lsn;
        flush_in_progress_ = false;
        flush_buffer_.clear();
        flush_cv_.notify_all();
    }
}

/**
 * @description: 按目标 LSN 刷日志（驱逐脏页前调用，WAL-before-page）。
 * 组提交语义下 flush_log_to_disk 会等待 persist_lsn_ 越过调用时刻的
 * last_appended_lsn_（>= target_lsn，LSN 单调递增），目标已持久化时内部早退。
 */
void LogManager::flush_log_to_disk_until(lsn_t target_lsn) {
    if (target_lsn == INVALID_LSN) {
        return;
    }
    flush_log_to_disk();
}

/**
 * @description: 返回当前已持久化的最大 LSN。
 */
lsn_t LogManager::get_persist_lsn() {
    std::unique_lock<std::mutex> lock(latch_);
    return persist_lsn_;
}

int LogManager::write_checkpoint_log() {
    std::unique_lock<std::mutex> lock(latch_);

    if (flush_error_ != nullptr) {
        std::rethrow_exception(flush_error_);
    }

    // (0) 等待组提交 leader 落盘完成：leader 在【锁外】执行 write_log，
    //     若此刻仍有在途写入，get_log_file_size() 可能落在一条日志中间，
    //     CHECKPOINT 记录就会写进半条记录、损坏 WAL。等 flush_in_progress_
    //     清除后，本线程持 latch_ 期间不再有并发写盘（新 leader 需取 latch_）。
    flush_cv_.wait(lock, [this] {
        return flush_error_ != nullptr || !flush_in_progress_;
    });
    if (flush_error_ != nullptr) {
        std::rethrow_exception(flush_error_);
    }

    // (1) 先把待刷缓冲区已有内容落盘（含其它事务尚未刷出的记录）。
    //     直接在锁内写盘（不走组提交 leader 机制）：checkpoint 罕见且要求
    //     偏移稳定，三步必须原子完成。
    if (!pending_buffer_.empty()) {
        disk_manager_->write_log(pending_buffer_.data(),
                                 static_cast<int>(pending_buffer_.size()));
        persist_lsn_ = global_lsn_.load() - 1;
        pending_buffer_.clear();
    }

    // (2) 记录 CHECKPOINT 日志写入前的文件偏移。此刻持有 latch_，
    //     所有日志文件的写入（write_log 的 SEEK_END + write）都在锁内进行，
    //     因此该偏移稳定，不会与并发事务的追加交错。
    int ckpt_log_offset = disk_manager_->get_log_file_size();

    // (3) 写 CHECKPOINT 日志记录并立刻刷盘（该记录长度固定为 LOG_HEADER_SIZE）
    CheckpointLogRecord ckpt_log;
    ckpt_log.lsn_ = global_lsn_.fetch_add(1);
    ckpt_log.log_tid_ = INVALID_TXN_ID;
    ckpt_log.prev_lsn_ = INVALID_LSN;
    char tmp[LOG_HEADER_SIZE];
    ckpt_log.serialize(tmp);
    disk_manager_->write_log(tmp, ckpt_log.log_tot_len_);
    persist_lsn_ = global_lsn_.load() - 1;
    last_appended_lsn_ = ckpt_log.lsn_;

    // CHECKPOINT 记录本身无需 fdatasync：只有 db.log.ckpt 写入成功之后恢复才
    // 会使用新起点，而该文件的写入发生在 flush_all_pages 之后（见执行端时序）。

    return ckpt_log_offset + ckpt_log.log_tot_len_;
}

/**
 * @description: 把日志缓冲区写出并对 WAL 执行 fdatasync（COMMIT 应答前调用）。
 * 组提交：内部即 flush_log_to_disk()。返回时调用者刚 append 的 commit record
 * 必已稳定化（target >= 其 lsn 且 flush 只在 persist_lsn_ >= target 后返回）。
 * 多笔并发提交共享 leader 的一次 write+fdatasync，消除"每笔 commit 各自
 * fdatasync 持全局 latch_"的串行化。
 */
void LogManager::flush_and_sync() {
    flush_log_to_disk();
}
