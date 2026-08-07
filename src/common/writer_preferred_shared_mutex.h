#pragma once

#include <condition_variable>
#include <cstddef>
#include <mutex>

class WriterPreferredSharedMutex {
   public:
    WriterPreferredSharedMutex() = default;
    WriterPreferredSharedMutex(const WriterPreferredSharedMutex &) = delete;
    WriterPreferredSharedMutex &operator=(const WriterPreferredSharedMutex &) = delete;

    void lock_shared() {
        std::unique_lock<std::mutex> guard(mutex_);
        cv_.wait(guard, [this] { return !writer_active_ && waiting_writers_ == 0; });
        ++active_readers_;
    }

    void unlock_shared() {
        std::lock_guard<std::mutex> guard(mutex_);
        --active_readers_;
        if (active_readers_ == 0) {
            cv_.notify_all();
        }
    }

    void lock() {
        std::unique_lock<std::mutex> guard(mutex_);
        ++waiting_writers_;
        cv_.wait(guard, [this] { return !writer_active_ && active_readers_ == 0; });
        --waiting_writers_;
        writer_active_ = true;
    }

    void unlock() {
        std::lock_guard<std::mutex> guard(mutex_);
        writer_active_ = false;
        cv_.notify_all();
    }

   private:
    std::mutex mutex_;
    std::condition_variable cv_;
    std::size_t active_readers_{0};
    std::size_t waiting_writers_{0};
    bool writer_active_{false};
};
