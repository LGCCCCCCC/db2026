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

#include <atomic>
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

    // C1：SET ENABLE_NESTLOOP / ENABLE_SORTMERGE 可被并发语句（SetKnobPlan）修改，
    // 而查询路径在 plan 时读取这两个开关 —— 普通 bool 会形成数据竞争。改 atomic。
    std::atomic<bool> enable_nestedloop_join{true};
    std::atomic<bool> enable_sortmerge_join{false};

   public:
    Planner(SmManager *sm_manager) : sm_manager_(sm_manager) {}


    std::shared_ptr<Plan> do_planner(std::shared_ptr<Query> query, Context *context);

    void set_enable_nestedloop_join(bool set_val) { enable_nestedloop_join.store(set_val); }
    
    void set_enable_sortmerge_join(bool set_val) { enable_sortmerge_join.store(set_val); }
    
   private:
    std::shared_ptr<Query> logical_optimization(std::shared_ptr<Query> query, Context *context);
    std::shared_ptr<Plan> physical_optimization(std::shared_ptr<Query> query, Context *context);

    std::shared_ptr<Plan> make_one_rel(std::shared_ptr<Query> query);

    std::shared_ptr<Plan> generate_sort_plan(std::shared_ptr<Query> query, std::shared_ptr<Plan> plan);
    
    std::shared_ptr<Plan> generate_select_plan(std::shared_ptr<Query> query, Context *context);

    std::shared_ptr<Plan> generate_union_plan(std::shared_ptr<ast::UnionStmt> union_stmt, Context *context);

    std::vector<ColMeta> get_plan_output_cols(std::shared_ptr<Plan> plan);

    // INLJ 检测：检查右表是否可以使用索引连接
    void check_index_join(std::shared_ptr<JoinPlan> join_plan);

    // Helper functions for optimization
    std::shared_ptr<Plan> apply_projection_pushdown(std::shared_ptr<Plan> plan, const std::vector<TabCol>& required_cols);
    std::shared_ptr<Plan> apply_projection_pushdown_star(std::shared_ptr<Plan> plan);
    void collect_table_names_from_plan(std::shared_ptr<Plan> plan, std::set<std::string>& tables);
    void remove_duplicate_cols(std::vector<TabCol>& cols);
    size_t get_all_cols_count(std::shared_ptr<Plan> plan);


    // int get_indexNo(std::string tab_name, std::vector<Condition> curr_conds);
    bool get_index_cols(std::string tab_name, std::vector<Condition> curr_conds, std::vector<std::string>& index_col_names);

    // 索引聚合改写：单表 MIN/MAX 且聚合列前所有索引列均有等值条件时，
    // 用 B+ 树前驱/首键 O(log N) 求解，避免全表哈希聚合。
    std::shared_ptr<Plan> try_minmax_index_aggregate(std::shared_ptr<Query> query, std::shared_ptr<Plan> scan_plan, Context *context);
    // 索引聚合改写：单表 COUNT 且索引首列有等值条件时，对索引条目计数。
    std::shared_ptr<Plan> try_count_index_aggregate(std::shared_ptr<Query> query, std::shared_ptr<Plan> scan_plan, Context *context);

    ColType interp_sv_type(ast::SvType sv_type) {
        std::map<ast::SvType, ColType> m = {
            {ast::SV_TYPE_INT, TYPE_INT}, {ast::SV_TYPE_FLOAT, TYPE_FLOAT}, {ast::SV_TYPE_STRING, TYPE_STRING}};
        return m.at(sv_type);
    }
};
