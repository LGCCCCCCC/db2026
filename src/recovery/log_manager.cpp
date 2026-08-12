/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

// ============================================================================
// 文件头注释（2026 备赛注释工程：仅增加注释，未改动任何代码）
// ----------------------------------------------------------------------------
// 文件作用：LogManager 实现。含组提交等待窗参数（RMDB_GROUP_COMMIT_WAIT_US /
//   RMDB_GROUP_COMMIT_TARGET_WAITERS）、日志缓冲与 writer 刷盘线程、各类型
//   日志记录的生成与持久化、崩溃恢复加载（initialize_after_recovery 对齐
//   LSN 计数）与慢路径诊断（RMDB_SLOW_DIAG）。
// ============================================================================

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include "log_manager.h"

namespace {
// 组提交等待窗参数（对齐  的 writer_loop / group_waiter_count）：
//   - RMDB_GROUP_COMMIT_WAIT_US：writer 在凑不满目标人数时最多等待的微秒数，
//     默认 100us；仅对"组提交型刷盘请求"（COMMIT 的 flush_and_sync）生效，
//     WAL-before-page 的立即刷盘请求绕过等待窗。
//   - RMDB_GROUP_COMMIT_TARGET_WAITERS：凑够多少个等待者立即刷盘（默认 8）。
constexpr int kDefaultGroupCommitMaxWaitUs = 100;
constexpr int kMaxConfiguredGroupCommitWaitUs = 10000;
constexpr size_t kDefaultGroupCommitTargetWaiters = 8;
constexpr size_t kMaxConfiguredGroupCommitTargetWaiters = 1024;

// 读取组提交等待窗微秒数（环境变量 RMDB_GROUP_COMMIT_WAIT_US，非法值回退默认 100us）
int GroupCommitMaxWaitUs() {
    static const int wait_us = [] {
        const char *raw = std::getenv("RMDB_GROUP_COMMIT_WAIT_US");
        if (raw == nullptr || raw[0] == '\0') {
            return kDefaultGroupCommitMaxWaitUs;
        }
        char *end = nullptr;
        long parsed = std::strtol(raw, &end, 10);
        if (end == raw || *end != '\0' || parsed < 0 || parsed > kMaxConfiguredGroupCommitWaitUs) {
            return kDefaultGroupCommitMaxWaitUs;
        }
        return static_cast<int>(parsed);
    }();
    return wait_us;
}

// 读取组提交目标等待人数（环境变量 RMDB_GROUP_COMMIT_TARGET_WAITERS，非法值回退默认 8）
size_t GroupCommitTargetWaiters() {
    static const size_t target_waiters = [] {
        const char *raw = std::getenv("RMDB_GROUP_COMMIT_TARGET_WAITERS");
        if (raw == nullptr || raw[0] == '\0') {
            return kDefaultGroupCommitTargetWaiters;
        }
        char *end = nullptr;
        unsigned long parsed = std::strtoul(raw, &end, 10);
        if (end == raw || *end != '\0' || parsed == 0 || parsed > kMaxConfiguredGroupCommitTargetWaiters) {
            return kDefaultGroupCommitTargetWaiters;
        }
        return static_cast<size_t>(parsed);
    }();
    return target_waiters;
}

// 慢路径诊断开关（RMDB_SLOW_DIAG=1）：打印 writer sync / flush 等待 / 日志缓冲
// 满排队 / 单语句执行超时等现场信息，用于定位 32 客户端下的单语句 STALL。
bool SlowDiagEnabled() {
    static const bool enabled = [] {
        const char *e = std::getenv("RMDB_SLOW_DIAG");
        return e != nullptr && e[0] != '0';
    }();
    return enabled;
}
}  // namespace

// 构造函数：预分配双缓冲，启动专职 WAL 落盘线程（fdatasync 不再由提交线程执行）
LogManager::LogManager(DiskManager *disk_manager) : disk_manager_(disk_manager) {
    pending_buffer_.reserve(LOG_BUFFER_SIZE);
    flush_buffer_.reserve(LOG_BUFFER_SIZE);
    // 启动专职 WAL 落盘线程：fdatasync 不再由提交线程（leader）执行，提交线程
    // 只发请求并在 flush_cv_ 上等待（对齐  的 writer_loop）。
    writer_thread_ = std::thread([this] { writer_loop(); });
}

// 析构：先刷尽未落盘日志（兜底已提交事务的持久性），再置停止标记并 join writer 线程
LogManager::~LogManager() {
    try {
        // 关库前把未落盘日志刷尽（已提交事务的持久性不依赖这里：COMMIT 应答前
        // 已 fdatasync；此处兜住未提交缓冲内容与 abort 记录）。
        flush_log_to_disk();
    } catch (...) {
        // writer 的 I/O 错误此前已传播给前台调用者，析构仍必须回收线程。
    }
    {
        std::lock_guard<std::mutex> lock(latch_);
        stop_writer_ = true;
        immediate_flush_requested_ = true;
    }
    writer_cv_.notify_one();
    if (writer_thread_.joinable()) {
        writer_thread_.join();
    }
}

/**
 * @description: 添加日志记录到待刷缓冲区中，并返回日志记录号
 * @param {LogRecord*} log_record 要写入缓冲区的日志记录
 * @return {lsn_t} 返回该日志的日志记录号
 *
 * 后台 writer 组提交（对齐 ）：只追加 pending_buffer_，
 * 不碰磁盘。缓冲区满时解锁后调用 flush_log_to_disk() 交给后台 writer 线程落盘，
 * 其余线程仍可继续追加并共享同一次 write+fdatasync。
 */
lsn_t LogManager::add_log_to_buffer(LogRecord* log_record) {
    std::unique_lock<std::mutex> lock(latch_);

    rethrow_writer_error_unlocked();

    const size_t record_size = log_record->log_tot_len_;
    while (!pending_buffer_.empty() &&
           (record_size > LOG_BUFFER_SIZE ||
            pending_buffer_.size() > LOG_BUFFER_SIZE - record_size)) {
        // 两个组提交缓冲都要有界。提前落盘未提交的 WAL 是安全的：
        // 事务可见性仍等待 COMMIT 发布。
        if (SlowDiagEnabled()) {
            fprintf(stderr, "[LOG-BUFFER-FULL] pending=%zu record=%zu\n",
                    pending_buffer_.size(), record_size);
        }
        lock.unlock();
        flush_log_to_disk();
        lock.lock();
        rethrow_writer_error_unlocked();
    }

    log_record->lsn_ = global_lsn_.fetch_add(1);
    const size_t old_size = pending_buffer_.size();
    pending_buffer_.resize(old_size + record_size);
    log_record->serialize(pending_buffer_.data() + old_size);
    last_appended_lsn_ = log_record->lsn_;

    return log_record->lsn_;
}

/**
 * @description: 请求后台 writer 把待刷日志缓冲区写到磁盘并 fdatasync（立即刷）。
 *
 * 语义：target_lsn = 调用时刻 last_appended_lsn_；若 persist_lsn_ >= target_lsn，
 * 说明此前已有一次落盘覆盖了它，直接早退（零同步）。否则走后台 writer 组提交：
 * 登记请求并等待 writer 在【后台线程】上完成 write_log + sync_log（提交线程只
 * 在 flush_cv_ 上睡眠等待，不执行任何磁盘 I/O）。
 */
void LogManager::flush_log_to_disk() {
    lsn_t target_lsn;
    {
        std::lock_guard<std::mutex> lock(latch_);
        target_lsn = last_appended_lsn_;
    }
    request_flush_and_wait(target_lsn, /*group_commit=*/false);
}

/**
 * @description: 按目标 LSN 刷日志（驱逐脏页前调用，WAL-before-page）。
 * 后台 writer 组提交语义下 flush 会等待 persist_lsn_ 越过调用时刻的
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

/**
 * @description: 后台 writer 组提交请求（核心接口，提交线程调用）。
 *
 * 语义：
 *   - target_lsn 已持久化（<= persist_lsn_）则立即返回（零同步）。
 *   - 否则登记 requested_lsn_ = max(requested, target)；group_commit=true 时计入
 *     group_waiter_count_（writer 等待窗按此判断凑人数），false 时置
 *     immediate_flush_requested_（WAL-before-page 等路径绕过等待窗立即刷）。
 *   - 随后在 flush_cv_ 上等待 target 持久化；writer 每轮落盘完成 notify_all，
 *     未满足的请求由 writer 循环自动接力（requested_lsn_ > persist_lsn_ 使 writer
 *     不进入睡眠，见 writer_loop）。flush_error_ 置位时抛出 I/O 异常。
 */
void LogManager::request_flush_and_wait(lsn_t target_lsn, bool group_commit) {
    std::unique_lock<std::mutex> lock(latch_);
    rethrow_writer_error_unlocked();
    if (target_lsn == INVALID_LSN || target_lsn <= persist_lsn_) {
        return;
    }
    requested_lsn_ = std::max(requested_lsn_, target_lsn);
    if (group_commit) {
        ++group_waiter_count_;
    } else {
        immediate_flush_requested_ = true;
    }
    writer_cv_.notify_one();
    const auto wait_t0 = std::chrono::steady_clock::now();
    flush_cv_.wait(lock, [&] {
        return target_lsn <= persist_lsn_ || flush_error_ != nullptr;
    });
    const auto wait_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - wait_t0).count();
    if (wait_ms >= 1000 && SlowDiagEnabled()) {
        fprintf(stderr, "[SLOW-FLUSH-WAIT] target=%lld persist=%lld waited_ms=%lld\n",
                (long long)target_lsn, (long long)persist_lsn_, (long long)wait_ms);
    }
    if (group_commit) {
        --group_waiter_count_;
    }
    rethrow_writer_error_unlocked();
}

/**
 * @description: 后台 writer 主循环（对齐  的 writer_loop）。
 *
 * 每轮：
 *   1) 等待刷盘请求（立即刷 / 组提交请求 / 关库排空）。
 *   2) 组提交等待窗：非立即、未关库时，等待最多 GroupCommitMaxWaitUs() 微秒以
 *      累积更多 committer（group_waiter_count_ 达到目标立即刷），把云端慢盘上的
 *      多次 fdatasync 合并为一次。
 *   3) 把 pending_buffer_ 换入 flush_buffer_，在【锁外】执行 write_log + sync_log
 *      （只有本线程写 WAL 文件，write_checkpoint_log 在 latch_ 内直接写盘与 writer
 *      互斥，SEEK_END + write 无并发交错）。
 *   4) 更新 persist_lsn_ 并唤醒所有等待者；requested_lsn_ 已满足则复位，
 *      未满足（新请求到达）则继续下一轮接力刷。
 *   5) writer 出错：记录 flush_error_ 并通知所有等待者后退出（后续所有追加/等待
 *      路径经 rethrow_writer_error_unlocked 失败，保证持久化语义不被静默破坏）。
 */
void LogManager::writer_loop() noexcept {
    std::unique_lock<std::mutex> lock(latch_);
    while (true) {
        writer_cv_.wait(lock, [&] {
            return stop_writer_.load() || flush_error_ != nullptr ||
                   immediate_flush_requested_ ||
                   (requested_lsn_ != INVALID_LSN && requested_lsn_ > persist_lsn_);
        });
        if (flush_error_ != nullptr) {
            return;
        }
        if (stop_writer_.load() && pending_buffer_.empty()) {
            return;
        }
        if (pending_buffer_.empty()) {
            immediate_flush_requested_ = false;
            continue;
        }

        // 组提交等待窗：仅对组提交型请求生效（凑够目标人数立即刷），立即刷请求
        // （WAL-before-page）与关库排空绕过等待窗。
        if (!stop_writer_.load() && !immediate_flush_requested_) {
            const int wait_us = GroupCommitMaxWaitUs();
            const size_t target_waiters = GroupCommitTargetWaiters();
            if (wait_us > 0 && group_waiter_count_ < target_waiters) {
                const auto deadline =
                    std::chrono::steady_clock::now() + std::chrono::microseconds(wait_us);
                writer_cv_.wait_until(lock, deadline, [&] {
                    return stop_writer_.load() || flush_error_ != nullptr ||
                           immediate_flush_requested_ ||
                           group_waiter_count_ >= target_waiters;
                });
            }
        }
        if (flush_error_ != nullptr) {
            return;
        }

        flush_buffer_.clear();
        flush_buffer_.swap(pending_buffer_);
        const lsn_t flush_lsn = last_appended_lsn_;
        flush_in_progress_ = true;
        immediate_flush_requested_ = false;

        lock.unlock();
        try {
            // 先正字节写入，再对同一存储对象 fdatasync（决赛持久化审计契约）
            const auto io_t0 = std::chrono::steady_clock::now();
            disk_manager_->write_log(flush_buffer_.data(),
                                     static_cast<int>(flush_buffer_.size()));
            disk_manager_->sync_log();
            const auto io_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::steady_clock::now() - io_t0).count();
            if (io_ms >= 100 && SlowDiagEnabled()) {
                fprintf(stderr, "[SLOW-SYNC] bytes=%zu sync_ms=%lld\n",
                        flush_buffer_.size(), (long long)io_ms);
            }
        } catch (...) {
            lock.lock();
            flush_error_ = std::current_exception();
            flush_in_progress_ = false;
            flush_cv_.notify_all();
            return;
        }
        lock.lock();

        persist_lsn_ = flush_lsn;
        if (requested_lsn_ <= persist_lsn_) {
            requested_lsn_ = INVALID_LSN;
        }
        flush_in_progress_ = false;
        flush_buffer_.clear();
        flush_cv_.notify_all();
    }
}

// 原子完成静态检查点的日志侧工作：锁内刷缓冲 → 记录 CHECKPOINT 写入前偏移 →
// 追加 CHECKPOINT 记录，解锁后由后台 writer 写盘 + fdatasync（声明处详述）
int LogManager::write_checkpoint_log() {
    std::unique_lock<std::mutex> lock(latch_);

    rethrow_writer_error_unlocked();

    // (0) 等待后台 writer 落盘完成：writer 在【锁外】执行 write_log，
    //     若此刻仍有在途写入，get_log_file_size() 可能落在一条日志中间，
    //     CHECKPOINT 记录就会写进半条记录、损坏 WAL。等 flush_in_progress_
    //     清除后，本线程持 latch_ 期间不再有并发写盘（writer 需取 latch_ 才启动
    //     新一轮 flush）。
    flush_cv_.wait(lock, [this] {
        return flush_error_ != nullptr || !flush_in_progress_;
    });
    rethrow_writer_error_unlocked();

    // (1) 先把待刷缓冲区已有内容落盘（含其它事务尚未刷出的记录）。
    //     锁内直写盘（不走后台 writer）：此刻 writer 处于等待状态（持 latch_
    //     才能启动新一轮 flush），不存在并发写盘；直写后 pending_buffer_ 清空，
    //     保证 (2) 读到的文件偏移就是 CHECKPOINT 记录即将写入的位置。
    //     这些字节不在此刻 fdatasync，但 (3) 中 writer 对 CHECKPOINT 的整文件
    //     fdatasync 会一并覆盖；persist_lsn_ 只在 writer 真正落盘后推进。
    if (!pending_buffer_.empty()) {
        disk_manager_->write_log(pending_buffer_.data(),
                                 static_cast<int>(pending_buffer_.size()));
        pending_buffer_.clear();
    }

    // (2) 记录 CHECKPOINT 日志写入前的文件偏移。此刻持有 latch_ 且 pending_buffer_
    //     为空，CHECKPOINT 记录必然从该偏移开始追加，偏移稳定、不与并发追加交错。
    int ckpt_log_offset = disk_manager_->get_log_file_size();

    // (3) 把 CHECKPOINT 记录追加进 pending_buffer_（与普通日志同路径），解锁后由
    //     后台 writer 线程 write_log + fdatasync 原子落盘——对齐
    //     add_log_to_buffer + flush_log_to_disk。CHECKPOINT 记录固定长
    //     LOG_HEADER_SIZE，且此刻 pending_buffer_ 为空，追加后必然落在
    //     [ckpt_log_offset, ckpt_log_offset + LOG_HEADER_SIZE)。
    //     修复：旧实现直写盘且不 fdatasync，SIGKILL 打断时 WAL 中部残留半条
    //     CHECKPOINT 记录，analyze 判中部损坏后静默丢弃其后已提交日志
    //     （post-crash 已提交更新成批丢失，NewOrder district 链 expected≠actual）。
    CheckpointLogRecord ckpt_log;
    ckpt_log.lsn_ = global_lsn_.fetch_add(1);
    ckpt_log.log_tid_ = INVALID_TXN_ID;
    ckpt_log.prev_lsn_ = INVALID_LSN;
    const size_t old_size = pending_buffer_.size();
    pending_buffer_.resize(old_size + ckpt_log.log_tot_len_);
    ckpt_log.serialize(pending_buffer_.data() + old_size);
    last_appended_lsn_ = ckpt_log.lsn_;

    lock.unlock();
    // 由 writer 线程 write_log + fdatasync，完成后 persist_lsn_ 越过 ckpt_log.lsn_
    flush_log_to_disk();
    lock.lock();

    return ckpt_log_offset + ckpt_log.log_tot_len_;
}

/**
 * @description: 把日志缓冲区写出并对 WAL 执行 fdatasync（COMMIT 应答前调用）。
 * 后台 writer 组提交：内部即 request_flush_and_wait(last_appended_lsn_, true)。
 * 返回时调用者刚 append 的 commit record 必已稳定化（target >= 其 lsn 且
 * request_flush_and_wait 只在 persist_lsn_ >= target 后返回）。多笔并发提交由
 * writer 等待窗凑批共享同一次 write+fdatasync，fdatasync 在后台线程执行——
 * 提交线程不再同步占用 leader 执行路径（云端慢盘上把单批 EXEC_BATCH 拖到 60s
 * 的根因，P0-2）。
 */
void LogManager::flush_and_sync() {
    lsn_t target_lsn;
    {
        std::lock_guard<std::mutex> lock(latch_);
        target_lsn = last_appended_lsn_;
    }
    request_flush_and_wait(target_lsn, /*group_commit=*/true);
}

// 检查后台 writer 的 I/O 错误并重新抛出（调用方须已持有 latch_）；
// writer 出错后所有追加/等待路径都必须失败，保证持久化语义不被静默破坏
void LogManager::rethrow_writer_error_unlocked() const {
    if (flush_error_ != nullptr) {
        std::rethrow_exception(flush_error_);
    }
}
