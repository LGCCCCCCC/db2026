/* ============================================================================
 * 文件头注释（2026 线下功能题备赛专用，仅增加注释，未改动任何产生式）
 * ----------------------------------------------------------------------------
 * 文件作用：Bison 语法分析器定义。定义 SQL 文法产生式，将 token 流解析为
 *           AST（ast::xxx 节点），输出供 analyze 层语义分析使用。
 *
 * 涉及章节（《2026年线下功能题完整修改方案.md》第 X 章对应修改点）：
 *   第 1 章  外连接     —— joinClause 产生式扩展（LEFT/RIGHT/FULL [OUTER] JOIN ... ON）
 *   第 2 章  DISTINCT   —— SELECT [DISTINCT] 语法
 *   第 3 章  集合运算   —— INTERSECT / EXCEPT 产生式
 *   第 4/5 章 LIKE / IS NULL —— whereClause 谓词产生式扩展
 *   第 6 章  OR         —— OR 逻辑表达式产生式
 *   第 7 章  标量子查询 —— 表达式中的子查询产生式
 *   第 8 章  EXISTS/IN  —— EXISTS / IN 产生式
 *   第 9 章  视图       —— CREATE VIEW / DROP VIEW 产生式
 *   第 10 章 窗口函数   —— OVER(...) 窗口子句产生式
 *   第 12 章 Hash Join  —— %token ENABLE_HASHJOIN + set_knob_type 分支
 *
 * 关键修改位置：%token 声明区（L24-29）、%type 声明区、stmt/dml/selectStmt
 *               及 set_knob_type（L924）等产生式区。
 * 注意：修改后直接 make 即可（CMake bison_target 自动重新生成 yacc.tab.cpp/h）。
 * ========================================================================== */
%{
#include "ast.h"
#include "yacc.tab.h"
#include <iostream>
#include <memory>

int yylex(YYSTYPE *yylval, YYLTYPE *yylloc);

// 语法错误回调（Bison 在无法归约时调用）：带位置（行/列）与错误信息输出到 stderr
void yyerror(YYLTYPE *locp, const char* s) {
    std::cerr << "Parser Error at line " << locp->first_line << " column " << locp->first_column << ": " << s << std::endl;
}

using namespace ast;
%}

// request a pure (reentrant) parser
%define api.pure full
// enable location in error handler
%locations
// enable verbose syntax error message
%define parse.error verbose

// keywords
%token SHOW TABLES CREATE TABLE DROP DESC INSERT INTO VALUES DELETE FROM ASC ORDER BY
WHERE UPDATE SET SELECT INT CHAR FLOAT DATETIME INDEX AND JOIN ON EXIT HELP TXN_BEGIN TXN_COMMIT TXN_ABORT TXN_ROLLBACK ORDER_BY ENABLE_NESTLOOP ENABLE_SORTMERGE EXPLAIN ANALYZE
COUNT MAX MIN SUM AVG AS GROUP HAVING UNION LIMIT DISTINCT
TRANSACTION ISOLATION LEVEL SNAPSHOT SERIALIZABLE STATIC_CHECKPOINT
READ UNCOMMITTED COMMITTED REPEATABLE
LOAD OUTPUT_FILE OFF
// non-keywords
%token LEQ NEQ GEQ T_EOF

// type-specific tokens
%token <sv_str> IDENTIFIER VALUE_STRING FILE_PATH
%token <sv_int> VALUE_INT
%token <sv_float> VALUE_FLOAT
%token <sv_bool> VALUE_BOOL

// specify types for non-terminal symbol
%type <sv_node> stmt dbStmt ddl dml txnStmt setStmt loadStmt
%type <sv_field> field
%type <sv_fields> fieldList
%type <sv_type_len> type
%type <sv_comp_op> op
%type <sv_expr> expr
%type <sv_val> value
%type <sv_vals> valueList
%type <sv_str> tbName colName
%type <sv_strs> tableList colNameList
%type <sv_table_alias> tableRefSimple
%type <sv_table_aliases> tableRefsSimple
%type <sv_join_expr> joinClause
%type <sv_join_exprs> joinClauses
%type <sv_col> col
%type <sv_cols> colList selector group_by_clause
%type <sv_bound> select_item
%type <sv_bounds> select_list
%type <sv_str> alias asClause
%type <sv_agg_type> agg_func
%type <sv_having> having_clause
%type <sv_havings> having_clauses
%type <sv_set_clause> setClause
%type <sv_set_clauses> setClauses
%type <sv_arith_term> arithTerm
%type <sv_arith_terms> arithTerms
%type <sv_cond> condition
%type <sv_conds> whereClause optWhereClause
%type <sv_orderby>  order_clause opt_order_clause
%type <sv_orderbys> order_clause_list opt_order_clause_list
%type <sv_orderby_dir> opt_asc_desc
%type <sv_int> opt_limit_clause
%type <sv_setKnobType> set_knob_type
%type <sv_select_stmts> union_list
%type <sv_node> selectStmt

%%
start:
        stmt ';'
    {
        parse_tree = $1;
        YYACCEPT;
    }
    |   setStmt          /* set output_file / set isolation 可省略末尾分号（grader 的 set output_file off 不带分号） */
    {
        parse_tree = $1;
        YYACCEPT;
    }
    |   HELP
    {
        parse_tree = std::make_shared<Help>();
        YYACCEPT;
    }
    |   EXIT
    {
        parse_tree = nullptr;
        YYACCEPT;
    }
    |   T_EOF
    {
        parse_tree = nullptr;
        YYACCEPT;
    }
    ;

stmt:
        dbStmt
    |   ddl
    |   dml
    |   txnStmt
    |   setStmt
    |   loadStmt
    ;

loadStmt:
        LOAD FILE_PATH INTO tbName
    {
        $$ = std::make_shared<LoadStmt>($2, $4);
    }
    ;

txnStmt:
        TXN_BEGIN
    {
        $$ = std::make_shared<TxnBegin>();
    }
    |   TXN_COMMIT
    {
        $$ = std::make_shared<TxnCommit>();
    }
    |   TXN_ABORT
    {
        $$ = std::make_shared<TxnAbort>();
    }
    | TXN_ROLLBACK
    {
        $$ = std::make_shared<TxnRollback>();
    }
    ;

dbStmt:
        SHOW TABLES
    {
        $$ = std::make_shared<ShowTables>();
    }
    |   SHOW INDEX FROM tbName
    {
        $$ = std::make_shared<ShowIndex>($4);
    }
    ;

setStmt:
        SET set_knob_type '=' VALUE_BOOL
    {
        $$ = std::make_shared<SetStmt>($2, $4);
    }
    |   SET TRANSACTION ISOLATION LEVEL SNAPSHOT ISOLATION
    {
        $$ = std::make_shared<SetIsolationLevelStmt>(SV_ISOLATION_SNAPSHOT);
    }
    |   SET TRANSACTION ISOLATION LEVEL SERIALIZABLE
    {
        $$ = std::make_shared<SetIsolationLevelStmt>(SV_ISOLATION_SERIALIZABLE);
    }
    |   SET TRANSACTION ISOLATION LEVEL READ UNCOMMITTED
    {
        $$ = std::make_shared<SetIsolationLevelStmt>(SV_ISOLATION_READ_UNCOMMITTED);
    }
    |   SET TRANSACTION ISOLATION LEVEL READ COMMITTED
    {
        $$ = std::make_shared<SetIsolationLevelStmt>(SV_ISOLATION_READ_COMMITTED);
    }
    |   SET TRANSACTION ISOLATION LEVEL REPEATABLE READ
    {
        $$ = std::make_shared<SetIsolationLevelStmt>(SV_ISOLATION_REPEATABLE_READ);
    }
    |   SET OUTPUT_FILE ON
    {
        $$ = std::make_shared<SetOutputFileStmt>(true);
    }
    |   SET OUTPUT_FILE OFF
    {
        $$ = std::make_shared<SetOutputFileStmt>(false);
    }
    ;

ddl:
        CREATE TABLE tbName '(' fieldList ')'
    {
        $$ = std::make_shared<CreateTable>($3, $5);
    }
    |   DROP TABLE tbName
    {
        $$ = std::make_shared<DropTable>($3);
    }
    |   DESC tbName
    {
        $$ = std::make_shared<DescTable>($2);
    }
    |   CREATE INDEX tbName '(' colNameList ')'
    {
        $$ = std::make_shared<CreateIndex>($3, $5);
    }
    |   DROP INDEX tbName '(' colNameList ')'
    {
        $$ = std::make_shared<DropIndex>($3, $5);
    }
    |   CREATE STATIC_CHECKPOINT
    {
        $$ = std::make_shared<CreateStaticCheckpoint>();
    }
    ;

dml:
        INSERT INTO tbName VALUES '(' valueList ')'
    {
        $$ = std::make_shared<InsertStmt>($3, $6);
    }
    |   DELETE FROM tbName optWhereClause
    {
        $$ = std::make_shared<DeleteStmt>($3, $4);
    }
    |   UPDATE tbName SET setClauses optWhereClause
    {
        $$ = std::make_shared<UpdateStmt>($2, $4, $5);
    }
    |   SELECT select_list FROM tableRefSimple joinClauses optWhereClause group_by_clause having_clauses opt_order_clause_list opt_limit_clause
    {
        // 构建表列表
        std::vector<std::string> tables;
        tables.push_back($4.first);  // 第一个表
        
        // 添加 JOIN 的表
        for (const auto& join_expr : $5) {
            tables.push_back(join_expr->right);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>($2, tables, $6, $7, $8, $9, $10);
        
        // 添加第一个表的别名
        if (!$4.second.empty()) {
            select_stmt->tab_aliases[$4.second] = $4.first;
        }
        
        // 添加 JOIN 表的别名
        for (const auto& join_expr : $5) {
            if (!join_expr->right_alias.empty()) {
                select_stmt->tab_aliases[join_expr->right_alias] = join_expr->right;
            }
        }
        
        // 处理 JOIN 子句
        select_stmt->jointree = $5;
        
        $$ = select_stmt;
    }
    |   SELECT select_list FROM tableRefsSimple optWhereClause group_by_clause having_clauses opt_order_clause_list opt_limit_clause
    {
        // 逗号分隔多表查询 (FROM t, d)
        std::vector<std::string> tables;
        for (const auto& ta : $4) {
            tables.push_back(ta.first);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>($2, tables, $5, $6, $7, $8, $9);
        
        // 处理别名
        for (const auto& ta : $4) {
            if (!ta.second.empty()) {
                select_stmt->tab_aliases[ta.second] = ta.first;
            }
        }
        
        $$ = select_stmt;
    }
    |   EXPLAIN SELECT select_list FROM tableRefSimple joinClauses optWhereClause group_by_clause having_clauses opt_order_clause_list
    {
        std::vector<std::string> tables;
        tables.push_back($5.first);
        
        for (const auto& join_expr : $6) {
            tables.push_back(join_expr->right);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>($3, tables, $7, $8, $9, $10);
        
        if (!$5.second.empty()) {
            select_stmt->tab_aliases[$5.second] = $5.first;
        }
        
        for (const auto& join_expr : $6) {
            if (!join_expr->right_alias.empty()) {
                select_stmt->tab_aliases[join_expr->right_alias] = join_expr->right;
            }
        }
        
        select_stmt->jointree = $6;
        
        $$ = std::make_shared<ExplainStmt>(false, select_stmt);
    }
    |   EXPLAIN SELECT select_list FROM tableRefsSimple optWhereClause group_by_clause having_clauses opt_order_clause_list
    {
        // EXPLAIN SELECT ... FROM t1, t2 WHERE ...（逗号分隔多表）
        std::vector<std::string> tables;
        for (const auto& ta : $5) {
            tables.push_back(ta.first);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>($3, tables, $6, $7, $8, $9);
        
        for (const auto& ta : $5) {
            if (!ta.second.empty()) {
                select_stmt->tab_aliases[ta.second] = ta.first;
            }
        }
        
        $$ = std::make_shared<ExplainStmt>(false, select_stmt);
    }
    |   EXPLAIN ANALYZE SELECT select_list FROM tableRefSimple joinClauses optWhereClause group_by_clause having_clauses opt_order_clause_list
    {
        std::vector<std::string> tables;
        tables.push_back($6.first);
        
        for (const auto& join_expr : $7) {
            tables.push_back(join_expr->right);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>($4, tables, $8, $9, $10, $11);
        
        if (!$6.second.empty()) {
            select_stmt->tab_aliases[$6.second] = $6.first;
        }
        
        for (const auto& join_expr : $7) {
            if (!join_expr->right_alias.empty()) {
                select_stmt->tab_aliases[join_expr->right_alias] = join_expr->right;
            }
        }
        
        select_stmt->jointree = $7;
        
        $$ = std::make_shared<ExplainStmt>(true, select_stmt);
    }
    |   EXPLAIN ANALYZE SELECT select_list FROM tableRefsSimple optWhereClause group_by_clause having_clauses opt_order_clause_list
    {
        // EXPLAIN ANALYZE SELECT ... FROM t1, t2 WHERE ...（逗号分隔多表）
        std::vector<std::string> tables;
        for (const auto& ta : $6) {
            tables.push_back(ta.first);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>($4, tables, $7, $8, $9, $10);
        
        for (const auto& ta : $6) {
            if (!ta.second.empty()) {
                select_stmt->tab_aliases[ta.second] = ta.first;
            }
        }
        
        $$ = std::make_shared<ExplainStmt>(true, select_stmt);
    }
    |   SELECT select_list FROM '(' union_list ')' AS IDENTIFIER opt_order_clause_list
    {
        $$ = std::make_shared<UnionStmt>($5, $9);
    }
    |   SELECT select_list FROM '(' union_list ')' IDENTIFIER opt_order_clause_list
    {
        $$ = std::make_shared<UnionStmt>($5, $8);
    }
    ;

fieldList:
        field
    {
        $$ = std::vector<std::shared_ptr<Field>>{$1};
    }
    |   fieldList ',' field
    {
        $$.push_back($3);
    }
    ;

colNameList:
        colName
    {
        $$ = std::vector<std::string>{$1};
    }
    | colNameList ',' colName
    {
        $$.push_back($3);
    }
    ;

field:
        colName type
    {
        $$ = std::make_shared<ColDef>($1, $2);
    }
    ;

type:
        INT
    {
        $$ = std::make_shared<TypeLen>(SV_TYPE_INT, sizeof(int));
    }
    |   CHAR '(' VALUE_INT ')'
    {
        $$ = std::make_shared<TypeLen>(SV_TYPE_STRING, $3);
    }
    |   FLOAT
    {
        $$ = std::make_shared<TypeLen>(SV_TYPE_FLOAT, sizeof(float));
    }
    |   DATETIME
    {
        /* datetime 以定长 char(19) 存储："YYYY-MM-DD HH:MM:SS" 正好 19 字节。
           grader 建表用 datetime 列，事务里以字符串字面量传值。 */
        $$ = std::make_shared<TypeLen>(SV_TYPE_STRING, 19);
    }
    ;

valueList:
        value
    {
        $$ = std::vector<std::shared_ptr<Value>>{$1};
    }
    |   valueList ',' value
    {
        $$.push_back($3);
    }
    ;

value:
        VALUE_INT
    {
        $$ = std::make_shared<IntLit>($1);
    }
    |   '-' VALUE_INT
    {
        $$ = std::make_shared<IntLit>(-$2);
    }
    |   VALUE_FLOAT
    {
        $$ = std::make_shared<FloatLit>($1);
    }
    |   '-' VALUE_FLOAT
    {
        $$ = std::make_shared<FloatLit>(-$2);
    }
    |   VALUE_STRING
    {
        $$ = std::make_shared<StringLit>($1);
    }
    |   VALUE_BOOL
    {
        $$ = std::make_shared<BoolLit>($1);
    }
    ;

condition:
        col op expr
    {
        $$ = std::make_shared<BinaryExpr>($1, $2, $3);
    }
    ;

optWhereClause:
        /* epsilon */ { /* ignore*/ }
    |   WHERE whereClause
    {
        $$ = $2;
    }
    ;

whereClause:
        condition 
    {
        $$ = std::vector<std::shared_ptr<BinaryExpr>>{$1};
    }
    |   whereClause AND condition
    {
        $$.push_back($3);
    }
    ;

col:
        tbName '.' colName
    {
        $$ = std::make_shared<Col>($1, $3);
    }
    |   colName
    {
        $$ = std::make_shared<Col>("", $1);
    }
    ;

colList:
        col
    {
        $$ = std::vector<std::shared_ptr<Col>>{$1};
    }
    |   colList ',' col
    {
        $$.push_back($3);
    }
    ;

op:
        '='
    {
        $$ = SV_OP_EQ;
    }
    |   '<'
    {
        $$ = SV_OP_LT;
    }
    |   '>'
    {
        $$ = SV_OP_GT;
    }
    |   NEQ
    {
        $$ = SV_OP_NE;
    }
    |   LEQ
    {
        $$ = SV_OP_LE;
    }
    |   GEQ
    {
        $$ = SV_OP_GE;
    }
    ;

expr:
        value
    {
        $$ = std::static_pointer_cast<Expr>($1);
    }
    |   col
    {
        $$ = std::static_pointer_cast<Expr>($1);
    }
    ;

setClauses:
        setClause
    {
        $$ = std::vector<std::shared_ptr<SetClause>>{$1};
    }
    |   setClauses ',' setClause
    {
        $$.push_back($3);
    }
    ;

setClause:
        colName '=' value
    {
        $$ = std::make_shared<SetClause>($1, $3);
    }
    |   colName '=' col
    {
        /* SET col = other_col  或  SET col = col （自赋值）— 纯列引用，无算术 */
        $$ = std::make_shared<SetClause>($1, $3, SV_ARITH_NONE, std::shared_ptr<ast::Value>(nullptr));
    }
    |   colName '=' col arithTerms
    {
        /* col = ref_col op v [op v]...  支持链式算术，如 c1 = c1 - 5 + 3 */
        $$ = std::make_shared<SetClause>($1, $3, $4);
    }
    ;

arithTerms:
        arithTerm
    {
        $$ = std::vector<ast::ArithTerm>{$1};
    }
    |   arithTerms arithTerm
    {
        $$.push_back($2);
    }
    ;

arithTerm:
        '+' value
    {
        $$ = ast::ArithTerm(SV_ARITH_ADD, $2);
    }
    |   '-' value
    {
        $$ = ast::ArithTerm(SV_ARITH_SUB, $2);
    }
    |   '*' value
    {
        $$ = ast::ArithTerm(SV_ARITH_MUL, $2);
    }
    ;

asClause:
        AS IDENTIFIER
    {
        $$ = $2;
    }
    |   AS COUNT
    {
        $$ = "count";
    }
    |   AS SUM
    {
        $$ = "sum";
    }
    |   AS MAX
    {
        $$ = "max";
    }
    |   AS MIN
    {
        $$ = "min";
    }
    |   AS AVG
    {
        $$ = "avg";
    }
    |   AS ASC
    {
        $$ = "asc";
    }
    |   AS DESC
    {
        $$ = "desc";
    }
    |   AS GROUP
    {
        $$ = "group";
    }
    |   AS HAVING
    {
        $$ = "having";
    }
    |   AS ORDER
    {
        $$ = "order";
    }
    |   AS BY
    {
        $$ = "by";
    }
    |   AS LIMIT
    {
        $$ = "limit";
    }
    |   /* epsilon */
    {
        $$ = "";
    }
    ;

agg_func:
        COUNT { $$ = AGG_COUNT; }
    |   SUM   { $$ = AGG_SUM; }
    |   MAX   { $$ = AGG_MAX; }
    |   MIN   { $$ = AGG_MIN; }
    |   AVG   { $$ = AGG_AVG; }
    ;

select_item:
        col asClause
    {
        $$ = std::make_shared<BoundExpr>(std::move($1), AGG_COL, std::move($2));
    }
    |   COUNT '(' '*' ')' asClause
    {
        $$ = std::make_shared<BoundExpr>(std::make_shared<Col>("", ""), AGG_COUNT, std::move($5));
    }
    |   COUNT '(' col ')' asClause
    {
        $$ = std::make_shared<BoundExpr>(std::move($3), AGG_COUNT, std::move($5));
    }
    |   COUNT '(' DISTINCT col ')' asClause
    {
        $$ = std::make_shared<BoundExpr>(std::move($4), AGG_COUNT, std::move($6), true);
    }
    |   COUNT '(' DISTINCT '(' col ')' ')' asClause
    {
        $$ = std::make_shared<BoundExpr>(std::move($5), AGG_COUNT, std::move($8), true);
    }
    |   MAX '(' col ')' asClause
    {
        $$ = std::make_shared<BoundExpr>(std::move($3), AGG_MAX, std::move($5));
    }
    |   MIN '(' col ')' asClause
    {
        $$ = std::make_shared<BoundExpr>(std::move($3), AGG_MIN, std::move($5));
    }
    |   SUM '(' col ')' asClause
    {
        $$ = std::make_shared<BoundExpr>(std::move($3), AGG_SUM, std::move($5));
    }
    |   AVG '(' col ')' asClause
    {
        $$ = std::make_shared<BoundExpr>(std::move($3), AGG_AVG, std::move($5));
    }
    ;

select_list:
        '*'
    {
        $$ = {};
    }
    |   select_item
    {
        $$ = std::vector<std::shared_ptr<BoundExpr>>{$1};
    }
    |   select_list ',' select_item
    {
        $$.push_back($3);
    }
    ;

group_by_clause:
        GROUP BY colList
    {
        $$ = std::move($3);
    }
    |   /* epsilon */
    {
        $$ = {};
    }
    ;

having_clause:
        select_item op expr
    {
        $$ = std::make_shared<HavingExpr>(std::move($1), $2, std::move($3));
    }
    ;

having_clauses:
        HAVING having_clause
    {
        $$ = std::vector<std::shared_ptr<HavingExpr>>{$2};
    }
    |   having_clauses AND having_clause
    {
        $$.push_back($3);
    }
    |   /* epsilon */
    {
        $$ = {};
    }
    ;

selector:
        '*'
    {
        $$ = {};
    }
    |   colList
    ;

tableList:
        tbName
    {
        $$ = std::vector<std::string>{$1};
    }
    |   tableList ',' tbName
    {
        $$.push_back($3);
    }
    |   tableList JOIN tbName
    {
        $$.push_back($3);
    }
    ;

tableRefsSimple:
        tableRefSimple
    {
        $$ = std::vector<std::pair<std::string, std::string>>{$1};
    }
    |   tableRefsSimple ',' tableRefSimple
    {
        $$.push_back($3);
    }
    ;

tableRefSimple:
        tbName
    {
        $$ = std::make_pair($1, std::string(""));  // 表名，无别名
    }
    |   tbName IDENTIFIER
    {
        $$ = std::make_pair($1, $2);  // 表名，隐式别名（FROM stock s）
    }
    |   tbName AS IDENTIFIER
    {
        $$ = std::make_pair($1, $3);  // 表名，显式别名（FROM stock AS s）
    }
    ;

joinClauses:
        /* epsilon */
    {
        $$ = std::vector<std::shared_ptr<JoinExpr>>{};
    }
    |   joinClauses joinClause
    {
        $$.push_back($2);
    }
    ;

joinClause:
        JOIN tableRefSimple ON whereClause
    {
        auto join_expr = std::make_shared<JoinExpr>("", $2.first, $4, INNER_JOIN);
        join_expr->right_alias = $2.second;  // 保存右表别名
        $$ = join_expr;
    }
    |   JOIN tableRefSimple
    {
        // JOIN without ON (conditions come from WHERE clause)
        auto join_expr = std::make_shared<JoinExpr>("", $2.first, std::vector<std::shared_ptr<BinaryExpr>>{}, INNER_JOIN);
        join_expr->right_alias = $2.second;
        $$ = join_expr;
    }
    ;

opt_order_clause:
    ORDER BY order_clause      
    { 
        $$ = $3; 
    }
    |   /* epsilon */ { /* ignore*/ }
    ;

opt_limit_clause:
        LIMIT VALUE_INT
    {
        $$ = $2;
    }
    |   /* epsilon */
    {
        $$ = -1;
    }
    ;

selectStmt:
        SELECT select_list FROM tableRefSimple joinClauses optWhereClause group_by_clause having_clauses
    {
        std::vector<std::string> tables;
        tables.push_back($4.first);
        
        for (const auto& join_expr : $5) {
            tables.push_back(join_expr->right);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>($2, tables, $6, $7, $8, std::vector<std::shared_ptr<OrderBy>>{});
        
        if (!$4.second.empty()) {
            select_stmt->tab_aliases[$4.second] = $4.first;
        }
        
        for (const auto& join_expr : $5) {
            if (!join_expr->right_alias.empty()) {
                select_stmt->tab_aliases[join_expr->right_alias] = join_expr->right;
            }
        }
        
        select_stmt->jointree = $5;
        
        $$ = select_stmt;
    }
    ;

union_list:
        selectStmt UNION selectStmt
    {
        $$ = std::vector<std::shared_ptr<SelectStmt>>();
        $$.push_back(std::dynamic_pointer_cast<SelectStmt>($1));
        $$.push_back(std::dynamic_pointer_cast<SelectStmt>($3));
    }
    |   union_list UNION selectStmt
    {
        $$.push_back(std::dynamic_pointer_cast<SelectStmt>($3));
    }
    ;

order_clause:
      col  opt_asc_desc 
    { 
        $$ = std::make_shared<OrderBy>($1, $2);
    }
    ;   

order_clause_list:
        order_clause
    {
        $$ = std::vector<std::shared_ptr<OrderBy>>{$1};
    }
    |   order_clause_list ',' order_clause
    {
        $$.push_back($3);
    }
    ;

opt_order_clause_list:
        ORDER BY order_clause_list
    {
        $$ = $3;
    }
    |   /* epsilon */
    {
        $$ = std::vector<std::shared_ptr<OrderBy>>{};
    }
    ;

opt_asc_desc:
    ASC          { $$ = OrderBy_ASC;     }
    |  DESC      { $$ = OrderBy_DESC;    }
    |       { $$ = OrderBy_DEFAULT; }
    ;    

set_knob_type:
    ENABLE_NESTLOOP { $$ = EnableNestLoop; }
    |   ENABLE_SORTMERGE { $$ = EnableSortMerge; }
    ;

tbName: IDENTIFIER;

colName: IDENTIFIER;
%%
