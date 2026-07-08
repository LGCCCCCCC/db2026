/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#include "lock_manager.h"

#include "common/exception.h"

bool LockManager::lock_on_data(Transaction* txn, LockDataId lock_data_id, LockMode lock_mode) {
    if (txn == nullptr) return true;

    if (txn->get_state() == TransactionState::SHRINKING) {
        txn->set_state(TransactionState::ABORTED);
        throw TransactionAbortException(txn->get_transaction_id(), AbortReason::LOCK_ON_SHIRINKING);
    }

    std::unique_lock<std::mutex> lock(latch_);
    auto &queue = lock_table_[lock_data_id];
    auto txn_id = txn->get_transaction_id();

    // 锁升级/重复请求：同一事务已有的请求直接覆盖
    for (auto it = queue.request_queue_.begin(); it != queue.request_queue_.end(); ++it) {
        if (it->txn_id_ != txn_id) continue;
        it->lock_mode_ = lock_mode;
        it->granted_ = true;
        txn->get_lock_set()->insert(lock_data_id);
        return true;
    }

    // 新请求：检查冲突
    queue.request_queue_.emplace_back(txn_id, lock_mode);
    auto &new_req = queue.request_queue_.back();

    // wait-die：如果存在已授予的不兼容锁，判断谁该 die
    for (auto &req : queue.request_queue_) {
        if (&req == &new_req || !req.granted_ || req.txn_id_ == txn_id) continue;

        // 判断是否兼容
        bool conflict = false;
        if (lock_mode == LockMode::EXLUCSIVE || req.lock_mode_ == LockMode::EXLUCSIVE) {
            conflict = true;
        } else if (req.lock_mode_ == LockMode::SHARED) {
            conflict = (lock_mode == LockMode::SHARED || lock_mode == LockMode::INTENTION_SHARED) ? false : true;
        } else if (req.lock_mode_ == LockMode::INTENTION_SHARED) {
            conflict = false; // IS 与除 X 外的所有锁兼容
        } else if (req.lock_mode_ == LockMode::S_IX) {
            conflict = (lock_mode == LockMode::INTENTION_SHARED) ? false : true;
        } else if (req.lock_mode_ == LockMode::INTENTION_EXCLUSIVE) {
            conflict = (lock_mode == LockMode::INTENTION_SHARED || lock_mode == LockMode::INTENTION_EXCLUSIVE) ? false : true;
        }

        if (conflict) {
            if (txn_id > req.txn_id_) {
                // die：当前事务更年轻
                queue.request_queue_.pop_back();
                if (queue.request_queue_.empty())
                    lock_table_.erase(lock_data_id);
                else
                    queue.cv_.notify_all();
                txn->set_state(TransactionState::ABORTED);
                throw TransactionAbortException(txn_id, AbortReason::DEADLOCK_PREVENTION);
            }
            // wait：当前事务更老，等待
            break;
        }
    }

    queue.cv_.wait(lock, [&]() {
        if (txn->get_state() == TransactionState::ABORTED) return true;
        for (auto &req : queue.request_queue_) {
            if (&req == &new_req || !req.granted_ || req.txn_id_ == txn_id) continue;

            bool conflict = false;
            if (lock_mode == LockMode::EXLUCSIVE || req.lock_mode_ == LockMode::EXLUCSIVE) {
                conflict = true;
            } else if (req.lock_mode_ == LockMode::SHARED) {
                conflict = (lock_mode == LockMode::SHARED || lock_mode == LockMode::INTENTION_SHARED) ? false : true;
            } else if (req.lock_mode_ == LockMode::INTENTION_SHARED) {
                conflict = false;
            } else if (req.lock_mode_ == LockMode::S_IX) {
                conflict = (lock_mode == LockMode::INTENTION_SHARED) ? false : true;
            } else if (req.lock_mode_ == LockMode::INTENTION_EXCLUSIVE) {
                conflict = (lock_mode == LockMode::INTENTION_SHARED || lock_mode == LockMode::INTENTION_EXCLUSIVE) ? false : true;
            }

            if (conflict) return false;
        }
        return true;
    });

    if (txn->get_state() == TransactionState::ABORTED) {
        queue.request_queue_.pop_back();
        if (queue.request_queue_.empty())
            lock_table_.erase(lock_data_id);
        else
            queue.cv_.notify_all();
        throw TransactionAbortException(txn_id, AbortReason::DEADLOCK_PREVENTION);
    }

    new_req.granted_ = true;
    txn->get_lock_set()->insert(lock_data_id);
    return true;
}

bool LockManager::lock_shared_on_record(Transaction* txn, const Rid& rid, int tab_fd) {
    return lock_shared_on_table(txn, tab_fd);
}

bool LockManager::lock_exclusive_on_record(Transaction* txn, const Rid& rid, int tab_fd) {
    return lock_exclusive_on_table(txn, tab_fd);
}

bool LockManager::lock_shared_on_table(Transaction* txn, int tab_fd) {
    return lock_on_data(txn, LockDataId(tab_fd, LockDataType::TABLE), LockMode::SHARED);
}

bool LockManager::lock_exclusive_on_table(Transaction* txn, int tab_fd) {
    return lock_on_data(txn, LockDataId(tab_fd, LockDataType::TABLE), LockMode::EXLUCSIVE);
}

bool LockManager::lock_IS_on_table(Transaction* txn, int tab_fd) {
    return lock_on_data(txn, LockDataId(tab_fd, LockDataType::TABLE), LockMode::INTENTION_SHARED);
}

bool LockManager::lock_IX_on_table(Transaction* txn, int tab_fd) {
    return lock_on_data(txn, LockDataId(tab_fd, LockDataType::TABLE), LockMode::INTENTION_EXCLUSIVE);
}

bool LockManager::unlock(Transaction* txn, LockDataId lock_data_id) {
    if (txn == nullptr) return true;
    std::unique_lock<std::mutex> lock(latch_);
    auto table_it = lock_table_.find(lock_data_id);
    if (table_it == lock_table_.end()) return true;
    auto &queue = table_it->second;
    auto txn_id = txn->get_transaction_id();
    for (auto it = queue.request_queue_.begin(); it != queue.request_queue_.end();) {
        if (it->txn_id_ == txn_id)
            it = queue.request_queue_.erase(it);
        else
            ++it;
    }
    queue.cv_.notify_all();
    txn->get_lock_set()->erase(lock_data_id);
    if (queue.request_queue_.empty())
        lock_table_.erase(table_it);
    return true;
}