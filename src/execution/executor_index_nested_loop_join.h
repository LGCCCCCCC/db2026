/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2. */

#pragma once
#include <algorithm>
#include <chrono>
#include <cstring>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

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

    // ---- 哈希连接快速路径（对齐 a2a07 的 run_hash_join：建小表哈希，大表探针）----
    bool hash_eligible_ = false;      // 静态资格：右表索引每列均可由「常量等值」或「连接键」填充
    bool use_hash_ = false;           // beginTuple 时按左右表可见行数（L vs R）决定
    std::vector<std::unique_ptr<RmRecord>> left_rows_;   // 物化的左表可见行
    size_t left_buf_idx_ = 0;         // 哈希模式下左表游标
    std::vector<std::unique_ptr<RmRecord>> right_rows_;  // 物化的右表可见行
    std::vector<Rid> right_rids_;     // 与 right_rows_ 对应的 rid（SSI 读跟踪用）
    // 哈希表：连接键 → right_rows_ 下标列表。键用紧凑形式：
    //   hash_key_u64_=true  → hash_u64_（全 4 字节列且 col_tot_len≤8，打包 uint64）
    //   hash_key_u64_=false → hash_（std::string 原始字节，兼容任意列型/长度）
    // uint64 路径省去每行 std::string 键构造 + 字符串哈希（构建/探针双侧）。
    bool hash_key_u64_ = false;
    std::unordered_map<std::string, std::vector<size_t>> hash_;
    std::unordered_map<uint64_t, std::vector<size_t>> hash_u64_;
    std::vector<char> probe_key_;     // 复用的探针键缓冲（col_tot_len），避免每左行 new char[]
    std::vector<bool> fill_mask_;     // 复用的索引列填充标记
    // 哈希模式下的右表匹配（存 right_rows_ 下标，避免每匹配一次 RmRecord 堆拷贝）；
    // INLJ 模式仍用 right_matches_（右表记录拷贝）。
    std::vector<size_t> hash_matches_;
    // 组件计时（RMDB_HASHJOIN_LOG=1 时经析构打印）：定位构建期 vs 探针期的成本构成
    long long build_left_ns_ = 0, build_right_ns_ = 0, probe_ns_ = 0;
    // 残余过滤的预计算列定位（避免每行对 right_cols_ 线性查找列元数据）
    struct ResidCheck { const Condition* cond; int offset; ColType type; int len; };
    std::vector<ResidCheck> resid_checks_;
    static constexpr size_t kMaxLeftRows = 256u * 1024u;         // 物化左表行数上限
    static constexpr size_t kMaxLeftBytes = 64u * 1024u * 1024u; // 物化左表字节上限
    static constexpr size_t kHashMaxRightFactor = 4;             // R ≤ 4·L 才哈希（R 过小时哈希更优）

   public:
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

        // 哈希连接静态资格：右表索引的每一列都必须由「右表常量等值」或「连接键」填充，
        // 这样探针键/哈希键才能覆盖完整索引键（等价于 INLJ 的完整键等值查找）。
        hash_eligible_ = true;
        for (const auto& icol : index_meta_.cols) {
            bool covered = false;
            for (const auto& cond : right_conds_) {
                if (cond.is_rhs_val && cond.op == OP_EQ &&
                    cond.lhs_col.tab_name == right_tab_name_ &&
                    cond.lhs_col.col_name == icol.name) {
                    covered = true;
                    break;
                }
            }
            if (!covered) {
                for (const auto& cond : join_conds_) {
                    if (cond.is_rhs_val) continue;
                    std::string right_col;
                    std::string left_tab, left_col;
                    if (cond.rhs_col.tab_name == right_tab_name_) {
                        right_col = cond.rhs_col.col_name;
                        left_tab = cond.lhs_col.tab_name;
                        left_col = cond.lhs_col.col_name;
                    } else if (cond.lhs_col.tab_name == right_tab_name_) {
                        right_col = cond.lhs_col.col_name;
                        left_tab = cond.rhs_col.tab_name;
                        left_col = cond.rhs_col.col_name;
                    } else {
                        continue;
                    }
                    if (right_col != icol.name) continue;
                    // 左表必须真实提供该连接键列
                    for (const auto& lcol : left_->cols()) {
                        if (lcol.name == left_col &&
                            (left_tab.empty() || lcol.tab_name == left_tab)) {
                            covered = true;
                            break;
                        }
                    }
                    if (covered) break;
                }
            }
            if (!covered) {
                hash_eligible_ = false;
                break;
            }
        }
        probe_key_.resize(index_meta_.col_tot_len);
        fill_mask_.assign(index_meta_.cols.size(), false);

        // 哈希键打包路径：全部索引列都是定长 4 字节（INT/FLOAT）且总长 ≤8 时，
        // 直接 memcpy 打包成 uint64 做键（省每行 std::string 构造 + 字符串哈希）。
        // 构建侧与探针侧用同一 pack_key()，字节序一致，与 std::string 路径语义等价。
        hash_key_u64_ = true;
        if (index_meta_.col_tot_len > 8) {
            hash_key_u64_ = false;
        } else {
            for (const auto& icol : index_meta_.cols) {
                if (icol.type == TYPE_STRING) {
                    hash_key_u64_ = false;
                    break;
                }
            }
        }
        
        // 构建合并后的列
        len_ = left_->tupleLen() + right_len_;
        cols_ = left_->cols();
        auto rc = right_cols_;
        for (auto &col : rc) {
            col.offset += left_->tupleLen();
        }
        cols_.insert(cols_.end(), rc.begin(), rc.end());

        // 残余过滤清单：预计算每个残余条件的右表列定位，避免逐行线性查找 right_cols_
        for (const auto& cond : right_conds_) {
            if (!cond.is_rhs_val) continue;
            if (cond.lhs_col.tab_name != right_tab_name_) continue;
            const ColMeta* rcol = nullptr;
            for (const auto& c : right_cols_) {
                if (c.name == cond.lhs_col.col_name) { rcol = &c; break; }
            }
            if (rcol == nullptr) continue;
            resid_checks_.push_back({&cond, rcol->offset, rcol->type, rcol->len});
        }
    }

    // 计时日志（RMDB_HASHJOIN_LOG=1 时）：打印构建期左物化 / 右扫描+哈希 / 探针期分解，
    // 用于定位哈希路径的开销构成（调优决策依据，不影响评测）。
    ~IndexNestedLoopJoinExecutor() override {
        if (use_hash_ && getenv("RMDB_HASHJOIN_LOG")) {
            std::cerr << "[HJ] build_left=" << build_left_ns_ / 1000000.0
                      << "ms build_right=" << build_right_ns_ / 1000000.0
                      << "ms probe=" << probe_ns_ / 1000000.0
                      << "ms L=" << left_rows_.size()
                      << " R=" << right_rows_.size() << std::endl;
        }
    }

    void beginTuple() override {
        is_end_ = false;
        right_matches_.clear();
        right_match_idx_ = 0;
        hash_matches_.clear();

        // 哈希连接快速路径：物化左表、扫描右表计数，按可见行数（L vs R）决策。
        // 仅当右表可见行数 ≤ 4·左行数时才建哈希；否则右表过大，回退 INLJ。
        // RMDB_NO_HASHJOIN=1 可关闭哈希路径（调优/对比 INLJ 用）。
        static const bool no_hash = []() {
            const char* e = std::getenv("RMDB_NO_HASHJOIN");
            return e != nullptr && std::strcmp(e, "1") == 0;
        }();
        if (hash_eligible_ && !no_hash) {
            use_hash_ = try_hash_build();
            if (use_hash_) {
                left_buf_idx_ = 0;
                while (left_buf_idx_ < left_rows_.size()) {
                    fill_hash_matches(left_buf_idx_);
                    if (!hash_matches_.empty()) return;
                    left_buf_idx_++;
                }
                is_end_ = true;
                return;
            }
        }

        // INLJ 路径（未启用哈希，或右表过大回退）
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
        if (right_match_idx_ < (use_hash_ ? hash_matches_.size() : right_matches_.size())) {
            return;  // 当前左行还有更多右表匹配
        }
        
        if (use_hash_) {
            // 哈希模式：推进到下一个左表行
            left_buf_idx_++;
            while (left_buf_idx_ < left_rows_.size()) {
                fill_hash_matches(left_buf_idx_);
                if (!hash_matches_.empty()) return;
                left_buf_idx_++;
            }
            is_end_ = true;
            return;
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
        
        const RmRecord* left_rec = current_left_rec();
        // 拼接左右记录
        auto join_rec = std::make_unique<RmRecord>(len_);
        memcpy(join_rec->data, left_rec->data, left_->tupleLen());
        if (use_hash_) {
            // 哈希模式：右表记录已在 right_rows_ 物化，直接引用，免每匹配一次堆拷贝
            const RmRecord* right_rec = right_rows_[hash_matches_[right_match_idx_]].get();
            memcpy(join_rec->data + left_->tupleLen(), right_rec->data, right_len_);
        } else {
            memcpy(join_rec->data + left_->tupleLen(),
                   right_matches_[right_match_idx_].second->data, right_len_);
        }
        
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
    // 保证切到 INLJ 后结果与原 NLJ + 右表 Scan 一致。列定位已预计算（resid_checks_）。
    bool right_residual_pass(const RmRecord* rec, size_t key_prefix_len) const {
        for (size_t ci = 0; ci < resid_checks_.size(); ++ci) {
            const auto& rc = resid_checks_[ci];
            const Condition& cond = *rc.cond;
            // 已用于构造索引键前缀的等值列不必再查（索引已定位），其余都要过滤。
            // 但若该列同时是连接键列，其索引键值已被连接键覆盖，常量并未真正定位它，
            // 必须作为残余过滤重新施加（否则如 w_id=$3 这类过滤会丢失）。
            if (cond.op == OP_EQ && col_in_prefix(cond.lhs_col.col_name, key_prefix_len) &&
                !col_is_join_key(cond.lhs_col.col_name)) {
                continue;
            }
            const char* lhs = rec->data + rc.offset;
            const Value& rv = cond.rhs_val;
            int cmp = compare_cell(lhs, rc.type, rc.len, rv);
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

    // 把索引键缓冲（col_tot_len 字节）打包为 uint64 哈希键。
    // 仅 hash_key_u64_ 时使用；构建侧（右行自身索引列字节）与探针侧（probe_key_）
    // 用同一字节序 memcpy，等字节 → 等键，与 std::string 路径语义完全一致。
    uint64_t pack_key(const char* key) const {
        uint64_t v = 0;
        memcpy(&v, key, index_meta_.col_tot_len);
        return v;
    }

    // 把右表记录中全部索引列按索引列序打包成 uint64（构建侧哈希键）。
    // 与探针侧 build_index_key 填入 probe_key_ 的字节布局一致（同 pack_key）。
    uint64_t pack_rec_index_key(const RmRecord* rec) const {
        char kb[8];
        size_t ko = 0;
        for (const auto& icol : index_meta_.cols) {
            memcpy(kb + ko, rec->data + icol.offset, icol.len);
            ko += icol.len;
        }
        return pack_key(kb);
    }

    // 用「右表等值常量 + 左行连接键」填充完整索引键缓冲（key）。
    // 返回连续填充的前缀长度（供 INLJ 的范围查找判定；哈希模式要求 == 全部列数）。
    size_t build_index_key(const RmRecord* left_rec, char* key) {
        memset(key, 0, index_meta_.col_tot_len);
        std::fill(fill_mask_.begin(), fill_mask_.end(), false);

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
                int iv = v.int_val; memcpy(key + off, &iv, sizeof(int));
            } else if (index_meta_.cols[idx_pos].type == TYPE_FLOAT) {
                float fv = (v.type == TYPE_INT) ? (float)v.int_val : v.float_val;
                memcpy(key + off, &fv, sizeof(float));
            } else if (index_meta_.cols[idx_pos].type == TYPE_STRING) {
                size_t n = std::min((size_t)len, v.str_val.size());
                memcpy(key + off, v.str_val.data(), n);
            } else {
                continue;
            }
            fill_mask_[idx_pos] = true;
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
                    memcpy(key + off, left_rec->data + lcol.offset, len);
                    fill_mask_[idx_pos] = true;
                    break;
                }
            }
        }

        // 3) 计算可用作等值查找的最长连续前缀长度。
        size_t key_prefix_len = 0;
        for (size_t i = 0; i < fill_mask_.size(); ++i) {
            if (fill_mask_[i]) key_prefix_len++;
            else break;
        }
        return key_prefix_len;
    }

    // 仅用右表等值常量填充索引键前缀列（不含连接键），返回连续常量前缀长度。
    // 用于把哈希构建期的右表扫描限定到常量前缀范围（如 s_w_id=$1 → 只扫该仓）。
    size_t fill_const_columns(char* key) {
        memset(key, 0, index_meta_.col_tot_len);
        std::fill(fill_mask_.begin(), fill_mask_.end(), false);
        for (const auto& cond : right_conds_) {
            if (!cond.is_rhs_val || cond.op != OP_EQ) continue;
            if (cond.lhs_col.tab_name != right_tab_name_) continue;
            int len = 0;
            int off = index_key_offset(cond.lhs_col.col_name, len);
            if (off < 0) continue;
            size_t idx_pos = 0; int acc = 0;
            for (size_t i = 0; i < index_meta_.cols.size(); ++i) {
                if (acc == off) { idx_pos = i; break; }
                acc += index_meta_.cols[i].len;
            }
            const Value& v = cond.rhs_val;
            if (index_meta_.cols[idx_pos].type == TYPE_INT && v.type == TYPE_INT) {
                int iv = v.int_val; memcpy(key + off, &iv, sizeof(int));
            } else if (index_meta_.cols[idx_pos].type == TYPE_FLOAT) {
                float fv = (v.type == TYPE_INT) ? (float)v.int_val : v.float_val;
                memcpy(key + off, &fv, sizeof(float));
            } else if (index_meta_.cols[idx_pos].type == TYPE_STRING) {
                size_t n = std::min((size_t)len, v.str_val.size());
                memcpy(key + off, v.str_val.data(), n);
            } else {
                continue;
            }
            fill_mask_[idx_pos] = true;
        }
        size_t prefix_len = 0;
        for (size_t i = 0; i < fill_mask_.size(); ++i) {
            if (fill_mask_[i]) prefix_len++;
            else break;
        }
        return prefix_len;
    }

    // 构造哈希构建期的右表扫描范围：常量前缀限定（前缀 + 尾列最小填充 → lower_bound），
    // 无常量前缀则全索引扫描；上界靠循环中的前缀字节比较停止。
    std::unique_ptr<IxScan> make_right_range_scan(size_t const_prefix, int const_prefix_bytes) {
        if (const_prefix == 0) {
            return std::make_unique<IxScan>(right_ih_, right_ih_->leaf_begin(),
                                            right_ih_->leaf_end(), sm_manager_->get_bpm());
        }
        std::unique_ptr<char[]> lo_key(new char[index_meta_.col_tot_len]);
        memcpy(lo_key.get(), probe_key_.data(), index_meta_.col_tot_len);
        size_t koff = (size_t)const_prefix_bytes;
        for (size_t i = const_prefix; i < index_meta_.cols.size(); ++i) {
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
        return std::make_unique<IxScan>(right_ih_, lower, right_ih_->leaf_end(), sm_manager_->get_bpm());
    }

    // 哈希连接快速路径：物化左表可见行，常量前缀限定范围内扫描右表并计数。
    // 决策：可见右行数 ≤ 4·左行数 → 建哈希（hash_），返回 true；
    // 否则右表过大（INLJ 的 O(L·log R) 更优）或左表过大（内存保护）→ 回退 INLJ，返回 false。
    bool try_hash_build() {
        auto t_left0 = std::chrono::steady_clock::now();
        // 1) 物化左表可见行（哈希模式下逐左行探针）。
        left_rows_.clear();
        left_->beginTuple();
        size_t bytes = 0;
        while (!left_->is_end()) {
            if (left_rows_.size() >= kMaxLeftRows || bytes >= kMaxLeftBytes) {
                left_rows_.clear();
                left_->beginTuple();   // 重置左表，供 INLJ 路径重新扫描
                return false;
            }
            bytes += left_->tupleLen();
            left_rows_.push_back(left_->Next());
            left_->nextTuple();
        }
        const size_t L = left_rows_.size();
        if (L == 0) {
            return true;  // 空输入：哈希模式直接输出空结果
        }
        build_left_ns_ += std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - t_left0).count();

        // 2) 常量前缀限定扫描范围（前缀键复用 probe_key_，与探针键首部一致）。
        size_t const_prefix = fill_const_columns(probe_key_.data());
        int const_prefix_bytes = 0;
        for (size_t i = 0; i < const_prefix; ++i) const_prefix_bytes += index_meta_.cols[i].len;

        // 3) 限定范围内扫描右表：收集「可见且过残余过滤」的行，至多 4·L+1 行。
        //    一旦可见行数超过 4·L（R 过大），INLJ 更优，立即回退（右表未物化，代价低）。
        auto t_right0 = std::chrono::steady_clock::now();
        right_rows_.clear();
        right_rids_.clear();
        hash_.clear();
        hash_u64_.clear();
        size_t count = 0;
        const size_t right_cap = kHashMaxRightFactor * L;
        auto scan = make_right_range_scan(const_prefix, const_prefix_bytes);
        while (!scan->is_end()) {
            if (const_prefix > 0) {
                // 逐键前缀字节比较（无 std::string 构造）：已越过常量前缀区间 → 停止
                const char* cur = scan->current_key_ptr();
                if (memcmp(cur, probe_key_.data(), (size_t)const_prefix_bytes) != 0) break;
            }
            const Rid rid = scan->rid();
            auto rec = get_mvcc_record(rid);
            if (rec && right_residual_pass(rec.get(), index_meta_.cols.size())) {
                if (count > right_cap) {
                    right_rows_.clear();
                    right_rids_.clear();
                    hash_.clear();
                    hash_u64_.clear();
                    left_->beginTuple();   // 重置左表，供 INLJ 路径重新扫描
                    return false;
                }
                if (hash_key_u64_) {
                    // 紧凑键：把右行自身索引列字节打包成 uint64 做哈希键（无 std::string）
                    hash_u64_[pack_rec_index_key(rec.get())].push_back(right_rows_.size());
                } else {
                    // 哈希键 = 右行自身索引列字节（全列等值；常量列也由右行自身携带）
                    std::string hk;
                    hk.reserve(index_meta_.col_tot_len);
                    for (const auto& icol : index_meta_.cols) {
                        hk.append(rec->data + icol.offset, icol.len);
                    }
                    hash_[std::move(hk)].push_back(right_rows_.size());
                }
                right_rows_.push_back(std::move(rec));
                right_rids_.push_back(rid);
                count++;
            }
            scan->next();
        }
        build_right_ns_ += std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - t_right0).count();
        if (getenv("RMDB_HASHJOIN_LOG")) {
            std::cerr << "[HJ] hash-mode L=" << L << " R=" << count
                      << " const_prefix=" << const_prefix
                      << " key_u64=" << (hash_key_u64_ ? 1 : 0) << std::endl;
        }
        return true;
    }

    // 哈希模式：为第 li 个左行生成右表匹配（hash_matches_ 存 right_rows_ 下标，免拷贝）。
    void fill_hash_matches(size_t li) {
        auto t0 = std::chrono::steady_clock::now();
        hash_matches_.clear();
        right_match_idx_ = 0;
        const RmRecord* left_rec = left_rows_[li].get();
        size_t filled = build_index_key(left_rec, probe_key_.data());
        if (filled != index_meta_.cols.size()) {
            return;  // 静态资格判定保证全填充；此处防御
        }
        if (hash_key_u64_) {
            auto it = hash_u64_.find(pack_key(probe_key_.data()));
            if (it == hash_u64_.end()) return;
            for (size_t idx : it->second) {
                ssi_track_right_read(right_rids_[idx]);
                hash_matches_.push_back(idx);
            }
        } else {
            std::string hk(probe_key_.data(), index_meta_.col_tot_len);
            auto it = hash_.find(hk);
            if (it == hash_.end()) return;
            for (size_t idx : it->second) {
                ssi_track_right_read(right_rids_[idx]);
                hash_matches_.push_back(idx);
            }
        }
        probe_ns_ += std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - t0).count();
    }

    // 当前左表记录：哈希模式取物化缓冲，INLJ 模式取 left_rec_。
    const RmRecord* current_left_rec() const {
        if (use_hash_) {
            return left_rows_[left_buf_idx_].get();
        }
        return left_rec_.get();
    }

    /**
     * 根据当前左表记录，通过索引查找右表中匹配的行。
     * 支持复合索引 "等值常量前缀 + 连接键" 构造完整键，并对匹配行施加残余过滤。
     */
    void find_right_matches() {
        right_matches_.clear();
        right_match_idx_ = 0;
        
        if (!left_rec_) return;
        
        // 复用探针键缓冲构造完整索引键（避免每左行 new char[] + vector<bool> 分配）。
        size_t key_prefix_len = build_index_key(left_rec_.get(), probe_key_.data());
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
            Iid lower = right_ih_->lower_bound(probe_key_.data());
            Iid upper = right_ih_->upper_bound(probe_key_.data());
            auto scan = std::make_unique<IxScan>(right_ih_, lower, upper, sm_manager_->get_bpm());
            while (!scan->is_end()) {
                process_current(scan->rid());
                scan->next();
            }
            return;
        }

        // 前缀范围扫描：构造"前缀 + 尾列最小填充"的搜索键，保证下界落在该前缀首键上。
        std::unique_ptr<char[]> lo_key(new char[index_meta_.col_tot_len]);
        memcpy(lo_key.get(), probe_key_.data(), index_meta_.col_tot_len);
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
            // 逐键前缀字节比较（无 std::string 构造）：已越过该前缀区间 → 停止扫描。
            if (memcmp(scan->current_key_ptr(), probe_key_.data(), (size_t)prefix_byte_len) != 0) break;
            process_current(scan->rid());
            scan->next();
        }
    }
};
