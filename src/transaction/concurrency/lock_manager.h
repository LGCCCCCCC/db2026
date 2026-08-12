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
#include <condition_variable>
#include "transaction/transaction.h"

static const std::string GroupLockModeStr[10] = {"NON_LOCK", "IS", "IX", "S", "X", "SIX"};

class LockManager {
    /* 加锁类型，包括共享锁、排他锁、意向共享锁、意向排他锁、SIX（意向排他锁+共享锁） */
    enum class LockMode { SHARED, EXLUCSIVE, INTENTION_SHARED, INTENTION_EXCLUSIVE, S_IX };

    /* 用于标识加锁队列中排他性最强的锁类型，例如加锁队列中有SHARED和EXLUSIVE两个加锁操作，则该队列的锁模式为X */
    enum class GroupLockMode { NON_LOCK, IS, IX, S, X, SIX};

    /* 事务的加锁申请 */
    class LockRequest {
    public:
        // 构造：记录申请事务与锁模式，初始未授予
        LockRequest(txn_id_t txn_id, LockMode lock_mode)
            : txn_id_(txn_id), lock_mode_(lock_mode), granted_(false) {}

        txn_id_t txn_id_;   // 申请加锁的事务ID
        LockMode lock_mode_;    // 事务申请加锁的类型
        bool granted_;          // 该事务是否已经被赋予锁
    };

    /* 数据项上的加锁队列 */
    class LockRequestQueue {
    public:
        std::list<LockRequest> request_queue_;  // 加锁队列
        std::condition_variable cv_;            // 条件变量，用于唤醒正在等待加锁的申请，在no-wait策略下无需使用
        GroupLockMode group_lock_mode_ = GroupLockMode::NON_LOCK;   // 加锁队列的锁模式
    };

public:
    // 默认构造/析构：锁表为空
    LockManager() {}

    ~LockManager() {}

    /** @brief 申请行级共享锁（S）：无排他冲突直接授予；有冲突按 wait-die 死锁预防 */
    bool lock_shared_on_record(Transaction* txn, const Rid& rid, int tab_fd);

    /** @brief 申请行级排他锁（X）：任何其他事务持锁即冲突；按 wait-die 死锁预防 */
    bool lock_exclusive_on_record(Transaction* txn, const Rid& rid, int tab_fd);

    // No-Wait 版行排他锁：冲突时立即返回 false（不阻塞、不抛异常），调用方负责
    // abort 当前事务。供 MVCC（快照/SER）写路径使用，保证同一行的物理写串行化，
    // 又避免无超时 cv_.wait 在 g_execute_mutex 下形成环状死锁。
    bool lock_exclusive_on_record_nowait(Transaction* txn, const Rid& rid, int tab_fd);

    // No-Wait 行排他锁 + 有限退避重试：冲突时短暂 sleep 后重试（上限次数），吸收
    // 热点行（TPC-C district/stock）的瞬时竞争，避免"冲突即 abort"的重试风暴。
    // 等待者不持有目标锁 → 无循环等待（保持 No-Wait 防死锁本质）；超时仍失败则
    // 返回 false，调用方按原语义 abort。参数经 RMDB_LOCK_RETRIES / RMDB_LOCK_RETRY_US 调节。
    bool lock_exclusive_on_record_nowait_retry(Transaction* txn, const Rid& rid, int tab_fd);

    /** @brief 申请表级共享锁（S）：与 X/IX/SIX 冲突；按 wait-die 死锁预防 */
    bool lock_shared_on_table(Transaction* txn, int tab_fd);

    /** @brief 申请表级排他锁（X）：任何其他事务持锁即冲突；按 wait-die 死锁预防 */
    bool lock_exclusive_on_table(Transaction* txn, int tab_fd);

    /** @brief 申请表级意向共享锁（IS）：与 X/SIX 冲突 */
    bool lock_IS_on_table(Transaction* txn, int tab_fd);

    /** @brief 申请表级意向排他锁（IX）：与 S/X/SIX 冲突 */
    bool lock_IX_on_table(Transaction* txn, int tab_fd);

    /** @brief 释放指定数据项上的锁，更新队列组模式并唤醒等待者，空队列则删除表项 */
    bool unlock(Transaction* txn, LockDataId lock_data_id);

private:
    std::mutex latch_;      // 用于锁表的并发
    std::unordered_map<LockDataId, LockRequestQueue> lock_table_;   // 全局锁表
};
