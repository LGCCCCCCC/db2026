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

enum IsolationLevelType {
    ISO_SNAPSHOT, ISO_SERIALIZABLE
};

enum AggType {
    AGG_NONE, AGG_COUNT, AGG_MAX, AGG_MIN, AGG_SUM, AGG_AVG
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

struct TableRef {
    std::string tab_name;
    std::string alias;
};

struct Expr : public TreeNode {
};

struct Value : public Expr {
};

struct IntLit : public Value {
    int val;

    IntLit(int val_) : val(val_) {}
};

struct FloatLit : public Value {
    float val;

    FloatLit(float val_) : val(val_) {}
};

struct StringLit : public Value {
    std::string val;

    StringLit(std::string val_) : val(std::move(val_)) {}
};

struct BoolLit : public Value {
    bool val;

    BoolLit(bool val_) : val(val_) {}
};

struct ParamRef : public Value {
    int ordinal;

    explicit ParamRef(int ordinal_) : ordinal(ordinal_) {}
};

struct Col : public Expr {
    std::string tab_name;
    std::string col_name;

    Col(std::string tab_name_, std::string col_name_) :
            tab_name(std::move(tab_name_)), col_name(std::move(col_name_)) {}
};

struct AggExpr : public Expr {
    AggType agg_type;
    std::shared_ptr<Col> col;
    bool is_star;
    bool is_distinct;

    AggExpr(AggType agg_type_, std::shared_ptr<Col> col_, bool is_star_, bool is_distinct_ = false)
        : agg_type(agg_type_), col(std::move(col_)), is_star(is_star_), is_distinct(is_distinct_) {}
};

struct ArithExpr : public Expr {
    std::shared_ptr<Expr> lhs;
    char op;
    std::shared_ptr<Expr> rhs;

    ArithExpr(std::shared_ptr<Expr> lhs_, char op_, std::shared_ptr<Expr> rhs_)
        : lhs(std::move(lhs_)), op(op_), rhs(std::move(rhs_)) {}
};

struct SelectItem : public TreeNode {
    std::shared_ptr<Expr> expr;
    std::string alias;

    SelectItem(std::shared_ptr<Expr> expr_, std::string alias_)
        : expr(std::move(expr_)), alias(std::move(alias_)) {}
};

struct SetClause : public TreeNode {
    std::string col_name;
    std::shared_ptr<Expr> expr;

    SetClause(std::string col_name_, std::shared_ptr<Value> val_) :
            col_name(std::move(col_name_)), expr(std::move(val_)) {}

    SetClause(std::string col_name_, std::shared_ptr<Expr> expr_) :
            col_name(std::move(col_name_)), expr(std::move(expr_)) {}
};

struct BinaryExpr : public TreeNode {
    std::shared_ptr<Expr> lhs;
    SvCompOp op;
    std::shared_ptr<Expr> rhs;

    BinaryExpr(std::shared_ptr<Expr> lhs_, SvCompOp op_, std::shared_ptr<Expr> rhs_) :
            lhs(std::move(lhs_)), op(op_), rhs(std::move(rhs_)) {}
};

struct TableList {
    std::vector<TableRef> tabs;
    std::vector<std::shared_ptr<BinaryExpr>> conds;
};

struct OrderBy : public TreeNode
{
    std::shared_ptr<Col> cols;
    OrderByDir orderby_dir;
    OrderBy( std::shared_ptr<Col> cols_, OrderByDir orderby_dir_) :
       cols(std::move(cols_)), orderby_dir(std::move(orderby_dir_)) {}
};

struct InsertStmt : public TreeNode {
    std::string tab_name;
    std::vector<std::shared_ptr<Value>> vals;

    InsertStmt(std::string tab_name_, std::vector<std::shared_ptr<Value>> vals_) :
            tab_name(std::move(tab_name_)), vals(std::move(vals_)) {}
};

struct DeleteStmt : public TreeNode {
    std::string tab_name;
    std::vector<std::shared_ptr<BinaryExpr>> conds;

    DeleteStmt(std::string tab_name_, std::vector<std::shared_ptr<BinaryExpr>> conds_) :
            tab_name(std::move(tab_name_)), conds(std::move(conds_)) {}
};

struct StaticCheckpoint : public TreeNode {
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

struct SelectStmt : public TreeNode {
    std::vector<std::shared_ptr<Col>> cols;
    std::vector<std::shared_ptr<SelectItem>> items;
    std::vector<TableRef> tabs;
    std::vector<std::shared_ptr<BinaryExpr>> conds;
    std::vector<std::shared_ptr<Col>> group_cols;
    std::vector<std::shared_ptr<BinaryExpr>> having_conds;
    std::vector<std::shared_ptr<JoinExpr>> jointree;


    bool has_sort;
    std::shared_ptr<OrderBy> order;
    std::vector<std::shared_ptr<OrderBy>> order_bys;
    int limit = -1;
    int limit_param_index = -1;

    void set_limit(int encoded_limit) {
        if (encoded_limit <= -2) {
            limit = 0;
            limit_param_index = -encoded_limit - 2;
        } else {
            limit = encoded_limit;
            limit_param_index = -1;
        }
    }


    SelectStmt(std::vector<std::shared_ptr<Col>> cols_,
               std::vector<TableRef> tabs_,
               std::vector<std::shared_ptr<BinaryExpr>> conds_,
               std::shared_ptr<OrderBy> order_) :
            cols(std::move(cols_)), tabs(std::move(tabs_)), conds(std::move(conds_)),
            order(std::move(order_)) {
                has_sort = (bool)order;
                if (order) {
                    order_bys.push_back(order);
                }
            }

    SelectStmt(std::vector<std::shared_ptr<Col>> cols_,
               std::vector<TableRef> tabs_,
               std::vector<std::shared_ptr<BinaryExpr>> conds_,
               std::vector<std::shared_ptr<OrderBy>> order_bys_,
               int limit_) :
            cols(std::move(cols_)), tabs(std::move(tabs_)), conds(std::move(conds_)),
            order_bys(std::move(order_bys_)) {
                set_limit(limit_);
                has_sort = !order_bys.empty();
                order = has_sort ? order_bys.front() : nullptr;
            }

    SelectStmt(std::vector<std::shared_ptr<SelectItem>> items_,
               std::vector<TableRef> tabs_,
               std::vector<std::shared_ptr<BinaryExpr>> conds_,
               std::vector<std::shared_ptr<Col>> group_cols_,
               std::vector<std::shared_ptr<BinaryExpr>> having_conds_,
               std::shared_ptr<OrderBy> order_) :
            items(std::move(items_)), tabs(std::move(tabs_)), conds(std::move(conds_)),
            group_cols(std::move(group_cols_)), having_conds(std::move(having_conds_)),
            order(std::move(order_)) {
                has_sort = (bool)order;
                if (order) {
                    order_bys.push_back(order);
                }
                for (auto &item : items) {
                    if (auto col = std::dynamic_pointer_cast<Col>(item->expr)) {
                        cols.push_back(col);
                    }
                }
            }

    SelectStmt(std::vector<std::shared_ptr<SelectItem>> items_,
               std::vector<TableRef> tabs_,
               std::vector<std::shared_ptr<BinaryExpr>> conds_,
               std::vector<std::shared_ptr<Col>> group_cols_,
               std::vector<std::shared_ptr<BinaryExpr>> having_conds_,
               std::vector<std::shared_ptr<OrderBy>> order_bys_,
               int limit_) :
            items(std::move(items_)), tabs(std::move(tabs_)), conds(std::move(conds_)),
            group_cols(std::move(group_cols_)), having_conds(std::move(having_conds_)),
            order_bys(std::move(order_bys_)) {
                set_limit(limit_);
                has_sort = !order_bys.empty();
                order = has_sort ? order_bys.front() : nullptr;
                for (auto &item : items) {
                    if (auto col = std::dynamic_pointer_cast<Col>(item->expr)) {
                        cols.push_back(col);
                    }
                }
            }
};

struct ExplainAnalyze : public TreeNode {
    std::shared_ptr<SelectStmt> select;

    ExplainAnalyze(std::shared_ptr<SelectStmt> select_) : select(std::move(select_)) {}
};

struct UnionSelect : public TreeNode {
    std::vector<std::shared_ptr<SelectStmt>> branches;
    std::string alias;
    std::vector<std::shared_ptr<OrderBy>> order_bys;

    UnionSelect(std::vector<std::shared_ptr<SelectStmt>> branches_, std::string alias_,
                std::vector<std::shared_ptr<OrderBy>> order_bys_)
        : branches(std::move(branches_)), alias(std::move(alias_)), order_bys(std::move(order_bys_)) {}
};

// set enable_nestloop
struct SetStmt : public TreeNode {
    SetKnobType set_knob_type_;
    bool bool_val_;

    SetStmt(SetKnobType &type, bool bool_value) :
        set_knob_type_(type), bool_val_(bool_value) { }
};

struct SetIsolationStmt : public TreeNode {
    IsolationLevelType isolation_level;

    SetIsolationStmt(IsolationLevelType isolation_level_) : isolation_level(isolation_level_) {}
};

// Semantic value
struct SemValue {
    int sv_int;
    float sv_float;
    std::string sv_str;
    bool sv_bool;
    OrderByDir sv_orderby_dir;
    std::vector<std::string> sv_strs;
    TableRef sv_table_ref;
    TableList sv_table_list;
    std::shared_ptr<SelectStmt> sv_select;
    std::vector<std::shared_ptr<SelectStmt>> sv_selects;

    std::shared_ptr<TreeNode> sv_node;

    SvCompOp sv_comp_op;

    std::shared_ptr<TypeLen> sv_type_len;

    std::shared_ptr<Field> sv_field;
    std::vector<std::shared_ptr<Field>> sv_fields;

    std::shared_ptr<Expr> sv_expr;
    std::shared_ptr<SelectItem> sv_select_item;
    std::vector<std::shared_ptr<SelectItem>> sv_select_items;
    AggType sv_agg_type;

    std::shared_ptr<Value> sv_val;
    std::vector<std::shared_ptr<Value>> sv_vals;

    std::shared_ptr<Col> sv_col;
    std::vector<std::shared_ptr<Col>> sv_cols;

    std::shared_ptr<SetClause> sv_set_clause;
    std::vector<std::shared_ptr<SetClause>> sv_set_clauses;

    std::shared_ptr<BinaryExpr> sv_cond;
    std::vector<std::shared_ptr<BinaryExpr>> sv_conds;

    std::shared_ptr<OrderBy> sv_orderby;
    std::vector<std::shared_ptr<OrderBy>> sv_orderbys;

    SetKnobType sv_setKnobType;
    IsolationLevelType sv_isolation_level;
};

extern std::shared_ptr<ast::TreeNode> parse_tree;

}

#define YYSTYPE ast::SemValue
