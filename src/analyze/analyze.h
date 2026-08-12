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
// 文件作用：语义分析层核心定义。含 Query 类（分析器输出，连接规划/执行器的
//           中间表示）与 Analyze 类（AST → Query 的转换器声明）。
//
// Query 类关键字段：
//   conds            —— WHERE 条件（已转 Condition）
//   cols / col_aliases / agg_types —— 投影列 / 别名 / 聚合类型（一一对应）
//   tables / alias_map —— 表名列表 / 别名映射
//   is_select_star   —— 是否 SELECT *
//
// 涉及章节（《2026年线下功能题完整修改方案.md》第 X 章对应修改点）：
//   第 1 章  外连接     —— Query 新增 join_types / join_conds / join_right_tables
//   第 2 章  DISTINCT   —— 新增 distinct 相关字段
//   第 6 章  OR         —— 条件树改造相关字段
//   第 7 章  标量子查询 —— 子查询求值所需字段
//   第 9 章  视图       —— 视图相关处理
//   第 10 章 窗口函数   —— 新增窗口列相关数组（与 cols 对齐）
// ============================================================================

#include <cassert>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "parser/parser.h"
#include "system/sm.h"
#include "common/common.h"

class Query{
    public:
    std::shared_ptr<ast::TreeNode> parse;
    // TODO jointree
    // where条件
    std::vector<Condition> conds;
    // 投影列
    std::vector<TabCol> cols;
    // 投影列的别名（与 cols 一一对应）
    std::vector<std::string> col_aliases;
    // 聚合类型（对应每个投影列）
    std::vector<AggType> agg_types;
    // 聚合是否为 DISTINCT（对应每个投影列，与 agg_types 一一对应）
    std::vector<bool> agg_is_distinct;
    // GROUP BY列
    std::vector<TabCol> group_by_cols;
    // HAVING条件
    std::vector<Condition> having_conds;
    // 表名
    std::vector<std::string> tables;
    // 表别名映射：别名 -> 真实表名
    std::map<std::string, std::string> alias_map;
    // 反向映射：真实表名 -> 别名（用于 EXPLAIN 输出）
    std::map<std::string, std::string> table_to_alias;
    // update 的set 值
    std::vector<SetClause> set_clauses;
    //insert 的values值
    std::vector<Value> values;
    // 是否为 SELECT *
    bool is_select_star = false;

    // 默认构造：仅初始化各容器（parse 由 do_analyze 末尾统一赋值）
    Query(){}

};

class Analyze
{
private:
    SmManager *sm_manager_;
public:
    // 构造函数：绑定系统管理器（表/列元数据查询依赖）
    Analyze(SmManager *sm_manager) : sm_manager_(sm_manager){}
    // 析构：默认
    ~Analyze(){}

    /** @brief 语义分析总入口：AST → Query（含表/列校验、别名解析、条件转换） */
    std::shared_ptr<Query> do_analyze(std::shared_ptr<ast::TreeNode> root);

private:
    /** @brief 校验列存在性并推断/回填真实表名（未限定表名时按列名唯一推断） */
    TabCol check_column(const std::vector<ColMeta> &all_cols, TabCol target);
    /** @brief 收集各表全部列元数据到 all_cols（按 FROM 顺序） */
    void get_all_cols(const std::vector<std::string> &tab_names, std::vector<ColMeta> &all_cols);
    /** @brief 将 AST 条件树列表转为 Condition 列表（运算符/字面量转换） */
    void get_clause(const std::vector<std::shared_ptr<ast::BinaryExpr>> &sv_conds, std::vector<Condition> &conds);
    /** @brief 校验条件列存在性与类型兼容性（并初始化 rhs 的 raw 缓冲） */
    void check_clause(const std::vector<std::string> &tab_names, std::vector<Condition> &conds);
    /** @brief AST 字面量 → Value（int/float/string 分派） */
    Value convert_sv_value(const std::shared_ptr<ast::Value> &sv_val);
    /** @brief AST 比较运算符 → CompOp */
    CompOp convert_sv_comp_op(ast::SvCompOp op);
};

