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
#include <map>

enum JoinType {
    INNER_JOIN, LEFT_JOIN, RIGHT_JOIN, FULL_JOIN
};

enum AggType {
    AGG_COUNT,
    AGG_MAX,
    AGG_MIN,
    AGG_SUM,
    AGG_AVG,      // 新增：平均值聚合
    AGG_COL  // 没有聚合函数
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

enum SvIsolationLevel {
    SV_ISOLATION_SNAPSHOT,
    SV_ISOLATION_SERIALIZABLE,
    SV_ISOLATION_READ_UNCOMMITTED,
    SV_ISOLATION_READ_COMMITTED,
    SV_ISOLATION_REPEATABLE_READ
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

struct CreateStaticCheckpoint : public TreeNode {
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

struct Col : public Expr {
    std::string tab_name;
    std::string col_name;

    Col(std::string tab_name_, std::string col_name_) :
            tab_name(std::move(tab_name_)), col_name(std::move(col_name_)) {}
};

// 算术操作符（用于 SET 子句中的表达式）
enum SvArithOp {
    SV_ARITH_NONE,   // 无算术运算，直接赋值
    SV_ARITH_ADD,    // +
    SV_ARITH_SUB,    // -
    SV_ARITH_MUL,    // *
};

// 算术项：一个运算符 + 一个操作数，用于表达链式算术
// 例如 col = col - v1 + v2 会产生两个 ArithTerm: (SUB, v1)、(ADD, v2)
struct ArithTerm {
    SvArithOp op;
    std::shared_ptr<Value> val;
    ArithTerm(SvArithOp op_, std::shared_ptr<Value> val_) : op(op_), val(std::move(val_)) {}
};

struct SetClause : public TreeNode {
    std::string col_name;
    std::shared_ptr<Value> val;          // 直接赋值时使用
    // 自引用表达式: col_name = ref_col [op val]...
    std::shared_ptr<Col> ref_col;        // 引用的列（如 col_score）
    SvArithOp arith_op;                  // 首个算术操作符（兼容旧代码；无算术时为 NONE）
    std::shared_ptr<Value> arith_val;    // 首个算术操作数（兼容旧代码）
    std::vector<ArithTerm> arith_terms;  // 完整算术项链（支持 col - v1 + v2 ...）

    // 直接赋值构造
    SetClause(std::string col_name_, std::shared_ptr<Value> val_) :
            col_name(std::move(col_name_)), val(std::move(val_)),
            arith_op(SV_ARITH_NONE) {}

    // 自引用表达式构造: col_name = ref_col arith_op arith_val（单个运算符）
    SetClause(std::string col_name_, std::shared_ptr<Col> ref_col_,
              SvArithOp arith_op_, std::shared_ptr<Value> arith_val_) :
            col_name(std::move(col_name_)),
            ref_col(std::move(ref_col_)),
            arith_op(arith_op_), arith_val(std::move(arith_val_)) {
        if (arith_op != SV_ARITH_NONE && arith_val != nullptr) {
            arith_terms.emplace_back(arith_op, arith_val);
        }
    }

    // 自引用表达式构造: col_name = ref_col 后接任意长度算术项链
    SetClause(std::string col_name_, std::shared_ptr<Col> ref_col_,
              std::vector<ArithTerm> terms) :
            col_name(std::move(col_name_)),
            ref_col(std::move(ref_col_)),
            arith_op(SV_ARITH_NONE),
            arith_terms(std::move(terms)) {
        if (!arith_terms.empty()) {
            arith_op = arith_terms[0].op;
            arith_val = arith_terms[0].val;
        }
    }
};

struct BinaryExpr : public TreeNode {
    std::shared_ptr<Col> lhs;
    SvCompOp op;
    std::shared_ptr<Expr> rhs;

    BinaryExpr(std::shared_ptr<Col> lhs_, SvCompOp op_, std::shared_ptr<Expr> rhs_) :
            lhs(std::move(lhs_)), op(op_), rhs(std::move(rhs_)) {}
};

struct BoundExpr : public TreeNode {
    std::shared_ptr<Col> col;
    AggType type;
    std::string alias;  // 别名
    bool is_distinct;   // 是否为 DISTINCT 聚合（如 COUNT(DISTINCT col)）

    BoundExpr(std::shared_ptr<Col> col_, AggType type_, std::string alias_ = "", bool is_distinct_ = false)
        : col(std::move(col_)), type(type_), alias(std::move(alias_)), is_distinct(is_distinct_) {}
};

struct HavingExpr : public TreeNode {
    std::shared_ptr<BoundExpr> lhs;
    SvCompOp op;
    std::shared_ptr<Expr> rhs;

    HavingExpr(std::shared_ptr<BoundExpr> lhs_, SvCompOp op_, std::shared_ptr<Expr> rhs_)
        : lhs(std::move(lhs_)), op(op_), rhs(std::move(rhs_)) {}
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
    
    // 添加别名支持
    std::string left_alias;
    std::string right_alias;

    JoinExpr(std::string left_, std::string right_,
               std::vector<std::shared_ptr<BinaryExpr>> conds_, JoinType type_) :
            left(std::move(left_)), right(std::move(right_)), conds(std::move(conds_)), type(type_),
            left_alias(""), right_alias("") {}
};

struct SelectStmt : public TreeNode {
    std::vector<std::shared_ptr<BoundExpr>> select_list;  // 修改：使用BoundExpr支持聚合
    std::vector<std::string> tabs;
    std::vector<std::shared_ptr<BinaryExpr>> conds;
    std::vector<std::shared_ptr<JoinExpr>> jointree;
    std::map<std::string, std::string> tab_aliases;  // alias -> real table name
    std::vector<std::shared_ptr<Col>> group_bys;  // 新增：GROUP BY列
    std::vector<std::shared_ptr<HavingExpr>> havings;  // 新增：HAVING条件
    
    bool has_sort;
    std::vector<std::shared_ptr<OrderBy>> orders;  // 多列 ORDER BY
    int limit;   // LIMIT n，-1 表示无限制


    SelectStmt(std::vector<std::shared_ptr<BoundExpr>> select_list_,
               std::vector<std::string> tabs_,
               std::vector<std::shared_ptr<BinaryExpr>> conds_,
               std::vector<std::shared_ptr<Col>> group_bys_,
               std::vector<std::shared_ptr<HavingExpr>> havings_,
               std::vector<std::shared_ptr<OrderBy>> orders_,
               int limit_ = -1) :
            select_list(std::move(select_list_)), tabs(std::move(tabs_)), conds(std::move(conds_)),
            group_bys(std::move(group_bys_)), havings(std::move(havings_)),
            orders(std::move(orders_)), limit(limit_) {
                has_sort = !orders.empty();
            }
};

struct ExplainStmt : public TreeNode {
    bool analyze;
    std::shared_ptr<SelectStmt> sel_stmt;
    
    ExplainStmt(bool analyze_, std::shared_ptr<SelectStmt> sel_stmt_) :
            analyze(analyze_), sel_stmt(std::move(sel_stmt_)) {}
};

// UNION statement: SELECT ... UNION SELECT ... [UNION SELECT ...]
struct UnionStmt : public TreeNode {
    std::vector<std::shared_ptr<SelectStmt>> select_stmts;  // 各分支SELECT语句
    std::vector<std::shared_ptr<OrderBy>> orders;            // 多列ORDER BY
    bool has_sort;

    UnionStmt(std::vector<std::shared_ptr<SelectStmt>> select_stmts_,
              std::vector<std::shared_ptr<OrderBy>> orders_)
        : select_stmts(std::move(select_stmts_)), orders(std::move(orders_)) {
        has_sort = !orders.empty();
    }
};

// set enable_nestloop
struct SetStmt : public TreeNode {
    SetKnobType set_knob_type_;
    bool bool_val_;

    SetStmt(SetKnobType &type, bool bool_value) : 
        set_knob_type_(type), bool_val_(bool_value) { }
};

// SET TRANSACTION ISOLATION LEVEL ...
struct SetIsolationLevelStmt : public TreeNode {
    SvIsolationLevel isolation_level_;

    SetIsolationLevelStmt(SvIsolationLevel level) : isolation_level_(level) {}
};

// SET OUTPUT_FILE ON/OFF
struct SetOutputFileStmt : public TreeNode {
    bool output_file_on_;

    SetOutputFileStmt(bool on) : output_file_on_(on) {}
};

// LOAD file_name INTO table_name
struct LoadStmt : public TreeNode {
    std::string file_name;
    std::string tab_name;

    LoadStmt(std::string file_name_, std::string tab_name_) :
            file_name(std::move(file_name_)), tab_name(std::move(tab_name_)) {}
};

// Semantic value
struct SemValue {
    int sv_int;
    float sv_float;
    std::string sv_str;
    bool sv_bool;
    OrderByDir sv_orderby_dir;
    AggType sv_agg_type;  // 新增：聚合类型
    std::vector<std::string> sv_strs;
    
    // 用于存储表名和别名的pair
    std::pair<std::string, std::string> sv_table_alias;  // (table_name, alias)
    std::vector<std::pair<std::string, std::string>> sv_table_aliases;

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

    std::shared_ptr<BoundExpr> sv_bound;  // 新增：聚合表达式
    std::vector<std::shared_ptr<BoundExpr>> sv_bounds;  // 新增：聚合表达式列表

    std::shared_ptr<HavingExpr> sv_having;  // 新增：HAVING表达式
    std::vector<std::shared_ptr<HavingExpr>> sv_havings;  // 新增：HAVING表达式列表

    std::shared_ptr<SetClause> sv_set_clause;
    std::vector<std::shared_ptr<SetClause>> sv_set_clauses;

    ArithTerm sv_arith_term{SV_ARITH_NONE, nullptr};   // 单个算术项
    std::vector<ArithTerm> sv_arith_terms;             // 算术项链

    std::shared_ptr<BinaryExpr> sv_cond;
    std::vector<std::shared_ptr<BinaryExpr>> sv_conds;

    std::shared_ptr<OrderBy> sv_orderby;
    std::vector<std::shared_ptr<OrderBy>> sv_orderbys;  // 多列排序

    SetKnobType sv_setKnobType;
    
    // 用于 JOIN...ON 的结构
    std::shared_ptr<JoinExpr> sv_join_expr;
    std::vector<std::shared_ptr<JoinExpr>> sv_join_exprs;
    
    // 用于 UNION 的结构
    std::vector<std::shared_ptr<SelectStmt>> sv_select_stmts;
};

extern std::shared_ptr<ast::TreeNode> parse_tree;

}

#define YYSTYPE ast::SemValue
