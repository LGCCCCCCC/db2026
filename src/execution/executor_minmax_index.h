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
#include <algorithm>
#include <chrono>
#include <iostream>

#include "execution_defs.h"
#include "execution_manager.h"
#include "executor_abstract.h"
#include "index/ix.h"
#include "system/sm.h"
#include "transaction/mvcc_manager.h"
#include "transaction/txn_defs.h"

// 条件左右操作数交换时对应的运算符（与 IndexScanExecutor 一致）
// 注意：变量名须区别于 executor_index_scan.h 的 swap_op（两文件同处一个 TU 时禁止重名）
static std::map<CompOp, CompOp> swap_op_minmax = {
    {OP_EQ, OP_EQ}, {OP_NE, OP_NE}, {OP_LT, OP_GT},
    {OP_GT, OP_LT}, {OP_LE, OP_GE}, {OP_GE, OP_LE},
};

/**
 * MIN/MAX 索引直算执行器。
 *
 * 触发条件（由 planner 保证）：单表、单聚合 MIN/MAX、无 group/having/order、
 * 聚合列是索引列、其前方所有索引列都有等值条件、隔离级别为 SNAPSHOT_ISOLATION。
 *
 * 思路（参考实现 rmdb-guan-final_2 的 MinMaxIndexAggregateExecutor）：
 *   MIN：从 (前缀等值列, 聚合列取最小) 的下界键开始正向扫，第一个"快照可见且满足谓词"
 *        的行就是 MIN（索引键升序 → O(logN) + 常量次堆访问）。
 *   MAX：扫完整个前缀范围，取最后一个可见且满足谓词的行（O(前缀范围)）。
 *   随后与 MVCC 补充记录（并发 DELETE 从索引摘除 / 并发 UPDATE 改键的旧版本，快照仍可见）
 *   取极值，保证与全索引扫描 + 聚合的语义完全一致。
 *
 * 空集语义：整个前缀范围内无任何可见行 → 输出一行 SQL NULL（null_flags()[0]=true）。
 * 绝不能伪造 0：Delivery 的"空未配送队列"必须靠 NULL 区分，0 会被误判成待配送订单。
 */
class MinMaxIndexAggExecutor : public AbstractExecutor {
   private:
    SmManager *sm_manager_;
    std::string tab_name_;
    std::vector<Condition> conds_;
    std::vector<std::string> index_col_names_;
    TabMeta &tab_;
    RmFileHandle *fh_;
    std::vector<ColMeta> tab_cols_;   // 表的全量列（记录访问用）
    IndexMeta &index_meta_;
    IxIndexHandle *ih_;

    TabCol agg_col_;                  // 聚合列（TabCol，含表名/列名）
    AggType agg_type_;                // AGG_MIN / AGG_MAX
    size_t agg_offset_ = 0;           // 聚合列在表记录中的偏移
    std::vector<ColMeta> cols_;       // 输出列（仅聚合列一个）
    size_t len_ = 0;                  // 输出记录长度

    // 结果状态
    bool emitted_{false};             // 单行输出：已发出
    bool found_{false};               // 是否找到极值（false → 输出 SQL NULL）
    std::unique_ptr<RmRecord> result_;  // 结果记录（定长）
    std::vector<bool> null_flags_{1, false};

    // MVCC 补充记录：物理/索引上不存在但对快照仍可见的行（与 IndexScanExecutor 同语义）
    std::vector<std::pair<Rid, RmRecord>> extra_recs_;

    constexpr static int int_min_ = INT32_MIN;
    constexpr static int int_max_ = INT32_MAX;
    constexpr static float float_min_ = -FLT_MAX;
    constexpr static float float_max_ = FLT_MAX;

    void set_remaining_all_max(int last_idx, char*& key) {
        // 注意：index_meta_.cols[i].offset 是【表记录布局】偏移，不是索引键布局偏移。
        // 索引键按索引列序在 key 头部顺序排布（0,len0,len0+len1,...），此处必须用
        // 累计键偏移写入，否则会用表偏移把已填充的前缀列（如 no_w_id）覆盖成极值，
        // 导致 lower/upper_bound 退化为全树范围（MIN 扫描整树 → 评测超时）。
        int key_off = 0;
        for (size_t i = 0; i < index_meta_.cols.size(); ++i) {
            auto& col = index_meta_.cols[i];
            if ((int)i >= last_idx) {
                if (col.type == TYPE_INT) {
                    memcpy(key + key_off, &int_max_, sizeof(int));
                } else if (col.type == TYPE_FLOAT) {
                    memcpy(key + key_off, &float_max_, sizeof(float));
                } else if (col.type == TYPE_STRING) {
                    memset(key + key_off, 0xff, col.len);
                } else {
                    throw InternalError("Unexpected data type！");
                }
            }
            key_off += col.len;
        }
    }

    void set_remaining_all_min(int last_idx, char*& key) {
        int key_off = 0;
        for (size_t i = 0; i < index_meta_.cols.size(); ++i) {
            auto& col = index_meta_.cols[i];
            if ((int)i >= last_idx) {
                if (col.type == TYPE_INT) {
                    memcpy(key + key_off, &int_min_, sizeof(int));
                } else if (col.type == TYPE_FLOAT) {
                    memcpy(key + key_off, &float_min_, sizeof(float));
                } else if (col.type == TYPE_STRING) {
                    memset(key + key_off, 0, col.len);
                } else {
                    throw InternalError("Unexpected data type！");
                }
            }
            key_off += col.len;
        }
    }

    // 判断记录是否满足全部条件（与 IndexScanExecutor::cmp_conds 相同）
    bool cmp_cond(const RmRecord* rec, const Condition& cond) {
        auto lhs_col = get_col(tab_cols_, cond.lhs_col);
        const char* lhs_data = rec->data + lhs_col->offset;
        char* rhs_data;
        ColType rhs_type;
        if (cond.is_rhs_val) {
            rhs_type = cond.rhs_val.type;
            rhs_data = cond.rhs_val.raw->data;
        } else {
            assert(0);
        }
        int cmp;
        if (lhs_col->type != rhs_type) {
            if ((lhs_col->type == TYPE_INT || lhs_col->type == TYPE_FLOAT) &&
                (rhs_type == TYPE_INT || rhs_type == TYPE_FLOAT)) {
                float lv = (lhs_col->type == TYPE_INT)
                               ? static_cast<float>(*reinterpret_cast<const int*>(lhs_data))
                               : *reinterpret_cast<const float*>(lhs_data);
                float rv = (rhs_type == TYPE_INT)
                               ? static_cast<float>(*reinterpret_cast<const int*>(rhs_data))
                               : *reinterpret_cast<const float*>(rhs_data);
                cmp = (lv < rv) ? -1 : ((lv > rv) ? 1 : 0);
            } else {
                throw IncompatibleTypeError(coltype2str(lhs_col->type), coltype2str(rhs_type));
            }
        } else {
            cmp = ix_compare(lhs_data, rhs_data, lhs_col->type, lhs_col->len);
        }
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

    bool cmp_conds(const RmRecord* rec, const std::vector<Condition>& conds) {
        for (const auto& cond : conds) {
            if (!cmp_cond(rec, cond)) return false;
        }
        return true;
    }

    // 比较两条记录的索引键（按索引列顺序升序）
    int cmp_index_key(const char* a, const char* b) {
        for (const auto& icol : index_meta_.cols) {
            const ColMeta* tc = nullptr;
            for (const auto& c : tab_cols_) { if (c.name == icol.name) { tc = &c; break; } }
            if (tc == nullptr) continue;
            int cmp = ix_compare(a + tc->offset, b + tc->offset, tc->type, tc->len);
            if (cmp != 0) return cmp;
        }
        return 0;
    }

    // 获取 rid 的快照可见版本（nullptr = 不可见），与 IndexScanExecutor::get_mvcc_record 相同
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

    // 构建补充记录集合（与 IndexScanExecutor::build_extra_records 相同），按索引键升序
    void build_extra_records() {
        extra_recs_.clear();
        if (context_ == nullptr || context_->mvcc_mgr_ == nullptr || context_->txn_ == nullptr) return;
        if (!is_mvcc_level(context_->txn_->get_isolation_level())) return;

        auto &cols_ref = tab_cols_;
        auto &conds_ref = conds_;
        std::function<bool(const char*)> rec_matcher =
            [&cols_ref, &conds_ref](const char* data) {
                return eval_conds_on_record(data, cols_ref, conds_ref);
            };

        auto absent_recs = context_->mvcc_mgr_->get_visible_absent_records(
            tab_name_,
            context_->txn_->get_transaction_id(),
            context_->txn_->get_start_ts(),
            context_->txn_->get_active_at_begin(),
            [this](const Rid& r) { return fh_->is_record(r); },
            rec_matcher);
        for (auto& pr : absent_recs) {
            if (conds_.empty() || cmp_conds(&pr.second, conds_)) {
                extra_recs_.push_back(std::move(pr));
            }
        }

        auto updated_recs = context_->mvcc_mgr_->get_visible_updated_records(
            tab_name_,
            context_->txn_->get_transaction_id(),
            context_->txn_->get_start_ts(),
            context_->txn_->get_active_at_begin(),
            [this](const Rid& r) { return fh_->is_record(r); },
            [this](const Rid& r) -> std::unique_ptr<RmRecord> {
                try { return fh_->get_record(r, nullptr); } catch (...) { return nullptr; }
            },
            rec_matcher);
        for (auto& pr : updated_recs) {
            if (conds_.empty() || cmp_conds(&pr.second, conds_)) {
                extra_recs_.push_back(std::move(pr));
            }
        }

        std::sort(extra_recs_.begin(), extra_recs_.end(),
                  [this](const std::pair<Rid, RmRecord>& x, const std::pair<Rid, RmRecord>& y) {
                      return cmp_index_key(x.second.data, y.second.data) < 0;
                  });
    }

    // 比较聚合列值：a < b（按聚合列类型）
    bool agg_less(const char* a, const char* b) {
        const char* x = a + agg_offset_;
        const char* y = b + agg_offset_;
        if (cols_[0].type == TYPE_INT) return *reinterpret_cast<const int*>(x) < *reinterpret_cast<const int*>(y);
        if (cols_[0].type == TYPE_FLOAT) return *reinterpret_cast<const float*>(x) < *reinterpret_cast<const float*>(y);
        return ix_compare(x, y, cols_[0].type, cols_[0].len) < 0;
    }

    bool agg_greater(const char* a, const char* b) {
        const char* x = a + agg_offset_;
        const char* y = b + agg_offset_;
        if (cols_[0].type == TYPE_INT) return *reinterpret_cast<const int*>(x) > *reinterpret_cast<const int*>(y);
        if (cols_[0].type == TYPE_FLOAT) return *reinterpret_cast<const float*>(x) > *reinterpret_cast<const float*>(y);
        return ix_compare(x, y, cols_[0].type, cols_[0].len) > 0;
    }

   public:
    MinMaxIndexAggExecutor(SmManager *sm_manager, std::string tab_name,
                           std::vector<Condition> conds,
                           std::vector<std::string> index_col_names,
                           TabCol agg_col, AggType agg_type,
                           std::vector<std::string> col_aliases, Context *context)
        : sm_manager_(sm_manager),
          tab_name_(std::move(tab_name)),
          conds_(std::move(conds)),
          index_col_names_(std::move(index_col_names)),
          tab_(sm_manager_->db_.get_table(tab_name_)),
          index_meta_(*tab_.get_index_meta(index_col_names_)),
          agg_col_(agg_col),
          agg_type_(agg_type) {
        context_ = context;
        fh_ = sm_manager_->fhs_.at(tab_name_).get();
        tab_cols_ = tab_.cols;

        // 交换条件的左右操作数，确保 lhs 在当前表上（与 IndexScanExecutor 相同）
        for (auto &cond : conds_) {
            if (cond.lhs_col.tab_name != tab_name_) {
                assert(!cond.is_rhs_val && cond.rhs_col.tab_name == tab_name_);
                std::swap(cond.lhs_col, cond.rhs_col);
                cond.op = swap_op_minmax.at(cond.op);
            }
        }

        const auto index_name = sm_manager_->get_ix_manager()->get_index_name(tab_name_, index_col_names_);
        ih_ = sm_manager_->ihs_[index_name].get();

        // 解析聚合列元数据（offset/type/len）
        const ColMeta* agg_meta = nullptr;
        for (const auto& c : tab_cols_) {
            if (c.name == agg_col_.col_name &&
                (agg_col_.tab_name.empty() || c.tab_name == agg_col_.tab_name)) {
                agg_meta = &c;
                break;
            }
        }
        if (agg_meta == nullptr) {
            throw ColumnNotFoundError(agg_col_.tab_name + '.' + agg_col_.col_name);
        }
        agg_offset_ = agg_meta->offset;

        // 输出列：单个聚合列，offset 归零（与 AggregateExecutor 的输出形状一致）
        ColMeta out;
        out.tab_name = agg_meta->tab_name;
        out.name = agg_meta->name;
        out.offset = 0;
        out.type = agg_meta->type;
        out.len = agg_meta->len;
        cols_.push_back(out);
        len_ = agg_meta->len;
    }

    void beginTuple() override {
        emitted_ = false;
        found_ = false;
        null_flags_[0] = false;
        result_ = nullptr;

        // 诊断：分解 MIN 执行时间（build_extra_records / 索引扫描 / MVCC 可见性检查）。
        static const bool trace = [] {
            const char *e = getenv("RMDB_TRACE_MIN");
            return e != nullptr && *e != '\0';
        }();
        auto t_begin_all = std::chrono::steady_clock::now();
        int n_extra = 0, n_scan = 0, n_invisible = 0, first_oid = -999;
        bool first_seen = false;

        build_extra_records();
        auto t_after_extra = std::chrono::steady_clock::now();
        n_extra = static_cast<int>(extra_recs_.size());

        // ---- 构造扫描下界/上界键（前缀等值列 + 剩余列极值），与 IndexScanExecutor 相同 ----
        char* lower_key = new char[index_meta_.col_tot_len];
        char* upper_key = new char[index_meta_.col_tot_len];
        memset(lower_key, 0, index_meta_.col_tot_len);
        memset(upper_key, 0, index_meta_.col_tot_len);

        CompOp lower_op = OP_GE;
        CompOp upper_op = OP_LE;
        bool has_lower = false;
        bool has_upper = false;
        int lower_key_len = 0;
        int upper_key_len = 0;
        bool lower_stopped = false;
        bool upper_stopped = false;

        for (size_t i = 0; i < index_meta_.col_num; ++i) {
            const auto& index_col = index_meta_.cols[i];
            const Condition* eq_cond = nullptr;
            const Condition* gt_cond = nullptr;
            const Condition* lt_cond = nullptr;
            for (const auto& cond : conds_) {
                if (cond.lhs_col.col_name != index_col.name || !cond.is_rhs_val) continue;
                if (cond.op == OP_EQ) eq_cond = &cond;
                else if (cond.op == OP_GT || cond.op == OP_GE) gt_cond = &cond;
                else if (cond.op == OP_LT || cond.op == OP_LE) lt_cond = &cond;
            }
            if (!lower_stopped) {
                if (eq_cond) {
                    memcpy(lower_key + lower_key_len, eq_cond->rhs_val.raw->data, index_col.len);
                    lower_key_len += index_col.len;
                } else if (gt_cond) {
                    memcpy(lower_key + lower_key_len, gt_cond->rhs_val.raw->data, index_col.len);
                    lower_key_len += index_col.len;
                    lower_op = gt_cond->op;
                    has_lower = true;
                    lower_stopped = true;
                } else {
                    lower_stopped = true;
                }
            }
            if (!upper_stopped) {
                if (eq_cond) {
                    memcpy(upper_key + upper_key_len, eq_cond->rhs_val.raw->data, index_col.len);
                    upper_key_len += index_col.len;
                } else if (lt_cond) {
                    memcpy(upper_key + upper_key_len, lt_cond->rhs_val.raw->data, index_col.len);
                    upper_key_len += index_col.len;
                    upper_op = lt_cond->op;
                    has_upper = true;
                    upper_stopped = true;
                } else {
                    upper_stopped = true;
                }
            }
            if (lower_stopped && upper_stopped) break;
        }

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

        Iid lower, upper;
        if (lower_key_len == 0 && !has_lower) {
            lower = ih_->leaf_begin();
        } else if (has_lower) {
            set_remaining_all_max(lower_matched, lower_key);
            if (lower_op == OP_GT) {
                lower = ih_->upper_bound(lower_key);
            } else {
                set_remaining_all_min(lower_matched, lower_key);
                lower = ih_->lower_bound(lower_key);
            }
        } else {
            set_remaining_all_min(lower_matched, lower_key);
            lower = ih_->lower_bound(lower_key);
        }

        if (upper_key_len == 0 && !has_upper) {
            upper = ih_->leaf_end();
        } else if (has_upper) {
            if (upper_op == OP_LT) {
                set_remaining_all_min(upper_matched, upper_key);
                upper = ih_->lower_bound(upper_key);
            } else {
                set_remaining_all_max(upper_matched, upper_key);
                upper = ih_->upper_bound(upper_key);
            }
        } else {
            set_remaining_all_max(upper_matched, upper_key);
            upper = ih_->upper_bound(upper_key);
        }

        delete[] lower_key;
        delete[] upper_key;

        // ---- 正向扫描索引流 ----
        // MIN：第一个可见且满足谓词的行即答案（索引键升序）。
        // MAX：范围内最后一个可见且满足谓词的行。
        std::unique_ptr<RmRecord> scan_best;
        IxScan scan(ih_, lower, upper, sm_manager_->get_bpm());
        while (!scan.is_end()) {
            Rid r = scan.rid();
            scan.next();
            ++n_scan;
            if (r.page_no < 1) continue;
            auto rec = get_mvcc_record(r);
            if (!first_seen) {
                first_seen = true;
                if (rec != nullptr && cols_[0].type == TYPE_INT) {
                    first_oid = *reinterpret_cast<const int*>(rec->data + agg_offset_);
                }
            }
            if (rec == nullptr) {
                ++n_invisible;
                continue;
            }
            if (!conds_.empty() && !cmp_conds(rec.get(), conds_)) continue;
            if (agg_type_ == AGG_MIN) {
                scan_best = std::move(rec);
                break;  // 第一个可见满足谓词的行即 MIN
            }
            scan_best = std::move(rec);  // MAX：保留最后一个
        }
        auto t_after_scan = std::chrono::steady_clock::now();

        // ---- 与补充记录取极值 ----
        std::unique_ptr<RmRecord> best = std::move(scan_best);
        for (auto& pr : extra_recs_) {
            if (best == nullptr) {
                best = std::make_unique<RmRecord>(pr.second);
                continue;
            }
            if (agg_type_ == AGG_MIN) {
                if (agg_less(pr.second.data, best->data)) {
                    best = std::make_unique<RmRecord>(pr.second);
                }
            } else {
                if (agg_greater(pr.second.data, best->data)) {
                    best = std::make_unique<RmRecord>(pr.second);
                }
            }
        }

        // ---- 产出 ----
        result_ = std::make_unique<RmRecord>(static_cast<int>(len_));
        if (best != nullptr) {
            found_ = true;
            memcpy(result_->data, best->data + agg_offset_, len_);
        } else {
            // 空集：SQL NULL（字节填 0 占位，NULL 由 null_flags_ 表达）
            found_ = false;
            null_flags_[0] = true;
            memset(result_->data, 0, len_);
        }

        if (trace) {
            auto t_end = std::chrono::steady_clock::now();
            auto extra_us = std::chrono::duration_cast<std::chrono::microseconds>(t_after_extra - t_begin_all).count();
            auto scan_us = std::chrono::duration_cast<std::chrono::microseconds>(t_after_scan - t_after_extra).count();
            auto mvcc_us = std::chrono::duration_cast<std::chrono::microseconds>(t_end - t_after_scan).count();
            if (extra_us + scan_us + mvcc_us >= 50000) {
                int res_oid = -999;
                if (result_ != nullptr && found_ && cols_[0].type == TYPE_INT) {
                    res_oid = *reinterpret_cast<const int*>(result_->data);
                }
                // 条件与键构造状态（一次性打印列名，每次打印条件）
                static bool printed_cols = false;
                if (!printed_cols) {
                    printed_cols = true;
                    std::cerr << "[TRACE][MIN][COLS] index_cols=";
                    for (auto& ic : index_meta_.cols) std::cerr << ic.name << ",";
                    std::cerr << " agg=" << agg_col_.col_name << std::endl;
                }
                std::cerr << "[TRACE][MIN][CONDS] n=" << conds_.size() << " |";
                for (auto& c : conds_) {
                    std::cerr << " " << c.lhs_col.tab_name << "." << c.lhs_col.col_name
                              << " op=" << c.op << " rhs=" << c.is_rhs_val;
                }
                std::cerr << " | lklen=" << lower_key_len << " hl=" << has_lower
                          << " uklen=" << upper_key_len << " hu=" << has_upper
                          << " range=(" << lower.page_no << "," << lower.slot_no
                          << ")->(" << upper.page_no << "," << upper.slot_no << ")"
                          << std::endl;
                std::cerr << "[TRACE][MIN] extra_recs=" << n_extra
                          << " scan_iters=" << n_scan
                          << " invisible=" << n_invisible
                          << " res_oid=" << res_oid
                          << " first_oid=" << first_oid
                          << " range=(" << lower.page_no << "," << lower.slot_no
                          << ")->(" << upper.page_no << "," << upper.slot_no << ")"
                          << " extra_us=" << extra_us
                          << " scan_us=" << scan_us
                          << " mvcc_us=" << mvcc_us
                          << " total_us=" << (extra_us + scan_us + mvcc_us) << std::endl;
            }
        }
    }

    void nextTuple() override { emitted_ = true; }

    std::unique_ptr<RmRecord> Next() override {
        if (emitted_) return nullptr;
        return std::make_unique<RmRecord>(*result_);
    }

    Rid &rid() override { return _abstract_rid; }

    bool is_end() const override { return emitted_; }

    const std::vector<ColMeta> &cols() const override { return cols_; }

    size_t tupleLen() const override { return len_; }

    const std::vector<bool> *null_flags() const override { return &null_flags_; }

    std::string getType() override { return "MinMaxIndexAggExecutor"; }
};
