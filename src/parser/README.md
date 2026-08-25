# parser 模块 README（词法 / 语法分析）—— 傻瓜式详解版

> 本模块用 **Flex（lex）+ Bison（yacc）** 把 SQL 文本变成**语法树（AST）**：
> - `lex.l`：把 SQL 字符串切成 token（词法分析）；
> - `yacc.y`：按文法把 token 组装成 AST 节点（语法分析）；
> - `ast.h`：AST 节点定义（SQL 在内存里的"长相"）。
> **改 SQL 语法（新增关键字/语句/函数）几乎都要先改这里。**

---

## 一、本模块在系统中的位置

```
SQL 文本（客户端）
  ↓ lex.l（Flex）：词法分析 → token 流
  ↓ yacc.y（Bison）：语法分析 → 语义动作构造 AST
AST（ast::TreeNode，parse_tree 全局变量）
  ↓ analyze 模块：语义分析
Query → optimizer → execution
```

**构建方式**（parser/CMakeLists.txt）：
```cmake
find_package(BISON REQUIRED)   # 需要系统装 bison
find_package(FLEX REQUIRED)    # 需要系统装 flex
bison_target(yacc yacc.y ${CMAKE_CURRENT_SOURCE_DIR}/yacc.tab.cpp DEFINES_FILE yacc.tab.h)
flex_target(lex lex.l ${CMAKE_CURRENT_SOURCE_DIR}/lex.yy.cpp)
add_flex_bison_dependency(lex yacc)
set(SOURCES ${BISON_yacc_OUTPUT_SOURCE} ${FLEX_lex_OUTPUTS} ast.cpp)
add_library(parser STATIC ${SOURCES})
```

---

## 二、文件清单

| 文件 | 作用 |
| --- | --- |
| `lex.l` | **词法规则源文件**（Flex）：关键字/标识符/数字/字符串/注释/操作符的匹配与 token 返回。 |
| `yacc.y` | **语法规则源文件**（Bison）：SQL 文法 + 语义动作（构造 AST）。 |
| `ast.h` | **AST 节点定义**：所有语句/表达式/字面量类 + `SemValue`（语义值）+ 类型枚举。 |
| `ast.cpp` | 全局 `parse_tree` 定义。 |
| `ast_printer.h` | `TreePrinter`：把 AST 打印成树状文本（调试用）。 |
| `parser.h` | 汇总头文件。 |
| `parser_defs.h` | `yyparse / yy_scan_string / yy_delete_buffer` 声明。 |
| `test_parser.cpp` | 解析器独立测试程序（构建 `test_parser`）。 |
| `parse_node.h` | **历史遗留**：早期 AST 片段（与 ast.h 重复），当前构建不使用。 |
| `lex.yy.cpp / lex.yy.hpp / yacc.tab.cpp / yacc.tab.h / yacc.tab.hpp` | **Flex/Bison 自动生成**代码，不要手改。`*.cpp~origin_master` 是备份。 |

---

## 三、词法分析（lex.l）

### 3.1 选项与正则定义

```lex
%option caseless          // ⭐ 关键字大小写不敏感（SELECT / select / Select 都行）
%option noyywrap nounput noinput
%option bison-bridge bison-locations   // 与 bison 联动，传递 yylval/yylloc

alpha    [a-zA-Z]
digit    [0-9]
identifier {alpha}(_|{alpha}|{digit})*          // 标识符：字母开头
value_int {digit}+
value_float {digit}+\.({digit}+)?
value_string '\''[^'\'']*'\''                   // 单引号字符串
file_path ({path_seg}|"."|"..")("/"({path_seg}|"."|".."))+   // LOAD 用文件路径
%x STATE_COMMENT          // 块注释状态
```

### 3.2 规则（按优先级从上到下）

| 规则 | 动作 |
| --- | --- |
| `"/*" ... "*/"` | 块注释（STATE_COMMENT 状态跳过） |
| `"--".*` | 单行注释 |
| `{white_space}` / `{new_line}` | 忽略空白/换行 |
| `"SHOW" "LIMIT" "BEGIN" ... "STATIC_CHECKPOINT" "LOAD" "OUTPUT_FILE" "OFF"` | 返回对应关键字 token |
| `">=" "<=" "<>"` | 返回 GEQ / LEQ / NEQ |
| `{file_path}` | 返回 FILE_PATH（**必须在 identifier 之前**，否则路径被拆成标识符） |
| `{single_op}` | 返回字符本身：`; ( ) , * = > < . + -` |
| `{identifier}` | 返回 IDENTIFIER（yylval->sv_str = 文本） |
| `{value_int}` | 返回 VALUE_INT（atoi） |
| `{value_float}` | 返回 VALUE_FLOAT（atof） |
| `{value_string}` | 返回 VALUE_STRING（去掉首尾单引号） |
| `TRUE / FALSE` | 返回 VALUE_BOOL（true/false） |
| `<<EOF>>` | 返回 T_EOF |
| `.` | 报 "Lexer Error: unexpected character" |

> 📌 **新增关键字步骤**：在 `lex.l` 加一行 `"MYKEY" { return MYKEY; }`，然后在 `yacc.y` 的 `%token` 里声明 `MYKEY`。两条缺一不可。

---

## 四、语法分析（yacc.y）

### 4.1 声明区

```yacc
%define api.pure full        // 可重入解析器
%locations                  // 带行列号（报错用）
%define parse.error verbose // 详细语法错误信息
%token SHOW TABLES CREATE ... LOAD OUTPUT_FILE OFF
%token LEQ NEQ GEQ T_EOF
%token <sv_str> IDENTIFIER VALUE_STRING FILE_PATH
%token <sv_int> VALUE_INT
%token <sv_float> VALUE_FLOAT
%token <sv_bool> VALUE_BOOL
// ... 为每个非终结符声明语义值类型
#define YYSTYPE ast::SemValue   // 所有 token/非终结符的值都用 SemValue
```

### 4.2 文法总览

```
start   : stmt ';' | HELP | EXIT | T_EOF
stmt    : dbStmt | ddl | dml | txnStmt | setStmt | loadStmt
dbStmt  : SHOW TABLES | SHOW INDEX FROM tbName
ddl     : CREATE TABLE tbName '(' fieldList ')' | DROP TABLE tbName | DESC tbName
        | CREATE INDEX tbName '(' colNameList ')' | DROP INDEX tbName '(' colNameList ')'
        | CREATE STATIC_CHECKPOINT
dml     : INSERT INTO tbName VALUES '(' valueList ')'
        | DELETE FROM tbName optWhereClause
        | UPDATE tbName SET setClauses optWhereClause
        | SELECT select_list FROM ... [JOIN ...] [WHERE ...] [GROUP BY ...] [HAVING ...] [ORDER BY ...] [LIMIT n]
        | EXPLAIN [ANALYZE] SELECT ...
        | SELECT select_list FROM '(' union_list ')' [AS] IDENTIFIER order_clause   ← UNION 子查询
txnStmt : TXN_BEGIN | TXN_COMMIT | TXN_ABORT | TXN_ROLLBACK
setStmt : SET enable_nestloop '=' VALUE_BOOL
        | SET TRANSACTION ISOLATION LEVEL (SNAPSHOT | SERIALIZABLE | READ UNCOMMITTED | READ COMMITTED | REPEATABLE READ)
loadStmt: LOAD FILE_PATH INTO tbName
```

### 4.3 关键语义动作示例

**SELECT（含 JOIN、GROUP BY、HAVING、ORDER BY、LIMIT）**——构造 `SelectStmt`：
```yacc
dml : SELECT select_list FROM tableRefSimple joinClauses optWhereClause
                group_by_clause having_clauses opt_order_clause_list opt_limit_clause
{
    std::vector<std::string> tables;
    tables.push_back($4.first);                          // 第一张表
    for (const auto& j : $5) tables.push_back(j->right); // JOIN 的表
    auto select_stmt = std::make_shared<SelectStmt>($2, tables, $6, $7, $8, $9, $10);
    if (!$4.second.empty()) select_stmt->tab_aliases[$4.second] = $4.first;   // 别名
    for (const auto& j : $5) if (!j->right_alias.empty())
        select_stmt->tab_aliases[j->right_alias] = j->right;
    select_stmt->jointree = $5;
    $$ = select_stmt;
}
| SELECT select_list FROM tableRefsSimple ...     // 逗号分隔多表（FROM t1, t2）
| EXPLAIN [ANALYZE] SELECT ...                    // ExplainStmt(analyze, select_stmt)
| SELECT select_list FROM '(' union_list ')' [AS] IDENTIFIER ...   // UnionStmt
```

**类型定义**：
```yacc
type : INT   { $$ = std::make_shared<TypeLen>(SV_TYPE_INT, sizeof(int)); }
     | CHAR '(' VALUE_INT ')' { $$ = std::make_shared<TypeLen>(SV_TYPE_STRING, $3); }  // CHAR(n)
     | FLOAT { $$ = std::make_shared<TypeLen>(SV_TYPE_FLOAT, sizeof(float)); }
```

**SET 子句（支持自引用算术）**：
```yacc
setClause : colName '=' value                       // a = 5
          | colName '=' col '+' value               // a = a + 5
          | colName '=' col '-' value               // a = a - 5
          | colName '=' col '*' value               // a = a * 5
```

**条件与值**：
```yacc
condition : col op expr                    // col op (value | col)
op        : '=' | '<' | '>' | NEQ | LEQ | GEQ
value     : VALUE_INT | '-' VALUE_INT | VALUE_FLOAT | '-' VALUE_FLOAT
          | VALUE_STRING | VALUE_BOOL
```

---

## 五、AST 节点（ast.h）—— SQL 在内存里的"长相"

### 5.1 类型枚举（文件顶部）

```cpp
enum JoinType { INNER_JOIN, LEFT_JOIN, RIGHT_JOIN, FULL_JOIN };   // JOIN 类型
enum AggType { AGG_COUNT, AGG_MAX, AGG_MIN, AGG_SUM, AGG_AVG, AGG_COL };  // 聚合类型（AGG_COL=无聚合）

namespace ast {
enum SvType { SV_TYPE_INT, SV_TYPE_FLOAT, SV_TYPE_STRING, SV_TYPE_BOOL };
enum SvCompOp { SV_OP_EQ, SV_OP_NE, SV_OP_LT, SV_OP_GT, SV_OP_LE, SV_OP_GE };
enum OrderByDir { OrderBy_DEFAULT, OrderBy_ASC, OrderBy_DESC };
enum SetKnobType { EnableNestLoop, EnableSortMerge };
enum SvIsolationLevel { SV_ISOLATION_SNAPSHOT, SV_ISOLATION_SERIALIZABLE, SV_ISOLATION_READ_UNCOMMITTED,
                       SV_ISOLATION_READ_COMMITTED, SV_ISOLATION_REPEATABLE_READ };
enum SvArithOp { SV_ARITH_NONE, SV_ARITH_ADD, SV_ARITH_SUB, SV_ARITH_MUL };
}
```

### 5.2 语句类（都继承 `TreeNode`）

| AST 类 | 字段 | 对应 SQL |
| --- | --- | --- |
| `Help / ShowTables / ShowIndex / TxnBegin / TxnCommit / TxnAbort / TxnRollback / CreateStaticCheckpoint` | 无/简单 | help; show tables; show index from t; begin; commit; abort; rollback; create static_checkpoint |
| `CreateTable` | tab_name, fields | create table t(...) |
| `DropTable / DescTable` | tab_name | drop table t; desc t |
| `CreateIndex / DropIndex` | tab_name, col_names | create/drop index t(cols) |
| `InsertStmt` | tab_name, vals | insert into t values(...) |
| `DeleteStmt` | tab_name, conds | delete from t where ... |
| `UpdateStmt` | tab_name, set_clauses, conds | update t set ... where ... |
| `SelectStmt` | select_list, tabs, conds, jointree, tab_aliases, group_bys, havings, orders, limit | select ... |
| `UnionStmt` | select_stmts, orders | select ... union select ... |
| `ExplainStmt` | analyze(bool), sel_stmt | explain [analyze] select ... |
| `SetStmt` | set_knob_type_, bool_val_ | set enable_nestloop=true |
| `SetIsolationLevelStmt` | isolation_level_ | set transaction isolation level ... |
| `LoadStmt` | file_name, tab_name | load 'x.csv' into t |

### 5.3 表达式类

| AST 类 | 字段 | 说明 |
| --- | --- | --- |
| `IntLit / FloatLit / StringLit / BoolLit` | val | 字面量 |
| `Col` | tab_name, col_name | 列引用（可带表名前缀） |
| `BinaryExpr` | lhs(Col), op(SvCompOp), rhs(Expr) | 条件：col op (value|col) |
| `BoundExpr` | col, type(AggType), alias | SELECT 项（支持聚合函数 + 别名） |
| `HavingExpr` | lhs(BoundExpr), op, rhs(Expr) | HAVING 条件 |
| `OrderBy` | cols(Col), orderby_dir | ORDER BY 项 |
| `SetClause` | col_name, val / ref_col, arith_op, arith_val | SET 子句（直接赋值或自引用算术） |
| `JoinExpr` | left, right, conds, type, left_alias, right_alias | JOIN 子句（含别名） |
| `TypeLen` | type, len | 列类型定义 |
| `ColDef` | col_name, type_len | 建表字段定义 |

### 5.4 SemValue —— yacc 语义值（所有非终结符的"口袋"）

```cpp
struct SemValue {
    int sv_int; float sv_float; std::string sv_str; bool sv_bool;
    OrderByDir sv_orderby_dir; AggType sv_agg_type;
    std::vector<std::string> sv_strs;
    std::pair<std::string,std::string> sv_table_alias;          // (表名, 别名)
    std::vector<std::pair<std::string,std::string>> sv_table_aliases;
    std::shared_ptr<TreeNode> sv_node;
    SvCompOp sv_comp_op;
    std::shared_ptr<TypeLen> sv_type_len;
    std::shared_ptr<Field> sv_field; std::vector<std::shared_ptr<Field>> sv_fields;
    std::shared_ptr<Expr> sv_expr;
    std::shared_ptr<Value> sv_val; std::vector<std::shared_ptr<Value>> sv_vals;
    std::shared_ptr<Col> sv_col; std::vector<std::shared_ptr<Col>> sv_cols;
    std::shared_ptr<BoundExpr> sv_bound; std::vector<std::shared_ptr<BoundExpr>> sv_bounds;
    std::shared_ptr<HavingExpr> sv_having; std::vector<std::shared_ptr<HavingExpr>> sv_havings;
    std::shared_ptr<SetClause> sv_set_clause; std::vector<std::shared_ptr<SetClause>> sv_set_clauses;
    std::shared_ptr<BinaryExpr> sv_cond; std::vector<std::shared_ptr<BinaryExpr>> sv_conds;
    std::shared_ptr<OrderBy> sv_orderby; std::vector<std::shared_ptr<OrderBy>> sv_orderbys;
    SetKnobType sv_setKnobType;
    std::shared_ptr<JoinExpr> sv_join_expr; std::vector<std::shared_ptr<JoinExpr>> sv_join_exprs;
    std::vector<std::shared_ptr<SelectStmt>> sv_select_stmts;
};
extern std::shared_ptr<ast::TreeNode> parse_tree;   // 解析结果根节点
```

---

## 六、ast_printer.h —— 调试打印 AST

```cpp
TreePrinter::print(parse_tree);   // 递归打印整棵 AST（缩进显示节点层级）
```
比赛调试"解析结果对不对"时在 `rmdb.cpp` 解析后临时调用即可。

---

## 七、傻瓜式修改指南

### 7.1 新增一个关键字（例：DISTINCT）

1. `lex.l` 加：`"DISTINCT" { return DISTINCT; }`
2. `yacc.y` 的 `%token` 列表加：`DISTINCT`
3. `yacc.y` 文法：在 `SELECT` 规则里加 `[DISTINCT]`，语义动作里把 `$n` 标记存进 `SelectStmt`（需先在 `ast.h` 的 `SelectStmt` 加字段如 `bool distinct_ = false;`）
4. analyze（语义分析）里读取该字段 → optimizer → execution 处理

### 7.2 新增一种数据类型（例：BIGINT）

1. `lex.l`：加 `"BIGINT" { return BIGINT; }`
2. `yacc.y`：`%token BIGINT`；`type` 规则加 `| BIGINT { $$ = std::make_shared<TypeLen>(SV_TYPE_BIGINT, sizeof(int64_t)); }`
3. `ast.h`：`SvType` 加 `SV_TYPE_BIGINT`
4. `defs.h`：`ColType` 加 `TYPE_BIGINT`
5. `common/common.h` 的 `Value`、`index/ix_index_handle.h` 的 `ix_compare`、`record` 层长度计算同步支持
6. `analyze/analyze.cpp` 的 `interp_sv_type`（在 planner.h）/`convert_sv_value` 同步

### 7.3 新增 SQL 语句（完整链路 6 步）

1. `lex.l`：加关键字 token；
2. `yacc.y`：`%token` + 文法分支 + 语义动作构造新 AST 节点；
3. `ast.h`：定义新节点类；
4. `analyze/analyze.cpp`：`do_analyze` 加分支解析进 Query；
5. `optimizer/optimizer.h` + `planner.cpp`：`plan_query`/`do_planner` 加分支生成 Plan；
6. `execution`：加执行逻辑（或复用 run_cmd_utility）。

### 7.4 修改报错信息

- 词法错误：`lex.l` 末尾 `. { std::cerr << "Lexer Error: unexpected character ..."; }`
- 语法错误：`yacc.y` 顶部的 `yyerror` 函数（输出行列号）。

---

## 八、常见问题排查

| 现象 | 排查路径 |
| --- | --- |
| 语法错误但 SQL 看着没问题 | 检查关键字是否在 lex.l/yacc.y 都注册；检查 `%type` 语义值类型声明 |
| 改完 lex.l/yacc.y 编译没生效 | 确认 CMake 重新跑了 Bison/Flex（重新生成 yacc.tab.cpp / lex.yy.cpp）；必要时删掉生成文件重编 |
| 报 `unexpected character` | 词法规则没匹配该字符（如 `#`、反引号），加进 `single_op` 或忽略 |
| 生成文件被改坏 | 从 `yacc.tab.cpp~origin_master` / `lex.yy.cpp~origin_master` 恢复，或删掉让构建系统重新生成 |
| 加了关键字后 yacc 报 shift/reduce 冲突 | 文法有歧义；给 `%token` 加优先级（`%left`/`%right`/`%nonassoc`）或用括号消除 |
