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
// 文件头注释（2026 线下功能题备赛专用，仅增加注释，未改动任何代码）
// ----------------------------------------------------------------------------
// 文件作用：顺序扫描执行器（SeqScan）。全表遍历 RmTable，逐行评估下推谓词
//   （conds_），通过则输出。eval_conds 内按条件类型分发比较
//   （OP_EQ/OP_LIKE/OP_IS_NULL 等，见 common.h 的 CompOp）。
//
// 涉及章节（《2026年线下功能题完整修改方案.md》）：
//   第 4 章 LIKE —— 条件求值扩展 OP_LIKE
//   第 5 章 IS NULL —— 条件求值扩展 IS NULL / IS NOT NULL
// ============================================================================

#include "execution_defs.h"
#include "execution_manager.h"
#include "executor_abstract.h"
#include "index/ix.h"
#include "system/sm.h"
#include "transaction/mvcc_manager.h"
#include "transaction/ssi_manager.h"
#include "transaction/txn_defs.h"

class SeqScanExecutor : public AbstractExecutor {
   private:
    std::string tab_name_;              // 表的名称
    std::vector<Condition> conds_;      // scan的条件
    RmFileHandle *fh_;                  // 表的数据文件句柄
    std::vector<ColMeta> cols_;         // scan后生成的记录的字段
    size_t len_;                        // scan后生成的每条记录的长度
    std::vector<Condition> fed_conds_;  // 同conds_，两个字段相同

    Rid rid_;
    std::unique_ptr<RecScan> scan_;     // table_iterator
    std::unique_ptr<RmRecord> mvcc_current_rec_;  // MVCC 版本数据缓存

    // 补充扫描：物理上已不存在但对当前快照仍可见的记录（被并发已提交事务删除的记录）
    std::vector<std::pair<Rid, RmRecord>> extra_recs_;
    size_t extra_idx_ = 0;
    bool done_ = false;

    SmManager *sm_manager_;

   public:
    // 构造：绑定存储管理器/表名/条件，从表元数据加载列与元组长，记录 Context
    SeqScanExecutor(SmManager *sm_manager, std::string tab_name, std::vector<Condition> conds, Context *context) {
        sm_manager_ = sm_manager;
        tab_name_ = std::move(tab_name);
        conds_ = std::move(conds);
        TabMeta &tab = sm_manager_->db_.get_table(tab_name_);
        fh_ = sm_manager_->fhs_.at(tab_name_).get();
        cols_ = tab.cols;
        len_ = cols_.back().offset + cols_.back().len;

        context_ = context;

        fed_conds_ = conds_;
    }

    // 开始迭代：SSI 记录谓词读并检测读端依赖；构建补充记录集合并定位首条可见记录
    void beginTuple() override {
        // SSI: 记录谓词读，并检测读端依赖
        if (ssi_track_predicate_read()) {
            if (context_ && context_->txn_) {
                throw TransactionAbortException(context_->txn_->get_transaction_id(),
                                                AbortReason::SSI_DANGEROUS_STRUCTURE);
            }
        }

        // 计算物理上缺失但快照可见的记录（被并发已提交/未提交事务删除，但当前快照仍应看到）
        build_extra_records();
        extra_idx_ = 0;
        done_ = false;

        scan_ = std::make_unique<RmScan>(fh_);
        advance();
    }

    // 推进到下一条可见记录
    void nextTuple() override {
        advance();
    }

    // 返回当前可见记录（move 语义，取出后 mvcc_current_rec_ 置空）
    std::unique_ptr<RmRecord> Next() override {
        return std::move(mvcc_current_rec_);
    }

    // 迭代结束判断
    bool is_end() const override {
        return done_;
    }

   private:
    // 推进到下一个匹配且可见的记录：先物理扫描，再补充缺失记录
    void advance() {
        // 阶段1：物理扫描
        while (scan_ != nullptr && !scan_->is_end()) {
            rid_ = scan_->rid();
            scan_->next();  // 预先前进
            auto rec = get_mvcc_record(rid_);
            if (rec == nullptr) continue;
            if (!eval_conds(cols_, fed_conds_, rec.get())) continue;
            mvcc_current_rec_ = std::move(rec);
            if (ssi_track_read(rid_)) {
                throw TransactionAbortException(context_->txn_->get_transaction_id(),
                                                AbortReason::SSI_DANGEROUS_STRUCTURE);
            }
            return;
        }
        // 阶段2：补充扫描（物理缺失但快照可见的记录）
        while (extra_idx_ < extra_recs_.size()) {
            Rid er_rid = extra_recs_[extra_idx_].first;
            RmRecord& er_rec = extra_recs_[extra_idx_].second;
            ++extra_idx_;
            if (!eval_conds(cols_, fed_conds_, &er_rec)) continue;
            rid_ = er_rid;
            mvcc_current_rec_ = std::make_unique<RmRecord>(er_rec);
            if (ssi_track_read(rid_)) {
                throw TransactionAbortException(context_->txn_->get_transaction_id(),
                                                AbortReason::SSI_DANGEROUS_STRUCTURE);
            }
            return;
        }
        done_ = true;
        mvcc_current_rec_ = nullptr;
    }

    // 构建补充记录集合（仅 MVCC 级别）
    void build_extra_records() {
        extra_recs_.clear();
        if (context_ == nullptr || context_->mvcc_mgr_ == nullptr || context_->txn_ == nullptr) return;
        if (!is_mvcc_level(context_->txn_->get_isolation_level())) return;
        // 本表无任何未稳定版本链 ⇒ 补充必为空集，直接跳过 O(全表 deleted_rids 集合) 的遍历。
        // 语义等价性：beginTuple 时刻集合为空 ⇒ 此刻构建补充也必为空；与 beginTuple 同时
        // 发生的并发删/改无论是否走本门控都存在相同竞速窗口，行为等价。
        // 此门控对齐 IndexScan/CountIndexAggregate 的补充门控，消除 SeqScan 每次 beginTuple
        // 的全表 deleted 集合遍历（JOIN 内表每行左表记录重扫时该代价被放大 K 倍）。
        if (!context_->mvcc_mgr_->table_has_unsettled_entries(tab_name_)) {
            return;
        }
        extra_recs_ = context_->mvcc_mgr_->get_visible_absent_records(
            tab_name_,
            context_->txn_->get_transaction_id(),
            context_->txn_->get_start_ts(),
            context_->txn_->get_active_at_begin(),
            [this](const Rid& r) { return fh_->is_record(r); });
    }

   public:

    // 输出元组长度（字节数）
    size_t tupleLen() const override {
        return len_;
    }
    
    // 输出列元数据
    const std::vector<ColMeta> &cols() const override {
        return cols_;
    }
    
    // 逐条评估条件（AND 语义）：任一条件不满足即返回 false
    bool eval_conds(const std::vector<ColMeta> &rec_cols, const std::vector<Condition> &conds, const RmRecord *rec) {
        for (auto &cond : conds) {
            auto lhs_col = get_col(rec_cols, cond.lhs_col);
            char *lhs_data = rec->data + lhs_col->offset;
            char *rhs_data;
            ColType rhs_type;
            int rhs_len;
            
            if (cond.is_rhs_val) {
                rhs_type = cond.rhs_val.type;
                rhs_data = cond.rhs_val.raw->data;
                rhs_len = cond.rhs_val.raw->size;
            } else {
                auto rhs_col = get_col(rec_cols, cond.rhs_col);
                rhs_type = rhs_col->type;
                rhs_data = rec->data + rhs_col->offset;
                rhs_len = rhs_col->len;
            }
            
            // 支持 INT 和 FLOAT 之间的比较
            int cmp = compare_values(lhs_data, lhs_col->type, lhs_col->len,
                                     rhs_data, rhs_type, rhs_len);
            
            if (!eval_cond(cmp, cond.op)) {
                return false;
            }
        }
        return true;
    }
    
    // 支持跨类型比较的函数
    int compare_values(const char *lhs_data, ColType lhs_type, int lhs_len,
                      const char *rhs_data, ColType rhs_type, int rhs_len) {
        // 如果两边类型相同，直接使用 ix_compare
        if (lhs_type == rhs_type) {
            return ix_compare(lhs_data, rhs_data, lhs_type, lhs_len);
        }
        
        // INT 和 FLOAT 之间的比较
        if ((lhs_type == TYPE_INT && rhs_type == TYPE_FLOAT) ||
            (lhs_type == TYPE_FLOAT && rhs_type == TYPE_INT)) {
            float lhs_val, rhs_val;
            
            if (lhs_type == TYPE_INT) {
                lhs_val = static_cast<float>(*(int*)lhs_data);
            } else {
                lhs_val = *(float*)lhs_data;
            }
            
            if (rhs_type == TYPE_INT) {
                rhs_val = static_cast<float>(*(int*)rhs_data);
            } else {
                rhs_val = *(float*)rhs_data;
            }
            
            return (lhs_val < rhs_val) ? -1 : ((lhs_val > rhs_val) ? 1 : 0);
        }
        
        // 其他情况：类型不兼容
        throw IncompatibleTypeError(coltype2str(lhs_type), coltype2str(rhs_type));
    }
    
    // 比较结果按运算符判定（OP_EQ/OP_NE/...）；未知运算符抛异常
    bool eval_cond(int cmp, CompOp op) {
        switch (op) {
            case OP_EQ: return cmp == 0;
            case OP_NE: return cmp != 0;
            case OP_LT: return cmp < 0;
            case OP_GT: return cmp > 0;
            case OP_LE: return cmp <= 0;
            case OP_GE: return cmp >= 0;
            default: throw InternalError("Unknown CompOp");
        }
    }
    
    // MVCC: 获取当前 rid 对应的可见版本记录
    // 返回 nullptr 表示不可见
    std::unique_ptr<RmRecord> get_mvcc_record(const Rid& rid) {
        if (context_ == nullptr || context_->mvcc_mgr_ == nullptr || context_->txn_ == nullptr) {
            // 没有 MVCC 上下文，直接从物理文件读
            try { return fh_->get_record(rid, context_); } catch (...) { return nullptr; }
        }

        // 非 MVCC 隔离级别（如未显式设置）直接读物理文件最新数据
        if (!is_mvcc_level(context_->txn_->get_isolation_level())) {
            try { return fh_->get_record(rid, context_); } catch (...) { return nullptr; }
        }

        std::unique_ptr<RmRecord> ver_record;
        int result = context_->mvcc_mgr_->get_visible_version(
            tab_name_, rid,
            context_->txn_->get_transaction_id(),
            context_->txn_->get_start_ts(),
            context_->txn_->get_active_at_begin(),
            ver_record);

        if (result == 0) {
            // 无版本链信息，从物理文件读（该记录可能是旧数据或已被回滚）
            try { return fh_->get_record(rid, context_); } catch (...) { return nullptr; }
        } else if (result == 1 && ver_record != nullptr) {
            // 有可见版本，返回版本数据
            return ver_record;
        } else if (result == -1 && context_->ssi_no_read_track_) {
            // 写操作的 rid 收集扫描（UPDATE/DELETE 的 WHERE）命中对快照不可见的行：
            // 静默跳过会让该行悄悄退出写集（对齐：显式 TARGET_NOT_VISIBLE abort，
            // 让事务重试拿到新鲜快照）。纯读扫描的 -1 仍按快照隔离语义跳过。
            throw TransactionAbortException(context_->txn_->get_transaction_id(),
                                            AbortReason::TARGET_NOT_VISIBLE);
        } else {
            // 不可见
            return nullptr;
        }
    }
    
    // MVCC 可见性检查（保留兼容）
    bool is_mvcc_visible(const Rid& rid) {
        if (context_ == nullptr || context_->mvcc_mgr_ == nullptr || context_->txn_ == nullptr) {
            return true;
        }
        return context_->mvcc_mgr_->is_visible(
            tab_name_, rid,
            context_->txn_->get_transaction_id(),
            context_->txn_->get_start_ts(),
            context_->txn_->get_active_at_begin());
    }
    
    // SSI: 记录读操作并检查依赖（在读到有效记录后调用）
    // 返回 true 表示形成危险结构，需要 abort
    bool ssi_track_read(const Rid& rid) {
        if (context_ == nullptr || context_->ssi_mgr_ == nullptr || context_->txn_ == nullptr) {
            return false;
        }
        if (!is_ssi_level(context_->txn_->get_isolation_level())) {
            return false;
        }
        if (context_->ssi_no_read_track_) return false;  // 写操作的 rid 收集扫描不记录读
        txn_id_t txn_id = context_->txn_->get_transaction_id();

        // 记录点读
        context_->ssi_mgr_->add_read_record(txn_id, tab_name_, rid);

        // Bug 5 修复：检查有没有对本事务快照不可见的写入者
        // 这些写入者的写入会改变本次读结果 → 建立 current_reader ->rw writer 依赖
        auto invisible_writers = context_->mvcc_mgr_->get_invisible_writers(
            tab_name_, rid,
            txn_id,
            context_->txn_->get_start_ts(),
            context_->txn_->get_active_at_begin());

        if (!invisible_writers.empty()) {
            bool danger = context_->ssi_mgr_->on_read(txn_id, tab_name_, invisible_writers);
            if (danger) return true;
        }
        return false;
    }

    // SSI: 记录谓词读（在 beginTuple 开始时调用），同时检测读端依赖
    // 返回 true 表示形成危险结构，需要 abort
    bool ssi_track_predicate_read() {
        if (context_ == nullptr || context_->ssi_mgr_ == nullptr || context_->txn_ == nullptr) {
            return false;
        }
        if (!is_ssi_level(context_->txn_->get_isolation_level())) {
            return false;
        }
        if (context_->ssi_no_read_track_) return false;  // 写操作的 rid 收集扫描不记录读
        txn_id_t txn_id = context_->txn_->get_transaction_id();

        // 记录谓词读（含空结果查询）
        context_->ssi_mgr_->add_predicate_read(txn_id, tab_name_, fed_conds_);

        // 检查对本事务快照不可见、且落在本查询谓词范围内的写入者（精确谓词匹配）
        auto& cols = cols_;
        auto& conds = fed_conds_;
        auto invisible_writers = context_->mvcc_mgr_->get_invisible_writers_for_table(
            tab_name_,
            txn_id,
            context_->txn_->get_start_ts(),
            context_->txn_->get_active_at_begin(),
            [&cols, &conds](const char* data) {
                return eval_conds_on_record(data, cols, conds);
            });

        if (!invisible_writers.empty()) {
            bool danger = context_->ssi_mgr_->on_read(txn_id, tab_name_, invisible_writers);
            if (danger) return true;
        }
        return false;
    }

    Rid &rid() override { return rid_; }
};