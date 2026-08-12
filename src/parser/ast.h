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

// ============================================================================
// 文件头注释（2026 线下功能题备赛专用，仅增加注释，未改动任何定义）
// ----------------------------------------------------------------------------
// 文件作用：SQL 抽象语法树（AST）节点定义。parser 的输出中间表示，供 analyze
//           层语义分析使用。含枚举（JoinType / AggType / SvCompOp / SetKnobType）
//           与各语句节点（SelectStmt / JoinExpr / SetStmt / SetOpStmt 等）。
//
// 涉及章节（《2026年线下功能题完整修改方案.md》第 X 章对应修改点）：
//   第 1 章  外连接     —— JoinType 枚举（INNER/LEFT/RIGHT/FULL）已存在，无需改
//   第 2 章  DISTINCT   —— SelectStmt 增加 distinct 字段
//   第 3 章  集合运算   —— 新增 SetOpStmt 节点 / SemValue 扩展
//   第 4 章  LIKE       —— 比较运算定义在 common.h（ast 层 SvCompOp 无 LIKE）
//   第 5 章  IS NULL    —— 谓词节点扩展
//   第 6 章  OR         —— 逻辑表达式节点
//   第 7/8 章 子查询    —— 子查询表达式节点
//   第 9 章  视图       —— CreateViewStmt / DropViewStmt 节点
//   第 10 章 窗口函数   —— BoundExpr 之后新增 WindowExpr 节点；SemValue 扩展
//   第 12 章 Hash Join  —— SetKnobType 枚举追加 EnableHashJoin
//
// 关键结构位置：JoinType（L17）、AggType（L21）、ast::SetKnobType（L46）、
//               ast::BoundExpr（L240 附近）、SemValue（L430 附近）。
// ============================================================================

#include <vector>
#include <string>
#include <memory>
#include <map>

// 连接类型：内连接 / 左外 / 右外 / 全外（JOIN 子句）
enum JoinType {
    INNER_JOIN, LEFT_JOIN, RIGHT_JOIN, FULL_JOIN
};

// 聚合类型：COUNT/MAX/MIN/SUM/AVG；AGG_COL 表示无聚合（普通列投影）
enum AggType {
    AGG_COUNT,
    AGG_MAX,
    AGG_MIN,
    AGG_SUM,
    AGG_AVG,      // 新增：平均值聚合
    AGG_COL  // 没有聚合函数
};

namespace ast {

// 字面量类型：整型 / 浮点 / 字符串 / 布尔
enum SvType {
    SV_TYPE_INT, SV_TYPE_FLOAT, SV_TYPE_STRING, SV_TYPE_BOOL
};

// 比较运算符（SQL 层）：等于/不等/小于/大于/小于等于/大于等于
enum SvCompOp {
    SV_OP_EQ, SV_OP_NE, SV_OP_LT, SV_OP_GT, SV_OP_LE, SV_OP_GE
};

// 排序方向：默认 / 升序 / 降序
enum OrderByDir {
    OrderBy_DEFAULT,
    OrderBy_ASC,
    OrderBy_DESC
};

// 优化器旋钮（SET enable_xxx = on/off）：嵌套循环 / 排序归并
enum SetKnobType {
    EnableNestLoop, EnableSortMerge
};

// 会话隔离级别：快照 / 可串行化 / 读未提交 / 读已提交 / 可重复读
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

// 空语句节点：HELP / SHOW TABLES / 事务控制（BEGIN/COMMIT/ABORT/ROLLBACK）
struct Help : public TreeNode {
};

struct ShowTables : public TreeNode {
};

// 显示指定表上的所有索引（SHOW INDEX FROM tb）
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

// 列类型描述：类型 + 长度（CHAR 用 len 表示字符数）
struct TypeLen : public TreeNode {
    SvType type;
    int len;

    TypeLen(SvType type_, int len_) : type(type_), len(len_) {}
};

// 建表字段基类（占位，具体字段为 ColDef）
struct Field : public TreeNode {
};

// 建表列定义：列名 + 类型长度
struct ColDef : public Field {
    std::string col_name;
    std::shared_ptr<TypeLen> type_len;

    ColDef(std::string col_name_, std::shared_ptr<TypeLen> type_len_) :
            col_name(std::move(col_name_)), type_len(std::move(type_len_)) {}
};

// 建表语句：表名 + 字段列表
struct CreateTable : public TreeNode {
    std::string tab_name;
    std::vector<std::shared_ptr<Field>> fields;

    CreateTable(std::string tab_name_, std::vector<std::shared_ptr<Field>> fields_) :
            tab_name(std::move(tab_name_)), fields(std::move(fields_)) {}
};

// 删表语句
struct DropTable : public TreeNode {
    std::string tab_name;

    DropTable(std::string tab_name_) : tab_name(std::move(tab_name_)) {}
};

// 描述表结构语句（DESC tb）
struct DescTable : public TreeNode {
    std::string tab_name;

    DescTable(std::string tab_name_) : tab_name(std::move(tab_name_)) {}
};

// 建索引语句：表名 + 索引列列表（支持复合索引）
struct CreateIndex : public TreeNode {
    std::string tab_name;
    std::vector<std::string> col_names;

    CreateIndex(std::string tab_name_, std::vector<std::string> col_names_) :
            tab_name(std::move(tab_name_)), col_names(std::move(col_names_)) {}
};

// 删索引语句
struct DropIndex : public TreeNode {
    std::string tab_name;
    std::vector<std::string> col_names;

    DropIndex(std::string tab_name_, std::vector<std::string> col_names_) :
            tab_name(std::move(tab_name_)), col_names(std::move(col_names_)) {}
};

// 创建静态检查点语句（CREATE STATIC_CHECKPOINT）
struct CreateStaticCheckpoint : public TreeNode {
};

// 表达式基类（值或列的抽象）
struct Expr : public TreeNode {
};

// 字面量值基类
struct Value : public Expr {
};

// 整型字面量
struct IntLit : public Value {
    int val;

    IntLit(int val_) : val(val_) {}
};

// 浮点字面量
struct FloatLit : public Value {
    float val;

    FloatLit(float val_) : val(val_) {}
};

// 字符串字面量
struct StringLit : public Value {
    std::string val;

    StringLit(std::string val_) : val(std::move(val_)) {}
};

// 布尔字面量（TRUE/FALSE）
struct BoolLit : public Value {
    bool val;

    BoolLit(bool val_) : val(val_) {}
};

// 列引用：表名（可为空）+ 列名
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

// 二元比较表达式：左列 运算符 右值/右列（WHERE 条件基本单元）
struct BinaryExpr : public TreeNode {
    std::shared_ptr<Col> lhs;
    SvCompOp op;
    std::shared_ptr<Expr> rhs;

    BinaryExpr(std::shared_ptr<Col> lhs_, SvCompOp op_, std::shared_ptr<Expr> rhs_) :
            lhs(std::move(lhs_)), op(op_), rhs(std::move(rhs_)) {}
};

// 投影/聚合表达式：列 + 聚合类型 + 别名 + DISTINCT 标记（select_list 元素）
struct BoundExpr : public TreeNode {
    std::shared_ptr<Col> col;
    AggType type;
    std::string alias;  // 别名
    bool is_distinct;   // 是否为 DISTINCT 聚合（如 COUNT(DISTINCT col)）

    BoundExpr(std::shared_ptr<Col> col_, AggType type_, std::string alias_ = "", bool is_distinct_ = false)
        : col(std::move(col_)), type(type_), alias(std::move(alias_)), is_distinct(is_distinct_) {}
};

// HAVING 表达式：聚合左值 运算符 右值/右列
struct HavingExpr : public TreeNode {
    std::shared_ptr<BoundExpr> lhs;
    SvCompOp op;
    std::shared_ptr<Expr> rhs;

    HavingExpr(std::shared_ptr<BoundExpr> lhs_, SvCompOp op_, std::shared_ptr<Expr> rhs_)
        : lhs(std::move(lhs_)), op(op_), rhs(std::move(rhs_)) {}
};

// 排序项：排序列 + 方向（ORDER BY 列表元素）
struct OrderBy : public TreeNode
{
    std::shared_ptr<Col> cols;
    OrderByDir orderby_dir;
    OrderBy( std::shared_ptr<Col> cols_, OrderByDir orderby_dir_) :
       cols(std::move(cols_)), orderby_dir(std::move(orderby_dir_)) {}
};

// 插入语句（INSERT INTO tb VALUES (...)）：表名 + 值列表
struct InsertStmt : public TreeNode {
    std::string tab_name;
    std::vector<std::shared_ptr<Value>> vals;

    InsertStmt(std::string tab_name_, std::vector<std::shared_ptr<Value>> vals_) :
            tab_name(std::move(tab_name_)), vals(std::move(vals_)) {}
};

// 删除语句（DELETE FROM tb WHERE ...）：表名 + 条件列表（AND 连接）
struct DeleteStmt : public TreeNode {
    std::string tab_name;
    std::vector<std::shared_ptr<BinaryExpr>> conds;

    DeleteStmt(std::string tab_name_, std::vector<std::shared_ptr<BinaryExpr>> conds_) :
            tab_name(std::move(tab_name_)), conds(std::move(conds_)) {}
};

// 更新语句（UPDATE tb SET ... WHERE ...）：表名 + 赋值子句列表 + 条件列表
struct UpdateStmt : public TreeNode {
    std::string tab_name;
    std::vector<std::shared_ptr<SetClause>> set_clauses;
    std::vector<std::shared_ptr<BinaryExpr>> conds;

    UpdateStmt(std::string tab_name_,
               std::vector<std::shared_ptr<SetClause>> set_clauses_,
               std::vector<std::shared_ptr<BinaryExpr>> conds_) :
            tab_name(std::move(tab_name_)), set_clauses(std::move(set_clauses_)), conds(std::move(conds_)) {}
};

// JOIN 子句（... JOIN ... ON ...）：左右表名 + 连接条件 + 连接类型（支持别名）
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

// SELECT 查询语句：投影列 + 表列表 + WHERE 条件 + GROUP BY/HAVING/ORDER BY/LIMIT
// 支持多表（逗号分隔或 JOIN 子句）、表别名映射（tab_aliases: alias -> 真实表名）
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

// EXPLAIN / EXPLAIN ANALYZE 语句：包装一个 SELECT 语句（analyze=true 表示执行并统计）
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

// SET enable_xxx = on/off 语句：设置优化器旋钮（嵌套循环 / 排序归并）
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

// 语义值联合（YYSTYPE）：yacc 归约时各非终结符的返回值容器。
// 含基本类型（int/float/string/bool）、AST 节点指针（shared_ptr）、
// 各产生式类型（expr/val/col/bound/cond/join_expr 等）与列表类型。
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
