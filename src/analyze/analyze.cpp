/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#include "analyze.h"

/**
 * @description: 分析器，进行语义分析和查询重写，需要检查不符合语义规定的部分
 * @param {shared_ptr<ast::TreeNode>} parse parser生成的结果集
 * @return {shared_ptr<Query>} Query 
 */
std::shared_ptr<Query> Analyze::do_analyze(std::shared_ptr<ast::TreeNode> parse)
{
    std::shared_ptr<Query> query = std::make_shared<Query>();
    if(auto x=std::dynamic_pointer_cast<ast::SelectStmt>(parse))
    {
        analyze_select(x, *query);
    } else if (auto x = std::dynamic_pointer_cast<ast::ExplainAnalyze>(parse)) {
        analyze_select(x->select, *query);
        query->is_explain_analyze = true;
    } else if (auto x = std::dynamic_pointer_cast<ast::UnionStmt>(parse)) {
        analyze_union(x, *query);
    }else if (auto x = std::dynamic_pointer_cast<ast::UpdateStmt>(parse)) {
        /** TODO: */
        // 处理表名
        if (!sm_manager_->db_.is_table(x->tab_name))
            throw TableNotFoundError(x->tab_name);

        query->tables.push_back(x->tab_name);
        // 处理set子句
        SetClause set_clause;
        for (auto &sv_set_clause : x->set_clauses)
        {
            set_clause.lhs = {.tab_name = x->tab_name, .col_name = sv_set_clause->col_name};
            set_clause.rhs = convert_sv_value(sv_set_clause->val);
            set_clause.is_rhs_expr = sv_set_clause->is_rhs_expr;
            set_clause.rhs_add = sv_set_clause->rhs_add;
            if (sv_set_clause->is_rhs_expr) {
                set_clause.rhs_col = {.tab_name = sv_set_clause->rhs_col->tab_name,
                                      .col_name = sv_set_clause->rhs_col->col_name};
            }
            query->set_clauses.push_back(set_clause);
        }
        // 检查set子句中的列是否存在
        std::vector<ColMeta> all_cols;
        get_all_cols(query->tables, all_cols);
        for(auto &set_clause : query->set_clauses) {
            set_clause.lhs = check_column(all_cols, set_clause.lhs);
            if (set_clause.is_rhs_expr) {
                set_clause.rhs_col = check_column(all_cols, set_clause.rhs_col);
                auto lhs_col = get_col_meta(all_cols, set_clause.lhs);
                auto rhs_col = get_col_meta(all_cols, set_clause.rhs_col);
                if (lhs_col.type == TYPE_STRING || rhs_col.type == TYPE_STRING ||
                    set_clause.rhs.type == TYPE_STRING) {
                    throw IncompatibleTypeError(coltype2str(lhs_col.type), coltype2str(TYPE_STRING));
                }
            }
        }

        // 处理where条件
        get_clause(x->conds, query->conds);
        check_clause({x->tab_name}, query->conds);
    }
    else if(auto x = std::dynamic_pointer_cast<ast::DeleteStmt>(parse)) 
    {
        //处理where条件
        get_clause(x->conds,query->conds);
        check_clause({x->tab_name},query->conds);        
    }
    else if(auto x=std::dynamic_pointer_cast<ast::InsertStmt>(parse)) 
    {
        // 处理insert的values值
        for(auto &sv_val:x->vals)
            query->values.push_back(convert_sv_value(sv_val));       
    }
    else if(auto x = std::dynamic_pointer_cast<ast::LoadStmt>(parse))
    {
        if (!sm_manager_->db_.is_table(x->tab_name))
            throw TableNotFoundError(x->tab_name);
        query->tables.push_back(x->tab_name);
    }
    else 
    {
        // do nothing
    }
    query->parse = std::move(parse);
    return query;
}

void Analyze::analyze_select(const std::shared_ptr<ast::SelectStmt> &x, Query &query)
{
    query.select_all = x->select_exprs.empty();
    query.table_refs = x->table_refs;
    if (query.table_refs.empty()) {
        for (auto &tab_name : x->tabs) {
            query.table_refs.emplace_back(tab_name);
        }
    }

    for (auto &ref : query.table_refs) {
        if (!sm_manager_->db_.is_table(ref.tab_name)) {
            throw TableNotFoundError(ref.tab_name);
        }
        query.tables.push_back(ref.tab_name);
        std::string visible_name = ref.alias.empty() ? ref.tab_name : ref.alias;
        if (query.alias_to_table.count(visible_name) != 0) {
            throw AmbiguousColumnError(visible_name);
        }
        query.alias_to_table[visible_name] = ref.tab_name;
        query.alias_to_table[ref.tab_name] = ref.tab_name;
        query.table_to_alias[ref.tab_name] = visible_name;
    }

    std::vector<ColMeta> all_cols;
    get_all_cols(query.tables, all_cols);
    if (query.select_all) {
        for (auto &col : all_cols) {
            TabCol sel_col = {.tab_name = col.tab_name, .col_name = col.name};
            query.cols.push_back(sel_col);
            SelectField field;
            field.col = sel_col;
            query.select_fields.push_back(field);
        }
    } else {
        for (auto &expr : x->select_exprs) {
            auto field = convert_select_expr(expr, all_cols, query);
            if (field.is_agg) {
                query.has_aggregate = true;
            } else {
                query.cols.push_back(field.col);
            }
            query.select_fields.push_back(field);
        }
    }

    for (auto &group_col : x->group_cols) {
        TabCol col = {.tab_name = group_col->tab_name, .col_name = group_col->col_name};
        if (col.tab_name.empty()) {
            bool found_alias = false;
            for (auto &field : query.select_fields) {
                if (!field.alias.empty() && field.alias == col.col_name) {
                    if (field.is_agg) {
                        throw RMDBError("Aggregate alias in group by");
                    }
                    query.group_cols.push_back(field.col);
                    found_alias = true;
                    break;
                }
            }
            if (found_alias) {
                continue;
            }
        }
        query.group_cols.push_back(check_column(all_cols, col, query.alias_to_table));
    }
    query.has_group = !query.group_cols.empty();

    for (auto &having_cond : x->having_conds) {
        auto cond = convert_having_cond(having_cond, all_cols, query);
        if (cond.lhs.is_agg || (!cond.is_rhs_val && cond.rhs.is_agg)) {
            query.has_aggregate = true;
        }
        query.having_conds.push_back(cond);
    }
    query.has_having = !query.having_conds.empty();

    if (x->order) {
        for (auto &item : x->order->items) {
            OrderByField order;
            order.field = convert_select_expr(item.expr, all_cols, query, true);
            order.is_desc = item.orderby_dir == ast::OrderBy_DESC;
            if (order.field.is_agg) {
                query.has_aggregate = true;
            }
            query.order_by_fields.push_back(order);
        }
    }
    query.has_order = !query.order_by_fields.empty();
    query.has_limit = x->has_limit;
    query.limit = x->limit;

    if (query.has_group) {
        for (auto &field : query.select_fields) {
            if (!field.is_agg && !is_group_col(query.group_cols, field.col)) {
                throw RMDBError("Non-grouped column in select list");
            }
        }
    } else if (query.has_aggregate) {
        for (auto &field : query.select_fields) {
            if (!field.is_agg) {
                throw RMDBError("Non-aggregate column with aggregate query");
            }
        }
    }

    get_clause(x->conds, query.conds);
    check_clause(query.tables, query.conds, query.alias_to_table);
    query.output_cols = build_output_cols(query.select_fields, all_cols);
}

void Analyze::analyze_union(const std::shared_ptr<ast::UnionStmt> &x, Query &query)
{
    if (x->selects.size() < 2) {
        throw RMDBError("Union needs at least two selects");
    }
    query.select_all = x->select_exprs.empty();
    query.union_alias = x->alias;

    for (auto &select : x->selects) {
        auto branch = std::make_shared<Query>();
        analyze_select(select, *branch);
        branch->parse = select;
        query.union_queries.push_back(branch);
    }

    query.union_input_cols = query.union_queries.front()->output_cols;
    if (query.union_input_cols.empty()) {
        throw RMDBError("Union output is empty");
    }
    for (size_t i = 0; i < query.union_input_cols.size(); ++i) {
        query.union_input_cols[i].tab_name = query.union_alias;
        query.union_input_cols[i].offset =
            i == 0 ? 0 : query.union_input_cols[i - 1].offset + query.union_input_cols[i - 1].len;
        query.union_input_cols[i].index = false;
    }

    for (size_t i = 1; i < query.union_queries.size(); ++i) {
        auto &branch_cols = query.union_queries[i]->output_cols;
        if (branch_cols.size() != query.union_input_cols.size()) {
            throw RMDBError("Union column number mismatch");
        }
        for (size_t j = 0; j < query.union_input_cols.size(); ++j) {
            query.union_input_cols[j] = merge_union_col(query.union_input_cols[j], branch_cols[j]);
            query.union_input_cols[j].tab_name = query.union_alias;
        }
    }

    int input_offset = 0;
    for (auto &col : query.union_input_cols) {
        col.offset = input_offset;
        col.index = false;
        input_offset += col.len;
    }

    auto resolve_input_col = [&](const std::shared_ptr<ast::Col> &col) {
        if (!col->tab_name.empty() && col->tab_name != query.union_alias) {
            throw ColumnNotFoundError(col->tab_name + "." + col->col_name);
        }
        int found = -1;
        for (size_t i = 0; i < query.union_input_cols.size(); ++i) {
            if (query.union_input_cols[i].name == col->col_name) {
                if (found != -1) {
                    throw AmbiguousColumnError(col->col_name);
                }
                found = static_cast<int>(i);
            }
        }
        if (found == -1) {
            throw ColumnNotFoundError(col->col_name);
        }
        return static_cast<size_t>(found);
    };

    auto add_output_col = [&](size_t idx, const std::string &alias) {
        ColMeta col = query.union_input_cols[idx];
        col.name = alias.empty() ? col.name : alias;
        col.tab_name = query.union_alias;
        query.union_project_idxs.push_back(idx);
        query.union_cols.push_back(col);
    };

    if (query.select_all) {
        for (size_t i = 0; i < query.union_input_cols.size(); ++i) {
            add_output_col(i, "");
        }
    } else {
        for (auto &expr : x->select_exprs) {
            if (expr->is_agg) {
                throw RMDBError("Aggregate in union outer select");
            }
            add_output_col(resolve_input_col(expr->col), expr->alias);
        }
    }

    int offset = 0;
    for (auto &col : query.union_cols) {
        col.offset = offset;
        col.index = false;
        offset += col.len;
        query.output_cols.push_back(col);
        query.cols.push_back({.tab_name = query.union_alias, .col_name = col.name});
    }

    if (x->order) {
        auto resolve_order_col = [&](const std::shared_ptr<ast::Col> &col) {
            if (!col->tab_name.empty() && col->tab_name != query.union_alias) {
                throw ColumnNotFoundError(col->tab_name + "." + col->col_name);
            }
            int found_output = -1;
            for (size_t i = 0; i < query.union_cols.size(); ++i) {
                if (query.union_cols[i].name == col->col_name) {
                    if (found_output != -1) {
                        throw AmbiguousColumnError(col->col_name);
                    }
                    found_output = static_cast<int>(i);
                }
            }
            if (found_output != -1) {
                return query.union_project_idxs[found_output];
            }
            return resolve_input_col(col);
        };

        for (auto &item : x->order->items) {
            if (item.expr->is_agg) {
                throw RMDBError("Aggregate in union order by");
            }
            auto order_col = item.expr->col;
            auto order_idx = resolve_order_col(order_col);
            OrderByField order;
            order.field.col = {.tab_name = query.union_alias, .col_name = query.union_input_cols[order_idx].name};
            order.is_desc = item.orderby_dir == ast::OrderBy_DESC;
            query.order_by_fields.push_back(order);
        }
    }
    query.has_order = !query.order_by_fields.empty();
}

std::string Analyze::select_field_name(const SelectField &field)
{
    if (!field.alias.empty()) {
        return field.alias;
    }
    if (!field.is_agg) {
        return field.col.col_name;
    }
    std::string agg;
    switch (field.agg_type) {
        case AGG_COUNT:
            agg = "COUNT";
            break;
        case AGG_MAX:
            agg = "MAX";
            break;
        case AGG_MIN:
            agg = "MIN";
            break;
        case AGG_SUM:
            agg = "SUM";
            break;
        case AGG_AVG:
            agg = "AVG";
            break;
        default:
            agg = "";
            break;
    }
    if (field.agg_star) {
        return agg + "(*)";
    }
    return agg + "(" + field.col.col_name + ")";
}

std::vector<ColMeta> Analyze::build_output_cols(const std::vector<SelectField> &select_fields,
                                                const std::vector<ColMeta> &all_cols)
{
    std::vector<ColMeta> output_cols;
    int offset = 0;
    for (auto &field : select_fields) {
        ColMeta col;
        col.tab_name = "";
        col.name = select_field_name(field);
        col.index = false;
        if (!field.is_agg) {
            auto src_col = get_col_meta(all_cols, field.col);
            col.type = src_col.type;
            col.len = src_col.len;
        } else if (field.agg_type == AGG_COUNT) {
            col.type = TYPE_INT;
            col.len = sizeof(int);
        } else if (field.agg_type == AGG_AVG) {
            col.type = TYPE_FLOAT;
            col.len = sizeof(float);
        } else {
            auto src_col = get_col_meta(all_cols, field.col);
            col.type = src_col.type;
            col.len = src_col.len;
        }
        col.offset = offset;
        offset += col.len;
        output_cols.push_back(col);
    }
    return output_cols;
}

ColMeta Analyze::merge_union_col(const ColMeta &lhs, const ColMeta &rhs)
{
    ColMeta col = lhs;
    if (lhs.type == rhs.type) {
        if (lhs.type == TYPE_STRING && rhs.len > col.len) {
            col.len = rhs.len;
        }
        return col;
    }
    if ((lhs.type == TYPE_INT && rhs.type == TYPE_FLOAT) ||
        (lhs.type == TYPE_FLOAT && rhs.type == TYPE_INT)) {
        col.type = TYPE_FLOAT;
        col.len = sizeof(float);
        return col;
    }
    throw IncompatibleTypeError(coltype2str(lhs.type), coltype2str(rhs.type));
}

SelectField Analyze::convert_select_expr(const std::shared_ptr<ast::SelectExpr> &expr,
                                         const std::vector<ColMeta> &all_cols,
                                         const Query &query,
                                         bool allow_alias_ref) {
    SelectField field;
    field.alias = expr->alias;
    if (!expr->is_agg) {
        TabCol col = {.tab_name = expr->col->tab_name, .col_name = expr->col->col_name};
        if (allow_alias_ref && col.tab_name.empty()) {
            for (auto &sel_field : query.select_fields) {
                if (!sel_field.alias.empty() && sel_field.alias == col.col_name) {
                    field.is_alias_ref = true;
                    field.alias_ref = col.col_name;
                    return field;
                }
            }
        }
        field.col = check_column(all_cols, col, query.alias_to_table);
        return field;
    }

    field.is_agg = true;
    field.agg_star = expr->agg_star;
    switch (expr->agg_type) {
        case ast::AGG_FUNC_COUNT:
            field.agg_type = AGG_COUNT;
            break;
        case ast::AGG_FUNC_MAX:
            field.agg_type = AGG_MAX;
            break;
        case ast::AGG_FUNC_MIN:
            field.agg_type = AGG_MIN;
            break;
        case ast::AGG_FUNC_SUM:
            field.agg_type = AGG_SUM;
            break;
        case ast::AGG_FUNC_AVG:
            field.agg_type = AGG_AVG;
            break;
        default:
            field.agg_type = AGG_NONE;
            break;
    }
    if (!field.agg_star) {
        TabCol col = {.tab_name = expr->col->tab_name, .col_name = expr->col->col_name};
        field.col = check_column(all_cols, col, query.alias_to_table);
        auto col_meta = get_col_meta(all_cols, field.col);
        if (field.agg_type != AGG_COUNT && field.agg_type != AGG_MAX &&
            field.agg_type != AGG_MIN && col_meta.type == TYPE_STRING) {
            throw IncompatibleTypeError(coltype2str(TYPE_FLOAT), coltype2str(TYPE_STRING));
        }
    }
    return field;
}

HavingCond Analyze::convert_having_cond(const std::shared_ptr<ast::HavingCond> &cond,
                                        const std::vector<ColMeta> &all_cols,
                                        const Query &query) {
    HavingCond having_cond;
    having_cond.lhs = convert_select_expr(cond->lhs, all_cols, query, true);
    having_cond.op = convert_sv_comp_op(cond->op);
    if (cond->rhs->is_rhs_val) {
        having_cond.is_rhs_val = true;
        having_cond.rhs_val = convert_sv_value(cond->rhs->val);
        if (!having_cond.lhs.is_alias_ref) {
            if (having_cond.lhs.is_agg && !having_cond.lhs.agg_star) {
                auto col_meta = get_col_meta(all_cols, having_cond.lhs.col);
                having_cond.rhs_val.init_raw(col_meta.len);
            } else if (!having_cond.lhs.is_agg) {
                auto col_meta = get_col_meta(all_cols, having_cond.lhs.col);
                having_cond.rhs_val.init_raw(col_meta.len);
            }
        }
    } else {
        having_cond.is_rhs_val = false;
        having_cond.rhs = convert_select_expr(cond->rhs->expr, all_cols, query, true);
    }
    return having_cond;
}

bool Analyze::is_group_col(const std::vector<TabCol> &group_cols, const TabCol &col) {
    for (auto &group_col : group_cols) {
        if (group_col.tab_name == col.tab_name && group_col.col_name == col.col_name) {
            return true;
        }
    }
    return false;
}

ColMeta Analyze::get_col_meta(const std::vector<ColMeta> &all_cols, const TabCol &target) {
    for (auto &col : all_cols) {
        if (col.tab_name == target.tab_name && col.name == target.col_name) {
            return col;
        }
    }
    throw ColumnNotFoundError(target.tab_name + "." + target.col_name);
}

TabCol Analyze::check_column(const std::vector<ColMeta> &all_cols, TabCol target,
                             const std::map<std::string, std::string> &alias_to_table) {
    if (target.tab_name.empty()) 
    {
        // Table name not specified, infer table name from column name
        std::string tab_name;
        for (auto &col : all_cols) {
            if (col.name == target.col_name) {
                if (!tab_name.empty()) {
                    throw AmbiguousColumnError(target.col_name);
                }
                tab_name = col.tab_name;
            }
        }
        if (tab_name.empty()) {
            throw ColumnNotFoundError(target.col_name);
        }
        target.tab_name = tab_name;
    } 
    else 
    {
        auto alias = alias_to_table.find(target.tab_name);
        if (alias != alias_to_table.end()) {
            target.tab_name = alias->second;
        }
        /** TODO: Make sure target column exists */
        for (auto &col : all_cols)
        {
            if (col.tab_name == target.tab_name && col.name == target.col_name)
                return target;
        }
        throw ColumnNotFoundError(target.tab_name + "." + target.col_name);
    }
    return target;
}

void Analyze::get_all_cols(const std::vector<std::string> &tab_names, std::vector<ColMeta> &all_cols) {
    for (auto &sel_tab_name : tab_names) {
        // 这里db_不能写成get_db(), 注意要传指针
        const auto &sel_tab_cols = sm_manager_->db_.get_table(sel_tab_name).cols;
        all_cols.insert(all_cols.end(), sel_tab_cols.begin(), sel_tab_cols.end());
    }
}

void Analyze::get_clause(const std::vector<std::shared_ptr<ast::BinaryExpr>> &sv_conds, std::vector<Condition> &conds) {
    conds.clear();
    for (auto &expr : sv_conds) 
    {
        Condition cond;
        cond.lhs_col = {.tab_name = expr->lhs->tab_name, .col_name = expr->lhs->col_name};
        cond.op = convert_sv_comp_op(expr->op);
        if (auto rhs_val = std::dynamic_pointer_cast<ast::Value>(expr->rhs)) 
        {
            cond.is_rhs_val = true;
            cond.rhs_val = convert_sv_value(rhs_val);
        } 
        else if (auto rhs_col = std::dynamic_pointer_cast<ast::Col>(expr->rhs)) 
        {
            cond.is_rhs_val = false;
            cond.rhs_col = {.tab_name = rhs_col->tab_name, .col_name = rhs_col->col_name};
        }
        conds.push_back(cond);
    }
}

void Analyze::check_clause(const std::vector<std::string> &tab_names, std::vector<Condition> &conds,
                           const std::map<std::string, std::string> &alias_to_table) {
    // auto all_cols = get_all_cols(tab_names);
    std::vector<ColMeta> all_cols;
    get_all_cols(tab_names, all_cols);
    // Get raw values in where clause
    for (auto &cond : conds) {
        // Infer table name from column name
        cond.lhs_col = check_column(all_cols, cond.lhs_col, alias_to_table);
        if (!cond.is_rhs_val) {
            cond.rhs_col = check_column(all_cols, cond.rhs_col, alias_to_table);
        }
        TabMeta &lhs_tab = sm_manager_->db_.get_table(cond.lhs_col.tab_name);
        auto lhs_col = lhs_tab.get_col(cond.lhs_col.col_name);
        ColType lhs_type = lhs_col->type;
        ColType rhs_type;
        if (cond.is_rhs_val) {
            cond.rhs_val.init_raw(lhs_col->len);
            rhs_type = cond.rhs_val.type;
        } else {
            TabMeta &rhs_tab = sm_manager_->db_.get_table(cond.rhs_col.tab_name);
            auto rhs_col = rhs_tab.get_col(cond.rhs_col.col_name);
            rhs_type = rhs_col->type;
        }
        if (lhs_type != rhs_type) 
        {
            if (lhs_type == TYPE_INT && rhs_type == TYPE_FLOAT)
                // int can be converted to float
                continue;
            else if (lhs_type == TYPE_FLOAT && rhs_type == TYPE_INT)
                // float can be converted to int
                continue;
            throw IncompatibleTypeError(coltype2str(lhs_type), coltype2str(rhs_type));
        }
    }
}


Value Analyze::convert_sv_value(const std::shared_ptr<ast::Value> &sv_val) {
    Value val;
    if (auto int_lit = std::dynamic_pointer_cast<ast::IntLit>(sv_val)) {
        val.set_int(int_lit->val);
        val.raw_text = int_lit->raw_text;
    } else if (auto float_lit = std::dynamic_pointer_cast<ast::FloatLit>(sv_val)) {
        val.set_float(float_lit->val);
        val.raw_text = float_lit->raw_text;
    } else if (auto str_lit = std::dynamic_pointer_cast<ast::StringLit>(sv_val)) {
        val.set_str(str_lit->val);
    } else {
        throw InternalError("Unexpected sv value type");
    }
    return val;
}

CompOp Analyze::convert_sv_comp_op(ast::SvCompOp op) {
    std::map<ast::SvCompOp, CompOp> m = {
        {ast::SV_OP_EQ, OP_EQ}, {ast::SV_OP_NE, OP_NE}, {ast::SV_OP_LT, OP_LT},
        {ast::SV_OP_GT, OP_GT}, {ast::SV_OP_LE, OP_LE}, {ast::SV_OP_GE, OP_GE},
    };
    return m.at(op);
}
