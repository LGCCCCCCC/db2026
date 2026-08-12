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
// 文件作用：事务层基础定义：
//   TransactionState —— 事务状态机（GROWING/SHRINKING/COMMITTED/ABORTED）
//   IsolationLevel —— 隔离级别（含 MVCC/SER 判定辅助 is_mvcc_level / is_ssi_level）
//   WType —— 写操作类型（INSERT_TUPLE/DELETE_TUPLE/UPDATE_TUPLE）
//   WriteRecord —— 事务写操作记录（insert 只记 rid，delete/update 存旧值供回滚）
// ============================================================================

#include <atomic>
#include <memory>

#include "common/config.h"
#include "defs.h"
#include "record/rm_defs.h"

/* 标识事务状态 */
enum class TransactionState { DEFAULT, GROWING, SHRINKING, COMMITTED, ABORTED };

/* 系统的隔离级别，当前赛题中为可串行化隔离级别 */
enum class IsolationLevel { READ_UNCOMMITTED, REPEATABLE_READ, READ_COMMITTED, SNAPSHOT_ISOLATION, SERIALIZABLE };

/* 辅助函数：判断是否为 MVCC 快照隔离级别（SI 或 SER） */
inline bool is_mvcc_level(IsolationLevel level) {
    return level == IsolationLevel::SNAPSHOT_ISOLATION || level == IsolationLevel::SERIALIZABLE;
}
/* 辅助函数：判断是否为 SSI（Serializable Snapshot Isolation）级别 */
inline bool is_ssi_level(IsolationLevel level) {
    return level == IsolationLevel::SERIALIZABLE;
}

/* 事务写操作类型，包括插入、删除、更新三种操作 */
enum class WType { INSERT_TUPLE = 0, DELETE_TUPLE, UPDATE_TUPLE};

/**
 * @brief 事务的写操作记录，用于事务的回滚
 * INSERT
 * --------------------------------
 * | wtype | tab_name | tuple_rid |
 * --------------------------------
 * DELETE / UPDATE
 * ----------------------------------------------
 * | wtype | tab_name | tuple_rid | tuple_value |
 * ----------------------------------------------
 */
class WriteRecord {
   public:
    WriteRecord() = default;

    // constructor for insert operation
    WriteRecord(WType wtype, const std::string &tab_name, const Rid &rid)
        : wtype_(wtype), tab_name_(tab_name), rid_(rid) {}

    // constructor for delete & update operation
    WriteRecord(WType wtype, const std::string &tab_name, const Rid &rid, const RmRecord &record)
        : wtype_(wtype), tab_name_(tab_name), rid_(rid), record_(record) {}

    // constructor for update with post-image：额外保存更新后的记录。
    // 供 abort 回滚时做 first-committer-wins 判定：仅当当前物理值仍为本事务写入的
    // post-image 时才回滚，否则说明其他事务已提交覆盖，回滚会覆盖已提交值（Lost Update）。
    WriteRecord(WType wtype, const std::string &tab_name, const Rid &rid,
                const RmRecord &record, const RmRecord &post_record)
        : wtype_(wtype), tab_name_(tab_name), rid_(rid), record_(record),
          post_record_(std::make_unique<RmRecord>(post_record)) {}

    ~WriteRecord() = default;

    /** @return 旧记录（DELETE/UPDATE 回滚时的 pre-image） */
    inline RmRecord &GetRecord() { return record_; }

    // 更新后记录（post-image）。仅 UPDATE_TUPLE 经 5 参构造填充；其他写类型为 null。
    inline RmRecord &GetPostRecord() { return *post_record_; }
    inline bool HasPostRecord() const { return post_record_ != nullptr; }

    /** @return 本次写操作影响的堆记录位置 */
    inline Rid &GetRid() { return rid_; }

    /** @return 写操作类型（INSERT_TUPLE / DELETE_TUPLE / UPDATE_TUPLE） */
    inline WType &GetWriteType() { return wtype_; }

    /** @return 所属表名 */
    inline std::string &GetTableName() { return tab_name_; }

   private:
    WType wtype_;
    std::string tab_name_;
    Rid rid_;
    RmRecord record_;
    // UPDATE_TUPLE 专用：更新后的记录。unique_ptr 使 WriteRecord 不可拷贝，
    // 但本类只以指针形式存于事务写集（deque<WriteRecord*>），无拷贝需求。
    std::unique_ptr<RmRecord> post_record_;
};

/* 多粒度锁，加锁对象的类型，包括记录和表 */
enum class LockDataType { TABLE = 0, RECORD = 1 };

/**
 * @description: 加锁对象的唯一标识
 */
class LockDataId {
   public:
    /* 表级锁 */
    LockDataId(int fd, LockDataType type) {
        assert(type == LockDataType::TABLE);
        fd_ = fd;
        type_ = type;
        rid_.page_no = -1;
        rid_.slot_no = -1;
    }

    /* 行级锁 */
    LockDataId(int fd, const Rid &rid, LockDataType type) {
        assert(type == LockDataType::RECORD);
        fd_ = fd;
        rid_ = rid;
        type_ = type;
    }

    /** @brief 编码为哈希用的 64 位整型（表锁用 fd；行锁按 类型|fd|page|slot 拼位） */
    inline int64_t Get() const {
        if (type_ == LockDataType::TABLE) {
            // fd_
            return static_cast<int64_t>(fd_);
        } else {
            // fd_, rid_.page_no, rid.slot_no
            return ((static_cast<int64_t>(type_)) << 63) | ((static_cast<int64_t>(fd_)) << 31) |
                   ((static_cast<int64_t>(rid_.page_no)) << 16) | rid_.slot_no;
        }
    }

    /** @brief 判等：类型与 fd 相同，行锁还需 rid 相同 */
    bool operator==(const LockDataId &other) const {
        if (type_ != other.type_) return false;
        if (fd_ != other.fd_) return false;
        return rid_ == other.rid_;
    }
    int fd_;
    Rid rid_;
    LockDataType type_;
};

template <>
struct std::hash<LockDataId> {
    size_t operator()(const LockDataId &obj) const { return std::hash<int64_t>()(obj.Get()); }
};

/* 事务回滚原因 */
enum class AbortReason {
    LOCK_ON_SHIRINKING = 0,
    UPGRADE_CONFLICT,
    DEADLOCK_PREVENTION,
    WRITE_WRITE_CONFLICT,      // MVCC 同一记录上的写写冲突（SI/SER 通用）
    UNIQUE_KEY_CONFLICT,       // 唯一索引键冲突（并发事务读到相同序号插入同一键，如
                               // NewOrder 并发撞 d_next_o_id —— 属正常并发写写冲突，
                               // 应可重试 abort 而非致命 ERROR）
    TARGET_NOT_VISIBLE,        // 写操作目标行对事务快照不可见（对齐：不静默跳过）
    SSI_DANGEROUS_STRUCTURE    // SER 下新增 rw 反依赖形成 SSI 危险结构
};

/* 事务回滚异常，在rmdb.cpp中进行处理 */
class TransactionAbortException : public std::exception {
    txn_id_t txn_id_;
    AbortReason abort_reason_;

   public:
    // 构造函数：记录被 abort 的事务 ID 与回滚原因
    explicit TransactionAbortException(txn_id_t txn_id, AbortReason abort_reason)
        : txn_id_(txn_id), abort_reason_(abort_reason) {}

    /** @return 被回滚的事务 ID */
    txn_id_t get_transaction_id() { return txn_id_; }
    /** @return 回滚原因枚举（写写冲突/唯一键冲突/SSI 危险结构等） */
    AbortReason GetAbortReason() { return abort_reason_; }
    /** @brief 生成人类可读的回滚原因描述（rmdb.cpp 捕获后输出） */
    std::string GetInfo() {
        switch (abort_reason_) {
            case AbortReason::LOCK_ON_SHIRINKING: {
                return "Transaction " + std::to_string(txn_id_) +
                       " aborted because it cannot request locks on SHRINKING phase\n";
            } break;

            case AbortReason::UPGRADE_CONFLICT: {
                return "Transaction " + std::to_string(txn_id_) +
                       " aborted because another transaction is waiting for upgrading\n";
            } break;

            case AbortReason::DEADLOCK_PREVENTION: {
                return "Transaction " + std::to_string(txn_id_) + " aborted for deadlock prevention\n";
            } break;

            case AbortReason::WRITE_WRITE_CONFLICT: {
                return "Transaction " + std::to_string(txn_id_) +
                       " aborted due to write-write conflict\n";
            } break;

            case AbortReason::UNIQUE_KEY_CONFLICT: {
                return "Transaction " + std::to_string(txn_id_) +
                       " aborted due to unique key constraint conflict\n";
            } break;

            case AbortReason::TARGET_NOT_VISIBLE: {
                return "Transaction " + std::to_string(txn_id_) +
                       " aborted because the target record is not visible to its snapshot\n";
            } break;

            case AbortReason::SSI_DANGEROUS_STRUCTURE: {
                return "Transaction " + std::to_string(txn_id_) +
                       " aborted due to SSI dangerous structure\n";
            } break;

            default: {
                return "Transaction aborted\n";
            } break;
        }
    }
};