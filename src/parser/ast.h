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
#include <stdexcept>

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

// 参数占位节点（$n）。仅出现在 PREPARE_SET 编译出的模板 AST 中，
// EXEC_BATCH 时由 CloneAstNode 用实参字面量替换（替换后绝不进入 analyze/executor）。
struct ParameterRef : public Value {
    int ordinal;  // 1-based 参数序号

    explicit ParameterRef(int o) : ordinal(o) {}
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

// 深拷贝 AST；param_bind 非空时把 ParameterRef 替换为对应序号的参数字面量。
// 用途：PREPARE_SET 把 SQL 模板（含 $n）编译为模板 AST 并缓存；
// EXEC_BATCH 每次用本次参数值实例化（跳过 flex/bison 解析，消除 parser_mutex convoy），
// 再交给 analyze -> plan -> portal 执行。analyze 每次运行，天然感知 schema 变化。
inline std::shared_ptr<TreeNode> CloneAstNode(const std::shared_ptr<TreeNode> &node,
                                              const std::vector<std::shared_ptr<Value>> *param_bind = nullptr) {
    if (node == nullptr) return nullptr;
    if (param_bind != nullptr) {
        if (auto pr = std::dynamic_pointer_cast<ParameterRef>(node)) {
            int idx = pr->ordinal - 1;
            if (idx < 0 || static_cast<size_t>(idx) >= param_bind->size()) {
                throw std::runtime_error("prepared parameter marker out of range");
            }
            return (*param_bind)[static_cast<size_t>(idx)];  // 替换为本次参数字面量
        }
    }
    if (auto lit = std::dynamic_pointer_cast<IntLit>(node)) {
        return std::make_shared<IntLit>(lit->val);
    }
    if (auto lit = std::dynamic_pointer_cast<FloatLit>(node)) {
        return std::make_shared<FloatLit>(lit->val);
    }
    if (auto lit = std::dynamic_pointer_cast<StringLit>(node)) {
        return std::make_shared<StringLit>(lit->val);
    }
    if (auto lit = std::dynamic_pointer_cast<BoolLit>(node)) {
        return std::make_shared<BoolLit>(lit->val);
    }
    if (auto c = std::dynamic_pointer_cast<Col>(node)) {
        return std::make_shared<Col>(c->tab_name, c->col_name);
    }
    if (auto sc = std::dynamic_pointer_cast<SetClause>(node)) {
        auto copy = std::make_shared<SetClause>(
            sc->col_name,
            std::static_pointer_cast<Value>(CloneAstNode(sc->val, param_bind)));
        copy->ref_col = sc->ref_col == nullptr
                            ? nullptr
                            : std::static_pointer_cast<Col>(CloneAstNode(sc->ref_col, param_bind));
        copy->arith_op = sc->arith_op;
        copy->arith_val = sc->arith_val == nullptr
                              ? nullptr
                              : std::static_pointer_cast<Value>(CloneAstNode(sc->arith_val, param_bind));
        copy->arith_terms.clear();
        for (const auto &t : sc->arith_terms) {
            copy->arith_terms.emplace_back(t.op,
                std::static_pointer_cast<Value>(CloneAstNode(t.val, param_bind)));
        }
        return copy;
    }
    if (auto be = std::dynamic_pointer_cast<BinaryExpr>(node)) {
        auto lhs = std::static_pointer_cast<Col>(CloneAstNode(be->lhs, param_bind));
        auto rhs = std::static_pointer_cast<Expr>(CloneAstNode(be->rhs, param_bind));
        return std::make_shared<BinaryExpr>(lhs, be->op, rhs);
    }
    if (auto bd = std::dynamic_pointer_cast<BoundExpr>(node)) {
        auto col = std::static_pointer_cast<Col>(CloneAstNode(bd->col, param_bind));
        return std::make_shared<BoundExpr>(col, bd->type, bd->alias, bd->is_distinct);
    }
    if (auto h = std::dynamic_pointer_cast<HavingExpr>(node)) {
        auto lhs = std::static_pointer_cast<BoundExpr>(CloneAstNode(h->lhs, param_bind));
        auto rhs = std::static_pointer_cast<Expr>(CloneAstNode(h->rhs, param_bind));
        return std::make_shared<HavingExpr>(lhs, h->op, rhs);
    }
    if (auto ob = std::dynamic_pointer_cast<OrderBy>(node)) {
        auto cols = std::static_pointer_cast<Col>(CloneAstNode(ob->cols, param_bind));
        return std::make_shared<OrderBy>(cols, ob->orderby_dir);
    }
    if (auto ins = std::dynamic_pointer_cast<InsertStmt>(node)) {
        std::vector<std::shared_ptr<Value>> vals;
        vals.reserve(ins->vals.size());
        for (const auto &v : ins->vals) {
            vals.push_back(std::static_pointer_cast<Value>(CloneAstNode(v, param_bind)));
        }
        return std::make_shared<InsertStmt>(ins->tab_name, std::move(vals));
    }
    if (auto del = std::dynamic_pointer_cast<DeleteStmt>(node)) {
        std::vector<std::shared_ptr<BinaryExpr>> conds;
        conds.reserve(del->conds.size());
        for (const auto &c : del->conds) {
            conds.push_back(std::static_pointer_cast<BinaryExpr>(CloneAstNode(c, param_bind)));
        }
        return std::make_shared<DeleteStmt>(del->tab_name, std::move(conds));
    }
    if (auto upd = std::dynamic_pointer_cast<UpdateStmt>(node)) {
        std::vector<std::shared_ptr<SetClause>> sets;
        sets.reserve(upd->set_clauses.size());
        for (const auto &s : upd->set_clauses) {
            sets.push_back(std::static_pointer_cast<SetClause>(CloneAstNode(s, param_bind)));
        }
        std::vector<std::shared_ptr<BinaryExpr>> conds;
        conds.reserve(upd->conds.size());
        for (const auto &c : upd->conds) {
            conds.push_back(std::static_pointer_cast<BinaryExpr>(CloneAstNode(c, param_bind)));
        }
        return std::make_shared<UpdateStmt>(upd->tab_name, std::move(sets), std::move(conds));
    }
    if (auto join = std::dynamic_pointer_cast<JoinExpr>(node)) {
        std::vector<std::shared_ptr<BinaryExpr>> conds;
        conds.reserve(join->conds.size());
        for (const auto &c : join->conds) {
            conds.push_back(std::static_pointer_cast<BinaryExpr>(CloneAstNode(c, param_bind)));
        }
        auto copy = std::make_shared<JoinExpr>(join->left, join->right, std::move(conds), join->type);
        copy->left_alias = join->left_alias;
        copy->right_alias = join->right_alias;
        return copy;
    }
    if (auto sel = std::dynamic_pointer_cast<SelectStmt>(node)) {
        std::vector<std::shared_ptr<BoundExpr>> sl;
        sl.reserve(sel->select_list.size());
        for (const auto &b : sel->select_list) {
            sl.push_back(std::static_pointer_cast<BoundExpr>(CloneAstNode(b, param_bind)));
        }
        std::vector<std::shared_ptr<BinaryExpr>> conds;
        conds.reserve(sel->conds.size());
        for (const auto &c : sel->conds) {
            conds.push_back(std::static_pointer_cast<BinaryExpr>(CloneAstNode(c, param_bind)));
        }
        std::vector<std::shared_ptr<Col>> gbs;
        gbs.reserve(sel->group_bys.size());
        for (const auto &g : sel->group_bys) {
            gbs.push_back(std::static_pointer_cast<Col>(CloneAstNode(g, param_bind)));
        }
        std::vector<std::shared_ptr<HavingExpr>> hvs;
        hvs.reserve(sel->havings.size());
        for (const auto &h : sel->havings) {
            hvs.push_back(std::static_pointer_cast<HavingExpr>(CloneAstNode(h, param_bind)));
        }
        std::vector<std::shared_ptr<OrderBy>> orders;
        orders.reserve(sel->orders.size());
        for (const auto &o : sel->orders) {
            orders.push_back(std::static_pointer_cast<OrderBy>(CloneAstNode(o, param_bind)));
        }
        auto copy = std::make_shared<SelectStmt>(std::move(sl), sel->tabs, std::move(conds),
                                                 std::move(gbs), std::move(hvs), std::move(orders),
                                                 sel->limit);
        for (const auto &j : sel->jointree) {
            copy->jointree.push_back(std::static_pointer_cast<JoinExpr>(CloneAstNode(j, param_bind)));
        }
        copy->tab_aliases = sel->tab_aliases;
        return copy;
    }
    if (auto u = std::dynamic_pointer_cast<UnionStmt>(node)) {
        std::vector<std::shared_ptr<SelectStmt>> stmts;
        stmts.reserve(u->select_stmts.size());
        for (const auto &s : u->select_stmts) {
            stmts.push_back(std::static_pointer_cast<SelectStmt>(CloneAstNode(s, param_bind)));
        }
        std::vector<std::shared_ptr<OrderBy>> orders;
        orders.reserve(u->orders.size());
        for (const auto &o : u->orders) {
            orders.push_back(std::static_pointer_cast<OrderBy>(CloneAstNode(o, param_bind)));
        }
        return std::make_shared<UnionStmt>(std::move(stmts), std::move(orders));
    }
    if (auto e = std::dynamic_pointer_cast<ExplainStmt>(node)) {
        auto s = std::static_pointer_cast<SelectStmt>(CloneAstNode(e->sel_stmt, param_bind));
        return std::make_shared<ExplainStmt>(e->analyze, s);
    }
    // 事务控制语句（TPC-C 的 BEGIN/COMMIT/ABORT 也是 prepared op，无子节点）。
    if (std::dynamic_pointer_cast<TxnBegin>(node)) return std::make_shared<TxnBegin>();
    if (std::dynamic_pointer_cast<TxnCommit>(node)) return std::make_shared<TxnCommit>();
    if (std::dynamic_pointer_cast<TxnAbort>(node)) return std::make_shared<TxnAbort>();
    if (std::dynamic_pointer_cast<TxnRollback>(node)) return std::make_shared<TxnRollback>();
    throw std::runtime_error("CloneAstNode: unsupported AST node");
}

}  // namespace ast

#define YYSTYPE ast::SemValue
