/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2. */

#pragma once
#include <string>
#include "execution_defs.h"
#include "execution_manager.h"
#include "executor_abstract.h"
#include "index/ix.h"
#include "system/sm.h"
#include "transaction/mvcc_manager.h"
#include "transaction/ssi_manager.h"
#include "transaction/txn_defs.h"

/**
 * IndexNestedLoopJoinExecutor: 索引嵌套循环连接 (INLJ)
 * 
 * 当内表（右表）的连接列上有唯一索引时使用。
 * 对外表每一行，提取连接键值，通过索引在内表中快速定位匹配行。
 * 
 * 时间复杂度: O(N * logM) 相比 NLJ 的 O(N * M)
 */
class IndexNestedLoopJoinExecutor : public AbstractExecutor {
   private:
    std::unique_ptr<AbstractExecutor> left_;    // 外表/驱动表
    SmManager *sm_manager_;
    std::string right_tab_name_;                // 内表表名
    std::vector<Condition> join_conds_;         // 连接条件
    
    size_t len_;                                // join后记录长度
    std::vector<ColMeta> cols_;                 // join后的列
    std::vector<ColMeta> right_cols_;           // 右表的列
    size_t right_len_;                          // 右表记录长度
    
    RmFileHandle *right_fh_;                    // 右表数据文件句柄
    IxIndexHandle *right_ih_;                   // 右表索引句柄
    std::vector<std::string> index_col_names_;  // 索引列名
    IndexMeta index_meta_;                      // 索引元数据
    
    bool is_end_;
    std::unique_ptr<RmRecord> left_rec_;        // 当前左表记录
    
    // 右表匹配记录缓存（因为可能有多条匹配）
    std::vector<std::pair<Rid, std::unique_ptr<RmRecord>>> right_matches_;
    size_t right_match_idx_;

   public:
    IndexNestedLoopJoinExecutor(std::unique_ptr<AbstractExecutor> left,
                                SmManager *sm_manager,
                                std::string right_tab_name,
                                std::vector<std::string> index_col_names,
                                std::vector<Condition> join_conds,
                                Context *context)
        : left_(std::move(left)),
          sm_manager_(sm_manager),
          right_tab_name_(std::move(right_tab_name)),
          join_conds_(std::move(join_conds)),
          index_col_names_(std::move(index_col_names)),
          is_end_(false),
          right_match_idx_(0) {
        
        context_ = context;
        
        // 获取右表元数据
        TabMeta &right_tab = sm_manager_->db_.get_table(right_tab_name_);
        right_cols_ = right_tab.cols;
        right_len_ = right_cols_.back().offset + right_cols_.back().len;
        right_fh_ = sm_manager_->fhs_.at(right_tab_name_).get();
        
        // 获取索引句柄
        index_meta_ = *right_tab.get_index_meta(index_col_names_);
        const auto index_name = sm_manager_->get_ix_manager()->get_index_name(right_tab_name_, index_col_names_);
        right_ih_ = sm_manager_->ihs_[index_name].get();
        
        // 构建合并后的列
        len_ = left_->tupleLen() + right_len_;
        cols_ = left_->cols();
        auto rc = right_cols_;
        for (auto &col : rc) {
            col.offset += left_->tupleLen();
        }
        cols_.insert(cols_.end(), rc.begin(), rc.end());
    }

    void beginTuple() override {
        is_end_ = false;
        right_matches_.clear();
        right_match_idx_ = 0;
        
        left_->beginTuple();
        if (left_->is_end()) {
            is_end_ = true;
            return;
        }
        left_rec_ = left_->Next();
        
        // 查找右表匹配
        find_right_matches();
        
        // 如果当前左行没有匹配，继续找下一个
        while (right_matches_.empty()) {
            left_->nextTuple();
            if (left_->is_end()) {
                is_end_ = true;
                return;
            }
            left_rec_ = left_->Next();
            find_right_matches();
        }
    }

    void nextTuple() override {
        if (is_end_) return;
        
        right_match_idx_++;
        if (right_match_idx_ < right_matches_.size()) {
            return;  // 当前左行还有更多右表匹配
        }
        
        // 移动到下一个左表行
        while (true) {
            left_->nextTuple();
            if (left_->is_end()) {
                is_end_ = true;
                return;
            }
            left_rec_ = left_->Next();
            find_right_matches();
            if (!right_matches_.empty()) {
                return;
            }
        }
    }

    std::unique_ptr<RmRecord> Next() override {
        if (is_end_) return nullptr;
        
        // 拼接左右记录
        auto join_rec = std::make_unique<RmRecord>(len_);
        memcpy(join_rec->data, left_rec_->data, left_->tupleLen());
        memcpy(join_rec->data + left_->tupleLen(), 
               right_matches_[right_match_idx_].second->data, right_len_);
        
        return join_rec;
    }
    
    bool is_end() const override { return is_end_; }
    size_t tupleLen() const override { return len_; }
    const std::vector<ColMeta> &cols() const override { return cols_; }
    Rid &rid() override { return _abstract_rid; }
    std::string getType() override { return "IndexNestedLoopJoinExecutor"; }

   private:
    // MVCC: 获取右表 rid 的可见版本记录，nullptr 表示不可见
    std::unique_ptr<RmRecord> get_mvcc_record(const Rid& rid) {
        if (context_ == nullptr || context_->mvcc_mgr_ == nullptr || context_->txn_ == nullptr) {
            try { return right_fh_->get_record(rid, context_); } catch (...) { return nullptr; }
        }
        if (!is_mvcc_level(context_->txn_->get_isolation_level())) {
            try { return right_fh_->get_record(rid, context_); } catch (...) { return nullptr; }
        }
        std::unique_ptr<RmRecord> ver_record;
        int result = context_->mvcc_mgr_->get_visible_version(
            right_tab_name_, rid,
            context_->txn_->get_transaction_id(),
            context_->txn_->get_start_ts(),
            context_->txn_->get_active_at_begin(),
            ver_record);
        if (result == 0) {
            try { return right_fh_->get_record(rid, context_); } catch (...) { return nullptr; }
        } else if (result == 1 && ver_record != nullptr) {
            return ver_record;
        }
        return nullptr;
    }

    // SSI: 记录右表点读并检测读端依赖
    void ssi_track_right_read(const Rid& rid) {
        if (context_ == nullptr || context_->ssi_mgr_ == nullptr || context_->txn_ == nullptr) return;
        if (!is_ssi_level(context_->txn_->get_isolation_level())) return;
        if (context_->ssi_no_read_track_) return;
        txn_id_t txn_id = context_->txn_->get_transaction_id();
        context_->ssi_mgr_->add_read_record(txn_id, right_tab_name_, rid);
        auto invisible_writers = context_->mvcc_mgr_->get_invisible_writers(
            right_tab_name_, rid, txn_id,
            context_->txn_->get_start_ts(),
            context_->txn_->get_active_at_begin());
        if (!invisible_writers.empty()) {
            bool danger = context_->ssi_mgr_->on_read(txn_id, right_tab_name_, invisible_writers);
            if (danger) {
                throw TransactionAbortException(txn_id, AbortReason::SSI_DANGEROUS_STRUCTURE);
            }
        }
    }

    /**
     * 根据当前左表记录，通过索引查找右表中匹配的行
     */
    void find_right_matches() {
        right_matches_.clear();
        right_match_idx_ = 0;
        
        if (!left_rec_) return;
        
        // 从连接条件中提取键值
        // 连接条件形如: left_table.col = right_table.col
        // 需要从 left_rec_ 中提取连接键的值
        std::unique_ptr<char[]> key(new char[index_meta_.col_tot_len]);
        memset(key.get(), 0, index_meta_.col_tot_len);
        
        bool key_built = false;
        int key_offset = 0;  // 索引键中的偏移，从0开始累加
        for (const auto& cond : join_conds_) {
            if (!cond.is_rhs_val) {
                // 找到与右表索引列匹配的连接条件
                std::string right_col_name;
                std::string left_col_tab;
                std::string left_col_name;
                
                if (cond.rhs_col.tab_name == right_tab_name_) {
                    right_col_name = cond.rhs_col.col_name;
                    left_col_tab = cond.lhs_col.tab_name;
                    left_col_name = cond.lhs_col.col_name;
                } else if (cond.lhs_col.tab_name == right_tab_name_) {
                    right_col_name = cond.lhs_col.col_name;
                    left_col_tab = cond.rhs_col.tab_name;
                    left_col_name = cond.rhs_col.col_name;
                } else {
                    continue;
                }
                
                // 检查是否是索引列，并使用正确的键偏移
                int cur_key_offset = 0;
                for (size_t i = 0; i < index_meta_.cols.size(); i++) {
                    if (index_meta_.cols[i].name == right_col_name) {
                        // 从左表记录中提取值
                        const auto& left_cols = left_->cols();
                        for (const auto& lcol : left_cols) {
                            if (lcol.name == left_col_name && 
                                (left_col_tab.empty() || lcol.tab_name == left_col_tab)) {
                                memcpy(key.get() + cur_key_offset, 
                                       left_rec_->data + lcol.offset, 
                                       index_meta_.cols[i].len);
                                key_built = true;
                                break;
                            }
                        }
                        break;
                    }
                    cur_key_offset += index_meta_.cols[i].len;
                }
            }
        }
        
        if (!key_built) {
            return;
        }
        
        // 使用索引查找匹配行
        Iid lower = right_ih_->lower_bound(key.get());
        Iid upper = right_ih_->upper_bound(key.get());
        
        auto scan = std::make_unique<IxScan>(right_ih_, lower, upper, sm_manager_->get_bpm());
        
        while (!scan->is_end()) {
            Rid rid = scan->rid();
            // MVCC: 获取可见版本而非直接读物理文件
            auto rec = get_mvcc_record(rid);
            if (rec) {
                // SSI: 记录右表点读
                ssi_track_right_read(rid);
                right_matches_.push_back({rid, std::move(rec)});
            }
            scan->next();
        }
    }
};
