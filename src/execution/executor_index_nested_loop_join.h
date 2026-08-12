/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2. */

#pragma once
// ============================================================================
// 文件头注释（2026 备赛注释工程：仅增加注释，未改动任何代码）
// ----------------------------------------------------------------------------
// 文件作用：索引嵌套循环连接（INLJ）。右表（内表）连接列有索引时，
//   对外表每行提取连接键值，通过索引 O(log N) 定位右表匹配行，
//   复杂度 O(|L|·log|R|)（优于 NLJ 的 O(|L|·|R|)）。
//
// 核心成员：
//   left_ / right_tab_name_ —— 外表执行器 / 内表表名
//   join_conds_ / right_conds_ —— 连接等值条件 / 右表下推条件
//   right_ih_ / index_meta_ / index_col_names_ —— 右表索引句柄/元数据/索引列
//   right_fh_ —— 右表数据文件句柄
//
// 执行流程（beginTuple）：左表取一行 → 从 join_conds_ 提取键值 →
//   right_ih_->get_value 索引定位 → 沿叶节点扫描收集匹配行 → 施加
//   right_conds_ 残余过滤 → 拼接输出（左列+右列，右列 offset 加左行长）。
// 涉及：第 1 章外连接（右表有索引时外连接也会被 check_index_join 劫持到本
//   执行器，需按第 1 章方案在 planner 拦截）、第 4 章 LIKE。
// ============================================================================
#include <limits>
#include <cstring>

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
    std::vector<Condition> join_conds_;         // 连接条件（列-列等值）
    std::vector<Condition> right_conds_;        // 右表下推条件（等值常量前缀 + 残余过滤）
    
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
    // 构造：绑定外表执行器/右表名/索引列/连接条件/右表下推条件；
    // 解析右表元数据、索引句柄，拼接输出列（右列 offset 前移左表元组长）
    IndexNestedLoopJoinExecutor(std::unique_ptr<AbstractExecutor> left,
                                SmManager *sm_manager,
                                std::string right_tab_name,
                                std::vector<std::string> index_col_names,
                                std::vector<Condition> join_conds,
                                std::vector<Condition> right_conds,
                                Context *context)
        : left_(std::move(left)),
          sm_manager_(sm_manager),
          right_tab_name_(std::move(right_tab_name)),
          join_conds_(std::move(join_conds)),
          right_conds_(std::move(right_conds)),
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

    // 开始迭代：左表取首行 → 索引查找右表匹配；左行无匹配则继续推进直到找到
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

    // 推进：先耗尽当前左行的右表匹配，再移动到下一左行查找新匹配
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

    // 返回当前匹配行（左列 + 右列拼接）
    std::unique_ptr<RmRecord> Next() override {
        if (is_end_) return nullptr;
        
        // 拼接左右记录
        auto join_rec = std::make_unique<RmRecord>(len_);
        memcpy(join_rec->data, left_rec_->data, left_->tupleLen());
        memcpy(join_rec->data + left_->tupleLen(), 
               right_matches_[right_match_idx_].second->data, right_len_);
        
        return join_rec;
    }
    
    // 迭代结束判断
    bool is_end() const override { return is_end_; }
    // 输出元组长度 = 左表 + 右表
    size_t tupleLen() const override { return len_; }
    // 输出列 = 左列 + 右列（右列已偏移）
    const std::vector<ColMeta> &cols() const override { return cols_; }
    // 当前行 RID（连接器返回抽象占位）
    Rid &rid() override { return _abstract_rid; }
    // 执行器类型名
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

    // 判断右表某列在索引键中的字节偏移；返回 -1 表示不是索引列。
    int index_key_offset(const std::string& col_name, int& out_len) const {
        int off = 0;
        for (size_t i = 0; i < index_meta_.cols.size(); ++i) {
            if (index_meta_.cols[i].name == col_name) {
                out_len = index_meta_.cols[i].len;
                return off;
            }
            off += index_meta_.cols[i].len;
        }
        return -1;
    }

    // 判断右表某列是否是索引【完整前缀】的一部分（即索引前 prefix_len 列之内）。
    bool col_in_prefix(const std::string& col_name, size_t prefix_len) const {
        for (size_t i = 0; i < prefix_len && i < index_meta_.cols.size(); ++i) {
            if (index_meta_.cols[i].name == col_name) return true;
        }
        return false;
    }

    // 判断右表某列是否被【连接键】填充（列-列等值连接的内表列）。
    // 关键修复：若一列既是右表常量等值过滤列（如 w_id=$3），又是连接键列
    // （如 c_w_id = w_id），则索引键会被连接键值覆盖，常量并未真正定位该列，
    // 因此绝不能在残余过滤中把它当作"已被前缀定位"而跳过——否则该常量过滤丢失，
    // 导致 JOIN 返回错误的多行（多仓库下每仓一行）。
    bool col_is_join_key(const std::string& col_name) const {
        for (const auto& cond : join_conds_) {
            if (cond.is_rhs_val) continue;
            if (cond.rhs_col.tab_name == right_tab_name_ && cond.rhs_col.col_name == col_name) return true;
            if (cond.lhs_col.tab_name == right_tab_name_ && cond.lhs_col.col_name == col_name) return true;
        }
        return false;
    }

    // 对一条右表候选记录施加残余过滤（非用于构造索引键的下推条件），
    // 保证切到 INLJ 后结果与原 NLJ + 右表 Scan 一致。
    bool right_residual_pass(const RmRecord* rec, size_t key_prefix_len) const {
        for (const auto& cond : right_conds_) {
            if (!cond.is_rhs_val) continue;                          // 列-列条件由连接键处理
            if (cond.lhs_col.tab_name != right_tab_name_) continue;
            // 已用于构造索引键前缀的等值列不必再查（索引已定位），其余都要过滤。
            // 但若该列同时是连接键列，其索引键值已被连接键覆盖，常量并未真正定位它，
            // 必须作为残余过滤重新施加（否则如 w_id=$3 这类过滤会丢失）。
            if (cond.op == OP_EQ && col_in_prefix(cond.lhs_col.col_name, key_prefix_len) &&
                !col_is_join_key(cond.lhs_col.col_name)) {
                continue;
            }
            // 定位右表列
            const ColMeta* rcol = nullptr;
            for (const auto& c : right_cols_) {
                if (c.name == cond.lhs_col.col_name) { rcol = &c; break; }
            }
            if (rcol == nullptr) continue;
            const char* lhs = rec->data + rcol->offset;
            const Value& rv = cond.rhs_val;
            int cmp = compare_cell(lhs, rcol->type, rcol->len, rv);
            bool ok = false;
            switch (cond.op) {
                case OP_EQ: ok = (cmp == 0); break;
                case OP_NE: ok = (cmp != 0); break;
                case OP_LT: ok = (cmp < 0); break;
                case OP_GT: ok = (cmp > 0); break;
                case OP_LE: ok = (cmp <= 0); break;
                case OP_GE: ok = (cmp >= 0); break;
                default: ok = true; break;
            }
            if (!ok) return false;
        }
        return true;
    }

    // 比较右表列值与常量。返回 <0 / 0 / >0。
    static int compare_cell(const char* lhs, ColType type, int len, const Value& rv) {
        if (type == TYPE_INT) {
            int a = *reinterpret_cast<const int*>(lhs);
            int b = (rv.type == TYPE_FLOAT) ? (int)rv.float_val : (int)rv.int_val;
            return (a < b) ? -1 : (a > b ? 1 : 0);
        } else if (type == TYPE_FLOAT) {
            float a = *reinterpret_cast<const float*>(lhs);
            float b = (rv.type == TYPE_INT) ? (float)rv.int_val : rv.float_val;
            return (a < b) ? -1 : (a > b ? 1 : 0);
        } else { // TYPE_STRING
            std::string a(lhs, strnlen(lhs, len));
            std::string b = rv.str_val;
            return a.compare(b);
        }
    }

    /**
     * 根据当前左表记录，通过索引查找右表中匹配的行。
     * 支持复合索引 "等值常量前缀 + 连接键" 构造完整键，并对匹配行施加残余过滤。
     */
    void find_right_matches() {
        right_matches_.clear();
        right_match_idx_ = 0;
        
        if (!left_rec_) return;
        
        std::unique_ptr<char[]> key(new char[index_meta_.col_tot_len]);
        memset(key.get(), 0, index_meta_.col_tot_len);

        // 记录索引每一列是否已被填充，用于确定可用作前缀的最长连续长度。
        std::vector<bool> filled(index_meta_.cols.size(), false);

        // 1) 用右表等值常量条件填充索引前缀列（如 s_w_id=$1）。
        for (const auto& cond : right_conds_) {
            if (!cond.is_rhs_val || cond.op != OP_EQ) continue;
            if (cond.lhs_col.tab_name != right_tab_name_) continue;
            int len = 0;
            int off = index_key_offset(cond.lhs_col.col_name, len);
            if (off < 0) continue;
            // 找到该列在索引中的序号
            size_t idx_pos = 0; int acc = 0;
            for (size_t i = 0; i < index_meta_.cols.size(); ++i) {
                if (acc == off) { idx_pos = i; break; }
                acc += index_meta_.cols[i].len;
            }
            const Value& v = cond.rhs_val;
            if (index_meta_.cols[idx_pos].type == TYPE_INT && v.type == TYPE_INT) {
                int iv = v.int_val; memcpy(key.get() + off, &iv, sizeof(int));
            } else if (index_meta_.cols[idx_pos].type == TYPE_FLOAT) {
                float fv = (v.type == TYPE_INT) ? (float)v.int_val : v.float_val;
                memcpy(key.get() + off, &fv, sizeof(float));
            } else if (index_meta_.cols[idx_pos].type == TYPE_STRING) {
                size_t n = std::min((size_t)len, v.str_val.size());
                memcpy(key.get() + off, v.str_val.data(), n);
            } else {
                continue;
            }
            filled[idx_pos] = true;
        }

        // 2) 用连接条件填充连接键列（如 s_i_id = ol_i_id）。
        for (const auto& cond : join_conds_) {
            if (cond.is_rhs_val) continue;
            std::string right_col_name, left_col_tab, left_col_name;
            if (cond.rhs_col.tab_name == right_tab_name_) {
                right_col_name = cond.rhs_col.col_name;
                left_col_tab = cond.lhs_col.tab_name; left_col_name = cond.lhs_col.col_name;
            } else if (cond.lhs_col.tab_name == right_tab_name_) {
                right_col_name = cond.lhs_col.col_name;
                left_col_tab = cond.rhs_col.tab_name; left_col_name = cond.rhs_col.col_name;
            } else {
                continue;
            }
            int len = 0;
            int off = index_key_offset(right_col_name, len);
            if (off < 0) continue;
            size_t idx_pos = 0; int acc = 0;
            for (size_t i = 0; i < index_meta_.cols.size(); ++i) {
                if (acc == off) { idx_pos = i; break; }
                acc += index_meta_.cols[i].len;
            }
            const auto& left_cols = left_->cols();
            for (const auto& lcol : left_cols) {
                if (lcol.name == left_col_name &&
                    (left_col_tab.empty() || lcol.tab_name == left_col_tab)) {
                    memcpy(key.get() + off, left_rec_->data + lcol.offset, len);
                    filled[idx_pos] = true;
                    break;
                }
            }
        }

        // 3) 计算可用作等值查找的最长连续前缀长度。
        size_t key_prefix_len = 0;
        for (size_t i = 0; i < filled.size(); ++i) {
            if (filled[i]) key_prefix_len++;
            else break;
        }
        if (key_prefix_len == 0) {
            // 无法构造任何键前缀：保守退化——不返回匹配（上层会跳过该左行）。
            // 正常情况下连接键至少填充索引首列，不会走到这里。
            return;
        }

        // 4) 索引范围扫描：
        //    - 前缀覆盖整个索引：lower=first>=key、upper=first>key，即完整键等值查找
        //      （含重复键，order_line 索引第 4 列 ol_number 使键唯一）。
        //    - 前缀未覆盖整个索引：不能用"完整键（尾列填 0）"构造 upper_bound——
        //      ix_compare 按全部索引列比较，尾列全 0 会退化成"尾列==0"的错误匹配，
        //      upper==lower 区间为空 → 0 行。正确做法：以"前缀 + 各尾列最小填充"为
        //      lower_bound 定位到该前缀区间首键，从下界顺序扫描，逐键比较前缀字节，
        //      一旦前缀不同立即停止（同前缀的键在复合键全序中天然连续）。
        int prefix_byte_len = 0;
        for (size_t i = 0; i < key_prefix_len; ++i) prefix_byte_len += index_meta_.cols[i].len;

        auto process_current = [&](const Rid &rid) {
            auto rec = get_mvcc_record(rid);
            if (rec) {
                // 施加残余过滤（非前缀等值列 + 范围/不等条件），保证结果正确。
                if (right_residual_pass(rec.get(), key_prefix_len)) {
                    ssi_track_right_read(rid);
                    right_matches_.push_back({rid, std::move(rec)});
                }
            }
        };

        if (key_prefix_len == index_meta_.cols.size()) {
            // 完整键等值查找
            Iid lower = right_ih_->lower_bound(key.get());
            Iid upper = right_ih_->upper_bound(key.get());
            auto scan = std::make_unique<IxScan>(right_ih_, lower, upper, sm_manager_->get_bpm());
            while (!scan->is_end()) {
                process_current(scan->rid());
                scan->next();
            }
            return;
        }

        // 前缀范围扫描：构造"前缀 + 尾列最小填充"的搜索键，保证下界落在该前缀首键上。
        std::unique_ptr<char[]> lo_key(new char[index_meta_.col_tot_len]);
        memcpy(lo_key.get(), key.get(), index_meta_.col_tot_len);
        size_t koff = (size_t)prefix_byte_len;
        for (size_t i = key_prefix_len; i < index_meta_.cols.size(); ++i) {
            if (index_meta_.cols[i].type == TYPE_INT) {
                int v = std::numeric_limits<int>::min();
                memcpy(lo_key.get() + koff, &v, sizeof(int));
            } else if (index_meta_.cols[i].type == TYPE_FLOAT) {
                float v = -std::numeric_limits<float>::max();
                memcpy(lo_key.get() + koff, &v, sizeof(float));
            } else {  // TYPE_STRING：全 0 字节即最小
                memset(lo_key.get() + koff, 0, index_meta_.cols[i].len);
            }
            koff += index_meta_.cols[i].len;
        }
        Iid lower = right_ih_->lower_bound(lo_key.get());

        auto scan = std::make_unique<IxScan>(right_ih_, lower, right_ih_->leaf_end(), sm_manager_->get_bpm());
        while (!scan->is_end()) {
            std::string cur_key;
            scan->current_key(&cur_key);
            // 当前键的前缀与目标前缀不一致 → 已越过该前缀区间，停止扫描。
            if (memcmp(cur_key.data(), key.get(), (size_t)prefix_byte_len) != 0) break;
            process_current(scan->rid());
            scan->next();
        }
    }
};
