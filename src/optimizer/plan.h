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
#include "parser/ast.h"

#include "parser/parser.h"

typedef enum PlanTag{
    T_Invalid = 1,
    T_Help,
    T_ShowTable,
    T_DescTable,
    T_ShowIndex,
    T_CreateTable,
    T_DropTable,
    T_CreateIndex,
    T_DropIndex,
    T_SetKnob,
    T_Insert,
    T_Update,
    T_Delete,
    T_select,
    T_Transaction_begin,
    T_Transaction_commit,
    T_Transaction_abort,
    T_Transaction_rollback,
    T_SeqScan,
    T_IndexScan,
    T_NestLoop,
    T_SortMerge,    // sort merge join
    T_Sort,
    T_Projection,
    T_Filter,
    T_Aggregate,    // 新增：聚合
    T_MinMaxIndexAggregate,   // 新增：索引聚合（MIN/MAX，O(log N) 前驱/首键）
    T_CountIndexAggregate,    // 新增：索引聚合（COUNT，索引条目计数）
    T_Union,        // 新增：Union集合算子
    T_SetIsolationLevel,  // 新增：设置隔离级别
    T_StaticCheckpoint,   // 新增：静态检查点
    T_Load,               // 新增：LOAD 数据装载
    T_Explain,
    T_SetOutputFile  // 新增：SET OUTPUT_FILE ON/OFF
} PlanTag;

// 查询执行计划
class Plan
{
public:
    PlanTag tag;
    mutable size_t rows_ = 0;  // Runtime row count for EXPLAIN ANALYZE
    virtual ~Plan() = default;
};

class ScanPlan : public Plan
{
    public:
        ScanPlan(PlanTag tag, SmManager *sm_manager, std::string tab_name, std::vector<Condition> conds, std::vector<std::string> index_col_names)
        {
            Plan::tag = tag;
            tab_name_ = std::move(tab_name);
            conds_ = std::move(conds);
            TabMeta &tab = sm_manager->db_.get_table(tab_name_);
            cols_ = tab.cols;
            len_ = cols_.back().offset + cols_.back().len;
            fed_conds_ = conds_;
            index_col_names_ = index_col_names;
        
        }
        ~ScanPlan(){}
        // 以下变量同ScanExecutor中的变量
        std::string tab_name_;                     
        std::vector<ColMeta> cols_;                
        std::vector<Condition> conds_;             
        size_t len_;                               
        std::vector<Condition> fed_conds_;
        std::vector<std::string> index_col_names_;

        // ORDER BY + LIMIT 下推到 IndexScan（对齐参考库 rmdb-newwww 的
        // index_scan_satisfies_order + index_order_bys_/index_limit_）：单表索引
        // 扫描且排序列是索引的一列、其前所有索引列均有等值条件时，索引序天然满足
        // ORDER BY，executor 按正/逆序扫描并达到 index_limit_ 行提前短路，避免
        // "全分区扫描 + 全排序"（TPC-C OrderStatus 的 orders 查询按 o_id DESC
        // LIMIT 1 即依赖此优化，否则每笔事务扫 3 万行/仓区）。
        bool index_ordered_ = false;
        TabCol index_order_col_;
        bool index_order_desc_ = false;
        int index_limit_ = -1;   // LIMIT 行数（>0 时 executor 短路；-1 = 不限，仅有序输出）
};

class JoinPlan : public Plan
{
    public:
        JoinPlan(PlanTag tag, std::shared_ptr<Plan> left, std::shared_ptr<Plan> right, std::vector<Condition> conds)
        {
            Plan::tag = tag;
            left_ = std::move(left);
            right_ = std::move(right);
            conds_ = std::move(conds);
            type = INNER_JOIN;
            use_index_join_ = false;
        }
        ~JoinPlan(){}
        // 左节点
        std::shared_ptr<Plan> left_;
        // 右节点
        std::shared_ptr<Plan> right_;
        // 连接条件
        std::vector<Condition> conds_;
        // future TODO: 后续可以支持的连接类型
        JoinType type;
        // INLJ 相关
        bool use_index_join_;                      // 是否使用索引连接
        std::string right_tab_name_;               // 右表表名（INLJ用）
        std::vector<std::string> index_col_names_; // 索引列名（INLJ用）
        // 右表(内表)的剩余条件（INLJ 用）：包含用于填充索引前缀的等值常量条件
        // （如 s_w_id=$1）以及非索引列的残余过滤（如 s_quantity<$5）。
        // 切换到 INLJ 后右表不再作为独立算子执行，这些条件必须交给 INLJ 执行器
        // 施加，否则会丢失过滤导致结果错误。
        std::vector<Condition> right_conds_;
};

class ProjectionPlan : public Plan
{
    public:
        ProjectionPlan(PlanTag tag, std::shared_ptr<Plan> subplan, std::vector<TabCol> sel_cols)
        {
            Plan::tag = tag;
            subplan_ = std::move(subplan);
            sel_cols_ = std::move(sel_cols);
            show_star_ = false;
        }
        ~ProjectionPlan(){}
        std::shared_ptr<Plan> subplan_;
        std::vector<TabCol> sel_cols_;
        bool show_star_;  // EXPLAIN 时是否显示为 [*]
};

class FilterPlan : public Plan
{
    public:
        FilterPlan(std::shared_ptr<Plan> subplan, std::vector<Condition> conds)
        {
            Plan::tag = T_Filter;
            subplan_ = std::move(subplan);
            conds_ = std::move(conds);
        }
        ~FilterPlan(){}
        std::shared_ptr<Plan> subplan_;
        std::vector<Condition> conds_;
};

class SortPlan : public Plan
{
    public:
        SortPlan(PlanTag tag, std::shared_ptr<Plan> subplan, TabCol sel_col, bool is_desc)
        {
            Plan::tag = tag;
            subplan_ = std::move(subplan);
            sel_col_ = sel_col;
            is_desc_ = is_desc;
        }
        ~SortPlan(){}
        std::shared_ptr<Plan> subplan_;
        TabCol sel_col_;
        bool is_desc_;
        
};

// 多列排序计划
class MultiSortPlan : public Plan
{
    public:
        MultiSortPlan(std::shared_ptr<Plan> subplan, 
                     std::vector<TabCol> sort_cols, 
                     std::vector<bool> is_descs)
        {
            Plan::tag = T_Sort;
            subplan_ = std::move(subplan);
            sort_cols_ = std::move(sort_cols);
            is_descs_ = std::move(is_descs);
        }
        ~MultiSortPlan(){}
        std::shared_ptr<Plan> subplan_;
        std::vector<TabCol> sort_cols_;
        std::vector<bool> is_descs_;
};

class AggregatePlan : public Plan
{
    public:
        AggregatePlan(PlanTag tag, std::shared_ptr<Plan> subplan,
                     std::vector<TabCol> sel_cols,
                     std::vector<AggType> agg_types,
                     std::vector<TabCol> group_bys,
                     std::vector<Condition> havings,
                     std::vector<std::string> col_aliases = {},
                     std::vector<bool> is_distinct = {})
        {
            Plan::tag = tag;
            subplan_ = std::move(subplan);
            sel_cols_ = std::move(sel_cols);
            agg_types_ = std::move(agg_types);
            group_bys_ = std::move(group_bys);
            havings_ = std::move(havings);
            col_aliases_ = std::move(col_aliases);
            is_distinct_ = std::move(is_distinct);
            // 若未提供 distinct 信息，默认全部为非 distinct
            if (is_distinct_.empty()) {
                is_distinct_.assign(agg_types_.size(), false);
            }
        }
        ~AggregatePlan(){}
        std::shared_ptr<Plan> subplan_;
        std::vector<TabCol> sel_cols_;
        std::vector<AggType> agg_types_;
        std::vector<TabCol> group_bys_;
        std::vector<Condition> havings_;
        std::vector<std::string> col_aliases_;
        std::vector<bool> is_distinct_;
};

// 索引聚合计划：MIN/MAX（通过 B+ 树前驱/首键 O(log N) 求解）
class MinMaxIndexAggregatePlan : public Plan
{
    public:
        MinMaxIndexAggregatePlan(std::string tab_name,
                                 std::vector<Condition> conds,
                                 std::vector<std::string> index_col_names,
                                 TabCol agg_col,
                                 AggType agg_type,
                                 std::vector<TabCol> output_cols)
        {
            Plan::tag = T_MinMaxIndexAggregate;
            tab_name_ = std::move(tab_name);
            conds_ = std::move(conds);
            index_col_names_ = std::move(index_col_names);
            agg_col_ = std::move(agg_col);
            agg_type_ = agg_type;
            output_cols_ = std::move(output_cols);
        }
        ~MinMaxIndexAggregatePlan() {}
        std::string tab_name_;
        std::vector<Condition> conds_;
        std::vector<std::string> index_col_names_;
        TabCol agg_col_;
        AggType agg_type_;
        std::vector<TabCol> output_cols_;
};

// 索引聚合计划：COUNT（对索引范围内的可见条目计数，不取堆记录）
class CountIndexAggregatePlan : public Plan
{
    public:
        CountIndexAggregatePlan(std::string tab_name,
                                std::vector<Condition> conds,
                                std::vector<std::string> index_col_names,
                                bool count_star,
                                std::vector<TabCol> output_cols)
        {
            Plan::tag = T_CountIndexAggregate;
            tab_name_ = std::move(tab_name);
            conds_ = std::move(conds);
            index_col_names_ = std::move(index_col_names);
            count_star_ = count_star;
            output_cols_ = std::move(output_cols);
        }
        ~CountIndexAggregatePlan() {}
        std::string tab_name_;
        std::vector<Condition> conds_;
        std::vector<std::string> index_col_names_;
        bool count_star_ = false;
        std::vector<TabCol> output_cols_;
};

// LIMIT 计划节点
class LimitPlan : public Plan
{
    public:
        LimitPlan(std::shared_ptr<Plan> subplan, int limit)
        {
            Plan::tag = T_Sort;  // 复用已有 tag
            subplan_ = std::move(subplan);
            limit_ = limit;
        }
        ~LimitPlan(){}
        std::shared_ptr<Plan> subplan_;
        int limit_;
};

// dml语句，包括insert; delete; update; select语句　
class DMLPlan : public Plan
{
    public:
        DMLPlan(PlanTag tag, std::shared_ptr<Plan> subplan,std::string tab_name,
                std::vector<Value> values, std::vector<Condition> conds,
                std::vector<SetClause> set_clauses)
        {
            Plan::tag = tag;
            subplan_ = std::move(subplan);
            tab_name_ = std::move(tab_name);
            values_ = std::move(values);
            conds_ = std::move(conds);
            set_clauses_ = std::move(set_clauses);
        }
        ~DMLPlan(){}
        std::shared_ptr<Plan> subplan_;
        std::string tab_name_;
        std::vector<Value> values_;
        std::vector<Condition> conds_;
        std::vector<SetClause> set_clauses_;
};

// ddl语句, 包括create/drop table; create/drop index;
class DDLPlan : public Plan
{
    public:
        DDLPlan(PlanTag tag, std::string tab_name, std::vector<std::string> col_names, std::vector<ColDef> cols)
        {
            Plan::tag = tag;
            tab_name_ = std::move(tab_name);
            cols_ = std::move(cols);
            tab_col_names_ = std::move(col_names);
        }
        ~DDLPlan(){}
        std::string tab_name_;
        std::vector<std::string> tab_col_names_;
        std::vector<ColDef> cols_;
};

// help; show tables; desc tables; begin; abort; commit; rollback语句对应的plan
class OtherPlan : public Plan
{
    public:
        OtherPlan(PlanTag tag, std::string tab_name)
        {
            Plan::tag = tag;
            tab_name_ = std::move(tab_name);            
        }
        ~OtherPlan(){}
        std::string tab_name_;
};

// Set Knob Plan
class SetKnobPlan : public Plan
{
    public:
        SetKnobPlan(ast::SetKnobType knob_type, bool bool_value) {
            Plan::tag = T_SetKnob;
            set_knob_type_ = knob_type;
            bool_value_ = bool_value;
        }
    ast::SetKnobType set_knob_type_;
    bool bool_value_;
};

// 设置隔离级别的计划
class SetIsolationLevelPlan : public Plan
{
    public:
        SetIsolationLevelPlan(ast::SvIsolationLevel level) {
            Plan::tag = T_SetIsolationLevel;
            isolation_level_ = level;
        }
    ast::SvIsolationLevel isolation_level_;
};

// SET OUTPUT_FILE ON/OFF 计划
class SetOutputFilePlan : public Plan
{
    public:
        SetOutputFilePlan(bool on) {
            Plan::tag = T_SetOutputFile;
            output_file_on_ = on;
        }
    bool output_file_on_;
};

// LOAD 数据装载计划
class LoadPlan : public Plan
{
    public:
        LoadPlan(std::string file_name, std::string tab_name) {
            Plan::tag = T_Load;
            file_name_ = std::move(file_name);
            tab_name_ = std::move(tab_name);
        }
    std::string file_name_;
    std::string tab_name_;
};

class ExplainPlan : public Plan
{
    public:
        ExplainPlan(bool analyze, std::shared_ptr<Plan> subplan, 
                    std::map<std::string, std::string> table_to_alias = {})
        {
            Plan::tag = T_Explain;
            analyze_ = analyze;
            subplan_ = std::move(subplan);
            table_to_alias_ = std::move(table_to_alias);
        }
        ~ExplainPlan(){}
        bool analyze_;
        std::shared_ptr<Plan> subplan_;
        std::map<std::string, std::string> table_to_alias_;  // 真实表名 -> 别名
};

// Union plan: 合并多个子计划的结果并去重
class UnionPlan : public Plan
{
    public:
        UnionPlan(std::vector<std::shared_ptr<Plan>> subplans,
                  std::vector<ColMeta> output_cols,
                  size_t output_len)
        {
            Plan::tag = T_Union;
            subplans_ = std::move(subplans);
            output_cols_ = std::move(output_cols);
            output_len_ = output_len;
        }
        ~UnionPlan(){}
        std::vector<std::shared_ptr<Plan>> subplans_;  // 各分支的执行计划
        std::vector<ColMeta> output_cols_;              // 输出列元信息（统一后的类型）
        size_t output_len_;                            // 输出记录长度
};

class plannerInfo{
    public:
    std::shared_ptr<ast::SelectStmt> parse;
    std::vector<Condition> where_conds;
    std::vector<TabCol> sel_cols;
    std::shared_ptr<Plan> plan;
    std::vector<std::shared_ptr<Plan>> table_scan_executors;
    std::vector<SetClause> set_clauses;
    plannerInfo(std::shared_ptr<ast::SelectStmt> parse_):parse(std::move(parse_)){}

};
