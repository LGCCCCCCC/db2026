/* 诊断打点（RMDB_SLOW_DIAG=1 生效）：单次 fprintf → 单次 write 系统调用，
 * 多线程并发下无行内交错。时间戳用 steady_clock 绝对毫秒（跨 TU 对齐），
 * 同时给出相对进程启动的秒数便于人类阅读。*/
#pragma once

// ============================================================================
// 文件头注释（2026 备赛注释工程：仅增加注释，未改动任何代码）
// ----------------------------------------------------------------------------
// 文件作用：诊断打点工具（RMDB_SLOW_DIAG=1 生效）。diag_stamp 单次
//   fprintf → write 系统调用，多线程并发下无行内交错；时间戳用 steady_clock
//   绝对毫秒（跨翻译单元对齐），并给出相对进程启动的秒数便于阅读。
// ============================================================================

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <pthread.h>

// 慢路径诊断开关：环境变量 RMDB_SLOW_DIAG 存在且首字符非 '0' 时开启（惰性求值一次）
inline bool DiagStampEnabled() {
    static const bool en = [] {
        const char *e = std::getenv("RMDB_SLOW_DIAG");
        return e != nullptr && e[0] != '0';
    }();
    return en;
}

// 相对进程启动的绝对毫秒（steady_clock，跨翻译单元对齐）
inline long long diag_abs_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// 单次 fprintf 式诊断打点：加 [STAMP] 前缀（相对秒 + 毫秒 + 线程 id），
// 关闭开关时零开销返回；供慢路径定位 32 客户端下的单语句 STALL
inline void diag_stamp(const char *fmt, ...) {
    if (!DiagStampEnabled()) return;
    static const long long t0 = diag_abs_ms();
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n < 0) return;
    fprintf(stderr, "[STAMP] t=%lld.%03lld th=%lx %s\n", (diag_abs_ms() - t0) / 1000,
            (diag_abs_ms() - t0) % 1000, (unsigned long)pthread_self(), buf);
    fflush(stderr);
}
