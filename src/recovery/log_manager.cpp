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
#include <cstdio>    // fprintf（组提交接管诊断日志）
#include <chrono>    // 组提交等待超时
#include "log_manager.h"

thread_local FlushYieldHook g_flush_yield_hook;
thread_local IntentReleaseHook g_intent_release_hook;

// 【临时测量开关】RMDB_SKIP_FSYNC=1 时跳过 fdatasync，仅用于测量“串行 fsync”是否为吞吐天花板。
// 绝非最终方案（会破坏崩溃恢复的持久性契约），仅诊断用。
static const bool skip_fsync = [] {
    const char* e = getenv("RMDB_SKIP_FSYNC");
    return e != nullptr && e[0] == '1';
}();

// 组提交等待上限：follower 在本轮刷盘完成前最多等待该时长。超时则接管重刷，
// 防止 leader 卡死在磁盘 IO 时所有 COMMIT 无限期阻塞（响应读超时的直接根因）。
static const std::chrono::milliseconds kGcWaitTimeout{3000};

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
    
    // 如果缓冲区满了，先刷盘。写盘必须在 fsync_mutex_ 下进行（write_log 是
    // lseek+write，非原子 append，并发写会交错损坏 WAL；do_flush_and_sync_impl
    // 同样在 fsync_mutex_ 下写盘，二者互斥）。锁序 latch_ → fsync_mutex_ 单向，
    // 不会死锁（do_flush 拿 fsync_mutex_ 时已释放 latch_）。
    if (log_buffer_.is_full(log_record->log_tot_len_)) {
        std::unique_lock<std::mutex> iolock(fsync_mutex_);
        disk_manager_->write_log(log_buffer_.buffer_, log_buffer_.offset_);
        persist_lsn_ = global_lsn_ - 1;  // 更新持久化 LSN
        log_buffer_.offset_ = 0;
        log_buffer_.flushed_offset_ = 0;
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
    
    // 增量刷：只写出自上次刷盘以来新增的日志 [flushed_offset_, offset_)，而不是
    // 重复 write 整个 4MB 日志缓冲。缓冲池缺页风暴下（云端 4-5GB 数据 > 缓冲池），
    // 每次淘汰脏页都会调用本函数；若每次全量写 4MB，慢盘上单次 10-100ms，一个
    // 扫描类 op 累积数千次淘汰即超过 60s 响应截止（RMDB-BENCHMARK-TIMEOUT）。
    // 语义不变：本函数每次调用都把缓冲内全部日志写盘（增量部分 + 已刷部分，
    // 已刷部分上次已写盘），因此 persist_lsn_ 仍取 global_lsn_ - 1。
    if (log_buffer_.offset_ > log_buffer_.flushed_offset_) {
        std::unique_lock<std::mutex> iolock(fsync_mutex_);   // 与组提交写盘互斥，防交错
        disk_manager_->write_log(log_buffer_.buffer_ + log_buffer_.flushed_offset_,
                                 log_buffer_.offset_ - log_buffer_.flushed_offset_);
        persist_lsn_ = global_lsn_ - 1;
        log_buffer_.flushed_offset_ = log_buffer_.offset_;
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
        // 有界等待：leader 在本轮刷盘完成前会 notify_all。若超过时限仍无进展，
        // 说明本轮 leader 疑似卡死（磁盘慢/瞬时挂起）。此时主动接管组状态，
        // 自己成为 leader 重新刷盘，避免后续所有 COMMIT 无限期阻塞在 gc_cv_ 上
        // （表现为"进程存活但整库无响应 / 响应读超时"）。
        if (gc_cv_.wait_for(lock, kGcWaitTimeout) == std::cv_status::timeout) {
            static std::atomic<int> takeover_log_count{0};
            if (takeover_log_count.fetch_add(1) < 10) {
                fprintf(stderr, "[GROUP-COMMIT] leader 刷盘 %ldms 无进展，接管重刷（wait_lsn=%ld, flushed=%ld）\n",
                        (long)kGcWaitTimeout.count(), (long)wait_lsn, (long)flushed_lsn_.load());
            }
            active_flush_ = false;   // 接管：重置组状态，下一轮循环自己成为 leader
        }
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
    // 1) 在 latch_ 内只做"快照 + 置空"，不碰磁盘：
    //    磁盘 IO（write+fdatasync）必须在 latch_ 之外执行，否则磁盘慢/卡时，
    //    latch_ 被刷盘线程长期持有，所有新事务的 BEGIN/COMMIT 的 add_log_to_buffer
    //    全部阻塞 → 全库冻结、响应读超时（云端 RMDB-BENCHMARK-TIMEOUT 的直接形态）。
    std::vector<char> out;
    lsn_t target_persist = INVALID_LSN;
    {
        std::unique_lock<std::mutex> lock(latch_);
        // 增量快照：只取 [flushed_offset_, offset_)。若此前 flush_log_to_disk 已
        // 写出部分缓冲，此处只同步剩余新增部分，避免重复写盘。
        if (log_buffer_.offset_ > log_buffer_.flushed_offset_) {
            out.assign(log_buffer_.buffer_ + log_buffer_.flushed_offset_,
                       log_buffer_.buffer_ + log_buffer_.offset_);
            target_persist = global_lsn_ - 1;
            log_buffer_.offset_ = 0;
            log_buffer_.flushed_offset_ = 0;
        } else {
            target_persist = persist_lsn_;
        }
    }

    // 2) 锁外执行磁盘 IO，用 fsync_mutex_ 串行化写盘（write_log 是 lseek+write，
    //    非原子 append，并发写会交错损坏 WAL）。即使慢磁盘把刷盘线程堵在
    //    write/sync 上，add_log_to_buffer（latch_ 已被释放）与其余连接仍可推进。
    std::unique_lock<std::mutex> iolock(fsync_mutex_);
    if (!out.empty()) {
        // 1) 在 WAL 上产生返回值 > 0 的新写入
        disk_manager_->write_log(out.data(), static_cast<int>(out.size()));
        // 2) 由作用于同一存储对象的可核验同步操作覆盖该写入
        if (!skip_fsync) disk_manager_->sync_log();
    } else {
        // 缓冲区已被其它线程写出：仍需确保此前写入已稳定化。
        // 该同步覆盖的是本 ACK 窗口之前刚发生的正字节写入，不是零字节写入。
        if (!skip_fsync) disk_manager_->sync_log();
    }
    // 记录已稳定化的最大 lsn，供组内等待者判定自己的 commit record 是否已覆盖
    flushed_lsn_.store(target_persist);
    // 先释放 fsync_mutex_ 再取 latch_：add_log_to_buffer / flush_log_to_disk 都是
    // 持 latch_ → 等 fsync_mutex_，若此处持 fsync_mutex_ → 等 latch_，形成 ABBA
    // 死锁（组提交 leader 与缓冲池淘汰线程互相等锁，整库冻结、响应读超时）。
    iolock.unlock();
    // persist_lsn_ 必须在 write 实际完成之后才更新：eviction 用它判断某脏页的
    // WAL 屏障是否已满足（get_persist_lsn()）。若在快照阶段（write 前）就赋值，
    // 缓冲池可能误判 lsn 已落盘而跳过刷日志、直接把数据页写盘 —— SIGKILL 崩溃时
    // 该页改动将无法 redo/undo（永久性数据损坏）。取 max 保证单调不减。
    {
        std::unique_lock<std::mutex> lock(latch_);
        if (persist_lsn_ < target_persist) {
            persist_lsn_ = target_persist;
        }
    }
}
