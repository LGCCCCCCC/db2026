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
%token SHOW TABLES CREATE TABLE DROP DESC INSERT LOAD INTO VALUES DELETE FROM ASC ORDER BY
WHERE UPDATE SET SELECT INT CHAR FLOAT INDEX AND JOIN ON AS EXPLAIN ANALYZE GROUP HAVING LIMIT
COUNT MAX MIN SUM AVG UNION EXIT HELP TXN_BEGIN TXN_COMMIT TXN_ABORT TXN_ROLLBACK ORDER_BY ENABLE_NESTLOOP ENABLE_SORTMERGE
%token TRANSACTION ISOLATION LEVEL SNAPSHOT SERIALIZABLE STATIC_CHECKPOINT
// non-keywords
%token LEQ NEQ GEQ T_EOF

// type-specific tokens
%token <sv_str> IDENTIFIER VALUE_STRING VALUE_INT VALUE_FLOAT
%token <sv_bool> VALUE_BOOL

// specify types for non-terminal symbol
%type <sv_node> stmt dbStmt ddl dml txnStmt setStmt
%type <sv_field> field
%type <sv_fields> fieldList
%type <sv_type_len> type
%type <sv_comp_op> op
%type <sv_agg_type> aggFunc
%type <sv_expr> expr
%type <sv_val> value
%type <sv_vals> valueList
%type <sv_str> tbName colName fileName
%type <sv_strs> colNameList
%type <sv_table_ref> tableRef
%type <sv_table_list> tableList
%type <sv_col> col
%type <sv_cols> colList optGroupClause
%type <sv_select_expr> selectExpr selectExprNoAlias aggExpr orderExpr
%type <sv_select_exprs> selector selectList
%type <sv_select_stmt> selectStmt unionBranch
%type <sv_select_stmts> unionSelectList
%type <sv_having_expr> havingRhs
%type <sv_having_cond> havingCondition
%type <sv_having_conds> havingClause optHavingClause
%type <sv_orderby_item> order_item
%type <sv_orderby_items> order_list
%type <sv_set_clause> setClause
%type <sv_set_clauses> setClauses
%type <sv_cond> condition
%type <sv_conds> whereClause optWhereClause optJoinOn
%type <sv_orderby>  order_clause opt_order_clause
%type <sv_orderby_dir> opt_asc_desc
%type <sv_setKnobType> set_knob_type
%type <sv_int> optLimitClause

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
        $$ = std::make_shared<SetIsolationStmt>(false);
    }
    |   SET TRANSACTION ISOLATION LEVEL SERIALIZABLE
    {
        $$ = std::make_shared<SetIsolationStmt>(true);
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
    |   CREATE STATIC_CHECKPOINT
    {
        $$ = std::make_shared<StaticCheckpoint>();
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
    ;

dml:
        INSERT INTO tbName VALUES '(' valueList ')'
    {
        $$ = std::make_shared<InsertStmt>($3, $6);
    }
    |   LOAD fileName INTO tbName
    {
        $$ = std::make_shared<LoadStmt>($2, $4);
    }
    |   DELETE FROM tbName optWhereClause
    {
        $$ = std::make_shared<DeleteStmt>($3, $4);
    }
    |   UPDATE tbName SET setClauses optWhereClause
    {
        $$ = std::make_shared<UpdateStmt>($2, $4, $5);
    }
    |   selectStmt
    {
        $$ = $1;
    }
    |   unionSelectList opt_order_clause
    {
        $$ = std::make_shared<UnionStmt>(std::vector<std::shared_ptr<SelectExpr>>{}, $1, "", $2);
    }
    |   SELECT selector FROM '(' unionSelectList ')' AS tbName opt_order_clause
    {
        $$ = std::make_shared<UnionStmt>($2, $5, $8, $9);
    }
    |   SELECT selector FROM '(' unionSelectList ')' tbName opt_order_clause
    {
        $$ = std::make_shared<UnionStmt>($2, $5, $7, $8);
    }
    |   EXPLAIN ANALYZE selectStmt
    {
        $$ = std::make_shared<ExplainAnalyze>($3);
    }
    ;

selectStmt:
        SELECT selector FROM tableList optWhereClause optGroupClause optHavingClause opt_order_clause optLimitClause
    {
        auto conds = $4->conds;
        conds.insert(conds.end(), $5.begin(), $5.end());
        $$ = std::make_shared<SelectStmt>($2, $4->refs, conds, $6, $7, $8, $9 >= 0, $9);
    }
    ;

unionBranch:
        SELECT selector FROM tableList optWhereClause optGroupClause optHavingClause
    {
        auto conds = $4->conds;
        conds.insert(conds.end(), $5.begin(), $5.end());
        $$ = std::make_shared<SelectStmt>($2, $4->refs, conds, $6, $7, nullptr, false, 0);
    }
    ;

unionSelectList:
        unionBranch UNION unionBranch
    {
        $$ = std::vector<std::shared_ptr<SelectStmt>>{$1, $3};
    }
    |   unionSelectList UNION unionBranch
    {
        $1.push_back($3);
        $$ = $1;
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
        $$ = std::make_shared<TypeLen>(SV_TYPE_STRING, std::stoi($3));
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

value:
        VALUE_INT
    {
        $$ = std::make_shared<IntLit>(std::stoi($1), $1);
    }
    |   VALUE_FLOAT
    {
        $$ = std::make_shared<FloatLit>(std::stof($1), $1);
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
    |   aggExpr op expr
    {
        $$ = std::make_shared<BinaryExpr>(std::make_shared<Col>("", "__aggregate_in_where__"), $2, $3);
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
    |   colName '=' col '+' value
    {
        $$ = std::make_shared<SetClause>($1, $3, true, $5);
    }
    |   colName '=' col '-' value
    {
        $$ = std::make_shared<SetClause>($1, $3, false, $5);
    }
    ;

selector:
        '*'
    {
        $$ = {};
    }
    |   selectList
    ;

selectList:
        selectExpr
    {
        $$ = std::vector<std::shared_ptr<SelectExpr>>{$1};
    }
    |   selectList ',' selectExpr
    {
        $$.push_back($3);
    }
    ;

selectExpr:
        selectExprNoAlias
    |   selectExprNoAlias AS colName
    {
        $$ = $1;
        $$->alias = $3;
    }
    |   selectExprNoAlias colName
    {
        $$ = $1;
        $$->alias = $2;
    }
    ;

selectExprNoAlias:
        col
    {
        $$ = std::make_shared<SelectExpr>($1);
    }
    |   aggExpr
    ;

aggExpr:
        aggFunc '(' col ')'
    {
        $$ = std::make_shared<SelectExpr>($1, false, $3);
    }
    |   COUNT '(' col ')'
    {
        $$ = std::make_shared<SelectExpr>(AGG_FUNC_COUNT, false, $3);
    }
    |   COUNT '(' '*' ')'
    {
        $$ = std::make_shared<SelectExpr>(AGG_FUNC_COUNT, true, std::shared_ptr<Col>());
    }
    ;

aggFunc:
        MAX { $$ = AGG_FUNC_MAX; }
    |   MIN { $$ = AGG_FUNC_MIN; }
    |   SUM { $$ = AGG_FUNC_SUM; }
    |   AVG { $$ = AGG_FUNC_AVG; }
    ;

tableRef:
        tbName
    {
        $$ = TableRef($1);
    }
    |   tbName IDENTIFIER
    {
        $$ = TableRef($1, $2);
    }
    |   tbName AS IDENTIFIER
    {
        $$ = TableRef($1, $3);
    }
    ;

tableList:
        tableRef
    {
        $$ = std::make_shared<TableList>();
        $$->refs.push_back($1);
    }
    |   tableList ',' tableRef
    {
        $$ = $1;
        $$->refs.push_back($3);
    }
    |   tableList JOIN tableRef optJoinOn
    {
        $$ = $1;
        $$->refs.push_back($3);
        $$->conds.insert($$->conds.end(), $4.begin(), $4.end());
    }
    ;

optJoinOn:
        /* epsilon */ { /* ignore*/ }
    |   ON whereClause
    {
        $$ = $2;
    }
    ;

optGroupClause:
        /* epsilon */ { $$ = {}; }
    |   GROUP BY colList
    {
        $$ = $3;
    }
    ;

optHavingClause:
        /* epsilon */ { $$ = {}; }
    |   HAVING havingClause
    {
        $$ = $2;
    }
    ;

havingClause:
        havingCondition
    {
        $$ = std::vector<std::shared_ptr<HavingCond>>{$1};
    }
    |   havingClause AND havingCondition
    {
        $$.push_back($3);
    }
    ;

havingCondition:
        selectExprNoAlias op havingRhs
    {
        $$ = std::make_shared<HavingCond>($1, $2, $3);
    }
    ;

havingRhs:
        value
    {
        $$ = std::make_shared<HavingExpr>($1);
    }
    |   selectExprNoAlias
    {
        $$ = std::make_shared<HavingExpr>($1);
    }
    ;

opt_order_clause:
    ORDER BY order_clause
    { 
        $$ = $3; 
    }
    |   /* epsilon */ { /* ignore*/ }
    ;

order_clause:
      order_list
    {
        $$ = std::make_shared<OrderBy>($1);
    }
    ;

order_list:
        order_item
    {
        $$ = std::vector<OrderByItem>{$1};
    }
    |   order_list ',' order_item
    {
        $$.push_back($3);
    }
    ;

order_item:
      orderExpr opt_asc_desc
    {
        $$ = OrderByItem($1, $2);
    }
    ;

orderExpr:
        col
    {
        $$ = std::make_shared<SelectExpr>($1);
    }
    |   aggExpr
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

optLimitClause:
        /* epsilon */ { $$ = -1; }
    |   LIMIT VALUE_INT
    {
        $$ = std::stoi($2);
    }
    ;

tbName: IDENTIFIER;

colName: IDENTIFIER;

fileName:
        VALUE_STRING
    |   IDENTIFIER
    ;
%%
