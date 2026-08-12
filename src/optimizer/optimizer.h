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
// 文件作用：查询优化器（Optimizer）——Query → 物理计划树的入口。
//   plan_query 按语句类型分发：
//     Help / ShowTables / Describe / SetKnob / Load / Begin / Commit / Abort
//     → 直接生成 OtherPlan / SetKnobPlan / LoadPlan 等
//     SelectStmt / InsertStmt / DeleteStmt / UpdateStmt / CreateTable / DropTable
//     / CreateIndex / DropIndex / 视图 → 转交 planner_->do_planner 生成执行计划
//
// 对应实现全部在头文件内联（单文件类）。
// ============================================================================

#include <map>

#include "errors.h"
#include "execution/execution.h"
#include "parser/parser.h"
#include "system/sm.h"
#include "common/context.h"
#include "transaction/transaction_manager.h"
#include "planner.h"
#include "plan.h"

class Optimizer {
   private:
    SmManager *sm_manager_;
    Planner *planner_;

   public:
    // 构造函数：绑定存储管理器和查询规划器（成员指针）
    Optimizer(SmManager *sm_manager,  Planner *planner) 
        : sm_manager_(sm_manager),  planner_(planner)
        {}
    
    // 查询计划入口：按 Query 中 AST 节点类型分发生成物理计划。
    // 简单语句（help/show/desc/事务/SET/LOAD/检查点）直接构造对应 Plan；
    // 复杂语句（SELECT/INSERT/UPDATE/DELETE/DDL/UNION）转交 planner_->do_planner。
    std::shared_ptr<Plan> plan_query(std::shared_ptr<Query> query, Context *context) {
        if (auto x = std::dynamic_pointer_cast<ast::Help>(query->parse)) {
            // help;
            return std::make_shared<OtherPlan>(T_Help, std::string());
        } else if (auto x = std::dynamic_pointer_cast<ast::ShowTables>(query->parse)) {
            // show tables;
            return std::make_shared<OtherPlan>(T_ShowTable, std::string());
        } else if (auto x = std::dynamic_pointer_cast<ast::DescTable>(query->parse)) {
            // desc table;
            return std::make_shared<OtherPlan>(T_DescTable, x->tab_name);
        } else if (auto x = std::dynamic_pointer_cast<ast::TxnBegin>(query->parse)) {
            // begin;
            return std::make_shared<OtherPlan>(T_Transaction_begin, std::string());
        } else if (auto x = std::dynamic_pointer_cast<ast::TxnAbort>(query->parse)) {
            // abort;
            return std::make_shared<OtherPlan>(T_Transaction_abort, std::string());
        } else if (auto x = std::dynamic_pointer_cast<ast::TxnCommit>(query->parse)) {
            // commit;
            return std::make_shared<OtherPlan>(T_Transaction_commit, std::string());
        } else if (auto x = std::dynamic_pointer_cast<ast::TxnRollback>(query->parse)) {
            // rollback;
            return std::make_shared<OtherPlan>(T_Transaction_rollback, std::string());
        } else if (auto x = std::dynamic_pointer_cast<ast::SetStmt>(query->parse)) {
            // Set Knob Plan
            return std::make_shared<SetKnobPlan>(x->set_knob_type_, x->bool_val_);
        } else if (auto x = std::dynamic_pointer_cast<ast::SetIsolationLevelStmt>(query->parse)) {
            // Set Isolation Level Plan
            return std::make_shared<SetIsolationLevelPlan>(x->isolation_level_);
        } else if (auto x = std::dynamic_pointer_cast<ast::SetOutputFileStmt>(query->parse)) {
            // Set Output File Plan
            return std::make_shared<SetOutputFilePlan>(x->output_file_on_);
        } else if (auto x = std::dynamic_pointer_cast<ast::CreateStaticCheckpoint>(query->parse)) {
            // Static Checkpoint
            return std::make_shared<OtherPlan>(T_StaticCheckpoint, std::string());
        } else if (auto x = std::dynamic_pointer_cast<ast::LoadStmt>(query->parse)) {
            // LOAD file INTO table
            return std::make_shared<LoadPlan>(x->file_name, x->tab_name);
        } else {
            return planner_->do_planner(query, context);
        }
    }

};
