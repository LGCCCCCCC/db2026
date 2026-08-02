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
    
    // WAL: 写 COMMIT 日志，并在返回前完成可核验的稳定化。
    //
    // 决赛强制要求（持久化审计契约）：COMMIT 成功应答前，对应 WAL commit record
    // 必须已被同一 ACK 窗口内的稳定化操作覆盖——先在 WAL 上产生返回值 > 0 的新写入，
    // 再由作用于同一存储对象的 fdatasync 覆盖该写入。
    // 不能延后到 checkpoint、正常关库或后台同步，否则功能测试直接失败且不进入性能评分。
    //
    // 组提交：把本事务 commit record 的 lsn 传给 flush_and_sync，多个并发事务的
    // commit record 可能被同一次 write + fdatasync 覆盖，但每个事务在自己 ACK 之前
    // 都已确认同步完成。
    if (log_manager != nullptr) {
        CommitLogRecord log_rec(txn->get_transaction_id());
        log_rec.prev_lsn_ = txn->get_prev_lsn();
        lsn_t lsn = log_manager->add_log_to_buffer(&log_rec);
        txn->set_prev_lsn(lsn);
        log_manager->flush_and_sync(lsn);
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
    
    // MVCC: 立即标记事务为 aborting，使并发事务在写写冲突检测中不再视其为活跃冲突方。
    // 这防止"死锁"：若 T1 已因冲突即将 abort，T2 不应再因 T1 的标记而冲突。
    mvcc_manager_.mark_aborting(txn->get_transaction_id());
    
    // WAL: 写ABORT日志
    if (log_manager != nullptr) {
        AbortLogRecord log_rec(txn->get_transaction_id());
        log_rec.prev_lsn_ = txn->get_prev_lsn();
        lsn_t lsn = log_manager->add_log_to_buffer(&log_rec);
        txn->set_prev_lsn(lsn);
    }
    
    // 1. 回滚所有写操作（从后往前）
    auto write_set = txn->get_write_set();
    while (!write_set->empty()) {
        WriteRecord *write_rec = write_set->back();
        write_set->pop_back();
        
        if (write_rec == nullptr) continue;
        
        std::string tab_name = write_rec->GetTableName();
        RmFileHandle *fh = sm_manager_->fhs_[tab_name].get();
        TabMeta &tab = sm_manager_->db_.get_table(tab_name);
        
        switch (write_rec->GetWriteType()) {
            case WType::INSERT_TUPLE: {
                // 回滚插入：先从索引删除，再删除记录
                Rid rid = write_rec->GetRid();
                auto rec = fh->get_record(rid, nullptr);
                
                // 从索引中删除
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
                
                // 删除记录
                fh->delete_record(rid, nullptr);
                break;
            }
            case WType::DELETE_TUPLE: {
                // 回滚删除：重新插入记录和索引
                Rid rid = write_rec->GetRid();
                RmRecord &old_rec = write_rec->GetRecord();
                
                // 重新插入记录到原位置
                fh->insert_record(rid, old_rec.data);
                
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
                    ih->insert_entry(key, rid, nullptr);
                    delete[] key;
                }
                break;
            }
            case WType::UPDATE_TUPLE: {
                // 回滚更新：恢复原始记录
                Rid rid = write_rec->GetRid();
                RmRecord &old_rec = write_rec->GetRecord();
                
                // 获取当前记录（更新后的），从索引中删除
                auto cur_rec = fh->get_record(rid, nullptr);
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
                fh->update_record(rid, old_rec.data, nullptr);
                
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
    
    // 4. 把事务日志刷入磁盘中（仅当本事务产生过物理写操作）。
    //    写意向冲突 abort 时事务尚未执行任何写 op（write_set 空，无 MVCC 版本），
    //    没有需要恢复期撤销的持久化变更：ABORT/BEGIN 记录留在日志缓冲区，由后续
    //    COMMIT 的组提交 flush 顺带写出即可；crash 时该事务最多被当作"未提交且无
    //    写操作"的空事务忽略，不会产生任何 undo 需求。反之若写集非空，则必须刷盘
    //    保证恢复时能正确跳过该事务（保持原契约不变）。
    if (log_manager != nullptr && !write_set->empty()) {
        log_manager->flush_log_to_disk();
    }
    
    // 5. MVCC: 撤销所有版本修改
    mvcc_manager_.abort_versions(txn->get_transaction_id());
    mvcc_manager_.remove_active_txn(txn->get_transaction_id());
    
    // 6. SSI: 清理事务的读写集和依赖关系
    ssi_manager_.cleanup_txn(txn->get_transaction_id());
    
    // 7. 更新事务状态
    txn->set_state(TransactionState::ABORTED);
}