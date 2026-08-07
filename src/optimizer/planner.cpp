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

namespace {

std::string agg_default_name(ast::AggType type) {
    switch (type) {
        case ast::AGG_COUNT: return "count";
        case ast::AGG_MAX: return "max";
        case ast::AGG_MIN: return "min";
        case ast::AGG_SUM: return "sum";
        case ast::AGG_AVG: return "avg";
        default: return "agg";
    }
}

bool same_col(const TabCol &lhs, const TabCol &rhs) {
    return lhs.tab_name == rhs.tab_name && lhs.col_name == rhs.col_name;
}

bool same_raw_value(const Value &lhs, const Value &rhs, int len) {
    return lhs.type == rhs.type && lhs.raw != nullptr && rhs.raw != nullptr &&
           memcmp(lhs.raw->data, rhs.raw->data, len) == 0;
}

Value value_for_col(const Value &src, SmManager *sm_manager, const TabCol &target, bool *ok) {
    *ok = true;
    Value val = src;
    val.raw = nullptr;
    auto &tab = sm_manager->db_.get_table(target.tab_name);
    auto col = tab.get_col(target.col_name);
    if (col->type == TYPE_FLOAT && val.type == TYPE_INT) {
        val.set_float(static_cast<float>(val.int_val));
    }
    if (col->type != val.type) {
        *ok = false;
        return val;
    }
    if (col->type == TYPE_STRING && static_cast<int>(val.str_val.size()) > col->len) {
        *ok = false;
        return val;
    }
    val.init_raw(col->len);
    return val;
}

bool has_equal_const_cond(const std::vector<Condition> &conds, SmManager *sm_manager, const TabCol &col,
                          const Value &val) {
    auto &tab = sm_manager->db_.get_table(col.tab_name);
    auto col_meta = tab.get_col(col.col_name);
    for (const auto &cond : conds) {
        if (!cond.is_rhs_val || cond.op != OP_EQ || !same_col(cond.lhs_col, col)) {
            continue;
        }
        if (same_raw_value(cond.rhs_val, val, col_meta->len)) {
            return true;
        }
    }
    return false;
}

bool has_eq_cond_for_index_col(const std::vector<Condition> &conds, const std::string &tab_name,
                               const std::string &col_name) {
    return std::any_of(conds.begin(), conds.end(), [&](const Condition &cond) {
        return cond.is_rhs_val && cond.op == OP_EQ && cond.lhs_col.tab_name == tab_name &&
               cond.lhs_col.col_name == col_name;
    });
}

bool index_scan_satisfies_order(const ScanPlan &scan, const std::vector<OrderByPlan> &order_bys) {
    if (scan.tag != T_IndexScan || order_bys.size() != 1) {
        return false;
    }
    const auto &order_col = order_bys.front().col;
    if (order_col.tab_name != scan.tab_name_) {
        return false;
    }

    auto order_pos = std::find(scan.index_col_names_.begin(), scan.index_col_names_.end(), order_col.col_name);
    if (order_pos == scan.index_col_names_.end()) {
        return false;
    }

    for (auto it = scan.index_col_names_.begin(); it != order_pos; ++it) {
        if (!has_eq_cond_for_index_col(scan.conds_, scan.tab_name_, *it)) {
            return false;
        }
    }
    return true;
}

}  // namespace

// Prefer the index with the longest usable leading prefix. Picking the first
// merely usable index can turn a selective lookup into a large prefix scan.
bool Planner::get_index_cols(std::string tab_name, std::vector<Condition> curr_conds,
                             std::vector<std::string>& index_col_names) {
    index_col_names.clear();
    TabMeta& tab = sm_manager_->db_.get_table(tab_name);
    const IndexMeta *best_index = nullptr;
    int best_score = -1;

    for (const auto &index : tab.indexes) {
        int eq_prefix = 0;
        bool has_range = false;
        for (const auto &col : index.cols) {
            auto eq_cond = std::find_if(curr_conds.begin(), curr_conds.end(), [&](const Condition &item) {
                return item.is_rhs_val && item.op == OP_EQ && item.lhs_col.tab_name == tab_name &&
                       item.lhs_col.col_name == col.name;
            });
            if (eq_cond != curr_conds.end()) {
                ++eq_prefix;
                continue;
            }

            auto range_cond = std::find_if(curr_conds.begin(), curr_conds.end(), [&](const Condition &item) {
                return item.is_rhs_val && item.op != OP_EQ && item.op != OP_NE &&
                       item.lhs_col.tab_name == tab_name && item.lhs_col.col_name == col.name;
            });
            if (range_cond != curr_conds.end()) {
                has_range = true;
            }
            break;
        }

        if (eq_prefix == 0 && !has_range) {
            continue;
        }

        const bool full_equal = eq_prefix == static_cast<int>(index.cols.size());
        const int score = (full_equal ? 100000 : 0) + eq_prefix * 1000 +
                          (has_range ? 100 : 0) - static_cast<int>(index.cols.size());
        if (score > best_score) {
            best_score = score;
            best_index = &index;
        }
    }

    if (best_index == nullptr) {
        return false;
    }
    for (const auto &col : best_index->cols) {
        index_col_names.push_back(col.name);
    }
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
        if (tab_names.compare(it->lhs_col.tab_name) == 0 &&
            (it->is_rhs_val || it->lhs_col.tab_name.compare(it->rhs_col.tab_name) == 0)) {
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


std::shared_ptr<Query> Planner::logical_optimization(std::shared_ptr<Query> query, Context *context)
{
    std::map<TabCol, int> ids;
    std::vector<TabCol> cols;
    auto get_id = [&](const TabCol &col) {
        auto pos = ids.find(col);
        if (pos != ids.end()) {
            return pos->second;
        }
        int id = static_cast<int>(cols.size());
        ids[col] = id;
        cols.push_back(col);
        return id;
    };

    for (const auto &cond : query->conds) {
        if (cond.op == OP_EQ) {
            get_id(cond.lhs_col);
            if (!cond.is_rhs_val) {
                get_id(cond.rhs_col);
            }
        }
    }
    std::vector<int> parent(cols.size());
    for (size_t i = 0; i < parent.size(); ++i) {
        parent[i] = static_cast<int>(i);
    }
    auto find_root = [&](int x) {
        int root = x;
        while (parent[root] != root) {
            root = parent[root];
        }
        while (parent[x] != x) {
            int next = parent[x];
            parent[x] = root;
            x = next;
        }
        return root;
    };
    auto unite = [&](int a, int b) {
        a = find_root(a);
        b = find_root(b);
        if (a != b) {
            parent[b] = a;
        }
    };

    for (const auto &cond : query->conds) {
        if (cond.op == OP_EQ && !cond.is_rhs_val) {
            unite(get_id(cond.lhs_col), get_id(cond.rhs_col));
        }
    }

    std::map<int, Value> root_value;
    for (const auto &cond : query->conds) {
        if (cond.op == OP_EQ && cond.is_rhs_val) {
            int root = find_root(get_id(cond.lhs_col));
            if (root_value.find(root) == root_value.end()) {
                root_value[root] = cond.rhs_val;
            }
        }
    }

    std::vector<Condition> inferred;
    for (const auto &col : cols) {
        int root = find_root(get_id(col));
        auto value_pos = root_value.find(root);
        if (value_pos == root_value.end()) {
            continue;
        }
        bool ok = false;
        Value val = value_for_col(value_pos->second, sm_manager_, col, &ok);
        if (!ok || has_equal_const_cond(query->conds, sm_manager_, col, val) ||
            has_equal_const_cond(inferred, sm_manager_, col, val)) {
            continue;
        }
        Condition cond;
        cond.lhs_col = col;
        cond.op = OP_EQ;
        cond.is_rhs_val = true;
        cond.rhs_val = std::move(val);
        inferred.push_back(std::move(cond));
    }
    query->conds.insert(query->conds.end(), inferred.begin(), inferred.end());

    return query;
}

std::shared_ptr<Plan> Planner::physical_optimization(std::shared_ptr<Query> query, Context *context)
{
    std::shared_ptr<Plan> plan = make_one_rel(query, context);
    
    // 其他物理优化

    // 处理orderby
    plan = generate_sort_plan(query, std::move(plan)); 

    return plan;
}



std::shared_ptr<Plan> Planner::make_one_rel(std::shared_ptr<Query> query, Context *context)
{
    auto x = std::dynamic_pointer_cast<ast::SelectStmt>(query->parse);
    std::vector<std::string> tables = query->tables;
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
    {
        return table_scan_executors[0];
    }
    auto join_conds = std::move(query->conds);
    std::shared_ptr<Plan> table_join_executors = table_scan_executors[0];
    std::set<std::string> joined_tables{tables[0]};
    std::vector<bool> used(join_conds.size(), false);

    for (size_t i = 1; i < tables.size(); ++i) {
        std::vector<Condition> curr_join_conds;
        for (size_t j = 0; j < join_conds.size(); ++j) {
            if (used[j]) {
                continue;
            }
            const auto &cond = join_conds[j];
            bool lhs_joined = joined_tables.count(cond.lhs_col.tab_name) > 0;
            bool rhs_joined = joined_tables.count(cond.rhs_col.tab_name) > 0;
            bool lhs_new = cond.lhs_col.tab_name == tables[i];
            bool rhs_new = cond.rhs_col.tab_name == tables[i];
            if ((lhs_joined && rhs_new) || (rhs_joined && lhs_new)) {
                curr_join_conds.push_back(cond);
                used[j] = true;
            }
        }
        table_join_executors = std::make_shared<JoinPlan>(T_NestLoop, std::move(table_join_executors),
                                                          std::move(table_scan_executors[i]), curr_join_conds);
        joined_tables.insert(tables[i]);
    }

    return table_join_executors;

}


std::shared_ptr<Plan> Planner::generate_sort_plan(std::shared_ptr<Query> query, std::shared_ptr<Plan> plan)
{
    auto x = std::dynamic_pointer_cast<ast::SelectStmt>(query->parse);
    if(!x || (x->order_bys.empty() && x->limit < 0)) {
        return plan;
    }
    std::vector<std::string> tables = query->tables;
    std::vector<ColMeta> all_cols;
    for (auto &sel_tab_name : tables) {
        // 这里db_不能写成get_db(), 注意要传指针
        const auto &sel_tab_cols = sm_manager_->db_.get_table(sel_tab_name).cols;
        all_cols.insert(all_cols.end(), sel_tab_cols.begin(), sel_tab_cols.end());
    }
    std::vector<OrderByPlan> order_bys;
    for (const auto &order : x->order_bys) {
        TabCol sel_col;
        int match_count = 0;
        for (auto &col : all_cols) {
            bool tab_matches = order->cols->tab_name.empty() || order->cols->tab_name == col.tab_name;
            if (tab_matches && col.name == order->cols->col_name) {
                sel_col = {.tab_name = col.tab_name, .col_name = col.name};
                match_count++;
            }
        }
        if (match_count == 0) {
            std::string prefix = order->cols->tab_name.empty() ? "" : order->cols->tab_name + ".";
            throw ColumnNotFoundError(prefix + order->cols->col_name);
        }
        if (match_count > 1) {
            throw AmbiguousColumnError(order->cols->col_name);
        }
        order_bys.push_back({sel_col, order->orderby_dir == ast::OrderBy_DESC});
    }
    if (auto scan = std::dynamic_pointer_cast<ScanPlan>(plan);
        scan != nullptr && index_scan_satisfies_order(*scan, order_bys)) {
        scan->index_order_bys_ = order_bys;
        scan->index_limit_ = x->limit;
        scan->index_limit_param_index_ = x->limit_param_index;
        return plan;
    }
    return std::make_shared<SortPlan>(T_Sort, std::move(plan), std::move(order_bys), x->limit,
                                      x->limit_param_index);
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
    auto output_cols = sel_cols;
    if (query->output_names.size() == output_cols.size()) {
        for (size_t i = 0; i < output_cols.size(); ++i) {
            output_cols[i].col_name = query->output_names[i];
        }
    }
    std::shared_ptr<Plan> plannerRoot = physical_optimization(query, context);
    plannerRoot = std::make_shared<ProjectionPlan>(T_Projection, std::move(plannerRoot),
                                                   std::move(sel_cols), std::move(output_cols));

    return plannerRoot;
}

// 生成DDL语句和DML语句的查询执行计划
std::shared_ptr<Plan> Planner::do_planner(std::shared_ptr<Query> query, Context *context)
{
    std::shared_ptr<Plan> plannerRoot;
    if (query->is_explain_analyze) {
        return std::make_shared<ExplainAnalyzePlan>(query->tables, query->cols, query->conds, query->table_to_alias,
                                                    query->select_all);
    }
    if (auto x = std::dynamic_pointer_cast<ast::UnionSelect>(query->parse)) {
        std::vector<std::shared_ptr<Plan>> children;
        for (auto &branch : query->union_branches) {
            children.push_back(generate_select_plan(branch, context));
        }
        std::vector<OrderByPlan> order_bys;
        for (const auto &order_by : query->union_order_bys) {
            order_bys.push_back({{std::string(), order_by->cols->col_name},
                                 order_by->orderby_dir == ast::OrderBy_DESC});
        }
        auto union_plan = std::make_shared<UnionPlan>(std::move(children), query->union_cols, query->cols,
                                                      std::move(order_bys));
        plannerRoot = std::make_shared<DMLPlan>(T_select, union_plan, std::string(), std::vector<Value>(),
                                                std::vector<Condition>(), std::vector<SetClause>());
    } else if (auto x = std::dynamic_pointer_cast<ast::StaticCheckpoint>(query->parse)) {
    plannerRoot = std::make_shared<OtherPlan>(T_StaticCheckpoint, "");
    } else if (auto x = std::dynamic_pointer_cast<ast::CreateTable>(query->parse)) {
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
    } else if (auto x = std::dynamic_pointer_cast<ast::ShowIndex>(query->parse)) {
        plannerRoot = std::make_shared<OtherPlan>(T_ShowIndex, x->tab_name);
    } else if (auto x = std::dynamic_pointer_cast<ast::SetIsolationStmt>(query->parse)) {
        auto plan = std::make_shared<OtherPlan>(T_SetIsolation, std::string());

        plan->isolation_level_ = x->isolation_level == ast::ISO_SNAPSHOT ? IsolationLevel::SNAPSHOT_ISOLATION
                                                                         : IsolationLevel::SERIALIZABLE;

        plannerRoot = plan;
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
    if (query->has_aggregate || !query->group_cols.empty()) {
        auto scan_plan = make_one_rel(query, context);

        std::vector<TabCol> sel_cols;
        for (auto &item : x->items) {
            std::string name = item->alias;

            if (name.empty()) {
                if (auto col = std::dynamic_pointer_cast<ast::Col>(item->expr)) {
                    name = col->col_name;
                } else if (auto agg = std::dynamic_pointer_cast<ast::AggExpr>(item->expr)) {
                    switch (agg->agg_type) {
                        case ast::AGG_COUNT: name = "count"; break;
                        case ast::AGG_MAX: name = "max"; break;
                        case ast::AGG_MIN: name = "min"; break;
                        case ast::AGG_SUM: name = "sum"; break;
                        case ast::AGG_AVG: name = "avg"; break;
                        default: name = "agg"; break;
                    }
                }
            }

            sel_cols.push_back({"", name});
        }

        std::vector<OrderByPlan> order_bys;
        for (auto &order : x->order_bys) {
            order_bys.push_back({
                {order->cols->tab_name, order->cols->col_name},
                order->orderby_dir == ast::OrderBy_DESC
            });
        }

        auto agg_plan = std::make_shared<AggregatePlan>(
            scan_plan,
            x->items,
            query->group_cols,
            x->having_conds,
            order_bys,
            sel_cols,
            x->limit,
            x->limit_param_index
        );

        plannerRoot = std::make_shared<DMLPlan>(
            T_select,
            agg_plan,
            std::string(),
            std::vector<Value>(),
            std::vector<Condition>(),
            std::vector<SetClause>()
        );
    } else {
        std::shared_ptr<Plan> projection = generate_select_plan(query, context);

        plannerRoot = std::make_shared<DMLPlan>(
            T_select,
            projection,
            std::string(),
            std::vector<Value>(),
            std::vector<Condition>(),
            std::vector<SetClause>()
        );
    }
    } else {
    throw InternalError("Unexpected field type");
}
return plannerRoot;
}
