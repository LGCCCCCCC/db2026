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
// 文件作用：事务对象（Transaction）。记录事务 ID、隔离级别、状态机、
//   写集合（WriteRecord 链表，供回滚/撤销）、锁集合与索引写集合
//   （abort 时同步恢复索引条目）。
//   UndoLink —— MVCC 版本链上前版本链接（txn_id + 日志索引）
//   UndoLog —— 撤销日志（删除标记 / 修改字段 / 旧值 / 时间戳 / 前版本链接）
// 并发控制见 transaction_manager.h / mvcc_manager.h / ssi_manager.h。
// ============================================================================

#include <atomic>
#include <deque>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

#include "common/common.h"
#include "transaction/txn_defs.h"
#include "record/rm_defs.h"

/** 表示此tuple的前一个版本的链接 */
struct UndoLink {
  /* 之前的版本可以在其中的事务中找到 */
  txn_id_t prev_txn_{INVALID_TXN_ID};
  /* 在 `prev_txn_` 中前一个版本的日志索引 */
  int prev_log_idx_{0};

  friend auto operator==(const UndoLink &a, const UndoLink &b) {
    return a.prev_txn_ == b.prev_txn_ && a.prev_log_idx_ == b.prev_log_idx_;
  }

  friend auto operator!=(const UndoLink &a, const UndoLink &b) { return !(a == b); }

  /* Checks if the undo link points to something. */
  bool IsValid() { return prev_txn_ != INVALID_TXN_ID; }
};

struct UndoLog {
  /* 此日志是否为删除标记 */
  bool is_deleted_;
  /* 此撤销日志修改的字段 */
  std::vector<bool> modified_fields_;
  /* 修改后的字段 */
  std::vector<Value> tuple_;
  RmRecord* tuple_test_;
  /* 此撤销日志的时间戳 */
  timestamp_t ts_{INVALID_TS};
  /* 撤销日志的前一个版本 */
  UndoLink prev_version_{};
};


class Transaction {
   public:
    // 构造函数：初始化事务 ID 与隔离级别，创建写集/锁集/索引页集，记录创建线程与 prev_lsn
    explicit Transaction(txn_id_t txn_id, IsolationLevel isolation_level = IsolationLevel::REPEATABLE_READ)
        : state_(TransactionState::DEFAULT), isolation_level_(isolation_level), txn_id_(txn_id) {
        write_set_ = std::make_shared<std::deque<WriteRecord *>>();
        lock_set_ = std::make_shared<std::unordered_set<LockDataId>>();
        index_latch_page_set_ = std::make_shared<std::deque<Page *>>();
        index_deleted_page_set_ = std::make_shared<std::deque<Page*>>();
        prev_lsn_ = INVALID_LSN;
        thread_id_ = std::this_thread::get_id();
    }

    ~Transaction() = default;

    // ---- 身份与线程 ----
    /** @return 事务 ID */
    inline txn_id_t get_transaction_id() { return txn_id_; }

    /** @return 创建/执行本事务的线程 ID */
    inline std::thread::id get_thread_id() { return thread_id_; }

    // ---- 事务模式（显式事务 / 单条 SQL 隐式事务）----
    inline void set_txn_mode(bool txn_mode) { txn_mode_ = txn_mode; }
    inline bool get_txn_mode() { return txn_mode_; }

    // ---- MVCC 快照 ----
    /** @brief 设置事务开始时间戳（begin 时 = 最后已发布提交时间戳） */
    inline void set_start_ts(timestamp_t start_ts) { start_ts_ = start_ts; }
    /** @return 事务开始时间戳（快照点） */
    inline timestamp_t get_start_ts() { return start_ts_; }

    /** @brief 记录 begin 时的活跃事务集合（MVCC 可见性判定用） */
    inline void set_active_at_begin(const std::set<txn_id_t>& active) { active_at_begin_ = active; }
    inline const std::set<txn_id_t>& get_active_at_begin() { return active_at_begin_; }

    // ---- 隔离级别 ----
    inline IsolationLevel get_isolation_level() { return isolation_level_; }
    inline void set_isolation_level(IsolationLevel level) { isolation_level_ = level; }

    // ---- 事务状态机 ----
    inline TransactionState get_state() { return state_; }
    inline void set_state(TransactionState state) { state_ = state; }

    // ---- WAL 恢复链 ----
    inline lsn_t get_prev_lsn() { return prev_lsn_; }
    inline void set_prev_lsn(lsn_t prev_lsn) { prev_lsn_ = prev_lsn; }

    // ---- 写集合（回滚/提交依据）----
    inline std::shared_ptr<std::deque<WriteRecord *>> get_write_set() { return write_set_; }  
    inline void append_write_record(WriteRecord* write_record) { write_set_->push_back(write_record); }

    // ---- 索引页集合（abort 时同步恢复索引条目）----
    inline std::shared_ptr<std::deque<Page*>> get_index_deleted_page_set() { return index_deleted_page_set_; }
    inline void append_index_deleted_page(Page* page) { index_deleted_page_set_->push_back(page); }

    inline std::shared_ptr<std::deque<Page*>> get_index_latch_page_set() { return index_latch_page_set_; }
    inline void append_index_latch_page_set(Page* page) { index_latch_page_set_->push_back(page); }

    // ---- 锁集合 ----
    inline std::shared_ptr<std::unordered_set<LockDataId>> get_lock_set() { return lock_set_; }

    // ---- MVCC 时间戳 ----
    /** @return 读时间戳（与 start_ts 对齐的快照） */
    inline timestamp_t get_read_ts() const { return read_ts_; }
    /** @return 提交时间戳（commit 时分配） */
    inline timestamp_t get_commit_ts() const { return commit_ts_; }

    // 对齐：checkpoint 活跃事务 gate。
    // 事务在 begin 时获取 checkpoint_gate_ 共享锁并持有到 commit/abort，
    // checkpoint 请求后等待全部存量事务排空再取独占锁。
    void acquire_checkpoint_guard(std::shared_mutex &gate) {
        if (!checkpoint_guard_.owns_lock()) {
            checkpoint_guard_ = std::shared_lock<std::shared_mutex>(gate);
        }
    }

    void release_checkpoint_guard() {
        if (checkpoint_guard_.owns_lock()) {
            checkpoint_guard_.unlock();
        }
    }

    /** 修改现有的撤销日志 */
    inline auto ModifyUndoLog(int log_idx, UndoLog new_log) {
        std::scoped_lock<std::mutex> lck(latch_);
        undo_logs_[log_idx] = std::move(new_log);
      }

    /** @return 此事务中撤销日志的索引 */
    inline auto AppendUndoLog(UndoLog log) -> UndoLink {
        std::scoped_lock<std::mutex> lck(latch_);
        undo_logs_.emplace_back(std::move(log));
        return {txn_id_, static_cast<int>(undo_logs_.size() - 1)};
      }
    inline auto GetUndoLog(size_t log_id) -> UndoLog {
        std::scoped_lock<std::mutex> lck(latch_);
        return undo_logs_[log_id];
      }

    /** @return 撤销日志的数量 */
    inline auto GetUndoLogNum() -> size_t {
        std::scoped_lock<std::mutex> lck(latch_);
        return undo_logs_.size();
      }


   private:
    bool txn_mode_;                   // 用于标识当前事务为显式事务还是单条SQL语句的隐式事务
    TransactionState state_;          // 事务状态
    IsolationLevel isolation_level_;  // 事务的隔离级别，默认隔离级别为可串行化
    std::thread::id thread_id_;       // 当前事务对应的线程id
    lsn_t prev_lsn_;                  // 当前事务执行的最后一条操作对应的lsn，用于系统故障恢复
    txn_id_t txn_id_;                 // 事务的ID，唯一标识符
    timestamp_t start_ts_;            // 事务的开始时间戳
    std::set<txn_id_t> active_at_begin_;  // 事务开始时的活跃事务快照 (用于MVCC可见性)

    std::shared_ptr<std::deque<WriteRecord *>> write_set_;  // 事务包含的所有写操作
    std::shared_ptr<std::unordered_set<LockDataId>> lock_set_;  // 事务申请的所有锁
    std::shared_ptr<std::deque<Page*>> index_latch_page_set_;          // 维护事务执行过程中加锁的索引页面
    std::shared_ptr<std::deque<Page*>> index_deleted_page_set_;    // 维护事务执行过程中删除的索引页面

  std::atomic<timestamp_t> read_ts_{0};
  /** 提交时间戳 */
  std::atomic<timestamp_t> commit_ts_{INVALID_TS};
  /**
  * @brief 存储撤销日志。
  * 其他撤销日志/表堆将存储 (txn_id, index) 对，因此只能向此vector中追加内容或就地更新内容，而不能删除任何内容。
  */
  std::vector<UndoLog> undo_logs_;
  /** 用于访问事务级撤销日志的锁。 */
  std::mutex latch_;
  // 对齐：checkpoint gate 共享锁。begin 时获取、commit/abort 时释放。
  std::shared_lock<std::shared_mutex> checkpoint_guard_;
};
