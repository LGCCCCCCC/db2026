#include <cstring>
#include "log_manager.h"

LogManager::LogManager(DiskManager* disk_manager) : disk_manager_(disk_manager), persist_lsn_(INVALID_LSN) {
    flush_thread_ = std::thread(&LogManager::flush_thread_main, this);
}

LogManager::~LogManager() {
    {
        std::lock_guard<std::mutex> lock(latch_);
        shutdown_ = true;
        cv_.notify_all();
    }
    if (flush_thread_.joinable()) {
        flush_thread_.join();
    }
    flush_log_to_disk();
}

void LogManager::flush_thread_main() {
    std::unique_lock<std::mutex> lock(latch_);
    while (!shutdown_) {
        cv_.wait(lock, [&] { return shutdown_ || flush_requested_ || log_buffer_.offset_ >= LOG_BUFFER_SIZE; });
        if (shutdown_) {
            break;
        }
        if (log_buffer_.offset_ > 0) {
            disk_manager_->write_log(log_buffer_.buffer_, log_buffer_.offset_);
            persist_lsn_ = global_lsn_ - 1;
            log_buffer_.offset_ = 0;
            flush_requested_ = false;
        }
    }
}

lsn_t LogManager::add_log_to_buffer(LogRecord* log_record) {
    std::unique_lock<std::mutex> lock(latch_);
    lsn_t lsn = global_lsn_++;
    log_record->lsn_ = lsn;

    if (log_buffer_.is_full(log_record->log_tot_len_)) {
        flush_requested_ = true;
        cv_.notify_one();
        cv_.wait(lock, [&] { return shutdown_ || log_buffer_.offset_ == 0; });
    }

    log_record->serialize(log_buffer_.buffer_ + log_buffer_.offset_);
    log_buffer_.offset_ += log_record->log_tot_len_;

    if (log_buffer_.offset_ >= LOG_BUFFER_SIZE) {
        flush_requested_ = true;
        cv_.notify_one();
    }

    return lsn;
}

void LogManager::flush_log_to_disk() {
    std::unique_lock<std::mutex> lock(latch_);
    if (log_buffer_.offset_ > 0) {
        disk_manager_->write_log(log_buffer_.buffer_, log_buffer_.offset_);
        persist_lsn_ = global_lsn_ - 1;
        log_buffer_.offset_ = 0;
        flush_requested_ = false;
        cv_.notify_all();
    }
}
