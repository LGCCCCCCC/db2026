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

#include <mutex>
#include <vector>

#include "transaction/transaction.h"

/**
 * @brief 追踪所有活跃读时间戳，维护 GC 安全水位（最小活跃 start_ts）。
 *
 * B3-2：参考库语义。current_reads_ 保存所有已 begin 未结束事务的 start_ts，
 * watermark_ 恒为其中的最小值。无活跃事务时 GetWatermark() 返回 INVALID_TS，
 * 与 MvccManager 的"无活跃事务"语义保持一致（空集回退 commit_ts_ 仅存在于
 * watermark_ 内部字段，供水位单调推进用）。
 */
class Watermark {
public:
  explicit Watermark(timestamp_t commit_ts) : commit_ts_(commit_ts), watermark_(commit_ts) {}

  void AddTxn(timestamp_t read_ts);

  void RemoveTxn(timestamp_t read_ts);

  /** 调用者应在从水印中移除事务之前更新提交时间戳，以便我们能够正确跟踪水印。 */
  void UpdateCommitTs(timestamp_t commit_ts);

  /** 在一个临界区内推进提交前沿并移除已结束事务（避免水位回退）。 */
  void FinishTxn(timestamp_t read_ts, timestamp_t commit_ts);

  /**
   * 返回当前水位。无任何活跃读事务时返回 INVALID_TS；
   * 否则返回所有活跃读时间戳的最小值。
   */
  timestamp_t GetWatermark();

  mutable timestamp_t commit_ts_;

  timestamp_t watermark_;

  std::vector<timestamp_t> current_reads_;

private:
  std::mutex latch_;
};
