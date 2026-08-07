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
#include <unordered_map>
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
    // 表名
    std::vector<std::string> tables;
    std::unordered_map<std::string, std::string> alias_to_table;
    std::unordered_map<std::string, std::string> table_to_alias;
    bool is_explain_analyze = false;
    bool select_all = false;
    std::vector<std::shared_ptr<Query>> union_branches;
    std::vector<std::shared_ptr<ast::OrderBy>> union_order_bys;
    std::vector<ColMeta> union_cols;
    std::vector<std::shared_ptr<ast::SelectItem>> select_items;
    std::vector<std::string> output_names;
    std::vector<TabCol> group_cols;
    std::vector<Condition> having_conds;
    bool has_aggregate = false;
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
    const std::vector<Value> *prepared_params_ = nullptr;
public:
    Analyze(SmManager *sm_manager) : sm_manager_(sm_manager){}
    ~Analyze(){}

    std::shared_ptr<Query> do_analyze(std::shared_ptr<ast::TreeNode> root,
                                      const std::vector<Value> *prepared_params = nullptr);

private:
    std::shared_ptr<Query> do_analyze_impl(std::shared_ptr<ast::TreeNode> root);
    TabCol check_column(const std::vector<ColMeta> &all_cols, TabCol target,
                        const std::unordered_map<std::string, std::string> &alias_to_table = {});
    void get_all_cols(const std::vector<std::string> &tab_names, std::vector<ColMeta> &all_cols);
    void get_clause(const std::vector<std::shared_ptr<ast::BinaryExpr>> &sv_conds, std::vector<Condition> &conds);
    void check_clause(const std::vector<std::string> &tab_names, std::vector<Condition> &conds,
                      const std::unordered_map<std::string, std::string> &alias_to_table = {});
    Value convert_sv_value(const std::shared_ptr<ast::Value> &sv_val);
    Value convert_predicate_value(const std::shared_ptr<ast::Expr> &expr);
    CompOp convert_sv_comp_op(ast::SvCompOp op);
};

