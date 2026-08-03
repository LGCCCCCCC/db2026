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
static constexpr int PAGE_SIZE = 4096;                                        // size of a data page in byte  4KB
// 缓冲池容量对齐决赛数据规模：正式性能库为 150 万订单 × 5-15 行 order_line
// （750-2250 万行）+ 50 仓 stock 等，数据总量约 4-5GB。2GB（524288 页）在负载运行
// 一段时间（缓冲池填满）后开始持续缺页抖动：StockLevel 全仓扫描单次访问数千页，
// 每次缺页淘汰+读盘叠加全局执行锁排队，实测云端负载 153s 处单条 EXEC_BATCH 超过
// 60s 响应截止（RMDB-BENCHMARK-TIMEOUT，卡在后续 NewOrder 的 BEGIN 排队等锁）。
// 参考实现（高性能参考）为 262144 页 × 8KB = 2GB 容量、8KB 页使缺页次数减半；
// 本实现 4KB 页，取 786432 页 = 3GB，在评测机内存安全的前提下尽可能驻留热点数据。
static constexpr int BUFFER_POOL_SIZE = 786432;                               // size of buffer pool 3GB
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

// 干净关闭标记：close_db() 在所有数据页/索引页/元数据落盘后写入。
// 下次 open_db() 检测到该标记说明此前是正常退出，索引可直接复用磁盘状态；
// 否则（SIGKILL/崩溃）判定为非干净关闭，需销毁并重建索引树。
// db.clean 不属于 db.log.* 命名空间，不会被误认为 WAL 分片。
static const std::string DB_CLEAN_SHUTDOWN_MARKER = "db.clean";

// replacer
static const std::string REPLACER_TYPE = "LRU";

static const std::string DB_META_NAME = "db.meta";
