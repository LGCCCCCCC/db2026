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
// 文件作用：UPDATE 执行器。按条件（conds_）定位行，把 update_cols_ 对应的列
//   替换为新值（update_vals_），先删旧索引条目、写回数据页、再插新索引条目。
//
// 核心成员：
//   tab_ / fh_ —— 目标表元数据 / 数据文件句柄
//   conds_     —— 更新条件
//   update_cols_ / update_vals_ —— 待更新列名 / 新值（一一对应）
//
// 执行流程（beginTuple）：定位满足条件的行 → 构造新记录（替换目标列字节）→
//   delete_entry(旧) → update_record(新) → insert_entry(新)。
// 注意：更新列若参与索引，必须"先删后插"，否则索引键失配。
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
    // 构造：绑定存储管理器/表名/赋值子句/条件/待更新 RID 列表，取表数据文件句柄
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
    // 执行更新：逐 RID 取可见旧记录 → MVCC 冲突检测 → 应用 SET 子句（含自引用
    // 算术链）构造新记录 → 仅对键变化索引"先插新键 → 物理写 → 删旧键" →
    // WAL 先写 + 写集/SSI 追踪；键级补漏与列级补漏登记保证并发点查不漏行
    std::unique_ptr<RmRecord> Next() override {
        for (auto &rid : rids_) {
            // 写路径并发控制：MVCC 模式【不】取 LockManager 行锁（对齐
            //  的 executor_update.h —— 它只调用 visible_record →
            // check_write_conflict → register_update，全程无行锁、无退避、无排队）。
            // mark_delete 的 O(1) 链尾写写冲突检测已保证同一 rid 并发写至多一个事务
            // 成功（冲突即 abort，零阻塞），物理写由此串行化；abort 回滚有 WriteRecord
            // post-image 的 first-committer-wins 保护，无需行锁兜底。
            // 行锁的 nowait_retry（200ms 退避）+ 2PL 跨 batch 持有会让热点行
            // （warehouse/district）每笔事务被串行化，是云端 Payment EXEC_BATCH 60s
            // 超时的根因方向。非 MVCC 模式（2PL wait-die）沿用原行锁路径。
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
                    // 目标行对快照不可见（并发已提交事务改写/删除此 rid）。
                    // 静默跳过 → 本语句漏更该行，下游依赖旧值引发订单号重复/停滞。
                    // 对齐：显式 TARGET_NOT_VISIBLE abort，事务重试拿到新鲜快照。
                    throw TransactionAbortException(context_->txn_->get_transaction_id(),
                                                    AbortReason::TARGET_NOT_VISIBLE);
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
                    rec.get(),
                    false);  // is_delete=false：UPDATE 不登记 deleted_rids_（物理行仍
                             // 存在，索引流 + 键级补漏覆盖它）。deleted_rids_ 仅保留
                             // 真删除行，消除每次点查对全部近期 UPDATE 行做
                             // O(全表脏行) 的 absent 补漏扫描（云端超时直接成因）。
                if (!ok) {
                    throw TransactionAbortException(context_->txn_->get_transaction_id(),
                                                    AbortReason::WRITE_WRITE_CONFLICT);
                }
            }
            
            RmRecord new_rec(fh_->get_file_hdr().record_size);
            
            // Copy old record
            memcpy(new_rec.data, rec->data, fh_->get_file_hdr().record_size);
            
            // 预构建各索引的旧键：更新后的新键要等 set clauses 应用后才能确定，
            // 键是否变化决定是否需要索引维护（见下方的比较与删除循环）。
            std::vector<std::unique_ptr<char[]>> old_keys(tab_.indexes.size());
            for (size_t ki = 0; ki < tab_.indexes.size(); ++ki) {
                auto &index = tab_.indexes[ki];
                old_keys[ki] = std::make_unique<char[]>(index.col_tot_len);
                int offset = 0;
                for (size_t i = 0; i < index.col_num; ++i) {
                    memcpy(old_keys[ki].get() + offset, rec->data + index.cols[i].offset, index.cols[i].len);
                    offset += index.cols[i].len;
                }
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
            
            // 计算各索引键是否变化：仅对键变化的索引做索引维护。
            // 键未变的索引（TPC-C 的 district/stock 更新只改非索引列）完全不动索引，
            // 避免“删除→插入”窗口（并发索引点查 / UPDATE rid 收集扫描漏行返回 0 行
            // 的根因；云端 warmup 的 stock 点查要求恰好命中 1 行）。
            std::vector<int> idx_changed(tab_.indexes.size(), 0);
            for (size_t ki = 0; ki < tab_.indexes.size(); ++ki) {
                auto &index = tab_.indexes[ki];
                char *new_key = new char[index.col_tot_len];
                int offset = 0;
                for (size_t i = 0; i < index.col_num; ++i) {
                    memcpy(new_key + offset, new_rec.data + index.cols[i].offset, index.cols[i].len);
                    offset += index.cols[i].len;
                }
                idx_changed[ki] = (memcmp(old_keys[ki].get(), new_key, index.col_tot_len) != 0) ? 1 : 0;
                delete[] new_key;
            }
            // 【主修复】键不变的 UPDATE 不登记 dirty_rids_（register_dirty=false）。
            // 补充扫描（get_visible_updated_records）只为“键被并发 UPDATE 移动”的行服务：
            // 键不变的行索引条目未动，索引流用原键仍可定位该 rid 并还原快照版本，
            // 补充扫描对它们永不产出结果（build_extra_records 的 key_differs 比较已证实）。
            // 而 TPC-C 全部 UPDATE（stock/district/customer/warehouse/order_line）键均不变，
            // 无条件登记会让 dirty 集合 = warmup 累计 UPDATE 行数、单调膨胀且 sweep 清不掉
            // （chain_all_settled_before 判据在持续并发下永不满足），使每次 IndexScan（含
            // ORDER BY/COUNT 等非 all_eq 查询）都做 O(全表 dirty 集合) 的补充扫描 ——
            // 云端 Payment EXEC_BATCH 60s 超时的根因。键变化的 UPDATE 仍登记，语义不变。
            bool any_idx_changed = false;
            for (size_t ki = 0; ki < tab_.indexes.size(); ++ki) {
                if (idx_changed[ki]) { any_idx_changed = true; break; }
            }

            // MVCC: 先创建新版本（在物理更新与索引维护之前，避免并发读到脏数据）。
            // 顺序约束：create_version 必须先于后续索引维护 —— 保证版本链尾键恒等于
            // 索引中该 rid 的当前键（“链尾键比较 = 快照索引历史”的前提）。
            if (context_ != nullptr && context_->mvcc_mgr_ != nullptr && context_->txn_ != nullptr &&
                is_mvcc_level(context_->txn_->get_isolation_level())) {
                // 按键级精确补漏的登记：对每个"实际发生变化的列"登记该 rid（对齐
                //  register_update 的 table_changed_col_version_keys_）。与键是否
                // 变化无关 —— 键不变但非索引列变化也登记，供按该列查询的索引扫描补漏。
                // 必须在键变化 UPDATE 的 delete_entry(旧键) 之前调用，保证"索引缺条目"
                // 窗口内键级登记已可见（本循环位于 insert_entry 之前，天然满足）。
                for (const auto& col : tab_.cols) {
                    if (memcmp(rec->data + col.offset, new_rec.data + col.offset, col.len) != 0) {
                        context_->mvcc_mgr_->register_changed_column(tab_name_, col.name, rid);
                    }
                }
                context_->mvcc_mgr_->create_version(tab_name_, rid, new_rec,
                                                     context_->txn_->get_transaction_id(),
                                                     any_idx_changed);
            }

            // 键变化索引维护采用“先插入新键 → 更新堆 → 删除旧键”（对齐）：
            // 切换窗口内索引始终至少保留一个能定位该 rid 的键，并发索引点查不会漏行；
            // 临时双键窗口由索引扫描的谓词复核过滤。先删后插会让索引条目短暂消失，
            // 点查恰落入该窗口时返回 0 行 —— 这是本修复消除的竞速路径。
            for (size_t ki = 0; ki < tab_.indexes.size(); ++ki) {
                if (!idx_changed[ki]) continue;
                auto &index = tab_.indexes[ki];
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
                    // 唯一性约束冲突：当前 ki 索引插入失败，旧键尚未删除（先插后删），
                    // 仅需回滚已插入的新键（0..ki-1 中键变化的索引）。MVCC 版本链由
                    // 事务 abort 的 abort_versions 清理，物理记录尚未修改无需恢复。
                    for (size_t rki = 0; rki < ki; ++rki) {
                        if (!idx_changed[rki]) continue;
                        auto &rollback_index = tab_.indexes[rki];
                        auto r_ih = sm_manager_->ihs_.at(
                            sm_manager_->get_ix_manager()->get_index_name(tab_name_, rollback_index.cols)).get();
                        char* rb_key = new char[rollback_index.col_tot_len];
                        int rb_offset = 0;
                        for (size_t m = 0; m < (size_t)rollback_index.col_num; ++m) {
                            memcpy(rb_key + rb_offset, new_rec.data + rollback_index.cols[m].offset, rollback_index.cols[m].len);
                            rb_offset += rollback_index.cols[m].len;
                        }
                        r_ih->delete_entry(rb_key, rid, context_->txn_);
                        delete[] rb_key;
                    }
                    throw InternalError("Duplicate key violates unique index constraint");
                }
            }

            // 记录写操作到事务（用于回滚）：保存更新前的原始记录（pre-image）
            // 与更新后的记录（post-image，供 abort 回滚做 first-committer-wins 判定）
            if (context_->txn_ != nullptr) {
                WriteRecord *wr = new WriteRecord(WType::UPDATE_TUPLE, tab_name_, rid, *rec, new_rec);
                context_->txn_->append_write_record(wr);
            }

            // WAL-before-page 屏障：WAL 追加 → 物理修改 → 设页 LSN 全段持共享锁，
            // 与 STATIC_CHECKPOINT 的独占屏障互斥，杜绝并发检查点在 WAL 记录追加前
            // 把携带新值的脏页落盘（SIGKILL 后该日志永久丢失、恢复无法撤销）。
            const bool upd_wal = (context_ != nullptr && context_->log_mgr_ != nullptr &&
                                  context_->txn_ != nullptr);
            {
                WriteBarrierGuard upd_barrier(upd_wal ? context_->log_mgr_ : nullptr);

                // WAL 先写（ src-68c3 executor_update.h 的
                // write_update_log → fh_->update_record 顺序）：UPDATE 日志先入待刷
                // 缓冲，再做物理写。严格 WAL-before-page：任何页落盘路径（驱逐 /
                // checkpoint）都必然晚于日志进入缓冲；崩溃时日志在 → redo/undo 按
                // WAL 判定，物理页是否落盘不影响一致性。原"物理写 → WAL"顺序靠
                // WriteBarrierGuard + PinnedGuard 挡 checkpoint/驱逐窗口，语义等价
                // 但依赖屏障时序；对齐后消除该依赖，与持久化契约一致。
                lsn_t upd_lsn = INVALID_LSN;
                if (upd_wal) {
                    RmRecord old_rec_copy(*rec);
                    UpdateLogRecord log_rec(context_->txn_->get_transaction_id(),
                                           old_rec_copy, new_rec, rid, tab_name_);
                    log_rec.prev_lsn_ = context_->txn_->get_prev_lsn();
                    upd_lsn = context_->log_mgr_->add_log_to_buffer(&log_rec);
                    context_->txn_->set_prev_lsn(upd_lsn);
                }

                // Update record（物理写；版本链已存在，并发读走版本链）
                // keep_pinned=upd_wal：物理更新后目标页保持 pin，直到下方 set_page_lsn
                // 完成才由 PinnedGuard 归还——关闭普通页驱逐窗口（驱逐按旧页 LSN 刷
                // 日志段，若页在 set_page_lsn 前落盘、UPDATE 日志仍在内存缓冲，
                // SIGKILL 后该更新无法撤销 → 幽灵行残留）。
                fh_->update_record(rid, new_rec.data, context_, upd_wal);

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
                PinnedGuard pin_guard{upd_wal ? sm_manager_->get_bpm() : nullptr,
                                      PageId{fh_->GetFd(), upd_wal ? rid.page_no : INVALID_PAGE_ID}};

                // 设置页 LSN：物理写后立即标记，此后页才可被驱逐，而驱逐会按新页
                // LSN 精确刷日志段，新日志必先于页落盘。SSI abort 的行回滚由事务级
                // undo 幂等兜底。
                if (upd_wal) {
                    sm_manager_->get_bpm()->set_page_lsn(PageId{fh_->GetFd(), rid.page_no}, upd_lsn);
                }
            }

            // ---- 调试日志：district 物理写前后 d_next_o_id（RMDB_MVCC_DEBUG=1 启用）----
            if (mvcc_debug_on() && tab_name_ == "district") {
                int dv0 = -1, dv1 = -1;
                memcpy(&dv0, rec->data + 97, 4);
                memcpy(&dv1, new_rec.data + 97, 4);
                std::lock_guard<std::mutex> lg(g_md_log_mu);
                std::cerr << "[UPD-DIST] txn=" << context_->txn_->get_transaction_id()
                          << " start=" << context_->txn_->get_start_ts()
                          << " rid=(" << rid.page_no << "," << rid.slot_no << ")"
                          << " d_next " << dv0 << " -> " << dv1 << std::endl;
            }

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
            
            // 更新堆后删除旧键（先插后删的收尾）：新键已入索引，此刻删除旧键
            // 不会产生“索引无可定位条目”的窗口。SSI 检查已在此前完成，其后无异常点；
            // 事务后续 abort 回滚时（删除旧键已发生）可安全地“删新键 + 重插旧键”。
            for (size_t ki = 0; ki < tab_.indexes.size(); ++ki) {
                if (!idx_changed[ki]) continue;
                auto &index = tab_.indexes[ki];
                auto ih = sm_manager_->ihs_.at(sm_manager_->get_ix_manager()->get_index_name(tab_name_, index.cols)).get();
                // P1：键级补漏登记（在摘除旧索引条目前调用）——按 (表, 该索引的旧键)
                // 登记本 rid，供 all_eq 点查对该键做 O(1) 命中探测后精确补漏（旧键已摘、
                // 新键已插，按旧键点查漏读，需补回对当前快照可见的旧版本）。键不变的索引
                // 跳过（行仍在索引中，索引流按原键可定位，无漏读窗口）。
                if (context_ != nullptr && context_->mvcc_mgr_ != nullptr && context_->txn_ != nullptr &&
                    is_mvcc_level(context_->txn_->get_isolation_level())) {
                    context_->mvcc_mgr_->register_moved_key(tab_name_,
                                                            std::string(old_keys[ki].get(), index.col_tot_len), rid);
                }
                ih->delete_entry(old_keys[ki].get(), rid, context_->txn_);
            }
            
            // WAL: 已提前到物理修改之后立即写入（见上方），此处不再重复写日志
        }
        return nullptr;
    }

    // 当前行 RID（UPDATE 无输出行，返回抽象占位）
    Rid &rid() override { return _abstract_rid; }
};