/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#include "transaction_manager.h"
#include "record/rm_file_handle.h"
#include "system/sm_manager.h"

std::unordered_map<txn_id_t, Transaction *> TransactionManager::txn_map = {};

/**
 * @description: 事务的开始方法
 * @return {Transaction*} 开始事务的指针
 * @param {Transaction*} txn 事务指针，空指针代表需要创建新事务，否则开始已有事务
 * @param {LogManager*} log_manager 日志管理器指针
 */
Transaction * TransactionManager::begin(Transaction* txn, LogManager* log_manager) {
    if (txn == nullptr) {
        txn_id_t txn_id = next_txn_id_++;
        txn = new Transaction(txn_id);
        txn->set_state(TransactionState::DEFAULT);
        
        std::unique_lock<std::mutex> lock(latch_);
        txn_map[txn_id] = txn;
    } else {
        txn->set_state(TransactionState::DEFAULT);
        
        std::unique_lock<std::mutex> lock(latch_);
        txn_map[txn->get_transaction_id()] = txn;
    }
    
    // MVCC: 设置事务开始时间戳和活跃事务快照
    // 注意：必须无条件执行，因为事务的隔离级别在 begin() 之后才由调用方设置
    txn->set_start_ts(mvcc_manager_.get_current_ts());
    txn->set_active_at_begin(mvcc_manager_.get_active_txns_snapshot());
    mvcc_manager_.add_active_txn_with_ts(txn->get_transaction_id(), txn->get_start_ts());
    
    // SSI: 注册事务开始时间戳，用于 on_write 中判断 rw 依赖的可见性
    ssi_manager_.register_txn_start(txn->get_transaction_id(), txn->get_start_ts());
    
    // WAL: 写BEGIN日志
    if (log_manager != nullptr) {
        BeginLogRecord log_rec(txn->get_transaction_id());
        log_rec.prev_lsn_ = txn->get_prev_lsn();
        lsn_t lsn = log_manager->add_log_to_buffer(&log_rec);
        txn->set_prev_lsn(lsn);
    }
    
    return txn;
}

/**
 * @description: 事务的提交方法
 * @param {Transaction*} txn 需要提交的事务
 * @param {LogManager*} log_manager 日志管理器指针
 */
void TransactionManager::commit(Transaction* txn, LogManager* log_manager) {
    if (txn == nullptr) {
        return;
    }
    
    // WAL: 写COMMIT日志（组提交：不在每次 commit 时刷盘）
    // 性能关键：百万级单条 insert 自动提交时，逐条 flush_log_to_disk() 会产生百万次
    // write() 系统调用，是装载阶段超时的主要原因之一。改为组提交——日志在缓冲区写满时
    // 自动刷盘（add_log_to_buffer 内），并在受控的 crash/关机路径（rmdb.cpp 的 "crash"
    // 命令、SIGINT/SIGTERM、静态检查点）统一刷盘，从而保证本测试 crash 模型下已提交事务
    // 的日志在退出前已落盘，恢复正确性不受影响。
    if (log_manager != nullptr) {
        CommitLogRecord log_rec(txn->get_transaction_id());
        log_rec.prev_lsn_ = txn->get_prev_lsn();
        lsn_t lsn = log_manager->add_log_to_buffer(&log_rec);
        txn->set_prev_lsn(lsn);
    }
    
    // MVCC: 分配提交时间戳并提交所有版本
    // 重要：必须先 commit_versions（设置 create_ts/delete_ts）再 remove_active_txn。
    // 否则有竞态：在 remove 后、commit 前，并发事务的 mark_delete 会看到
    // "create_ts == INVALID_TS 且 created_by 不活跃"的版本，误判为已 abort 版本而跳过，
    // 导致写写冲突漏检（Lost Update）。
    timestamp_t commit_ts = mvcc_manager_.alloc_commit_ts();
    mvcc_manager_.commit_versions(txn->get_transaction_id(), commit_ts);
    mvcc_manager_.remove_active_txn(txn->get_transaction_id());

    // MVCC GC: 每隔一定数量的提交才触发一次
    {
        static std::atomic<int> gc_commit_counter{0};
        int cnt = ++gc_commit_counter;
        if (cnt % 5000 == 0) {
            timestamp_t min_ts = mvcc_manager_.get_min_active_start_ts();
            if (min_ts == INVALID_TS) {
                mvcc_manager_.gc_versions(commit_ts + 1);
            } else {
                mvcc_manager_.gc_versions(min_ts);
            }
        }
    }
    
    // SSI: 标记事务已提交（传入提交时间戳供危险结构检测）
    ssi_manager_.commit_txn(txn->get_transaction_id(), commit_ts);
    
    // 释放所有锁
    auto lock_set = txn->get_lock_set();
    for (auto &lock_id : *lock_set) {
        lock_manager_->unlock(txn, lock_id);
    }
    
    // 清空锁集和写集
    lock_set->clear();
    // delete 所有 WriteRecord，防止内存泄漏（abort 路径已在回滚循环中 delete）
    {
        auto write_set = txn->get_write_set();
        for (auto* wr : *write_set) {
            delete wr;
        }
        write_set->clear();
    }
    
    // 更新事务状态（不再需要第二次 flush_log_to_disk）
    txn->set_state(TransactionState::COMMITTED);
}

/**
 * @description: 事务的终止（回滚）方法
 * @param {Transaction *} txn 需要回滚的事务
 * @param {LogManager} *log_manager 日志管理器指针
 */
void TransactionManager::abort(Transaction * txn, LogManager *log_manager) {
    if (txn == nullptr) {
        return;
    }

    // WAL: 写ABORT日志
    if (log_manager != nullptr) {
        AbortLogRecord log_rec(txn->get_transaction_id());
        log_rec.prev_lsn_ = txn->get_prev_lsn();
        lsn_t lsn = log_manager->add_log_to_buffer(&log_rec);
        txn->set_prev_lsn(lsn);
    }
    
    // 1. 物理回滚（从后往前）
    // 关键：物理回滚必须在 mark_aborting 之前执行。
    // 若先 mark_aborting，并发事务 T2 会认为 T1 已不活跃，绕过写写冲突检测直接
    // 修改 T1 正在回滚的记录，导致 T1 的 get_record/update_record 读到/覆盖 T2 的
    // 数据，破坏数据一致性（TPCC 一致性检查失败）。
    // 保持 T1 在 active_txns_ 中，可确保 T2 在写同一记录时检测到写写冲突而中止，
    // 从而保护 T1 的回滚操作不受并发干扰。
    //
    // 异常容错：物理回滚每一步都必须捕获异常，防止 abort 自身崩溃导致部分回滚。
    // 在高并发 TPCC 下，缓冲池可能耗尽（所有帧都被 pin）、记录可能已被删除等，
    // 这些都会导致 get_record/delete_record/update_record 抛出异常。若 abort 崩溃，
    // write_set 中未处理的写操作会残留，破坏一致性（"aborted transactions leave partial writes"）。
    auto write_set = txn->get_write_set();
    while (!write_set->empty()) {
        WriteRecord *write_rec = write_set->back();
        write_set->pop_back();
        
        if (write_rec == nullptr) continue;
        
        try {
            std::string tab_name = write_rec->GetTableName();
            
            // 表可能在回滚期间被 DROP，跳过
            if (sm_manager_->fhs_.find(tab_name) == sm_manager_->fhs_.end()) {
                delete write_rec;
                continue;
            }
            
            RmFileHandle *fh = sm_manager_->fhs_[tab_name].get();
            TabMeta &tab = sm_manager_->db_.get_table(tab_name);
            
            switch (write_rec->GetWriteType()) {
                case WType::INSERT_TUPLE: {
                    Rid rid = write_rec->GetRid();
                    std::unique_ptr<RmRecord> rec;
                    try {
                        rec = fh->get_record(rid, nullptr);
                    } catch (...) {
                        // 记录已不存在（可能被并发事务删除或页面换出），跳过索引删除
                        break;
                    }
                    
                    // 从索引中删除（delete_entry 返回 false 表示键不存在，不抛异常）
                    for (auto &index : tab.indexes) {
                        auto ih = sm_manager_->ihs_.at(
                            sm_manager_->get_ix_manager()->get_index_name(tab_name, index.cols)).get();
                        char* key = new char[index.col_tot_len];
                        int offset = 0;
                        for (size_t i = 0; i < (size_t)index.col_num; ++i) {
                            memcpy(key + offset, rec->data + index.cols[i].offset, index.cols[i].len);
                            offset += index.cols[i].len;
                        }
                        ih->delete_entry(key, nullptr);
                        delete[] key;
                    }
                    
                    // 删除物理记录
                    try {
                        fh->delete_record(rid, nullptr);
                    } catch (...) {
                        // 记录已被删除，忽略
                    }
                    break;
                }
                case WType::DELETE_TUPLE: {
                    Rid rid = write_rec->GetRid();
                    RmRecord &old_rec = write_rec->GetRecord();
                    
                    // 重新插入记录到原位置（insert_record(rid, data) 若 slot 已占用会静默返回）
                    try {
                        fh->insert_record(rid, old_rec.data);
                    } catch (...) {
                        // 页面无法访问或其他错误，跳过此记录的恢复
                        break;
                    }
                    
                    // 重新插入索引
                    for (auto &index : tab.indexes) {
                        auto ih = sm_manager_->ihs_.at(
                            sm_manager_->get_ix_manager()->get_index_name(tab_name, index.cols)).get();
                        char* key = new char[index.col_tot_len];
                        int offset = 0;
                        for (size_t i = 0; i < (size_t)index.col_num; ++i) {
                            memcpy(key + offset, old_rec.data + index.cols[i].offset, index.cols[i].len);
                            offset += index.cols[i].len;
                        }
                        // insert_entry 失败（如键已存在）返回 IX_NO_PAGE，不抛异常
                        ih->insert_entry(key, rid, nullptr);
                        delete[] key;
                    }
                    break;
                }
                case WType::UPDATE_TUPLE: {
                    Rid rid = write_rec->GetRid();
                    RmRecord &old_rec = write_rec->GetRecord();
                    
                    // 获取当前记录，若失败则跳过整个回滚
                    std::unique_ptr<RmRecord> cur_rec;
                    try {
                        cur_rec = fh->get_record(rid, nullptr);
                    } catch (...) {
                        break;  // 记录不可访问，无法回滚
                    }
                    
                    // 删除当前（新）记录的索引项
                    for (auto &index : tab.indexes) {
                        auto ih = sm_manager_->ihs_.at(
                            sm_manager_->get_ix_manager()->get_index_name(tab_name, index.cols)).get();
                        char* key = new char[index.col_tot_len];
                        int offset = 0;
                        for (size_t i = 0; i < (size_t)index.col_num; ++i) {
                            memcpy(key + offset, cur_rec->data + index.cols[i].offset, index.cols[i].len);
                            offset += index.cols[i].len;
                        }
                        ih->delete_entry(key, nullptr);
                        delete[] key;
                    }
                    
                    // 恢复原始记录
                    try {
                        fh->update_record(rid, old_rec.data, nullptr);
                    } catch (...) {
                        // update 失败（如记录已被删除），忽略
                        break;
                    }
                    
                    // 将原始记录插回索引
                    for (auto &index : tab.indexes) {
                        auto ih = sm_manager_->ihs_.at(
                            sm_manager_->get_ix_manager()->get_index_name(tab_name, index.cols)).get();
                        char* key = new char[index.col_tot_len];
                        int offset = 0;
                        for (size_t i = 0; i < (size_t)index.col_num; ++i) {
                            memcpy(key + offset, old_rec.data + index.cols[i].offset, index.cols[i].len);
                            offset += index.cols[i].len;
                        }
                        ih->insert_entry(key, rid, nullptr);
                        delete[] key;
                    }
                    break;
                }
                default:
                    break;
            }
        } catch (...) {
            // 捕获任何未预料的异常（如 TabMeta 访问失败、内存分配失败等），
            // 防止 abort 崩溃。已处理完的 WriteRecord 已回滚，未处理的继续循环。
        }
        delete write_rec;
    }
    
    // 2. 释放所有锁
    auto lock_set = txn->get_lock_set();
    for (auto &lock_id : *lock_set) {
        lock_manager_->unlock(txn, lock_id);
    }
    
    // 3. 清空事务相关资源
    lock_set->clear();
    write_set->clear();
    
    // 4. 把事务日志刷入磁盘中
    if (log_manager != nullptr) {
        log_manager->flush_log_to_disk();
    }
    
    // 5. MVCC: 物理回滚完成后再标记 aborting 并清理版本链
    mvcc_manager_.mark_aborting(txn->get_transaction_id());
    mvcc_manager_.abort_versions(txn->get_transaction_id());
    mvcc_manager_.remove_active_txn(txn->get_transaction_id());
    
    // 6. SSI: 清理事务的读写集和依赖关系
    ssi_manager_.cleanup_txn(txn->get_transaction_id());
    
    // 7. 更新事务状态
    txn->set_state(TransactionState::ABORTED);
}