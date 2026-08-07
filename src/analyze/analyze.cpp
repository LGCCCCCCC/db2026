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

#include <algorithm>
#include <limits>

namespace {

const ColMeta &find_analyze_col(const std::vector<ColMeta> &cols, const TabCol &target) {
    auto pos = std::find_if(cols.begin(), cols.end(), [&](const ColMeta &col) {
        return col.tab_name == target.tab_name && col.name == target.col_name;
    });
    if (pos == cols.end()) {
        throw ColumnNotFoundError(target.tab_name + "." + target.col_name);
    }
    return *pos;
}

ColMeta common_union_col(const ColMeta &lhs, const ColMeta &rhs) {
    ColMeta out = lhs;
    if (lhs.type == rhs.type) {
        if (lhs.type == TYPE_STRING) {
            out.len = std::max(lhs.len, rhs.len);
        }
        return out;
    }
    if ((lhs.type == TYPE_INT && rhs.type == TYPE_FLOAT) || (lhs.type == TYPE_FLOAT && rhs.type == TYPE_INT)) {
        out.type = TYPE_FLOAT;
        out.len = sizeof(float);
        return out;
    }
    throw IncompatibleTypeError(coltype2str(lhs.type), coltype2str(rhs.type));
}

void recompute_offsets(std::vector<ColMeta> &cols) {
    int offset = 0;
    for (auto &col : cols) {
        col.offset = offset;
        offset += col.len;
    }
}

bool is_numeric_type(ColType type) {
    return type == TYPE_INT || type == TYPE_FLOAT;
}

double numeric_as_double(const Value &value) {
    return value.type == TYPE_INT ? static_cast<double>(value.int_val)
                                  : static_cast<double>(value.float_val);
}

void promote_int_to_float(Value &val) {
    if (val.type == TYPE_INT) {
        if (val.param_index >= 0) {
            val.param_cast_to_float = true;
        }
        val.set_float(static_cast<float>(val.int_val));
    }
}

}  // namespace

/**
 * @description: 分析器，进行语义分析和查询重写，需要检查不符合语义规定的部分
 * @param {shared_ptr<ast::TreeNode>} parse parser生成的结果集
 * @return {shared_ptr<Query>} Query 
 */
std::shared_ptr<Query> Analyze::do_analyze(std::shared_ptr<ast::TreeNode> parse,
                                           const std::vector<Value> *prepared_params)
{
    const auto *previous_params = prepared_params_;
    prepared_params_ = prepared_params;
    try {
        auto result = do_analyze_impl(std::move(parse));
        prepared_params_ = previous_params;
        return result;
    } catch (...) {
        prepared_params_ = previous_params;
        throw;
    }
}

std::shared_ptr<Query> Analyze::do_analyze_impl(std::shared_ptr<ast::TreeNode> parse)
{
    std::shared_ptr<Query> query = std::make_shared<Query>();
    if (auto explain = std::dynamic_pointer_cast<ast::ExplainAnalyze>(parse)) {
        parse = explain->select;
        query->is_explain_analyze = true;
    }
    if (auto x = std::dynamic_pointer_cast<ast::UnionSelect>(parse)) {
        if (x->branches.size() < 2) {
            throw InternalError("UNION needs at least two branches");
        }
        for (const auto &branch : x->branches) {
            query->union_branches.push_back(do_analyze_impl(branch));
        }

        const auto &first = query->union_branches.front();
        query->cols = first->cols;
        std::vector<ColMeta> first_all_cols;
        get_all_cols(first->tables, first_all_cols);
        for (const auto &col : first->cols) {
            query->union_cols.push_back(find_analyze_col(first_all_cols, col));
        }

        for (size_t branch_idx = 1; branch_idx < query->union_branches.size(); ++branch_idx) {
            const auto &branch = query->union_branches[branch_idx];
            if (branch->cols.size() != query->union_cols.size()) {
                throw RMDBError("UNION column count mismatch");
            }
            std::vector<ColMeta> branch_all_cols;
            get_all_cols(branch->tables, branch_all_cols);
            for (size_t col_idx = 0; col_idx < branch->cols.size(); ++col_idx) {
                const auto &branch_col = find_analyze_col(branch_all_cols, branch->cols[col_idx]);
                query->union_cols[col_idx] = common_union_col(query->union_cols[col_idx], branch_col);
            }
        }
        recompute_offsets(query->union_cols);

        for (const auto &order_by : x->order_bys) {
            int match_count = 0;
            for (const auto &col : query->union_cols) {
                bool tab_matches = order_by->cols->tab_name.empty() || order_by->cols->tab_name == x->alias;
                if (tab_matches && col.name == order_by->cols->col_name) {
                    match_count++;
                }
            }
            if (match_count != 1) {
                throw ColumnNotFoundError(order_by->cols->col_name);
            }
        }
        query->union_order_bys = x->order_bys;
    } else if (auto x = std::dynamic_pointer_cast<ast::SelectStmt>(parse))
    {
        // 处理表名
        for (auto &tab_ref : x->tabs) {
            sm_manager_->db_.get_table(tab_ref.tab_name);
            query->tables.push_back(tab_ref.tab_name);
            if (!tab_ref.alias.empty()) {
                query->alias_to_table[tab_ref.alias] = tab_ref.tab_name;
                query->table_to_alias[tab_ref.tab_name] = tab_ref.alias;
            }
        }
        query->select_all = x->cols.empty() && x->items.empty();

        // 处理target list，再target list中添加上表名，例如 a.id
        query->select_items = x->items;
        query->has_aggregate = false;
        for (auto &item : x->items) {
            if (std::dynamic_pointer_cast<ast::AggExpr>(item->expr)) {
                query->has_aggregate = true;
            }
        }
        for (auto &cond : x->having_conds) {
            if (std::dynamic_pointer_cast<ast::AggExpr>(cond->lhs) ||
                std::dynamic_pointer_cast<ast::AggExpr>(cond->rhs)) {
                query->has_aggregate = true;
            }
        }
        for (auto &sv_sel_col : x->cols) {
            TabCol sel_col = {.tab_name = sv_sel_col->tab_name, .col_name = sv_sel_col->col_name};
            query->cols.push_back(sel_col);
        }
        
        std::vector<ColMeta> all_cols;
        get_all_cols(query->tables, all_cols);
        if (query->select_all) {
            // select all columns
            for (auto &col : all_cols) {
                TabCol sel_col = {.tab_name = col.tab_name, .col_name = col.name};
                query->cols.push_back(sel_col);
            }
        } else {
            // infer table name from column name
            for (auto &sel_col : query->cols) {
                sel_col = check_column(all_cols, sel_col, query->alias_to_table);  // 列元数据校验
            }
        }
        if (!x->items.empty()) {
            for (const auto &item : x->items) {
                if (!item->alias.empty()) {
                    query->output_names.push_back(item->alias);
                } else if (auto col = std::dynamic_pointer_cast<ast::Col>(item->expr)) {
                    query->output_names.push_back(col->col_name);
                } else if (auto agg = std::dynamic_pointer_cast<ast::AggExpr>(item->expr)) {
                    switch (agg->agg_type) {
                        case ast::AGG_COUNT: query->output_names.push_back("count"); break;
                        case ast::AGG_MAX: query->output_names.push_back("max"); break;
                        case ast::AGG_MIN: query->output_names.push_back("min"); break;
                        case ast::AGG_SUM: query->output_names.push_back("sum"); break;
                        case ast::AGG_AVG: query->output_names.push_back("avg"); break;
                        default: query->output_names.push_back("agg"); break;
                    }
                }
            }
        } else {
            for (const auto &column : query->cols) {
                query->output_names.push_back(column.col_name);
            }
        }
        //处理where条件
        get_clause(x->conds, query->conds);
        check_clause(query->tables, query->conds, query->alias_to_table);
        for (auto &group_col : x->group_cols) {
            query->group_cols.push_back(check_column(all_cols, {.tab_name = group_col->tab_name,
                                                                .col_name = group_col->col_name},
                                                    query->alias_to_table));
        }
        auto in_group_cols = [&](const TabCol &checked) {
            for (auto &group_col : query->group_cols) {
                if (group_col.tab_name == checked.tab_name && group_col.col_name == checked.col_name) {
                    return true;
                }
            }
            return false;
        };
        auto check_grouped_col = [&](const std::shared_ptr<ast::Col> &col, const std::string &clause) {
            auto checked = check_column(all_cols, {.tab_name = col->tab_name, .col_name = col->col_name},
                                        query->alias_to_table);
            col->tab_name = checked.tab_name;
            col->col_name = checked.col_name;
            if ((query->has_aggregate || !query->group_cols.empty()) && !in_group_cols(checked)) {
                throw RMDBError("non-grouped column in " + clause);
            }
        };
        auto normalize_agg = [&](const std::shared_ptr<ast::AggExpr> &agg) {
            if (agg == nullptr || agg->is_star) {
                return;
            }
            auto checked = check_column(all_cols, {.tab_name = agg->col->tab_name, .col_name = agg->col->col_name},
                                        query->alias_to_table);
            agg->col->tab_name = checked.tab_name;
            agg->col->col_name = checked.col_name;
        };
        for (auto &item : x->items) {
            if (auto col = std::dynamic_pointer_cast<ast::Col>(item->expr)) {
                check_grouped_col(col, "select list");
            } else if (auto agg = std::dynamic_pointer_cast<ast::AggExpr>(item->expr)) {
                normalize_agg(agg);
            }
        }
        if (query->select_all && (query->has_aggregate || !query->group_cols.empty())) {
            for (auto &sel_col : query->cols) {
                if (!in_group_cols(sel_col)) {
                    throw RMDBError("non-grouped column in select list");
                }
            }
        }
        for (auto &cond : x->conds) {
            if (std::dynamic_pointer_cast<ast::AggExpr>(cond->lhs) ||
                std::dynamic_pointer_cast<ast::AggExpr>(cond->rhs)) {
                throw RMDBError("aggregate function is not allowed in where");
            }
        }
        for (auto &cond : x->having_conds) {
            if (auto col = std::dynamic_pointer_cast<ast::Col>(cond->lhs)) {
                check_grouped_col(col, "having clause");
            } else if (auto agg = std::dynamic_pointer_cast<ast::AggExpr>(cond->lhs)) {
                normalize_agg(agg);
            }
            if (auto col = std::dynamic_pointer_cast<ast::Col>(cond->rhs)) {
                check_grouped_col(col, "having clause");
            } else if (auto agg = std::dynamic_pointer_cast<ast::AggExpr>(cond->rhs)) {
                normalize_agg(agg);
            }
        }
        for (auto &order_by : x->order_bys) {
            TabCol checked;
            bool found_input_col = true;
            try {
                checked = check_column(all_cols, {.tab_name = order_by->cols->tab_name,
                                                  .col_name = order_by->cols->col_name},
                                       query->alias_to_table);
            } catch (ColumnNotFoundError &) {
                found_input_col = false;
            }
            if (found_input_col) {
                order_by->cols->tab_name = checked.tab_name;
                order_by->cols->col_name = checked.col_name;
                if ((query->has_aggregate || !query->group_cols.empty()) && !in_group_cols(checked)) {
                    throw RMDBError("non-grouped column in order by clause");
                }
            }
        }
        get_clause(x->having_conds, query->having_conds);
    } else if (auto x = std::dynamic_pointer_cast<ast::UpdateStmt>(parse)) {
        sm_manager_->db_.get_table(x->tab_name);
        std::vector<ColMeta> all_cols;
        get_all_cols({x->tab_name}, all_cols);
        for (auto &sv_set_clause : x->set_clauses) {
            SetClause set_clause;
            set_clause.lhs = check_column(all_cols, {.tab_name = x->tab_name, .col_name = sv_set_clause->col_name});
            TabMeta &tab = sm_manager_->db_.get_table(set_clause.lhs.tab_name);
            auto col = tab.get_col(set_clause.lhs.col_name);
            if (auto sv_val = std::dynamic_pointer_cast<ast::Value>(sv_set_clause->expr)) {
                set_clause.rhs = convert_sv_value(sv_val);
                if (col->type == TYPE_FLOAT && set_clause.rhs.type == TYPE_INT) {
                    promote_int_to_float(set_clause.rhs);
                }
                if (col->type != set_clause.rhs.type) {
                    throw IncompatibleTypeError(coltype2str(col->type), coltype2str(set_clause.rhs.type));
                }
            } else if (auto sv_col = std::dynamic_pointer_cast<ast::Col>(sv_set_clause->expr)) {
                set_clause.rhs_is_col = true;
                set_clause.rhs_col =
                    check_column(all_cols, {.tab_name = sv_col->tab_name, .col_name = sv_col->col_name});
                auto rhs_col_meta = tab.get_col(set_clause.rhs_col.col_name);
                if (col->type != rhs_col_meta->type) {
                    throw IncompatibleTypeError(coltype2str(col->type), coltype2str(rhs_col_meta->type));
                }
            } else if (auto arith = std::dynamic_pointer_cast<ast::ArithExpr>(sv_set_clause->expr)) {
                std::vector<std::pair<char, std::shared_ptr<ast::Value>>> reversed_terms;
                std::shared_ptr<ast::Expr> cursor = arith;
                std::shared_ptr<ast::Col> source_col;
                while (auto current = std::dynamic_pointer_cast<ast::ArithExpr>(cursor)) {
                    auto rhs_val = std::dynamic_pointer_cast<ast::Value>(current->rhs);
                    if (rhs_val != nullptr) {
                        reversed_terms.emplace_back(current->op, std::move(rhs_val));
                        cursor = current->lhs;
                        continue;
                    }

                    auto lhs_val = std::dynamic_pointer_cast<ast::Value>(current->lhs);
                    auto rhs_col = std::dynamic_pointer_cast<ast::Col>(current->rhs);
                    if (current->op != '+' || lhs_val == nullptr || rhs_col == nullptr) {
                        throw RMDBError("unsupported update expression");
                    }
                    reversed_terms.emplace_back('+', std::move(lhs_val));
                    source_col = std::move(rhs_col);
                    cursor.reset();
                    break;
                }

                if (source_col == nullptr) {
                    source_col = std::dynamic_pointer_cast<ast::Col>(cursor);
                }
                if (source_col == nullptr || reversed_terms.empty()) {
                    throw RMDBError("unsupported update expression");
                }

                set_clause.rhs_is_arith = true;
                set_clause.rhs_col =
                    check_column(all_cols, {.tab_name = source_col->tab_name, .col_name = source_col->col_name});
                auto rhs_col_meta = tab.get_col(set_clause.rhs_col.col_name);
                if (!is_numeric_type(col->type) || !is_numeric_type(rhs_col_meta->type)) {
                    throw IncompatibleTypeError(coltype2str(col->type), coltype2str(rhs_col_meta->type));
                }
                if (col->type != rhs_col_meta->type) {
                    throw IncompatibleTypeError(coltype2str(col->type), coltype2str(rhs_col_meta->type));
                }

                for (auto term = reversed_terms.rbegin(); term != reversed_terms.rend(); ++term) {
                    SetClause::ArithmeticTerm analyzed_term;
                    analyzed_term.op = term->first;
                    analyzed_term.value = convert_sv_value(term->second);
                    if (col->type == TYPE_FLOAT && analyzed_term.value.type == TYPE_INT) {
                        promote_int_to_float(analyzed_term.value);
                    }
                    if (col->type != analyzed_term.value.type) {
                        throw IncompatibleTypeError(coltype2str(col->type),
                                                    coltype2str(analyzed_term.value.type));
                    }
                    set_clause.rhs_terms.push_back(std::move(analyzed_term));
                }
            } else {
                throw RMDBError("unsupported update expression");
            }
            query->set_clauses.push_back(std::move(set_clause));
        }
        get_clause(x->conds, query->conds);
        check_clause({x->tab_name}, query->conds);

    } else if (auto x = std::dynamic_pointer_cast<ast::DeleteStmt>(parse)) {
        sm_manager_->db_.get_table(x->tab_name);
        //处理where条件
        get_clause(x->conds, query->conds);
        check_clause({x->tab_name}, query->conds);        
    } else if (auto x = std::dynamic_pointer_cast<ast::InsertStmt>(parse)) {
        sm_manager_->db_.get_table(x->tab_name);
        // 处理insert 的values值
        for (auto &sv_val : x->vals) {
            query->values.push_back(convert_sv_value(sv_val));
        }
    } else {
        // do nothing
    }
    query->parse = std::move(parse);
    return query;
}


TabCol Analyze::check_column(const std::vector<ColMeta> &all_cols, TabCol target,
                             const std::unordered_map<std::string, std::string> &alias_to_table) {
    auto alias = alias_to_table.find(target.tab_name);
    if (alias != alias_to_table.end()) {
        target.tab_name = alias->second;
    }
    if (target.tab_name.empty()) {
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
    } else {
        bool found = false;
        for (auto &col : all_cols) {
            if (col.tab_name == target.tab_name && col.name == target.col_name) {
                found = true;
                break;
            }
        }
        if (!found) {
            throw ColumnNotFoundError(target.tab_name + "." + target.col_name);
        }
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
    std::map<CompOp, CompOp> swap_op = {
        {OP_EQ, OP_EQ}, {OP_NE, OP_NE}, {OP_LT, OP_GT}, {OP_GT, OP_LT}, {OP_LE, OP_GE}, {OP_GE, OP_LE},
    };
    for (auto &expr : sv_conds) {
        Condition cond;
        auto lhs_col = std::dynamic_pointer_cast<ast::Col>(expr->lhs);
        auto rhs_col_expr = std::dynamic_pointer_cast<ast::Col>(expr->rhs);
        if (lhs_col == nullptr && rhs_col_expr == nullptr) {
            continue;
        }
        cond.op = convert_sv_comp_op(expr->op);
        if (lhs_col == nullptr) {
            cond.lhs_col = {.tab_name = rhs_col_expr->tab_name, .col_name = rhs_col_expr->col_name};
            cond.op = swap_op.at(cond.op);
            if (std::dynamic_pointer_cast<ast::Value>(expr->lhs) != nullptr ||
                std::dynamic_pointer_cast<ast::ArithExpr>(expr->lhs) != nullptr) {
                cond.is_rhs_val = true;
                cond.rhs_val = convert_predicate_value(expr->lhs);
            } else {
                continue;
            }
        } else if (std::dynamic_pointer_cast<ast::Value>(expr->rhs) != nullptr ||
                   std::dynamic_pointer_cast<ast::ArithExpr>(expr->rhs) != nullptr) {
            cond.lhs_col = {.tab_name = lhs_col->tab_name, .col_name = lhs_col->col_name};
            cond.is_rhs_val = true;
            cond.rhs_val = convert_predicate_value(expr->rhs);
        } else if (rhs_col_expr != nullptr) {
            cond.lhs_col = {.tab_name = lhs_col->tab_name, .col_name = lhs_col->col_name};
            cond.is_rhs_val = false;
            cond.rhs_col = {.tab_name = rhs_col_expr->tab_name, .col_name = rhs_col_expr->col_name};
        } else {
            continue;
        }
        conds.push_back(cond);
    }
}

void Analyze::check_clause(const std::vector<std::string> &tab_names, std::vector<Condition> &conds,
                           const std::unordered_map<std::string, std::string> &alias_to_table) {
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
            if (lhs_type == TYPE_FLOAT && cond.rhs_val.type == TYPE_INT) {
                promote_int_to_float(cond.rhs_val);
            }
            cond.rhs_val.init_raw(lhs_col->len);
            rhs_type = cond.rhs_val.type;
        } else {
            TabMeta &rhs_tab = sm_manager_->db_.get_table(cond.rhs_col.tab_name);
            auto rhs_col = rhs_tab.get_col(cond.rhs_col.col_name);
            rhs_type = rhs_col->type;
        }
        if (lhs_type != rhs_type) {
            throw IncompatibleTypeError(coltype2str(lhs_type), coltype2str(rhs_type));
        }
    }
}


Value Analyze::convert_sv_value(const std::shared_ptr<ast::Value> &sv_val) {
    Value val;
    if (auto int_lit = std::dynamic_pointer_cast<ast::IntLit>(sv_val)) {
        val.set_int(int_lit->val);
    } else if (auto float_lit = std::dynamic_pointer_cast<ast::FloatLit>(sv_val)) {
        val.set_float(float_lit->val);
    } else if (auto str_lit = std::dynamic_pointer_cast<ast::StringLit>(sv_val)) {
        val.set_str(str_lit->val);
    } else if (auto param = std::dynamic_pointer_cast<ast::ParamRef>(sv_val)) {
        if (prepared_params_ == nullptr || param->ordinal <= 0 ||
            static_cast<size_t>(param->ordinal) > prepared_params_->size()) {
            throw RMDBError("invalid prepared parameter reference");
        }
        val = prepared_params_->at(static_cast<size_t>(param->ordinal - 1));
        val.param_index = param->ordinal - 1;
        val.raw.reset();
    } else {
        throw InternalError("Unexpected sv value type");
    }
    return val;
}

Value Analyze::convert_predicate_value(const std::shared_ptr<ast::Expr> &expr) {
    if (auto value = std::dynamic_pointer_cast<ast::Value>(expr)) {
        return convert_sv_value(value);
    }

    auto arithmetic = std::dynamic_pointer_cast<ast::ArithExpr>(expr);
    if (arithmetic == nullptr || (arithmetic->op != '+' && arithmetic->op != '-')) {
        throw RMDBError("unsupported predicate value expression");
    }
    Value lhs = convert_predicate_value(arithmetic->lhs);
    Value rhs = convert_predicate_value(arithmetic->rhs);
    if (!is_numeric_type(lhs.type) || !is_numeric_type(rhs.type)) {
        throw RMDBError("predicate arithmetic requires numeric values");
    }

    const bool lhs_parameter = lhs.param_index >= 0;
    const bool rhs_parameter = rhs.param_index >= 0;
    if (lhs_parameter && rhs_parameter) {
        throw RMDBError("predicate arithmetic supports at most one prepared parameter");
    }
    if (rhs_parameter && arithmetic->op == '-') {
        throw RMDBError("a prepared parameter cannot be subtracted from a predicate literal");
    }
    if (lhs.type != rhs.type) {
        if (lhs.type == TYPE_INT) {
            promote_int_to_float(lhs);
        }
        if (rhs.type == TYPE_INT) {
            promote_int_to_float(rhs);
        }
    }

    Value result;
    if (lhs.type == TYPE_INT) {
        const std::int64_t value = arithmetic->op == '-'
                                       ? static_cast<std::int64_t>(lhs.int_val) - rhs.int_val
                                       : static_cast<std::int64_t>(lhs.int_val) + rhs.int_val;
        if (value < std::numeric_limits<int>::min() || value > std::numeric_limits<int>::max()) {
            throw RMDBError("integer overflow in predicate arithmetic");
        }
        result.set_int(static_cast<int>(value));
    } else {
        result.set_float(arithmetic->op == '-' ? lhs.float_val - rhs.float_val
                                               : lhs.float_val + rhs.float_val);
    }

    if (lhs_parameter) {
        result.param_index = lhs.param_index;
        result.param_addend =
            lhs.param_addend + (arithmetic->op == '-' ? -numeric_as_double(rhs) : numeric_as_double(rhs));
        result.param_cast_to_float = lhs.param_cast_to_float;
    } else if (rhs_parameter) {
        result.param_index = rhs.param_index;
        result.param_addend = rhs.param_addend + numeric_as_double(lhs);
        result.param_cast_to_float = rhs.param_cast_to_float;
    }
    return result;
}

CompOp Analyze::convert_sv_comp_op(ast::SvCompOp op) {
    std::map<ast::SvCompOp, CompOp> m = {
        {ast::SV_OP_EQ, OP_EQ}, {ast::SV_OP_NE, OP_NE}, {ast::SV_OP_LT, OP_LT},
        {ast::SV_OP_GT, OP_GT}, {ast::SV_OP_LE, OP_LE}, {ast::SV_OP_GE, OP_GE},
    };
    return m.at(op);
}
