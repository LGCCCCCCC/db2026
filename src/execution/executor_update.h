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
        size_t updated_count = 0;  // 实际完成更新的行数（方案①：未匹配行则 abort 重试）
        for (auto &rid : rids_) {
            // 写路径串行化：对要更新的记录加行级排他锁。
            // 非 MVCC 模式沿用 2PL（wait-die 阻塞等待）；MVCC 模式使用 No-Wait 版本
            // （冲突即 abort 重试，绝不阻塞，避免 g_execute_mutex 下的环状死锁）。
            // MVCC 加锁与 mark_delete 的写写冲突检测互补：锁保证同一行的物理写
            // 串行化，使恢复期 undo 的 pre-image（old_value）永远是新鲜已提交值，
            // 防止并发同值写入把已提交更新误回滚（对齐参考代码全模式加记录锁）。
            if (context_ != nullptr && context_->txn_ != nullptr && context_->lock_mgr_ != nullptr) {
                int tab_fd = fh_->GetFd();
                if (is_mvcc_level(context_->txn_->get_isolation_level())) {
                    if (!context_->lock_mgr_->lock_exclusive_on_record_nowait(context_->txn_, rid, tab_fd)) {
                        throw TransactionAbortException(context_->txn_->get_transaction_id(),
                                                        AbortReason::DEADLOCK_PREVENTION);
                    }
                } else {
                    context_->lock_mgr_->lock_exclusive_on_record(context_->txn_, rid, tab_fd);
                }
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
                    // 无版本链，读物理文件；物理行不存在/读失败说明目标记录已消失，
                    // 绝不能静默跳过（会导致 UPDATE 未执行而事务继续提交）
                    try {
                        rec = fh_->get_record(rid, context_);
                    } catch (...) {
                        throw TransactionAbortException(context_->txn_->get_transaction_id(),
                                                        AbortReason::DEADLOCK_PREVENTION);
                    }
                } else {
                    // 版本链上目标记录对当前事务不可见（可能被并发修改/删除）。
                    // 对齐参考实现 TARGET_NOT_VISIBLE：命中行却读不到 → abort 重试，
                    // 避免"UPDATE 静默未执行 → INSERT 提交而计数器未推进"的卡死窗口。
                    throw TransactionAbortException(context_->txn_->get_transaction_id(),
                                                    AbortReason::DEADLOCK_PREVENTION);
                }
            } else {
                // 非 MVCC 模式，直接读物理文件
                try {
                    rec = fh_->get_record(rid, context_);
                } catch (...) {
                    if (context_ != nullptr && context_->txn_ != nullptr) {
                        throw TransactionAbortException(context_->txn_->get_transaction_id(),
                                                        AbortReason::DEADLOCK_PREVENTION);
                    }
                    throw;  // 无事务上下文：无法 abort，向上传播原始异常
                }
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
                    // 自引用表达式: lhs = ref_col [op val]...
                    // 支持链式算术（如 c1 = c1 - 5 + 3），按从左到右顺序依次求值。
                    auto ref_col_meta = tab_.get_col(set_clause.ref_col.col_name);

                    // 构造算术项链：优先使用 arith_steps；为兼容旧路径，
                    // 若为空但存在单个 arith_op，则退化为单项链。
                    std::vector<ArithStep> steps = set_clause.arith_steps;
                    if (steps.empty() && set_clause.arith_op != ARITH_NONE) {
                        ArithStep s;
                        s.op = set_clause.arith_op;
                        s.val = set_clause.rhs;
                        steps.push_back(s);
                    }

                    if (ref_col_meta->type == TYPE_INT) {
                        int acc;
                        memcpy(&acc, rec->data + ref_col_meta->offset, sizeof(int));
                        for (const auto &s : steps) {
                            int operand = (s.val.type == TYPE_FLOAT)
                                              ? static_cast<int>(s.val.float_val)
                                              : s.val.int_val;
                            switch (s.op) {
                                case ARITH_ADD: acc = acc + operand; break;
                                case ARITH_SUB: acc = acc - operand; break;
                                case ARITH_MUL: acc = acc * operand; break;
                                default: break;   // ARITH_NONE：纯列拷贝，值不变
                            }
                        }
                        if (col->type == TYPE_INT) {
                            memcpy(new_rec.data + col->offset, &acc, sizeof(int));
                        } else if (col->type == TYPE_FLOAT) {
                            float fval = static_cast<float>(acc);
                            memcpy(new_rec.data + col->offset, &fval, sizeof(float));
                        }
                    } else if (ref_col_meta->type == TYPE_FLOAT) {
                        // FLOAT 语义：每一步相对加减都在 binary32 中执行并舍入一次
                        float acc;
                        memcpy(&acc, rec->data + ref_col_meta->offset, sizeof(float));
                        for (const auto &s : steps) {
                            float operand = (s.val.type == TYPE_INT)
                                                ? static_cast<float>(s.val.int_val)
                                                : s.val.float_val;
                            switch (s.op) {
                                case ARITH_ADD: acc = acc + operand; break;
                                case ARITH_SUB: acc = acc - operand; break;
                                case ARITH_MUL: acc = acc * operand; break;
                                default: break;
                            }
                        }
                        if (col->type == TYPE_FLOAT) {
                            memcpy(new_rec.data + col->offset, &acc, sizeof(float));
                        } else if (col->type == TYPE_INT) {
                            int ival = static_cast<int>(acc);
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
                    // 唯一性约束冲突：回滚记录到原值，并重新插入旧索引 key
                    fh_->update_record(rid, rec->data, context_);
                    // 重新插入旧 key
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
            ++updated_count;  // 本行已完成完整更新（mark_delete + 物理写 + 索引重建）
        }
        // 方案①：UPDATE 未匹配任何行 → 抛 TransactionAbortException。
        // 对齐参考实现：UPDATE 命中目标却读不到/不可见（或索引扫描漏行）时，
        // 绝不能"静默成功"，否则上层继续提交 INSERT 而 d_next_o_id 未推进 → TPC-C 卡死。
        if (updated_count == 0) {
            if (context_ != nullptr && context_->txn_ != nullptr) {
                throw TransactionAbortException(context_->txn_->get_transaction_id(),
                                                AbortReason::DEADLOCK_PREVENTION);
            }
            // 无事务上下文（如系统内部调用）：无法 abort，抛内部错误
            throw InternalError("UPDATE matched no visible rows");
        }
        return nullptr;
    }

    Rid &rid() override { return _abstract_rid; }
};