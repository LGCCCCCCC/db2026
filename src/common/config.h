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
// 文件作用：全局配置与常量。页大小/缓冲池大小/日志缓冲大小、各类 INVALID
//   哨兵值、事务 ID 起点（TXN_START_ID）、死锁检测周期、WAL 与 checkpoint
//   相关配置项、REPLACER_TYPE 等运行时开关（外部符号在对应 .cpp 中定义）。
// ============================================================================

#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>

#define BUFFER_LENGTH 8192

/** Cycle detection is performed every CYCLE_DETECTION_INTERVAL milliseconds. */
extern std::chrono::milliseconds cycle_detection_interval;

/** True if logging should be enabled, false otherwise. */
extern std::atomic<bool> enable_logging;

/** If ENABLE_LOGGING is true, the log should be flushed to disk every LOG_TIMEOUT. */
extern std::chrono::duration<int64_t> log_timeout;

static constexpr int INVALID_FRAME_ID = -1;                                   // invalid frame id
static constexpr int INVALID_PAGE_ID = -1;                                    // invalid page id
static constexpr int INVALID_TXN_ID = -1;                                     // invalid transaction id
static constexpr int INVALID_TIMESTAMP = -1;                                  // invalid transaction timestamp
static constexpr int64_t INVALID_LSN = -1;                                    // invalid log sequence number
static constexpr int64_t TXN_START_ID = 1LL << 62;                            // first txn id
static constexpr int64_t INVALID_TS = -1;                                     // invalid log sequence number
static constexpr int HEADER_PAGE_ID = 0;                                      // the header page id
static constexpr int PAGE_SIZE = 8192;         // 8192                               // size of a data page in byte  8KB
static constexpr int BUFFER_POOL_SIZE = 262144;                               // size of buffer pool 2GB
static constexpr int LOG_BUFFER_SIZE = (1024 * PAGE_SIZE);                    // size of a log buffer in byte
static constexpr int BUCKET_SIZE = 50;                                        // size of extendible hash bucket

using frame_id_t = int32_t;  // frame id type, 帧页ID, 页在BufferPool中的存储单元称为帧,一帧对应一页
using page_id_t = int32_t;   // page id type , 页ID
using txn_id_t = int64_t;    // transaction id type
using lsn_t = int32_t;       // log sequence number type
using slot_offset_t = size_t;  // slot offset type
using oid_t = uint16_t;
using timestamp_t = int64_t;  // timestamp type, used for transaction concurrency

// log file
static const std::string LOG_FILE_NAME = "db.log";

// 检查点元数据文件。
// 决赛 WAL 命名契约只承认数据库目录下的 db.log、具有非空后缀的 db.log.* 分片，
// 以及 wal/ 子目录中的普通文件；其它同级文件不属于 WAL 命名空间。
// 因此检查点元信息使用 db.log.ckpt 这一 db.log.* 形式的名字。
static const std::string CHECKPOINT_META_NAME = "db.log.ckpt";

// 干净关闭标记文件。
// 正常关闭（close_db）时创建；进程被强制终止（SIGKILL 等）时不会创建。
// open_db 时若该文件不存在，说明数据库目录来自一次未正常关闭的进程：
// 磁盘上的旧索引树可能处于"父节点已刷盘、子节点未落盘"的半落盘状态，
// 必须走崩溃恢复路径——从数据页全量重建索引，而不是直接打开旧索引树。
// 注意：该名字不在 db.log.* / wal/ 命名空间内，不会与 WAL 分片契约冲突。
static const std::string DB_CLEAN_SHUTDOWN_MARKER = ".clean_shutdown";

// replacer
static const std::string REPLACER_TYPE = "LRU";

static const std::string DB_META_NAME = "db.meta";
