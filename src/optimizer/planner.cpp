/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#include "planner.h"

#include <memory>
#include <map>
#include <set>
#include <algorithm>
#include <functional>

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
        if (it->is_like_ || it->is_null_ || it->is_not_null_) {
            // 扩展谓词（LIKE/IS NULL/IS NOT NULL）：右侧既非列也非常量值，
            // 按左侧表名归属即可
            if (tab_names.compare(it->lhs_col.tab_name) == 0) {
                solved_conds.emplace_back(std::move(*it));
                it = conds.erase(it);
            } else {
                ++it;
            }
            continue;
        }
        if ((tab_names.compare(it->lhs_col.tab_name) == 0 && it->is_rhs_val) || (it->lhs_col.tab_name.compare(it->rhs_col.tab_name) == 0)) {
            solved_conds.emplace_back(std::move(*it));
            it = conds.erase(it);
        } else {
            it++;
        }
    }
    return solved_conds;
}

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

    std::vector<Condition> single_table_conds;  // 单表谓词（可下推到叶节点）
    std::vector<Condition> join_conds;           // 跨表连接谓词

    for (auto& cond : query->conds) {
        // 扩展谓词（LIKE/IS NULL/IS NOT NULL）与常量比较条件都是单表条件，
        // 不能因 rhs_col 为空/无值而被误判为连接条件（否则条件会在单表查询中丢失）
        bool is_single_table = cond.is_like_ || cond.is_null_ || cond.is_not_null_ ||
                               cond.is_rhs_val ||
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

std::shared_ptr<Plan> Planner::physical_optimization(std::shared_ptr<Query> query, Context *context)
{
    // 提取子查询条件（WHERE IN / EXISTS），改写为 SemiJoin/AntiJoin（复用模块 2）
    std::vector<Condition> subquery_conds = extract_subquery_conds(query);

    std::shared_ptr<Plan> plan = make_one_rel(query);

    // 子查询 SemiJoin/AntiJoin：包在主计划之上（右子树为子查询计划）
    for (const auto& scond : subquery_conds) {
        plan = build_subquery_semi_join(std::move(plan), query, scond);
    }
    
    // 处理聚合（GROUP BY 和聚合函数）
    bool has_aggregation = false;
    for (const auto& agg_type : query->agg_types) {
        if (agg_type != AGG_COL) {
            has_aggregation = true;
            break;
        }
    }
    
    if (has_aggregation || !query->group_by_cols.empty()) {
        plan = std::make_shared<AggregatePlan>(
            T_Aggregate,
            std::move(plan),
            query->cols,
            query->agg_types,
            query->group_by_cols,
            query->having_conds,
            query->col_aliases
        );
    }

    // ORDER BY / DISTINCT / LIMIT 在 generate_select_plan 中按
    // Projection -> Distinct -> Sort -> Limit 的顺序处理（保证 DISTINCT 先于排序）

    return plan;
}

// 从 query->conds 中提取子查询条件（IN/EXISTS），返回提取的列表并从 conds 移除。
// 子查询条件被改写为 SemiJoin/AntiJoin，不能作为普通谓词下推。
std::vector<Condition> Planner::extract_subquery_conds(std::shared_ptr<Query> query) {
    std::vector<Condition> sub_conds;
    auto it = query->conds.begin();
    while (it != query->conds.end()) {
        if (it->is_subquery_) {
            sub_conds.push_back(std::move(*it));
            it = query->conds.erase(it);
        } else if (it->is_or_) {
            // OR 组内不允许子查询（改写为连接会破坏 OR 语义）
            for (const auto& child : it->children) {
                if (child.is_subquery_) {
                    throw RMDBError("Subquery inside OR clause is not supported");
                }
                for (const auto& c2 : child.children) {
                    if (c2.is_subquery_) {
                        throw RMDBError("Subquery inside OR clause is not supported");
                    }
                }
            }
            ++it;
        } else if (it->is_not_ && !it->children.empty() && it->children[0].is_subquery_) {
            // 防御：NOT 直接包裹子查询（正常已在 analyze 阶段合并取反）
            Condition child = std::move(it->children[0]);
            child.sub_is_not_ = !child.sub_is_not_;
            sub_conds.push_back(std::move(child));
            it = query->conds.erase(it);
        } else {
            ++it;
        }
    }
    return sub_conds;
}

// 生成子查询 SemiJoin/AntiJoin 计划：
//   IN 子查询   → outer_col = 子查询 SELECT 列（SemiJoin）
//   NOT IN      → 同上（AntiJoin）
//   EXISTS      → 无连接条件时右表非空即存在；子查询 WHERE 中涉及外层表的条件提升为连接条件
//   NOT EXISTS  → 同上（AntiJoin）
//   col = (SELECT MAX(...)) → 标量子查询按 IN（SemiJoin）处理（单值结果语义等价）
std::shared_ptr<Plan> Planner::build_subquery_semi_join(std::shared_ptr<Plan> outer_plan,
                                                        std::shared_ptr<Query> query,
                                                        const Condition& scond) {
    if (!scond.sub_query_) {
        throw RMDBError("Subquery analysis failed");
    }
    bool is_exists = scond.sub_is_exists_;
    bool is_anti = scond.sub_is_not_;
    std::shared_ptr<Query> sub_query = scond.sub_query_;

    // 第一版：子查询必须单表
    if (sub_query->tables.size() != 1) {
        throw RMDBError("Subquery with multiple tables is not supported");
    }

    // 连接条件（SemiJoin/AntiJoin 的 ON 条件）
    std::vector<Condition> on_conds;

    // 外层表集合（用于识别相关子查询引用）
    auto is_outer_tab = [&](const std::string& tab) -> bool {
        for (const auto& t : query->tables) {
            if (!tab.empty() && tab == t) return true;
        }
        return false;
    };

    // 子查询 WHERE 条件分类：
    //   - 涉及外层表列（相关子查询）→ 提升为连接条件
    //   - 仅涉及子查询自身列 → 保留为右子树过滤条件
    std::vector<Condition> sub_scan_conds;
    for (auto& c : sub_query->conds) {
        bool lhs_outer = is_outer_tab(c.lhs_col.tab_name);
        bool rhs_outer = !c.is_rhs_val && is_outer_tab(c.rhs_col.tab_name);
        if (lhs_outer || rhs_outer) {
            on_conds.push_back(std::move(c));
        } else {
            sub_scan_conds.push_back(std::move(c));
        }
    }
    sub_query->conds = std::move(sub_scan_conds);

    // IN / 标量比较模式：构造等值连接 外层列 = 子查询 SELECT 列
    if (!is_exists) {
        if (sub_query->is_select_star || sub_query->cols.size() != 1) {
            throw RMDBError("IN subquery must select exactly one column");
        }
        Condition join_cond;
        join_cond.op = OP_EQ;
        join_cond.lhs_col = scond.lhs_col;          // 外层列（analyze 已推断表名）
        join_cond.is_rhs_val = false;
        join_cond.rhs_col = sub_query->cols[0];     // 子查询 SELECT 列
        on_conds.push_back(std::move(join_cond));
    }

    // 生成子查询物理计划（Scan/Filter；若子查询有聚合 → 顶层 Aggregate）
    std::shared_ptr<Plan> sub_plan = make_one_rel(sub_query);
    bool sub_has_agg = false;
    for (const auto& at : sub_query->agg_types) {
        if (at != AGG_COL) { sub_has_agg = true; break; }
    }
    if (sub_has_agg || !sub_query->group_by_cols.empty()) {
        sub_plan = std::make_shared<AggregatePlan>(
            T_Aggregate, std::move(sub_plan),
            sub_query->cols, sub_query->agg_types,
            sub_query->group_by_cols, sub_query->having_conds,
            sub_query->col_aliases);
    }

    // 复用模块 2 的 SemiJoinExecutor（portal 按 JoinPlan.type 分派）
    return std::make_shared<JoinPlan>(T_NestLoop, std::move(outer_plan), std::move(sub_plan),
                                      std::move(on_conds),
                                      is_anti ? ANTI_JOIN : SEMI_JOIN);
}



std::shared_ptr<Plan> Planner::make_one_rel(std::shared_ptr<Query> query)
{
    auto x = std::dynamic_pointer_cast<ast::SelectStmt>(query->parse);
    std::vector<std::string> tables = query->tables;

    // ===== OR/NOT 逻辑条件：不下推、不进连接条件，统一放在最上层 FilterPlan =====
    std::vector<Condition> logic_filter_conds;
    {
        auto it = query->conds.begin();
        while (it != query->conds.end()) {
            if (it->is_or_ || it->is_not_ || !it->children.empty()) {
                logic_filter_conds.push_back(*it);
                it = query->conds.erase(it);
            } else {
                ++it;
            }
        }
    }
    
    // Scan table , 生成表算子列表tab_nodes
    std::vector<std::shared_ptr<Plan>> table_scan_executors(tables.size());
    for (size_t i = 0; i < tables.size(); i++) {
        // 外连接：WHERE 谓词一律不下推到 Scan（否则会破坏保留表补行语义）
        std::vector<Condition> curr_conds;
        if (!query->has_outer_join) {
            curr_conds = pop_conds(query->conds, tables[i]);
        }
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
        if (!logic_filter_conds.empty()) {
            return std::make_shared<FilterPlan>(table_scan_executors[0], std::move(logic_filter_conds));
        }
        return table_scan_executors[0];
    }

    // ===== 外连接（LEFT/RIGHT/FULL JOIN）：独立左深树路径 =====
    // 左深树：acc = acc ⨝_join_clauses[i] table_scan_executors[i+1]
    // 连接子句顺序与 FROM 后 JOIN 顺序一致；WHERE 条件全部上移到连接树之上的 FilterPlan
    if (query->has_outer_join) {
        std::vector<Condition> where_conds = query->conds;   // 拷贝：后续内连接路径还要用 query->conds
        std::shared_ptr<Plan> join_plan = table_scan_executors[0];
        for (size_t i = 0; i < query->join_clauses.size(); i++) {
            const auto& clause = query->join_clauses[i];
            join_plan = std::make_shared<JoinPlan>(T_NestLoop, std::move(join_plan),
                                                   std::move(table_scan_executors[i + 1]),
                                                   clause.on_conds, clause.type);
        }
        // WHERE 条件（含跨表连接条件）统一放在连接树之上过滤：
        // 例如 LEFT JOIN 补出的 NULL 行会被 WHERE 正确滤掉
        where_conds.insert(where_conds.end(), logic_filter_conds.begin(), logic_filter_conds.end());
        if (!where_conds.empty()) {
            join_plan = std::make_shared<FilterPlan>(std::move(join_plan), std::move(where_conds));
        }
        return join_plan;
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
            if(enable_nestedloop_join && enable_sortmerge_join && enable_hash_join) {
                // 三者同时开启时默认走 NLJ（与现状一致），Hash 通过开关显式开启时单独走
                table_join_executors = std::make_shared<JoinPlan>(T_NestLoop, std::move(left), std::move(right), join_conds);
            } else if(enable_hash_join) {
                table_join_executors = std::make_shared<JoinPlan>(T_HashJoin, std::move(left), std::move(right), join_conds);
            } else if(enable_nestedloop_join && enable_sortmerge_join) {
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

    // OR/NOT 逻辑条件放在最上层过滤
    if (!logic_filter_conds.empty()) {
        return std::make_shared<FilterPlan>(table_join_executors, std::move(logic_filter_conds));
    }
    return table_join_executors;
}


// ORDER BY/LIMIT 索引下推（简化版）：
// 单表、无聚合/DISTINCT、ORDER BY 单列 ASC/DEFAULT 且该列为表索引首列时，
// 将底层 SeqScan 替换为 IndexScan（B+ 树天然升序），从而跳过 SortPlan；
// 若查询带 LIMIT，由上层 LimitPlan 直接截断。返回 true 表示下推成功。
bool Planner::try_order_by_index_pushdown(std::shared_ptr<Plan>& plan, std::shared_ptr<Query> query) {
    // 仅支持单表
    if (query->tables.size() != 1) return false;
    auto sel_stmt = std::dynamic_pointer_cast<ast::SelectStmt>(query->parse);
    if (!sel_stmt || !sel_stmt->has_sort || sel_stmt->orders.empty()) return false;
    // 简化版：仅支持单列排序且升序（DESC 需要 IxScan 反序遍历，暂不支持）
    if (sel_stmt->orders.size() != 1) return false;
    if (sel_stmt->orders[0]->orderby_dir == ast::OrderBy_DESC) return false;

    const std::string& tab_name = query->tables[0];
    const std::string& order_col = sel_stmt->orders[0]->cols->col_name;
    const std::string& order_tab = sel_stmt->orders[0]->cols->tab_name;
    if (!order_tab.empty() && order_tab != tab_name) return false;

    TabMeta& tab = sm_manager_->db_.get_table(tab_name);
    if (tab.indexes.empty()) return false;

    // 查找首列为排序列的索引
    const IndexMeta* idx = nullptr;
    for (const auto& im : tab.indexes) {
        if (!im.cols.empty() && im.cols[0].name == order_col) { idx = &im; break; }
    }
    if (idx == nullptr) return false;

    // 递归穿透 Projection/Filter 包裹层，替换底层 ScanPlan
    std::function<bool(std::shared_ptr<Plan>&)> rewrite = [&](std::shared_ptr<Plan>& p) -> bool {
        if (auto proj = std::dynamic_pointer_cast<ProjectionPlan>(p)) {
            return rewrite(proj->subplan_);
        }
        if (auto filter = std::dynamic_pointer_cast<FilterPlan>(p)) {
            return rewrite(filter->subplan_);
        }
        if (auto scan = std::dynamic_pointer_cast<ScanPlan>(p)) {
            if (scan->tab_name_ != tab_name) return false;
            // 已经是 IndexScan（条件匹配了某个索引）：其索引首列即排序列即可
            if (scan->tag == T_IndexScan && !scan->index_col_names_.empty() &&
                scan->index_col_names_[0] == order_col) {
                return true;
            }
            // SeqScan -> IndexScan（利用该索引的天然升序）
            if (scan->tag == T_SeqScan) {
                scan->tag = T_IndexScan;
                scan->index_col_names_.clear();
                for (const auto& icol : idx->cols) {
                    scan->index_col_names_.push_back(icol.name);
                }
                return true;
            }
            return false;
        }
        return false;
    };
    return rewrite(plan);
}

std::shared_ptr<Plan> Planner::generate_sort_plan(std::shared_ptr<Query> query, std::shared_ptr<Plan> plan)
{
    auto x = std::dynamic_pointer_cast<ast::SelectStmt>(query->parse);
    if(!x->has_sort) {
        return plan;
    }

    // 判断是否有聚合计划（sort 在 aggregate 之上）
    bool has_aggregate = false;
    if (std::dynamic_pointer_cast<AggregatePlan>(plan)) {
        has_aggregate = true;
    }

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

    // 是否 SELECT DISTINCT
    auto sel_stmt = std::dynamic_pointer_cast<ast::SelectStmt>(query->parse);
    bool distinct_flag = sel_stmt && sel_stmt->distinct;

    // 是否 LIMIT
    long limit_val = (sel_stmt && sel_stmt->limit > 0) ? sel_stmt->limit : 0;
    
    // 检查计划树顶层是否已经包含聚合节点（物理优化现在只返回 Scan/Join 或 Aggregate）
    // 如果有聚合节点，AggregateExecutor 已经处理了投影，不需要再包裹 ProjectionPlan
    bool has_aggregate_at_top = std::dynamic_pointer_cast<AggregatePlan>(plannerRoot) != nullptr;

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
        plannerRoot = std::move(proj);
    }

    // DISTINCT：作用于投影/聚合结果之上（先投影，再去重）
    if (distinct_flag) {
        plannerRoot = std::make_shared<DistinctPlan>(std::move(plannerRoot));
    }

    // ORDER BY：排序在 DISTINCT 之后（保证 DISTINCT 不破坏排序）
    // ORDER BY/LIMIT 索引下推（简化版）：单表 + 无聚合/DISTINCT + ORDER BY 单列 ASC 且为索引首列时，
    // 跳过 SortPlan，直接利用 IndexScan 的 B+ 树天然升序输出，LIMIT 由 LimitPlan 截断
    bool sort_pushdown = false;
    if (!distinct_flag && !has_aggregate_at_top && sel_stmt && sel_stmt->has_sort &&
        sel_stmt->orders.size() == 1 && sel_stmt->orders[0]->orderby_dir != ast::OrderBy_DESC) {
        sort_pushdown = try_order_by_index_pushdown(plannerRoot, query);
    }
    if (!sort_pushdown) {
        plannerRoot = generate_sort_plan(query, std::move(plannerRoot));
    }

    // LIMIT：最后应用（支持 OFFSET）
    int offset_val = (sel_stmt && sel_stmt->offset > 0) ? sel_stmt->offset : 0;
    if (limit_val > 0) {
        plannerRoot = std::make_shared<LimitPlan>(std::move(plannerRoot), limit_val, offset_val);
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
        // insert（支持多行 + 指定列）
        plannerRoot = std::make_shared<DMLPlan>(T_Insert, std::shared_ptr<Plan>(),  x->tab_name,  
                                                    query->values, std::vector<Condition>(), std::vector<SetClause>(),
                                                    query->multi_values, query->insert_col_names);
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
        // 传递外连接信息（否则 EXPLAIN 会退化为笛卡尔积）
        inner_query->has_outer_join = query->has_outer_join;
        inner_query->join_clauses = query->join_clauses;
        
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
        // 简单处理：将 BinaryExpr 转换为 Condition（逻辑节点递归处理）
        for (auto& cond_expr : sel_stmt->conds) {
            Condition cond;
            auto bin = std::dynamic_pointer_cast<ast::BinaryExpr>(cond_expr);
            if (bin) {
                cond.lhs_col = {.tab_name = bin->lhs->tab_name, .col_name = bin->lhs->col_name};
                cond.op = static_cast<CompOp>(bin->op);
                
                if (auto rhs_val = std::dynamic_pointer_cast<ast::IntLit>(bin->rhs)) {
                    cond.is_rhs_val = true;
                    cond.rhs_val.set_int(rhs_val->val);
                    cond.rhs_val.init_raw(sizeof(int));
                } else if (auto rhs_val = std::dynamic_pointer_cast<ast::FloatLit>(bin->rhs)) {
                    cond.is_rhs_val = true;
                    cond.rhs_val.set_float(rhs_val->val);
                    cond.rhs_val.init_raw(sizeof(float));
                } else if (auto rhs_val = std::dynamic_pointer_cast<ast::StringLit>(bin->rhs)) {
                    cond.is_rhs_val = true;
                    cond.rhs_val.set_str(rhs_val->val);
                    cond.rhs_val.init_raw(rhs_val->val.size());
                } else if (auto rhs_col = std::dynamic_pointer_cast<ast::Col>(bin->rhs)) {
                    cond.is_rhs_val = false;
                    cond.rhs_col = {.tab_name = rhs_col->tab_name, .col_name = rhs_col->col_name};
                }
            } else {
                // 逻辑节点（OR/NOT/AND 组）：子查询场景不支持，保守跳过
                continue;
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
    
    // 创建 UnionPlan（UNION ALL 时不排序去重，由 UnionExecutor 决定）
    std::shared_ptr<Plan> union_plan = std::make_shared<UnionPlan>(
        std::move(subplans), output_cols, output_len, union_stmt->is_all);
    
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
    // SMJ 不做 INLJ 改写（排序归并计划保持原样）
    if (join_plan->tag != T_NestLoop) return;
    // ===== 原有逻辑：只有 T_NestLoop 才尝试 INLJ 改写 =====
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
    
    // 检查连接条件中涉及右表的列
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
        
        // 检查右表是否有包含该连接列的索引
        TabMeta& tab = sm_manager_->db_.get_table(right_tab_name);
        for (const auto& index_meta : tab.indexes) {
            // 检查索引的第一列是否匹配连接列
            if (!index_meta.cols.empty() && index_meta.cols[0].name == join_col_name) {
                // 找到匹配的索引！切换为 INLJ
                std::vector<std::string> idx_col_names;
                for (const auto& col : index_meta.cols) {
                    idx_col_names.push_back(col.name);
                }
                
                // 将右表 ScanPlan 切换为 IndexScan
                right_scan->tag = T_IndexScan;
                right_scan->index_col_names_ = idx_col_names;
                
                // 标记 JoinPlan 使用 INLJ
                join_plan->use_index_join_ = true;
                join_plan->right_tab_name_ = right_tab_name;
                join_plan->index_col_names_ = idx_col_names;
                
                return;  // 找到一个就够了
            }
        }
    }
}
