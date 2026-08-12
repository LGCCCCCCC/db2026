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
// 文件作用：INSERT 执行器。把 VALUES 中的一行值写入目标表的数据文件
//   （RmFileHandle），并同步维护该表所有索引（InsertRecord / insert_entry）。
//
// 核心成员：
//   tab_       —— 目标表元数据（列定义）
//   values_    —— 待插入的一行值（与列一一对应）
//   fh_ / tab_name_ —— 表数据文件句柄 / 表名
//   ctx_       —— 执行上下文（事务等）
//
// 执行流程（beginTuple）：取 values_ → 校验列数/类型 → 计算 record 长度 →
//   fh_->insert_record 写入数据页 → 逐索引 insert_entry。
// 涉及：第 1 章外连接无关；NULL 透传工程不涉及（本执行器不产生 NULL 标记）。
// ============================================================================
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
    // 构造：绑定存储管理器/表名/待插入值，校验列数并取表数据文件句柄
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

    // 执行插入：构造记录字节 → 物理插入（WAL/屏障/延迟可见）→ 逐索引插入 →
    // MVCC 冲突检测与版本链创建 → 写集与 SSI 追踪；唯一键冲突回滚并抛可重试异常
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
        // WAL-before-page 屏障：物理插入 → WAL 追加 → 设页 LSN 全段持共享锁，
        // 与 STATIC_CHECKPOINT 的独占屏障互斥。否则并发 CHECKPOINT 的
        // flush_all_pages 可能在 WAL 记录追加前把携带新行的脏页落盘，SIGKILL
        // 后该 INSERT 日志永久丢失、恢复无法撤销 → 未提交行残留（COUNT 多行）。
        //
        // 【为何 INSERT 保持"物理插入 → WAL"而非 UPDATE/DELETE 的"WAL 先写"】
        // INSERT 日志记录必须携带 rid，而 rid 由 insert_record 在空闲槽位遍历后
        // 才确定（src-68c3 靠 insert_record 的槽位回调在"槽已保留、bitmap 未置位"
        // 时写日志；本实现的 can_reuse 回调会被候选槽循环多次调用，不能复用）。
        // 物理先写在这里是安全的：keep_pinned 使目标页在"物理写 → WAL → 设页
        // LSN"全程 pin（不可驱逐），WriteBarrierGuard 挡 checkpoint，因此新行
        // 在任何落盘路径前，WAL 记录必已进入日志缓冲；之后 set_page_lsn 使驱逐
        // 按新页 LSN 先刷日志段（flush_log_to_disk_until）再落页 —— 与 WAL 先写
        // 的落盘语义等价。UPDATE/DELETE 因 rid 写前已知，可直接对齐 WAL 先写，
        // 不依赖 pin+屏障时序。
        const bool ins_wal = (context_ != nullptr && context_->log_mgr_ != nullptr &&
                              context_->txn_ != nullptr);
        {
            WriteBarrierGuard ins_barrier(ins_wal ? context_->log_mgr_ : nullptr);

            // MVCC 下延迟可见：物理行先写入但对外不可见，待版本链建立后再发布。
            // 否则 ①物理插入 ②建索引 ③create_version 之间存在窗口，并发扫描会因
            // get_visible_version 返回 0（无版本链）而回退读物理文件，脏读到未提交插入。
            // keep_pinned=ins_wal：物理写后目标页保持 pin，直到下方 WAL 追加 +
            // set_page_lsn 完成才由 PinnedGuard 归还——关闭普通页驱逐窗口
            // （驱逐按旧页 LSN 刷日志，若页在 set_page_lsn 前落盘、WAL 记录仍在
            // 内存缓冲，SIGKILL 后该 INSERT 日志永久丢失 → 幽灵行残留 COUNT 偏多）。
            rid_ = fh_->insert_record(rec.data, context_, reuse_check_ptr, mvcc_mode, ins_wal);

            // RAII：归还 keep_pinned 留下的页 pin。WAL 段任何异常（如日志缓冲
            // 扩容失败）都会走析构归还，杜绝 pin 泄漏耗尽缓冲池（后续
            // fetch_page/new_page 返回 nullptr 会使整个 server 崩溃）。
            struct PinnedGuard {
                BufferPoolManager *bpm;
                PageId pid;
                ~PinnedGuard() {
                    if (bpm != nullptr) {
                        bpm->unpin_page(pid, true);
                    }
                }
            };
            PinnedGuard pin_guard{ins_wal ? sm_manager_->get_bpm() : nullptr,
                                  PageId{fh_->GetFd(), ins_wal ? rid_.page_no : INVALID_PAGE_ID}};

            // WAL: 物理修改后立即写 INSERT 日志 + 设置页 LSN（WAL-before-page）。
            // 必须在索引插入/MVCC 检测之前：此后页才可被驱逐，而驱逐会按新页 LSN
            // 精确刷日志段（flush_log_to_disk_until），新行日志必先于页落盘。
            if (ins_wal) {
                InsertLogRecord log_rec(context_->txn_->get_transaction_id(), rec, rid_, tab_name_);
                log_rec.prev_lsn_ = context_->txn_->get_prev_lsn();
                lsn_t lsn = context_->log_mgr_->add_log_to_buffer(&log_rec);
                context_->txn_->set_prev_lsn(lsn);
                sm_manager_->get_bpm()->set_page_lsn(PageId{fh_->GetFd(), rid_.page_no}, lsn);
            }
        }

        // RAII：无论正常返回还是任意路径抛异常，都会发布（对已回滚的 rid 是无害的空操作），
        // 保证不会有 rid 永久滞留在「待发布」集合里而变成不可见的僵尸行。
        struct PublishGuard {
            RmFileHandle *fh;
            const Rid *rid;
            bool armed;
            ~PublishGuard() { if (armed) fh->publish_insert(*rid); }
        } publish_guard{fh_, &rid_, mvcc_mode};
        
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
                // 唯一性约束冲突：这是并发事务之间的正常写写冲突（典型如 NewOrder
                // 并发读到相同 d_next_o_id 撞同一 (o_w_id,o_d_id,o_id)），必须返回
                // 可重试的 TransactionAbortException，让上层（tester 的 AUTO_ABORT）
                // 重试整个事务后重新读到已递增的序号。若抛 InternalError 会被 tester
                // 判为不可重试 ERROR，32 客户端高并发下 NewOrder 撞车概率不低，
                // 排名期必 FAIL。
                // 回滚已插入的记录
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
                    rollback_ih->delete_entry(rollback_key, rid_, context_->txn_);
                    delete[] rollback_key;
                }
                throw TransactionAbortException(context_->txn_->get_transaction_id(),
                                                AbortReason::UNIQUE_KEY_CONFLICT);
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
                    ih->delete_entry(key, rid_, context_->txn_);
                    delete[] key;
                }
                fh_->delete_record(rid_, context_);
                throw TransactionAbortException(context_->txn_->get_transaction_id(),
                                                AbortReason::WRITE_WRITE_CONFLICT);
            }
        }
        
        // MVCC: 创建新版本（在记录写操作之前，保证 abort 时版本链也会被清理）。
        // register_dirty=false：INSERT 行索引条目已存在、可见版本即物理记录，索引流
        // 完全覆盖，补充扫描永不产出结果 —— 不登记 dirty_rids，避免脏集被 order_line
        // 等大量 INSERT 灌满（warmup 并发写大时 OrderStatus 等只读范围查询的
        // O(全表脏集) 补充扫描被无限放大）。
        if (context_->mvcc_mgr_ != nullptr && context_->txn_ != nullptr &&
            is_mvcc_level(context_->txn_->get_isolation_level())) {
            context_->mvcc_mgr_->create_version(tab_name_, rid_, rec,
                                                 context_->txn_->get_transaction_id(), false);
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
        
        // WAL: 已提前到物理插入之后立即写入（见上方），此处不再重复写日志

        return nullptr;
    }
    // 返回插入行的物理 RID
    Rid &rid() override { return rid_; }
};