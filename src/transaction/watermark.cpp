/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

// ============================================================================
// 文件头注释（2026 备赛注释工程：仅增加注释，未改动任何代码）
// ----------------------------------------------------------------------------
// 文件作用：Watermark 实现。AddTxn/RemoveTxn 维护活跃读集合并重算水位，
//   UpdateCommitTs 单调推进提交前沿（取 max 防并发结束顺序导致的回退），
//   FinishTxn 在临界区内推进前沿并移除已结束事务。
// ============================================================================

#include "transaction/watermark.h"

#include <algorithm>


// 登记新活跃事务：追加 start_ts 到活跃读集合；若为第一个或小于当前水位则下推水位
auto Watermark::AddTxn(timestamp_t read_ts) -> void {
    std::lock_guard<std::mutex> guard(latch_);
    current_reads_.push_back(read_ts);
    if (current_reads_.size() == 1 || read_ts < watermark_) {
        watermark_ = read_ts;
    }
}

// 移除已结束事务：从活跃读集合中删除（与末尾元素交换后弹出），
// 随后重算水位 —— 集合空时回退提交前沿 commit_ts_，否则取剩余最小值
auto Watermark::RemoveTxn(timestamp_t read_ts) -> void {
    std::lock_guard<std::mutex> guard(latch_);
    auto iter = std::find(current_reads_.begin(), current_reads_.end(), read_ts);
    if (iter == current_reads_.end()) {
        return;
    }
    *iter = current_reads_.back();
    current_reads_.pop_back();
    watermark_ = current_reads_.empty()
                     ? commit_ts_
                     : *std::min_element(current_reads_.begin(), current_reads_.end());
}

auto Watermark::UpdateCommitTs(timestamp_t commit_ts) -> void {
    std::lock_guard<std::mutex> guard(latch_);
    // 提交前沿只进不退：并发事务可能以与分配相反的顺序结束，取 max 防止水位回退。
    if (commit_ts > commit_ts_) {
        commit_ts_ = commit_ts;
    }
    if (current_reads_.empty()) {
        watermark_ = commit_ts_;
    }
}

auto Watermark::FinishTxn(timestamp_t read_ts, timestamp_t commit_ts) -> void {
    std::lock_guard<std::mutex> guard(latch_);
    // 单临界区内"推进提交前沿 + 移除结束事务"，避免先移除导致水位回退再推进的中间态。
    if (commit_ts > commit_ts_) {
        commit_ts_ = commit_ts;
    }
    auto iter = std::find(current_reads_.begin(), current_reads_.end(), read_ts);
    if (iter != current_reads_.end()) {
        *iter = current_reads_.back();
        current_reads_.pop_back();
    }
    watermark_ = current_reads_.empty()
                     ? commit_ts_
                     : *std::min_element(current_reads_.begin(), current_reads_.end());
}

auto Watermark::GetWatermark() -> timestamp_t {
    std::lock_guard<std::mutex> guard(latch_);
    // 空集返回 commit_ts_（最近已结束事务的提交前沿），对齐 
    // 的无活跃事务 horizon 语义：无活跃事务时水位 = 当前提交前沿而非无穷大。
    // 【为什么改】旧实现空集返回 INVALID_TS（极大值），gc_retired_versions 会把它
    // 视为"无穷大水位"一次性回收全部退役批次，并在 gc_one_rid 里把
    // delete_ts <= max 的【所有】历史层裁掉（只留最新存活层）。该行为在"GC 锁外
    // 执行 + 并发 begin"的时序下依赖"无活跃事务 = 无读者"的论证；改用 commit_ts_
    // 后，无活跃事务时 GC 只回收"删除早于提交前沿"的层，行为与完全一致，
    // 不再依赖该论证（消除"并发 begin 恰好插在 GC 取水位与删层之间"的理论窗口）。
    // 无活跃事务时确实没有读者，commit_ts_ 是安全水位：任何新 begin 的快照
    // （last_commit_ts_ >= commit_ts_）都晚于 commit_ts_ 之前的所有提交层。
    if (current_reads_.empty()) {
        return commit_ts_;
    }
    return watermark_;
}
