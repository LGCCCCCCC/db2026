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

#include <condition_variable>
#include <cstddef>
#include <mutex>

// 写者优先的共享互斥量（对齐参考实现 rmdb-newwww）。
// 语义：
//   - lock_shared()：多个读者可并行进入；但当有写者在等待时，新读者不再进入
//     （写者优先，避免 std::shared_mutex 下读多写少时写者无限饥饿）。
//   - lock()：排他，需等待所有读者退出且无其他写者。
// 用途：表数据文件句柄（RmFileHandle）的记录级读（get_record/is_record）改为
// 共享锁后，同一张表的并发点查不再被串行化（旧实现用 std::mutex 全排他，
// 32 连接热点表下所有记录读互为阻塞）；写路径仍为排他，正确性语义不变。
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
