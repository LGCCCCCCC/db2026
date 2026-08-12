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
    // 多行插入值（每行一个 vector<Value>）
    std::vector<std::vector<Value>> multi_values;
    // 指定插入列（空 = 全列插入）
    std::vector<std::string> insert_col_names;
    // 是否为 SELECT *
    bool is_select_star = false;

    // ===== 外连接（LEFT/RIGHT/FULL JOIN）支持 =====
    struct JoinClauseInfo {
        JoinType type;                       // LEFT_JOIN / RIGHT_JOIN / FULL_JOIN
        std::vector<Condition> on_conds;     // 本 JOIN 子句的 ON 条件（已做别名转换与列检查）
    };
    // 外连接 JOIN 子句（顺序与 FROM 后的 JOIN 子句顺序一一对应）
    std::vector<JoinClauseInfo> join_clauses;
    // 是否存在外连接（true 时 ON 不并入 WHERE，走独立左深树）
    bool has_outer_join = false;

    Query(){}

};

class Analyze
{
private:
    SmManager *sm_manager_;
    // 当前分析 SELECT 的外层表（子查询分析时用于支持相关引用列检查）
    std::vector<std::string> outer_tables_;
public:
    Analyze(SmManager *sm_manager) : sm_manager_(sm_manager){}
    ~Analyze(){}

    std::shared_ptr<Query> do_analyze(std::shared_ptr<ast::TreeNode> root,
                                      const std::vector<std::string>& outer_tables = {});

private:
    TabCol check_column(const std::vector<ColMeta> &all_cols, TabCol target);
    void get_all_cols(const std::vector<std::string> &tab_names, std::vector<ColMeta> &all_cols);
    void get_clause(const std::vector<std::shared_ptr<ast::TreeNode>> &sv_conds, std::vector<Condition> &conds);
    void check_clause(const std::vector<std::string> &tab_names, std::vector<Condition> &conds);
    void check_cond_node(const std::vector<ColMeta>& all_cols, Condition& cond);
    Value convert_sv_value(const std::shared_ptr<ast::Value> &sv_val);
    CompOp convert_sv_comp_op(ast::SvCompOp op);
    Condition convert_cond_node(const std::shared_ptr<ast::TreeNode>& node);
};

