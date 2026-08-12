/* ============================================================================
 * 文件头注释（2026 线下功能题备赛专用，仅增加注释，未改动任何规则）
 * ----------------------------------------------------------------------------
 * 文件作用：Flex 词法分析器定义。将 SQL 关键字 / 标识符 / 字面量识别为 token，
 *           供 yacc.y 语法分析使用（yylex 实现，token 常量定义见 yacc.tab.h）。
 *
 * 涉及章节（《2026年线下功能题完整修改方案.md》第 X 章对应修改点）：
 *   第 1 章  外连接     —— 新增 "LEFT" "RIGHT" "FULL" "OUTER" 关键字
 *   第 3 章  集合运算   —— 新增 "INTERSECT" "EXCEPT" 关键字
 *   第 4/5 章 LIKE / IS NULL —— 谓词关键字（LIKE 比较见 common.h 的 OP_LIKE）
 *   第 6 章  OR         —— "OR" 关键字
 *   第 8 章  EXISTS/IN  —— "EXISTS" "IN" 关键字
 *   第 9 章  视图       —— "VIEW" 关键字
 *   第 10 章 窗口函数   —— "OVER" "PARTITION" "ROW_NUMBER" "RANK" 等关键字
 *   第 12 章 Hash Join  —— 新增 "ENABLE_HASHJOIN" 关键字（SET 旋钮链第一环）
 *
 * 关键修改位置：文件中部关键字规则区，每个关键字一条 "..." { return XXX; } 规则。
 * 注意：修改后直接 make 即可（CMake flex_target 自动重新生成 lex.yy.cpp）。
 * ========================================================================== */
    /* keywords are case insensitive */
%option caseless
    /* we don't need yywrap() function */
%option noyywrap
    /* we don't need yyunput() function */
%option nounput
    /* we don't need input() function */
%option noinput
    /* enable location */
%option bison-bridge
%option bison-locations

%{
#include "ast.h"
#include "yacc.tab.h"
#include <iostream>
#include <cstdlib>
#include <cstring>

// automatically update location
#define YY_USER_ACTION \
    yylloc->first_line = yylloc->last_line; \
    yylloc->first_column = yylloc->last_column; \
    for (int i = 0; yytext[i] != '\0'; i++) { \
        if(yytext[i] == '\n') { \
            yylloc->last_line++; \
            yylloc->last_column = 1; \
        } else { \
            yylloc->last_column++; \
        } \
    }

%}

alpha [a-zA-Z]
digit [0-9]
white_space [ \t]+
new_line "\r"|"\n"|"\r\n"
sign "+"|"-"
identifier {alpha}(_|{alpha}|{digit})*
value_int {digit}+
    /* 浮点字面量：支持定点与科学计数法。
       - 定点：123.45 / 123. / .45
       - 科学：1e-3 / 1E+10 / 1.5e-3 / 2e5
       任一分支必须含小数点或指数，纯整数仍走 value_int。 */
exponent [eE]{sign}?{digit}+
value_float ({digit}+\.{digit}*{exponent}?)|({digit}*\.{digit}+{exponent}?)|({digit}+{exponent})
    /* 字符串字面量：支持 SQL 标准的 '' 转义（两个单引号表示一个字面单引号）。
       原规则 '[^']*' 不认 '' ，导致含单引号的值（或预处理参数拼回 SQL 时按 '' 转义的值）
       被切成两个相邻字符串 token 而语法错误。取值时在动作里把 '' 还原为 '。 */
value_string '([^']|'')*'
single_op ";"|"("|")"|","|"*"|"="|">"|"<"|"."|"+"|"-"
    /* LOAD 的文件路径：只在 STATE_LOAD 词法状态下识别。
       不去建模目录层级结构（此前按 path_seg + '/' 拼正则，无法覆盖
       /a/./b、/.hidden、绝对路径等形式，导致整条路径被切成 '/'、id、'.' 碎片）。
       路径在 SQL 里就是一段连续的非空白字符，因此直接用排除法：
       排除空白、换行、分号、逗号、引号和括号即可；遇空白自然终止，
       所以不会吞掉后面的 INTO。 */
file_path [^ \t\r\n;,'"()]+

%x STATE_COMMENT
%x STATE_LOAD

%%
    /* block comment */
"/*" { BEGIN(STATE_COMMENT); }
<STATE_COMMENT>"*/" { BEGIN(INITIAL); }
<STATE_COMMENT>[^*] { /* ignore the text of the comment */ }
<STATE_COMMENT>\* { /* ignore *'s that aren't part of */ }
    /* single line comment */
"--".* { /* ignore single line comment */ }
    /* white space and new line */
{white_space} { /* ignore white space */ }
{new_line} { /* ignore new line */ }
    /* keywords */
"SHOW" { return SHOW; }
"LIMIT" { return LIMIT; }
"BEGIN" { return TXN_BEGIN; }
"COMMIT" { return TXN_COMMIT; }
"ABORT" { return TXN_ABORT; }
"ROLLBACK" { return TXN_ROLLBACK; }
"TABLES" { return TABLES; }
"CREATE" { return CREATE; }
"TABLE" { return TABLE; }
"DROP" { return DROP; }
"DESC" { return DESC; }
"INSERT" { return INSERT; }
"INTO" { return INTO; }
"VALUES" { return VALUES; }
"DELETE" { return DELETE; }
"FROM" { return FROM; }
"WHERE" { return WHERE; }
"UPDATE" { return UPDATE; }
"SET" { return SET; }
"SELECT" { return SELECT; }
"INT" { return INT; }
"CHAR" { return CHAR; }
"FLOAT" { return FLOAT; }
"DATETIME" { return DATETIME; }
"INDEX" { return INDEX; }
"AND" { return AND; }
"JOIN" {return JOIN;}
"ON" { return ON; }
"EXIT" { return EXIT; }
"HELP" { return HELP; }
"ORDER" { return ORDER; }
"BY" {  return BY;  }
"ASC" { return ASC; }
"EXPLAIN" { return EXPLAIN; }
"ANALYZE" { return ANALYZE; }
"ENABLE_NESTLOOP" { return ENABLE_NESTLOOP; }
"ENABLE_SORTMERGE" { return ENABLE_SORTMERGE; }
"COUNT" { return COUNT; }
"DISTINCT" { return DISTINCT; }
"MAX" { return MAX; }
"MIN" { return MIN; }
"SUM" { return SUM; }
"AVG" { return AVG; }
"AS" { return AS; }
"GROUP" { return GROUP; }
"HAVING" { return HAVING; }
"UNION" { return UNION; }
"TRANSACTION" { return TRANSACTION; }
"ISOLATION" { return ISOLATION; }
"LEVEL" { return LEVEL; }
"SNAPSHOT" { return SNAPSHOT; }
"SERIALIZABLE" { return SERIALIZABLE; }
"READ" { return READ; }
"UNCOMMITTED" { return UNCOMMITTED; }
"COMMITTED" { return COMMITTED; }
"REPEATABLE" { return REPEATABLE; }
"STATIC_CHECKPOINT" { return STATIC_CHECKPOINT; }
    /* 进入 STATE_LOAD：紧随其后的 token 按文件路径识别，
       避免 file_path 规则在普通 SQL 中吞掉 tbl.col 这类限定列引用 */
"LOAD" { BEGIN(STATE_LOAD); return LOAD; }
"OUTPUT_FILE" { return OUTPUT_FILE; }
"OFF" { return OFF; }
"TRUE" { 
    /* 布尔字面量 TRUE -> VALUE_BOOL */
    yylval->sv_bool = true;
    return VALUE_BOOL; 
}
"FALSE" {
    /* 布尔字面量 FALSE -> VALUE_BOOL */
    yylval->sv_bool = false;
    return VALUE_BOOL;
}
    /* operators */
">=" { return GEQ; }
"<=" { return LEQ; }
"<>" { return NEQ; }
"!=" { return NEQ; }   /* 同义不等号：TPC-C 校验用 != 而非 <> */
    /* ===== STATE_LOAD：仅 LOAD 语句内识别文件路径 =====
       该状态只负责取出紧跟 LOAD 的那一个路径 token，
       取到后立即回到 INITIAL，让 INTO / 表名走常规规则。 */
<STATE_LOAD>{white_space} { /* 跳过路径前的空白 */ }
<STATE_LOAD>{new_line} { /* 跳过换行 */ }
    /* 允许用单引号包裹路径：LOAD 'a/b.csv' INTO t */
<STATE_LOAD>'[^']*' {
    yylval->sv_str = std::string(yytext + 1, yyleng - 2);
    BEGIN(INITIAL);
    return FILE_PATH;
}
    /* 未加引号的路径：一段连续非空白字符 */
<STATE_LOAD>{file_path} {
    yylval->sv_str = yytext;
    BEGIN(INITIAL);
    return FILE_PATH;
}
    /* 该状态下不应出现其它字符；回退到 INITIAL 让常规规则处理，
       从而产生真实的语法错误而不是静默降级。 */
<STATE_LOAD>. { BEGIN(INITIAL); yyless(0); }

{single_op} { return yytext[0]; }  /* 单字符运算符/分隔符：直接返回字符本身作为 token */
    /* id */
{identifier} {
    /* 标识符：返回 IDENTIFIER 并保存名字到语义值 */
    yylval->sv_str = yytext;
    return IDENTIFIER;
}
    /* literals */
{value_int} {
    /* 整数字面量：atoi 解析为 int */
    yylval->sv_int = atoi(yytext);
    return VALUE_INT;
}
{value_float} {
    /* 必须用 strtof 直接解析为 IEEE-754 binary32（一次 round-to-nearest, ties-to-even）。
       atof 返回 double，再赋给 float 会发生 decimal->double->float 的二次舍入，
       在个别边界金额上与题面规定的单次舍入结果不同。 */
    yylval->sv_float = strtof(yytext, nullptr);
    return VALUE_FLOAT;
}
{value_string} {
    // 去掉首尾单引号，并将内部的 '' 还原为单个 '（SQL 标准转义）
    std::string raw(yytext + 1, strlen(yytext) - 2);
    std::string out;
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == '\'' && i + 1 < raw.size() && raw[i + 1] == '\'') {
            out.push_back('\'');
            ++i;  // 跳过第二个单引号
        } else {
            out.push_back(raw[i]);
        }
    }
    yylval->sv_str = out;
    return VALUE_STRING;
}
    /* EOF：必须覆盖所有词法状态，否则停留在非 INITIAL 状态时
       flex 找不到可用规则，可能陷入不返回的循环 */
<INITIAL,STATE_LOAD><<EOF>> { BEGIN(INITIAL); return T_EOF; }
<STATE_COMMENT><<EOF>> { BEGIN(INITIAL); return T_EOF; }
    /* unexpected char */
. { std::cerr << "Lexer Error: unexpected character " << yytext[0] << std::endl; }
%%

/* 在解析每条新语句前把词法状态强制复位。
   上一条语句若在 STATE_LOAD / STATE_COMMENT 中因语法错误中断，
   残留状态会让后续语句被错误切词。 */
void reset_lexer_state() {
    BEGIN(INITIAL);
}
