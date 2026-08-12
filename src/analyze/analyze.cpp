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

/**
 * @description: 分析器，进行语义分析和查询重写，需要检查不符合语义规定的部分
 * @param {shared_ptr<ast::TreeNode>} parse parser生成的结果集
 * @return {shared_ptr<Query>} Query 
 */
std::shared_ptr<Query> Analyze::do_analyze(std::shared_ptr<ast::TreeNode> parse,
                                           const std::vector<std::string>& outer_tables)
{
    std::shared_ptr<Query> query = std::make_shared<Query>();
    
    // 记录外层表（子查询分析时支持相关列引用检查）
    outer_tables_ = outer_tables;
    
    // Handle EXPLAIN ANALYZE
    if (auto explain_stmt = std::dynamic_pointer_cast<ast::ExplainStmt>(parse)) {
        // Recursively analyze the inner SELECT statement
        auto inner_query = do_analyze(explain_stmt->sel_stmt);
        // Keep the original parse tree as ExplainStmt
        inner_query->parse = std::move(parse);
        return inner_query;
    }
    
    if (auto x = std::dynamic_pointer_cast<ast::SelectStmt>(parse))
    {
        // 处理表名
        query->tables = std::move(x->tabs);
        // 当前表并入外层表（子查询递归时能引用父查询的列，如 EXISTS (SELECT * FROM t2 WHERE t2.c = t1.a)）
        for (const auto& t : query->tables) {
            if (std::find(outer_tables_.begin(), outer_tables_.end(), t) == outer_tables_.end()) {
                outer_tables_.push_back(t);
            }
        }
        
        // 构建别名到真实表名的映射
        std::map<std::string, std::string> alias_to_table = x->tab_aliases;
        
        // 处理 JOIN 子句中的别名
        for (const auto& join_expr : x->jointree) {
            if (!join_expr->right_alias.empty()) {
                alias_to_table[join_expr->right_alias] = join_expr->right;
            }
        }
        
        // 同时也支持真实表名作为键（表名可以直接使用）
        for (const auto& tab_name : query->tables) {
            alias_to_table[tab_name] = tab_name;
        }
        
        // 保存别名映射到 Query（用于后续的 EXPLAIN 输出）
        query->alias_map = alias_to_table;
        
        // 构建反向映射：真实表名 -> 别名
        for (const auto& pair : alias_to_table) {
            const std::string& alias = pair.first;
            const std::string& table = pair.second;
            // 只有当别名不等于表名时才记录（避免冗余）
            if (alias != table) {
                query->table_to_alias[table] = alias;
            }
        }
        
        /** TODO: 检查表是否存在 */
        for (auto &tab_name : query->tables) {
            if (!sm_manager_->db_.is_table(tab_name)) {
                throw TableNotFoundError(tab_name);
            }
        }

        std::vector<ColMeta> all_cols;
        get_all_cols(query->tables, all_cols);
        // 子查询分析：把外层表列加入 all_cols，支持相关子查询引用外层列（如 EXISTS (SELECT * FROM t2 WHERE t2.c = t1.a)）
        for (const auto& ot : outer_tables) {
            if (std::find(query->tables.begin(), query->tables.end(), ot) == query->tables.end()) {
                const auto& ot_cols = sm_manager_->db_.get_table(ot).cols;
                all_cols.insert(all_cols.end(), ot_cols.begin(), ot_cols.end());
            }
        }
        
        // 处理select_list（支持聚合函数）
        bool has_aggregation = false;
        for (auto &bound_expr : x->select_list) {
            TabCol sel_col = {.tab_name = bound_expr->col->tab_name, .col_name = bound_expr->col->col_name};
            
            // 如果列有表名/别名前缀，将别名转换为真实表名
            if (!sel_col.tab_name.empty() && alias_to_table.count(sel_col.tab_name)) {
                sel_col.tab_name = alias_to_table[sel_col.tab_name];
            }
            
            // 检查聚合类型
            if (bound_expr->type != AGG_COL) {
                has_aggregation = true;
            }
            
            // 对于COUNT(*)，col_name为空，不需要检查列
            if (bound_expr->type == AGG_COUNT && sel_col.col_name.empty()) {
                query->cols.push_back(sel_col);
                query->agg_types.push_back(bound_expr->type);
                // 提取别名
                query->col_aliases.push_back(bound_expr->alias);
            } else {
                // 检查列是否存在
                sel_col = check_column(all_cols, sel_col);
                query->cols.push_back(sel_col);
                query->agg_types.push_back(bound_expr->type);
                // 提取别名
                query->col_aliases.push_back(bound_expr->alias);
            }
        }
        
        // 如果select_list为空，表示SELECT *
        if (query->cols.empty()) {
            query->is_select_star = true;
            // select all columns
            for (auto &col : all_cols) {
                TabCol sel_col = {.tab_name = col.tab_name, .col_name = col.name};
                query->cols.push_back(sel_col);
                query->agg_types.push_back(AGG_COL);
                // SELECT * 没有别名
                query->col_aliases.push_back("");
            }
        }
        
        // 处理GROUP BY子句
        for (auto &group_col : x->group_bys) {
            TabCol gb_col = {.tab_name = group_col->tab_name, .col_name = group_col->col_name};
            if (!gb_col.tab_name.empty() && alias_to_table.count(gb_col.tab_name)) {
                gb_col.tab_name = alias_to_table[gb_col.tab_name];
            }
            gb_col = check_column(all_cols, gb_col);
            query->group_by_cols.push_back(gb_col);
        }
        
        // 验证：如果有GROUP BY子句，SELECT中的非聚合列必须在GROUP BY中
        if (!query->group_by_cols.empty()) {
            for (size_t i = 0; i < query->cols.size(); i++) {
                if (query->agg_types[i] == AGG_COL) {
                    // 检查该列是否在group_by_cols中
                    bool found = false;
                    for (auto &gb : query->group_by_cols) {
                        if (gb.tab_name == query->cols[i].tab_name &&
                            gb.col_name == query->cols[i].col_name) {
                            found = true;
                            break;
                        }
                    }
                    if (!found) {
                        throw AnalysisError("SELECT 列表中不能出现没有在 GROUP BY 子句中的非聚集列");
                    }
                }
            }
        }
        
        // 处理HAVING子句
        for (auto &having_expr : x->havings) {
            Condition having_cond;
            
            // 左侧是聚合表达式
            TabCol lhs_col = {.tab_name = having_expr->lhs->col->tab_name, 
                             .col_name = having_expr->lhs->col->col_name};
            if (!lhs_col.tab_name.empty() && alias_to_table.count(lhs_col.tab_name)) {
                lhs_col.tab_name = alias_to_table[lhs_col.tab_name];
            }
            
            // 对于COUNT(*)，不需要检查列
            if (having_expr->lhs->type != AGG_COUNT || !lhs_col.col_name.empty()) {
                lhs_col = check_column(all_cols, lhs_col);
            }
            
            having_cond.lhs_col = lhs_col;
            having_cond.agg_type = having_expr->lhs->type;
            having_cond.op = convert_sv_comp_op(having_expr->op);
            
            // 右侧可以是值或列
            if (auto rhs_val = std::dynamic_pointer_cast<ast::Value>(having_expr->rhs)) {
                having_cond.is_rhs_val = true;
                having_cond.rhs_val = convert_sv_value(rhs_val);
            } else if (auto rhs_col = std::dynamic_pointer_cast<ast::Col>(having_expr->rhs)) {
                having_cond.is_rhs_val = false;
                TabCol rhs_tab_col = {.tab_name = rhs_col->tab_name, .col_name = rhs_col->col_name};
                if (!rhs_tab_col.tab_name.empty() && alias_to_table.count(rhs_tab_col.tab_name)) {
                    rhs_tab_col.tab_name = alias_to_table[rhs_tab_col.tab_name];
                }
                rhs_tab_col = check_column(all_cols, rhs_tab_col);
                having_cond.rhs_col = rhs_tab_col;
            }
            
            query->having_conds.push_back(having_cond);
        }
        
        // 处理where条件，需要将别名转换为真实表名
        get_clause(x->conds, query->conds);
        
        // 检查WHERE子句中不能有聚合函数（这个检查应该在parser或这里做）
        // 由于我们的WHERE只支持简单条件，这里暂不需要额外检查
        
        // 处理 JOIN 子句：
        //  - 内连接：ON 条件合并进 WHERE（保持初赛原有行为，兼容题目四/七）
        //  - 外连接：ON 条件按子句单独保存到 join_clauses，绝不并入 WHERE
        for (const auto& join_expr : x->jointree) {
            Query::JoinClauseInfo clause;
            clause.type = join_expr->type;
            for (const auto& on_cond : join_expr->conds) {
                // 递归转换：ON 条件可为原子条件 / OR / NOT / AND 组
                Condition cond = convert_cond_node(on_cond);
                if (join_expr->type != INNER_JOIN) {
                    clause.on_conds.push_back(std::move(cond));
                } else {
                    query->conds.push_back(std::move(cond));   // 内连接：保持原行为
                }
            }
            if (join_expr->type != INNER_JOIN) {
                query->has_outer_join = true;
                query->join_clauses.push_back(std::move(clause));
            }
        }
        
        // 在check_clause之前，将条件中的别名转换为真实表名
        for (auto &cond : query->conds) {
            if (!cond.lhs_col.tab_name.empty() && alias_to_table.count(cond.lhs_col.tab_name)) {
                cond.lhs_col.tab_name = alias_to_table[cond.lhs_col.tab_name];
            }
            if (!cond.is_rhs_val && !cond.rhs_col.tab_name.empty() && alias_to_table.count(cond.rhs_col.tab_name)) {
                cond.rhs_col.tab_name = alias_to_table[cond.rhs_col.tab_name];
            }
        }
        check_clause(query->tables, query->conds);

        // 外连接的 ON 条件同样要做别名转换与列检查
        if (query->has_outer_join) {
            for (auto& clause : query->join_clauses) {
                for (auto& cond : clause.on_conds) {
                    if (!cond.lhs_col.tab_name.empty() && alias_to_table.count(cond.lhs_col.tab_name)) {
                        cond.lhs_col.tab_name = alias_to_table[cond.lhs_col.tab_name];
                    }
                    if (!cond.is_rhs_val && !cond.rhs_col.tab_name.empty() && alias_to_table.count(cond.rhs_col.tab_name)) {
                        cond.rhs_col.tab_name = alias_to_table[cond.rhs_col.tab_name];
                    }
                }
                check_clause(query->tables, clause.on_conds);
            }
        }

        // SemiJoin / AntiJoin：SELECT 列表只允许左表列，选右表列报 failure
        // join_clauses[i] 的右表 = query->tables[i+1]（tables 顺序：FROM 首表 + 各 JOIN 右表）
        if (query->has_outer_join) {
            std::vector<std::string> semi_right_tabs;  // 所有 Semi/Anti 子句的右表
            for (size_t k = 0; k < query->join_clauses.size(); ++k) {
                const auto& clause = query->join_clauses[k];
                if (clause.type != SEMI_JOIN && clause.type != ANTI_JOIN) continue;
                if (k + 1 < query->tables.size()) {
                    semi_right_tabs.push_back(query->tables[k + 1]);
                }
            }
            if (!semi_right_tabs.empty()) {
                auto is_right_tab = [&](const std::string& tab) {
                    for (const auto& rt : semi_right_tabs) {
                        if (!tab.empty() && tab == rt) return true;
                    }
                    return false;
                };
                if (query->is_select_star) {
                    // SELECT *：移除 Semi/Anti 右表列（SemiJoin 输出只含左表列）
                    size_t w = 0;
                    for (size_t r = 0; r < query->cols.size(); ++r) {
                        if (is_right_tab(query->cols[r].tab_name)) continue;
                        query->cols[w] = query->cols[r];
                        query->agg_types[w] = query->agg_types[r];
                        query->col_aliases[w] = query->col_aliases[r];
                        ++w;
                    }
                    query->cols.resize(w);
                    query->agg_types.resize(w);
                    query->col_aliases.resize(w);
                } else {
                    // 显式选列：选右表列报 failure
                    for (const auto& sel_col : query->cols) {
                        if (is_right_tab(sel_col.tab_name)) {
                            throw RMDBError("SemiJoin/AntiJoin: cannot select column from right table '" +
                                            sel_col.tab_name + "'");
                        }
                    }
                }
            }
        }
    } else if (auto x = std::dynamic_pointer_cast<ast::UpdateStmt>(parse)) {
        /** TODO: */
        query->tables = {x->tab_name};
        if (!sm_manager_->db_.is_table(x->tab_name)) {
            throw TableNotFoundError(x->tab_name);
        }
        
        // 处理set子句
        std::vector<ColMeta> all_cols;
        get_all_cols(query->tables, all_cols);
        for (auto &sv_set : x->set_clauses) {
            SetClause set_clause;
            set_clause.lhs = {.tab_name = x->tab_name, .col_name = sv_set->col_name};
            set_clause.lhs = check_column(all_cols, set_clause.lhs);
            
            if (sv_set->ref_col != nullptr) {
                // 自引用表达式: col = ref_col op val（op 为 SV_ARITH_NONE 时即纯列拷贝 col = ref_col）
                set_clause.is_self_ref = true;
                set_clause.ref_col = {.tab_name = sv_set->ref_col->tab_name.empty() ? x->tab_name : sv_set->ref_col->tab_name,
                                      .col_name = sv_set->ref_col->col_name};
                set_clause.ref_col = check_column(all_cols, set_clause.ref_col);
                switch (sv_set->arith_op) {
                    case ast::SV_ARITH_ADD: set_clause.arith_op = ARITH_ADD; break;
                    case ast::SV_ARITH_SUB: set_clause.arith_op = ARITH_SUB; break;
                    case ast::SV_ARITH_MUL: set_clause.arith_op = ARITH_MUL; break;
                    default: set_clause.arith_op = ARITH_NONE; break;
                }
                if (sv_set->arith_val != nullptr) {
                    set_clause.rhs = convert_sv_value(sv_set->arith_val);
                }
            } else {
                // 直接赋值: col = value
                set_clause.is_self_ref = false;
                set_clause.arith_op = ARITH_NONE;
                set_clause.rhs = convert_sv_value(sv_set->val);
            }
            query->set_clauses.push_back(set_clause);
        }
        
        // 处理where条件
        get_clause(x->conds, query->conds);
        check_clause(query->tables, query->conds);

    } else if (auto x = std::dynamic_pointer_cast<ast::DeleteStmt>(parse)) {
        query->tables = {x->tab_name};
        if (!sm_manager_->db_.is_table(x->tab_name)) {
            throw TableNotFoundError(x->tab_name);
        }
        //处理where条件
        get_clause(x->conds, query->conds);
        check_clause({x->tab_name}, query->conds);        
    } else if (auto x = std::dynamic_pointer_cast<ast::InsertStmt>(parse)) {
        query->tables = {x->tab_name};
        if (!sm_manager_->db_.is_table(x->tab_name)) {
            throw TableNotFoundError(x->tab_name);
        }
        auto& tab = sm_manager_->db_.get_table(x->tab_name);
        // 指定列插入：校验列存在（get_col 不存在时抛 ColumnNotFoundError）
        if (!x->col_names.empty()) {
            for (auto& cn : x->col_names) {
                tab.get_col(cn);
            }
            query->insert_col_names = x->col_names;
        }
        // 多行值：每行数量必须与（指定列数 或 全列数）一致
        for (auto& row : x->multi_vals) {
            size_t expect = x->col_names.empty() ? tab.cols.size() : x->col_names.size();
            if (row.size() != expect) {
                throw InvalidValueCountError();
            }
            std::vector<Value> vals;
            for (auto &sv_val : row) {
                vals.push_back(convert_sv_value(sv_val));
            }
            query->multi_values.push_back(std::move(vals));
        }
        if (!query->multi_values.empty()) {
            query->values = query->multi_values[0];  // 兼容旧字段
        }
    } else if (auto x = std::dynamic_pointer_cast<ast::UnionStmt>(parse)) {
        // UNION 语句：分析在 planner 中进行，这里只传递 parse tree
        // 不需要做额外处理
    } else if (auto x = std::dynamic_pointer_cast<ast::SetIsolationLevelStmt>(parse)) {
        // SET TRANSACTION ISOLATION LEVEL：直接传递
    } else if (auto x = std::dynamic_pointer_cast<ast::CreateStaticCheckpoint>(parse)) {
        // CREATE STATIC_CHECKPOINT：直接传递
    } else if (auto x = std::dynamic_pointer_cast<ast::LoadStmt>(parse)) {
        // LOAD file INTO table：校验表存在后直接传递
        if (!sm_manager_->db_.is_table(x->tab_name)) {
            throw TableNotFoundError(x->tab_name);
        }
    } else {
        // do nothing
    }
    query->parse = std::move(parse);
    return query;
}


TabCol Analyze::check_column(const std::vector<ColMeta> &all_cols, TabCol target) {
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
        /** TODO: Make sure target column exists */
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

void Analyze::get_clause(const std::vector<std::shared_ptr<ast::TreeNode>> &sv_conds, std::vector<Condition> &conds) {
    conds.clear();
    for (auto &node : sv_conds) {
        conds.push_back(convert_cond_node(node));
    }
}

// 递归：AST 条件节点 -> Condition（树）
Condition Analyze::convert_cond_node(const std::shared_ptr<ast::TreeNode>& node) {
    if (auto bin = std::dynamic_pointer_cast<ast::BinaryExpr>(node)) {
        Condition cond;
        cond.lhs_col = {.tab_name = bin->lhs->tab_name, .col_name = bin->lhs->col_name};
        cond.op = convert_sv_comp_op(bin->op);
        if (auto rhs_val = std::dynamic_pointer_cast<ast::Value>(bin->rhs)) {
            cond.is_rhs_val = true;
            cond.rhs_val = convert_sv_value(rhs_val);
        } else if (auto rhs_col = std::dynamic_pointer_cast<ast::Col>(bin->rhs)) {
            cond.is_rhs_val = false;
            cond.rhs_col = {.tab_name = rhs_col->tab_name, .col_name = rhs_col->col_name};
        }
        return cond;
    }
    if (auto or_expr = std::dynamic_pointer_cast<ast::OrExpr>(node)) {
        Condition cond;
        cond.is_or_ = true;
        for (auto& child : or_expr->children) {
            cond.children.push_back(convert_cond_node(child));
        }
        return cond;
    }
    if (auto and_expr = std::dynamic_pointer_cast<ast::AndExpr>(node)) {
        // AND 组：children 全真才真（is_or_/is_not_ 均为 false，children 非空）
        Condition cond;
        for (auto& child : and_expr->children) {
            cond.children.push_back(convert_cond_node(child));
        }
        return cond;
    }
    if (auto not_expr = std::dynamic_pointer_cast<ast::NotExpr>(node)) {
        Condition child = convert_cond_node(not_expr->child);
        if (child.is_subquery_) {
            // NOT (col IN (SELECT ...)) / NOT EXISTS (...) → 子查询条件取反（planner 转 AntiJoin）
            child.sub_is_not_ = !child.sub_is_not_;
            return child;
        }
        Condition cond;
        cond.is_not_ = true;
        cond.children.push_back(std::move(child));
        return cond;
    }
    if (auto between = std::dynamic_pointer_cast<ast::BetweenExpr>(node)) {
        // 规范化：col >= lo AND col <= hi → AND 组（children 全真）
        Condition ge, le;
        ge.lhs_col = {.tab_name = between->col->tab_name, .col_name = between->col->col_name};
        ge.op = OP_GE; ge.is_rhs_val = true; ge.rhs_val = convert_sv_value(between->lo);
        le.lhs_col = ge.lhs_col;
        le.op = OP_LE; le.is_rhs_val = true; le.rhs_val = convert_sv_value(between->hi);
        Condition and_node;
        and_node.children.push_back(ge);
        and_node.children.push_back(le);
        return and_node;
    }
    if (auto in = std::dynamic_pointer_cast<ast::InExpr>(node)) {
        // 规范化：col=v1 OR col=v2 OR ... → OR 节点
        Condition or_node;
        or_node.is_or_ = true;
        for (auto& v : in->vals) {
            Condition eq;
            eq.lhs_col = {.tab_name = in->col->tab_name, .col_name = in->col->col_name};
            eq.op = OP_EQ; eq.is_rhs_val = true; eq.rhs_val = convert_sv_value(v);
            or_node.children.push_back(eq);
        }
        return or_node;
    }
    if (auto sub = std::dynamic_pointer_cast<ast::SubQueryExpr>(node)) {
        // WHERE 子查询：col IN (SELECT ...) / EXISTS (...) / col = (SELECT ...)
        Condition cond;
        cond.is_subquery_ = true;
        cond.sub_is_exists_ = sub->is_exists;
        cond.sub_is_in_ = sub->is_in;
        cond.sub_is_not_ = sub->is_not;
        if (sub->col) {
            cond.lhs_col = {.tab_name = sub->col->tab_name, .col_name = sub->col->col_name};
        }
        // 递归分析子查询为独立 Query（外层表传入用于相关列引用检查）
        cond.sub_query_ = do_analyze(sub->subquery, outer_tables_);
        return cond;
    }
    if (auto like = std::dynamic_pointer_cast<ast::LikeExpr>(node)) {
        Condition c;
        c.lhs_col = {.tab_name = like->col->tab_name, .col_name = like->col->col_name};
        c.is_like_ = true;
        c.like_pattern_ = like->pattern;
        return c;
    }
    if (auto isnull = std::dynamic_pointer_cast<ast::IsNullExpr>(node)) {
        Condition c;
        c.lhs_col = {.tab_name = isnull->col->tab_name, .col_name = isnull->col->col_name};
        c.is_null_ = !isnull->is_not;
        c.is_not_null_ = isnull->is_not;
        return c;
    }
    throw InternalError("Unexpected condition node");
}

void Analyze::check_clause(const std::vector<std::string> &tab_names, std::vector<Condition> &conds) {
    // auto all_cols = get_all_cols(tab_names);
    std::vector<ColMeta> all_cols;
    get_all_cols(tab_names, all_cols);
    // 外层表列一并纳入（支持相关子查询引用外层列，如 EXISTS (SELECT * FROM t2 WHERE t2.c = t1.a)）
    for (const auto& ot : outer_tables_) {
        if (std::find(tab_names.begin(), tab_names.end(), ot) == tab_names.end()) {
            const auto& ot_cols = sm_manager_->db_.get_table(ot).cols;
            all_cols.insert(all_cols.end(), ot_cols.begin(), ot_cols.end());
        }
    }
    // Get raw values in where clause
    for (auto &cond : conds) {
        check_cond_node(all_cols, cond);
    }
}

// 递归检查单个条件：叶子原子条件做列推断与类型检查；OR/NOT/AND 组递归子条件
void Analyze::check_cond_node(const std::vector<ColMeta>& all_cols, Condition& cond) {
    if (cond.is_or_ || cond.is_not_ || !cond.children.empty()) {
        // 逻辑节点：递归检查子条件
        for (auto& child : cond.children) {
            check_cond_node(all_cols, child);
        }
        return;
    }
    // ===== 子查询条件（IN/EXISTS）：只检查外层左列；子查询内部已在 do_analyze 递归分析 =====
    if (cond.is_subquery_) {
        if (!cond.lhs_col.col_name.empty()) {
            cond.lhs_col = check_column(all_cols, cond.lhs_col);
        }
        return;
    }
    // ===== 叶子原子条件：原有检查逻辑 =====
    // Infer table name from column name
    cond.lhs_col = check_column(all_cols, cond.lhs_col);
    if (cond.is_like_ || cond.is_null_ || cond.is_not_null_) {
        // 扩展谓词：只需确认列存在，无需 rhs 类型检查
        return;
    }
    if (!cond.is_rhs_val) {
        cond.rhs_col = check_column(all_cols, cond.rhs_col);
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
    
    // 检查类型兼容性：允许数值类型之间的比较（INT 和 FLOAT）
    bool types_compatible = false;
    if (lhs_type == rhs_type) {
        types_compatible = true;
    } else if ((lhs_type == TYPE_INT || lhs_type == TYPE_FLOAT) && 
               (rhs_type == TYPE_INT || rhs_type == TYPE_FLOAT)) {
        // INT 和 FLOAT 之间可以比较
        types_compatible = true;
    }
    
    if (!types_compatible) {
        throw IncompatibleTypeError(coltype2str(lhs_type), coltype2str(rhs_type));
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
