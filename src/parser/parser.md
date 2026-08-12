# parser/ 语法分析层

> 2026 备赛注释工程：本目录所有手写文件均已补充函数级注释（仅增加，未改动任何代码）。
> flex/bison 生成文件（lex.yy.*、yacc.tab.*）为自动产物，不在此注释范围。

## 模块职责

将 SQL 文本解析为抽象语法树（AST），供 analyze 层语义分析使用：
- **词法分析（lex.l）**：Flex 定义，识别关键字 / 标识符 / 字面量 / 运算符，输出 token（含 STATE_LOAD / STATE_COMMENT 两个 start condition）
- **语法分析（yacc.y）**：Bison 定义产生式，将 token 流归约为 ast::xxx 节点，结果存入 `ast::parse_tree`
- **AST 定义（ast.h）**：全部语法树节点（语句 / 表达式 / 字面量 / 连接 / 排序等）+ 枚举 + SemValue 语义值
- **树打印（ast_printer.h）**：TreePrinter 按缩进树形输出 AST，供调试 / 检查使用
- **对外接口（parser_defs.h / parser.h）**：yyparse / yy_scan_string / yy_delete_buffer / reset_lexer_state

## 文件清单与作用

| 文件 | 作用 |
|---|---|
| ast.h | AST 节点全集：枚举（JoinType/AggType/SvType/SvCompOp/OrderByDir/SetKnobType/SvIsolationLevel/SvArithOp）+ 语句节点（CreateTable/InsertStmt/SelectStmt/JoinExpr/SetStmt 等）+ 表达式节点（Expr/Value/BinaryExpr/BoundExpr/HavingExpr/OrderBy）+ SemValue |
| ast.cpp | AST 全局解析结果 `ast::parse_tree`（yacc 归约完成后的当前语句根节点，analyze 层读取） |
| ast_printer.h | TreePrinter 类：print 入口 + 8 个打印工具（标量/列表/类型/运算符转字符串） |
| parse_node.h | 旧版精简节点集（Help/ShowTables/TxnBegin 等空结构体），与 ast.h 并存但 parser.h 未引用，仅作历史参照 |
| parser.h | 汇总头：include ast_printer.h / ast.h / parser_defs.h |
| parser_defs.h | Bison/Flex 接口声明：yyparse、yy_scan_string、yy_delete_buffer、reset_lexer_state |
| lex.l | Flex 词法规则：关键字/标识符/字面量/运算符/注释/空白 + STATE_LOAD/STATE_COMMENT 状态机 |
| yacc.y | Bison 文法产生式：start/stmt/ddl/dml/selectStmt/setStmt 等全部 SQL 语句归约规则 |
| test_parser.cpp | 解析器单元测试：内置 SQL 样例逐条解析并打印 AST |
| CMakeLists.txt | 构建配置（flex_target/bison_target 自动生成 lex.yy.cpp/yacc.tab.cpp/h） |

## 核心函数/规则索引

### ast.h（节点注释）
- 枚举：连接类型（INNER/LEFT/RIGHT/FULL）、聚合类型（COUNT/MAX/MIN/SUM/AVG/AGG_COL）、字面量类型、比较运算符、排序方向、优化器旋钮、隔离级别
- 语句节点：CreateTable/DropTable/DescTable/CreateIndex/DropIndex/CreateStaticCheckpoint、InsertStmt/DeleteStmt/UpdateStmt、SelectStmt（含 GROUP BY/HAVING/ORDER BY/LIMIT/DISTINCT）、JoinExpr（含别名）、ExplainStmt、UnionStmt、SetStmt/SetIsolationLevelStmt/SetOutputFileStmt、LoadStmt
- 表达式节点：Expr 基类、Value 基类、IntLit/FloatLit/StringLit/BoolLit、Col、BinaryExpr（WHERE 条件基本单元）、BoundExpr（投影/聚合）、HavingExpr、OrderBy、ArithTerm/SetClause（自引用赋值链）
- `SemValue`：YYSTYPE 语义值，承载各非终结符归约结果（基本类型 + 各类 AST 节点指针/列表）

### lex.l（词法规则）
- `reset_lexer_state()`：复位 start condition 为 INITIAL（解析新语句前调用，防状态遗留）
- 关键字规则：每条关键字一条 `"..." { return XXX; }`（大小写不敏感，%option caseless）
- 字面量规则：`{value_int}` atoi 解析；`{value_float}` strtof 单次舍入；`{value_string}` 去引号 + `''` 还原
- STATE_LOAD 规则：LOAD 语句内识别文件路径（引号/非引号两种形式），取到后回 INITIAL
- STATE_COMMENT 规则：块注释 `/* */` 状态机

### yacc.y（产生式）
- `yyerror(locp, s)`：语法错误回调，带行/列输出到 stderr
- `start`：语句入口（stmt/HELP/EXIT/EOF）
- `dml`：INSERT/DELETE/UPDATE/SELECT（多表 JOIN 与逗号分隔两分支、EXPLAIN/EXPLAIN ANALYZE 变体、UNION 子查询）
- `ddl` / `setStmt` / `loadStmt` / `txnStmt` / `dbStmt`：各自归约构造对应 AST 节点

### ast_printer.h（TreePrinter）
- `print(node)`：打印入口（根节点，缩进从 0 开始）
- `offset2string(offset)`：生成空格缩进前缀
- `print_val / print_val_list`：标量 / 值列表打印
- `type2str / op2str`：类型 / 比较运算符枚举转字符串
- `print_node_list / print_node`：节点列表 / 按动态类型分派打印各节点字段

### parser_defs.h / test_parser.cpp
- `yyparse()`：Bison 语法分析入口，归约结果存 ast::parse_tree
- `yy_scan_string / yy_delete_buffer`：Flex 扫描缓冲区创建 / 释放
- `main`（test_parser.cpp）：逐条解析内置 SQL 样例并打印 AST

## 关键设计说明

- **ast.h 与 parse_node.h 并存**：ast.h 为实际使用的完整 AST（parser.h 引用），parse_node.h 为精简旧版，仅作参照不参与编译。
- **SemValue 非 union**：用结构体 + shared_ptr 承载各类节点，Bison 通过 `%type <sv_xxx>` 声明各非终结符的语义类型。
- **Lexer start condition**：STATE_LOAD 专用于 LOAD 语句文件路径识别（避免吞掉 `tbl.col` 限定引用）；`<<EOF>>` 覆盖所有状态防止死循环。
- **字符串字面量 `''` 转义**：`'([^']|'')*'` 识别，取值时把 `''` 还原为单个 `'`。
- **浮点单次舍入**：`value_float` 用 strtof 直接解析为 binary32，避免 atof 的二次舍入偏差。
- **DATETIME 存储**：按定长 char(19)（"YYYY-MM-DD HH:MM:SS"）存储，建表时 len=19。
- **数据流**：`yy_scan_string → yyparse → ast::parse_tree → Analyze::do_analyze`，parser 只负责语法，不接触表数据。
