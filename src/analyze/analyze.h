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
#include <map>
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
    std::vector<SelectField> select_fields;
    std::vector<TabCol> group_cols;
    std::vector<HavingCond> having_conds;
    std::vector<OrderByField> order_by_fields;
    std::vector<ColMeta> output_cols;
    // 表名
    std::vector<std::string> tables;
    std::vector<ast::TableRef> table_refs;
    std::map<std::string, std::string> alias_to_table;
    std::map<std::string, std::string> table_to_alias;
    bool select_all = false;
    bool is_explain_analyze = false;
    bool has_aggregate = false;
    bool has_group = false;
    bool has_having = false;
    bool has_order = false;
    bool has_limit = false;
    int limit = 0;
    std::vector<std::shared_ptr<Query>> union_queries;
    std::vector<ColMeta> union_input_cols;
    std::vector<ColMeta> union_cols;
    std::vector<size_t> union_project_idxs;
    std::string union_alias;
    // update 的set 值
    std::vector<SetClause> set_clauses;
    //insert 的values值
    std::vector<Value> values;

    Query(){}

};

class Analyze
{
private:
    SmManager *sm_manager_;
public:
    Analyze(SmManager *sm_manager) : sm_manager_(sm_manager){}
    ~Analyze(){}

    std::shared_ptr<Query> do_analyze(std::shared_ptr<ast::TreeNode> root);

private:
    void analyze_select(const std::shared_ptr<ast::SelectStmt> &select, Query &query);
    void analyze_union(const std::shared_ptr<ast::UnionStmt> &select, Query &query);
    SelectField convert_select_expr(const std::shared_ptr<ast::SelectExpr> &expr,
                                    const std::vector<ColMeta> &all_cols,
                                    const Query &query,
                                    bool allow_alias_ref = false);
    HavingCond convert_having_cond(const std::shared_ptr<ast::HavingCond> &cond,
                                   const std::vector<ColMeta> &all_cols,
                                   const Query &query);
    bool is_group_col(const std::vector<TabCol> &group_cols, const TabCol &col);
    std::string select_field_name(const SelectField &field);
    std::vector<ColMeta> build_output_cols(const std::vector<SelectField> &select_fields,
                                           const std::vector<ColMeta> &all_cols);
    ColMeta merge_union_col(const ColMeta &lhs, const ColMeta &rhs);
    ColMeta get_col_meta(const std::vector<ColMeta> &all_cols, const TabCol &target);
    TabCol check_column(const std::vector<ColMeta> &all_cols, TabCol target,
                        const std::map<std::string, std::string> &alias_to_table = {});
    void get_all_cols(const std::vector<std::string> &tab_names, std::vector<ColMeta> &all_cols);
    void get_clause(const std::vector<std::shared_ptr<ast::BinaryExpr>> &sv_conds, std::vector<Condition> &conds);
    void check_clause(const std::vector<std::string> &tab_names, std::vector<Condition> &conds,
                      const std::map<std::string, std::string> &alias_to_table = {});
    Value convert_sv_value(const std::shared_ptr<ast::Value> &sv_val);
    CompOp convert_sv_comp_op(ast::SvCompOp op);
};
