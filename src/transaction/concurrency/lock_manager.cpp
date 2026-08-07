/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You can obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OR ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#include "lock_manager.h"
#include "transaction/transaction.h"
#include "common/exception.h"
#include <cstdlib>
#include <chrono>
#include <thread>
#include <iostream>

/**
 * @description: 申请行级共享锁
 * @return {bool} 加锁是否成功
 * @param {Transaction*} txn 要申请锁的事务对象指针
 * @param {Rid&} rid 加锁的目标记录ID 记录所在的表的fd
 * @param {int} tab_fd
 */
bool LockManager::lock_shared_on_record(Transaction* txn, const Rid& rid, int tab_fd) {
    LockDataId lock_data_id(tab_fd, rid, LockDataType::RECORD);

    std::unique_lock<std::mutex> lock(latch_);
    
    // 检查事务状态
    if (txn->get_state() == TransactionState::SHRINKING) {
        txn->set_state(TransactionState::ABORTED);
        throw TransactionAbortException(txn->get_transaction_id(),
                                          AbortReason::LOCK_ON_SHIRINKING);
    }

    auto& request_queue = lock_table_[lock_data_id];

    // 检查是否已经持有锁
    for (auto& request : request_queue.request_queue_) {
        if (request.txn_id_ == txn->get_transaction_id() && request.granted_) {
            return true;  // 已经持有锁
        }
    }

    // 检查是否有冲突（如果有排他锁被其他事务持有）
    bool has_conflict = false;
    for (auto& request : request_queue.request_queue_) {
        if (request.txn_id_ != txn->get_transaction_id() && request.granted_) {
            if (request.lock_mode_ == LockMode::EXLUCSIVE) {
                has_conflict = true;
                break;
            }
        }
    }

    if (!has_conflict) {
        // 可以直接授予
        request_queue.request_queue_.emplace_back(txn->get_transaction_id(), LockMode::SHARED);
        request_queue.request_queue_.back().granted_ = true;
        request_queue.group_lock_mode_ = GroupLockMode::S;
        txn->get_lock_set()->insert(lock_data_id);
        return true;
    }

    // 有冲突，使用 wait-die 策略进行死锁预防
    for (auto& request : request_queue.request_queue_) {
        if (request.txn_id_ != txn->get_transaction_id() && request.granted_) {
            if (txn->get_transaction_id() > request.txn_id_) {
                // Die: 当前事务ID更大（更年轻），直接中止
                txn->set_state(TransactionState::ABORTED);
                throw TransactionAbortException(txn->get_transaction_id(),
                                                AbortReason::DEADLOCK_PREVENTION);
            }
        }
    }

    // Wait: 当前事务ID更小（更老），可以等待
    request_queue.request_queue_.emplace_back(txn->get_transaction_id(), LockMode::SHARED);
    request_queue.cv_.wait(lock, [&]() {
        // 检查是否被授予或事务已中止
        if (txn->get_state() == TransactionState::ABORTED) return true;
        for (auto& req : request_queue.request_queue_) {
            if (req.txn_id_ == txn->get_transaction_id() && req.granted_) return true;
        }
        return false;
    });

    if (txn->get_state() == TransactionState::ABORTED) {
        // 清理等待队列中的请求
        request_queue.request_queue_.remove_if(
            [txn](const LockRequest& req) { return req.txn_id_ == txn->get_transaction_id(); });
        throw TransactionAbortException(txn->get_transaction_id(),
                                        AbortReason::DEADLOCK_PREVENTION);
    }

    txn->get_lock_set()->insert(lock_data_id);
    return true;
}

/**
 * @description: 申请行级排他锁
 * @return {bool} 加锁是否成功
 * @param {Transaction*} txn 要申请锁的事务对象指针
 * @param {Rid&} rid 加锁的目标记录ID
 * @param {int} tab_fd 记录所在的表的fd
 */
bool LockManager::lock_exclusive_on_record(Transaction* txn, const Rid& rid, int tab_fd) {
    LockDataId lock_data_id(tab_fd, rid, LockDataType::RECORD);

    std::unique_lock<std::mutex> lock(latch_);
    
    // 检查事务状态
    if (txn->get_state() == TransactionState::SHRINKING) {
        txn->set_state(TransactionState::ABORTED);
        throw TransactionAbortException(txn->get_transaction_id(),
                                          AbortReason::LOCK_ON_SHIRINKING);
    }

    auto& request_queue = lock_table_[lock_data_id];

    // 检查是否已经持有排他锁
    for (auto& request : request_queue.request_queue_) {
        if (request.txn_id_ == txn->get_transaction_id() && request.granted_ &&
            request.lock_mode_ == LockMode::EXLUCSIVE) {
            return true;  // 已经持有排他锁
        }
    }

    // 检查是否有冲突（如果有任何其他事务持有锁）
    bool has_conflict = false;
    txn_id_t conflict_txn_id = INVALID_TXN_ID;
    for (auto& request : request_queue.request_queue_) {
        if (request.txn_id_ != txn->get_transaction_id() && request.granted_) {
            has_conflict = true;
            conflict_txn_id = request.txn_id_;
            break;
        }
    }

    if (!has_conflict) {
        // 可以直接授予
        request_queue.request_queue_.emplace_back(txn->get_transaction_id(), LockMode::EXLUCSIVE);
        request_queue.request_queue_.back().granted_ = true;
        request_queue.group_lock_mode_ = GroupLockMode::X;
        txn->get_lock_set()->insert(lock_data_id);
        return true;
    }

    // 有冲突，使用 wait-die 策略进行死锁预防
    for (auto& request : request_queue.request_queue_) {
        if (request.txn_id_ != txn->get_transaction_id() && request.granted_) {
            if (txn->get_transaction_id() > request.txn_id_) {
                // Die: 当前事务ID更大（更年轻），直接中止
                txn->set_state(TransactionState::ABORTED);
                throw TransactionAbortException(txn->get_transaction_id(),
                                                AbortReason::DEADLOCK_PREVENTION);
            }
        }
    }

    // Wait: 当前事务ID更小（更老），可以等待
    request_queue.request_queue_.emplace_back(txn->get_transaction_id(), LockMode::EXLUCSIVE);
    request_queue.cv_.wait(lock, [&]() {
        if (txn->get_state() == TransactionState::ABORTED) return true;
        for (auto& req : request_queue.request_queue_) {
            if (req.txn_id_ == txn->get_transaction_id() && req.granted_) return true;
        }
        return false;
    });

    if (txn->get_state() == TransactionState::ABORTED) {
        request_queue.request_queue_.remove_if(
            [txn](const LockRequest& req) { return req.txn_id_ == txn->get_transaction_id(); });
        throw TransactionAbortException(txn->get_transaction_id(),
                                        AbortReason::DEADLOCK_PREVENTION);
    }

    txn->get_lock_set()->insert(lock_data_id);
    return true;
}

/**
 * @description: 申请行级排他锁（No-Wait 版）
 * @return {bool} 加锁是否成功；冲突时立即返回 false，不阻塞、不抛异常
 * @param {Transaction*} txn 要申请锁的事务对象指针
 * @param {Rid&} rid 加锁的目标记录ID
 * @param {int} tab_fd 记录所在的表的fd
 *
 * 供 MVCC（快照/SER）写路径使用：与 mark_delete 的 MVCC 写写冲突检测互补，
 * 保证同一行的物理写串行化（使恢复期 undo 的 pre-image 永远是新鲜已提交值），
 * 同时避免无超时 cv_.wait 在 g_execute_mutex 下形成环状死锁（冲突即 abort 重试）。
 */
bool LockManager::lock_exclusive_on_record_nowait(Transaction* txn, const Rid& rid, int tab_fd) {
    LockDataId lock_data_id(tab_fd, rid, LockDataType::RECORD);

    std::unique_lock<std::mutex> lock(latch_);

    // 检查事务状态
    if (txn->get_state() == TransactionState::SHRINKING) {
        txn->set_state(TransactionState::ABORTED);
        throw TransactionAbortException(txn->get_transaction_id(),
                                        AbortReason::LOCK_ON_SHIRINKING);
    }

    auto& request_queue = lock_table_[lock_data_id];

    // 检查是否已经持有排他锁
    for (auto& request : request_queue.request_queue_) {
        if (request.txn_id_ == txn->get_transaction_id() && request.granted_ &&
            request.lock_mode_ == LockMode::EXLUCSIVE) {
            return true;  // 已经持有排他锁
        }
    }

    // 冲突检测：任何其他事务已持有锁（共享/排他/意向）→ 立即失败
    bool has_conflict = false;
    for (auto& request : request_queue.request_queue_) {
        if (request.txn_id_ != txn->get_transaction_id() && request.granted_) {
            has_conflict = true;
            break;
        }
    }
    if (has_conflict) {
        return false;  // No-Wait：不阻塞，调用方负责 abort 当前事务
    }

    // 授予排他锁
    request_queue.request_queue_.emplace_back(txn->get_transaction_id(), LockMode::EXLUCSIVE);
    request_queue.request_queue_.back().granted_ = true;
    request_queue.group_lock_mode_ = GroupLockMode::X;
    txn->get_lock_set()->insert(lock_data_id);
    return true;
}

/**
 * @description: 申请行级排他锁（No-Wait + 有限退避重试）
 * @return {bool} 冲突时退避重试，总等待超过上限仍失败则返回 false（不阻塞、不抛异常）
 * @param {Transaction*} txn 要申请锁的事务对象指针
 * @param {Rid&} rid 加锁的目标记录ID
 * @param {int} tab_fd 记录所在的表的fd
 *
 * 动机（2026-08-06 性能调查）：32 连接 TPC-C NewOrder 下 abort 的 99.7% 是
 * lock_exclusive_on_record_nowait 的"冲突即失败"。每笔订单都 UPDATE 同一行
 * district(d1,w1) 与 stock 热点行，No-Wait 立即失败导致 abort 风暴（abort 率 >95%），
 * 而持锁者实际在 μs 级提交。本方法把"立即失败"改为"短退避重试"：等待者不持有
 * 目标锁，重试之间 sleep 让出 CPU，不会形成循环等待（No-Wait 防死锁本质不变）；
 * 总等待受上限约束（默认 2000 次 × 100μs = 200ms），超时仍返回 false，调用方照旧 abort。
 * 参数：RMDB_LOCK_RETRIES（重试次数，默认 2000）、RMDB_LOCK_RETRY_US（单次退避 μs，默认 100）。
 * 实测（32 连接 TPC-C NewOrder，2026-08-06）：等待窗口 20ms → 提交 806/60s；200ms →
 * 1491/60s（+85%），DEADLOCK_PREVENTION 从 ~99% 降到 5%，剩余 abort 为 mark_delete 的
 * 写写冲突（并发写同一热点行必然产生，MVCC 语义正确性所需，无法消除）。
 */
bool LockManager::lock_exclusive_on_record_nowait_retry(Transaction* txn, const Rid& rid, int tab_fd) {
    static const int kMaxRetries = []() {
        const char *e = std::getenv("RMDB_LOCK_RETRIES");
        return e ? std::max(1, std::atoi(e)) : 2000;
    }();
    static const int kRetryDelayUs = []() {
        const char *e = std::getenv("RMDB_LOCK_RETRY_US");
        return e ? std::max(0, std::atoi(e)) : 100;
    }();
    for (int i = 0; i < kMaxRetries; ++i) {
        if (lock_exclusive_on_record_nowait(txn, rid, tab_fd)) return true;
        if (kRetryDelayUs > 0) {
            std::this_thread::sleep_for(std::chrono::microseconds(kRetryDelayUs));
        }
    }
    return false;
}

/**
 * @description: 申请表级读锁
 * @return {bool} 返回加锁是否成功
 * @param {Transaction*} txn 要申请锁的事务对象指针
 * @param {int} tab_fd 目标表的fd
 */
bool LockManager::lock_shared_on_table(Transaction* txn, int tab_fd) {
    LockDataId lock_data_id(tab_fd, LockDataType::TABLE);

    std::unique_lock<std::mutex> lock(latch_);
    
    if (txn->get_state() == TransactionState::SHRINKING) {
        txn->set_state(TransactionState::ABORTED);
        throw TransactionAbortException(txn->get_transaction_id(),
                                          AbortReason::LOCK_ON_SHIRINKING);
    }

    auto& request_queue = lock_table_[lock_data_id];

    // 已经持有锁
    for (auto& request : request_queue.request_queue_) {
        if (request.txn_id_ == txn->get_transaction_id() && request.granted_) {
            return true;
        }
    }

    // 检查冲突：排他锁或意向排他锁
    bool has_conflict = false;
    for (auto& request : request_queue.request_queue_) {
        if (request.txn_id_ != txn->get_transaction_id() && request.granted_) {
            if (request.lock_mode_ == LockMode::EXLUCSIVE ||
                request.lock_mode_ == LockMode::INTENTION_EXCLUSIVE ||
                request.lock_mode_ == LockMode::S_IX) {
                has_conflict = true;
                break;
            }
        }
    }

    if (!has_conflict) {
        request_queue.request_queue_.emplace_back(txn->get_transaction_id(), LockMode::SHARED);
        request_queue.request_queue_.back().granted_ = true;
        txn->get_lock_set()->insert(lock_data_id);
        return true;
    }

    // wait-die
    for (auto& request : request_queue.request_queue_) {
        if (request.txn_id_ != txn->get_transaction_id() && request.granted_) {
            if (txn->get_transaction_id() > request.txn_id_) {
                txn->set_state(TransactionState::ABORTED);
                throw TransactionAbortException(txn->get_transaction_id(),
                                                AbortReason::DEADLOCK_PREVENTION);
            }
        }
    }

    request_queue.request_queue_.emplace_back(txn->get_transaction_id(), LockMode::SHARED);
    request_queue.cv_.wait(lock, [&]() {
        if (txn->get_state() == TransactionState::ABORTED) return true;
        for (auto& req : request_queue.request_queue_) {
            if (req.txn_id_ == txn->get_transaction_id() && req.granted_) return true;
        }
        return false;
    });

    if (txn->get_state() == TransactionState::ABORTED) {
        request_queue.request_queue_.remove_if(
            [txn](const LockRequest& req) { return req.txn_id_ == txn->get_transaction_id(); });
        throw TransactionAbortException(txn->get_transaction_id(),
                                        AbortReason::DEADLOCK_PREVENTION);
    }

    txn->get_lock_set()->insert(lock_data_id);
    return true;
}

/**
 * @description: 申请表级写锁
 * @return {bool} 返回加锁是否成功
 * @param {Transaction*} txn 要申请锁的事务对象指针
 * @param {int} tab_fd 目标表的fd
 */
bool LockManager::lock_exclusive_on_table(Transaction* txn, int tab_fd) {
    LockDataId lock_data_id(tab_fd, LockDataType::TABLE);

    std::unique_lock<std::mutex> lock(latch_);
    
    if (txn->get_state() == TransactionState::SHRINKING) {
        txn->set_state(TransactionState::ABORTED);
        throw TransactionAbortException(txn->get_transaction_id(),
                                          AbortReason::LOCK_ON_SHIRINKING);
    }

    auto& request_queue = lock_table_[lock_data_id];

    // 已经持有排他锁
    for (auto& request : request_queue.request_queue_) {
        if (request.txn_id_ == txn->get_transaction_id() && request.granted_ &&
            request.lock_mode_ == LockMode::EXLUCSIVE) {
            return true;
        }
    }

    // 检查冲突：任何其他事务持有任何锁
    bool has_conflict = false;
    for (auto& request : request_queue.request_queue_) {
        if (request.txn_id_ != txn->get_transaction_id() && request.granted_) {
            has_conflict = true;
            break;
        }
    }

    if (!has_conflict) {
        request_queue.request_queue_.emplace_back(txn->get_transaction_id(), LockMode::EXLUCSIVE);
        request_queue.request_queue_.back().granted_ = true;
        txn->get_lock_set()->insert(lock_data_id);
        return true;
    }

    // wait-die
    for (auto& request : request_queue.request_queue_) {
        if (request.txn_id_ != txn->get_transaction_id() && request.granted_) {
            if (txn->get_transaction_id() > request.txn_id_) {
                txn->set_state(TransactionState::ABORTED);
                throw TransactionAbortException(txn->get_transaction_id(),
                                                AbortReason::DEADLOCK_PREVENTION);
            }
        }
    }

    request_queue.request_queue_.emplace_back(txn->get_transaction_id(), LockMode::EXLUCSIVE);
    request_queue.cv_.wait(lock, [&]() {
        if (txn->get_state() == TransactionState::ABORTED) return true;
        for (auto& req : request_queue.request_queue_) {
            if (req.txn_id_ == txn->get_transaction_id() && req.granted_) return true;
        }
        return false;
    });

    if (txn->get_state() == TransactionState::ABORTED) {
        request_queue.request_queue_.remove_if(
            [txn](const LockRequest& req) { return req.txn_id_ == txn->get_transaction_id(); });
        throw TransactionAbortException(txn->get_transaction_id(),
                                        AbortReason::DEADLOCK_PREVENTION);
    }

    txn->get_lock_set()->insert(lock_data_id);
    return true;
}

/**
 * @description: 申请表级意向读锁
 * @return {bool} 返回加锁是否成功
 * @param {Transaction*} txn 要申请锁的事务对象指针
 * @param {int} tab_fd 目标表的fd
 */
bool LockManager::lock_IS_on_table(Transaction* txn, int tab_fd) {
    LockDataId lock_data_id(tab_fd, LockDataType::TABLE);

    std::unique_lock<std::mutex> lock(latch_);
    
    if (txn->get_state() == TransactionState::SHRINKING) {
        txn->set_state(TransactionState::ABORTED);
        throw TransactionAbortException(txn->get_transaction_id(),
                                          AbortReason::LOCK_ON_SHIRINKING);
    }

    auto& request_queue = lock_table_[lock_data_id];

    // 已经持有
    for (auto& request : request_queue.request_queue_) {
        if (request.txn_id_ == txn->get_transaction_id() && request.granted_) {
            return true;
        }
    }

    // IS 锁与除了 X 之外的所有锁兼容
    bool has_conflict = false;
    for (auto& request : request_queue.request_queue_) {
        if (request.txn_id_ != txn->get_transaction_id() && request.granted_) {
            if (request.lock_mode_ == LockMode::EXLUCSIVE ||
                request.lock_mode_ == LockMode::S_IX) {
                has_conflict = true;
                break;
            }
        }
    }

    if (!has_conflict) {
        request_queue.request_queue_.emplace_back(txn->get_transaction_id(), LockMode::INTENTION_SHARED);
        request_queue.request_queue_.back().granted_ = true;
        txn->get_lock_set()->insert(lock_data_id);
        return true;
    }

    // wait-die
    for (auto& request : request_queue.request_queue_) {
        if (request.txn_id_ != txn->get_transaction_id() && request.granted_) {
            if (txn->get_transaction_id() > request.txn_id_) {
                txn->set_state(TransactionState::ABORTED);
                throw TransactionAbortException(txn->get_transaction_id(),
                                                AbortReason::DEADLOCK_PREVENTION);
            }
        }
    }

    request_queue.request_queue_.emplace_back(txn->get_transaction_id(), LockMode::INTENTION_SHARED);
    request_queue.cv_.wait(lock, [&]() {
        if (txn->get_state() == TransactionState::ABORTED) return true;
        for (auto& req : request_queue.request_queue_) {
            if (req.txn_id_ == txn->get_transaction_id() && req.granted_) return true;
        }
        return false;
    });

    if (txn->get_state() == TransactionState::ABORTED) {
        request_queue.request_queue_.remove_if(
            [txn](const LockRequest& req) { return req.txn_id_ == txn->get_transaction_id(); });
        throw TransactionAbortException(txn->get_transaction_id(),
                                        AbortReason::DEADLOCK_PREVENTION);
    }

    txn->get_lock_set()->insert(lock_data_id);
    return true;
}

/**
 * @description: 申请表级意向写锁
 * @return {bool} 返回加锁是否成功
 * @param {Transaction*} txn 要申请锁的事务对象指针
 * @param {int} tab_fd 目标表的fd
 */
bool LockManager::lock_IX_on_table(Transaction* txn, int tab_fd) {
    LockDataId lock_data_id(tab_fd, LockDataType::TABLE);

    std::unique_lock<std::mutex> lock(latch_);
    
    if (txn->get_state() == TransactionState::SHRINKING) {
        txn->set_state(TransactionState::ABORTED);
        throw TransactionAbortException(txn->get_transaction_id(),
                                          AbortReason::LOCK_ON_SHIRINKING);
    }

    auto& request_queue = lock_table_[lock_data_id];

    // 已经持有
    for (auto& request : request_queue.request_queue_) {
        if (request.txn_id_ == txn->get_transaction_id() && request.granted_) {
            return true;
        }
    }

    // IX 锁与 IS、IX 兼容，与 S、X、SIX 不兼容
    bool has_conflict = false;
    for (auto& request : request_queue.request_queue_) {
        if (request.txn_id_ != txn->get_transaction_id() && request.granted_) {
            if (request.lock_mode_ == LockMode::SHARED ||
                request.lock_mode_ == LockMode::EXLUCSIVE ||
                request.lock_mode_ == LockMode::S_IX) {
                has_conflict = true;
                break;
            }
        }
    }

    if (!has_conflict) {
        request_queue.request_queue_.emplace_back(txn->get_transaction_id(), LockMode::INTENTION_EXCLUSIVE);
        request_queue.request_queue_.back().granted_ = true;
        txn->get_lock_set()->insert(lock_data_id);
        return true;
    }

    // wait-die
    for (auto& request : request_queue.request_queue_) {
        if (request.txn_id_ != txn->get_transaction_id() && request.granted_) {
            if (txn->get_transaction_id() > request.txn_id_) {
                txn->set_state(TransactionState::ABORTED);
                throw TransactionAbortException(txn->get_transaction_id(),
                                                AbortReason::DEADLOCK_PREVENTION);
            }
        }
    }

    request_queue.request_queue_.emplace_back(txn->get_transaction_id(), LockMode::INTENTION_EXCLUSIVE);
    request_queue.cv_.wait(lock, [&]() {
        if (txn->get_state() == TransactionState::ABORTED) return true;
        for (auto& req : request_queue.request_queue_) {
            if (req.txn_id_ == txn->get_transaction_id() && req.granted_) return true;
        }
        return false;
    });

    if (txn->get_state() == TransactionState::ABORTED) {
        request_queue.request_queue_.remove_if(
            [txn](const LockRequest& req) { return req.txn_id_ == txn->get_transaction_id(); });
        throw TransactionAbortException(txn->get_transaction_id(),
                                        AbortReason::DEADLOCK_PREVENTION);
    }

    txn->get_lock_set()->insert(lock_data_id);
    return true;
}

/**
 * @description: 释放锁
 * @return {bool} 返回解锁是否成功
 * @param {Transaction*} txn 要释放锁的事务对象指针
 * @param {LockDataId} lock_data_id 要释放的锁ID
 */
bool LockManager::unlock(Transaction* txn, LockDataId lock_data_id) {
    std::unique_lock<std::mutex> lock(latch_);

    auto it = lock_table_.find(lock_data_id);
    if (it == lock_table_.end()) {
        return true;
    }

    auto& request_queue = it->second;

    // 找到并移除该事务的锁请求
    bool found = false;
    for (auto req_it = request_queue.request_queue_.begin();
         req_it != request_queue.request_queue_.end(); ++req_it) {
        if (req_it->txn_id_ == txn->get_transaction_id()) {
            request_queue.request_queue_.erase(req_it);
            found = true;
            break;
        }
    }

    if (!found) {
        return true;
    }

    // 更新组锁模式
    GroupLockMode new_mode = GroupLockMode::NON_LOCK;
    for (auto& request : request_queue.request_queue_) {
        if (!request.granted_) continue;
        switch (request.lock_mode_) {
            case LockMode::SHARED:
                if (new_mode == GroupLockMode::NON_LOCK || new_mode == GroupLockMode::IS)
                    new_mode = GroupLockMode::S;
                break;
            case LockMode::EXLUCSIVE:
                new_mode = GroupLockMode::X;
                break;
            case LockMode::INTENTION_SHARED:
                if (new_mode == GroupLockMode::NON_LOCK)
                    new_mode = GroupLockMode::IS;
                break;
            case LockMode::INTENTION_EXCLUSIVE:
                if (new_mode == GroupLockMode::NON_LOCK || new_mode == GroupLockMode::IS)
                    new_mode = GroupLockMode::IX;
                break;
            case LockMode::S_IX:
                new_mode = GroupLockMode::SIX;
                break;
        }
    }
    request_queue.group_lock_mode_ = new_mode;

    // 唤醒等待的事务
    request_queue.cv_.notify_all();

    // 如果队列为空，清理
    if (request_queue.request_queue_.empty()) {
        lock_table_.erase(it);
    }

    return true;
}
