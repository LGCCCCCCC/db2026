/* 诊断打点（RMDB_SLOW_DIAG=1 生效）：单次 fprintf → 单次 write 系统调用，
 * 多线程并发下无行内交错。时间戳用 steady_clock 绝对毫秒（跨 TU 对齐），
 * 同时给出相对进程启动的秒数便于人类阅读。*/
#pragma once

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <pthread.h>

inline bool DiagStampEnabled() {
    static const bool en = [] {
        const char *e = std::getenv("RMDB_SLOW_DIAG");
        return e != nullptr && e[0] != '0';
    }();
    return en;
}

inline long long diag_abs_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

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
