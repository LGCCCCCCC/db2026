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
// 文件作用：执行层公共辅助函数（MVCC 版本可见性相关）：
//   ReconstructTuple —— 根据基础元组 + 撤销日志（UndoLog）重建当前事务
//                       可见的元组版本
//   IsWriteWriteConflict —— 判定写写冲突（元组时间戳 vs 事务快照）
//
// 被 DML 执行器（insert/delete/update）与 MVCC 管理器共用。
// ============================================================================

#include <vector>
#include <optional>


#include "transaction/transaction.h"
#include "transaction/transaction_manager.h"
#include "common/common.h"

// 根据基础元组 + 事务撤销日志（UndoLog 链）重建当前事务可见的元组版本；
// 返回空 optional 表示该元组对当前事务不可见（全部日志回滚后无历史版本）
auto ReconstructTuple(const TabMeta *schema, const RmRecord &base_tuple, const TupleMeta &base_meta,
                      const std::vector<UndoLog> &undo_logs) -> std::optional<RmRecord>;


// 判定写写冲突：元组时间戳 tuple_ts 是否晚于事务快照（晚于则说明事务开始后
// 元组被其他事务修改过，需要读旧版本或触发冲突处理）
auto IsWriteWriteConflict(timestamp_t tuple_ts, Transaction *txn) -> bool;
