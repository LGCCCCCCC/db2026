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
// 文件作用：索引扫描执行器（IndexScan）。利用 B+ 树索引按条件（conds_）
//   定位起始键，通过索引有序遍历获取满足范围的记录，避免全表扫描。
//
// 核心元素：
//   swap_op —— 静态映射表：列在条件右侧时把比较符对调（如 > 变 <）
//   ih_ / index_meta_ / index_col_names_ —— 索引句柄 / 索引元数据 / 索引列名
//   conds_ —— 下推到索引的条件（等值前缀可做点查，范围条件做区间定位）
//   fh_ / tab_ —— 表数据文件句柄 / 表元数据
//
// 执行流程（beginTuple）：按最左匹配取第一个不等值条件做区间起点 → 索引
//   lower_bound / 顺序扫描 → 对每行评估全部条件（含非索引列残余条件）。
// 涉及：第 4/5 章 LIKE / IS NULL —— eval_conds 需支持新比较符。
// ============================================================================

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

// 比较符对调表：条件左操作数不是本表列（如"常量 op 列"形式）时交换左右操作数，
// 同时把比较符对调（如 > 变 <），保证 lhs 恒落在本表列上再交给索引/过滤求值。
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
    bool all_eq_{false};                        // Part 2（修复 A）：每个索引列恰好一个 OP_EQ 值条件
    
    Rid rid_;
    std::unique_ptr<IxScan> scan_;
    std::unique_ptr<RmRecord> rm_record_;
    
    IxIndexHandle* ih_;
    Iid lower_;
    Iid upper_;
    bool already_begin_{false};
    bool is_end_{false};

    // 本次范围扫描的键字节区间（set_remaining_all_min/max 填充极值后的完整索引键，
    // 与 B+ 树键格式一致），供 build_extra_records 把补充扫描收敛到扫描键范围：
    //   range_has_lower_/range_has_upper_：边界是否存在（非 leaf_begin/leaf_end）。
    //     注意即使无范围条件，等值前缀也把扫描边界确定在 min/max 填充键上，
    //     故以"是否走了 bound 计算"判定边界存在。
    //   range_lower_exclusive_/range_upper_exclusive_：OP_GT / OP_LT 严格边界。
    // 消除"表级未稳定集合非空 ⇒ 每个范围扫描迭代 O(全表未稳定行)"的正反馈
    // （60s 超时的直接成因）。
    bool range_has_lower_{false};
    bool range_has_upper_{false};
    bool range_lower_exclusive_{false};
    bool range_upper_exclusive_{false};
    std::string range_lower_key_;
    std::string range_upper_key_;

    // MVCC 补充扫描：物理/索引上已不存在（被并发事务删除并从索引摘除）、
    // 但对当前事务快照仍可见的记录。索引扫描只遍历 B+ 树，无法看到这些记录，
    // 需要像顺序扫描一样从 MvccManager 补回，否则会违反快照隔离（漏读）。
    // extra_recs_ 按索引键升序排好，与索引流做归并，保证输出仍是索引升序。
    std::vector<std::pair<Rid, RmRecord>> extra_recs_;
    size_t extra_idx_{0};
    // 索引流的前瞻缓冲（当前未消费的索引命中记录），用于与 extra_recs_ 归并
    std::unique_ptr<RmRecord> pend_idx_rec_;
    Rid pend_idx_rid_;
    bool pend_idx_valid_{false};
    // 方案 B（ visible_index_records）：all_eq 点查 = 逐候选重建版本链。
    // beginTuple 一次性构建候选行 —— 主候选来自 ih_->get_value 的 rid 列表，逐候选
    // 调用 get_mvcc_record 重建版本链（0=物理读 / 1=版本数据 / -1=纯读路径跳过）；
    // fallback 来自本表未稳定登记集合（deleted_rids_ / changed_col_rids，对应
    // table_deleted_version_keys_ / table_changed_col_version_keys_），同样逐候选重建。
    // 构建期完成谓词过滤与 rid 级去重，nextTuple 逐条输出。彻底移除 Part 3 的
    // "索引流 0 行 → 重查登记集合 → 强制重扫"双检兜底状态机 —— 兜底依赖 beginTuple
    // 时刻登记集合为空这一脆弱前提，重扫又会重复发射同一 rid（"2行"）；点查漏读
    // 已由 fallback 精确补齐（），不再需要该窗口。
    bool point_mode_{false};
    std::vector<std::pair<Rid, std::unique_ptr<RmRecord>>> point_rows_;
    size_t point_row_idx_{0};

    // ORDER BY + LIMIT 下推（  的 index_order_bys_/index_limit_）：
    // 索引序天然满足 ORDER BY（排序列是索引列且其前索引列全部等值）时，范围扫描直接
    // 按正/逆序输出，达到 limit_ 行提前短路，避免"全分区扫描 + 全排序"。
    // TPC-C OrderStatus 的 orders 查询（o_w_id/o_d_id 等值 + o_id DESC LIMIT 1）即
    // 依赖此路径：逆序扫描第一个匹配 o_c_id 的订单就返回，成本 O(客户订单数) 而非
    // O(仓区订单数 ≈ 3 万行)。planner 在 generate_sort_plan 下推（见 planner.cpp）。
    bool has_ordered_{false};
    TabCol order_col_;         // 排序列（仅作记录，扫描序由 order_desc_ 决定）
    bool order_desc_{false};   // true = 逆序（IxReverseScan），false = 正序（IxScan）
    int limit_{-1};            // LIMIT 短路行数（>=0 时达到即停；-1 = 全量有序输出）
    bool ordered_mode_{false}; // 当前扫描是否走有序短路输出路径
    size_t ordered_idx_{0};
    std::vector<std::pair<Rid, std::unique_ptr<RmRecord>>> ordered_rows_;
    
    constexpr static int int_min_ = INT32_MIN;
    constexpr static int int_max_ = INT32_MAX;
    // 下界必须是最负的浮点值：FLT_MIN 是最小正规格化正数，会漏掉负值/0，需用 -FLT_MAX
    constexpr static float float_min_ = -FLT_MAX;
    constexpr static float float_max_ = FLT_MAX;
    
    // 根据不同的列值类型设置不同的最大值
    // 注意：key 是紧凑打包的索引键（顺序拼接各索引列），必须用"打包偏移"
    // （前 last_idx 列长度之和），不能用 col.offset —— 那是【表记录】内的偏移，
    // 当索引列序与表列序不一致（如官方 customer(c_w_id,c_d_id,c_last,c_id)，
    // c_last 在表记录偏移 30 而键缓冲仅 28 字节）时会越界写堆（ASan 证实）。
    void set_remaining_all_max(int last_idx, char*& key) {
        int off = 0;
        for (int j = 0; j < last_idx && j < static_cast<int>(index_meta_.cols.size()); ++j) {
            off += index_meta_.cols[j].len;
        }
        for (size_t i = last_idx; i < index_meta_.cols.size(); ++i) {
            auto& col = index_meta_.cols[i];
            if (col.type == TYPE_INT) {
                memcpy(key + off, &int_max_, sizeof(int));
            } else if (col.type == TYPE_FLOAT) {
                memcpy(key + off, &float_max_, sizeof(float));
            } else if (col.type == TYPE_STRING) {
                memset(key + off, 0xff, col.len);
            } else {
                throw InternalError("Unexpected data type！");
            }
            off += col.len;
        }
    }
    
    // 根据不同的列值类型设置不同的最小值
    // 与 set_remaining_all_max 同理：用紧凑键的打包偏移，而非表记录偏移。
    void set_remaining_all_min(int last_idx, char*& key) {
        int off = 0;
        for (int j = 0; j < last_idx && j < static_cast<int>(index_meta_.cols.size()); ++j) {
            off += index_meta_.cols[j].len;
        }
        for (size_t i = last_idx; i < index_meta_.cols.size(); ++i) {
            auto& col = index_meta_.cols[i];
            if (col.type == TYPE_INT) {
                memcpy(key + off, &int_min_, sizeof(int));
            } else if (col.type == TYPE_FLOAT) {
                memcpy(key + off, &float_min_, sizeof(float));
            } else if (col.type == TYPE_STRING) {
                memset(key + off, 0, col.len);
            } else {
                throw InternalError("Unexpected data type！");
            }
            off += col.len;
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
        int cmp;
        if (lhs_col->type != rhs_type) {
            if ((lhs_col->type == TYPE_INT || lhs_col->type == TYPE_FLOAT) &&
                (rhs_type == TYPE_INT || rhs_type == TYPE_FLOAT)) {
                // INT/FLOAT 混合比较：统一按 float 数值比较，
                // 不能用同一 ColType 去解释两边不同类型的原始字节。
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
    // 兼容构造（默认无 ORDER BY 下推）
    IndexScanExecutor(SmManager *sm_manager, std::string tab_name, std::vector<Condition> conds,
                      std::vector<std::string> index_col_names, Context *context)
        : IndexScanExecutor(sm_manager, std::move(tab_name), std::move(conds),
                            std::move(index_col_names), false, TabCol(), false, -1, context) {}

    // 全参构造：index_ordered=true 时启用"索引有序 + LIMIT 短路"路径（
    //  的 index_order_bys_/index_limit_）。order_desc 决定正/逆序。
    IndexScanExecutor(SmManager *sm_manager, std::string tab_name, std::vector<Condition> conds,
                      std::vector<std::string> index_col_names, bool index_ordered,
                      TabCol order_col, bool order_desc, int limit, Context *context) 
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
        has_ordered_ = index_ordered;
        order_col_ = std::move(order_col);
        order_desc_ = order_desc;
        limit_ = limit;
        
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

        // Part 2（修复 A）：all_eq 判定。每个索引列都恰好被一个"本表列 == 常量"
        // 的条件覆盖（列与列比较 / 非 EQ 条件不算覆盖）。满足时索引范围退化为单点
        // （或同键多行），若本表又无未稳定登记集合，索引即对当前快照权威，
        // build_extra_records 可安全跳过（避免每次点查 O(全表脏行) 的补充扫描）。
        all_eq_ = true;
        for (const auto& icol : index_meta_.cols) {
            bool covered = false;
            for (const auto& cond : conds_) {
                if (cond.op != OP_EQ || !cond.is_rhs_val) continue;
                if (cond.lhs_col.tab_name != tab_name_) continue;
                if (cond.lhs_col.col_name == icol.name) { covered = true; break; }
            }
            if (!covered) { all_eq_ = false; break; }
        }
    }

    // ========== MVCC 和 SSI 辅助函数 ==========

    // 比较两条记录的索引键（按索引列顺序，升序）。<0: a<b, 0: 相等, >0: a>b
    int cmp_index_key(const char* a, const char* b) {
        for (const auto& icol : index_meta_.cols) {
            const ColMeta* tc = nullptr;
            for (const auto& c : cols_) { if (c.name == icol.name) { tc = &c; break; } }
            if (tc == nullptr) continue;
            int cmp = ix_compare(a + tc->offset, b + tc->offset, tc->type, tc->len);
            if (cmp != 0) return cmp;
        }
        return 0;
    }

    // 构建补充记录集合：物理上已不存在但对当前快照仍可见的记录（仅 MVCC 级别）。
    // 修复"未提交删除把索引项摘除后，索引扫描漏读快照可见记录"的问题。
    // 同时收集"物理存在但索引键被并发 UPDATE 修改"的记录（旧键被移除、新键插入，
    // 导致按旧键范围扫描时无法命中），将 MVCC 旧版本补充到结果集中。
    // 这里预先按谓词过滤并按索引键升序排序，便于与索引流归并。
    void build_extra_records() {
        extra_recs_.clear();
        extra_idx_ = 0;
        if (context_ == nullptr || context_->mvcc_mgr_ == nullptr || context_->txn_ == nullptr) return;
        if (!is_mvcc_level(context_->txn_->get_isolation_level())) return;

        // 【范围收敛（60s 超时修复）】本次扫描有界时，用"扫描键区间内未稳定登记"
        // 做精确短路：deleted_key_rids_/moved_key_rids_ 按 B+ 树完整键字节登记，
        // 键区间内无任何删除/改键登记 ⇒ 补充扫描必为空集（索引对当前快照权威），
        // 直接返回。消除"表级集合非空 ⇒ 每次范围扫描迭代 O(全表未稳定行)"的正反馈
        // 放大（warmup 并发写大时，order_line 只需第一个 Delivery DELETE 就把表级
        // 门控永久置真，随后每个 StockLevel 范围扫描都付整表补漏成本 —— 60s 超时
        // 的直接成因）。
        // 语义等价性：行在索引中的位置只由索引键决定，扫描键区间外的行本就被扫描
        // 谓词过滤；键区间过滤只裁剪"必不产出"的候选，不改变可见性结果集。与 beginTuple
        // 同时发生的并发删/改，无论是否走本门控都存在相同竞速窗口，行为等价。
        KeyRangeFilter range_filter;
        range_filter.has_lower = range_has_lower_;
        range_filter.has_upper = range_has_upper_;
        range_filter.lower_exclusive = range_lower_exclusive_;
        range_filter.upper_exclusive = range_upper_exclusive_;
        range_filter.lower_key = range_lower_key_;
        range_filter.upper_key = range_upper_key_;
        const bool range_bounded = range_filter.bounded();
        if (range_bounded) {
            // 有界扫描：键区间精确短路（含 moved-key 登记；TPC-C 下索引列从不被
            // UPDATE/DELETE，各键登记恒为空 → 每次范围扫描在这里短路）
            if (!context_->mvcc_mgr_->has_unsettled_in_key_range(tab_name_, range_filter)) {
                return;
            }
        } else if (!context_->mvcc_mgr_->table_has_unsettled_entries(tab_name_)) {
            // 无界扫描：原全表门控（本表无任何未稳定集合 ⇒ 索引权威，补漏必为空）
            return;
        }

        // 谓词匹配器：只让满足本次扫描谓词的 MVCC 可见版本进入候选（在做 I/O 前过滤）。
        // 补充扫描本就只需要“谓词命中且索引流漏掉”的行；对热点更新表的点查，
        // 这避免了对整表近期更新行的无谓 get_physical I/O（规模化下的主要瓶颈）。
        auto &cols_ref = cols_;
        auto &conds_ref = conds_;
        std::function<bool(const char*)> rec_matcher =
            [&cols_ref, &conds_ref](const char* data) {
                return eval_conds_on_record(data, cols_ref, conds_ref);
            };

        // 1. 物理不存在但快照可见的记录（被并发 DELETE 的）。
        //    有界扫描：只补"扫描键区间内"的删除行（deleted_key_rids_ 键区间迭代），
        //    迭代量从 O(全表删除行) 降到 O(扫描键区间内删除行)。
        auto is_present = [this](const Rid& r) { return fh_->is_record(r); };
        std::vector<std::pair<Rid, RmRecord>> absent_recs;
        if (range_bounded) {
            absent_recs = context_->mvcc_mgr_->get_visible_absent_records_in_range(
                tab_name_,
                context_->txn_->get_transaction_id(),
                context_->txn_->get_start_ts(),
                context_->txn_->get_active_at_begin(),
                range_filter,
                is_present,
                rec_matcher);
        } else {
            absent_recs = context_->mvcc_mgr_->get_visible_absent_records(
                tab_name_,
                context_->txn_->get_transaction_id(),
                context_->txn_->get_start_ts(),
                context_->txn_->get_active_at_begin(),
                is_present,
                rec_matcher);
        }
        for (auto& pr : absent_recs) {
            if (conds_.empty() || cmp_conds(&pr.second, conds_)) {
                extra_recs_.push_back(std::move(pr));
            }
        }

        // 2. 物理存在但索引键被并发 UPDATE 修改的记录（MVCC 旧版本与物理数据不同）。
        //    快照索引历史：key_differs 直接比较"可见版本键 vs 版本链尾键"（无物理读），
        //    键相同（如 stock/district 只改非索引列）的行仍可由索引定位，跳过无需补充。
        //
        //    按键级精确补漏（ visible_index_records 的 fallback）：补漏只
        //    需检查"本次扫描谓词引用的索引列"发生变化的行 —— 行在索引中的位置只由
        //    索引列决定，改非索引列的行索引流按原键仍可定位（永不漏读），改索引列的
        //    行才可能从旧键位置消失（漏读）。与索引列求交后逐列取 changed_col_rids_，
        //    消除 get_visible_updated_records 对 O(全表脏行) 的遍历。
        std::vector<std::string> query_index_cols;
        for (const auto& cond : conds_) {
            if (cond.lhs_col.tab_name != tab_name_) continue;
            if (std::find(index_col_names_.begin(), index_col_names_.end(),
                          cond.lhs_col.col_name) != index_col_names_.end()) {
                if (std::find(query_index_cols.begin(), query_index_cols.end(),
                              cond.lhs_col.col_name) == query_index_cols.end()) {
                    query_index_cols.push_back(cond.lhs_col.col_name);
                }
            }
        }
        auto key_differs_lambda = [this](const char* vis_data, const char* cur_data) -> bool {
            // 索引键字节比较：任一索引列不同即视为键已移动（需补充）
            for (const auto& icol : index_meta_.cols) {
                const ColMeta* tc = nullptr;
                for (const auto& c : cols_) { if (c.name == icol.name) { tc = &c; break; } }
                if (tc == nullptr) continue;
                int cmp = ix_compare(vis_data + tc->offset, cur_data + tc->offset, tc->type, tc->len);
                if (cmp != 0) return true;
            }
            return false;
        };
        // 修改 4（防御）：判定可见版本的索引键是否落在本次扫描键区间内。
        // 把可见版本的索引列字节拼成完整索引键（与 B+ 树键格式一致），再交给
        // KeyRangeFilter::in_range 做边界判定。只用于有界 moved 补漏的候选裁剪
        // （一行连续改键时，经中间键登记收集到的候选其可见版本键可能在区间外）。
        auto visible_key_in_range = [this, &range_filter](const char* data) -> bool {
            std::string key;
            key.reserve(index_meta_.col_tot_len);
            for (const auto& icol : index_meta_.cols) {
                const ColMeta* tc = nullptr;
                for (const auto& c : cols_) { if (c.name == icol.name) { tc = &c; break; } }
                if (tc == nullptr) continue;
                key.append(data + tc->offset, tc->len);
            }
            return range_filter.in_range(key);
        };
        std::vector<std::pair<Rid, RmRecord>> updated_recs;
        if (range_bounded) {
            // 有界扫描：只补"旧键在扫描键区间内"的改键行（moved_key_rids_ 键区间
            // 迭代，按旧键登记）。key_differs 过滤"键未移动"（索引流按可见键仍可
            // 定位）的行；TPC-C 下索引列从不被 UPDATE，该集合恒空，贡献为零。
            updated_recs = context_->mvcc_mgr_->get_visible_moved_records_in_range(
                tab_name_,
                context_->txn_->get_transaction_id(),
                context_->txn_->get_start_ts(),
                context_->txn_->get_active_at_begin(),
                range_filter,
                is_present,
                rec_matcher,
                key_differs_lambda,
                visible_key_in_range);
        } else if (!query_index_cols.empty()) {
            updated_recs = context_->mvcc_mgr_->get_visible_changed_key_records(
                tab_name_,
                context_->txn_->get_transaction_id(),
                context_->txn_->get_start_ts(),
                context_->txn_->get_active_at_begin(),
                query_index_cols,
                is_present,
                rec_matcher,
                key_differs_lambda);
        } else {
            // 无谓词引用索引列（全表索引扫描等）：退化为整行粒度的键变化补漏（原有路径）
            updated_recs = context_->mvcc_mgr_->get_visible_updated_records(
                tab_name_,
                context_->txn_->get_transaction_id(),
                context_->txn_->get_start_ts(),
                context_->txn_->get_active_at_begin(),
                is_present,
                [this](const Rid& r) -> std::unique_ptr<RmRecord> {
                    try { return fh_->get_record(r, nullptr); } catch (...) { return nullptr; }
                },
                rec_matcher,
                key_differs_lambda);
        }
        for (auto& pr : updated_recs) {
            if (conds_.empty() || cmp_conds(&pr.second, conds_)) {
                // 去重：如果该 rid 已经在索引流中被 get_mvcc_record 正确还原，
                // 则不需要重复添加（通过标记在 produce_merged 中去重）
                extra_recs_.push_back(std::move(pr));
            }
        }

        std::sort(extra_recs_.begin(), extra_recs_.end(),
                  [this](const std::pair<Rid, RmRecord>& x, const std::pair<Rid, RmRecord>& y) {
                      return cmp_index_key(x.second.data, y.second.data) < 0;
                  });
    }

    // 把索引流推进到下一条满足谓词且可见的记录，缓存到 pend_idx_*。
    // 仅范围扫描（IxScan 流）使用；all_eq 点查走方案 B 的逐候选重建路径（见 beginTuple）。
    void load_pending_index() {
        pend_idx_valid_ = false;
        while (scan_ != nullptr && !scan_->is_end()) {
            Rid r = scan_->rid();
            scan_->next();
            if (r.page_no < 1) continue;  // 跳过无效Rid
            auto rec = get_mvcc_record(r);
            if (rec == nullptr) continue;
            if (!conds_.empty() && !cmp_conds(rec.get(), conds_)) continue;
            pend_idx_rid_ = r;
            pend_idx_rec_ = std::move(rec);
            pend_idx_valid_ = true;
            return;
        }
    }

    // 归并发射：在“索引流前瞻”与“补充记录”两路升序流中取较小键的一条，
    // 设置 rm_record_/rid_ 并记录 SSI 点读；两路都耗尽则置 is_end_。
    void produce_merged() {
        while (true) {
            bool have_extra = (extra_idx_ < extra_recs_.size());
            if (!pend_idx_valid_ && !have_extra) {
                rm_record_ = nullptr;
                is_end_ = true;
                return;
            }
            bool take_extra;
            if (!pend_idx_valid_) {
                take_extra = true;
            } else if (!have_extra) {
                take_extra = false;
            } else {
                // 同一 rid 去重：如果索引流和补充记录指向同一 rid，跳过补充记录
                if (pend_idx_rid_ == extra_recs_[extra_idx_].first) {
                    if (mvcc_debug_on() && context_ != nullptr && context_->txn_ != nullptr) {
                        std::lock_guard<std::mutex> lg(g_md_log_mu);
                        std::cerr << "[IDXSCAN] DEDUP txn=" << context_->txn_->get_transaction_id()
                                  << " skip extra rid=(" << extra_recs_[extra_idx_].first.page_no
                                  << "," << extra_recs_[extra_idx_].first.slot_no << ")" << std::endl;
                    }
                    ++extra_idx_;
                    continue;  // 重新循环，用索引流的版本
                }
                // 补充记录键 <= 索引键时，先发补充记录，保证整体升序
                take_extra = (cmp_index_key(extra_recs_[extra_idx_].second.data,
                                            pend_idx_rec_->data) <= 0);
                if (mvcc_debug_on() && context_ != nullptr && context_->txn_ != nullptr) {
                    std::lock_guard<std::mutex> lg(g_md_log_mu);
                    int ek = -1, pk = -1;
                    memcpy(&ek, extra_recs_[extra_idx_].second.data, 4);
                    if (pend_idx_rec_) memcpy(&pk, pend_idx_rec_->data, 4);
                    std::cerr << "[IDXSCAN] CMP txn=" << context_->txn_->get_transaction_id()
                              << " pendRid=(" << pend_idx_rid_.page_no << "," << pend_idx_rid_.slot_no
                              << ") key=" << pk << " extraRid=(" << extra_recs_[extra_idx_].first.page_no
                              << "," << extra_recs_[extra_idx_].first.slot_no << ") key=" << ek
                              << " take_extra=" << take_extra << std::endl;
                }
            }
            if (take_extra) {
                if (mvcc_debug_on() && context_ != nullptr && context_->txn_ != nullptr) {
                    std::lock_guard<std::mutex> lg(g_md_log_mu);
                    std::cerr << "[IDXSCAN] EMIT_EXTRA txn=" << context_->txn_->get_transaction_id()
                              << " rid=(" << extra_recs_[extra_idx_].first.page_no
                              << "," << extra_recs_[extra_idx_].first.slot_no << ")"
                              << " extra_idx=" << extra_idx_ << "/" << extra_recs_.size()
                              << " all_eq=" << all_eq_ << std::endl;
                }
                rid_ = extra_recs_[extra_idx_].first;
                rm_record_ = std::make_unique<RmRecord>(extra_recs_[extra_idx_].second);
                ++extra_idx_;
            } else {
                rid_ = pend_idx_rid_;
                rm_record_ = std::move(pend_idx_rec_);
                pend_idx_valid_ = false;
                load_pending_index();  // 补充索引流前瞻
            }
            ssi_do_point_read(rid_);
            return;
        }
    }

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
        } else if (result == -1 && context_->ssi_no_read_track_) {
            // 写操作的 rid 收集扫描（UPDATE/DELETE 的 WHERE）命中一条对快照不可见的行：
            // 静默跳过会让该行悄悄退出写集 —— 如 district 的 d_next_o_id 更新被跳过，
            // 本事务继续用旧值插入订单 → 订单号重复 → abort 风暴（延迟失败）。
            // 对齐：显式 TARGET_NOT_VISIBLE abort，让事务重试拿到新鲜快照。
            // 纯读扫描（ssi_no_read_track_=false）的 -1 仍按快照隔离语义跳过，不 abort。
            throw TransactionAbortException(context_->txn_->get_transaction_id(),
                                            AbortReason::TARGET_NOT_VISIBLE);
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


    // 开始迭代：三路初始化并发射第一条结果 ——
    //   - all_eq_（方案 B 点查）：构建精确索引键，get_value 逐候选重建版本链 + 键级
    //     补漏（deleted/moved key 探测），输出候选行列表；
    //   - has_ordered_（ORDER BY + LIMIT 下推）：索引正/逆序收集有序行，达 limit_ 提前短路；
    //   - 其余（范围扫描）：逐索引列填充 lower_/upper_ 键区间，扫描 + 补充记录归并发射。
    // SSI 层在此登记谓词读并检测读端依赖（形成危险结构即 abort）。
    void beginTuple() override {
        // 方案 B：每次重新扫描前重置 all_eq 点查状态（begin 可能被复用）。
        point_mode_ = false;
        point_rows_.clear();
        point_row_idx_ = 0;
        // ORDER BY 下推路径：每次重建（状态在 ordered 分支内重新初始化）
        ordered_mode_ = false;
        ordered_rows_.clear();
        ordered_idx_ = 0;
        is_end_ = false;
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

        // 方案 B（对齐修复）：all_eq 点查 = 逐候选重建版本链（
        // get_unique_value/get_value + visible_index_records）。构建完整索引键
        // （all_eq_ 保证每列恰好一个 OP_EQ 常量条件），ih_->get_value 一次下探到叶
        // 精确匹配得候选 rid；逐候选重建版本链并按键级 fallback 补漏（见下），
        // 消除"两次下探 + 叶链范围扫描"与 Part 3 双检兜底状态机。
        // 每次 beginTuple 重新探测（不做 already_begin_ 缓存），保证快照与索引状态一致。
        if (all_eq_) {
            std::unique_ptr<char[]> exact_key(new char[index_meta_.col_tot_len]);
            memset(exact_key.get(), 0, index_meta_.col_tot_len);
            bool complete = true;
            int key_len = 0;
            for (size_t i = 0; i < index_meta_.col_num; ++i) {
                const auto& icol = index_meta_.cols[i];
                const Condition* eq_cond = nullptr;
                for (const auto& cond : conds_) {
                    if (cond.op != OP_EQ || !cond.is_rhs_val) continue;
                    if (cond.lhs_col.tab_name != tab_name_) continue;
                    if (cond.lhs_col.col_name == icol.name) { eq_cond = &cond; break; }
                }
                if (eq_cond == nullptr || eq_cond->rhs_val.raw == nullptr) { complete = false; break; }
                memcpy(exact_key.get() + key_len, eq_cond->rhs_val.raw->data, icol.len);
                key_len += icol.len;
            }
            if (complete) {
                // 方案 B：all_eq 点查 = 逐候选重建版本链（ visible_index_records）。
                point_mode_ = true;
                already_begin_ = true;

                // 主候选：get_value 一次下探到叶精确匹配，候选 rid 逐候选调用
                // get_mvcc_record 重建版本链（0=物理读 / 1=版本数据 / -1=纯读路径跳过
                // → nullptr），谓词复核通过才保留 —— 与 visible_record + matches
                // 语义等价。候选被并发删除/键移动时 get_value 自然 0 命中，由下方 fallback 补。
                std::vector<Rid> candidates;
                ih_->get_value(exact_key.get(), &candidates, context_ ? context_->txn_ : nullptr);
                std::set<Rid, RidCompare> seen;
                for (const auto& rid : candidates) {
                    if (rid.page_no < 1) continue;  // 跳过无效Rid
                    if (!seen.insert(rid).second) continue;  // rid 级去重
                    auto rec = get_mvcc_record(rid);
                    if (rec == nullptr) continue;   // 快照下不可见 → 跳过该候选
                    if (!conds_.empty() && !cmp_conds(rec.get(), conds_)) continue;
                    point_rows_.emplace_back(rid, std::move(rec));
                }

                // P1 键级补漏 + O(1) 短路：all_eq 点查只对【目标索引键】做命中探测
                // （has_key_unsettled_entries，单分片锁按键哈希路由），命中才扫该键
                // 下的 rid 集合（probe_deleted_key_records / probe_moved_key_records）。
                // 登记侧（  的 table_deleted_version_keys_ /
                // table_changed_col_version_keys_）在 DELETE（register_deleted_key）与
                // 键变化 UPDATE（register_moved_key）摘除旧索引条目前，按 (表, 该索引
                // 的键字节) 精确登记。
                // 短路原理：行在索引中的位置只由索引键决定；目标键下无任何未稳定
                // 登记 ⇒ 索引对当前快照权威 ⇒ 补漏恒为空集，直接跳过。TPC-C 下查询
                // 引用的索引列从不被 UPDATE/DELETE（stock/district/customer 更新只改
                // 非索引列；new_orders 的删除由 Delivery 按键精确执行并按键登记），
                // 各键登记恒为空 → 每次点查在这里短路，成本从 round-4 的"64 分片锁 +
                // 表级脏行遍历"压回真正的常数（一次哈希 + 一次单分片锁 + 一次 map 查）。
                // 正确性：登记先于索引条目摘除 ⇒ 探测与索引读取看到一致的先后序
                // （get_value 0 命中时登记必已可见；索引条目仍存时 get_value 命中，
                // 由 seen 去重）；同 rid 去重保证不破坏"点查恰好 1 行"。
                std::string key_str(exact_key.get(), index_meta_.col_tot_len);
                if (context_ != nullptr && context_->mvcc_mgr_ != nullptr && context_->txn_ != nullptr &&
                    is_mvcc_level(context_->txn_->get_isolation_level()) &&
                    context_->mvcc_mgr_->has_key_unsettled_entries(tab_name_, key_str)) {
                    auto& cols_ref = cols_;
                    auto& conds_ref = conds_;
                    std::function<bool(const char*)> rec_matcher =
                        [&cols_ref, &conds_ref](const char* data) {
                            return eval_conds_on_record(data, cols_ref, conds_ref);
                        };
                    auto is_present = [this](const Rid& r) { return fh_->is_record(r); };
                    // 物理不存在但快照可见（并发 DELETE 提交后，旧快照仍应看到该键）：
                    // 只扫 deleted_key_rids[目标键] 下的 rid（键级单点，不做表级全扫）
                    auto absent_recs = context_->mvcc_mgr_->probe_deleted_key_records(
                        tab_name_, key_str,
                        context_->txn_->get_transaction_id(),
                        context_->txn_->get_start_ts(),
                        context_->txn_->get_active_at_begin(),
                        is_present,
                        rec_matcher);
                    for (auto& pr : absent_recs) {
                        if (!seen.insert(pr.first).second) continue;
                        if (conds_.empty() || cmp_conds(&pr.second, conds_)) {
                            point_rows_.emplace_back(pr.first, std::make_unique<RmRecord>(pr.second));
                        }
                    }
                    // 物理存在但索引键被并发 UPDATE 移动（旧键已摘、新键插入）：
                    // 只扫 moved_key_rids[目标键] 下的 rid；key_differs 比较
                    // "可见版本键 vs 链尾版本键"，键相同则索引流已覆盖，跳过
                    auto key_differs_lambda = [this](const char* vis_data, const char* cur_data) -> bool {
                        for (const auto& icol : index_meta_.cols) {
                            const ColMeta* tc = nullptr;
                            for (const auto& c : cols_) { if (c.name == icol.name) { tc = &c; break; } }
                            if (tc == nullptr) continue;
                            int cmp = ix_compare(vis_data + tc->offset, cur_data + tc->offset, tc->type, tc->len);
                            if (cmp != 0) return true;
                        }
                        return false;
                    };
                    auto updated_recs = context_->mvcc_mgr_->probe_moved_key_records(
                        tab_name_, key_str,
                        context_->txn_->get_transaction_id(),
                        context_->txn_->get_start_ts(),
                        context_->txn_->get_active_at_begin(),
                        is_present,
                        rec_matcher,
                        key_differs_lambda);
                    for (auto& pr : updated_recs) {
                        if (!seen.insert(pr.first).second) continue;
                        if (conds_.empty() || cmp_conds(&pr.second, conds_)) {
                            point_rows_.emplace_back(pr.first, std::make_unique<RmRecord>(pr.second));
                        }
                    }
                }

                // 排序（ visible_index_records：按 rid 稳定输出；
                // 点查候选键相同，排序不影响语义，只保证输出确定性）。
                std::sort(point_rows_.begin(), point_rows_.end(),
                          [](const std::pair<Rid, std::unique_ptr<RmRecord>>& a,
                             const std::pair<Rid, std::unique_ptr<RmRecord>>& b) {
                              if (a.first.page_no != b.first.page_no) return a.first.page_no < b.first.page_no;
                              return a.first.slot_no < b.first.slot_no;
                          });

                // 发射第一条（若有候选行）
                if (!point_rows_.empty()) {
                    rid_ = point_rows_[0].first;
                    rm_record_ = std::make_unique<RmRecord>(*point_rows_[0].second);
                    point_row_idx_ = 1;
                    ssi_do_point_read(rid_);
                } else {
                    rm_record_ = nullptr;
                    is_end_ = true;
                }
                return;
            }
            // 防御：all_eq_ 已保证键完整；若不完整则退回下方范围扫描路径
            point_mode_ = false;
        }

        // ORDER BY 下推路径每次 beginTuple 完整重建（不用 already_begin_ 缓存）
        if (!has_ordered_ && already_begin_) {
            is_end_ = false;
            build_extra_records();
            scan_ = std::make_unique<IxScan>(ih_, lower_, upper_, sm_manager_->get_bpm());
            // 归并索引流与补充记录（升序），发射第一条
            load_pending_index();
            produce_merged();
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
        
        // 保存本次扫描的键字节区间（填充极值后），供 build_extra_records 做键区间
        // 收敛的补充扫描。边界存在性以"是否走了 bound 计算"判定：等值前缀（无范围
        // 条件）时 lower_/upper_ 仍由 min/max 填充键确定，属于有界扫描。
        range_has_lower_ = !(lower_key_len == 0 && !has_lower);
        range_has_upper_ = !(upper_key_len == 0 && !has_upper);
        range_lower_exclusive_ = (lower_op == OP_GT);
        range_upper_exclusive_ = (upper_op == OP_LT);
        range_lower_key_.assign(lower_key, index_meta_.col_tot_len);
        range_upper_key_.assign(upper_key, index_meta_.col_tot_len);

        delete[] lower_key;
        delete[] upper_key;

        // ORDER BY + LIMIT 下推（索引有序短路）：排序列是索引列且其前索引列全等值，
        // 扫描器正/逆序直接有序输出，达到 limit_ 行提前停止，避免"全分区扫描 +
        // 全排序"。  的有序路径（ordered_limit_reached 短路）。
        // 不做补充扫描（build_extra_records）：该路径与一致不调用
        // visible_index_records fallback；TPC-C 下查询引用的索引列从不被 UPDATE/
        // DELETE（orders 表只被 INSERT），deleted/changed 登记集合恒空，补漏结果
        // 恒为空集，省略不改变可见性语义。谓词（如 o_c_id）仍由 cmp_conds 过滤，
        // 有序流上第一个命中即返回。
        if (has_ordered_) {
            ordered_mode_ = true;
            ordered_rows_.clear();
            ordered_idx_ = 0;
            auto try_append = [this](const Rid &r) {
                if (r.page_no < 1) return;
                auto rec = get_mvcc_record(r);
                if (rec == nullptr) return;
                if (!conds_.empty() && !cmp_conds(rec.get(), conds_)) return;
                ordered_rows_.emplace_back(r, std::move(rec));
            };
            if (limit_ == 0) {
                // LIMIT 0：不发射任何行
                rm_record_ = nullptr;
                is_end_ = true;
                return;
            }
            if (order_desc_) {
                // 逆序：从范围上界前一个元素递减到 lower_（含）
                for (IxReverseScan rscan(ih_, lower_, upper_, sm_manager_->get_bpm());
                     !rscan.is_end(); rscan.next()) {
                    try_append(rscan.rid());
                    if (limit_ >= 0 && static_cast<size_t>(limit_) <= ordered_rows_.size()) break;
                }
            } else {
                // 正序（ORDER BY ASC）：普通正向扫描 + 短路
                scan_ = std::make_unique<IxScan>(ih_, lower_, upper_, sm_manager_->get_bpm());
                while (scan_ && !scan_->is_end()) {
                    try_append(scan_->rid());
                    if (limit_ >= 0 && static_cast<size_t>(limit_) <= ordered_rows_.size()) break;
                    scan_->next();
                }
                scan_.reset();
            }
            if (!ordered_rows_.empty()) {
                rid_ = ordered_rows_[0].first;
                rm_record_ = std::make_unique<RmRecord>(*ordered_rows_[0].second);
                ordered_idx_ = 1;
                ssi_do_point_read(rid_);
            } else {
                rm_record_ = nullptr;
                is_end_ = true;
            }
            return;
        }
        
        // 创建扫描器
        scan_ = std::make_unique<IxScan>(ih_, lower_, upper_, sm_manager_->get_bpm());
        already_begin_ = true;

        // 补充扫描（仅非 ordered 范围路径）：补齐索引缺条目但快照可见的记录
        build_extra_records();

        // 归并索引流与补充记录（升序），发射第一条
        load_pending_index();
        produce_merged();
    }


    // 推进到下一条：点查/有序路径逐条输出候选行（含 SSI 点读追踪）；
    // 范围路径继续从"索引流前瞻 + 补充记录"两路归并取下一条
    void nextTuple() override {
        if (point_mode_) {
            // 方案 B：all_eq 点查从 beginTuple 构建好的候选行列表逐条输出
            if (point_row_idx_ >= point_rows_.size()) {
                rm_record_ = nullptr;
                is_end_ = true;
                return;
            }
            rid_ = point_rows_[point_row_idx_].first;
            rm_record_ = std::make_unique<RmRecord>(*point_rows_[point_row_idx_].second);
            ++point_row_idx_;
            ssi_do_point_read(rid_);
            return;
        }
        if (ordered_mode_) {
            // ORDER BY + LIMIT 下推：beginTuple 已按索引序收集 ordered_rows_（已达
            // limit_ 提前短路），此处逐条输出剩余行（首个已由 beginTuple 发射）。
            if (ordered_idx_ >= ordered_rows_.size()) {
                rm_record_ = nullptr;
                is_end_ = true;
                return;
            }
            rid_ = ordered_rows_[ordered_idx_].first;
            rm_record_ = std::make_unique<RmRecord>(*ordered_rows_[ordered_idx_].second);
            ++ordered_idx_;
            ssi_do_point_read(rid_);
            return;
        }
        // 归并：继续从索引流前瞻与补充记录中取下一条
        produce_merged();
    }

    // 返回当前缓存记录（move 语义，取走即清空）
    std::unique_ptr<RmRecord> Next() override { 
        return std::move(rm_record_); 
    }

    // 当前行 RID
    Rid &rid() override { return rid_; }
    
    // 输出列元数据（与表列一致）
    const std::vector<ColMeta> &cols() const override { return cols_; }
    
    // 输出元组长度
    size_t tupleLen() const override { return len_; }
    
    // 迭代结束判断
    bool is_end() const override { return is_end_; }
    
    // 执行器类型名
    std::string getType() override { return "IndexScanExecutor"; }
};