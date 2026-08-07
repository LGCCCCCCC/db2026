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
#include <vector>

#include "log_manager.h"

lsn_t LogManager::add_log_to_buffer(LogRecord* log_record) {
    std::unique_lock<std::mutex> lock(latch_);

    if (flush_error_ != nullptr) {
        std::rethrow_exception(flush_error_);
    }

    const size_t record_size = log_record->log_tot_len_;
    while (!pending_buffer_.empty() &&
           (record_size > LOG_BUFFER_SIZE || pending_buffer_.size() > LOG_BUFFER_SIZE - record_size)) {
        // Keep both group-commit buffers bounded. This may persist uncommitted
        // WAL early, which is safe; transaction visibility still waits for COMMIT.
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
                return flush_error_ != nullptr || !flush_in_progress_ || persist_lsn_ >= target_lsn;
            });
            continue;
        }

        // Only one leader writes the WAL. While it waits in fdatasync(), other
        // transactions can append to pending_buffer_ and share the next sync.
        flush_buffer_.clear();
        flush_buffer_.swap(pending_buffer_);
        const lsn_t flush_lsn = last_appended_lsn_;
        flush_in_progress_ = true;

        lock.unlock();
        try {
            disk_manager_->write_log(flush_buffer_.data(), static_cast<int>(flush_buffer_.size()));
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
