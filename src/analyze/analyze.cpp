/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

// ============================================================================
// 文件头注释（2026 线下功能题备赛专用，仅增加注释，未改动任何代码）
// ----------------------------------------------------------------------------
// 文件作用：语义分析器实现。do_analyze 把 parser 输出的 AST（ast::TreeNode）
//           转换为 Query 对象：检查表/列存在性、别名→真实表名解析、条件转换、
//           聚合/分组校验。核心函数：
//   do_analyze          —— 总入口（SELECT / EXPLAIN 等语句分发）
//   check_column        —— 校验列存在并重建 TabCol
//   get_clause          —— 将 AST 条件树转成 Condition 列表
//   convert_sv_comp_op / convert_sv_value —— 运算符/字面量转换
//
// 涉及章节（《2026年线下功能题完整修改方案.md》第 X 章对应修改点）：
//   第 1 章  外连接     —— 记录 JOIN...ON 条件 / 连接类型 / 右表名（L209-226 段改写）
//   第 2 章  DISTINCT   —— 去重字段处理
//   第 4 章  LIKE       —— 条件转换支持 LIKE
//   第 5 章  IS NULL    —— 条件转换支持 IS NULL
//   第 6 章  OR         —— 条件树改造
//   第 7 章  标量子查询 —— 子查询重写
//   第 8 章  EXISTS/IN  —— 子查询重写为连接
//   第 9 章  视图       —— 视图语句处理
//   第 10 章 窗口函数   —— select_list 循环中插入窗口分支 + 限制校验
// ============================================================================

#include "analyze.h"

/**
 * @description: 分析器，进行语义分析和查询重写，需要检查不符合语义规定的部分
 * @param {shared_ptr<ast::TreeNode>} parse parser生成的结果集
 * @return {shared_ptr<Query>} Query 
 */
std::shared_ptr<Query> Analyze::do_analyze(std::shared_ptr<ast::TreeNode> parse)
{
    std::shared_ptr<Query> query = std::make_shared<Query>();
    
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
            
            // DISTINCT 仅对 COUNT 聚合有意义
            if (bound_expr->is_distinct && bound_expr->type != AGG_COUNT) {
                throw AnalysisError("DISTINCT is only supported with COUNT aggregate");
            }
            // DISTINCT 必须作用于具体列，不能是 COUNT(DISTINCT *)
            if (bound_expr->is_distinct && sel_col.col_name.empty()) {
                throw AnalysisError("COUNT(DISTINCT *) is not supported");
            }

            // 对于COUNT(*)，col_name为空，不需要检查列
            if (bound_expr->type == AGG_COUNT && sel_col.col_name.empty()) {
                // 别名必须写进 TabCol 本身：ProjectionPlan 只携带 query->cols，
                // 若只放在平行数组 col_aliases 里，普通投影（非聚合）的 AS 别名会丢失，
                // 导致 Wire META 回送原始列名而非别名。
                sel_col.alias = bound_expr->alias;
                query->cols.push_back(sel_col);
                query->agg_types.push_back(bound_expr->type);
                query->agg_is_distinct.push_back(false);
                // 提取别名
                query->col_aliases.push_back(bound_expr->alias);
            } else {
                // 检查列是否存在（check_column 会重建 TabCol，因此别名要在其之后再赋值）
                sel_col = check_column(all_cols, sel_col);
                sel_col.alias = bound_expr->alias;
                query->cols.push_back(sel_col);
                query->agg_types.push_back(bound_expr->type);
                query->agg_is_distinct.push_back(bound_expr->is_distinct);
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
                query->agg_is_distinct.push_back(false);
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
            having_cond.is_distinct = having_expr->lhs->is_distinct;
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
        
        // 将 JOIN...ON 条件合并到 WHERE 条件
        for (const auto& join_expr : x->jointree) {
            for (const auto& on_cond : join_expr->conds) {
                Condition cond;
                cond.lhs_col = {.tab_name = on_cond->lhs->tab_name, .col_name = on_cond->lhs->col_name};
                cond.op = convert_sv_comp_op(on_cond->op);
                
                if (auto rhs_val = std::dynamic_pointer_cast<ast::Value>(on_cond->rhs)) {
                    cond.is_rhs_val = true;
                    cond.rhs_val = convert_sv_value(rhs_val);
                } else if (auto rhs_col = std::dynamic_pointer_cast<ast::Col>(on_cond->rhs)) {
                    cond.is_rhs_val = false;
                    cond.rhs_col = {.tab_name = rhs_col->tab_name, .col_name = rhs_col->col_name};
                }
                
                query->conds.push_back(cond);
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
                // 自引用表达式: col = ref_col  或  col = ref_col op val
                set_clause.is_self_ref = true;
                set_clause.ref_col = {.tab_name = sv_set->ref_col->tab_name.empty() ? x->tab_name : sv_set->ref_col->tab_name,
                                      .col_name = sv_set->ref_col->col_name};
                set_clause.ref_col = check_column(all_cols, set_clause.ref_col);
                switch (sv_set->arith_op) {
                    case ast::SV_ARITH_ADD: set_clause.arith_op = ARITH_ADD; break;
                    case ast::SV_ARITH_SUB: set_clause.arith_op = ARITH_SUB; break;
                    case ast::SV_ARITH_MUL: set_clause.arith_op = ARITH_MUL; break;
                    default: set_clause.arith_op = ARITH_NONE; break;  // 纯列拷贝：col = ref_col
                }
                // 纯列拷贝（ARITH_NONE）时 arith_val 为 nullptr，不需要 rhs
                if (sv_set->arith_val != nullptr) {
                    set_clause.rhs = convert_sv_value(sv_set->arith_val);
                }
                // 转换完整算术项链，支持 col = ref_col - v1 + v2 ...
                for (const auto &t : sv_set->arith_terms) {
                    ArithStep step;
                    switch (t.op) {
                        case ast::SV_ARITH_ADD: step.op = ARITH_ADD; break;
                        case ast::SV_ARITH_SUB: step.op = ARITH_SUB; break;
                        case ast::SV_ARITH_MUL: step.op = ARITH_MUL; break;
                        default: step.op = ARITH_NONE; break;
                    }
                    if (t.val != nullptr) {
                        step.val = convert_sv_value(t.val);
                    }
                    set_clause.arith_steps.push_back(step);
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
        // 处理insert 的values值
        for (auto &sv_val : x->vals) {
            query->values.push_back(convert_sv_value(sv_val));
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


// 校验列存在性：未限定表名时按列名在所有表中唯一推断（不唯一抛 Ambiguous）；
// 限定表名时校验 (表,列) 存在；返回回填真实表名后的 TabCol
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

// 按 FROM 顺序收集各表的全部列元数据（列存在性校验与类型推断共用）
void Analyze::get_all_cols(const std::vector<std::string> &tab_names, std::vector<ColMeta> &all_cols) {
    for (auto &sel_tab_name : tab_names) {
        // 这里db_不能写成get_db(), 注意要传指针
        const auto &sel_tab_cols = sm_manager_->db_.get_table(sel_tab_name).cols;
        all_cols.insert(all_cols.end(), sel_tab_cols.begin(), sel_tab_cols.end());
    }
}

// 将 AST 条件树（BinaryExpr 列表）转换为 Condition 列表：列名与运算符直接复制，
// 右操作数按"值 / 列"分派转换
void Analyze::get_clause(const std::vector<std::shared_ptr<ast::BinaryExpr>> &sv_conds, std::vector<Condition> &conds) {
    conds.clear();
    for (auto &expr : sv_conds) {
        Condition cond;
        cond.lhs_col = {.tab_name = expr->lhs->tab_name, .col_name = expr->lhs->col_name};
        cond.op = convert_sv_comp_op(expr->op);
        if (auto rhs_val = std::dynamic_pointer_cast<ast::Value>(expr->rhs)) {
            cond.is_rhs_val = true;
            cond.rhs_val = convert_sv_value(rhs_val);
        } else if (auto rhs_col = std::dynamic_pointer_cast<ast::Col>(expr->rhs)) {
            cond.is_rhs_val = false;
            cond.rhs_col = {.tab_name = rhs_col->tab_name, .col_name = rhs_col->col_name};
        }
        conds.push_back(cond);
    }
}

// 校验条件列表：左右列存在性 + 类型兼容性（允许 INT/FLOAT 互比），
// 并为"右操作数为字面量"的条件按左列长度初始化 raw 缓冲
void Analyze::check_clause(const std::vector<std::string> &tab_names, std::vector<Condition> &conds) {
    // auto all_cols = get_all_cols(tab_names);
    std::vector<ColMeta> all_cols;
    get_all_cols(tab_names, all_cols);
    // Get raw values in where clause
    for (auto &cond : conds) {
        // Infer table name from column name
        cond.lhs_col = check_column(all_cols, cond.lhs_col);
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
}


// AST 字面量 → Value：按 IntLit/FloatLit/StringLit 分派（其他类型抛 InternalError）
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

// AST 比较运算符枚举 → 内部 CompOp（EQ/NE/LT/GT/LE/GE 一一映射）
CompOp Analyze::convert_sv_comp_op(ast::SvCompOp op) {
    std::map<ast::SvCompOp, CompOp> m = {
        {ast::SV_OP_EQ, OP_EQ}, {ast::SV_OP_NE, OP_NE}, {ast::SV_OP_LT, OP_LT},
        {ast::SV_OP_GT, OP_GT}, {ast::SV_OP_LE, OP_LE}, {ast::SV_OP_GE, OP_GE},
    };
    return m.at(op);
}
