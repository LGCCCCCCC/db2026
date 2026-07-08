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

#include <iterator>

#include "common/exception.h"

bool LockManager::compatible(LockMode requested, LockMode granted) const {
    if (requested == LockMode::EXLUCSIVE || granted == LockMode::EXLUCSIVE) {
        return false;
    }
    if (requested == LockMode::S_IX || granted == LockMode::S_IX) {
        return requested == LockMode::INTENTION_SHARED || granted == LockMode::INTENTION_SHARED;
    }
    if (requested == LockMode::SHARED) {
        return granted == LockMode::SHARED || granted == LockMode::INTENTION_SHARED;
    }
    if (requested == LockMode::INTENTION_SHARED) {
        return granted != LockMode::EXLUCSIVE;
    }
    if (requested == LockMode::INTENTION_EXCLUSIVE) {
        return granted == LockMode::INTENTION_SHARED || granted == LockMode::INTENTION_EXCLUSIVE;
    }
    return false;
}

bool LockManager::can_grant(LockRequestQueue &queue, std::list<LockRequest>::iterator request_it) const {
    for (auto it = queue.request_queue_.begin(); it != queue.request_queue_.end(); ++it) {
        if (it == request_it) continue;
        if (!it->granted_) {
            if (std::distance(queue.request_queue_.begin(), it) <
                std::distance(queue.request_queue_.begin(), request_it) &&
                !compatible(request_it->lock_mode_, it->lock_mode_)) {
                return false;
            }
            continue;
        }
        if (!compatible(request_it->lock_mode_, it->lock_mode_)) {
            return false;
        }
    }
    return true;
}

void LockManager::update_group_lock_mode(LockRequestQueue &queue) {
    bool has_s = false, has_ix = false, has_is = false;
    queue.group_lock_mode_ = GroupLockMode::NON_LOCK;
    for (auto &request : queue.request_queue_) {
        if (!request.granted_) continue;
        if (request.lock_mode_ == LockMode::EXLUCSIVE) {
            queue.group_lock_mode_ = GroupLockMode::X;
            return;
        }
        if (request.lock_mode_ == LockMode::S_IX) {
            queue.group_lock_mode_ = GroupLockMode::SIX;
            return;
        }
        has_s = has_s || request.lock_mode_ == LockMode::SHARED;
        has_ix = has_ix || request.lock_mode_ == LockMode::INTENTION_EXCLUSIVE;
        has_is = has_is || request.lock_mode_ == LockMode::INTENTION_SHARED;
    }
    if (has_s && has_ix)      queue.group_lock_mode_ = GroupLockMode::SIX;
    else if (has_s)           queue.group_lock_mode_ = GroupLockMode::S;
    else if (has_ix)          queue.group_lock_mode_ = GroupLockMode::IX;
    else if (has_is)          queue.group_lock_mode_ = GroupLockMode::IS;
}

bool LockManager::lock_on_data(Transaction* txn, LockDataId lock_data_id, LockMode lock_mode) {
    if (txn == nullptr) return true;

    // 2PL shrinking phase check
    if (txn->get_state() == TransactionState::SHRINKING) {
        txn->set_state(TransactionState::ABORTED);
        throw TransactionAbortException(txn->get_transaction_id(), AbortReason::LOCK_ON_SHIRINKING);
    }

    std::unique_lock<std::mutex> lock(latch_);
    auto &queue = lock_table_[lock_data_id];
    auto txn_id = txn->get_transaction_id();

    // 检查是否已持有兼容的锁
    for (auto it = queue.request_queue_.begin(); it != queue.request_queue_.end(); ++it) {
        if (it->txn_id_ != txn_id) continue;
        if (it->granted_ && (it->lock_mode_ == LockMode::EXLUCSIVE ||
                             it->lock_mode_ == lock_mode ||
                             (it->lock_mode_ == LockMode::S_IX && lock_mode != LockMode::EXLUCSIVE))) {
            txn->get_lock_set()->insert(lock_data_id);
            return true;
        }
        // 锁升级：先检查 wait-die，再等待
        LockMode old_mode = it->lock_mode_;
        it->lock_mode_ = lock_mode;
        for (auto &req : queue.request_queue_) {
            if (req.txn_id_ != txn_id && req.granted_ && !compatible(lock_mode, req.lock_mode_)) {
                if (txn_id > req.txn_id_) {
                    it->lock_mode_ = old_mode;
                    txn->set_state(TransactionState::ABORTED);
                    throw TransactionAbortException(txn_id, AbortReason::DEADLOCK_PREVENTION);
                }
                break;
            }
        }
        queue.cv_.wait(lock, [&]() {
            return txn->get_state() == TransactionState::ABORTED || can_grant(queue, it);
        });
        if (txn->get_state() == TransactionState::ABORTED) {
            it->lock_mode_ = old_mode;
            update_group_lock_mode(queue);
            queue.cv_.notify_all();
            throw TransactionAbortException(txn_id, AbortReason::DEADLOCK_PREVENTION);
        }
        it->granted_ = true;
        update_group_lock_mode(queue);
        txn->get_lock_set()->insert(lock_data_id);
        return true;
    }

    // 新锁请求：先进队列，再检查 wait-die
    queue.request_queue_.emplace_back(txn_id, lock_mode);
    auto request_it = std::prev(queue.request_queue_.end());

    for (auto &req : queue.request_queue_) {
        if (req.txn_id_ != txn_id && req.granted_ && !compatible(lock_mode, req.lock_mode_)) {
            if (txn_id > req.txn_id_) {
                queue.request_queue_.erase(request_it);
                update_group_lock_mode(queue);
                if (queue.request_queue_.empty())
                    lock_table_.erase(lock_data_id);
                else
                    queue.cv_.notify_all();
                txn->set_state(TransactionState::ABORTED);
                throw TransactionAbortException(txn_id, AbortReason::DEADLOCK_PREVENTION);
            }
            break;
        }
    }

    queue.cv_.wait(lock, [&]() {
        return txn->get_state() == TransactionState::ABORTED || can_grant(queue, request_it);
    });

    if (txn->get_state() == TransactionState::ABORTED) {
        queue.request_queue_.erase(request_it);
        update_group_lock_mode(queue);
        if (queue.request_queue_.empty())
            lock_table_.erase(lock_data_id);
        else
            queue.cv_.notify_all();
        throw TransactionAbortException(txn_id, AbortReason::DEADLOCK_PREVENTION);
    }

    request_it->granted_ = true;
    update_group_lock_mode(queue);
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
    update_group_lock_mode(queue);
    queue.cv_.notify_all();
    txn->get_lock_set()->erase(lock_data_id);
    if (queue.request_queue_.empty())
        lock_table_.erase(table_it);
    return true;
}