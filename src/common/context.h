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
// 文件作用：执行上下文（Context）。贯穿单条 SQL 执行的会话状态：
//   锁管理器 / 日志管理器 / 当前事务 / 输出缓冲（data_send_ + offset_，供
//   CLI 与 Wire Protocol 文本发送）、MVCC/SSI 管理器指针、会话隔离级别与
//   ellipsis 截断标志。
// ============================================================================

#include "transaction/transaction.h"
#include "transaction/concurrency/lock_manager.h"
#include "recovery/log_manager.h"

class MvccManager;  // 前向声明
class SsiManager;   // 前向声明
namespace wire { class StreamResponse; class BatchResultCollector; }  // 前向声明（Wire Protocol 输出）

// class TransactionManager;

// used for data_send
static int const_offset = -1;

class Context {
public:
    // 构造函数：绑定锁管理器/日志管理器/当前事务，初始化文本输出缓冲与
    // 会话隔离级别（默认 REPEATABLE_READ）；mvcc/ssi 指针由执行入口后续设置
    Context (LockManager *lock_mgr, LogManager *log_mgr, 
            Transaction *txn, char *data_send = nullptr, int *offset = &const_offset)
        : lock_mgr_(lock_mgr), log_mgr_(log_mgr), txn_(txn),
          data_send_(data_send), offset_(offset), mvcc_mgr_(nullptr), ssi_mgr_(nullptr) {
            ellipsis_ = false;
            session_isolation_level_ = IsolationLevel::REPEATABLE_READ;  // 默认隔离级别
          }

    // TransactionManager *txn_mgr_;
    LockManager *lock_mgr_;
    LogManager *log_mgr_;
    Transaction *txn_;
    char *data_send_;
    int *offset_;
    bool ellipsis_;
    IsolationLevel session_isolation_level_;  // 当前会话的隔离级别
    MvccManager *mvcc_mgr_;                  // MVCC 版本管理器指针
    SsiManager *ssi_mgr_;                    // SSI 依赖管理器指针
    bool ssi_no_read_track_ = false;         // 为 true 时扫描不记录 SSI 读集合（用于 UPDATE/DELETE 的 rid 收集扫描）
    // 本语句是否在"无全局执行锁"下并行执行（= wire 层 exec_should_parallel 的结果）。
    // 为 true 时写路径行锁可用有限退避重试（吸收热点行竞争）；为 false（档位 0/1 或
    // 2PL 语句持 g_execute_mutex）时退避等待会阻塞持锁者提交形成语句级死锁窗口，
    // 必须保持 No-Wait 立即失败。默认 false = 保守。
    bool row_lock_wait_ = false;
    bool output_file_on_ = true;             // 是否向 output.txt 写入结果（受 "set output_file off" 控制）

    // ===== Wire Protocol (决赛) 输出通道 =====
    // 当 wire_stream_ 非空时，SELECT/DML 结果以类型化 frame 输出（EXEC_STREAM），
    // 而不是旧的文本表格；同时不写 output.txt。为空时保持旧文本协议（调试客户端）。
    wire::StreamResponse *wire_stream_ = nullptr;
    // EXEC_BATCH 模式下，query 结果收集到此处而不是逐个 frame 发送（由批执行器管理）。
    wire::BatchResultCollector *wire_batch_ = nullptr;

    // 旧文本协议缓冲区是否可写。
    // Wire Protocol 路径（EXEC_STREAM / EXEC_BATCH）构造 Context 时 data_send_ 为
    // nullptr、offset_ 指向 const_offset(-1)。此时任何 memcpy(data_send_ + *offset_)
    // 都是对 nullptr-1 的越界写。record_printer / show_tables / desc_table / help /
    // explain 等文本输出点必须先检查本函数，否则 EXEC_BATCH 里的 command 类语句会
    // 直接段错误。
    bool text_buffer_writable() const {
        return data_send_ != nullptr && offset_ != nullptr && *offset_ >= 0;
    }
};