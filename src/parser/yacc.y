%{
#include "ast.h"
#include "yacc.tab.h"
#include <iostream>
#include <memory>

int yylex(YYSTYPE *yylval, YYLTYPE *yylloc);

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
WHERE UPDATE SET SELECT INT CHAR FLOAT INDEX AND BETWEEN IN LIKE IS NULL_ JOIN ON EXIT HELP TXN_BEGIN TXN_COMMIT TXN_ABORT TXN_ROLLBACK ORDER_BY ENABLE_NESTLOOP ENABLE_SORTMERGE ENABLE_HASHJOIN EXPLAIN ANALYZE EXISTS
COUNT MAX MIN SUM AVG AS GROUP HAVING UNION LIMIT DISTINCT OFFSET ALL
TRANSACTION ISOLATION LEVEL SNAPSHOT SERIALIZABLE STATIC_CHECKPOINT
READ UNCOMMITTED COMMITTED REPEATABLE
LOAD OUTPUT_FILE OFF
LEFT RIGHT FULL OUTER SEMI ANTI OR NOT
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
%type <sv_bool> opt_distinct
%type <sv_str> alias asClause
%type <sv_agg_type> agg_func
%type <sv_having> having_clause
%type <sv_havings> having_clauses
%type <sv_set_clause> setClause
%type <sv_set_clauses> setClauses
%type <sv_cond> condition
%type <sv_conds> whereClause optWhereClause orClause andClause
%type <sv_orderby>  order_clause opt_order_clause
%type <sv_orderbys> order_clause_list opt_order_clause_list
%type <sv_orderby_dir> opt_asc_desc
%type <sv_int_pair> opt_limit_clause
%type <sv_value_lists> valueLists
%type <sv_setKnobType> set_knob_type
%type <sv_union_list_info> union_list
%type <sv_node> selectStmt

%%
start:
        stmt ';'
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
        INSERT INTO tbName VALUES valueLists
    {
        $$ = std::make_shared<InsertStmt>($3, $5);
    }
    |   INSERT INTO tbName '(' colNameList ')' VALUES valueLists
    {
        $$ = std::make_shared<InsertStmt>($3, $5, $8);
    }
    |   DELETE FROM tbName optWhereClause
    {
        $$ = std::make_shared<DeleteStmt>($3, $4);
    }
    |   UPDATE tbName SET setClauses optWhereClause
    {
        $$ = std::make_shared<UpdateStmt>($2, $4, $5);
    }
    |   SELECT opt_distinct select_list FROM tableRefSimple joinClauses optWhereClause group_by_clause having_clauses opt_order_clause_list opt_limit_clause
    {
        // 构建表列表
        std::vector<std::string> tables;
        tables.push_back($5.first);  // 第一个表
        
        // 添加 JOIN 的表
        for (const auto& join_expr : $6) {
            tables.push_back(join_expr->right);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>($3, tables, $7, $8, $9, $10, $11.first, $11.second);
        select_stmt->distinct = $2;
        
        // 添加第一个表的别名
        if (!$5.second.empty()) {
            select_stmt->tab_aliases[$5.second] = $5.first;
        }
        
        // 添加 JOIN 表的别名
        for (const auto& join_expr : $6) {
            if (!join_expr->right_alias.empty()) {
                select_stmt->tab_aliases[join_expr->right_alias] = join_expr->right;
            }
        }
        
        // 处理 JOIN 子句
        select_stmt->jointree = $6;
        
        $$ = select_stmt;
    }
    |   SELECT opt_distinct select_list FROM tableRefsSimple optWhereClause group_by_clause having_clauses opt_order_clause_list opt_limit_clause
    {
        // 逗号分隔多表查询 (FROM t, d)
        std::vector<std::string> tables;
        for (const auto& ta : $5) {
            tables.push_back(ta.first);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>($3, tables, $6, $7, $8, $9, $10.first, $10.second);
        select_stmt->distinct = $2;
        
        // 处理别名
        for (const auto& ta : $5) {
            if (!ta.second.empty()) {
                select_stmt->tab_aliases[ta.second] = ta.first;
            }
        }
        
        $$ = select_stmt;
    }
    |   EXPLAIN SELECT opt_distinct select_list FROM tableRefSimple joinClauses optWhereClause group_by_clause having_clauses opt_order_clause_list
    {
        std::vector<std::string> tables;
        tables.push_back($6.first);
        
        for (const auto& join_expr : $7) {
            tables.push_back(join_expr->right);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>($4, tables, $8, $9, $10, $11);
        select_stmt->distinct = $3;
        
        if (!$6.second.empty()) {
            select_stmt->tab_aliases[$6.second] = $6.first;
        }
        
        for (const auto& join_expr : $7) {
            if (!join_expr->right_alias.empty()) {
                select_stmt->tab_aliases[join_expr->right_alias] = join_expr->right;
            }
        }
        
        select_stmt->jointree = $7;
        
        $$ = std::make_shared<ExplainStmt>(false, select_stmt);
    }
    |   EXPLAIN SELECT opt_distinct select_list FROM tableRefsSimple optWhereClause group_by_clause having_clauses opt_order_clause_list
    {
        // EXPLAIN SELECT ... FROM t1, t2 WHERE ...（逗号分隔多表）
        std::vector<std::string> tables;
        for (const auto& ta : $6) {
            tables.push_back(ta.first);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>($4, tables, $7, $8, $9, $10);
        select_stmt->distinct = $3;
        
        for (const auto& ta : $6) {
            if (!ta.second.empty()) {
                select_stmt->tab_aliases[ta.second] = ta.first;
            }
        }
        
        $$ = std::make_shared<ExplainStmt>(false, select_stmt);
    }
    |   EXPLAIN ANALYZE SELECT opt_distinct select_list FROM tableRefSimple joinClauses optWhereClause group_by_clause having_clauses opt_order_clause_list
    {
        std::vector<std::string> tables;
        tables.push_back($7.first);
        
        for (const auto& join_expr : $8) {
            tables.push_back(join_expr->right);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>($5, tables, $9, $10, $11, $12);
        select_stmt->distinct = $4;
        
        if (!$7.second.empty()) {
            select_stmt->tab_aliases[$7.second] = $7.first;
        }
        
        for (const auto& join_expr : $8) {
            if (!join_expr->right_alias.empty()) {
                select_stmt->tab_aliases[join_expr->right_alias] = join_expr->right;
            }
        }
        
        select_stmt->jointree = $8;
        
        $$ = std::make_shared<ExplainStmt>(true, select_stmt);
    }
    |   EXPLAIN ANALYZE SELECT opt_distinct select_list FROM tableRefsSimple optWhereClause group_by_clause having_clauses opt_order_clause_list
    {
        // EXPLAIN ANALYZE SELECT ... FROM t1, t2 WHERE ...（逗号分隔多表）
        std::vector<std::string> tables;
        for (const auto& ta : $7) {
            tables.push_back(ta.first);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>($5, tables, $8, $9, $10, $11);
        select_stmt->distinct = $4;
        
        for (const auto& ta : $7) {
            if (!ta.second.empty()) {
                select_stmt->tab_aliases[ta.second] = ta.first;
            }
        }
        
        $$ = std::make_shared<ExplainStmt>(true, select_stmt);
    }
    |   SELECT opt_distinct select_list FROM '(' union_list ')' AS IDENTIFIER opt_order_clause_list
    {
        $$ = std::make_shared<UnionStmt>($6.stmts, $10, $6.all);
    }
    |   SELECT opt_distinct select_list FROM '(' union_list ')' IDENTIFIER opt_order_clause_list
    {
        $$ = std::make_shared<UnionStmt>($6.stmts, $9, $6.all);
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

valueLists:
        '(' valueList ')'
    {
        $$ = std::vector<std::vector<std::shared_ptr<Value>>>{$2};
    }
    |   valueLists ',' '(' valueList ')'
    {
        $$.push_back($4);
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
    |   col BETWEEN value AND value
    {
        $$ = std::make_shared<BetweenExpr>($1, $3, $5);
    }
    |   col IN '(' valueList ')'
    {
        $$ = std::make_shared<InExpr>($1, $4);
    }
    |   col NOT IN '(' valueList ')'
    {
        // NOT IN 值列表：等价于 NOT (col=v1 OR col=v2 ...)，由 analyzer 展开
        $$ = std::make_shared<NotExpr>(std::make_shared<InExpr>($1, $5));
    }
    |   col LIKE VALUE_STRING
    {
        $$ = std::make_shared<LikeExpr>($1, $3);
    }
    |   col IS NULL_
    {
        $$ = std::make_shared<IsNullExpr>($1, false);
    }
    |   col IS NOT NULL_
    {
        $$ = std::make_shared<IsNullExpr>($1, true);
    }
    // ===== WHERE 子查询（IN / EXISTS / 标量，不相关子查询）=====
    |   col IN '(' selectStmt ')'
    {
        $$ = std::make_shared<SubQueryExpr>($1, std::dynamic_pointer_cast<ast::SelectStmt>($4), false, true, false);
    }
    |   col NOT IN '(' selectStmt ')'
    {
        $$ = std::make_shared<SubQueryExpr>($1, std::dynamic_pointer_cast<ast::SelectStmt>($5), false, true, true);
    }
    |   EXISTS '(' selectStmt ')'
    {
        $$ = std::make_shared<SubQueryExpr>(nullptr, std::dynamic_pointer_cast<ast::SelectStmt>($3), true, false, false);
    }
    |   col '=' '(' selectStmt ')'
    {
        $$ = std::make_shared<SubQueryExpr>($1, std::dynamic_pointer_cast<ast::SelectStmt>($4), false, false, false);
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
        orClause { $$ = $1; }
    ;

// 优先级：NOT > AND > OR；支持括号
orClause:
        andClause { $$ = $1; }
    |   orClause OR andClause
    {
        // 归一化：整个 OR 表达式用单个 OrExpr 表示，其 children 为各 OR 项（AND 组）
        std::vector<std::shared_ptr<TreeNode>> children;
        if ($1.size() == 1 && std::dynamic_pointer_cast<OrExpr>($1[0])) {
            children = std::dynamic_pointer_cast<OrExpr>($1[0])->children;
        } else {
            children.push_back(std::make_shared<AndExpr>($1));
        }
        children.push_back(std::make_shared<AndExpr>($3));
        $$ = { std::make_shared<OrExpr>(children) };
    }
    ;

andClause:
        condition
    {
        $$ = std::vector<std::shared_ptr<TreeNode>>{$1};
    }
    |   andClause AND condition
    {
        $$.push_back($3);
    }
    |   andClause AND '(' orClause ')'
    {
        for (auto& c : $4) $$.push_back(c);
    }
    |   andClause AND NOT condition
    {
        $$.push_back(std::make_shared<NotExpr>($4));
    }
    |   andClause AND NOT '(' orClause ')'
    {
        // 德摩根：对括号内 orClause 各项取反后并入 AND 链
        for (auto& c : $5) $$.push_back(std::make_shared<NotExpr>(c));
    }
    |   NOT condition
    {
        // NOT 优先级高于 AND，只作用于单个条件
        $$ = std::vector<std::shared_ptr<TreeNode>>{std::make_shared<NotExpr>($2)};
    }
    |   NOT '(' orClause ')'
    {
        // 德摩根：对括号内 orClause 各项取反
        std::vector<std::shared_ptr<TreeNode>> v;
        for (auto& c : $3) v.push_back(std::make_shared<NotExpr>(c));
        $$ = v;
    }
    |   '(' orClause ')'
    {
        $$ = $2;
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
        // 纯列拷贝: colName = col（如 TPC-C: SET s_ytd = s_ytd）
        $$ = std::make_shared<SetClause>($1, $3, SV_ARITH_NONE, nullptr);
    }
    |   colName '=' col '+' value
    {
        $$ = std::make_shared<SetClause>($1, $3, SV_ARITH_ADD, $5);
    }
    |   colName '=' col '-' value
    {
        $$ = std::make_shared<SetClause>($1, $3, SV_ARITH_SUB, $5);
    }
    |   colName '=' col '*' value
    {
        $$ = std::make_shared<SetClause>($1, $3, SV_ARITH_MUL, $5);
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
        auto b = std::make_shared<BoundExpr>(std::move($4), AGG_COUNT_DISTINCT, std::move($6));
        b->distinct = true;
        $$ = b;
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
        $$ = std::make_pair($1, $2);  // 表名，别名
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
        auto join_expr = std::make_shared<JoinExpr>("", $2.first, std::vector<std::shared_ptr<TreeNode>>{}, INNER_JOIN);
        join_expr->right_alias = $2.second;
        $$ = join_expr;
    }
    |   LEFT JOIN tableRefSimple ON whereClause
    {
        auto join_expr = std::make_shared<JoinExpr>("", $3.first, $5, LEFT_JOIN);
        join_expr->right_alias = $3.second;
        $$ = join_expr;
    }
    |   LEFT JOIN tableRefSimple
    {
        auto join_expr = std::make_shared<JoinExpr>("", $3.first, std::vector<std::shared_ptr<TreeNode>>{}, LEFT_JOIN);
        join_expr->right_alias = $3.second;
        $$ = join_expr;
    }
    |   LEFT OUTER JOIN tableRefSimple ON whereClause
    {
        auto join_expr = std::make_shared<JoinExpr>("", $4.first, $6, LEFT_JOIN);
        join_expr->right_alias = $4.second;
        $$ = join_expr;
    }
    |   LEFT OUTER JOIN tableRefSimple
    {
        auto join_expr = std::make_shared<JoinExpr>("", $4.first, std::vector<std::shared_ptr<TreeNode>>{}, LEFT_JOIN);
        join_expr->right_alias = $4.second;
        $$ = join_expr;
    }
    |   RIGHT JOIN tableRefSimple ON whereClause
    {
        auto join_expr = std::make_shared<JoinExpr>("", $3.first, $5, RIGHT_JOIN);
        join_expr->right_alias = $3.second;
        $$ = join_expr;
    }
    |   RIGHT JOIN tableRefSimple
    {
        auto join_expr = std::make_shared<JoinExpr>("", $3.first, std::vector<std::shared_ptr<TreeNode>>{}, RIGHT_JOIN);
        join_expr->right_alias = $3.second;
        $$ = join_expr;
    }
    |   RIGHT OUTER JOIN tableRefSimple ON whereClause
    {
        auto join_expr = std::make_shared<JoinExpr>("", $4.first, $6, RIGHT_JOIN);
        join_expr->right_alias = $4.second;
        $$ = join_expr;
    }
    |   RIGHT OUTER JOIN tableRefSimple
    {
        auto join_expr = std::make_shared<JoinExpr>("", $4.first, std::vector<std::shared_ptr<TreeNode>>{}, RIGHT_JOIN);
        join_expr->right_alias = $4.second;
        $$ = join_expr;
    }
    |   FULL JOIN tableRefSimple ON whereClause
    {
        auto join_expr = std::make_shared<JoinExpr>("", $3.first, $5, FULL_JOIN);
        join_expr->right_alias = $3.second;
        $$ = join_expr;
    }
    |   FULL JOIN tableRefSimple
    {
        auto join_expr = std::make_shared<JoinExpr>("", $3.first, std::vector<std::shared_ptr<TreeNode>>{}, FULL_JOIN);
        join_expr->right_alias = $3.second;
        $$ = join_expr;
    }
    |   FULL OUTER JOIN tableRefSimple ON whereClause
    {
        auto join_expr = std::make_shared<JoinExpr>("", $4.first, $6, FULL_JOIN);
        join_expr->right_alias = $4.second;
        $$ = join_expr;
    }
    |   FULL OUTER JOIN tableRefSimple
    {
        auto join_expr = std::make_shared<JoinExpr>("", $4.first, std::vector<std::shared_ptr<TreeNode>>{}, FULL_JOIN);
        join_expr->right_alias = $4.second;
        $$ = join_expr;
    }
    |   SEMI JOIN tableRefSimple ON whereClause
    {
        auto join_expr = std::make_shared<JoinExpr>("", $3.first, $5, SEMI_JOIN);
        join_expr->right_alias = $3.second;
        $$ = join_expr;
    }
    |   SEMI JOIN tableRefSimple
    {
        auto join_expr = std::make_shared<JoinExpr>("", $3.first, std::vector<std::shared_ptr<TreeNode>>{}, SEMI_JOIN);
        join_expr->right_alias = $3.second;
        $$ = join_expr;
    }
    |   ANTI JOIN tableRefSimple ON whereClause
    {
        auto join_expr = std::make_shared<JoinExpr>("", $3.first, $5, ANTI_JOIN);
        join_expr->right_alias = $3.second;
        $$ = join_expr;
    }
    |   ANTI JOIN tableRefSimple
    {
        auto join_expr = std::make_shared<JoinExpr>("", $3.first, std::vector<std::shared_ptr<TreeNode>>{}, ANTI_JOIN);
        join_expr->right_alias = $3.second;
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
        $$ = std::make_pair($2, 0);
    }
    |   LIMIT VALUE_INT OFFSET VALUE_INT
    {
        $$ = std::make_pair($2, $4);
    }
    |   /* epsilon */
    {
        $$ = std::make_pair(-1, 0);
    }
    ;

selectStmt:
        SELECT opt_distinct select_list FROM tableRefSimple joinClauses optWhereClause group_by_clause having_clauses
    {
        std::vector<std::string> tables;
        tables.push_back($5.first);
        
        for (const auto& join_expr : $6) {
            tables.push_back(join_expr->right);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>($3, tables, $7, $8, $9, std::vector<std::shared_ptr<OrderBy>>{});
        select_stmt->distinct = $2;
        
        if (!$5.second.empty()) {
            select_stmt->tab_aliases[$5.second] = $5.first;
        }
        
        for (const auto& join_expr : $6) {
            if (!join_expr->right_alias.empty()) {
                select_stmt->tab_aliases[join_expr->right_alias] = join_expr->right;
            }
        }
        
        select_stmt->jointree = $6;
        
        $$ = select_stmt;
    }
    ;

opt_distinct:
        /* epsilon */ { $$ = false; }
    |   DISTINCT { $$ = true; }
    ;

union_list:
        selectStmt UNION selectStmt
    {
        $$ = ast::SemValue::UnionListInfo();
        $$.stmts.push_back(std::dynamic_pointer_cast<SelectStmt>($1));
        $$.stmts.push_back(std::dynamic_pointer_cast<SelectStmt>($3));
        $$.all = false;
    }
    |   selectStmt UNION ALL selectStmt
    {
        $$ = ast::SemValue::UnionListInfo();
        $$.stmts.push_back(std::dynamic_pointer_cast<SelectStmt>($1));
        $$.stmts.push_back(std::dynamic_pointer_cast<SelectStmt>($4));
        $$.all = true;
    }
    |   union_list UNION selectStmt
    {
        $$.stmts.push_back(std::dynamic_pointer_cast<SelectStmt>($3));
    }
    |   union_list UNION ALL selectStmt
    {
        $$.stmts.push_back(std::dynamic_pointer_cast<SelectStmt>($4));
        $$.all = true;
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
    |   ENABLE_HASHJOIN { $$ = EnableHashJoin; }
    ;

tbName: IDENTIFIER;

colName: IDENTIFIER;
%%
