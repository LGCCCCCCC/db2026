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
// 文件头注释（2026 线下功能题备赛专用，仅增加注释，未改动任何定义）
// ----------------------------------------------------------------------------
// 文件作用：查询规划器（Planner）类声明。负责 AST/Query → 物理执行计划
//           （Plan 树）的生成与优化，含逻辑优化（谓词下推）与物理优化
//           （连接算法选择、索引选择、投影下推、索引聚合改写等）。
//
// 关键成员/接口：
//   enable_nestedloop_join / enable_sortmerge_join —— 连接算法原子开关
//        （SET ENABLE_NESTLOOP / ENABLE_SORTMERGE 写入；第 12 章再加 enable_hashjoin_join）
//   do_planner           —— 总入口
//   logical_optimization —— 逻辑优化（谓词下推 / 等值常量传递）
//   physical_optimization—— 物理优化
//   make_one_rel         —— 连接树生成（join 方式选择处）
//   check_index_join     —— 检查右表能否走索引连接（INLJ）
//   generate_sort_plan / generate_select_plan / generate_union_plan —— 各子计划生成
//
// 涉及章节（《2026年线下功能题完整修改方案.md》第 X 章对应修改点）：
//   第 10 章 窗口函数   —— 新增窗口计划生成函数声明
//   第 12 章 Hash Join  —— 新增 enable_hashjoin_join 开关 + setter
// ============================================================================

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
    // 构造函数：绑定存储管理器（用于获取表/索引元数据）
    Planner(SmManager *sm_manager) : sm_manager_(sm_manager) {}


    // 规划总入口：按 Query 的 AST 类型分发生成执行计划（DDL/DML/SELECT/UNION/EXPLAIN）
    std::shared_ptr<Plan> do_planner(std::shared_ptr<Query> query, Context *context);

    // 设置嵌套循环连接开关（SET ENABLE_NESTLOOP 写入；并发安全，atomic 存储）
    void set_enable_nestedloop_join(bool set_val) { enable_nestedloop_join.store(set_val); }
    
    // 设置排序归并连接开关（SET ENABLE_SORTMERGE 写入；并发安全，atomic 存储）
    void set_enable_sortmerge_join(bool set_val) { enable_sortmerge_join.store(set_val); }
    
   private:
    // 逻辑优化：谓词分类（单表/连接）与等值常量传递（谓词下推的前置步骤）
    std::shared_ptr<Query> logical_optimization(std::shared_ptr<Query> query, Context *context);
    // 物理优化：连接树生成 + 聚合/排序/LIMIT 计划包裹 + 索引聚合改写
    std::shared_ptr<Plan> physical_optimization(std::shared_ptr<Query> query, Context *context);

    // 生成连接树（表扫描 -> JoinPlan 左深树；join 方式 NLJ/SMJ 在此选择）
    std::shared_ptr<Plan> make_one_rel(std::shared_ptr<Query> query);

    // 生成排序计划：多列 MultiSortPlan；满足条件时把 ORDER BY/LIMIT 下推到 IndexScan
    std::shared_ptr<Plan> generate_sort_plan(std::shared_ptr<Query> query, std::shared_ptr<Plan> plan);
    
    // 生成 SELECT 查询计划：逻辑优化 + 物理优化 + 顶层投影（含投影下推）
    std::shared_ptr<Plan> generate_select_plan(std::shared_ptr<Query> query, Context *context);

    // 生成 UNION 计划：各分支子计划 + 列数/类型校验 + 统一输出列 + 排序包裹
    std::shared_ptr<Plan> generate_union_plan(std::shared_ptr<ast::UnionStmt> union_stmt, Context *context);

    // 提取计划树顶层输出列的元信息（递归按投影/扫描/聚合/连接组合）
    std::vector<ColMeta> get_plan_output_cols(std::shared_ptr<Plan> plan);

    // INLJ 检测：检查右表是否可以使用索引连接
    void check_index_join(std::shared_ptr<JoinPlan> join_plan);

    // Helper functions for optimization
    // 投影下推：穿透 Sort/Limit 找到 Join，把所需列递归下推到各子树叶子（加 Project）
    std::shared_ptr<Plan> apply_projection_pushdown(std::shared_ptr<Plan> plan, const std::vector<TabCol>& required_cols);
    // SELECT * 投影下推：给 Join 各叶子子树添加包含全列的 Project（用于 EXPLAIN 显示 [*]）
    std::shared_ptr<Plan> apply_projection_pushdown_star(std::shared_ptr<Plan> plan);
    // 收集计划树涉及的全部表名（穿透 Filter/Project 至 Scan/Join 叶子）
    void collect_table_names_from_plan(std::shared_ptr<Plan> plan, std::set<std::string>& tables);
    // 按 (表名.列名) 去重列列表
    void remove_duplicate_cols(std::vector<TabCol>& cols);
    // 统计计划树叶子节点总列数（ScanPlan 列数之和）
    size_t get_all_cols_count(std::shared_ptr<Plan> plan);


    // int get_indexNo(std::string tab_name, std::vector<Condition> curr_conds);
    // 索引选择（最左匹配）：按当前表条件挑选可用索引，输出索引全部列名
    bool get_index_cols(std::string tab_name, std::vector<Condition> curr_conds, std::vector<std::string>& index_col_names);

    // 索引聚合改写：单表 MIN/MAX 且聚合列前所有索引列均有等值条件时，
    // 用 B+ 树前驱/首键 O(log N) 求解，避免全表哈希聚合。
    std::shared_ptr<Plan> try_minmax_index_aggregate(std::shared_ptr<Query> query, std::shared_ptr<Plan> scan_plan, Context *context);
    // 索引聚合改写：单表 COUNT 且索引首列有等值条件时，对索引条目计数。
    std::shared_ptr<Plan> try_count_index_aggregate(std::shared_ptr<Query> query, std::shared_ptr<Plan> scan_plan, Context *context);

    // AST 字面量类型 -> 存储列类型（ColType）的转换表映射
    ColType interp_sv_type(ast::SvType sv_type) {
        std::map<ast::SvType, ColType> m = {
            {ast::SV_TYPE_INT, TYPE_INT}, {ast::SV_TYPE_FLOAT, TYPE_FLOAT}, {ast::SV_TYPE_STRING, TYPE_STRING}};
        return m.at(sv_type);
    }
};
