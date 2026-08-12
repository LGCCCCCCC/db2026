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

#include <cassert>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
#include <set>

#include "execution/execution_defs.h"
#include "execution/execution_manager.h"
#include "record/rm.h"
#include "system/sm.h"
#include "common/context.h"
#include "plan.h"
#include "parser/parser.h"
#include "common/common.h"
#include "analyze/analyze.h"

class Planner {
   private:
    SmManager *sm_manager_;

    bool enable_nestedloop_join = true;
    bool enable_sortmerge_join = false;
    bool enable_hash_join = false;

   public:
    Planner(SmManager *sm_manager) : sm_manager_(sm_manager) {}


    std::shared_ptr<Plan> do_planner(std::shared_ptr<Query> query, Context *context);

    void set_enable_nestedloop_join(bool set_val) { enable_nestedloop_join = set_val; }
    
    void set_enable_sortmerge_join(bool set_val) { enable_sortmerge_join = set_val; }

    void set_enable_hash_join(bool set_val) { enable_hash_join = set_val; }
    
   private:
    std::shared_ptr<Query> logical_optimization(std::shared_ptr<Query> query, Context *context);
    std::shared_ptr<Plan> physical_optimization(std::shared_ptr<Query> query, Context *context);

    std::shared_ptr<Plan> make_one_rel(std::shared_ptr<Query> query);

    std::shared_ptr<Plan> generate_sort_plan(std::shared_ptr<Query> query, std::shared_ptr<Plan> plan);

    // ORDER BY/LIMIT 索引下推（简化版）：单表 + 无聚合/DISTINCT + ORDER BY 单列 ASC 匹配索引首列时，
    // 将底层 SeqScan 替换为 IndexScan（B+ 树天然升序）并跳过 SortPlan
    bool try_order_by_index_pushdown(std::shared_ptr<Plan>& plan, std::shared_ptr<Query> query);
    
    std::shared_ptr<Plan> generate_select_plan(std::shared_ptr<Query> query, Context *context);

    std::shared_ptr<Plan> generate_union_plan(std::shared_ptr<ast::UnionStmt> union_stmt, Context *context);

    std::vector<ColMeta> get_plan_output_cols(std::shared_ptr<Plan> plan);

    // INLJ 检测：检查右表是否可以使用索引连接
    void check_index_join(std::shared_ptr<JoinPlan> join_plan);

    // ===== WHERE 子查询（IN / EXISTS）改写为 SemiJoin / AntiJoin =====
    // 从 query->conds 中提取子查询条件（返回提取的列表并从 conds 移除）
    std::vector<Condition> extract_subquery_conds(std::shared_ptr<Query> query);
    // 生成子查询 SemiJoin/AntiJoin 计划：outer_plan 为左子树，子查询计划为右子树
    std::shared_ptr<Plan> build_subquery_semi_join(std::shared_ptr<Plan> outer_plan,
                                                   std::shared_ptr<Query> query,
                                                   const Condition& scond);

    // Helper functions for optimization
    std::shared_ptr<Plan> apply_projection_pushdown(std::shared_ptr<Plan> plan, const std::vector<TabCol>& required_cols);
    std::shared_ptr<Plan> apply_projection_pushdown_star(std::shared_ptr<Plan> plan);
    void collect_table_names_from_plan(std::shared_ptr<Plan> plan, std::set<std::string>& tables);
    void remove_duplicate_cols(std::vector<TabCol>& cols);
    size_t get_all_cols_count(std::shared_ptr<Plan> plan);


    // int get_indexNo(std::string tab_name, std::vector<Condition> curr_conds);
    bool get_index_cols(std::string tab_name, std::vector<Condition> curr_conds, std::vector<std::string>& index_col_names);

    ColType interp_sv_type(ast::SvType sv_type) {
        std::map<ast::SvType, ColType> m = {
            {ast::SV_TYPE_INT, TYPE_INT}, {ast::SV_TYPE_FLOAT, TYPE_FLOAT}, {ast::SV_TYPE_STRING, TYPE_STRING}};
        return m.at(sv_type);
    }
};
