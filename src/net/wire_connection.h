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
// Wire Protocol 连接处理：握手后进入请求循环，分发 EXEC_STREAM / PREPARE_SET /
// EXEC_BATCH，并按协议编码响应。
//
// 该头文件依赖 rmdb.cpp 中的全局管理器（通过 WireDeps 结构注入），把 SQL 执行
// 委托给现有的 analyze -> optimizer -> portal 管线，只替换网络编解码层。
// ============================================================================

#include <pthread.h>
#include <memory>
#include <string>
#include <vector>
#include <mutex>

#include "wire_protocol.h"
#include "wire_io.h"
#include "wire_response.h"
#include "wire_session.h"

#include "errors.h"
#include "common/context.h"
#include "analyze/analyze.h"
#include "optimizer/optimizer.h"
#include "optimizer/planner.h"
#include "portal.h"
#include "execution/execution_manager.h"
#include "transaction/transaction_manager.h"
#include "recovery/log_manager.h"
#include "parser/parser.h"

namespace wire {

// 注入给连接处理的全局依赖（均由 rmdb.cpp 拥有）
struct WireDeps {
    SmManager *sm_manager;
    TransactionManager *txn_manager;
    Planner *planner;
    Optimizer *optimizer;
    QlManager *ql_manager;
    LogManager *log_manager;
    Portal *portal;
    Analyze *analyze;
    pthread_mutex_t *parser_mutex;   // 保护 flex/bison 全局状态
};

// 参数替换：把 typed value 安全地拼回 SQL 模板的 $n 占位符。
// INT/FLOAT 直接格式化；CHAR 用单引号包裹并转义内部单引号，避免注入。
std::string bind_params(const std::string &tmpl,
                        const std::vector<SqlType> &param_types,
                        const std::vector<std::string> &param_literals);

// 处理单个 Wire 连接（已完成握手）。fd 为已连接 socket。
void handle_wire_connection(int fd, const WireDeps &deps);

}  // namespace wire
