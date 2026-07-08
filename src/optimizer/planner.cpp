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

#include <algorithm>
#include <map>
#include <memory>
#include <set>

#include "execution/executor_delete.h"
#include "execution/executor_index_scan.h"
#include "execution/executor_insert.h"
#include "execution/executor_nestedloop_join.h"
#include "execution/executor_projection.h"
#include "execution/executor_seq_scan.h"
#include "execution/executor_update.h"
#include "index/ix.h"
#include "record_printer.h"

bool Planner::get_index_cols(std::string tab_name, std::vector<Condition> curr_conds, std::vector<std::string>& index_col_names) {
    index_col_names.clear();
    TabMeta& tab = sm_manager_->db_.get_table(tab_name);
    int best_match = 0;
    std::vector<std::string> best_index_cols;
    for (auto &index : tab.indexes) {
        int match = 0;
        for (auto &index_col : index.cols) {
            bool has_eq = false;
            bool has_range = false;
            for (auto &cond : curr_conds) {
                if (!cond.is_rhs_val || cond.lhs_col.tab_name.compare(tab_name) != 0 ||
                    cond.lhs_col.col_name.compare(index_col.name) != 0) {
                    continue;
                }
                if (cond.op == OP_EQ) {
                    has_eq = true;
                } else if (cond.op == OP_LT || cond.op == OP_LE || cond.op == OP_GT || cond.op == OP_GE) {
                    has_range = true;
                }
            }
            if (has_eq) {
                match++;
                continue;
            }
            if (has_range) {
                match++;
            }
            break;
        }
        if (match > best_match) {
            best_match = match;
            best_index_cols.clear();
            for (auto &col : index.cols) {
                best_index_cols.push_back(col.name);
            }
        }
    }
    if (best_match == 0) {
        return false;
    }
    index_col_names = best_index_cols;
    return true;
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
        // 左子节点匹配到条件的右边
        if(left_res == 2) {
            // 需要将左右两边的条件变换位置
            std::map<CompOp, CompOp> swap_op = {
                {OP_EQ, OP_EQ}, {OP_NE, OP_NE}, {OP_LT, OP_GT}, {OP_GT, OP_LT}, {OP_LE, OP_GE}, {OP_GE, OP_LE},
            };
            std::swap(cond->lhs_col, cond->rhs_col);
            cond->op = swap_op.at(cond->op);
        }
        x->conds_.emplace_back(std::move(*cond));
        return 3;
    }
    return false;
}

std::shared_ptr<Plan> pop_scan(int *scantbl, std::string table, std::vector<std::string> &joined_tables, 
                std::vector<std::shared_ptr<Plan>> plans)
{
    for (size_t i = 0; i < plans.size(); i++) {
        auto x = std::dynamic_pointer_cast<ScanPlan>(plans[i]);
        if(x->tab_name_.compare(table) == 0)
        {
            scantbl[i] = 1;
            joined_tables.emplace_back(x->tab_name_);
            return plans[i];
        }
    }
    return nullptr;
}

void propagate_eq_constants(std::vector<Condition> &conds) {
    std::map<TabCol, Value> constants;
    auto has_const_cond = [&](const TabCol &col) {
        for (auto &cond : conds) {
            if (cond.is_rhs_val && cond.op == OP_EQ && cond.lhs_col.tab_name == col.tab_name &&
                cond.lhs_col.col_name == col.col_name) {
                return true;
            }
        }
        return false;
    };

    bool changed = true;
    while (changed) {
        changed = false;
        for (auto &cond : conds) {
            if (cond.op == OP_EQ && cond.is_rhs_val) {
                if (constants.count(cond.lhs_col) == 0) {
                    constants[cond.lhs_col] = cond.rhs_val;
                    changed = true;
                }
                continue;
            }
            if (cond.op != OP_EQ || cond.is_rhs_val) {
                continue;
            }
            auto lhs_it = constants.find(cond.lhs_col);
            auto rhs_it = constants.find(cond.rhs_col);
            if (lhs_it != constants.end() && rhs_it == constants.end()) {
                constants[cond.rhs_col] = lhs_it->second;
                changed = true;
            } else if (rhs_it != constants.end() && lhs_it == constants.end()) {
                constants[cond.lhs_col] = rhs_it->second;
                changed = true;
            }
        }
    }

    for (auto &entry : constants) {
        if (has_const_cond(entry.first)) {
            continue;
        }
        Condition cond;
        cond.lhs_col = entry.first;
        cond.op = OP_EQ;
        cond.is_rhs_val = true;
        cond.rhs_val = entry.second;
        conds.push_back(std::move(cond));
    }
}


std::shared_ptr<Query> Planner::logical_optimization(std::shared_ptr<Query> query, Context *context)
{
    
    //TODO 实现逻辑优化规则

    return query;
}

std::shared_ptr<Plan> Planner::physical_optimization(std::shared_ptr<Query> query, Context *context)
{
    std::shared_ptr<Plan> plan = make_one_rel(query);
    
    // 其他物理优化

    // 处理orderby
    plan = generate_sort_plan(query, std::move(plan)); 

    return plan;
}



std::shared_ptr<Plan> Planner::make_one_rel(std::shared_ptr<Query> query)
{
    auto x = std::dynamic_pointer_cast<ast::SelectStmt>(query->parse);
    std::vector<std::string> tables = query->tables;
    propagate_eq_constants(query->conds);
    // // Scan table , 生成表算子列表tab_nodes
    std::vector<std::shared_ptr<Plan>> table_scan_executors(tables.size());
    for (size_t i = 0; i < tables.size(); i++) {
        auto curr_conds = pop_conds(query->conds, tables[i]);
        // int index_no = get_indexNo(tables[i], curr_conds);
        std::vector<std::string> index_col_names;
        bool index_exist = get_index_cols(tables[i], curr_conds, index_col_names);
        if (index_exist == false) {  // 该表没有索引
            index_col_names.clear();
            table_scan_executors[i] = 
                std::make_shared<ScanPlan>(T_SeqScan, sm_manager_, tables[i], curr_conds, index_col_names);
        } else {  // 存在索引
            table_scan_executors[i] =
                std::make_shared<ScanPlan>(T_IndexScan, sm_manager_, tables[i], curr_conds, index_col_names);
        }
    }
    // 只有一个表，不需要join。
    if(tables.size() == 1)
        return table_scan_executors[0];
    auto conds = std::move(query->conds);
    std::shared_ptr<Plan> table_join_executors = table_scan_executors[0];
    std::set<std::string> joined_tables;
    joined_tables.insert(tables[0]);

    auto has_single_index = [&](const std::string &tab_name, const std::string &col_name) {
        TabMeta &tab = sm_manager_->db_.get_table(tab_name);
        return tab.is_index({col_name});
    };

    auto mark_inlj = [&](const std::shared_ptr<JoinPlan> &join_plan,
                         const std::string &right_table,
                         const std::vector<Condition> &join_conds,
                         const std::shared_ptr<Plan> &right_plan) {
        for (auto &cond : join_conds) {
            if (cond.op != OP_EQ || cond.is_rhs_val) {
                continue;
            }
            bool lhs_right = cond.lhs_col.tab_name == right_table;
            bool rhs_right = cond.rhs_col.tab_name == right_table;
            if (lhs_right == rhs_right) {
                continue;
            }
            TabCol right_col = lhs_right ? cond.lhs_col : cond.rhs_col;
            TabCol left_col = lhs_right ? cond.rhs_col : cond.lhs_col;
            if (!has_single_index(right_table, right_col.col_name)) {
                continue;
            }
            join_plan->use_inlj_ = true;
            join_plan->right_tab_name_ = right_table;
            join_plan->right_index_col_ = right_col.col_name;
            join_plan->left_key_col_ = left_col;
            if (auto right_scan = std::dynamic_pointer_cast<ScanPlan>(right_plan)) {
                join_plan->right_conds_ = right_scan->conds_;
            }
            return;
        }
    };

    for (size_t i = 1; i < tables.size(); ++i) {
        const std::string &right_table = tables[i];
        std::vector<Condition> join_conds;
        auto it = conds.begin();
        while (it != conds.end()) {
            if (it->is_rhs_val) {
                ++it;
                continue;
            }
            bool lhs_joined = joined_tables.count(it->lhs_col.tab_name) != 0;
            bool rhs_joined = joined_tables.count(it->rhs_col.tab_name) != 0;
            bool lhs_right = it->lhs_col.tab_name == right_table;
            bool rhs_right = it->rhs_col.tab_name == right_table;
            if ((lhs_joined && rhs_right) || (rhs_joined && lhs_right)) {
                join_conds.push_back(*it);
                it = conds.erase(it);
            } else {
                ++it;
            }
        }

        auto join_plan = std::make_shared<JoinPlan>(T_NestLoop, table_join_executors,
                                                    table_scan_executors[i], join_conds);
        mark_inlj(join_plan, right_table, join_conds, table_scan_executors[i]);
        table_join_executors = join_plan;
        joined_tables.insert(right_table);
    }

    if (!conds.empty()) {
        for (auto &cond : conds) {
            if (auto join_plan = std::dynamic_pointer_cast<JoinPlan>(table_join_executors)) {
                join_plan->conds_.push_back(cond);
            }
        }
    }

    return table_join_executors;

}


std::shared_ptr<Plan> Planner::generate_sort_plan(std::shared_ptr<Query> query, std::shared_ptr<Plan> plan)
{
    auto x = std::dynamic_pointer_cast<ast::SelectStmt>(query->parse);
    if(!x->has_sort) {
        return plan;
    }
    std::vector<std::string> tables = query->tables;
    std::vector<ColMeta> all_cols;
    for (auto &sel_tab_name : tables) {
        // 这里db_不能写成get_db(), 注意要传指针
        const auto &sel_tab_cols = sm_manager_->db_.get_table(sel_tab_name).cols;
        all_cols.insert(all_cols.end(), sel_tab_cols.begin(), sel_tab_cols.end());
    }
    TabCol sel_col;
    for (auto &col : all_cols) {
        if(col.name.compare(x->order->cols->col_name) == 0 )
        sel_col = {.tab_name = col.tab_name, .col_name = col.name};
    }
    return std::make_shared<SortPlan>(T_Sort, std::move(plan), sel_col, 
                                    x->order->orderby_dir == ast::OrderBy_DESC);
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
    std::shared_ptr<Plan> plannerRoot = physical_optimization(query, context);
    plannerRoot = std::make_shared<ProjectionPlan>(T_Projection, std::move(plannerRoot), 
                                                        std::move(sel_cols));

    return plannerRoot;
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
    } else if (auto x = std::dynamic_pointer_cast<ast::StaticCheckpoint>(query->parse)) {
        plannerRoot = std::make_shared<OtherPlan>(T_StaticCheckpoint, std::string());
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
    }
    else if(auto x = std::dynamic_pointer_cast<ast::LoadStmt>(query->parse))
    {
        plannerRoot = std::make_shared<LoadPlan>(x->file_name, x->tab_name);
    }
    else if(auto x = std::dynamic_pointer_cast<ast::DeleteStmt>(query->parse)) 
    {
        // delete;
        // 生成表扫描方式
        std::shared_ptr<Plan> table_scan_executors;
        // 只有一张表，不需要进行物理优化了
        // int index_no = get_indexNo(x->tab_name, query->conds);
        std::vector<std::string> index_col_names;
        bool index_exist=get_index_cols(x->tab_name, query->conds, index_col_names);
        
        if(index_exist==false)
        {  
            // 该表没有索引
            index_col_names.clear();
            table_scan_executors=std::make_shared<ScanPlan>(T_SeqScan,sm_manager_,x->tab_name,query->conds,index_col_names);
        } 
        else 
        {  // 存在索引
            table_scan_executors =
                std::make_shared<ScanPlan>(T_IndexScan, sm_manager_, x->tab_name, query->conds, index_col_names);
        }

        plannerRoot = std::make_shared<DMLPlan>(T_Delete, table_scan_executors, x->tab_name,  
                                                std::vector<Value>(), query->conds, std::vector<SetClause>());
    } 
    else if(auto x = std::dynamic_pointer_cast<ast::UpdateStmt>(query->parse)) 
    {
        // update;
        // 生成表扫描方式
        std::shared_ptr<Plan> table_scan_executors;
        // 只有一张表，不需要进行物理优化了
        // int index_no = get_indexNo(x->tab_name, query->conds);
        std::vector<std::string> index_col_names;
        bool index_exist = get_index_cols(x->tab_name, query->conds, index_col_names);

        if(index_exist == false) 
        {  // 该表没有索引
            index_col_names.clear();
            table_scan_executors =std::make_shared<ScanPlan>(T_SeqScan, sm_manager_, x->tab_name, query->conds, index_col_names);
        } 
        else  // 存在索引
            table_scan_executors =std::make_shared<ScanPlan>(T_IndexScan, sm_manager_, x->tab_name, query->conds, index_col_names);
        plannerRoot = std::make_shared<DMLPlan>(T_Update, table_scan_executors, x->tab_name,
                                                     std::vector<Value>(), query->conds, 
                                                     query->set_clauses);
    } else if (query->is_explain_analyze) {
        plannerRoot = std::make_shared<ExplainAnalyzePlan>(query->tables, query->cols, query->conds,
                                                           query->table_to_alias, query->select_all);
    } else if (auto x = std::dynamic_pointer_cast<ast::UnionStmt>(query->parse)) {
        std::vector<std::shared_ptr<Plan>> branch_plans;
        for (auto &branch_query : query->union_queries) {
            if (branch_query->has_aggregate || branch_query->has_group || branch_query->has_having ||
                branch_query->has_order || branch_query->has_limit) {
                std::shared_ptr<Plan> rel_plan = make_one_rel(branch_query);
                branch_plans.push_back(std::make_shared<AdvancedSelectPlan>(
                    rel_plan, branch_query->select_fields, branch_query->group_cols,
                    branch_query->having_conds, branch_query->order_by_fields,
                    branch_query->has_aggregate, branch_query->select_all,
                    branch_query->has_limit, branch_query->limit));
            } else {
                branch_plans.push_back(generate_select_plan(branch_query, context));
            }
        }
        plannerRoot = std::make_shared<UnionPlan>(branch_plans, query->union_input_cols, query->union_cols,
                                                  query->order_by_fields, query->union_project_idxs,
                                                  query->union_alias);
    } else if (auto x = std::dynamic_pointer_cast<ast::SelectStmt>(query->parse);
               x && (query->has_aggregate || query->has_group || query->has_having ||
                     query->has_order || query->has_limit)) {
        std::shared_ptr<Plan> rel_plan = make_one_rel(query);
        plannerRoot = std::make_shared<AdvancedSelectPlan>(rel_plan, query->select_fields, query->group_cols,
                                                           query->having_conds, query->order_by_fields,
                                                           query->has_aggregate, query->select_all,
                                                           query->has_limit, query->limit);
    } else if (auto x = std::dynamic_pointer_cast<ast::SelectStmt>(query->parse)) {

        std::shared_ptr<plannerInfo> root = std::make_shared<plannerInfo>(x);
        // 生成select语句的查询执行计划
        std::shared_ptr<Plan> projection = generate_select_plan(std::move(query), context);
        plannerRoot = std::make_shared<DMLPlan>(T_select, projection, std::string(), std::vector<Value>(),
                                                    std::vector<Condition>(), std::vector<SetClause>());
    } else {
        throw InternalError("Unexpected AST root");
    }
    return plannerRoot;
}
