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
#include "execution_defs.h"
#include "execution_manager.h"
#include "executor_abstract.h"
#include "index/ix.h"
#include "system/sm.h"
#include "transaction/mvcc_manager.h"
#include "transaction/ssi_manager.h"
#include "transaction/txn_defs.h"
#include <iostream>

class DeleteExecutor : public AbstractExecutor {
   private:
    TabMeta tab_;                   // 表的元数据
    std::vector<Condition> conds_;  // delete的条件
    RmFileHandle *fh_;              // 表的数据文件句柄
    std::vector<Rid> rids_;         // 需要删除的记录的位置
    std::string tab_name_;          // 表名称
    SmManager *sm_manager_;

   public:
    DeleteExecutor(SmManager *sm_manager, const std::string &tab_name, std::vector<Condition> conds,
                   std::vector<Rid> rids, Context *context) {
        sm_manager_ = sm_manager;
        tab_name_ = tab_name;
        tab_ = sm_manager_->db_.get_table(tab_name);
        fh_ = sm_manager_->fhs_.at(tab_name).get();
        conds_ = conds;
        rids_ = rids;
        context_ = context;
    }

    std::unique_ptr<RmRecord> Next() override {
        for (auto &rid : rids_) {
            // 写路径串行化：对要删除的记录加行级排他锁。
            // 非 MVCC 模式沿用 2PL（wait-die 阻塞等待）；MVCC 模式使用 No-Wait 版本
            // （冲突即 abort 重试，绝不阻塞，避免 g_execute_mutex 下的环状死锁）。
            // MVCC 加锁与 mark_delete 的写写冲突检测互补：锁保证同一行的物理写
            // 串行化，使恢复期 undo 的 pre-image 永远是新鲜已提交值（对齐参考代码）。
            if (context_ != nullptr && context_->txn_ != nullptr && context_->lock_mgr_ != nullptr) {
                int tab_fd = fh_->GetFd();
                if (is_mvcc_level(context_->txn_->get_isolation_level())) {
                    if (context_->row_lock_wait_) {
                        // 并行档：有限退避重试吸收热点行瞬时竞争；超时仍失败则 abort。
                        if (!context_->lock_mgr_->lock_exclusive_on_record_nowait_retry(
                                context_->txn_, rid, tab_fd)) {
                            throw TransactionAbortException(context_->txn_->get_transaction_id(),
                                                            AbortReason::DEADLOCK_PREVENTION);
                        }
                    } else {
                        // 串行档/2PL（持 g_execute_mutex）：必须 No-Wait 立即失败，
                        // 否则等待会阻塞持锁者提交形成语句级死锁窗口。
                        if (!context_->lock_mgr_->lock_exclusive_on_record_nowait(
                                context_->txn_, rid, tab_fd)) {
                            throw TransactionAbortException(context_->txn_->get_transaction_id(),
                                                            AbortReason::DEADLOCK_PREVENTION);
                        }
                    }
                } else {
                    context_->lock_mgr_->lock_exclusive_on_record(context_->txn_, rid, tab_fd);
                }
            }

            // MVCC 可见性检查：先确认该记录对当前事务可见
            // 对于 MVCC 级别，需要通过版本链获取可见的旧记录（避免读物理文件上已删除的 slot）
            std::unique_ptr<RmRecord> rec;
            if (context_ != nullptr && context_->mvcc_mgr_ != nullptr && context_->txn_ != nullptr &&
                is_mvcc_level(context_->txn_->get_isolation_level())) {
                std::unique_ptr<RmRecord> ver_record;
                int vis = context_->mvcc_mgr_->get_visible_version(
                    tab_name_, rid,
                    context_->txn_->get_transaction_id(),
                    context_->txn_->get_start_ts(),
                    context_->txn_->get_active_at_begin(),
                    ver_record);
                if (vis == 1 && ver_record != nullptr) {
                    rec = std::move(ver_record);
                } else if (vis == 0) {
                    // 无版本链，读物理文件
                    try { rec = fh_->get_record(rid, context_); } catch (...) { continue; }
                } else {
                    // 目标行对快照不可见（并发已提交事务改写/删除此 rid）。
                    // 静默跳过 → 本语句漏删该行。对齐参考实现：
                    // 显式 TARGET_NOT_VISIBLE abort，事务重试拿到新鲜快照。
                    throw TransactionAbortException(context_->txn_->get_transaction_id(),
                                                    AbortReason::TARGET_NOT_VISIBLE);
                }
            } else {
                // 非 MVCC 模式，直接读物理文件
                try { rec = fh_->get_record(rid, context_); } catch (...) { continue; }
            }

            // MVCC: 写写冲突检测（SI 和 SER 均需要）
            if (context_ != nullptr && context_->mvcc_mgr_ != nullptr && context_->txn_ != nullptr &&
                is_mvcc_level(context_->txn_->get_isolation_level())) {
                bool ok = context_->mvcc_mgr_->mark_delete(
                    tab_name_, rid,
                    context_->txn_->get_transaction_id(),
                    context_->txn_->get_start_ts(),
                    context_->txn_->get_active_at_begin(),
                    rec.get());
                if (!ok) {
                    throw TransactionAbortException(context_->txn_->get_transaction_id(),
                                                    AbortReason::WRITE_WRITE_CONFLICT);
                }
            }

            // SSI: 检查删除是否与其他事务的读产生 rw 反依赖（仅 SER 级别）
            if (context_ != nullptr && context_->ssi_mgr_ != nullptr && context_->txn_ != nullptr &&
                is_ssi_level(context_->txn_->get_isolation_level())) {
                context_->ssi_mgr_->add_write_record(
                    context_->txn_->get_transaction_id(), tab_name_, rid);
                // DELETE 检查被删除前的旧记录是否满足其他事务的谓词读
                const char* rec_data = rec->data;
                auto& cols = tab_.cols;
                bool danger = context_->ssi_mgr_->on_write(
                    context_->txn_->get_transaction_id(), tab_name_, rid,
                    [rec_data, &cols](const std::vector<Condition>& conds) {
                        return eval_conds_on_record(rec_data, cols, conds);
                    });
                if (danger) {
                    throw TransactionAbortException(context_->txn_->get_transaction_id(),
                                                    AbortReason::SSI_DANGEROUS_STRUCTURE);
                }
            }

            // 记录写操作到事务（用于回滚，需要保存原始记录）
            if (context_->txn_ != nullptr) {
                WriteRecord *wr = new WriteRecord(WType::DELETE_TUPLE, tab_name_, rid, *rec);
                context_->txn_->append_write_record(wr);
            }
            
            // Delete from index first
            for (auto &index : tab_.indexes) {
                auto ih = sm_manager_->ihs_.at(sm_manager_->get_ix_manager()->get_index_name(tab_name_, index.cols)).get();
                char* key = new char[index.col_tot_len];
                int offset = 0;
                for (size_t i = 0; i < index.col_num; ++i) {
                    memcpy(key + offset, rec->data + index.cols[i].offset, index.cols[i].len);
                    offset += index.cols[i].len;
                }
                ih->delete_entry(key, context_->txn_);
                delete[] key;
            }
            
            // Delete from record file
            fh_->delete_record(rid, context_);
            
            // WAL: 写DELETE日志（commit时统一刷盘）
            if (context_->log_mgr_ != nullptr && context_->txn_ != nullptr) {
                DeleteLogRecord log_rec(context_->txn_->get_transaction_id(), *rec, rid, tab_name_);
                log_rec.prev_lsn_ = context_->txn_->get_prev_lsn();
                lsn_t lsn = context_->log_mgr_->add_log_to_buffer(&log_rec);
                context_->txn_->set_prev_lsn(lsn);
                // B2-2：记录页最近修改的 WAL LSN，驱逐该脏页时按页精确刷日志段
                sm_manager_->get_bpm()->set_page_lsn(PageId{fh_->GetFd(), rid.page_no}, lsn);
            }
        }
        return nullptr;
    }

    Rid &rid() override { return _abstract_rid; }
};