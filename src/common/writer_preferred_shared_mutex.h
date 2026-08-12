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

// ============================================================================
// 文件头注释（2026 备赛注释工程：仅增加注释，未改动任何代码）
// ----------------------------------------------------------------------------
// 文件作用：写者优先共享互斥量（WriterPreferredSharedMutex）。lock_shared 多读者
//   并行进入、写者等待时新读者不再进入（防写者饥饿）；lock 排他等待读者退出。
//   用于表数据文件句柄的记录级读（get_record/is_record）并发化，消除热点表点查
//   串行化（写路径仍排他，正确性语义不变，详见下方语义说明）。
// ============================================================================

#include <condition_variable>
#include <cstddef>
#include <mutex>

// 写者优先的共享互斥量
// 语义：
//   - lock_shared()：多个读者可并行进入；但当有写者在等待时，新读者不再进入
//     （写者优先，避免 std::shared_mutex 下读多写少时写者无限饥饿）。
//   - lock()：排他，需等待所有读者退出且无其他写者。
// 用途：表数据文件句柄（RmFileHandle）的记录级读（get_record/is_record）改为
// 共享锁后，同一张表的并发点查不再被串行化（旧实现用 std::mutex 全排他，
// 32 连接热点表下所有记录读互为阻塞）；写路径仍为排他，正确性语义不变。
class WriterPreferredSharedMutex {
   public:
    // 构造函数：读者/写者计数初始为 0（随成员默认初始化）
    WriterPreferredSharedMutex() = default;
    WriterPreferredSharedMutex(const WriterPreferredSharedMutex &) = delete;
    WriterPreferredSharedMutex &operator=(const WriterPreferredSharedMutex &) = delete;

    /** @brief 获取共享锁（读）：无写者等待且无写者活跃时进入，否则阻塞等待 */
    void lock_shared() {
        std::unique_lock<std::mutex> guard(mutex_);
        cv_.wait(guard, [this] { return !writer_active_ && waiting_writers_ == 0; });
        ++active_readers_;
    }

    /** @brief 释放共享锁（读）：读者计数归零时唤醒等待中的写者 */
    void unlock_shared() {
        std::lock_guard<std::mutex> guard(mutex_);
        --active_readers_;
        if (active_readers_ == 0) {
            cv_.notify_all();
        }
    }

    /** @brief 获取排他锁（写）：登记等待写者数，等待读者清空后进入（写者优先） */
    void lock() {
        std::unique_lock<std::mutex> guard(mutex_);
        ++waiting_writers_;
        cv_.wait(guard, [this] { return !writer_active_ && active_readers_ == 0; });
        --waiting_writers_;
        writer_active_ = true;
    }

    /** @brief 释放排他锁（写）：清除写者标记并唤醒所有等待者 */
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
