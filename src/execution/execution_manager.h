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
// 文件作用：查询执行管理器（QlManager）类声明——语句执行分发中心：
//   run_mutli_query —— 执行一个物理计划树（DML/DDL/SET 等）
//   run_dml        —— 执行 DML 计划（insert/delete/update 执行器驱动）
//   select_from    —— 驱动 SELECT 执行器树，输出到 wire/CLI（第 0.3 节
//                     NULL 透传的输出端在此消费 null_flags()）
//   run_load       —— LOAD 批量导入
//   run_explain    —— EXPLAIN / EXPLAIN ANALYZE
//   execute_and_collect_stats / collect_stats_helper —— ANALYZE 行数统计
//
// 对应实现：execution_manager.cpp。
// 涉及章节：第 9 章视图（run_mutli_query 内视图 DDL 分支）、第 10 章窗口
//   （select_from 的 captions）、第 12 章 Hash Join（SetKnobPlan 分支）。
// ============================================================================

#include <cassert>
#include <cstdint>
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
    // 构造函数：绑定存储管理器 / 事务管理器 / 规划器（成员指针）
    QlManager(SmManager *sm_manager, TransactionManager *txn_mgr, Planner *planner) 
        : sm_manager_(sm_manager),  txn_mgr_(txn_mgr), planner_(planner) {}

    // 执行 DDL 计划（create/drop table、create/drop index），由 execute_core 调用
    void run_mutli_query(std::shared_ptr<Plan> plan, Context *context);
    // 执行命令类语句：help/show tables/desc/show index/事务控制/静态检查点/
    // SET 旋钮与隔离级别/SET OUTPUT_FILE/LOAD
    void run_cmd_utility(std::shared_ptr<Plan> plan, txn_id_t *txn_id, Context *context);
    // 执行 EXPLAIN / EXPLAIN ANALYZE：仅打印计划树或执行后附带行数统计
    void run_explain(std::shared_ptr<Plan> plan, Context *context);
    // 驱动 SELECT 执行器树：Wire(EXEC_BATCH/EXEC_STREAM) 或 CLI 表格 + output.txt 输出
    void select_from(std::unique_ptr<AbstractExecutor> executorTreeRoot, std::vector<TabCol> sel_cols,
                        Context *context);
    // 执行 LOAD 批量导入：解析 CSV 逐行插入记录与索引（去 WAL 化，结束统一 flush）
    void run_load(std::shared_ptr<LoadPlan> plan, Context *context, txn_id_t *txn_id = nullptr);

    // 执行 DML 计划（insert/delete/update）：驱动对应执行器取一次结果
    void run_dml(std::unique_ptr<AbstractExecutor> exec);

   private:
    // ===== EXPLAIN ANALYZE 行数统计辅助 =====
    // 执行计划并收集各节点行数（临时禁用 SSI 追踪，避免统计扫描污染依赖状态）
    void execute_and_collect_stats(std::shared_ptr<Plan> plan, Context *context);
    // 递归统计：穿透 Sort/Limit，Project/Join/Filter/Scan 各按语义统计输出行数
    void collect_stats_helper(std::shared_ptr<Plan> plan, Context *context);
    // 递归清零各节点 rows_ 计数
    void reset_row_counts(std::shared_ptr<Plan> plan);
    // 递归计数行数（保留函数，供统计辅助使用）
    void count_rows_recursive(std::shared_ptr<Plan> plan);
    // 递归将子树行数乘以 multiplier（NLJ 内表被外表每行重复扫描）
    void multiply_row_counts(std::shared_ptr<Plan> plan, size_t multiplier);
    // 递归更新 Scan 节点行数（INLJ 命中行数）
    void update_scan_rows(std::shared_ptr<Plan> plan, size_t rows);
    // EXPLAIN：不带行数统计的计划树文本
    std::string format_plan_without_stats(std::shared_ptr<Plan> plan, const std::map<std::string, std::string>& table_to_alias);
    // EXPLAIN ANALYZE：附带 rows= 统计的计划树文本
    std::string format_plan_with_stats(std::shared_ptr<Plan> plan, const std::map<std::string, std::string>& table_to_alias);
    // 递归格式化计划树（穿透 Sort/Limit；Project/Filter/Scan/Join 按约定输出）
    std::string format_plan_recursive(std::shared_ptr<Plan> plan, int depth, bool with_stats, const std::map<std::string, std::string>& table_to_alias);
    // 收集计划树涉及的表名（穿透 Filter/Project 至 Scan/Join 叶子）
    void collect_table_names(std::shared_ptr<Plan> plan, std::set<std::string>& tables);
    // 比较运算符枚举转字符串（EXPLAIN 输出用）
    std::string comp_op_to_str(CompOp op);
    // 值转字符串（INT 十进制 / FLOAT %f / STRING 带引号，EXPLAIN 输出用）
    std::string value_to_str(const Value& val);
    // 表名显示名：命中别名映射返回别名，否则返回原表名
    std::string get_display_name(const std::string& table_name, const std::map<std::string, std::string>& table_to_alias);
};

class LogManager;

// ===== 静态检查点（显式 SQL 与后台自动 checkpoint 共用）=====
// 在调用方已持有 checkpoint gate（事务已排空、无在途事务）的前提下完成检查点主体：
//   独占写屏障 → 写 CHECKPOINT 日志（后台 writer 落盘 + fdatasync）→ 刷全部脏页
//   → 原子发布恢复起点偏移 → 记录自动 checkpoint 的 WAL 增量基线。
// 供 QlManager::run_cmd_utility 的 T_StaticCheckpoint 与 rmdb.cpp 的
// try_auto_checkpoint 共用，避免两处维护同一序列。
void run_checkpoint_with_gate(LogManager* log_mgr, SmManager* sm_manager);
// 记录最近一次成功检查点发布的后置偏移（自动 checkpoint 的 WAL 增量阈值判断基线）。
void record_checkpoint_offset(int64_t after_ckpt_offset);
