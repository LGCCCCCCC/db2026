/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

// ============================================================================
// 文件头注释（2026 线下功能题备赛专用，仅增加注释，未改动任何代码）
// ----------------------------------------------------------------------------
// 文件作用：查询规划器实现。把 Query 对象转换为物理执行计划树，是全库修改
//           最多的文件之一。核心函数与行号定位：
//   get_index_cols          —— 最左匹配原则的索引选择（L31）
//   logical_optimization    —— 逻辑优化：等值常量传递 + 谓词下推（L216）
//   try_minmax_index_aggregate / try_count_index_aggregate —— 索引聚合改写（L298/L363）
//   make_one_rel            —— 连接树生成，join 方式选择处（L477 起；L562-570 为
//                               NLJ/SMJ/Hash 开关判断）
//   generate_sort_plan      —— ORDER BY 计划 + 索引有序下推（L652）
//   generate_select_plan    —— SELECT 计划总装（L766-820）
//   check_index_join        —— INLJ 改写判定（L1453）
//
// 涉及章节（《2026年线下功能题完整修改方案.md》第 X 章对应修改点）：
//   第 1 章  外连接     —— make_one_rel 外连接分支 + make_outer_join_plan +
//                          check_index_join 拦截外连接（L1452 函数体首行）
//   第 2 章  DISTINCT   —— 去重计划生成
//   第 3 章  集合运算   —— generate_union_plan 扩展
//   第 6 章  OR         —— 条件改写
//   第 7 章  标量子查询 —— 子查询求值计划
//   第 8 章  EXISTS/IN  —— 子查询重写为连接
//   第 10 章 窗口函数   —— generate_select_plan 中窗口计划插入（L773 / L804-808）
//   第 11 章 SMJ        —— check_index_join 首行跳过非 T_NestLoop（可选，L1453）
//   第 12 章 Hash Join  —— join 选择插 T_HashJoin 分支（L562-570）
// ============================================================================

#include "planner.h"

#include <memory>
#include <map>
#include <set>
#include <algorithm>

#include "execution/executor_delete.h"
#include "execution/executor_index_scan.h"
#include "execution/executor_insert.h"
#include "execution/executor_nestedloop_join.h"
#include "execution/executor_projection.h"
#include "execution/executor_seq_scan.h"
#include "execution/executor_update.h"
#include "execution/executor_union.h"
#include "index/ix.h"
#include "record_printer.h"

// 实现最左匹配原则的索引选择
// 支持单点查询和范围查询
bool Planner::get_index_cols(std::string tab_name, std::vector<Condition> curr_conds, std::vector<std::string>& index_col_names) {
    index_col_names.clear();
    
    TabMeta& tab = sm_manager_->db_.get_table(tab_name);
    
    // 如果表没有索引，直接返回false
    if (tab.indexes.empty()) {
        return false;
    }
    
    // 提取所有针对当前表的条件
    std::map<std::string, Condition> cond_map; // col_name -> condition
    for (const auto& cond : curr_conds) {
        if (cond.lhs_col.tab_name == tab_name) {
            cond_map[cond.lhs_col.col_name] = cond;
        }
    }
    
    if (cond_map.empty()) {
        return false;
    }
    
    // 遍历表的所有索引，找到最佳匹配的索引
    int best_match_len = 0;
    const IndexMeta* best_index = nullptr;
    
    for (const auto& index_meta : tab.indexes) {
        int match_len = 0;
        
        // 检查最左匹配原则
        for (size_t i = 0; i < index_meta.cols.size(); ++i) {
            const std::string& col_name = index_meta.cols[i].name;
            
            // 如果这一列有条件
            if (cond_map.find(col_name) != cond_map.end()) {
                const Condition& cond = cond_map[col_name];
                
                // 检查条件类型
                if (cond.is_rhs_val) {
                    // 对于单点查询（=），可以继续匹配下一列
                    if (cond.op == OP_EQ) {
                        match_len++;
                    }
                    // 对于范围查询（<, >, <=, >=），可以使用但不能继续匹配后续列
                    else if (cond.op == OP_LT || cond.op == OP_GT || 
                             cond.op == OP_LE || cond.op == OP_GE) {
                        match_len++;
                        break; // 范围查询后不能再匹配更多列
                    }
                    else {
                        // 不等于(!=)不能使用索引
                        break;
                    }
                } else {
                    // 列与列之间的比较，暂不使用索引
                    break;
                }
            } else {
                // 最左匹配原则：如果某一列没有条件，则不能匹配后续的列
                break;
            }
        }
        
        // 更新最佳匹配
        if (match_len > best_match_len) {
            best_match_len = match_len;
            best_index = &index_meta;
        }
    }
    
    // 如果找到了可用的索引，返回该索引的所有列名（不是只返回匹配的列）
    if (best_match_len > 0 && best_index != nullptr) {
        index_col_names.clear();
        for (const auto& col : best_index->cols) {
            index_col_names.push_back(col.name);
        }
        return true;
    }
    
    return false;
}

/**
 * @brief 表算子条件谓词生成
 *
 * @param conds 条件
 * @param tab_names 表名
 * @return std::vector<Condition>
 */
std::vector<Condition> pop_conds(std::vector<Condition> &conds, std::string tab_names) {
    // auto has_tab = [&](const std::string &tab_name) {
    //     return std::find(tab_names.begin(), tab_names.end(), tab_name) != tab_names.end();
    // };
    std::vector<Condition> solved_conds;
    auto it = conds.begin();
    while (it != conds.end()) {
        if ((tab_names.compare(it->lhs_col.tab_name) == 0 && it->is_rhs_val) || (it->lhs_col.tab_name.compare(it->rhs_col.tab_name) == 0)) {
            solved_conds.emplace_back(std::move(*it));
            it = conds.erase(it);
        } else {
            it++;
        }
    }
    return solved_conds;
}

// 把条件下推到计划树合适的位置：Scan 命中返回 1/2（区分左右表），
// Join 两侧都无匹配时挂到 Join 的连接条件上（返回 3），Filter/Project 递归穿透。
// 返回值约定：1=左表命中，2=右表命中，3=已放置，0=未匹配
int push_conds(Condition *cond, std::shared_ptr<Plan> plan)
{
    if(auto x = std::dynamic_pointer_cast<ScanPlan>(plan))
    {
        if(x->tab_name_.compare(cond->lhs_col.tab_name) == 0) {
            return 1;
        } else if(x->tab_name_.compare(cond->rhs_col.tab_name) == 0){
            return 2;
        } else {
            return 0;
        }
    }
    else if(auto x = std::dynamic_pointer_cast<FilterPlan>(plan))
    {
        // 穿透 FilterPlan 到底层的 ScanPlan
        return push_conds(cond, x->subplan_);
    }
    else if(auto x = std::dynamic_pointer_cast<ProjectionPlan>(plan))
    {
        // 穿透 ProjectionPlan 到底层
        return push_conds(cond, x->subplan_);
    }
    else if(auto x = std::dynamic_pointer_cast<JoinPlan>(plan))
    {
        int left_res = push_conds(cond, x->left_);
        // 条件已经下推到左子节点
        if(left_res == 3){
            return 3;
        }
        int right_res = push_conds(cond, x->right_);
        // 条件已经下推到右子节点
        if(right_res == 3){
            return 3;
        }
        // 左子节点或右子节点有一个没有匹配到条件的列
        if(left_res == 0 || right_res == 0) {
            return left_res + right_res;
        }
        // 不交换条件方向，保持与原始 SQL 一致
        x->conds_.emplace_back(std::move(*cond));
        return 3;
    }
    return false;
}

// 从扫描计划列表 pop 出指定表的计划（跳过已使用项，支持 FilterPlan 包裹 ScanPlan），
// 并记录到已连接表列表；未找到返回 nullptr
std::shared_ptr<Plan> pop_scan(int *scantbl, std::string table, std::vector<std::string> &joined_tables, 
                std::vector<std::shared_ptr<Plan>> plans)
{
    for (size_t i = 0; i < plans.size(); i++) {
        // 跳过已经被使用的表
        if (scantbl[i] == 1) {
            continue;
        }
        
        // 检查 plan 是否为 ScanPlan 或 FilterPlan
        auto scan_plan = std::dynamic_pointer_cast<ScanPlan>(plans[i]);
        auto filter_plan = std::dynamic_pointer_cast<FilterPlan>(plans[i]);
        
        std::string plan_table_name;
        if (scan_plan) {
            plan_table_name = scan_plan->tab_name_;
        } else if (filter_plan) {
            // FilterPlan 包装了 ScanPlan，需要获取底层的表名
            auto underlying_scan = std::dynamic_pointer_cast<ScanPlan>(filter_plan->subplan_);
            if (underlying_scan) {
                plan_table_name = underlying_scan->tab_name_;
            }
        }
        
        if (!plan_table_name.empty() && plan_table_name == table) {
            scantbl[i] = 1;
            joined_tables.emplace_back(plan_table_name);
            return plans[i];
        }
    }
    return nullptr;
}


std::shared_ptr<Query> Planner::logical_optimization(std::shared_ptr<Query> query, Context *context)
{
    // 逻辑优化：选择运算下推（谓词下推）
    // 将能归属到单张表的谓词从 query->conds 中提前分离出来，
    // 存入 query->single_table_conds 供 make_one_rel 阶段使用。
    // 这里仍保留 query->conds 中跨表连接条件不变，仅做分类标注。
    // 实际的计划树重写在 make_one_rel 的物理阶段完成（FilterPlan 包裹 ScanPlan），
    // 此处负责将单表谓词与连接谓词分开，符合"规则的选择运算下推"的逻辑优化语义。

    // ---- 等值传递（constant propagation over equi-join）----
    // 由等值连接 A.x = B.y 与常量等值 B.y = v，推出 A.x = v（反之亦然）。
    // 这是等值关系的传递律，派生条件恒为逻辑蕴含，只【新增】不【改删】任何原条件，
    // 对查询结果零影响。目的：让 NewOrder/Payment/OrderStatus 里
    // "customer, warehouse WHERE c_w_id = w_id AND w_id = ?" 这类连接中，
    // customer 借此获得 c_w_id = ?，从而用上复合索引 (c_w_id,c_d_id,c_id) 做点查，
    // 避免最左列未绑定导致的整表 SeqScan（规模化下每笔事务 O(表大小) → 超时）。
    {
        bool changed = true;
        int guard = 0;
        while (changed && guard++ < 8) {
            changed = false;
            // 收集当前所有等值常量：key = (表名, 列名)
            std::map<std::pair<std::string, std::string>, Condition> eq_const;
            for (auto& c : query->conds) {
                if (c.is_rhs_val && c.op == OP_EQ && !c.lhs_col.col_name.empty()) {
                    eq_const[{c.lhs_col.tab_name, c.lhs_col.col_name}] = c;
                }
            }
            std::vector<Condition> to_add;
            for (auto& c : query->conds) {
                if (c.is_rhs_val) continue;      // 只看列-列
                if (c.op != OP_EQ) continue;      // 只对等值连接做传递
                if (c.rhs_col.col_name.empty()) continue;
                auto L = std::make_pair(c.lhs_col.tab_name, c.lhs_col.col_name);
                auto R = std::make_pair(c.rhs_col.tab_name, c.rhs_col.col_name);
                bool hasL = eq_const.count(L) > 0;
                bool hasR = eq_const.count(R) > 0;
                if (hasL && !hasR) {
                    Condition d = eq_const[L];   // 复制常量条件（rhs_val 及其 raw 完整）
                    d.lhs_col = c.rhs_col;        // 目标改为连接另一侧的列
                    to_add.push_back(d);
                } else if (hasR && !hasL) {
                    Condition d = eq_const[R];
                    d.lhs_col = c.lhs_col;
                    to_add.push_back(d);
                }
            }
            for (auto& d : to_add) {
                // 去重：若该 (表,列) 已有等值常量则跳过（避免重复/无限循环）
                if (eq_const.count({d.lhs_col.tab_name, d.lhs_col.col_name}) > 0) continue;
                query->conds.push_back(d);
                eq_const[{d.lhs_col.tab_name, d.lhs_col.col_name}] = d;
                changed = true;
            }
        }
    }

    std::vector<Condition> single_table_conds;  // 单表谓词（可下推到叶节点）
    std::vector<Condition> join_conds;           // 跨表连接谓词

    for (auto& cond : query->conds) {
        bool is_single_table = cond.is_rhs_val ||
                               (!cond.rhs_col.tab_name.empty() &&
                                cond.lhs_col.tab_name == cond.rhs_col.tab_name);
        if (is_single_table) {
            single_table_conds.push_back(cond);
        } else {
            join_conds.push_back(cond);
        }
    }

    // 将单表谓词重新排列到 query->conds 前部，连接谓词在后
    // make_one_rel 中的 pop_conds 会按表名提取，顺序不影响正确性
    query->conds.clear();
    for (auto& c : single_table_conds) query->conds.push_back(c);
    for (auto& c : join_conds)         query->conds.push_back(c);

    return query;
}

// 索引聚合改写：单表 MIN/MAX 且聚合列前所有索引列均有等值条件时，
// 用 B+ 树前驱/首键 O(log N) 求解，避免全表哈希聚合。
std::shared_ptr<Plan> Planner::try_minmax_index_aggregate(std::shared_ptr<Query> query, std::shared_ptr<Plan> scan_plan, Context *context) {
    if (query == nullptr || context == nullptr) {
        return nullptr;
    }
    // 同 try_count_index_aggregate：规划期（PREPARE 模板缓存）用会话隔离级别判定。
    const IsolationLevel level = (context->txn_ != nullptr)
                                     ? context->txn_->get_isolation_level()
                                     : context->session_isolation_level_;
    if (!is_mvcc_level(level)) {
        return nullptr;
    }
    if (query->tables.size() != 1 || query->cols.size() != 1 ||
        query->agg_types.size() != 1 ||
        (query->agg_types[0] != AGG_MIN && query->agg_types[0] != AGG_MAX) ||
        !query->group_by_cols.empty() || !query->having_conds.empty() ||
        (!query->agg_is_distinct.empty() && query->agg_is_distinct[0])) {
        return nullptr;
    }
    auto x_stmt = std::dynamic_pointer_cast<ast::SelectStmt>(query->parse);
    if (x_stmt && x_stmt->has_sort) {
        return nullptr;
    }

    auto scan = std::dynamic_pointer_cast<ScanPlan>(scan_plan);
    if (scan == nullptr || scan->tag != T_IndexScan || scan->index_col_names_.empty()) {
        return nullptr;
    }

    TabMeta &tab = sm_manager_->db_.get_table(scan->tab_name_);
    if (!tab.is_index(scan->index_col_names_)) {
        return nullptr;
    }
    IndexMeta index_meta = *tab.get_index_meta(scan->index_col_names_);
    if (index_meta.col_num <= 1) {
        return nullptr;
    }

    // 聚合列必须是索引中第一个非前缀列；其前的每一列都需要等值条件
    const std::string &agg_col_name = query->cols[0].col_name;
    int prefix_cols = 0;
    for (const auto &index_col : index_meta.cols) {
        if (index_col.name == agg_col_name) {
            break;
        }
        auto cond_it = std::find_if(scan->conds_.begin(), scan->conds_.end(), [&](const Condition &cond) {
            return cond.is_rhs_val && cond.op == OP_EQ && cond.rhs_val.raw != nullptr &&
                   cond.lhs_col.tab_name == scan->tab_name_ && cond.lhs_col.col_name == index_col.name;
        });
        if (cond_it == scan->conds_.end()) {
            return nullptr;
        }
        prefix_cols++;
    }
    if (prefix_cols <= 0 || prefix_cols >= index_meta.col_num ||
        index_meta.cols[prefix_cols].name != agg_col_name) {
        return nullptr;
    }

    TabCol agg_col{scan->tab_name_, agg_col_name};
    return std::make_shared<MinMaxIndexAggregatePlan>(scan->tab_name_, scan->conds_,
                                                      scan->index_col_names_, agg_col,
                                                      query->agg_types[0], query->cols);
}

// 索引聚合改写：单表 COUNT 且索引首列有等值条件时，对索引条目计数，避免全表扫描。
std::shared_ptr<Plan> Planner::try_count_index_aggregate(std::shared_ptr<Query> query, std::shared_ptr<Plan> scan_plan, Context *context) {
    if (query == nullptr || context == nullptr) {
        return nullptr;
    }
    // 执行期（有 txn）按事务隔离级别；规划期（PREPARE 缓存模板，txn_ 为 nullptr）
    // 按会话隔离级别。索引聚合改写形状纯静态（单表 COUNT + 索引首列等值），不依赖
    // 事务数据，仅需确认 MVCC 级别下执行器可见性语义成立（CountIndexAggregateExecutor
    // 对 txn_==nullptr / 非 MVCC 自动降级为物理读）。
    const IsolationLevel level = (context->txn_ != nullptr)
                                     ? context->txn_->get_isolation_level()
                                     : context->session_isolation_level_;
    if (!is_mvcc_level(level)) {
        return nullptr;
    }
    if (query->tables.size() != 1 || query->cols.size() != 1 ||
        query->agg_types.size() != 1 || query->agg_types[0] != AGG_COUNT ||
        !query->group_by_cols.empty() || !query->having_conds.empty() ||
        (!query->agg_is_distinct.empty() && query->agg_is_distinct[0])) {
        return nullptr;
    }
    auto x_stmt = std::dynamic_pointer_cast<ast::SelectStmt>(query->parse);
    if (x_stmt && x_stmt->has_sort) {
        return nullptr;
    }

    auto scan = std::dynamic_pointer_cast<ScanPlan>(scan_plan);
    if (scan == nullptr || scan->tag != T_IndexScan || scan->index_col_names_.empty()) {
        return nullptr;
    }

    TabMeta &tab = sm_manager_->db_.get_table(scan->tab_name_);
    if (!tab.is_index(scan->index_col_names_)) {
        return nullptr;
    }
    IndexMeta index_meta = *tab.get_index_meta(scan->index_col_names_);

    // 要求索引首列有等值条件，保证扫描范围有界
    bool first_col_eq = false;
    for (const auto &cond : scan->conds_) {
        if (cond.is_rhs_val && cond.op == OP_EQ && cond.rhs_val.raw != nullptr &&
            cond.lhs_col.tab_name == scan->tab_name_ && cond.lhs_col.col_name == index_meta.cols[0].name) {
            first_col_eq = true;
            break;
        }
    }
    if (!first_col_eq) {
        return nullptr;
    }

    return std::make_shared<CountIndexAggregatePlan>(scan->tab_name_, scan->conds_,
                                                     scan->index_col_names_, true, query->cols);
}

// 物理优化：生成连接树后按需叠加聚合（优先索引聚合改写，否则哈希聚合）、
// 排序（ORDER BY，含索引有序下推）与 LIMIT 计划
std::shared_ptr<Plan> Planner::physical_optimization(std::shared_ptr<Query> query, Context *context)
{
    std::shared_ptr<Plan> plan = make_one_rel(query);
    
    // 处理聚合（GROUP BY 和聚合函数）
    bool has_aggregation = false;
    for (const auto& agg_type : query->agg_types) {
        if (agg_type != AGG_COL) {
            has_aggregation = true;
            break;
        }
    }
    
    if (has_aggregation || !query->group_by_cols.empty()) {
        // 优先尝试索引聚合改写（单表 MIN/MAX/COUNT + 等值前缀），避免全表哈希聚合
        auto minmax_plan = try_minmax_index_aggregate(query, plan, context);
        if (minmax_plan != nullptr) {
            plan = std::move(minmax_plan);
        } else {
            auto count_plan = try_count_index_aggregate(query, plan, context);
            if (count_plan != nullptr) {
                plan = std::move(count_plan);
            } else {
                plan = std::make_shared<AggregatePlan>(
                    T_Aggregate,
                    std::move(plan),
                    query->cols,
                    query->agg_types,
                    query->group_by_cols,
                    query->having_conds,
                    query->col_aliases,
                    query->agg_is_distinct
                );
            }
        }
    }
    
    // 其他物理优化

    // 处理orderby
    plan = generate_sort_plan(query, std::move(plan)); 

    // 处理 LIMIT
    auto x_stmt = std::dynamic_pointer_cast<ast::SelectStmt>(query->parse);
    if (x_stmt && x_stmt->limit > 0) {
        // 若 ORDER BY+LIMIT 已下推到 IndexScan（索引有序 + 扫描短路），
        // 顶层不再包 LimitPlan（generate_sort_plan 已把 limit 写入 scan）。
        bool limit_pushed = false;
        if (auto scan = std::dynamic_pointer_cast<ScanPlan>(plan)) {
            limit_pushed = scan->index_ordered_ && scan->index_limit_ >= 0;
        }
        if (!limit_pushed) {
            plan = std::make_shared<LimitPlan>(std::move(plan), x_stmt->limit);
        }
    }

    return plan;
}



// 生成连接树（make_one_rel）：为每个 FROM 表建扫描节点（IndexScan 优先，否则
// SeqScan+Filter），按连接条件构造左深 JoinPlan 树；join 方式在此按开关选择
// （NLJ/SMJ），并对每个 Join 尝试 INLJ 改写
std::shared_ptr<Plan> Planner::make_one_rel(std::shared_ptr<Query> query)
{
    auto x = std::dynamic_pointer_cast<ast::SelectStmt>(query->parse);
    std::vector<std::string> tables = query->tables;
    
    // Scan table , 生成表算子列表tab_nodes
    std::vector<std::shared_ptr<Plan>> table_scan_executors(tables.size());
    for (size_t i = 0; i < tables.size(); i++) {
        auto curr_conds = pop_conds(query->conds, tables[i]);
        std::vector<std::string> index_col_names;
        bool index_exist = get_index_cols(tables[i], curr_conds, index_col_names);
        
        std::shared_ptr<Plan> scan_plan;
        if (index_exist == false) {  // 该表没有索引
            index_col_names.clear();
            // 创建不带条件的扫描节点
            scan_plan = std::make_shared<ScanPlan>(T_SeqScan, sm_manager_, tables[i], 
                                                    std::vector<Condition>(), index_col_names);
        } else {  // 存在索引
            // 对于索引扫描，将条件放在扫描节点
            scan_plan = std::make_shared<ScanPlan>(T_IndexScan, sm_manager_, tables[i], 
                                                    curr_conds, index_col_names);
        }
        
        // 对于顺序扫描，将条件下推为Filter节点
        if (!index_exist && !curr_conds.empty()) {
            scan_plan = std::make_shared<FilterPlan>(scan_plan, curr_conds);
        }
        
        table_scan_executors[i] = scan_plan;
    }
    
    // 只有一个表，不需要join。
    if(tables.size() == 1)
    {
        return table_scan_executors[0];
    }
    
    // 获取where条件
    auto conds = std::move(query->conds);
    std::shared_ptr<Plan> table_join_executors;
    
    int scantbl[tables.size()];
    for(size_t i = 0; i < tables.size(); i++)
    {
        scantbl[i] = -1;
    }
    
    if(conds.size() >= 1)
    {
        // 有连接条件
        // 根据连接条件，生成第一层join
        std::vector<std::string> joined_tables(tables.size());
        auto it = conds.begin();
        while (it != conds.end()) {
            std::shared_ptr<Plan> left , right;
            
            // 按 FROM 子句顺序确定外表（左）和内表（右）
            // 不依赖条件的 lhs/rhs 顺序，避免 ON t_b.col = t_a.col 导致顺序颠倒
            std::string lhs_tab = it->lhs_col.tab_name;
            std::string rhs_tab = it->rhs_col.tab_name;
            
            // 找 lhs_tab 和 rhs_tab 在 tables 中的位置
            int lhs_idx = -1, rhs_idx = -1;
            for (size_t i = 0; i < tables.size(); i++) {
                if (tables[i] == lhs_tab) lhs_idx = (int)i;
                if (tables[i] == rhs_tab) rhs_idx = (int)i;
            }
            
            // FROM 子句中位置靠前的作为外表（左），靠后的作为内表（右）
            bool need_swap = (lhs_idx >= 0 && rhs_idx >= 0 && lhs_idx > rhs_idx);
            
            if (need_swap) {
                // 条件 lhs 的表在 FROM 中靠后，交换左右子树顺序
                // 但不交换条件方向，保持与原始 SQL 一致
                left = pop_scan(scantbl, rhs_tab, joined_tables, table_scan_executors);
                right = pop_scan(scantbl, lhs_tab, joined_tables, table_scan_executors);
            } else {
                left = pop_scan(scantbl, lhs_tab, joined_tables, table_scan_executors);
                right = pop_scan(scantbl, rhs_tab, joined_tables, table_scan_executors);
            }
            
            std::vector<Condition> join_conds{*it};
            
            // 判断使用哪种join方式
            if(enable_nestedloop_join && enable_sortmerge_join) {
                table_join_executors = std::make_shared<JoinPlan>(T_NestLoop, std::move(left), std::move(right), join_conds);
            } else if(enable_nestedloop_join) {
                table_join_executors = std::make_shared<JoinPlan>(T_NestLoop, std::move(left), std::move(right), join_conds);
            } else if(enable_sortmerge_join) {
                table_join_executors = std::make_shared<JoinPlan>(T_SortMerge, std::move(left), std::move(right), join_conds);
            } else {
                throw RMDBError("No join executor selected!");
            }
            
            // 检查是否可以使用 INLJ
            if (auto jp = std::dynamic_pointer_cast<JoinPlan>(table_join_executors)) {
                check_index_join(jp);
            }

            it = conds.erase(it);
            break;
        }
        
        // 根据连接条件，生成第2-n层join
        it = conds.begin();
        while (it != conds.end()) {
            std::shared_ptr<Plan> left_need_to_join_executors = nullptr;
            std::shared_ptr<Plan> right_need_to_join_executors = nullptr;
            bool isneedreverse = false;
            
            if (std::find(joined_tables.begin(), joined_tables.end(), it->lhs_col.tab_name) == joined_tables.end()) {
                left_need_to_join_executors = pop_scan(scantbl, it->lhs_col.tab_name, joined_tables, table_scan_executors);
            }
            if (std::find(joined_tables.begin(), joined_tables.end(), it->rhs_col.tab_name) == joined_tables.end()) {
                right_need_to_join_executors = pop_scan(scantbl, it->rhs_col.tab_name, joined_tables, table_scan_executors);
                isneedreverse = true;
            } 

            if(left_need_to_join_executors != nullptr && right_need_to_join_executors != nullptr) {
                std::vector<Condition> join_conds{*it};
                std::shared_ptr<Plan> temp_join_executors = std::make_shared<JoinPlan>(T_NestLoop, 
                                                                    std::move(left_need_to_join_executors), 
                                                                    std::move(right_need_to_join_executors), 
                                                                    join_conds);
                table_join_executors = std::make_shared<JoinPlan>(T_NestLoop, std::move(temp_join_executors), 
                                                                    std::move(table_join_executors), 
                                                                    std::vector<Condition>());
            } else if(left_need_to_join_executors != nullptr || right_need_to_join_executors != nullptr) {
                if(isneedreverse) {
                    // 新表在右侧（rhs_col 所在表），条件方向不需要 swap
                    // 因为下面已有结果在左、新表在右，条件方向保持不变
                    left_need_to_join_executors = std::move(right_need_to_join_executors);
                }
                std::vector<Condition> join_conds{*it};
                // 已有结果作为外表（左），新表作为内表（右）—— 符合左深树规范
                table_join_executors = std::make_shared<JoinPlan>(T_NestLoop,
                                                                    std::move(table_join_executors),
                                                                    std::move(left_need_to_join_executors), join_conds);
                // 检查是否可以使用 INLJ
                if (auto jp = std::dynamic_pointer_cast<JoinPlan>(table_join_executors)) {
                    check_index_join(jp);
                }
            } else {
                // 条件无法直接下推，作为Join后的过滤条件
                push_conds(std::move(&(*it)), table_join_executors);
            }
            it = conds.erase(it);
        }
    } else {
        table_join_executors = table_scan_executors[0];
        scantbl[0] = 1;
    }

    // 连接剩余表（已有结果作为外表/左，新表作为内表/右）—— 符合左深树规范
    for (size_t i = 0; i < tables.size(); i++) {
        if(scantbl[i] == -1) {
            table_join_executors = std::make_shared<JoinPlan>(T_NestLoop,
                                                    std::move(table_join_executors),
                                                    std::move(table_scan_executors[i]),
                                                    std::vector<Condition>());
        }
    }

    return table_join_executors;
}


// 判断计划节点是否为聚合节点（普通聚合或索引聚合）
static bool is_aggregate_plan(const std::shared_ptr<Plan> &plan) {
    return std::dynamic_pointer_cast<AggregatePlan>(plan) != nullptr ||
           std::dynamic_pointer_cast<MinMaxIndexAggregatePlan>(plan) != nullptr ||
           std::dynamic_pointer_cast<CountIndexAggregatePlan>(plan) != nullptr;
}

// 生成排序计划：解析 ORDER BY 列（聚合输出按别名/列名匹配，否则按表列匹配），
// 构造 MultiSortPlan；单表 IndexScan 且排序列满足索引有序条件时，
// 把 ORDER BY/LIMIT 下推到扫描节点（index_ordered_），省略 Sort 算子
std::shared_ptr<Plan> Planner::generate_sort_plan(std::shared_ptr<Query> query, std::shared_ptr<Plan> plan)
{
    auto x = std::dynamic_pointer_cast<ast::SelectStmt>(query->parse);
    if(!x->has_sort) {
        return plan;
    }

    // 判断是否有聚合计划（sort 在 aggregate 之上）
    bool has_aggregate = is_aggregate_plan(plan);

    std::vector<TabCol> sort_tab_cols;
    std::vector<bool> sort_is_descs;

    for (const auto& order : x->orders) {
        const std::string& order_col_name = order->cols->col_name;
        const std::string& order_tab_name = order->cols->tab_name;
        bool is_desc = (order->orderby_dir == ast::OrderBy_DESC);

        TabCol found_col;
        if (has_aggregate) {
            // 在聚合输出列中查找：先按别名匹配，再按列名匹配
            bool found = false;
            for (size_t i = 0; i < query->cols.size(); i++) {
                const std::string& alias = (i < query->col_aliases.size()) ? query->col_aliases[i] : "";
                const std::string& col_name = query->cols[i].col_name;
                if ((!alias.empty() && alias == order_col_name) ||
                    col_name == order_col_name) {
                    found_col.tab_name = query->cols[i].tab_name;
                    found_col.col_name = (!alias.empty()) ? alias : col_name;
                    found = true;
                    break;
                }
            }
            if (!found) {
                found_col = {.tab_name = order_tab_name, .col_name = order_col_name};
            }
        } else {
            // 非聚合：从原始表列中查找
            std::vector<std::string> tables = query->tables;
            std::vector<ColMeta> all_cols;
            for (auto &sel_tab_name : tables) {
                const auto &sel_tab_cols = sm_manager_->db_.get_table(sel_tab_name).cols;
                all_cols.insert(all_cols.end(), sel_tab_cols.begin(), sel_tab_cols.end());
            }
            for (auto &col : all_cols) {
                if (col.name == order_col_name &&
                    (order_tab_name.empty() || col.tab_name == order_tab_name)) {
                    found_col = {.tab_name = col.tab_name, .col_name = col.name};
                    break;
                }
            }
        }
        sort_tab_cols.push_back(found_col);
        sort_is_descs.push_back(is_desc);
    }

    if (sort_tab_cols.empty()) {
        return plan;
    }

    // ORDER BY + LIMIT 下推到 IndexScan（  的
    // index_scan_satisfies_order + index_order_bys_/index_limit_ 下推）：
    // 单列排序 + 单表 IndexScan，且排序列是索引的一列、其前所有索引列均有等值
    // 条件时，索引序天然满足 ORDER BY —— 省略 Sort 算子，扫描器正/逆序直接有序
    // 输出；LIMIT 也一并下推（index_limit_ > 0 时扫描达到行数即短路）。
    // 典型场景：TPC-C OrderStatus 的 orders 查询 WHERE o_w_id=? AND o_d_id=? AND
    // o_c_id=? ORDER BY o_id DESC LIMIT 1 —— 索引 (o_w_id,o_d_id,o_id) 前缀等值、
    // o_id 恰为排序列，下推后逆序扫描第一个匹配 o_c_id 的行即返回，成本
    // O(该客户订单数) 而非 O(仓区订单数 ≈ 3 万行)。
    if (!has_aggregate && sort_tab_cols.size() == 1) {
        if (auto scan = std::dynamic_pointer_cast<ScanPlan>(plan)) {
            if (scan->tag == T_IndexScan) {
                const TabCol &oc = sort_tab_cols[0];
                if (oc.tab_name == scan->tab_name_) {
                    auto order_pos = std::find(scan->index_col_names_.begin(),
                                               scan->index_col_names_.end(), oc.col_name);
                    if (order_pos != scan->index_col_names_.end()) {
                        bool prefix_eq = true;
                        for (auto it = scan->index_col_names_.begin(); it != order_pos; ++it) {
                            bool eq = false;
                            for (const auto &cond : scan->conds_) {
                                if (cond.op == OP_EQ && cond.is_rhs_val &&
                                    cond.lhs_col.tab_name == scan->tab_name_ &&
                                    cond.lhs_col.col_name == *it) {
                                    eq = true;
                                    break;
                                }
                            }
                            if (!eq) { prefix_eq = false; break; }
                        }
                        if (prefix_eq) {
                            scan->index_ordered_ = true;
                            scan->index_order_col_ = oc;
                            scan->index_order_desc_ = sort_is_descs[0];
                            scan->index_limit_ = (x->limit > 0) ? x->limit : -1;
                            return plan;  // 跳过 MultiSortPlan；LIMIT 由 executor 短路
                        }
                    }
                }
            }
        }
    }

    return std::make_shared<MultiSortPlan>(std::move(plan), sort_tab_cols, sort_is_descs);
}


/**
 * @brief select plan 生成
 *
 * @param sel_cols select plan 选取的列
 * @param tab_names select plan 目标的表
 * @param conds select plan 选取条件
 */
std::shared_ptr<Plan> Planner::generate_select_plan(std::shared_ptr<Query> query, Context *context) {
    //逻辑优化
    query = logical_optimization(std::move(query), context);

    //物理优化
    auto sel_cols = query->cols;
    bool is_select_star = query->is_select_star;
    std::shared_ptr<Plan> plannerRoot = physical_optimization(query, context);
    
    // 检查计划树顶层是否已经包含聚合节点（直接或被 Sort/Limit 包裹）
    // 如果有聚合节点，AggregateExecutor 已经处理了投影，不需要再包裹 ProjectionPlan
    bool has_aggregate_at_top = false;
    if (is_aggregate_plan(plannerRoot)) {
        has_aggregate_at_top = true;
    } else if (auto sort_plan = std::dynamic_pointer_cast<SortPlan>(plannerRoot)) {
        if (is_aggregate_plan(sort_plan->subplan_)) {
            has_aggregate_at_top = true;
        }
    } else if (auto msort_plan = std::dynamic_pointer_cast<MultiSortPlan>(plannerRoot)) {
        if (is_aggregate_plan(msort_plan->subplan_)) {
            has_aggregate_at_top = true;
        }
    } else if (auto limit_plan = std::dynamic_pointer_cast<LimitPlan>(plannerRoot)) {
        // Limit 下面可能是 Aggregate 或 Sort(Aggregate)
        auto sub = limit_plan->subplan_;
        if (is_aggregate_plan(sub)) {
            has_aggregate_at_top = true;
        } else if (auto msub = std::dynamic_pointer_cast<MultiSortPlan>(sub)) {
            if (is_aggregate_plan(msub->subplan_)) {
                has_aggregate_at_top = true;
            }
        } else if (auto ssub = std::dynamic_pointer_cast<SortPlan>(sub)) {
            if (is_aggregate_plan(ssub->subplan_)) {
                has_aggregate_at_top = true;
            }
        }
    }
    
    if (!has_aggregate_at_top) {
        if (!is_select_star) {
            // 非 SELECT *：应用投影下推优化（给 Join 子树加 Project）
            plannerRoot = apply_projection_pushdown(plannerRoot, sel_cols);
        }
        // SELECT * 时不做投影下推，Join 子树直接连接 Scan/Filter
        
        // 确保顶层是投影节点
        auto proj = std::make_shared<ProjectionPlan>(T_Projection, std::move(plannerRoot), 
                                                            std::move(sel_cols));
        // SELECT * 时标记显示为 [*]
        proj->show_star_ = is_select_star;
        plannerRoot = proj;
    }

    return plannerRoot;
}

// 投影下推实现：穿透 Sort/MultiSort/Limit 包裹层，找到底层 Join 并下推
std::shared_ptr<Plan> Planner::apply_projection_pushdown(std::shared_ptr<Plan> plan, const std::vector<TabCol>& required_cols) {
    // 穿透 MultiSortPlan
    if (auto msort_plan = std::dynamic_pointer_cast<MultiSortPlan>(plan)) {
        msort_plan->subplan_ = apply_projection_pushdown(msort_plan->subplan_, required_cols);
        return plan;
    }
    // 穿透 SortPlan
    if (auto sort_plan = std::dynamic_pointer_cast<SortPlan>(plan)) {
        sort_plan->subplan_ = apply_projection_pushdown(sort_plan->subplan_, required_cols);
        return plan;
    }
    // 穿透 LimitPlan
    if (auto limit_plan = std::dynamic_pointer_cast<LimitPlan>(plan)) {
        limit_plan->subplan_ = apply_projection_pushdown(limit_plan->subplan_, required_cols);
        return plan;
    }

    if (auto join_plan = std::dynamic_pointer_cast<JoinPlan>(plan)) {
        // 收集左右子树需要的列
        std::vector<TabCol> left_cols, right_cols;
        std::set<std::string> left_tables, right_tables;
        
        // 获取左右子树的表名
        collect_table_names_from_plan(join_plan->left_, left_tables);
        collect_table_names_from_plan(join_plan->right_, right_tables);
        
        // 分配所需列到左右子树
        for (const auto& col : required_cols) {
            if (left_tables.count(col.tab_name)) {
                left_cols.push_back(col);
            }
            if (right_tables.count(col.tab_name)) {
                right_cols.push_back(col);
            }
        }
        
        // 添加当前层 join 条件中使用的列（必须在子树中保留）
        for (const auto& cond : join_plan->conds_) {
            if (left_tables.count(cond.lhs_col.tab_name)) {
                left_cols.push_back(cond.lhs_col);
            }
            if (!cond.is_rhs_val && left_tables.count(cond.rhs_col.tab_name)) {
                left_cols.push_back(cond.rhs_col);
            }
            if (right_tables.count(cond.lhs_col.tab_name)) {
                right_cols.push_back(cond.lhs_col);
            }
            if (!cond.is_rhs_val && right_tables.count(cond.rhs_col.tab_name)) {
                right_cols.push_back(cond.rhs_col);
            }
        }
        
        // 去重
        remove_duplicate_cols(left_cols);
        remove_duplicate_cols(right_cols);
        
        // 递归处理左子树
        if (!left_cols.empty()) {
            auto left_inner = apply_projection_pushdown(join_plan->left_, left_cols);
            if (std::dynamic_pointer_cast<JoinPlan>(left_inner)) {
                join_plan->left_ = left_inner;
            } else {
                join_plan->left_ = std::make_shared<ProjectionPlan>(T_Projection, left_inner, left_cols);
            }
        }
        
        // 递归处理右子树
        if (!right_cols.empty()) {
            auto right_inner = apply_projection_pushdown(join_plan->right_, right_cols);
            if (std::dynamic_pointer_cast<JoinPlan>(right_inner)) {
                join_plan->right_ = right_inner;
            } else {
                join_plan->right_ = std::make_shared<ProjectionPlan>(T_Projection, right_inner, right_cols);
            }
        }
        
        return join_plan;
    }
    
    // 非 Join 节点直接返回（FilterPlan / ScanPlan 叶子节点）
    return plan;
}

// 收集计划树涉及的全部表名（穿透 Filter/Project 至 Scan/Join 叶子节点）
void Planner::collect_table_names_from_plan(std::shared_ptr<Plan> plan, std::set<std::string>& tables) {
    if (auto scan_plan = std::dynamic_pointer_cast<ScanPlan>(plan)) {
        tables.insert(scan_plan->tab_name_);
    } else if (auto join_plan = std::dynamic_pointer_cast<JoinPlan>(plan)) {
        collect_table_names_from_plan(join_plan->left_, tables);
        collect_table_names_from_plan(join_plan->right_, tables);
    } else if (auto filter_plan = std::dynamic_pointer_cast<FilterPlan>(plan)) {
        // 谓词下推后单表节点结构为 FilterPlan → ScanPlan，需要穿透识别
        collect_table_names_from_plan(filter_plan->subplan_, tables);
    } else if (auto proj_plan = std::dynamic_pointer_cast<ProjectionPlan>(plan)) {
        // 投影下推后可能有 ProjectionPlan → FilterPlan → ScanPlan，同样需要穿透
        collect_table_names_from_plan(proj_plan->subplan_, tables);
    }
}

// 按 "表名.列名" 组合键去重列列表（保序，就地修改）
void Planner::remove_duplicate_cols(std::vector<TabCol>& cols) {
    std::set<std::string> seen;
    auto it = cols.begin();
    while (it != cols.end()) {
        std::string key = it->tab_name + "." + it->col_name;
        if (seen.count(key)) {
            it = cols.erase(it);
        } else {
            seen.insert(key);
            ++it;
        }
    }
}

// 统计计划树的列总数（ScanPlan 直接返回列数；JoinPlan 递归累加左右子树）
size_t Planner::get_all_cols_count(std::shared_ptr<Plan> plan) {
    if (auto scan_plan = std::dynamic_pointer_cast<ScanPlan>(plan)) {
        return scan_plan->cols_.size();
    } else if (auto join_plan = std::dynamic_pointer_cast<JoinPlan>(plan)) {
        return get_all_cols_count(join_plan->left_) + get_all_cols_count(join_plan->right_);
    }
    return 0;
}

/**
 * SELECT * 时的投影下推：给 JOIN 子树的每个叶子节点添加包含所有列的 Project 节点。
 * 这样 EXPLAIN ANALYZE 输出才能正确显示中间层 Project(columns=[*]) 节点。
 */
std::shared_ptr<Plan> Planner::apply_projection_pushdown_star(std::shared_ptr<Plan> plan) {
    // 穿透包裹层
    if (auto msort_plan = std::dynamic_pointer_cast<MultiSortPlan>(plan)) {
        msort_plan->subplan_ = apply_projection_pushdown_star(msort_plan->subplan_);
        return plan;
    }
    if (auto sort_plan = std::dynamic_pointer_cast<SortPlan>(plan)) {
        sort_plan->subplan_ = apply_projection_pushdown_star(sort_plan->subplan_);
        return plan;
    }
    if (auto limit_plan = std::dynamic_pointer_cast<LimitPlan>(plan)) {
        limit_plan->subplan_ = apply_projection_pushdown_star(limit_plan->subplan_);
        return plan;
    }

    if (auto join_plan = std::dynamic_pointer_cast<JoinPlan>(plan)) {
        // 递归处理左子树
        auto left_inner = apply_projection_pushdown_star(join_plan->left_);
        if (!std::dynamic_pointer_cast<JoinPlan>(left_inner) &&
            !std::dynamic_pointer_cast<ProjectionPlan>(left_inner)) {
            // 叶子节点（ScanPlan 或 FilterPlan），获取其所有列，构建 SELECT * 的 ProjectionPlan
            std::set<std::string> left_tables;
            collect_table_names_from_plan(left_inner, left_tables);
            std::vector<TabCol> left_all_cols;
            for (const auto& tab : left_tables) {
                const auto& tab_cols = sm_manager_->db_.get_table(tab).cols;
                for (const auto& col : tab_cols) {
                    left_all_cols.push_back({.tab_name = tab, .col_name = col.name});
                }
            }
            if (!left_all_cols.empty()) {
                auto left_proj = std::make_shared<ProjectionPlan>(T_Projection, left_inner, left_all_cols);
                left_proj->show_star_ = true;
                join_plan->left_ = left_proj;
            } else {
                join_plan->left_ = left_inner;
            }
        } else {
            join_plan->left_ = left_inner;
        }

        // 递归处理右子树
        auto right_inner = apply_projection_pushdown_star(join_plan->right_);
        if (!std::dynamic_pointer_cast<JoinPlan>(right_inner) &&
            !std::dynamic_pointer_cast<ProjectionPlan>(right_inner)) {
            std::set<std::string> right_tables;
            collect_table_names_from_plan(right_inner, right_tables);
            std::vector<TabCol> right_all_cols;
            for (const auto& tab : right_tables) {
                const auto& tab_cols = sm_manager_->db_.get_table(tab).cols;
                for (const auto& col : tab_cols) {
                    right_all_cols.push_back({.tab_name = tab, .col_name = col.name});
                }
            }
            if (!right_all_cols.empty()) {
                auto right_proj = std::make_shared<ProjectionPlan>(T_Projection, right_inner, right_all_cols);
                right_proj->show_star_ = true;
                join_plan->right_ = right_proj;
            } else {
                join_plan->right_ = right_inner;
            }
        } else {
            join_plan->right_ = right_inner;
        }

        return join_plan;
    }

    // 非 Join 节点直接返回
    return plan;
}

// 生成DDL语句和DML语句的查询执行计划
std::shared_ptr<Plan> Planner::do_planner(std::shared_ptr<Query> query, Context *context)
{
    std::shared_ptr<Plan> plannerRoot;
    if (auto x = std::dynamic_pointer_cast<ast::CreateTable>(query->parse)) {
        // create table;
        std::vector<ColDef> col_defs;
        for (auto &field : x->fields) {
            if (auto sv_col_def = std::dynamic_pointer_cast<ast::ColDef>(field)) {
                ColDef col_def = {.name = sv_col_def->col_name,
                                  .type = interp_sv_type(sv_col_def->type_len->type),
                                  .len = sv_col_def->type_len->len};
                col_defs.push_back(col_def);
            } else {
                throw InternalError("Unexpected field type");
            }
        }
        plannerRoot = std::make_shared<DDLPlan>(T_CreateTable, x->tab_name, std::vector<std::string>(), col_defs);
    } else if (auto x = std::dynamic_pointer_cast<ast::DropTable>(query->parse)) {
        // drop table;
        plannerRoot = std::make_shared<DDLPlan>(T_DropTable, x->tab_name, std::vector<std::string>(), std::vector<ColDef>());
    } else if (auto x = std::dynamic_pointer_cast<ast::CreateIndex>(query->parse)) {
        // create index;
        plannerRoot = std::make_shared<DDLPlan>(T_CreateIndex, x->tab_name, x->col_names, std::vector<ColDef>());
    } else if (auto x = std::dynamic_pointer_cast<ast::DropIndex>(query->parse)) {
        // drop index
        plannerRoot = std::make_shared<DDLPlan>(T_DropIndex, x->tab_name, x->col_names, std::vector<ColDef>());
    } else if (auto x = std::dynamic_pointer_cast<ast::InsertStmt>(query->parse)) {
        // insert;
        plannerRoot = std::make_shared<DMLPlan>(T_Insert, std::shared_ptr<Plan>(),  x->tab_name,  
                                                    query->values, std::vector<Condition>(), std::vector<SetClause>());
    } else if (auto x = std::dynamic_pointer_cast<ast::DeleteStmt>(query->parse)) {
        // delete;
        // 生成表扫描方式
        std::shared_ptr<Plan> table_scan_executors;
        // 只有一张表，不需要进行物理优化了
        // int index_no = get_indexNo(x->tab_name, query->conds);
        std::vector<std::string> index_col_names;
        bool index_exist = get_index_cols(x->tab_name, query->conds, index_col_names);
        
        if (index_exist == false) {  // 该表没有索引
            index_col_names.clear();
            table_scan_executors = 
                std::make_shared<ScanPlan>(T_SeqScan, sm_manager_, x->tab_name, query->conds, index_col_names);
        } else {  // 存在索引
            table_scan_executors =
                std::make_shared<ScanPlan>(T_IndexScan, sm_manager_, x->tab_name, query->conds, index_col_names);
        }

        plannerRoot = std::make_shared<DMLPlan>(T_Delete, table_scan_executors, x->tab_name,  
                                                std::vector<Value>(), query->conds, std::vector<SetClause>());
    } else if (auto x = std::dynamic_pointer_cast<ast::UpdateStmt>(query->parse)) {
        // update;
        // 生成表扫描方式
        std::shared_ptr<Plan> table_scan_executors;
        // 只有一张表，不需要进行物理优化了
        // int index_no = get_indexNo(x->tab_name, query->conds);
        std::vector<std::string> index_col_names;
        bool index_exist = get_index_cols(x->tab_name, query->conds, index_col_names);

        if (index_exist == false) {  // 该表没有索引
        index_col_names.clear();
            table_scan_executors = 
                std::make_shared<ScanPlan>(T_SeqScan, sm_manager_, x->tab_name, query->conds, index_col_names);
        } else {  // 存在索引
            table_scan_executors =
                std::make_shared<ScanPlan>(T_IndexScan, sm_manager_, x->tab_name, query->conds, index_col_names);
        }
        plannerRoot = std::make_shared<DMLPlan>(T_Update, table_scan_executors, x->tab_name,
                                                     std::vector<Value>(), query->conds, 
                                                     query->set_clauses);
    } else if (auto x = std::dynamic_pointer_cast<ast::SelectStmt>(query->parse)) {

        std::shared_ptr<plannerInfo> root = std::make_shared<plannerInfo>(x);
        // 生成select语句的查询执行计划
        std::shared_ptr<Plan> projection = generate_select_plan(std::move(query), context);
        plannerRoot = std::make_shared<DMLPlan>(T_select, projection, std::string(), std::vector<Value>(),
                                                    std::vector<Condition>(), std::vector<SetClause>());
    } else if (auto x = std::dynamic_pointer_cast<ast::UnionStmt>(query->parse)) {
        // 处理 UNION 语句
        plannerRoot = generate_union_plan(x, context);
    } else if (auto x = std::dynamic_pointer_cast<ast::ExplainStmt>(query->parse)) {
        // Handle EXPLAIN [ANALYZE] SELECT
        // Create a temporary query with the inner select statement
        std::shared_ptr<Query> inner_query = std::make_shared<Query>();
        inner_query->parse = x->sel_stmt;
        inner_query->tables = query->tables;
        inner_query->cols = query->cols;
        inner_query->conds = query->conds;
        inner_query->values = query->values;
        inner_query->set_clauses = query->set_clauses;
        inner_query->table_to_alias = query->table_to_alias;  // 传递别名映射
        inner_query->is_select_star = query->is_select_star;  // 传递 SELECT * 标志
        
        // Generate the plan for the inner query
        std::shared_ptr<Plan> inner_plan = generate_select_plan(std::move(inner_query), context);
        
        // Wrap it in an ExplainPlan with alias mapping
        plannerRoot = std::make_shared<ExplainPlan>(x->analyze, std::move(inner_plan), query->table_to_alias);
    } else if (auto x = std::dynamic_pointer_cast<ast::ShowIndex>(query->parse)) {
        // show index
        plannerRoot = std::make_shared<OtherPlan>(T_ShowIndex, x->tab_name);
    } else {
        throw InternalError("Unexpected AST root");
    }
    return plannerRoot;
}


/**
 * @brief 生成 UNION 计划
 * 
 * 1. 对每个分支 SELECT 语句分别生成执行计划
 * 2. 校验列数一致性和类型兼容性
 * 3. 计算统一的输出列元信息（类型提升）
 * 4. 如果有 ORDER BY，在 Union 上层包裹 Sort 计划
 */
std::shared_ptr<Plan> Planner::generate_union_plan(std::shared_ptr<ast::UnionStmt> union_stmt, Context *context)
{
    auto& select_stmts = union_stmt->select_stmts;
    
    if (select_stmts.size() < 2) {
        throw InternalError("UNION requires at least 2 SELECT statements");
    }
    
    // 为每个分支 SELECT 生成查询计划
    std::vector<std::shared_ptr<Plan>> subplans;
    std::vector<std::vector<ColMeta>> all_cols_info;  // 每个分支的列信息
    
    for (size_t i = 0; i < select_stmts.size(); i++) {
        auto& sel_stmt = select_stmts[i];
        
        // 创建 Query 对象
        std::shared_ptr<Query> sub_query = std::make_shared<Query>();
        sub_query->parse = sel_stmt;
        sub_query->tables = sel_stmt->tabs;
        
        // 验证表是否存在
        for (auto& tab_name : sub_query->tables) {
            if (!sm_manager_->db_.is_table(tab_name)) {
                throw TableNotFoundError(tab_name);
            }
        }
        
        // 获取所有列
        std::vector<ColMeta> all_cols;
        for (auto& tab_name : sub_query->tables) {
            const auto& tab_cols = sm_manager_->db_.get_table(tab_name).cols;
            all_cols.insert(all_cols.end(), tab_cols.begin(), tab_cols.end());
        }
        
        // 处理 select_list
        if (sel_stmt->select_list.empty()) {
            // SELECT *
            sub_query->is_select_star = true;
            for (auto& col : all_cols) {
                TabCol sel_col = {.tab_name = col.tab_name, .col_name = col.name};
                sub_query->cols.push_back(sel_col);
                sub_query->agg_types.push_back(AGG_COL);
                sub_query->col_aliases.push_back("");
            }
        } else {
            for (auto& bound_expr : sel_stmt->select_list) {
                TabCol sel_col = {.tab_name = bound_expr->col->tab_name, .col_name = bound_expr->col->col_name};
                
                // 解析别名
                if (!sel_col.tab_name.empty()) {
                    if (sel_stmt->tab_aliases.count(sel_col.tab_name)) {
                        sel_col.tab_name = sel_stmt->tab_aliases[sel_col.tab_name];
                    }
                }
                
                // 如果是普通列，查找并验证列存在
                if (bound_expr->type == AGG_COL || 
                    (bound_expr->type == AGG_COUNT && !sel_col.col_name.empty())) {
                    // 查找列
                    bool found = false;
                    for (auto& col : all_cols) {
                        if (sel_col.col_name == col.name && 
                            (sel_col.tab_name.empty() || sel_col.tab_name == col.tab_name)) {
                            sel_col.tab_name = col.tab_name;
                            found = true;
                            break;
                        }
                    }
                    if (!found) {
                        throw ColumnNotFoundError(sel_col.tab_name + "." + sel_col.col_name);
                    }
                }
                
                sub_query->cols.push_back(sel_col);
                sub_query->agg_types.push_back(bound_expr->type);
                sub_query->col_aliases.push_back(bound_expr->alias);
            }
        }
        
        // 处理 WHERE 条件
        // 简单处理：将 BinaryExpr 转换为 Condition
        for (auto& cond_expr : sel_stmt->conds) {
            Condition cond;
            cond.lhs_col = {.tab_name = cond_expr->lhs->tab_name, .col_name = cond_expr->lhs->col_name};
            cond.op = static_cast<CompOp>(cond_expr->op);
            
            if (auto rhs_val = std::dynamic_pointer_cast<ast::IntLit>(cond_expr->rhs)) {
                cond.is_rhs_val = true;
                cond.rhs_val.set_int(rhs_val->val);
                cond.rhs_val.init_raw(sizeof(int));
            } else if (auto rhs_val = std::dynamic_pointer_cast<ast::FloatLit>(cond_expr->rhs)) {
                cond.is_rhs_val = true;
                cond.rhs_val.set_float(rhs_val->val);
                cond.rhs_val.init_raw(sizeof(float));
            } else if (auto rhs_val = std::dynamic_pointer_cast<ast::StringLit>(cond_expr->rhs)) {
                cond.is_rhs_val = true;
                cond.rhs_val.set_str(rhs_val->val);
                cond.rhs_val.init_raw(rhs_val->val.size());
            } else if (auto rhs_col = std::dynamic_pointer_cast<ast::Col>(cond_expr->rhs)) {
                cond.is_rhs_val = false;
                cond.rhs_col = {.tab_name = rhs_col->tab_name, .col_name = rhs_col->col_name};
            }
            
            // 解析别名
            if (!cond.lhs_col.tab_name.empty() && sel_stmt->tab_aliases.count(cond.lhs_col.tab_name)) {
                cond.lhs_col.tab_name = sel_stmt->tab_aliases[cond.lhs_col.tab_name];
            }
            if (!cond.is_rhs_val && !cond.rhs_col.tab_name.empty() && sel_stmt->tab_aliases.count(cond.rhs_col.tab_name)) {
                cond.rhs_col.tab_name = sel_stmt->tab_aliases[cond.rhs_col.tab_name];
            }
            
            sub_query->conds.push_back(cond);
        }
        
        // 生成子计划
        std::shared_ptr<Plan> sub_plan = generate_select_plan(std::move(sub_query), context);
        subplans.push_back(sub_plan);
        
        // 收集该分支的列信息
        // 从计划中提取列信息
        std::vector<ColMeta> branch_cols = get_plan_output_cols(sub_plan);
        all_cols_info.push_back(branch_cols);
    }
    
    // 校验列数一致性
    size_t col_count = all_cols_info[0].size();
    for (size_t i = 1; i < all_cols_info.size(); i++) {
        if (all_cols_info[i].size() != col_count) {
            throw RMDBError("UNION queries must have the same number of columns");
        }
    }
    
    // 校验类型兼容性并计算统一的输出列
    std::vector<ColMeta> output_cols;
    size_t output_offset = 0;
    
    for (size_t col_idx = 0; col_idx < col_count; col_idx++) {
        ColMeta unified_col = all_cols_info[0][col_idx];
        unified_col.offset = output_offset;
        
        for (size_t branch_idx = 1; branch_idx < all_cols_info.size(); branch_idx++) {
            const auto& branch_col = all_cols_info[branch_idx][col_idx];
            
            // 类型兼容性检查和提升
            if (unified_col.type == branch_col.type) {
                // 同类型：CHAR 取较大长度
                if (unified_col.type == TYPE_STRING) {
                    unified_col.len = std::max(unified_col.len, branch_col.len);
                }
            } else if ((unified_col.type == TYPE_INT && branch_col.type == TYPE_FLOAT) ||
                       (unified_col.type == TYPE_FLOAT && branch_col.type == TYPE_INT)) {
                // INT + FLOAT => FLOAT
                unified_col.type = TYPE_FLOAT;
                unified_col.len = sizeof(float);
            } else {
                // 不兼容的类型
                throw RMDBError("UNION types " + coltype2str(unified_col.type) + 
                               " and " + coltype2str(branch_col.type) + " cannot be matched");
            }
        }
        
        unified_col.offset = output_offset;
        output_offset += unified_col.len;
        output_cols.push_back(unified_col);
    }
    
    size_t output_len = output_offset;
    
    // 创建 UnionPlan
    std::shared_ptr<Plan> union_plan = std::make_shared<UnionPlan>(
        std::move(subplans), output_cols, output_len);
    
    // 如果有 ORDER BY，包裹排序计划
    if (union_stmt->has_sort && !union_stmt->orders.empty()) {
        std::vector<TabCol> sort_tab_cols;
        std::vector<bool> is_descs;
        
        for (auto& order : union_stmt->orders) {
            std::string sort_col_name = order->cols->col_name;
            
            // 在输出列中查找排序列
            bool found = false;
            TabCol sort_tab_col;
            for (auto& col : output_cols) {
                if (col.name == sort_col_name) {
                    sort_tab_col = {.tab_name = col.tab_name, .col_name = col.name};
                    found = true;
                    break;
                }
            }
            
            if (!found) {
                throw RMDBError("ORDER BY column '" + sort_col_name + "' not found in UNION output");
            }
            
            sort_tab_cols.push_back(sort_tab_col);
            is_descs.push_back(order->orderby_dir == ast::OrderBy_DESC);
        }
        
        if (sort_tab_cols.size() == 1) {
            // 单列排序使用原有的 SortPlan
            union_plan = std::make_shared<SortPlan>(T_Sort, std::move(union_plan), 
                                                     sort_tab_cols[0], is_descs[0]);
        } else {
            // 多列排序使用 MultiSortPlan
            union_plan = std::make_shared<MultiSortPlan>(std::move(union_plan), 
                                                          sort_tab_cols, is_descs);
        }
    }
    
    // 包裹为 DMLPlan
    return std::make_shared<DMLPlan>(T_select, std::move(union_plan), std::string(), 
                                     std::vector<Value>(), std::vector<Condition>(), std::vector<SetClause>());
}

/**
 * @brief 从计划树中提取输出列的元信息
 */
std::vector<ColMeta> Planner::get_plan_output_cols(std::shared_ptr<Plan> plan)
{
    if (auto proj_plan = std::dynamic_pointer_cast<ProjectionPlan>(plan)) {
        // ProjectionPlan 需要从子计划获取完整列信息，然后按 sel_cols 投影
        auto sub_cols = get_plan_output_cols(proj_plan->subplan_);
        std::vector<ColMeta> result;
        for (auto& sel_col : proj_plan->sel_cols_) {
            for (auto& col : sub_cols) {
                if (col.name == sel_col.col_name && 
                    (sel_col.tab_name.empty() || col.tab_name == sel_col.tab_name)) {
                    ColMeta out_col = col;
                    result.push_back(out_col);
                    break;
                }
            }
        }
        // 重新计算 offset
        size_t offset = 0;
        for (auto& col : result) {
            col.offset = offset;
            offset += col.len;
        }
        return result;
    } else if (auto scan_plan = std::dynamic_pointer_cast<ScanPlan>(plan)) {
        return scan_plan->cols_;
    } else if (auto sort_plan = std::dynamic_pointer_cast<SortPlan>(plan)) {
        return get_plan_output_cols(sort_plan->subplan_);
    } else if (auto msort_plan = std::dynamic_pointer_cast<MultiSortPlan>(plan)) {
        return get_plan_output_cols(msort_plan->subplan_);
    } else if (auto filter_plan = std::dynamic_pointer_cast<FilterPlan>(plan)) {
        return get_plan_output_cols(filter_plan->subplan_);
    } else if (auto limit_plan = std::dynamic_pointer_cast<LimitPlan>(plan)) {
        return get_plan_output_cols(limit_plan->subplan_);
    } else if (auto agg_plan = std::dynamic_pointer_cast<AggregatePlan>(plan)) {
        // 聚合计划的输出列
        std::vector<ColMeta> result;
        auto sub_cols = get_plan_output_cols(agg_plan->subplan_);
        size_t offset = 0;
        for (size_t i = 0; i < agg_plan->sel_cols_.size(); i++) {
            auto& sel_col = agg_plan->sel_cols_[i];
            ColMeta col;
            col.tab_name = sel_col.tab_name;
            col.name = sel_col.col_name;
            
            // 查找原始列
            for (auto& sc : sub_cols) {
                if (sc.name == sel_col.col_name && 
                    (sel_col.tab_name.empty() || sc.tab_name == sel_col.tab_name)) {
                    col.type = sc.type;
                    col.len = sc.len;
                    break;
                }
            }
            
            // COUNT 返回 INT
            if (agg_plan->agg_types_[i] == AGG_COUNT) {
                col.type = TYPE_INT;
                col.len = sizeof(int);
            }
            // AVG/SUM of INT -> FLOAT
            else if ((agg_plan->agg_types_[i] == AGG_AVG || agg_plan->agg_types_[i] == AGG_SUM) 
                     && col.type == TYPE_INT) {
                col.type = TYPE_FLOAT;
                col.len = sizeof(float);
            }
            
            col.offset = offset;
            offset += col.len;
            result.push_back(col);
        }
        return result;
    } else if (auto join_plan = std::dynamic_pointer_cast<JoinPlan>(plan)) {
        auto left_cols = get_plan_output_cols(join_plan->left_);
        auto right_cols = get_plan_output_cols(join_plan->right_);
        
        std::vector<ColMeta> result;
        size_t offset = 0;
        for (auto& col : left_cols) {
            col.offset = offset;
            offset += col.len;
            result.push_back(col);
        }
        for (auto& col : right_cols) {
            col.offset = offset;
            offset += col.len;
            result.push_back(col);
        }
        return result;
    }
    
    return {};
}


/**
 * 检查 JoinPlan 是否可以使用索引嵌套循环连接 (INLJ)
 * 如果右表连接列上有索引，将右表标记为 IndexScan 并设置 INLJ 标记
 */
void Planner::check_index_join(std::shared_ptr<JoinPlan> join_plan)
{
    // 获取右表的表名
    std::string right_tab_name;
    std::shared_ptr<ScanPlan> right_scan;
    
    // 右表可能被 ProjectionPlan 或 FilterPlan 包裹
    auto right_plan = join_plan->right_;
    if (auto proj = std::dynamic_pointer_cast<ProjectionPlan>(right_plan)) {
        right_plan = proj->subplan_;
    }
    if (auto filter = std::dynamic_pointer_cast<FilterPlan>(right_plan)) {
        right_plan = filter->subplan_;
    }
    right_scan = std::dynamic_pointer_cast<ScanPlan>(right_plan);
    
    if (!right_scan) return;  // 右表不是简单的 Scan
    
    right_tab_name = right_scan->tab_name_;
    TabMeta& tab = sm_manager_->db_.get_table(right_tab_name);

    // 收集右表(内表)上的等值常量条件： col_name -> 是否为 OP_EQ 常量。
    // 这些条件既可能用于填充索引前缀（如 s_w_id=$1），也可能是残余过滤。
    // right_scan->conds_ 是下推到右表扫描的全部条件（含常量与非索引列过滤）。
    std::set<std::string> eq_const_cols;
    for (const auto& c : right_scan->conds_) {
        if (c.is_rhs_val && c.op == OP_EQ && c.lhs_col.tab_name == right_tab_name) {
            eq_const_cols.insert(c.lhs_col.col_name);
        }
    }
    // 方案 A（NewOrder JOIN 超时修复）：连接键（列-列等值）也能绑定索引前缀列。
    // INLJ 执行器（find_right_matches 步骤 2）会用连接条件中左表侧的值填充右表
    // 对应索引列，与等值常量填充等价。若不扩展，orders⋈order_line 这类"复合键全部
    // 来自连接条件（o_w_id=ol_w_id AND o_d_id=ol_d_id AND o_id=ol_o_id）"的 JOIN
    // 因前缀无常量绑定而回退朴素 NLJ，内表百万行被外表每行重复全扫 → 60s 超时。
    std::set<std::string> bound_cols = eq_const_cols;
    for (const auto& cond : join_plan->conds_) {
        if (cond.is_rhs_val || cond.op != OP_EQ) continue;
        if (cond.lhs_col.tab_name == right_tab_name) bound_cols.insert(cond.lhs_col.col_name);
        if (cond.rhs_col.tab_name == right_tab_name) bound_cols.insert(cond.rhs_col.col_name);
    }

    // 遍历连接条件，找出连接列（列-列等值）
    for (const auto& cond : join_plan->conds_) {
        if (cond.is_rhs_val) continue;  // 只处理列-列条件
        if (cond.op != OP_EQ) continue;  // 只处理等值连接
        
        std::string join_col_name;
        if (cond.rhs_col.tab_name == right_tab_name) {
            join_col_name = cond.rhs_col.col_name;
        } else if (cond.lhs_col.tab_name == right_tab_name) {
            join_col_name = cond.lhs_col.col_name;
        } else {
            continue;
        }
        
        // 检查右表是否有可用索引：连接列必须是索引的【最后一列】，且第 0..k-1
        // 列都被等值常量条件绑定。这样 "常量前缀 + 连接键" 恰好覆盖整个索引，
        // 构造出的是【完整键】——本项目 ix_compare 始终按全部索引列比较，只有
        // 完整键才能做正确的等值点查（部分键会退化成"尾列==0"的错误匹配）。
        // 不满足则不启用 INLJ，回退到普通 NLJ（较慢但结果正确），杜绝回归。
        for (const auto& index_meta : tab.indexes) {
            int join_pos = -1;
            for (size_t i = 0; i < index_meta.cols.size(); ++i) {
                if (index_meta.cols[i].name == join_col_name) { join_pos = (int)i; break; }
            }
            if (join_pos < 0) continue;  // 连接列不在此索引中
            // 连接列允许不在末列（join_pos 之后可仍有索引列）：INLJ 执行器会用
            // "绑定的前缀列 + 0 填充尾列"做 lower/upper_bound 前缀范围扫描
            // （find_right_matches 步骤 3/4），等价于按前缀等值定位后扫描该前缀
            // 全部条目再施加残余过滤。这是 orders⋈order_line（赛题索引 4 列
            // (ol_w_id,ol_d_id,ol_o_id,ol_number)，连接键仅覆盖前 3 列）走 INLJ 的
            // 必要条件；此前强制"连接列必须是末列"使此类 JOIN 回退朴素 NLJ，
            // 内表百万行被外表每行重复全扫 → NewOrder 60s 超时。

            // 校验 join_pos 之前的每一列都被绑定（等值常量 或 连接键，见 bound_cols）
            bool prefix_ok = true;
            for (int i = 0; i < join_pos; ++i) {
                if (bound_cols.count(index_meta.cols[i].name) == 0) {
                    prefix_ok = false;
                    break;
                }
            }
            if (!prefix_ok) continue;  // 前缀不完整，此索引不能用于 INLJ

            // 命中：切换为 INLJ
            std::vector<std::string> idx_col_names;
            for (const auto& col : index_meta.cols) {
                idx_col_names.push_back(col.name);
            }

            right_scan->tag = T_IndexScan;
            right_scan->index_col_names_ = idx_col_names;

            join_plan->use_index_join_ = true;
            join_plan->right_tab_name_ = right_tab_name;
            join_plan->index_col_names_ = idx_col_names;
            // 把右表下推条件交给 INLJ 执行器：用于填充索引前缀常量列，
            // 并对匹配行施加残余过滤（非索引列，如 s_quantity<$5）。
            join_plan->right_conds_ = right_scan->conds_;

            return;  // 找到一个就够了
        }
    }
}
