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
// 文件作用：DELETE 执行器。按条件（conds_）定位并删除表中的行，
//   同时维护索引（删除数据页记录并逐索引 delete_entry）。
//
// 核心成员：
//   tab_       —— 目标表元数据
//   conds_     —— 删除条件（空 = 全表删除）
//   fh_        —— 表数据文件句柄
//   pred_idx_ / n_preds_ —— 谓词下标/个数
//
// 执行流程（beginTuple）：循环扫描表（或按索引定位）→ 对每行评估条件 →
//   满足则 fh_->delete_record + 各索引 delete_entry。
// 涉及：第 5 章 IS NULL 若删除条件含 IS NULL 需条件求值支持（与 Filter 同源）。
// ============================================================================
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
    // 构造：绑定存储管理器/表名/条件/待删 RID 列表，取表数据文件句柄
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

    // 执行删除：逐 RID 取可见记录 → MVCC 写写冲突检测（mark_delete）→
    // SSI 反依赖检查 → 写集记录 → WAL 先写 + 索引摘除 + 物理删除（含键级补漏登记）
    std::unique_ptr<RmRecord> Next() override {
        for (auto &rid : rids_) {
            // 写路径并发控制：MVCC 模式【不】取 LockManager 行锁（对齐
            //  —— DELETE 与 UPDATE 一致，只做 visible_record →
            // check_write_conflict → register_delete，全程无行锁、无退避、无排队）。
            // mark_delete 的 O(1) 链尾写写冲突检测已保证同一 rid 并发写至多一个事务
            // 成功（冲突即 abort，零阻塞），物理写由此串行化；abort 回滚有 WriteRecord
            // post-image 的 first-committer-wins 保护，无需行锁兜底。
            // 行锁的 nowait_retry（200ms 退避）+ 2PL 跨 batch 持有会让热点行
            // 每笔事务被串行化，是云端 Payment EXEC_BATCH 60s 超时的根因方向。
            // 非 MVCC 模式（2PL wait-die）沿用原行锁路径。
            if (context_ != nullptr && context_->txn_ != nullptr && context_->lock_mgr_ != nullptr &&
                !is_mvcc_level(context_->txn_->get_isolation_level())) {
                int tab_fd = fh_->GetFd();
                context_->lock_mgr_->lock_exclusive_on_record(context_->txn_, rid, tab_fd);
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
                    // 静默跳过 → 本语句漏删该行。对齐：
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
            
            // WAL-before-page 屏障：WAL 追加 → 索引删除 → 物理删除 → 设页 LSN
            // 全段持共享锁，与 STATIC_CHECKPOINT 的独占屏障互斥，杜绝并发检查点
            // 在 DELETE 日志追加前把"已物理删除/已摘索引"的脏页落盘（SIGKILL 后
            // 该日志永久丢失、恢复无法撤销未提交删除）。
            const bool del_wal = (context_ != nullptr && context_->log_mgr_ != nullptr &&
                                  context_->txn_ != nullptr);
            {
                WriteBarrierGuard del_barrier(del_wal ? context_->log_mgr_ : nullptr);

                // WAL 先写（ src-68c3 executor_delete.h 的
                // add_log_to_buffer → delete_entry → delete_record 顺序）：
                // DELETE 日志（含被删行 pre-image）先入待刷缓冲，再做索引删除 +
                // 物理删除。严格 WAL-before-page：任何页落盘路径（驱逐 / checkpoint）
                // 都必然晚于日志进入缓冲；崩溃时日志在 → redo/undo 按 WAL 判定，
                // 物理/索引页是否落盘不影响一致性。原"索引删 → 物理删 → WAL"顺序
                // 靠 WriteBarrierGuard + PinnedGuard 挡 checkpoint/驱逐窗口，
                // 语义等价但依赖屏障时序；对齐后消除该依赖，与持久化契约一致。
                lsn_t del_lsn = INVALID_LSN;
                if (del_wal) {
                    DeleteLogRecord log_rec(context_->txn_->get_transaction_id(), *rec, rid, tab_name_);
                    log_rec.prev_lsn_ = context_->txn_->get_prev_lsn();
                    del_lsn = context_->log_mgr_->add_log_to_buffer(&log_rec);
                    context_->txn_->set_prev_lsn(del_lsn);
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
                    // P1：键级补漏登记（在摘除旧索引条目前调用）——按 (表, 该索引的旧键)
                    // 登记本 rid，供 all_eq 点查对该键做 O(1) 命中探测后精确补漏
                    // （物理行删除后，旧快照按该键点查仍需看到本行）。
                    if (context_ != nullptr && context_->mvcc_mgr_ != nullptr && context_->txn_ != nullptr &&
                        is_mvcc_level(context_->txn_->get_isolation_level())) {
                        context_->mvcc_mgr_->register_deleted_key(tab_name_,
                                                                  std::string(key, index.col_tot_len), rid);
                    }
                    ih->delete_entry(key, rid, context_->txn_);
                    delete[] key;
                }
                
                // Delete from record file
                // keep_pinned=del_wal：物理删除后目标页保持 pin，直到下方 set_page_lsn
                // 完成才由 PinnedGuard 归还——关闭普通页驱逐窗口（驱逐按旧页 LSN 刷
                // 日志段，若页在 set_page_lsn 前落盘、DELETE 日志仍在内存缓冲，
                // SIGKILL 后该删除无法撤销 → 幽灵行残留）。
                fh_->delete_record(rid, context_, del_wal);

                // RAII：归还 keep_pinned 留下的页 pin（WAL 段异常也不泄漏）。
                struct PinnedGuard {
                    BufferPoolManager *bpm;
                    PageId pid;
                    ~PinnedGuard() {
                        if (bpm != nullptr) {
                            bpm->unpin_page(pid, true);
                        }
                    }
                };
                PinnedGuard pin_guard{del_wal ? sm_manager_->get_bpm() : nullptr,
                                      PageId{fh_->GetFd(), del_wal ? rid.page_no : INVALID_PAGE_ID}};
                
                // 设置页 LSN：物理删除后立即标记，此后页才可被驱逐，而驱逐会按新页
                // LSN 精确刷日志段，新日志必先于页落盘。
                if (del_wal) {
                    sm_manager_->get_bpm()->set_page_lsn(PageId{fh_->GetFd(), rid.page_no}, del_lsn);
                }
            }
        }
        return nullptr;
    }

    // 当前行 RID（DELETE 无输出行，返回抽象占位）
    Rid &rid() override { return _abstract_rid; }
};