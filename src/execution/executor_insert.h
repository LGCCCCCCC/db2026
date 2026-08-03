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
#include "transaction/txn_defs.h"

class InsertExecutor : public AbstractExecutor {
   private:
    TabMeta tab_;                   // 表的元数据
    std::vector<Value> values_;     // 需要插入的数据
    RmFileHandle *fh_;              // 表的数据文件句柄
    std::string tab_name_;          // 表名称
    Rid rid_;                       // 插入的位置，由于系统默认插入时不指定位置，因此当前rid_在插入后才赋值
    SmManager *sm_manager_;

   public:
    InsertExecutor(SmManager *sm_manager, const std::string &tab_name, std::vector<Value> values, Context *context) {
        sm_manager_ = sm_manager;
        tab_ = sm_manager_->db_.get_table(tab_name);
        values_ = values;
        tab_name_ = tab_name;
        if (values.size() != tab_.cols.size()) {
            throw InvalidValueCountError();
        }
        fh_ = sm_manager_->fhs_.at(tab_name).get();
        context_ = context;
    };

    std::unique_ptr<RmRecord> Next() override {
        // 2PL: 对表加意向排他锁（非 MVCC 模式下的并发控制）
        if (context_ != nullptr && context_->txn_ != nullptr && context_->lock_mgr_ != nullptr &&
            !is_mvcc_level(context_->txn_->get_isolation_level())) {
            int tab_fd = fh_->GetFd();
            context_->lock_mgr_->lock_IX_on_table(context_->txn_, tab_fd);
        }

        // Make record buffer
        RmRecord rec(fh_->get_file_hdr().record_size);
        for (size_t i = 0; i < values_.size(); i++) {
            auto &col = tab_.cols[i];
            auto &val = values_[i];
            // 支持 INT 到 FLOAT 的隐式转换
            if (col.type == TYPE_FLOAT && val.type == TYPE_INT) {
                val.set_float(static_cast<float>(val.int_val));
            } else if (col.type != val.type) {
                throw IncompatibleTypeError(coltype2str(col.type), coltype2str(val.type));
            }
            val.init_raw(col.len);
            memcpy(rec.data + col.offset, val.raw->data, col.len);
        }
        // Insert into record file
        // MVCC 下传入槽位复用谓词：禁止复用"物理已删除但版本链仍被活跃快照需要"的槽位。
        // 否则 Rid 身份漂移会让旧快照事务的 DELETE 既读不到该记录、也不触发 mark_delete，
        // 漏判跨事务写写冲突（TPC-C 表现为 Delivery 重复领取同一笔已配送订单）。
        std::function<bool(const Rid &)> reuse_check;
        const std::function<bool(const Rid &)> *reuse_check_ptr = nullptr;
        bool mvcc_mode = (context_ != nullptr && context_->mvcc_mgr_ != nullptr &&
                          context_->txn_ != nullptr &&
                          is_mvcc_level(context_->txn_->get_isolation_level()));
        if (mvcc_mode) {
            MvccManager *mgr = context_->mvcc_mgr_;
            const std::string *tab = &tab_name_;
            reuse_check = [mgr, tab](const Rid &r) { return mgr->is_rid_reusable(*tab, r); };
            reuse_check_ptr = &reuse_check;
        }
        // MVCC 下延迟可见：物理行先写入但对外不可见，待版本链建立后再发布。
        // 否则 ①物理插入 ②建索引 ③create_version 之间存在窗口，并发扫描会因
        // get_visible_version 返回 0（无版本链）而回退读物理文件，脏读到未提交插入。
        rid_ = fh_->insert_record(rec.data, context_, reuse_check_ptr, mvcc_mode);

        // RAII：无论正常返回还是任意路径抛异常，都会发布（对已回滚的 rid 是无害的空操作），
        // 保证不会有 rid 永久滞留在「待发布」集合里而变成不可见的僵尸行。
        struct PublishGuard {
            RmFileHandle *fh;
            const Rid *rid;
            bool armed;
            ~PublishGuard() { if (armed) fh->publish_insert(*rid); }
        } publish_guard{fh_, &rid_, mvcc_mode};
        
        // WAL: 写INSERT日志（commit时统一刷盘）。
        // 【顺序要求】必须在任何可能驱逐缓冲页的后续 fetch（如索引插入）之前写入日志缓冲：
        // 数据页此刻已被 insert_record 弄脏并 unpin，若先做索引插入，其内部 fetch_page 可能
        // 把该数据页当 LRU victim 写盘，而 WAL 记录尚未进缓冲 —— 崩溃后数据页残留日志里
        // 没有的改动，恢复无法撤销（幽灵行）。提前写日志 + BPM 的写前屏障可彻底关闭此窗口。
        if (context_->log_mgr_ != nullptr && context_->txn_ != nullptr) {
            InsertLogRecord log_rec(context_->txn_->get_transaction_id(), rec, rid_, tab_name_);
            log_rec.prev_lsn_ = context_->txn_->get_prev_lsn();
            lsn_t lsn = context_->log_mgr_->add_log_to_buffer(&log_rec);
            context_->txn_->set_prev_lsn(lsn);
        }
        
        // Insert into index
        for(size_t i = 0; i < tab_.indexes.size(); ++i) {
            auto& index = tab_.indexes[i];
            auto ih = sm_manager_->ihs_.at(sm_manager_->get_ix_manager()->get_index_name(tab_name_, index.cols)).get();
            char* key = new char[index.col_tot_len];
            int offset = 0;
            for(size_t j = 0; j < (size_t)index.col_num; ++j) {
                memcpy(key + offset, rec.data + index.cols[j].offset, index.cols[j].len);
                offset += index.cols[j].len;
            }
            page_id_t insert_result = ih->insert_entry(key, rid_, context_->txn_);
            delete[] key;
            if (insert_result == IX_NO_PAGE) {
                // 唯一性约束冲突，回滚已插入的记录
                fh_->delete_record(rid_, context_);
                // 回滚已成功插入的前面几个索引
                for (size_t k = 0; k < i; ++k) {
                    auto& rollback_index = tab_.indexes[k];
                    auto rollback_ih = sm_manager_->ihs_.at(
                        sm_manager_->get_ix_manager()->get_index_name(tab_name_, rollback_index.cols)).get();
                    char* rollback_key = new char[rollback_index.col_tot_len];
                    int rollback_offset = 0;
                    for (size_t m = 0; m < (size_t)rollback_index.col_num; ++m) {
                        memcpy(rollback_key + rollback_offset, rec.data + rollback_index.cols[m].offset, rollback_index.cols[m].len);
                        rollback_offset += rollback_index.cols[m].len;
                    }
                    rollback_ih->delete_entry(rollback_key, context_->txn_);
                    delete[] rollback_key;
                }
                throw InternalError("Duplicate key violates unique index constraint");
            }
        }
        
        // MVCC: 写写冲突检测 — 检查分配到的 rid 是否与其他活跃事务的 DELETE/INSERT 冲突
        if (context_->mvcc_mgr_ != nullptr && context_->txn_ != nullptr &&
            is_mvcc_level(context_->txn_->get_isolation_level())) {
            bool ok = context_->mvcc_mgr_->check_insert_conflict(
                tab_name_, rid_,
                context_->txn_->get_transaction_id(),
                context_->txn_->get_start_ts(),
                context_->txn_->get_active_at_begin());
            if (!ok) {
                // 冲突：回滚物理插入和索引
                for (auto &index : tab_.indexes) {
                    auto ih = sm_manager_->ihs_.at(sm_manager_->get_ix_manager()->get_index_name(tab_name_, index.cols)).get();
                    char* key = new char[index.col_tot_len];
                    int offset = 0;
                    for (size_t j = 0; j < (size_t)index.col_num; ++j) {
                        memcpy(key + offset, rec.data + index.cols[j].offset, index.cols[j].len);
                        offset += index.cols[j].len;
                    }
                    ih->delete_entry(key, context_->txn_);
                    delete[] key;
                }
                fh_->delete_record(rid_, context_);
                throw TransactionAbortException(context_->txn_->get_transaction_id(),
                                                AbortReason::WRITE_WRITE_CONFLICT);
            }
        }
        
        // MVCC: 创建新版本（在记录写操作之前，保证 abort 时版本链也会被清理）
        // register_dirty=false：INSERT 行的索引项已写入 B+ 树，索引流自身能完成快照
        // 可见性判定，无需补充扫描；不登记可避免 order_line/orders/new_orders 等
        // 只插不更新的表在持续负载下 dirty_rids_ 无界膨胀（见 MvccManager::create_version）。
        if (context_->mvcc_mgr_ != nullptr && context_->txn_ != nullptr &&
            is_mvcc_level(context_->txn_->get_isolation_level())) {
            context_->mvcc_mgr_->create_version(tab_name_, rid_, rec,
                                                 context_->txn_->get_transaction_id(),
                                                 /*register_dirty=*/false);
        }
        
        // 记录写操作到事务（用于回滚）— 必须在 SSI 检测之前，确保 abort 时能回滚物理插入
        if (context_->txn_ != nullptr) {
            WriteRecord *wr = new WriteRecord(WType::INSERT_TUPLE, tab_name_, rid_);
            context_->txn_->append_write_record(wr);
        }
        
        // SSI: 检查写操作是否与其他事务的读产生 rw 反依赖（仅 SER 级别）
        if (context_->ssi_mgr_ != nullptr && context_->txn_ != nullptr &&
            is_ssi_level(context_->txn_->get_isolation_level())) {
            context_->ssi_mgr_->add_write_record(
                context_->txn_->get_transaction_id(), tab_name_, rid_);
            // INSERT 检查新插入的记录是否满足其他事务的谓词读
            const char* rec_data = rec.data;
            auto& cols = tab_.cols;
            bool danger = context_->ssi_mgr_->on_write(
                context_->txn_->get_transaction_id(), tab_name_, rid_,
                [rec_data, &cols](const std::vector<Condition>& conds) {
                    return eval_conds_on_record(rec_data, cols, conds);
                });
            if (danger) {
                throw TransactionAbortException(context_->txn_->get_transaction_id(),
                                                AbortReason::SSI_DANGEROUS_STRUCTURE);
            }
        }
        
        // WAL 记录已在索引插入之前写入（见上方），避免索引/数据页先于日志落盘。
        
        return nullptr;
    }
    Rid &rid() override { return rid_; }
};