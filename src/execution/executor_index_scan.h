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

#include <limits.h>
#include <float.h>

#include "execution_defs.h"
#include "execution_manager.h"
#include "executor_abstract.h"
#include "index/ix.h"
#include "system/sm.h"
#include "transaction/mvcc_manager.h"
#include "transaction/ssi_manager.h"
#include "transaction/txn_defs.h"

static std::map<CompOp, CompOp> swap_op = {
    {OP_EQ, OP_EQ}, {OP_NE, OP_NE}, {OP_LT, OP_GT},
    {OP_GT, OP_LT}, {OP_LE, OP_GE}, {OP_GE, OP_LE},
};

class IndexScanExecutor : public AbstractExecutor {
   private:
    SmManager *sm_manager_;
    std::string tab_name_;                      // 表名称
    std::vector<Condition> conds_;              // 扫描条件
    std::vector<std::string> index_col_names_;  // index scan涉及到的索引包含的字段
    TabMeta& tab_;                              // 表的元数据
    RmFileHandle *fh_;                          // 表的数据文件句柄
    std::vector<ColMeta> cols_;                 // 需要读取的字段
    size_t len_;                                // 选取出来的一条记录的长度
    IndexMeta& index_meta_;                     // index scan涉及到的索引元数据
    
    Rid rid_;
    std::unique_ptr<IxScan> scan_;
    std::unique_ptr<RmRecord> rm_record_;
    
    IxIndexHandle* ih_;
    Iid lower_;
    Iid upper_;
    bool already_begin_{false};
    bool is_end_{false};
    
    constexpr static int int_min_ = INT32_MIN;
    constexpr static int int_max_ = INT32_MAX;
    constexpr static float float_min_ = FLT_MIN;
    constexpr static float float_max_ = FLT_MAX;
    
    // 根据不同的列值类型设置不同的最大值
    void set_remaining_all_max(int last_idx, char*& key) {
        for (size_t i = last_idx; i < index_meta_.cols.size(); ++i) {
            auto& col = index_meta_.cols[i];
            if (col.type == TYPE_INT) {
                memcpy(key + col.offset, &int_max_, sizeof(int));
            } else if (col.type == TYPE_FLOAT) {
                memcpy(key + col.offset, &float_max_, sizeof(float));
            } else if (col.type == TYPE_STRING) {
                memset(key + col.offset, 0xff, col.len);
            } else {
                throw InternalError("Unexpected data type！");
            }
        }
    }
    
    // 根据不同的列值类型设置不同的最小值
    void set_remaining_all_min(int last_idx, char*& key) {
        for (size_t i = last_idx; i < index_meta_.cols.size(); ++i) {
            auto& col = index_meta_.cols[i];
            if (col.type == TYPE_INT) {
                memcpy(key + col.offset, &int_min_, sizeof(int));
            } else if (col.type == TYPE_FLOAT) {
                memcpy(key + col.offset, &float_min_, sizeof(float));
            } else if (col.type == TYPE_STRING) {
                memset(key + col.offset, 0, col.len);
            } else {
                throw InternalError("Unexpected data type！");
            }
        }
    }
    
    // 判断是否满足单个谓词条件
    bool cmp_cond(const RmRecord* rec, const Condition& cond) {
        auto lhs_col = get_col(cols_, cond.lhs_col);
        const char* lhs_data = rec->data + lhs_col->offset;
        char* rhs_data;
        ColType rhs_type;
        
        if (cond.is_rhs_val) {
            rhs_type = cond.rhs_val.type;
            rhs_data = cond.rhs_val.raw->data;
        } else {
            // 列与列比较（暂不支持）
            assert(0);
        }
        
        // 类型兼容性检查（支持INT和FLOAT互转）
        if (lhs_col->type != rhs_type) {
            if ((lhs_col->type == TYPE_INT || lhs_col->type == TYPE_FLOAT) &&
                (rhs_type == TYPE_INT || rhs_type == TYPE_FLOAT)) {
                // INT和FLOAT可以互相比较
            } else {
                throw IncompatibleTypeError(coltype2str(lhs_col->type), coltype2str(rhs_type));
            }
        }
        
        int cmp = ix_compare(lhs_data, rhs_data, lhs_col->type, lhs_col->len);
        switch (cond.op) {
            case OP_EQ: return cmp == 0;
            case OP_NE: return cmp != 0;
            case OP_LT: return cmp < 0;
            case OP_GT: return cmp > 0;
            case OP_LE: return cmp <= 0;
            case OP_GE: return cmp >= 0;
            default:
                throw InternalError("Unexpected op type！");
        }
    }
    
    // 判断是否满足所有条件
    bool cmp_conds(const RmRecord* rec, const std::vector<Condition>& conds) {
        for (const auto& cond : conds) {
            if (!cmp_cond(rec, cond)) {
                return false;
            }
        }
        return true;
    }

   public:
    IndexScanExecutor(SmManager *sm_manager, std::string tab_name, std::vector<Condition> conds, std::vector<std::string> index_col_names,
                    Context *context) 
        : sm_manager_(sm_manager),
          tab_name_(std::move(tab_name)),
          conds_(std::move(conds)),
          index_col_names_(std::move(index_col_names)),
          tab_(sm_manager_->db_.get_table(tab_name_)),
          index_meta_(*tab_.get_index_meta(index_col_names_)) {
        context_ = context;
        fh_ = sm_manager_->fhs_.at(tab_name_).get();
        cols_ = tab_.cols;
        len_ = cols_.back().offset + cols_.back().len;
        
        // 交换条件的左右操作数，确保lhs在当前表上
        for (auto &cond : conds_) {
            if (cond.lhs_col.tab_name != tab_name_) {
                assert(!cond.is_rhs_val && cond.rhs_col.tab_name == tab_name_);
                std::swap(cond.lhs_col, cond.rhs_col);
                cond.op = swap_op.at(cond.op);
            }
        }
        
        // 获取索引句柄
        const auto index_name = sm_manager_->get_ix_manager()->get_index_name(tab_name_, index_col_names_);
        ih_ = sm_manager_->ihs_[index_name].get();
    }

    // ========== MVCC 和 SSI 辅助函数 ==========

    /** Bug 8 修复：获取 rid 的 MVCC 可见版本，nullptr 表示不可见 */
    std::unique_ptr<RmRecord> get_mvcc_record(const Rid& rid) {
        if (context_ == nullptr || context_->mvcc_mgr_ == nullptr || context_->txn_ == nullptr) {
            try { return fh_->get_record(rid, context_); } catch (...) { return nullptr; }
        }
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
            try { return fh_->get_record(rid, context_); } catch (...) { return nullptr; }
        } else if (result == 1 && ver_record != nullptr) {
            return ver_record;
        }
        return nullptr;
    }

    /** SSI: 记录点读并检测读端依赖，形成危险结构时抛出异常 */
    void ssi_do_point_read(const Rid& rid) {
        if (context_ == nullptr || context_->ssi_mgr_ == nullptr || context_->txn_ == nullptr) return;
        if (!is_ssi_level(context_->txn_->get_isolation_level())) return;
        if (context_->ssi_no_read_track_) return;  // 写操作的 rid 收集扫描不记录读
        txn_id_t txn_id = context_->txn_->get_transaction_id();
        context_->ssi_mgr_->add_read_record(txn_id, tab_name_, rid);
        // 检查快照不可见的写入者
        auto invisible_writers = context_->mvcc_mgr_->get_invisible_writers(
            tab_name_, rid, txn_id,
            context_->txn_->get_start_ts(),
            context_->txn_->get_active_at_begin());
        if (!invisible_writers.empty()) {
            bool danger = context_->ssi_mgr_->on_read(txn_id, tab_name_, invisible_writers);
            if (danger) {
                throw TransactionAbortException(txn_id, AbortReason::SSI_DANGEROUS_STRUCTURE);
            }
        }
    }


    void beginTuple() override {
        // SSI: 记录谓词读并检测读端依赖
        if (context_ != nullptr && context_->ssi_mgr_ != nullptr && context_->txn_ != nullptr &&
            is_ssi_level(context_->txn_->get_isolation_level()) && !context_->ssi_no_read_track_) {
            context_->ssi_mgr_->add_predicate_read(
                context_->txn_->get_transaction_id(), tab_name_, conds_);
            // 检查表级不可见写入者（精确谓词匹配：只有落在查询范围内的写入才建立依赖）
            auto& cols_ref = cols_;
            auto& conds_ref = conds_;
            auto invisible_writers = context_->mvcc_mgr_->get_invisible_writers_for_table(
                tab_name_, context_->txn_->get_transaction_id(),
                context_->txn_->get_start_ts(), context_->txn_->get_active_at_begin(),
                [&cols_ref, &conds_ref](const char* data) {
                    return eval_conds_on_record(data, cols_ref, conds_ref);
                });
            if (!invisible_writers.empty()) {
                bool danger = context_->ssi_mgr_->on_read(
                    context_->txn_->get_transaction_id(), tab_name_, invisible_writers);
                if (danger) {
                    throw TransactionAbortException(context_->txn_->get_transaction_id(),
                                                    AbortReason::SSI_DANGEROUS_STRUCTURE);
                }
            }
        }

        if (already_begin_) {
            is_end_ = false;
            scan_ = std::make_unique<IxScan>(ih_, lower_, upper_, sm_manager_->get_bpm());
            // 找到第一个符合条件的记录
            while (!scan_->is_end()) {
                rid_ = scan_->rid();
                if (rid_.page_no < 1) { scan_->next(); continue; }  // 跳过无效Rid
                rm_record_ = get_mvcc_record(rid_);
                if (rm_record_ == nullptr) { scan_->next(); continue; }
                if (conds_.empty() || cmp_conds(rm_record_.get(), conds_)) {
                    ssi_do_point_read(rid_);
                    return;
                }
                scan_->next();
            }
            is_end_ = true;
            return;
        }
        
        // 用两个独立 buffer 分别保存下界键和上界键
        char* lower_key = new char[index_meta_.col_tot_len];
        char* upper_key = new char[index_meta_.col_tot_len];
        memset(lower_key, 0, index_meta_.col_tot_len);
        memset(upper_key, 0, index_meta_.col_tot_len);
        
        // 按索引列顺序，逐列分析条件并填充键值
        // lower_key：用于计算下界；upper_key：用于计算上界
        // lower_op / upper_op：最终确定边界是开区间还是闭区间
        CompOp lower_op = OP_GE;   // 默认下界闭区间
        CompOp upper_op = OP_LE;   // 默认上界闭区间
        bool has_lower = false;
        bool has_upper = false;
        int lower_key_len = 0;     // lower_key 中已填充的字节数
        int upper_key_len = 0;     // upper_key 中已填充的字节数
        bool lower_stopped = false; // 是否遇到范围条件，停止继续匹配后续列
        bool upper_stopped = false;
        
        for (size_t i = 0; i < index_meta_.col_num; ++i) {
            const auto& index_col = index_meta_.cols[i];
            
            // 在条件列表中查找与当前索引列对应的等值/范围条件
            const Condition* eq_cond  = nullptr;
            const Condition* gt_cond  = nullptr;  // > 或 >=
            const Condition* lt_cond  = nullptr;  // < 或 <=
            
            for (const auto& cond : conds_) {
                if (cond.lhs_col.col_name != index_col.name || !cond.is_rhs_val) continue;
                if (cond.op == OP_EQ)                              eq_cond = &cond;
                else if (cond.op == OP_GT || cond.op == OP_GE)    gt_cond = &cond;
                else if (cond.op == OP_LT || cond.op == OP_LE)    lt_cond = &cond;
            }
            
            // --- 填充 lower_key ---
            if (!lower_stopped) {
                if (eq_cond) {
                    memcpy(lower_key + lower_key_len, eq_cond->rhs_val.raw->data, index_col.len);
                    lower_key_len += index_col.len;
                } else if (gt_cond) {
                    memcpy(lower_key + lower_key_len, gt_cond->rhs_val.raw->data, index_col.len);
                    lower_key_len += index_col.len;
                    lower_op = gt_cond->op;   // OP_GT 或 OP_GE
                    has_lower = true;
                    lower_stopped = true;     // 范围条件后不再匹配后续列
                } else {
                    // 此列无下界条件，后续列也不能用索引
                    lower_stopped = true;
                }
            }
            
            // --- 填充 upper_key ---
            if (!upper_stopped) {
                if (eq_cond) {
                    memcpy(upper_key + upper_key_len, eq_cond->rhs_val.raw->data, index_col.len);
                    upper_key_len += index_col.len;
                } else if (lt_cond) {
                    memcpy(upper_key + upper_key_len, lt_cond->rhs_val.raw->data, index_col.len);
                    upper_key_len += index_col.len;
                    upper_op = lt_cond->op;   // OP_LT 或 OP_LE
                    has_upper = true;
                    upper_stopped = true;
                } else {
                    upper_stopped = true;
                }
            }
            
            // 若两侧均已停止匹配，提前退出
            if (lower_stopped && upper_stopped) break;
        }
        
        // 计算 lower_key 已匹配到第几列（用于填充剩余列的极小/极大值）
        auto calc_matched_cols = [&](int filled_len) -> int {
            int matched = 0;
            int acc = 0;
            for (size_t i = 0; i < index_meta_.cols.size(); ++i) {
                acc += index_meta_.cols[i].len;
                if (acc <= filled_len) matched++;
                else break;
            }
            return matched;
        };
        
        int lower_matched = calc_matched_cols(lower_key_len);
        int upper_matched = calc_matched_cols(upper_key_len);
        
        // --- 计算 lower_ ---
        if (lower_key_len == 0 && !has_lower) {
            // 没有任何下界条件
            lower_ = ih_->leaf_begin();
        } else if (has_lower) {
            // 有显式的 > 或 >= 条件
            set_remaining_all_max(lower_matched, lower_key);
            if (lower_op == OP_GT) {
                lower_ = ih_->upper_bound(lower_key);   // 严格大于：从 upper_bound 开始
            } else {
                // OP_GE：填充后续列为最小值，从 lower_bound 开始
                set_remaining_all_min(lower_matched, lower_key);
                lower_ = ih_->lower_bound(lower_key);
            }
        } else {
            // 全是等值列（lower_key 全填了具体值），填充后续列为最小值
            set_remaining_all_min(lower_matched, lower_key);
            lower_ = ih_->lower_bound(lower_key);
        }
        
        // --- 计算 upper_ ---
        if (upper_key_len == 0 && !has_upper) {
            // 没有任何上界条件
            upper_ = ih_->leaf_end();
        } else if (has_upper) {
            // 有显式的 < 或 <= 条件
            if (upper_op == OP_LT) {
                // 严格小于：填充后续列为最小值，从 lower_bound 开始（不含该值）
                set_remaining_all_min(upper_matched, upper_key);
                upper_ = ih_->lower_bound(upper_key);
            } else {
                // OP_LE：填充后续列为最大值，从 upper_bound 开始（含该值）
                set_remaining_all_max(upper_matched, upper_key);
                upper_ = ih_->upper_bound(upper_key);
            }
        } else {
            // 全是等值列，填充后续列为最大值
            set_remaining_all_max(upper_matched, upper_key);
            upper_ = ih_->upper_bound(upper_key);
        }
        
        delete[] lower_key;
        delete[] upper_key;
        
        // 创建扫描器
        scan_ = std::make_unique<IxScan>(ih_, lower_, upper_, sm_manager_->get_bpm());
        already_begin_ = true;
        
        // 找到第一个符合条件的记录
        while (!scan_->is_end()) {
            rid_ = scan_->rid();
            if (rid_.page_no < 1) { scan_->next(); continue; }  // 跳过无效Rid
            rm_record_ = get_mvcc_record(rid_);
            if (rm_record_ == nullptr) { scan_->next(); continue; }
            if (conds_.empty() || cmp_conds(rm_record_.get(), conds_)) {
                ssi_do_point_read(rid_);
                return;
            }
            scan_->next();
        }
        is_end_ = true;
    }


    void nextTuple() override {
        if (scan_->is_end()) {
            is_end_ = true;
            return;
        }
        
        for (scan_->next(); !scan_->is_end(); scan_->next()) {
            rid_ = scan_->rid();
            if (rid_.page_no < 1) continue;  // 跳过无效Rid
            rm_record_ = get_mvcc_record(rid_);
            if (rm_record_ == nullptr) continue;
            if (conds_.empty() || cmp_conds(rm_record_.get(), conds_)) {
                ssi_do_point_read(rid_);
                return;
            }
        }
        is_end_ = true;
    }

    std::unique_ptr<RmRecord> Next() override { 
        return std::move(rm_record_); 
    }

    Rid &rid() override { return rid_; }
    
    const std::vector<ColMeta> &cols() const override { return cols_; }
    
    size_t tupleLen() const override { return len_; }
    
    bool is_end() const override { return is_end_; }
    
    std::string getType() override { return "IndexScanExecutor"; }
};