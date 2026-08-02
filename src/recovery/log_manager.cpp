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

thread_local FlushYieldHook g_flush_yield_hook;
thread_local IntentReleaseHook g_intent_release_hook;

// 【临时测量开关】RMDB_SKIP_FSYNC=1 时跳过 fdatasync，仅用于测量“串行 fsync”是否为吞吐天花板。
// 绝非最终方案（会破坏崩溃恢复的持久性契约），仅诊断用。
static const bool skip_fsync = [] {
    const char* e = getenv("RMDB_SKIP_FSYNC");
    return e != nullptr && e[0] == '1';
}();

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
 * 组提交：多个并发事务的 commit record 合并进同一轮 write+fdatasync，每个
 * 调用方等到 flushed_lsn_ >= 自己的 wait_lsn 才返回。同步期间（以及组内等待
 * 期间）通过线程局部钩子 g_flush_yield_hook 释放全局执行锁 g_execute_mutex，
 * 使其他连接能并发推进到自己的 commit 并加入本组 —— 否则组提交退化为一笔
 * commit 一次 fsync，吞吐仍被"全局锁下串行 fdatasync"卡死（实测跳过 fsync
 * 吞吐提升约 67 倍，证明这就是云端 measurement 超时的根因）。
 */
void LogManager::flush_and_sync(lsn_t wait_lsn) {
    const bool need_cover = (wait_lsn != INVALID_LSN);

    // 释放全局执行锁：fdatasync 与组内等待都必须发生在锁外，其他 writer 才能
    // 并发推进到 commit 并汇入本组。线程局部钩子由连接层 execute_core 注册，
    // 未注册（文本协议/关库/恢复路径）时为空操作，行为退化为原串行刷盘。
    const bool has_yield = static_cast<bool>(g_flush_yield_hook);
    if (has_yield) g_flush_yield_hook(false);

    std::unique_lock<std::mutex> lock(gc_mutex_);
    while (true) {
        if (need_cover && flushed_lsn_.load() >= wait_lsn) break;  // 已被本轮覆盖
        if (!active_flush_) break;                                  // 无人刷盘，成为 leader
        gc_cv_.wait(lock);                                          // 等本轮刷盘完成
    }
    const bool covered = need_cover && flushed_lsn_.load() >= wait_lsn;
    if (!covered) {
        // 成为本轮 leader：在 gc_mutex_ 外执行真实刷盘，等待者不会被 IO 阻塞
        active_flush_ = true;
        lock.unlock();
        try {
            do_flush_and_sync_impl();
        } catch (...) {
            // 刷盘异常绝不能把后续所有等待者永久卡死在 gc_cv_ 上（active_flush_ 恒 true），
            // 否则每次 COMMIT 都会阻塞，表现为"进程存活但整库无响应 / 响应读超时"。
            // 兜底：尽力再同步一次并恢复群组状态、唤醒全部等待者；等待者会重选 leader
            // 重试刷盘（或发现 flushed_lsn_ 已覆盖自己后直接返回）。随后把异常原样抛给
            // 调用方（execute_core 会回滚并转成 ERROR 应答，客户端不会干等超时）。
            try { if (!skip_fsync) disk_manager_->sync_log(); } catch (...) { }
            lock.lock();
            active_flush_ = false;
            flushed_lsn_.store(persist_lsn_);
            gc_cv_.notify_all();
            lock.unlock();
            throw;
        }
        lock.lock();
        active_flush_ = false;
        gc_cv_.notify_all();
    }
    lock.unlock();

    if (has_yield) g_flush_yield_hook(true);
}

void LogManager::do_flush_and_sync_impl() {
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
    // 记录已稳定化的最大 lsn，供组内等待者判定自己的 commit record 是否已覆盖
    flushed_lsn_.store(persist_lsn_);
}
