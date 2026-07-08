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

#include <chrono>
#include <iterator>

namespace {
constexpr auto LOCK_WAIT_TIMEOUT = std::chrono::milliseconds(200);
}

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
        if (it == request_it) {
            continue;
        }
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
    bool has_s = false;
    bool has_ix = false;
    bool has_is = false;
    queue.group_lock_mode_ = GroupLockMode::NON_LOCK;
    for (auto &request : queue.request_queue_) {
        if (!request.granted_) {
            continue;
        }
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
    if (has_s && has_ix) {
        queue.group_lock_mode_ = GroupLockMode::SIX;
    } else if (has_s) {
        queue.group_lock_mode_ = GroupLockMode::S;
    } else if (has_ix) {
        queue.group_lock_mode_ = GroupLockMode::IX;
    } else if (has_is) {
        queue.group_lock_mode_ = GroupLockMode::IS;
    }
}

bool LockManager::lock_on_data(Transaction* txn, LockDataId lock_data_id, LockMode lock_mode) {
    if (txn == nullptr) {
        return true;
    }
    std::unique_lock<std::mutex> lock(latch_);
    auto &queue = lock_table_[lock_data_id];
    auto txn_id = txn->get_transaction_id();

    for (auto it = queue.request_queue_.begin(); it != queue.request_queue_.end(); ++it) {
        if (it->txn_id_ != txn_id) {
            continue;
        }
        if (it->granted_ && (it->lock_mode_ == LockMode::EXLUCSIVE || it->lock_mode_ == lock_mode ||
                             (it->lock_mode_ == LockMode::S_IX && lock_mode != LockMode::EXLUCSIVE))) {
            txn->get_lock_set()->insert(lock_data_id);
            return true;
        }
        LockMode old_mode = it->lock_mode_;
        it->lock_mode_ = lock_mode;
        bool granted = queue.cv_.wait_for(lock, LOCK_WAIT_TIMEOUT, [&] {
            return can_grant(queue, it);
        });
        if (!granted) {
            it->lock_mode_ = old_mode;
            update_group_lock_mode(queue);
            queue.cv_.notify_all();
            return false;
        }
        it->granted_ = true;
        update_group_lock_mode(queue);
        txn->get_lock_set()->insert(lock_data_id);
        return true;
    }

    queue.request_queue_.emplace_back(txn_id, lock_mode);
    auto request_it = std::prev(queue.request_queue_.end());
    bool granted = queue.cv_.wait_for(lock, LOCK_WAIT_TIMEOUT, [&] {
        return can_grant(queue, request_it);
    });
    if (!granted) {
        queue.request_queue_.erase(request_it);
        update_group_lock_mode(queue);
        if (queue.request_queue_.empty()) {
            lock_table_.erase(lock_data_id);
        } else {
            queue.cv_.notify_all();
        }
        return false;
    }
    request_it->granted_ = true;
    update_group_lock_mode(queue);
    txn->get_lock_set()->insert(lock_data_id);
    return true;
}

/**
 * @description: 申请行级共享锁
 * @return {bool} 加锁是否成功
 * @param {Transaction*} txn 要申请锁的事务对象指针
 * @param {Rid&} rid 加锁的目标记录ID 记录所在的表的fd
 * @param {int} tab_fd
 */
bool LockManager::lock_shared_on_record(Transaction* txn, const Rid& rid, int tab_fd) {
    return lock_shared_on_table(txn, tab_fd);
}

/**
 * @description: 申请行级排他锁
 * @return {bool} 加锁是否成功
 * @param {Transaction*} txn 要申请锁的事务对象指针
 * @param {Rid&} rid 加锁的目标记录ID
 * @param {int} tab_fd 记录所在的表的fd
 */
bool LockManager::lock_exclusive_on_record(Transaction* txn, const Rid& rid, int tab_fd) {
    return lock_exclusive_on_table(txn, tab_fd);
}

/**
 * @description: 申请表级读锁
 * @return {bool} 返回加锁是否成功
 * @param {Transaction*} txn 要申请锁的事务对象指针
 * @param {int} tab_fd 目标表的fd
 */
bool LockManager::lock_shared_on_table(Transaction* txn, int tab_fd) {
    return lock_on_data(txn, LockDataId(tab_fd, LockDataType::TABLE), LockMode::SHARED);
}

/**
 * @description: 申请表级写锁
 * @return {bool} 返回加锁是否成功
 * @param {Transaction*} txn 要申请锁的事务对象指针
 * @param {int} tab_fd 目标表的fd
 */
bool LockManager::lock_exclusive_on_table(Transaction* txn, int tab_fd) {
    return lock_on_data(txn, LockDataId(tab_fd, LockDataType::TABLE), LockMode::EXLUCSIVE);
}

/**
 * @description: 申请表级意向读锁
 * @return {bool} 返回加锁是否成功
 * @param {Transaction*} txn 要申请锁的事务对象指针
 * @param {int} tab_fd 目标表的fd
 */
bool LockManager::lock_IS_on_table(Transaction* txn, int tab_fd) {
    return lock_on_data(txn, LockDataId(tab_fd, LockDataType::TABLE), LockMode::INTENTION_SHARED);
}

/**
 * @description: 申请表级意向写锁
 * @return {bool} 返回加锁是否成功
 * @param {Transaction*} txn 要申请锁的事务对象指针
 * @param {int} tab_fd 目标表的fd
 */
bool LockManager::lock_IX_on_table(Transaction* txn, int tab_fd) {
    return lock_on_data(txn, LockDataId(tab_fd, LockDataType::TABLE), LockMode::INTENTION_EXCLUSIVE);
}

/**
 * @description: 释放锁
 * @return {bool} 返回解锁是否成功
 * @param {Transaction*} txn 要释放锁的事务对象指针
 * @param {LockDataId} lock_data_id 要释放的锁ID
 */
bool LockManager::unlock(Transaction* txn, LockDataId lock_data_id) {
    if (txn == nullptr) {
        return true;
    }
    std::unique_lock<std::mutex> lock(latch_);
    auto table_it = lock_table_.find(lock_data_id);
    if (table_it == lock_table_.end()) {
        return true;
    }
    auto &queue = table_it->second;
    auto txn_id = txn->get_transaction_id();
    for (auto it = queue.request_queue_.begin(); it != queue.request_queue_.end();) {
        if (it->txn_id_ == txn_id) {
            it = queue.request_queue_.erase(it);
        } else {
            ++it;
        }
    }
    update_group_lock_mode(queue);
    queue.cv_.notify_all();
    txn->get_lock_set()->erase(lock_data_id);
    if (queue.request_queue_.empty()) {
        lock_table_.erase(table_it);
    }
    return true;
}
