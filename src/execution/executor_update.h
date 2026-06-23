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

class UpdateExecutor : public AbstractExecutor {
   private:
    TabMeta tab_;
    std::vector<Condition> conds_;
    RmFileHandle *fh_;
    std::vector<Rid> rids_;
    std::string tab_name_;
    std::vector<SetClause> set_clauses_;
    SmManager *sm_manager_;

   public:
    UpdateExecutor(SmManager *sm_manager, const std::string &tab_name, std::vector<SetClause> set_clauses,
                   std::vector<Condition> conds, std::vector<Rid> rids, Context *context) {
        sm_manager_ = sm_manager;
        tab_name_ = tab_name;
        set_clauses_ = set_clauses;
        tab_ = sm_manager_->db_.get_table(tab_name);
        fh_ = sm_manager_->fhs_.at(tab_name).get();
        conds_ = conds;
        rids_ = rids;
        context_ = context;
    }
    std::unique_ptr<RmRecord> Next() override {
        for (auto &rid : rids_) {
            // 2PL: 对要更新的记录加排他锁（非 MVCC 模式下的并发控制）
            if (context_ != nullptr && context_->txn_ != nullptr && context_->lock_mgr_ != nullptr &&
                !is_mvcc_level(context_->txn_->get_isolation_level())) {
                int tab_fd = fh_->GetFd();
                context_->lock_mgr_->lock_exclusive_on_record(context_->txn_, rid, tab_fd);
            }

            // MVCC 可见性检查：先确认该记录对当前事务可见
            // 对于 MVCC 级别，通过版本链获取可见的旧记录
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
                    // 不可见，跳过
                    continue;
                }
            } else {
                // 非 MVCC 模式，直接读物理文件
                try { rec = fh_->get_record(rid, context_); } catch (...) { continue; }
            }

            // MVCC: 写写冲突检测 + 标记旧版本被当前事务修改（SI 和 SER 均需要）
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
            
            // 记录写操作到事务（用于回滚，保存更新前的原始记录）
            if (context_->txn_ != nullptr) {
                WriteRecord *wr = new WriteRecord(WType::UPDATE_TUPLE, tab_name_, rid, *rec);
                context_->txn_->append_write_record(wr);
            }
            
            RmRecord new_rec(fh_->get_file_hdr().record_size);
            
            // Copy old record
            memcpy(new_rec.data, rec->data, fh_->get_file_hdr().record_size);
            
            // Update index: delete old key
            for (auto &index : tab_.indexes) {
                auto ih = sm_manager_->ihs_.at(sm_manager_->get_ix_manager()->get_index_name(tab_name_, index.cols)).get();
                char* old_key = new char[index.col_tot_len];
                int offset = 0;
                for (size_t i = 0; i < index.col_num; ++i) {
                    memcpy(old_key + offset, rec->data + index.cols[i].offset, index.cols[i].len);
                    offset += index.cols[i].len;
                }
                ih->delete_entry(old_key, context_->txn_);
                delete[] old_key;
            }
            
            // Apply set clauses
            for (auto &set_clause : set_clauses_) {
                auto col = tab_.get_col(set_clause.lhs.col_name);
                
                if (set_clause.is_self_ref) {
                    // 自引用表达式: lhs = ref_col arith_op rhs
                    auto ref_col_meta = tab_.get_col(set_clause.ref_col.col_name);
                    
                    // 从旧记录中读取引用列的值
                    if (ref_col_meta->type == TYPE_INT) {
                        int old_val;
                        memcpy(&old_val, rec->data + ref_col_meta->offset, sizeof(int));
                        int operand = set_clause.rhs.int_val;
                        if (set_clause.rhs.type == TYPE_FLOAT) {
                            operand = static_cast<int>(set_clause.rhs.float_val);
                        }
                        int new_val;
                        switch (set_clause.arith_op) {
                            case ARITH_ADD: new_val = old_val + operand; break;
                            case ARITH_SUB: new_val = old_val - operand; break;
                            case ARITH_MUL: new_val = old_val * operand; break;
                            default: new_val = old_val; break;
                        }
                        if (col->type == TYPE_INT) {
                            memcpy(new_rec.data + col->offset, &new_val, sizeof(int));
                        } else if (col->type == TYPE_FLOAT) {
                            float fval = static_cast<float>(new_val);
                            memcpy(new_rec.data + col->offset, &fval, sizeof(float));
                        }
                    } else if (ref_col_meta->type == TYPE_FLOAT) {
                        float old_val;
                        memcpy(&old_val, rec->data + ref_col_meta->offset, sizeof(float));
                        float operand = set_clause.rhs.float_val;
                        if (set_clause.rhs.type == TYPE_INT) {
                            operand = static_cast<float>(set_clause.rhs.int_val);
                        }
                        float new_val;
                        switch (set_clause.arith_op) {
                            case ARITH_ADD: new_val = old_val + operand; break;
                            case ARITH_SUB: new_val = old_val - operand; break;
                            case ARITH_MUL: new_val = old_val * operand; break;
                            default: new_val = old_val; break;
                        }
                        if (col->type == TYPE_FLOAT) {
                            memcpy(new_rec.data + col->offset, &new_val, sizeof(float));
                        } else if (col->type == TYPE_INT) {
                            int ival = static_cast<int>(new_val);
                            memcpy(new_rec.data + col->offset, &ival, sizeof(int));
                        }
                    }
                } else {
                    // 直接赋值
                    // 检查类型兼容性：允许数值类型之间的转换（INT 和 FLOAT）
                    bool types_compatible = false;
                    if (col->type == set_clause.rhs.type) {
                        types_compatible = true;
                    } else if ((col->type == TYPE_INT || col->type == TYPE_FLOAT) && 
                               (set_clause.rhs.type == TYPE_INT || set_clause.rhs.type == TYPE_FLOAT)) {
                        types_compatible = true;
                    }
                    
                    if (!types_compatible) {
                        throw IncompatibleTypeError(coltype2str(col->type), coltype2str(set_clause.rhs.type));
                    }
                    
                    if (set_clause.rhs.raw == nullptr) {
                        set_clause.rhs.init_raw(col->len);
                    }
                    
                    if (col->type == TYPE_FLOAT && set_clause.rhs.type == TYPE_INT) {
                        float float_val = static_cast<float>(set_clause.rhs.int_val);
                        memcpy(new_rec.data + col->offset, &float_val, sizeof(float));
                    } else if (col->type == TYPE_INT && set_clause.rhs.type == TYPE_FLOAT) {
                        int int_val = static_cast<int>(set_clause.rhs.float_val);
                        memcpy(new_rec.data + col->offset, &int_val, sizeof(int));
                    } else {
                        memcpy(new_rec.data + col->offset, set_clause.rhs.raw->data, col->len);
                    }
                }
            }
            
            // Update record
            // MVCC: 先创建新版本（在物理更新之前，避免并发读到脏数据），
            //       然后再物理更新，保证版本链已存在时读到的是版本链数据
            if (context_ != nullptr && context_->mvcc_mgr_ != nullptr && context_->txn_ != nullptr &&
                is_mvcc_level(context_->txn_->get_isolation_level())) {
                context_->mvcc_mgr_->create_version(tab_name_, rid, new_rec,
                                                     context_->txn_->get_transaction_id());
            }
            fh_->update_record(rid, new_rec.data, context_);

            // SSI: 检查更新是否与其他事务的读产生 rw 反依赖（仅 SER 级别）
            // UPDATE 需要同时检查更新前的旧记录和更新后的新记录
            if (context_ != nullptr && context_->ssi_mgr_ != nullptr && context_->txn_ != nullptr &&
                is_ssi_level(context_->txn_->get_isolation_level())) {
                context_->ssi_mgr_->add_write_record(
                    context_->txn_->get_transaction_id(), tab_name_, rid);
                const char* old_data = rec->data;
                const char* new_data = new_rec.data;
                auto& cols = tab_.cols;
                // 检查旧记录或新记录是否满足其他事务的谓词读
                bool danger = context_->ssi_mgr_->on_write(
                    context_->txn_->get_transaction_id(), tab_name_, rid,
                    [old_data, new_data, &cols](const std::vector<Condition>& conds) {
                        return eval_conds_on_record(old_data, cols, conds) ||
                               eval_conds_on_record(new_data, cols, conds);
                    });
                if (danger) {
                    throw TransactionAbortException(context_->txn_->get_transaction_id(),
                                                    AbortReason::SSI_DANGEROUS_STRUCTURE);
                }
            }
            
            // Update index: insert new key
            for (auto &index : tab_.indexes) {
                auto ih = sm_manager_->ihs_.at(sm_manager_->get_ix_manager()->get_index_name(tab_name_, index.cols)).get();
                char* new_key = new char[index.col_tot_len];
                int offset = 0;
                for (size_t i = 0; i < (size_t)index.col_num; ++i) {
                    memcpy(new_key + offset, new_rec.data + index.cols[i].offset, index.cols[i].len);
                    offset += index.cols[i].len;
                }
                page_id_t insert_result = ih->insert_entry(new_key, rid, context_->txn_);
                delete[] new_key;
                if (insert_result == IX_NO_PAGE) {
                    // 唯一性约束冲突：就地回滚物理更新，恢复记录和索引到原值
                    fh_->update_record(rid, rec->data, context_);
                    // 重新插入旧索引键
                    for (auto &rollback_index : tab_.indexes) {
                        auto r_ih = sm_manager_->ihs_.at(
                            sm_manager_->get_ix_manager()->get_index_name(tab_name_, rollback_index.cols)).get();
                        char* old_key = new char[rollback_index.col_tot_len];
                        int old_offset = 0;
                        for (size_t m = 0; m < (size_t)rollback_index.col_num; ++m) {
                            memcpy(old_key + old_offset, rec->data + rollback_index.cols[m].offset, rollback_index.cols[m].len);
                            old_offset += rollback_index.cols[m].len;
                        }
                        r_ih->insert_entry(old_key, rid, context_->txn_);
                        delete[] old_key;
                    }
                    // 关键：从 write_set 中移除该 UPDATE 记录，防止 abort() 重复回滚
                    // write_set 是 deque，该 UPDATE 是刚追加的最后一个元素
                    if (context_->txn_ != nullptr) {
                        auto ws = context_->txn_->get_write_set();
                        if (!ws->empty()) {
                            WriteRecord* wr = ws->back();
                            ws->pop_back();
                            delete wr;  // 释放 WriteRecord 内存
                        }
                    }
                    throw InternalError("Duplicate key violates unique index constraint");
                }
            }
            
            // WAL: 写UPDATE日志（commit时统一刷盘）
            if (context_ != nullptr && context_->log_mgr_ != nullptr && context_->txn_ != nullptr) {
                RmRecord old_rec_copy(*rec);
                UpdateLogRecord log_rec(context_->txn_->get_transaction_id(), 
                                       old_rec_copy, new_rec, rid, tab_name_);
                log_rec.prev_lsn_ = context_->txn_->get_prev_lsn();
                lsn_t lsn = context_->log_mgr_->add_log_to_buffer(&log_rec);
                context_->txn_->set_prev_lsn(lsn);
            }
        }
        return nullptr;
    }

    Rid &rid() override { return _abstract_rid; }
};