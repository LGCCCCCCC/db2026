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

#include "execution_defs.h"
#include "record/rm.h"
#include "system/sm.h"
#include "common/context.h"
#include "common/common.h"
#include "optimizer/plan.h"
#include "executor_abstract.h"
#include "transaction/transaction_manager.h"
#include "optimizer/planner.h"

class Planner;

class QlManager {
   private:
    SmManager *sm_manager_;
    TransactionManager *txn_mgr_;
    Planner *planner_;

   public:
    QlManager(SmManager *sm_manager, TransactionManager *txn_mgr, Planner *planner) 
        : sm_manager_(sm_manager),  txn_mgr_(txn_mgr), planner_(planner) {}

    void run_mutli_query(std::shared_ptr<Plan> plan, Context *context);
    void run_cmd_utility(std::shared_ptr<Plan> plan, txn_id_t *txn_id, Context *context);
    void run_explain(std::shared_ptr<Plan> plan, Context *context);
    void select_from(std::unique_ptr<AbstractExecutor> executorTreeRoot, std::vector<TabCol> sel_cols,
                        Context *context);
    void run_load(std::shared_ptr<LoadPlan> plan, Context *context);

    void run_dml(std::unique_ptr<AbstractExecutor> exec);

   private:
    void execute_and_collect_stats(std::shared_ptr<Plan> plan, Context *context);
    void collect_stats_helper(std::shared_ptr<Plan> plan, Context *context);
    void reset_row_counts(std::shared_ptr<Plan> plan);
    void count_rows_recursive(std::shared_ptr<Plan> plan);
    void multiply_row_counts(std::shared_ptr<Plan> plan, size_t multiplier);
    void update_scan_rows(std::shared_ptr<Plan> plan, size_t rows);
    std::string format_plan_without_stats(std::shared_ptr<Plan> plan, const std::map<std::string, std::string>& table_to_alias);
    std::string format_plan_with_stats(std::shared_ptr<Plan> plan, const std::map<std::string, std::string>& table_to_alias);
    std::string format_plan_recursive(std::shared_ptr<Plan> plan, int depth, bool with_stats, const std::map<std::string, std::string>& table_to_alias);
    void collect_table_names(std::shared_ptr<Plan> plan, std::set<std::string>& tables);
    std::string comp_op_to_str(CompOp op);
    std::string value_to_str(const Value& val);
    std::string get_display_name(const std::string& table_name, const std::map<std::string, std::string>& table_to_alias);
    std::string cond_to_str(const Condition& cond, const std::map<std::string, std::string>& table_to_alias);
};
