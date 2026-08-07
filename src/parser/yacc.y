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
WHERE GROUP HAVING UPDATE SET SELECT INT CHAR FLOAT INDEX AND JOIN ON EXPLAIN ANALYZE AS EXIT HELP TXN_BEGIN TXN_COMMIT TXN_ABORT TXN_ROLLBACK ORDER_BY ENABLE_NESTLOOP ENABLE_SORTMERGE
%token TRANSACTION ISOLATION LEVEL SNAPSHOT SERIALIZABLE
%token UNION
%token COUNT MAX MIN SUM AVG DISTINCT
%token LIMIT
%token STATIC_CHECKPOINT
// non-keywords
%token LEQ NEQ GEQ T_EOF
%left '+' '-'

// type-specific tokens
%token <sv_str> IDENTIFIER VALUE_STRING
%token <sv_int> VALUE_INT
%token <sv_float> VALUE_FLOAT
%token <sv_bool> VALUE_BOOL
%token <sv_int> PARAM

// specify types for non-terminal symbol
%type <sv_node> stmt dbStmt ddl dml txnStmt setStmt
%type <sv_field> field
%type <sv_fields> fieldList
%type <sv_type_len> type
%type <sv_comp_op> op
%type <sv_agg_type> agg_func
%type <sv_expr> expr predicateValue setExpr
%type <sv_val> value
%type <sv_vals> valueList
%type <sv_str> tbName colName optAlias
%type <sv_strs> colNameList
%type <sv_table_ref> tableRef
%type <sv_table_list> tableList
%type <sv_col> col
%type <sv_cols> colList selector opt_group_clause
%type <sv_select_item> select_item
%type <sv_select_items> select_item_list
%type <sv_select> selectNoOrder
%type <sv_selects> unionList
%type <sv_set_clause> setClause
%type <sv_set_clauses> setClauses
%type <sv_cond> condition
%type <sv_conds> whereClause optWhereClause
%type <sv_conds> opt_having_clause
%type <sv_orderby>  order_clause opt_order_clause
%type <sv_orderbys> order_clause_items opt_order_clause_list
%type <sv_int> opt_limit_clause
%type <sv_orderby_dir> opt_asc_desc
%type <sv_setKnobType> set_knob_type
%type <sv_isolation_level> isolation_level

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
    |   EXPLAIN ANALYZE SELECT selector FROM tableList optWhereClause opt_order_clause
    {
        auto conds = $6.conds;
        conds.insert(conds.end(), $7.begin(), $7.end());
        $$ = std::make_shared<ExplainAnalyze>(std::make_shared<SelectStmt>($4, $6.tabs, conds, $8));
    }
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
    |   SET TRANSACTION ISOLATION LEVEL isolation_level
    {
        $$ = std::make_shared<SetIsolationStmt>($5);
    }
    ;

isolation_level:
        SNAPSHOT ISOLATION
    {
        $$ = ISO_SNAPSHOT;
    }
    |   SERIALIZABLE
    {
        $$ = ISO_SERIALIZABLE;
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
    | CREATE STATIC_CHECKPOINT
    {
        $$ = std::make_shared<StaticCheckpoint>();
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
    |   SELECT '*' FROM tableList optWhereClause opt_order_clause_list opt_limit_clause
    {
        auto conds = $4.conds;
        conds.insert(conds.end(), $5.begin(), $5.end());
        $$ = std::make_shared<SelectStmt>(std::vector<std::shared_ptr<Col>>{}, $4.tabs, conds, $6, $7);
    }
    |   SELECT select_item_list FROM tableList optWhereClause opt_group_clause opt_having_clause opt_order_clause_list opt_limit_clause
    {
        auto conds = $4.conds;
        conds.insert(conds.end(), $5.begin(), $5.end());
        $$ = std::make_shared<SelectStmt>($2, $4.tabs, conds, $6, $7, $8, $9);
    }
    |   SELECT '*' FROM '(' unionList ')' optAlias opt_order_clause_list
    {
        $$ = std::make_shared<UnionSelect>($5, $7, $8);
    }
    ;

selectNoOrder:
        SELECT selector FROM tableList optWhereClause
    {
        auto conds = $4.conds;
        conds.insert(conds.end(), $5.begin(), $5.end());
        $$ = std::make_shared<SelectStmt>($2, $4.tabs, conds, nullptr);
    }
    ;

unionList:
        selectNoOrder UNION selectNoOrder
    {
        $$ = std::vector<std::shared_ptr<SelectStmt>>{$1, $3};
    }
    |   unionList UNION selectNoOrder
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

value:
        VALUE_INT
    {
        $$ = std::make_shared<IntLit>($1);
    }
    |   VALUE_FLOAT
    {
        $$ = std::make_shared<FloatLit>($1);
    }
    |   VALUE_STRING
    {
        $$ = std::make_shared<StringLit>($1);
    }
    |   VALUE_BOOL
    {
        $$ = std::make_shared<BoolLit>($1);
    }
    |   PARAM
    {
        $$ = std::make_shared<ParamRef>($1);
    }
    ;

condition:
        expr op expr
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
        predicateValue
    {
        $$ = $1;
    }
    |   col
    {
        $$ = std::static_pointer_cast<Expr>($1);
    }
    |   agg_func '(' col ')'
    {
        $$ = std::static_pointer_cast<Expr>(std::make_shared<AggExpr>($1, $3, false));
    }
    |   COUNT '(' col ')'
    {
        $$ = std::static_pointer_cast<Expr>(std::make_shared<AggExpr>(AGG_COUNT, $3, false));
    }
    |   COUNT '(' DISTINCT col ')'
    {
        $$ = std::static_pointer_cast<Expr>(std::make_shared<AggExpr>(AGG_COUNT, $4, false, true));
    }
    |   COUNT '(' DISTINCT '(' col ')' ')'
    {
        $$ = std::static_pointer_cast<Expr>(std::make_shared<AggExpr>(AGG_COUNT, $5, false, true));
    }
    |   COUNT '(' '*' ')'
    {
        $$ = std::static_pointer_cast<Expr>(std::make_shared<AggExpr>(AGG_COUNT, nullptr, true));
    }
    ;

predicateValue:
        value
    {
        $$ = std::static_pointer_cast<Expr>($1);
    }
    |   predicateValue '+' value
    {
        $$ = std::static_pointer_cast<Expr>(std::make_shared<ArithExpr>($1, '+', $3));
    }
    |   predicateValue '-' value
    {
        $$ = std::static_pointer_cast<Expr>(std::make_shared<ArithExpr>($1, '-', $3));
    }
    |   predicateValue value
    {
        // The lexer keeps a sign attached to an adjacent numeric literal, so
        // "$1-20" arrives as PARAM followed by VALUE_INT(-20).
        $$ = std::static_pointer_cast<Expr>(std::make_shared<ArithExpr>($1, '+', $2));
    }
    |   '(' predicateValue ')'
    {
        $$ = $2;
    }
    ;

setExpr:
        value
    {
        $$ = std::static_pointer_cast<Expr>($1);
    }
    |   col
    {
        $$ = std::static_pointer_cast<Expr>($1);
    }
    |   setExpr '+' value
    {
        $$ = std::static_pointer_cast<Expr>(std::make_shared<ArithExpr>($1, '+', $3));
    }
    |   setExpr '-' value
    {
        $$ = std::static_pointer_cast<Expr>(std::make_shared<ArithExpr>($1, '-', $3));
    }
    |   setExpr value
    {
        $$ = std::static_pointer_cast<Expr>(std::make_shared<ArithExpr>($1, '+', $2));
    }
    |   value '+' col
    {
        $$ = std::static_pointer_cast<Expr>(std::make_shared<ArithExpr>($1, '+', $3));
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
        colName '=' setExpr
    {
        $$ = std::make_shared<SetClause>($1, $3);
    }
    ;

selector:
        '*'
    {
        $$ = {};
    }
    |   colList
    ;

select_item:
      col optAlias
    {
        $$ = std::make_shared<SelectItem>(std::static_pointer_cast<Expr>($1), $2);
    }
    | agg_func '(' col ')' optAlias
    {
        $$ = std::make_shared<SelectItem>(
            std::static_pointer_cast<Expr>(std::make_shared<AggExpr>($1, $3, false)), $5);
    }
    | COUNT '(' col ')' optAlias
    {
        $$ = std::make_shared<SelectItem>(
            std::static_pointer_cast<Expr>(std::make_shared<AggExpr>(AGG_COUNT, $3, false)), $5);
    }
    | COUNT '(' DISTINCT col ')' optAlias
    {
        $$ = std::make_shared<SelectItem>(
            std::static_pointer_cast<Expr>(std::make_shared<AggExpr>(AGG_COUNT, $4, false, true)), $6);
    }
    | COUNT '(' DISTINCT '(' col ')' ')' optAlias
    {
        $$ = std::make_shared<SelectItem>(
            std::static_pointer_cast<Expr>(std::make_shared<AggExpr>(AGG_COUNT, $5, false, true)), $8);
    }
    | COUNT '(' '*' ')' optAlias
    {
        $$ = std::make_shared<SelectItem>(
            std::static_pointer_cast<Expr>(std::make_shared<AggExpr>(AGG_COUNT, nullptr, true)), $5);
    }
    ;

select_item_list:
      select_item
    {
        $$ = std::vector<std::shared_ptr<SelectItem>>{$1};
    }
    | select_item_list ',' select_item
    {
        $1.push_back($3);
        $$ = $1;
    }
    ;

agg_func:
      MAX { $$ = AGG_MAX; }
    | MIN { $$ = AGG_MIN; }
    | SUM { $$ = AGG_SUM; }
    | AVG { $$ = AGG_AVG; }
    ;

opt_group_clause:
      GROUP BY colList
    {
        $$ = $3;
    }
    | /* epsilon */ { $$ = {}; }
    ;

opt_having_clause:
      HAVING whereClause
    {
        $$ = $2;
    }
    | /* epsilon */ { $$ = {}; }
    ;

tableList:
        tableRef
    {
        $$.tabs = std::vector<TableRef>{$1};
    }
    |   tableList ',' tableRef
    {
        $1.tabs.push_back($3);
        $$ = $1;
    }
    |   tableList JOIN tableRef ON whereClause
    {
        $1.tabs.push_back($3);
        $1.conds.insert($1.conds.end(), $5.begin(), $5.end());
        $$ = $1;
    }
    |   tableList JOIN tableRef
    {
        $1.tabs.push_back($3);
        $$ = $1;
    }
    ;

tableRef:
        tbName optAlias
    {
        $$.tab_name = $1;
        $$.alias = $2;
    }
    ;

optAlias:
        /* epsilon */ { $$ = ""; }
    |   AS tbName
    {
        $$ = $2;
    }
    |   tbName
    {
        $$ = $1;
    }
    ;

opt_order_clause:
    ORDER BY order_clause
    {
        $$ = $3;
    }
    |   /* epsilon */ { /* ignore*/ }
    ;

opt_order_clause_list:
    ORDER BY order_clause_items
    {
        $$ = $3;
    }
    |   /* epsilon */ { $$ = {}; }
    ;

opt_limit_clause:
    LIMIT VALUE_INT
    {
        $$ = $2;
    }
    |   LIMIT PARAM
    {
        // Values <= -2 encode a zero-based prepared parameter index. SelectStmt
        // decodes the marker while retaining zero as the schema-build limit.
        $$ = -$2 - 1;
    }
    |   /* epsilon */ { $$ = -1; }
    ;

order_clause_items:
      order_clause
    {
        $$ = std::vector<std::shared_ptr<OrderBy>>{$1};
    }
    | order_clause_items ',' order_clause
    {
        $1.push_back($3);
        $$ = $1;
    }
    ;

order_clause:
      col  opt_asc_desc
    {
        $$ = std::make_shared<OrderBy>($1, $2);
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
