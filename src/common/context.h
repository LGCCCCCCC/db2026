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

#include <cstdint>
#include <vector>

#include "transaction/transaction.h"
#include "transaction/concurrency/lock_manager.h"
#include "recovery/log_manager.h"
#include "system/sm_meta.h"

class TransactionManager;

struct TypedQueryResult {
    std::vector<ColMeta> columns;
    std::vector<std::vector<char>> rows;

    void clear() {
        columns.clear();
        rows.clear();
    }
};

class TypedQuerySink {
   public:
    virtual ~TypedQuerySink() = default;
    virtual void begin(const std::vector<ColMeta> &columns) = 0;
    virtual void row(const std::vector<ColMeta> &columns, const RmRecord &record) = 0;
    virtual void end(std::uint64_t row_count) = 0;
};

// class TransactionManager;

// used for data_send
static int const_offset = -1;

class Context {
public:
    Context (LockManager *lock_mgr, LogManager *log_mgr,
            Transaction *txn, char *data_send = nullptr, int *offset = &const_offset,
            TransactionManager *txn_mgr = nullptr, IsolationLevel *session_isolation = nullptr,
            TypedQueryResult *typed_result = nullptr, TypedQuerySink *typed_sink = nullptr)
        : lock_mgr_(lock_mgr), log_mgr_(log_mgr), txn_(txn),
          data_send_(data_send), offset_(offset), txn_mgr_(txn_mgr), session_isolation_(session_isolation),
          typed_result_(typed_result), typed_sink_(typed_sink) {
            ellipsis_ = false;
          }

    // TransactionManager *txn_mgr_;
    LockManager *lock_mgr_;
    LogManager *log_mgr_;
    Transaction *txn_;
    char *data_send_;
    int *offset_;
    TransactionManager *txn_mgr_;
    IsolationLevel *session_isolation_;
    TypedQueryResult *typed_result_;
    TypedQuerySink *typed_sink_;
    bool ellipsis_;
    // true: SELECT 扫描需要登记 SERIALIZABLE 的读集合/谓词读；
    // false: UPDATE/DELETE 内部找目标行的扫描不登记为用户 SELECT 谓词读。
    bool record_select_ = true;
};
