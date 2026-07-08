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

#include <vector>
#include <string>
#include <memory>

enum JoinType {
    INNER_JOIN, LEFT_JOIN, RIGHT_JOIN, FULL_JOIN
};
namespace ast {

enum SvType {
    SV_TYPE_INT, SV_TYPE_FLOAT, SV_TYPE_STRING, SV_TYPE_BOOL
};

enum SvCompOp {
    SV_OP_EQ, SV_OP_NE, SV_OP_LT, SV_OP_GT, SV_OP_LE, SV_OP_GE
};

enum OrderByDir {
    OrderBy_DEFAULT,
    OrderBy_ASC,
    OrderBy_DESC
};

enum SetKnobType {
    EnableNestLoop, EnableSortMerge
};

enum AggFuncType {
    AGG_FUNC_NONE, AGG_FUNC_COUNT, AGG_FUNC_MAX, AGG_FUNC_MIN, AGG_FUNC_SUM, AGG_FUNC_AVG
};

// Base class for tree nodes
struct TreeNode {
    virtual ~TreeNode() = default;  // enable polymorphism
};

struct Help : public TreeNode {
};

struct ShowTables : public TreeNode {
};

struct ShowIndex : public TreeNode {
    std::string tab_name;

    ShowIndex(std::string tab_name_) : tab_name(std::move(tab_name_)) {}
};

struct TxnBegin : public TreeNode {
};

struct TxnCommit : public TreeNode {
};

struct TxnAbort : public TreeNode {
};

struct TxnRollback : public TreeNode {
};

struct SetIsolationStmt : public TreeNode {
    bool serializable;

    SetIsolationStmt(bool serializable_) : serializable(serializable_) {}
};

struct TypeLen : public TreeNode {
    SvType type;
    int len;

    TypeLen(SvType type_, int len_) : type(type_), len(len_) {}
};

struct Field : public TreeNode {
};

struct ColDef : public Field {
    std::string col_name;
    std::shared_ptr<TypeLen> type_len;

    ColDef(std::string col_name_, std::shared_ptr<TypeLen> type_len_) :
            col_name(std::move(col_name_)), type_len(std::move(type_len_)) {}
};

struct CreateTable : public TreeNode {
    std::string tab_name;
    std::vector<std::shared_ptr<Field>> fields;

    CreateTable(std::string tab_name_, std::vector<std::shared_ptr<Field>> fields_) :
            tab_name(std::move(tab_name_)), fields(std::move(fields_)) {}
};

struct DropTable : public TreeNode {
    std::string tab_name;

    DropTable(std::string tab_name_) : tab_name(std::move(tab_name_)) {}
};

struct StaticCheckpoint : public TreeNode {
};

struct DescTable : public TreeNode {
    std::string tab_name;

    DescTable(std::string tab_name_) : tab_name(std::move(tab_name_)) {}
};

struct CreateIndex : public TreeNode {
    std::string tab_name;
    std::vector<std::string> col_names;

    CreateIndex(std::string tab_name_, std::vector<std::string> col_names_) :
            tab_name(std::move(tab_name_)), col_names(std::move(col_names_)) {}
};

struct DropIndex : public TreeNode {
    std::string tab_name;
    std::vector<std::string> col_names;

    DropIndex(std::string tab_name_, std::vector<std::string> col_names_) :
            tab_name(std::move(tab_name_)), col_names(std::move(col_names_)) {}
};

struct Expr : public TreeNode {
};

struct Value : public Expr {
};

struct IntLit : public Value {
    int val;
    std::string raw_text;

    IntLit(int val_, std::string raw_text_ = "") :
            val(val_), raw_text(std::move(raw_text_)) {}
};

struct FloatLit : public Value {
    float val;
    std::string raw_text;

    FloatLit(float val_, std::string raw_text_ = "") :
            val(val_), raw_text(std::move(raw_text_)) {}
};

struct StringLit : public Value {
    std::string val;

    StringLit(std::string val_) : val(std::move(val_)) {}
};

struct BoolLit : public Value {
    bool val;

    BoolLit(bool val_) : val(val_) {}
};

struct Col : public Expr {
    std::string tab_name;
    std::string col_name;

    Col(std::string tab_name_, std::string col_name_) :
            tab_name(std::move(tab_name_)), col_name(std::move(col_name_)) {}
};

struct SetClause : public TreeNode {
    std::string col_name;
    std::shared_ptr<Value> val;
    bool is_rhs_expr = false;
    std::shared_ptr<Col> rhs_col;
    bool rhs_add = true;

    SetClause(std::string col_name_, std::shared_ptr<Value> val_) :
            col_name(std::move(col_name_)), val(std::move(val_)) {}

    SetClause(std::string col_name_, std::shared_ptr<Col> rhs_col_, bool rhs_add_,
              std::shared_ptr<Value> val_) :
            col_name(std::move(col_name_)), val(std::move(val_)), is_rhs_expr(true),
            rhs_col(std::move(rhs_col_)), rhs_add(rhs_add_) {}
};

struct BinaryExpr : public TreeNode {
    std::shared_ptr<Col> lhs;
    SvCompOp op;
    std::shared_ptr<Expr> rhs;

    BinaryExpr(std::shared_ptr<Col> lhs_, SvCompOp op_, std::shared_ptr<Expr> rhs_) :
            lhs(std::move(lhs_)), op(op_), rhs(std::move(rhs_)) {}
};

struct SelectExpr : public TreeNode {
    bool is_agg;
    AggFuncType agg_type;
    bool agg_star;
    std::shared_ptr<Col> col;
    std::string alias;

    SelectExpr(std::shared_ptr<Col> col_, std::string alias_ = "") :
            is_agg(false), agg_type(AGG_FUNC_NONE), agg_star(false),
            col(std::move(col_)), alias(std::move(alias_)) {}

    SelectExpr(AggFuncType agg_type_, bool agg_star_, std::shared_ptr<Col> col_, std::string alias_ = "") :
            is_agg(true), agg_type(agg_type_), agg_star(agg_star_),
            col(std::move(col_)), alias(std::move(alias_)) {}
};

struct HavingExpr : public TreeNode {
    bool is_rhs_val;
    std::shared_ptr<SelectExpr> expr;
    std::shared_ptr<Value> val;

    HavingExpr(std::shared_ptr<SelectExpr> expr_) :
            is_rhs_val(false), expr(std::move(expr_)) {}

    HavingExpr(std::shared_ptr<Value> val_) :
            is_rhs_val(true), val(std::move(val_)) {}
};

struct HavingCond : public TreeNode {
    std::shared_ptr<SelectExpr> lhs;
    SvCompOp op;
    std::shared_ptr<HavingExpr> rhs;

    HavingCond(std::shared_ptr<SelectExpr> lhs_, SvCompOp op_, std::shared_ptr<HavingExpr> rhs_) :
            lhs(std::move(lhs_)), op(op_), rhs(std::move(rhs_)) {}
};

struct OrderByItem {
    std::shared_ptr<SelectExpr> expr;
    OrderByDir orderby_dir;

    OrderByItem() = default;
    OrderByItem(std::shared_ptr<SelectExpr> expr_, OrderByDir orderby_dir_) :
            expr(std::move(expr_)), orderby_dir(orderby_dir_) {}
};

struct OrderBy : public TreeNode
{
    std::shared_ptr<Col> cols;
    std::vector<OrderByItem> items;
    OrderByDir orderby_dir;
    OrderBy( std::shared_ptr<Col> cols_, OrderByDir orderby_dir_) :
       cols(std::move(cols_)), orderby_dir(std::move(orderby_dir_)) {}
    OrderBy(std::vector<OrderByItem> items_) :
        items(std::move(items_)), orderby_dir(OrderBy_DEFAULT) {
            if (!items.empty()) {
                cols = items.front().expr->col;
                orderby_dir = items.front().orderby_dir;
            }
        }
};

struct InsertStmt : public TreeNode {
    std::string tab_name;
    std::vector<std::shared_ptr<Value>> vals;

    InsertStmt(std::string tab_name_, std::vector<std::shared_ptr<Value>> vals_) :
            tab_name(std::move(tab_name_)), vals(std::move(vals_)) {}
};

struct LoadStmt : public TreeNode {
    std::string file_name;
    std::string tab_name;

    LoadStmt(std::string file_name_, std::string tab_name_) :
            file_name(std::move(file_name_)), tab_name(std::move(tab_name_)) {}
};

struct DeleteStmt : public TreeNode {
    std::string tab_name;
    std::vector<std::shared_ptr<BinaryExpr>> conds;

    DeleteStmt(std::string tab_name_, std::vector<std::shared_ptr<BinaryExpr>> conds_) :
            tab_name(std::move(tab_name_)), conds(std::move(conds_)) {}
};

struct UpdateStmt : public TreeNode {
    std::string tab_name;
    std::vector<std::shared_ptr<SetClause>> set_clauses;
    std::vector<std::shared_ptr<BinaryExpr>> conds;

    UpdateStmt(std::string tab_name_,
               std::vector<std::shared_ptr<SetClause>> set_clauses_,
               std::vector<std::shared_ptr<BinaryExpr>> conds_) :
            tab_name(std::move(tab_name_)), set_clauses(std::move(set_clauses_)), conds(std::move(conds_)) {}
};

struct JoinExpr : public TreeNode {
    std::string left;
    std::string right;
    std::vector<std::shared_ptr<BinaryExpr>> conds;
    JoinType type;

    JoinExpr(std::string left_, std::string right_,
               std::vector<std::shared_ptr<BinaryExpr>> conds_, JoinType type_) :
            left(std::move(left_)), right(std::move(right_)), conds(std::move(conds_)), type(type_) {}
};

struct TableRef {
    std::string tab_name;
    std::string alias;

    TableRef() = default;
    TableRef(std::string tab_name_, std::string alias_ = "") :
            tab_name(std::move(tab_name_)), alias(std::move(alias_)) {}
};

struct TableList : public TreeNode {
    std::vector<TableRef> refs;
    std::vector<std::shared_ptr<BinaryExpr>> conds;

    TableList() = default;

    std::vector<std::string> tab_names() const {
        std::vector<std::string> names;
        names.reserve(refs.size());
        for (auto &ref : refs) {
            names.push_back(ref.tab_name);
        }
        return names;
    }
};

struct SelectStmt : public TreeNode {
    std::vector<std::shared_ptr<Col>> cols;
    std::vector<std::shared_ptr<SelectExpr>> select_exprs;
    std::vector<std::string> tabs;
    std::vector<TableRef> table_refs;
    std::vector<std::shared_ptr<BinaryExpr>> conds;
    std::vector<std::shared_ptr<JoinExpr>> jointree;
    std::vector<std::shared_ptr<Col>> group_cols;
    std::vector<std::shared_ptr<HavingCond>> having_conds;
    bool has_limit;
    int limit;

    
    bool has_sort;
    std::shared_ptr<OrderBy> order;


    SelectStmt(std::vector<std::shared_ptr<Col>> cols_,
               std::vector<std::string> tabs_,
               std::vector<std::shared_ptr<BinaryExpr>> conds_,
               std::shared_ptr<OrderBy> order_) :
            cols(std::move(cols_)), tabs(std::move(tabs_)), conds(std::move(conds_)), 
            order(std::move(order_)) {
                has_sort = (bool)order;
                has_limit = false;
                limit = 0;
                for (auto &col : cols) {
                    select_exprs.push_back(std::make_shared<SelectExpr>(col));
                }
            }

    SelectStmt(std::vector<std::shared_ptr<SelectExpr>> select_exprs_,
               std::vector<TableRef> table_refs_,
               std::vector<std::shared_ptr<BinaryExpr>> conds_,
               std::vector<std::shared_ptr<Col>> group_cols_,
               std::vector<std::shared_ptr<HavingCond>> having_conds_,
               std::shared_ptr<OrderBy> order_,
               bool has_limit_ = false,
               int limit_ = 0) :
            select_exprs(std::move(select_exprs_)), table_refs(std::move(table_refs_)), conds(std::move(conds_)),
            group_cols(std::move(group_cols_)), having_conds(std::move(having_conds_)),
            has_limit(has_limit_), limit(limit_), order(std::move(order_)) {
                has_sort = (bool)order;
                for (auto &expr : select_exprs) {
                    if (!expr->is_agg) {
                        cols.push_back(expr->col);
                    }
                }
                tabs.reserve(table_refs.size());
                for (auto &ref : table_refs) {
                    tabs.push_back(ref.tab_name);
                }
            }
};

struct ExplainAnalyze : public TreeNode {
    std::shared_ptr<SelectStmt> select;

    ExplainAnalyze(std::shared_ptr<SelectStmt> select_) : select(std::move(select_)) {}
};

struct UnionStmt : public TreeNode {
    std::vector<std::shared_ptr<SelectExpr>> select_exprs;
    std::vector<std::shared_ptr<SelectStmt>> selects;
    std::string alias;
    std::shared_ptr<OrderBy> order;

    UnionStmt(std::vector<std::shared_ptr<SelectExpr>> select_exprs_,
              std::vector<std::shared_ptr<SelectStmt>> selects_,
              std::string alias_,
              std::shared_ptr<OrderBy> order_) :
            select_exprs(std::move(select_exprs_)), selects(std::move(selects_)),
            alias(std::move(alias_)), order(std::move(order_)) {}
};

// set enable_nestloop
struct SetStmt : public TreeNode {
    SetKnobType set_knob_type_;
    bool bool_val_;

    SetStmt(SetKnobType &type, bool bool_value) : 
        set_knob_type_(type), bool_val_(bool_value) { }
};

// Semantic value
struct SemValue {
    int sv_int;
    float sv_float;
    std::string sv_str;
    bool sv_bool;
    OrderByDir sv_orderby_dir;
    std::vector<std::string> sv_strs;

    std::shared_ptr<TreeNode> sv_node;

    SvCompOp sv_comp_op;

    std::shared_ptr<TypeLen> sv_type_len;

    std::shared_ptr<Field> sv_field;
    std::vector<std::shared_ptr<Field>> sv_fields;

    std::shared_ptr<Expr> sv_expr;

    std::shared_ptr<Value> sv_val;
    std::vector<std::shared_ptr<Value>> sv_vals;

    std::shared_ptr<Col> sv_col;
    std::vector<std::shared_ptr<Col>> sv_cols;

    AggFuncType sv_agg_type;
    std::shared_ptr<SelectExpr> sv_select_expr;
    std::vector<std::shared_ptr<SelectExpr>> sv_select_exprs;
    std::shared_ptr<SelectStmt> sv_select_stmt;
    std::vector<std::shared_ptr<SelectStmt>> sv_select_stmts;
    std::shared_ptr<HavingExpr> sv_having_expr;
    std::shared_ptr<HavingCond> sv_having_cond;
    std::vector<std::shared_ptr<HavingCond>> sv_having_conds;
    OrderByItem sv_orderby_item;
    std::vector<OrderByItem> sv_orderby_items;

    TableRef sv_table_ref;
    std::shared_ptr<TableList> sv_table_list;

    std::shared_ptr<SetClause> sv_set_clause;
    std::vector<std::shared_ptr<SetClause>> sv_set_clauses;

    std::shared_ptr<BinaryExpr> sv_cond;
    std::vector<std::shared_ptr<BinaryExpr>> sv_conds;

    std::shared_ptr<OrderBy> sv_orderby;

    SetKnobType sv_setKnobType;
};

extern std::shared_ptr<ast::TreeNode> parse_tree;

}

#define YYSTYPE ast::SemValue
