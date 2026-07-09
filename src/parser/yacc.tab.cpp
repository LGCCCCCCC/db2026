/* A Bison parser, made by GNU Bison 3.0.4.  */

/* Bison implementation for Yacc-like parsers in C

   Copyright (C) 1984, 1989-1990, 2000-2015 Free Software Foundation, Inc.

   This program is free software: you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation, either version 3 of the License, or
   (at your option) any later version.

   This program is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.

   You should have received a copy of the GNU General Public License
   along with this program.  If not, see <http://www.gnu.org/licenses/>.  */

/* As a special exception, you may create a larger work that contains
   part or all of the Bison parser skeleton and distribute that work
   under terms of your choice, so long as that work isn't itself a
   parser generator using the skeleton or a modified version thereof
   as a parser skeleton.  Alternatively, if you modify or redistribute
   the parser skeleton itself, you may (at your option) remove this
   special exception, which will cause the skeleton and the resulting
   Bison output files to be licensed under the GNU General Public
   License without this special exception.

   This special exception was added by the Free Software Foundation in
   version 2.2 of Bison.  */

/* C LALR(1) parser skeleton written by Richard Stallman, by
   simplifying the original so-called "semantic" parser.  */

/* All symbols defined below should begin with yy or YY, to avoid
   infringing on user name space.  This should be done even for local
   variables, as they might otherwise be expanded by user macros.
   There are some unavoidable exceptions within include files to
   define necessary library symbols; they are noted "INFRINGES ON
   USER NAME SPACE" below.  */

/* Identify Bison output.  */
#define YYBISON 1

/* Bison version.  */
#define YYBISON_VERSION "3.0.4"

/* Skeleton name.  */
#define YYSKELETON_NAME "yacc.c"

/* Pure parsers.  */
#define YYPURE 2

/* Push parsers.  */
#define YYPUSH 0

/* Pull parsers.  */
#define YYPULL 1




/* Copy the first part of user declarations.  */
#line 1 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:339  */

#include "ast.h"
#include "yacc.tab.h"
#include <iostream>
#include <memory>

int yylex(YYSTYPE *yylval, YYLTYPE *yylloc);

void yyerror(YYLTYPE *locp, const char* s) {
    std::cerr << "Parser Error at line " << locp->first_line << " column " << locp->first_column << ": " << s << std::endl;
}

using namespace ast;

#line 81 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:339  */

# ifndef YY_NULLPTR
#  if defined __cplusplus && 201103L <= __cplusplus
#   define YY_NULLPTR nullptr
#  else
#   define YY_NULLPTR 0
#  endif
# endif

/* Enabling verbose error messages.  */
#ifdef YYERROR_VERBOSE
# undef YYERROR_VERBOSE
# define YYERROR_VERBOSE 1
#else
# define YYERROR_VERBOSE 1
#endif

/* In a future release of Bison, this section will be replaced
   by #include "yacc.tab.h".  */
#ifndef YY_YY_WORKSPACE_DB2026_MAIN_RMDB_SRC_PARSER_YACC_TAB_H_INCLUDED
# define YY_YY_WORKSPACE_DB2026_MAIN_RMDB_SRC_PARSER_YACC_TAB_H_INCLUDED
/* Debug traces.  */
#ifndef YYDEBUG
# define YYDEBUG 0
#endif
#if YYDEBUG
extern int yydebug;
#endif

/* Token type.  */
#ifndef YYTOKENTYPE
# define YYTOKENTYPE
  enum yytokentype
  {
    SHOW = 258,
    TABLES = 259,
    CREATE = 260,
    TABLE = 261,
    DROP = 262,
    DESC = 263,
    INSERT = 264,
    INTO = 265,
    VALUES = 266,
    DELETE = 267,
    FROM = 268,
    ASC = 269,
    ORDER = 270,
    BY = 271,
    WHERE = 272,
    UPDATE = 273,
    SET = 274,
    SELECT = 275,
    INT = 276,
    CHAR = 277,
    FLOAT = 278,
    INDEX = 279,
    AND = 280,
    JOIN = 281,
    ON = 282,
    EXIT = 283,
    HELP = 284,
    TXN_BEGIN = 285,
    TXN_COMMIT = 286,
    TXN_ABORT = 287,
    TXN_ROLLBACK = 288,
    ORDER_BY = 289,
    ENABLE_NESTLOOP = 290,
    ENABLE_SORTMERGE = 291,
    EXPLAIN = 292,
    ANALYZE = 293,
    COUNT = 294,
    MAX = 295,
    MIN = 296,
    SUM = 297,
    AVG = 298,
    AS = 299,
    GROUP = 300,
    HAVING = 301,
    UNION = 302,
    LIMIT = 303,
    TRANSACTION = 304,
    ISOLATION = 305,
    LEVEL = 306,
    SNAPSHOT = 307,
    SERIALIZABLE = 308,
    STATIC_CHECKPOINT = 309,
    LEQ = 310,
    NEQ = 311,
    GEQ = 312,
    T_EOF = 313,
    IDENTIFIER = 314,
    VALUE_STRING = 315,
    VALUE_INT = 316,
    VALUE_FLOAT = 317,
    VALUE_BOOL = 318
  };
#endif

/* Value type.  */

/* Location type.  */
#if ! defined YYLTYPE && ! defined YYLTYPE_IS_DECLARED
typedef struct YYLTYPE YYLTYPE;
struct YYLTYPE
{
  int first_line;
  int first_column;
  int last_line;
  int last_column;
};
# define YYLTYPE_IS_DECLARED 1
# define YYLTYPE_IS_TRIVIAL 1
#endif



int yyparse (void);

#endif /* !YY_YY_WORKSPACE_DB2026_MAIN_RMDB_SRC_PARSER_YACC_TAB_H_INCLUDED  */

/* Copy the second part of user declarations.  */

#line 204 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:358  */

#ifdef short
# undef short
#endif

#ifdef YYTYPE_UINT8
typedef YYTYPE_UINT8 yytype_uint8;
#else
typedef unsigned char yytype_uint8;
#endif

#ifdef YYTYPE_INT8
typedef YYTYPE_INT8 yytype_int8;
#else
typedef signed char yytype_int8;
#endif

#ifdef YYTYPE_UINT16
typedef YYTYPE_UINT16 yytype_uint16;
#else
typedef unsigned short int yytype_uint16;
#endif

#ifdef YYTYPE_INT16
typedef YYTYPE_INT16 yytype_int16;
#else
typedef short int yytype_int16;
#endif

#ifndef YYSIZE_T
# ifdef __SIZE_TYPE__
#  define YYSIZE_T __SIZE_TYPE__
# elif defined size_t
#  define YYSIZE_T size_t
# elif ! defined YYSIZE_T
#  include <stddef.h> /* INFRINGES ON USER NAME SPACE */
#  define YYSIZE_T size_t
# else
#  define YYSIZE_T unsigned int
# endif
#endif

#define YYSIZE_MAXIMUM ((YYSIZE_T) -1)

#ifndef YY_
# if defined YYENABLE_NLS && YYENABLE_NLS
#  if ENABLE_NLS
#   include <libintl.h> /* INFRINGES ON USER NAME SPACE */
#   define YY_(Msgid) dgettext ("bison-runtime", Msgid)
#  endif
# endif
# ifndef YY_
#  define YY_(Msgid) Msgid
# endif
#endif

#ifndef YY_ATTRIBUTE
# if (defined __GNUC__                                               \
      && (2 < __GNUC__ || (__GNUC__ == 2 && 96 <= __GNUC_MINOR__)))  \
     || defined __SUNPRO_C && 0x5110 <= __SUNPRO_C
#  define YY_ATTRIBUTE(Spec) __attribute__(Spec)
# else
#  define YY_ATTRIBUTE(Spec) /* empty */
# endif
#endif

#ifndef YY_ATTRIBUTE_PURE
# define YY_ATTRIBUTE_PURE   YY_ATTRIBUTE ((__pure__))
#endif

#ifndef YY_ATTRIBUTE_UNUSED
# define YY_ATTRIBUTE_UNUSED YY_ATTRIBUTE ((__unused__))
#endif

#if !defined _Noreturn \
     && (!defined __STDC_VERSION__ || __STDC_VERSION__ < 201112)
# if defined _MSC_VER && 1200 <= _MSC_VER
#  define _Noreturn __declspec (noreturn)
# else
#  define _Noreturn YY_ATTRIBUTE ((__noreturn__))
# endif
#endif

/* Suppress unused-variable warnings by "using" E.  */
#if ! defined lint || defined __GNUC__
# define YYUSE(E) ((void) (E))
#else
# define YYUSE(E) /* empty */
#endif

#if defined __GNUC__ && 407 <= __GNUC__ * 100 + __GNUC_MINOR__
/* Suppress an incorrect diagnostic about yylval being uninitialized.  */
# define YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN \
    _Pragma ("GCC diagnostic push") \
    _Pragma ("GCC diagnostic ignored \"-Wuninitialized\"")\
    _Pragma ("GCC diagnostic ignored \"-Wmaybe-uninitialized\"")
# define YY_IGNORE_MAYBE_UNINITIALIZED_END \
    _Pragma ("GCC diagnostic pop")
#else
# define YY_INITIAL_VALUE(Value) Value
#endif
#ifndef YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
# define YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
# define YY_IGNORE_MAYBE_UNINITIALIZED_END
#endif
#ifndef YY_INITIAL_VALUE
# define YY_INITIAL_VALUE(Value) /* Nothing. */
#endif


#if ! defined yyoverflow || YYERROR_VERBOSE

/* The parser invokes alloca or malloc; define the necessary symbols.  */

# ifdef YYSTACK_USE_ALLOCA
#  if YYSTACK_USE_ALLOCA
#   ifdef __GNUC__
#    define YYSTACK_ALLOC __builtin_alloca
#   elif defined __BUILTIN_VA_ARG_INCR
#    include <alloca.h> /* INFRINGES ON USER NAME SPACE */
#   elif defined _AIX
#    define YYSTACK_ALLOC __alloca
#   elif defined _MSC_VER
#    include <malloc.h> /* INFRINGES ON USER NAME SPACE */
#    define alloca _alloca
#   else
#    define YYSTACK_ALLOC alloca
#    if ! defined _ALLOCA_H && ! defined EXIT_SUCCESS
#     include <stdlib.h> /* INFRINGES ON USER NAME SPACE */
      /* Use EXIT_SUCCESS as a witness for stdlib.h.  */
#     ifndef EXIT_SUCCESS
#      define EXIT_SUCCESS 0
#     endif
#    endif
#   endif
#  endif
# endif

# ifdef YYSTACK_ALLOC
   /* Pacify GCC's 'empty if-body' warning.  */
#  define YYSTACK_FREE(Ptr) do { /* empty */; } while (0)
#  ifndef YYSTACK_ALLOC_MAXIMUM
    /* The OS might guarantee only one guard page at the bottom of the stack,
       and a page size can be as small as 4096 bytes.  So we cannot safely
       invoke alloca (N) if N exceeds 4096.  Use a slightly smaller number
       to allow for a few compiler-allocated temporary stack slots.  */
#   define YYSTACK_ALLOC_MAXIMUM 4032 /* reasonable circa 2006 */
#  endif
# else
#  define YYSTACK_ALLOC YYMALLOC
#  define YYSTACK_FREE YYFREE
#  ifndef YYSTACK_ALLOC_MAXIMUM
#   define YYSTACK_ALLOC_MAXIMUM YYSIZE_MAXIMUM
#  endif
#  if (defined __cplusplus && ! defined EXIT_SUCCESS \
       && ! ((defined YYMALLOC || defined malloc) \
             && (defined YYFREE || defined free)))
#   include <stdlib.h> /* INFRINGES ON USER NAME SPACE */
#   ifndef EXIT_SUCCESS
#    define EXIT_SUCCESS 0
#   endif
#  endif
#  ifndef YYMALLOC
#   define YYMALLOC malloc
#   if ! defined malloc && ! defined EXIT_SUCCESS
void *malloc (YYSIZE_T); /* INFRINGES ON USER NAME SPACE */
#   endif
#  endif
#  ifndef YYFREE
#   define YYFREE free
#   if ! defined free && ! defined EXIT_SUCCESS
void free (void *); /* INFRINGES ON USER NAME SPACE */
#   endif
#  endif
# endif
#endif /* ! defined yyoverflow || YYERROR_VERBOSE */


#if (! defined yyoverflow \
     && (! defined __cplusplus \
         || (defined YYLTYPE_IS_TRIVIAL && YYLTYPE_IS_TRIVIAL \
             && defined YYSTYPE_IS_TRIVIAL && YYSTYPE_IS_TRIVIAL)))

/* A type that is properly aligned for any stack member.  */
union yyalloc
{
  yytype_int16 yyss_alloc;
  YYSTYPE yyvs_alloc;
  YYLTYPE yyls_alloc;
};

/* The size of the maximum gap between one aligned stack and the next.  */
# define YYSTACK_GAP_MAXIMUM (sizeof (union yyalloc) - 1)

/* The size of an array large to enough to hold all stacks, each with
   N elements.  */
# define YYSTACK_BYTES(N) \
     ((N) * (sizeof (yytype_int16) + sizeof (YYSTYPE) + sizeof (YYLTYPE)) \
      + 2 * YYSTACK_GAP_MAXIMUM)

# define YYCOPY_NEEDED 1

/* Relocate STACK from its old location to the new one.  The
   local variables YYSIZE and YYSTACKSIZE give the old and new number of
   elements in the stack, and YYPTR gives the new location of the
   stack.  Advance YYPTR to a properly aligned location for the next
   stack.  */
# define YYSTACK_RELOCATE(Stack_alloc, Stack)                           \
    do                                                                  \
      {                                                                 \
        YYSIZE_T yynewbytes;                                            \
        YYCOPY (&yyptr->Stack_alloc, Stack, yysize);                    \
        Stack = &yyptr->Stack_alloc;                                    \
        yynewbytes = yystacksize * sizeof (*Stack) + YYSTACK_GAP_MAXIMUM; \
        yyptr += yynewbytes / sizeof (*yyptr);                          \
      }                                                                 \
    while (0)

#endif

#if defined YYCOPY_NEEDED && YYCOPY_NEEDED
/* Copy COUNT objects from SRC to DST.  The source and destination do
   not overlap.  */
# ifndef YYCOPY
#  if defined __GNUC__ && 1 < __GNUC__
#   define YYCOPY(Dst, Src, Count) \
      __builtin_memcpy (Dst, Src, (Count) * sizeof (*(Src)))
#  else
#   define YYCOPY(Dst, Src, Count)              \
      do                                        \
        {                                       \
          YYSIZE_T yyi;                         \
          for (yyi = 0; yyi < (Count); yyi++)   \
            (Dst)[yyi] = (Src)[yyi];            \
        }                                       \
      while (0)
#  endif
# endif
#endif /* !YYCOPY_NEEDED */

/* YYFINAL -- State number of the termination state.  */
#define YYFINAL  55
/* YYLAST -- Last index in YYTABLE.  */
#define YYLAST   277

/* YYNTOKENS -- Number of terminals.  */
#define YYNTOKENS  75
/* YYNNTS -- Number of nonterminals.  */
#define YYNNTS  43
/* YYNRULES -- Number of rules.  */
#define YYNRULES  130
/* YYNSTATES -- Number of states.  */
#define YYNSTATES  281

/* YYTRANSLATE[YYX] -- Symbol number corresponding to YYX as returned
   by yylex, with out-of-bounds checking.  */
#define YYUNDEFTOK  2
#define YYMAXUTOK   318

#define YYTRANSLATE(YYX)                                                \
  ((unsigned int) (YYX) <= YYMAXUTOK ? yytranslate[YYX] : YYUNDEFTOK)

/* YYTRANSLATE[TOKEN-NUM] -- Symbol number corresponding to TOKEN-NUM
   as returned by yylex, without out-of-bounds checking.  */
static const yytype_uint8 yytranslate[] =
{
       0,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
      66,    67,    74,    73,    68,    69,    70,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,    64,
      71,    65,    72,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     1,     2,     3,     4,
       5,     6,     7,     8,     9,    10,    11,    12,    13,    14,
      15,    16,    17,    18,    19,    20,    21,    22,    23,    24,
      25,    26,    27,    28,    29,    30,    31,    32,    33,    34,
      35,    36,    37,    38,    39,    40,    41,    42,    43,    44,
      45,    46,    47,    48,    49,    50,    51,    52,    53,    54,
      55,    56,    57,    58,    59,    60,    61,    62,    63
};

#if YYDEBUG
  /* YYRLINE[YYN] -- Source line where rule number YYN was defined.  */
static const yytype_uint16 yyrline[] =
{
       0,    74,    74,    79,    84,    89,    97,    98,    99,   100,
     101,   105,   109,   113,   117,   124,   128,   135,   139,   143,
     150,   154,   158,   162,   166,   170,   177,   181,   185,   189,
     219,   238,   263,   281,   306,   324,   328,   335,   339,   346,
     350,   357,   364,   368,   372,   379,   383,   390,   394,   398,
     402,   406,   410,   417,   424,   425,   432,   436,   443,   447,
     454,   458,   465,   469,   473,   477,   481,   485,   492,   496,
     503,   507,   514,   518,   522,   526,   533,   537,   541,   545,
     549,   553,   557,   561,   565,   569,   573,   577,   581,   586,
     600,   604,   608,   612,   616,   620,   624,   631,   635,   639,
     646,   651,   657,   664,   668,   673,   702,   706,   713,   717,
     725,   728,   735,   741,   759,   764,   770,   798,   804,   811,
     818,   822,   829,   834,   840,   841,   842,   846,   847,   850,
     852
};
#endif

#if YYDEBUG || YYERROR_VERBOSE || 1
/* YYTNAME[SYMBOL-NUM] -- String name of the symbol SYMBOL-NUM.
   First, the terminals, then, starting at YYNTOKENS, nonterminals.  */
static const char *const yytname[] =
{
  "$end", "error", "$undefined", "SHOW", "TABLES", "CREATE", "TABLE",
  "DROP", "DESC", "INSERT", "INTO", "VALUES", "DELETE", "FROM", "ASC",
  "ORDER", "BY", "WHERE", "UPDATE", "SET", "SELECT", "INT", "CHAR",
  "FLOAT", "INDEX", "AND", "JOIN", "ON", "EXIT", "HELP", "TXN_BEGIN",
  "TXN_COMMIT", "TXN_ABORT", "TXN_ROLLBACK", "ORDER_BY", "ENABLE_NESTLOOP",
  "ENABLE_SORTMERGE", "EXPLAIN", "ANALYZE", "COUNT", "MAX", "MIN", "SUM",
  "AVG", "AS", "GROUP", "HAVING", "UNION", "LIMIT", "TRANSACTION",
  "ISOLATION", "LEVEL", "SNAPSHOT", "SERIALIZABLE", "STATIC_CHECKPOINT",
  "LEQ", "NEQ", "GEQ", "T_EOF", "IDENTIFIER", "VALUE_STRING", "VALUE_INT",
  "VALUE_FLOAT", "VALUE_BOOL", "';'", "'='", "'('", "')'", "','", "'-'",
  "'.'", "'<'", "'>'", "'+'", "'*'", "$accept", "start", "stmt", "txnStmt",
  "dbStmt", "setStmt", "ddl", "dml", "fieldList", "colNameList", "field",
  "type", "valueList", "value", "condition", "optWhereClause",
  "whereClause", "col", "colList", "op", "expr", "setClauses", "setClause",
  "asClause", "select_item", "select_list", "group_by_clause",
  "having_clause", "having_clauses", "tableRefsSimple", "tableRefSimple",
  "joinClauses", "joinClause", "opt_limit_clause", "selectStmt",
  "union_list", "order_clause", "order_clause_list",
  "opt_order_clause_list", "opt_asc_desc", "set_knob_type", "tbName",
  "colName", YY_NULLPTR
};
#endif

# ifdef YYPRINT
/* YYTOKNUM[NUM] -- (External) token number corresponding to the
   (internal) symbol number NUM (which must be that of a token).  */
static const yytype_uint16 yytoknum[] =
{
       0,   256,   257,   258,   259,   260,   261,   262,   263,   264,
     265,   266,   267,   268,   269,   270,   271,   272,   273,   274,
     275,   276,   277,   278,   279,   280,   281,   282,   283,   284,
     285,   286,   287,   288,   289,   290,   291,   292,   293,   294,
     295,   296,   297,   298,   299,   300,   301,   302,   303,   304,
     305,   306,   307,   308,   309,   310,   311,   312,   313,   314,
     315,   316,   317,   318,    59,    61,    40,    41,    44,    45,
      46,    60,    62,    43,    42
};
# endif

#define YYPACT_NINF -174

#define yypact_value_is_default(Yystate) \
  (!!((Yystate) == (-174)))

#define YYTABLE_NINF -130

#define yytable_value_is_error(Yytable_value) \
  0

  /* YYPACT[STATE-NUM] -- Index in YYTABLE of the portion describing
     STATE-NUM.  */
static const yytype_int16 yypact[] =
{
     158,    20,    46,    17,   -31,    55,    49,   -31,    52,    72,
    -174,  -174,  -174,  -174,  -174,  -174,    25,  -174,    80,    38,
    -174,  -174,  -174,  -174,  -174,  -174,   104,   -31,   -31,  -174,
     -31,   -31,  -174,  -174,   -31,   -31,    86,  -174,  -174,    82,
      65,    78,    81,    88,    98,   102,   103,  -174,   118,  -174,
      -1,   124,  -174,    72,   176,  -174,  -174,   -31,   131,   147,
    -174,   162,   201,   214,   174,   183,   172,   -32,   177,   177,
     177,   177,   184,  -174,    -5,    94,   174,     3,    72,  -174,
     174,   174,   174,   171,   177,  -174,  -174,    -2,  -174,   173,
      31,  -174,   175,   178,   179,   180,   181,   182,  -174,  -174,
    -174,  -174,  -174,  -174,  -174,  -174,  -174,  -174,  -174,  -174,
    -174,   219,     1,   215,   185,  -174,  -174,   -31,     7,    75,
    -174,   106,    90,  -174,    92,   146,  -174,   225,    84,   174,
    -174,   142,   190,  -174,   118,   118,   118,   118,   118,   118,
      72,   204,   -21,   -31,   207,    64,  -174,     1,   215,   -31,
    -174,   174,  -174,   187,  -174,  -174,  -174,   174,  -174,  -174,
    -174,  -174,  -174,   110,   112,  -174,   177,  -174,  -174,  -174,
    -174,  -174,  -174,   142,  -174,  -174,    47,  -174,  -174,  -174,
    -174,  -174,  -174,  -174,     9,   219,   219,    -6,  -174,   238,
     209,   -31,   207,  -174,   207,    64,     1,   215,  -174,   195,
    -174,  -174,  -174,  -174,   146,  -174,  -174,  -174,  -174,   146,
     146,   146,   -31,  -174,  -174,   198,   243,   177,    94,    43,
     232,   209,   209,   207,   207,    64,   193,  -174,  -174,  -174,
    -174,  -174,   243,   245,  -174,  -174,   194,    84,  -174,    94,
     216,   177,    43,    43,   209,   209,   207,  -174,    64,  -174,
     177,   177,   142,  -174,   202,  -174,   225,   216,  -174,    43,
      43,   209,   207,    96,  -174,   197,  -174,  -174,  -174,  -174,
    -174,  -174,    43,   209,  -174,  -174,  -174,   177,  -174,   241,
    -174
};

  /* YYDEFACT[STATE-NUM] -- Default reduction number in state STATE-NUM.
     Performed when YYTABLE does not specify something else to do.  Zero
     means the default is an error.  */
static const yytype_uint8 yydefact[] =
{
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       4,     3,    11,    12,    13,    14,     0,     5,     0,     0,
       9,     6,    10,     7,     8,    15,     0,     0,     0,    25,
       0,     0,   129,    22,     0,     0,     0,   127,   128,     0,
       0,     0,     0,     0,     0,     0,   130,    97,    89,    98,
       0,     0,    59,     0,     0,     1,     2,     0,     0,     0,
      21,     0,     0,    54,     0,     0,     0,     0,     0,     0,
       0,     0,     0,    90,     0,     0,     0,     0,     0,    16,
       0,     0,     0,     0,     0,    27,   130,    54,    70,     0,
       0,    17,     0,     0,     0,     0,     0,     0,    83,    82,
      86,    87,    77,    79,    80,    78,    81,    84,    85,    88,
      76,     0,    54,   106,   108,    99,    58,     0,     0,     0,
      37,     0,     0,    39,     0,     0,    56,    55,     0,     0,
      28,     0,     0,    19,    89,    89,    89,    89,    89,    89,
       0,     0,     0,     0,   101,    54,   109,    54,   106,     0,
      20,     0,    42,     0,    44,    41,    23,     0,    24,    51,
      47,    49,    52,     0,     0,    45,     0,    66,    65,    67,
      62,    63,    64,     0,    71,    72,     0,    18,    91,    92,
      93,    94,    95,    96,     0,     0,     0,     0,   107,     0,
     105,     0,   101,   111,   101,    54,    54,   106,    38,     0,
      40,    48,    50,    26,     0,    57,    68,    69,    53,     0,
       0,     0,     0,   117,   118,     0,   123,     0,     0,   123,
     113,   105,   105,   101,   101,    54,     0,    46,    74,    73,
      75,   110,   123,     0,    36,    60,   100,     0,   103,     0,
     115,     0,   123,   123,   105,   105,   101,    43,    54,    35,
       0,     0,     0,   104,     0,    30,   112,   115,    32,   123,
     123,   105,   101,   126,   120,   122,    61,   102,   114,    29,
      31,    34,   123,   105,   125,   124,   119,     0,    33,   116,
     121
};

  /* YYPGOTO[NTERM-NUM].  */
static const yytype_int16 yypgoto[] =
{
    -174,  -174,  -174,  -174,  -174,  -174,  -174,  -174,  -174,   186,
     116,  -174,  -174,  -118,   105,   -73,    28,   -67,  -174,    33,
      21,  -174,   143,    83,   -70,   -43,  -173,    35,  -166,   -92,
    -109,  -137,  -174,    18,    -4,  -174,     0,  -174,  -134,  -174,
    -174,     2,   -33
};

  /* YYDEFGOTO[NTERM-NUM].  */
static const yytype_int16 yydefgoto[] =
{
      -1,    18,    19,    20,    21,    22,    23,    24,   119,   122,
     120,   155,   164,   206,   126,    85,   127,    48,   236,   173,
     208,    87,    88,    73,    49,    50,   190,   238,   219,   112,
     113,   145,   193,   255,   141,   142,   264,   265,   234,   276,
      40,    51,    52
};

  /* YYTABLE[YYPACT[STATE-NUM]] -- What to do in state STATE-NUM.  If
     positive, shift that token.  If negative, reduce the rule whose
     number is the opposite.  If YYTABLE_NINF, syntax error.  */
static const yytype_int16 yytable[] =
{
      93,    94,    95,    96,    97,   115,    33,   165,   148,    36,
      77,   195,    74,   175,   130,    84,   117,   128,    84,   221,
     149,   222,   212,    30,    25,   147,   186,    46,    32,    58,
      59,    89,    60,    61,   188,   118,    62,    63,   215,   144,
     197,    31,    92,   116,    26,    53,   187,   121,   123,   123,
     244,   245,    27,   216,    32,   242,   243,   196,   233,    79,
     225,   111,    35,    54,   176,    34,   129,    75,   239,   143,
      28,    75,   192,   261,   194,    75,   114,    75,   259,   260,
      55,    84,   220,   132,   133,   240,   227,    37,    38,   273,
     191,   228,   229,   230,   248,   272,    89,   184,   249,   128,
      29,    39,    56,   231,   274,    64,   207,   279,   257,   258,
     275,    41,    42,    43,    44,    45,   209,    57,   121,   114,
     210,   211,   223,   224,   200,   270,   271,   152,   153,   154,
      66,    46,    65,    41,    42,    43,    44,    45,   278,   167,
     168,   169,   150,   151,    67,   114,    47,    68,   237,   170,
     235,   114,   246,    46,    69,   171,   172,   156,   157,   158,
     157,     1,    72,     2,    70,     3,     4,     5,    71,   237,
       6,   201,   202,  -129,   128,   262,     7,     8,     9,   203,
     204,   213,   214,   263,   266,   207,    10,    11,    12,    13,
      14,    15,    98,   114,    76,    16,    78,    80,    99,   100,
     101,    46,   159,   160,   161,   162,   159,   160,   161,   162,
     263,   163,    83,    81,   114,   163,    17,   178,   179,   180,
     181,   182,   183,   102,   103,   104,   105,   106,    82,   107,
     108,    84,   109,    86,    90,    91,    46,   125,   131,   140,
     177,  -110,   134,   110,   146,   135,   136,   137,   138,   139,
     166,   185,   189,   199,   217,   218,   226,   232,   233,   241,
     247,   250,   251,   268,   254,   277,   239,   198,   124,   256,
     252,   205,   174,   267,   253,   269,     0,   280
};

static const yytype_int16 yycheck[] =
{
      67,    68,    69,    70,    71,    75,     4,   125,   117,     7,
      53,   148,    13,   131,    87,    17,    13,    84,    17,   192,
      13,   194,    13,     6,     4,   117,    47,    59,    59,    27,
      28,    64,    30,    31,   143,    78,    34,    35,    44,   112,
     149,    24,    74,    76,    24,    20,    67,    80,    81,    82,
     223,   224,     6,    59,    59,   221,   222,   149,    15,    57,
     197,    66,    13,    38,   131,    10,    68,    68,    25,    68,
      24,    68,   145,   246,   147,    68,    74,    68,   244,   245,
       0,    17,   191,    52,    53,   219,   204,    35,    36,   262,
      26,   209,   210,   211,   231,   261,   129,   140,   232,   166,
      54,    49,    64,   212,     8,    19,   173,   273,   242,   243,
      14,    39,    40,    41,    42,    43,    69,    13,   151,   117,
      73,    74,   195,   196,   157,   259,   260,    21,    22,    23,
      65,    59,    50,    39,    40,    41,    42,    43,   272,    55,
      56,    57,    67,    68,    66,   143,    74,    66,   218,    65,
     217,   149,   225,    59,    66,    71,    72,    67,    68,    67,
      68,     3,    44,     5,    66,     7,     8,     9,    66,   239,
      12,    61,    62,    70,   241,   248,    18,    19,    20,    67,
      68,   185,   186,   250,   251,   252,    28,    29,    30,    31,
      32,    33,     8,   191,    70,    37,    20,    66,    14,    15,
      16,    59,    60,    61,    62,    63,    60,    61,    62,    63,
     277,    69,    11,    66,   212,    69,    58,   134,   135,   136,
     137,   138,   139,    39,    40,    41,    42,    43,    66,    45,
      46,    17,    48,    59,    51,    63,    59,    66,    65,    20,
      50,    26,    67,    59,    59,    67,    67,    67,    67,    67,
      25,    47,    45,    66,    16,    46,    61,    59,    15,    27,
      67,    16,    68,    61,    48,    68,    25,   151,    82,   241,
     237,   166,   129,   252,   239,   257,    -1,   277
};

  /* YYSTOS[STATE-NUM] -- The (internal number of the) accessing
     symbol of state STATE-NUM.  */
static const yytype_uint8 yystos[] =
{
       0,     3,     5,     7,     8,     9,    12,    18,    19,    20,
      28,    29,    30,    31,    32,    33,    37,    58,    76,    77,
      78,    79,    80,    81,    82,     4,    24,     6,    24,    54,
       6,    24,    59,   116,    10,    13,   116,    35,    36,    49,
     115,    39,    40,    41,    42,    43,    59,    74,    92,    99,
     100,   116,   117,    20,    38,     0,    64,    13,   116,   116,
     116,   116,   116,   116,    19,    50,    65,    66,    66,    66,
      66,    66,    44,    98,    13,    68,    70,   100,    20,   116,
      66,    66,    66,    11,    17,    90,    59,    96,    97,   117,
      51,    63,    74,    92,    92,    92,    92,    92,     8,    14,
      15,    16,    39,    40,    41,    42,    43,    45,    46,    48,
      59,    66,   104,   105,   116,    99,   117,    13,   100,    83,
      85,   117,    84,   117,    84,    66,    89,    91,    92,    68,
      90,    65,    52,    53,    67,    67,    67,    67,    67,    67,
      20,   109,   110,    68,    90,   106,    59,   104,   105,    13,
      67,    68,    21,    22,    23,    86,    67,    68,    67,    60,
      61,    62,    63,    69,    87,    88,    25,    55,    56,    57,
      65,    71,    72,    94,    97,    88,    92,    50,    98,    98,
      98,    98,    98,    98,   100,    47,    47,    67,   105,    45,
     101,    26,    90,   107,    90,   106,   104,   105,    85,    66,
     117,    61,    62,    67,    68,    89,    88,    92,    95,    69,
      73,    74,    13,   109,   109,    44,    59,    16,    46,   103,
     105,   101,   101,    90,    90,   106,    61,    88,    88,    88,
      88,   105,    59,    15,   113,    92,    93,    99,   102,    25,
     113,    27,   103,   103,   101,   101,    90,    67,   106,   113,
      16,    68,    94,   102,    48,   108,    91,   113,   113,   103,
     103,   101,    90,    92,   111,   112,    92,    95,    61,   108,
     113,   113,   103,   101,     8,    14,   114,    68,   113,   103,
     111
};

  /* YYR1[YYN] -- Symbol number of symbol that rule YYN derives.  */
static const yytype_uint8 yyr1[] =
{
       0,    75,    76,    76,    76,    76,    77,    77,    77,    77,
      77,    78,    78,    78,    78,    79,    79,    80,    80,    80,
      81,    81,    81,    81,    81,    81,    82,    82,    82,    82,
      82,    82,    82,    82,    82,    82,    82,    83,    83,    84,
      84,    85,    86,    86,    86,    87,    87,    88,    88,    88,
      88,    88,    88,    89,    90,    90,    91,    91,    92,    92,
      93,    93,    94,    94,    94,    94,    94,    94,    95,    95,
      96,    96,    97,    97,    97,    97,    98,    98,    98,    98,
      98,    98,    98,    98,    98,    98,    98,    98,    98,    98,
      99,    99,    99,    99,    99,    99,    99,   100,   100,   100,
     101,   101,   102,   103,   103,   103,   104,   104,   105,   105,
     106,   106,   107,   107,   108,   108,   109,   110,   110,   111,
     112,   112,   113,   113,   114,   114,   114,   115,   115,   116,
     117
};

  /* YYR2[YYN] -- Number of symbols on the right hand side of rule YYN.  */
static const yytype_uint8 yyr2[] =
{
       0,     2,     2,     1,     1,     1,     1,     1,     1,     1,
       1,     1,     1,     1,     1,     2,     4,     4,     6,     5,
       6,     3,     2,     6,     6,     2,     7,     4,     5,    10,
       9,    10,     9,    11,    10,     9,     8,     1,     3,     1,
       3,     2,     1,     4,     1,     1,     3,     1,     2,     1,
       2,     1,     1,     3,     0,     2,     1,     3,     3,     1,
       1,     3,     1,     1,     1,     1,     1,     1,     1,     1,
       1,     3,     3,     5,     5,     5,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     0,
       2,     5,     5,     5,     5,     5,     5,     1,     1,     3,
       3,     0,     3,     2,     3,     0,     1,     3,     1,     2,
       0,     2,     4,     2,     2,     0,     8,     3,     3,     2,
       1,     3,     3,     0,     1,     1,     0,     1,     1,     1,
       1
};


#define yyerrok         (yyerrstatus = 0)
#define yyclearin       (yychar = YYEMPTY)
#define YYEMPTY         (-2)
#define YYEOF           0

#define YYACCEPT        goto yyacceptlab
#define YYABORT         goto yyabortlab
#define YYERROR         goto yyerrorlab


#define YYRECOVERING()  (!!yyerrstatus)

#define YYBACKUP(Token, Value)                                  \
do                                                              \
  if (yychar == YYEMPTY)                                        \
    {                                                           \
      yychar = (Token);                                         \
      yylval = (Value);                                         \
      YYPOPSTACK (yylen);                                       \
      yystate = *yyssp;                                         \
      goto yybackup;                                            \
    }                                                           \
  else                                                          \
    {                                                           \
      yyerror (&yylloc, YY_("syntax error: cannot back up")); \
      YYERROR;                                                  \
    }                                                           \
while (0)

/* Error token number */
#define YYTERROR        1
#define YYERRCODE       256


/* YYLLOC_DEFAULT -- Set CURRENT to span from RHS[1] to RHS[N].
   If N is 0, then set CURRENT to the empty location which ends
   the previous symbol: RHS[0] (always defined).  */

#ifndef YYLLOC_DEFAULT
# define YYLLOC_DEFAULT(Current, Rhs, N)                                \
    do                                                                  \
      if (N)                                                            \
        {                                                               \
          (Current).first_line   = YYRHSLOC (Rhs, 1).first_line;        \
          (Current).first_column = YYRHSLOC (Rhs, 1).first_column;      \
          (Current).last_line    = YYRHSLOC (Rhs, N).last_line;         \
          (Current).last_column  = YYRHSLOC (Rhs, N).last_column;       \
        }                                                               \
      else                                                              \
        {                                                               \
          (Current).first_line   = (Current).last_line   =              \
            YYRHSLOC (Rhs, 0).last_line;                                \
          (Current).first_column = (Current).last_column =              \
            YYRHSLOC (Rhs, 0).last_column;                              \
        }                                                               \
    while (0)
#endif

#define YYRHSLOC(Rhs, K) ((Rhs)[K])


/* Enable debugging if requested.  */
#if YYDEBUG

# ifndef YYFPRINTF
#  include <stdio.h> /* INFRINGES ON USER NAME SPACE */
#  define YYFPRINTF fprintf
# endif

# define YYDPRINTF(Args)                        \
do {                                            \
  if (yydebug)                                  \
    YYFPRINTF Args;                             \
} while (0)


/* YY_LOCATION_PRINT -- Print the location on the stream.
   This macro was not mandated originally: define only if we know
   we won't break user code: when these are the locations we know.  */

#ifndef YY_LOCATION_PRINT
# if defined YYLTYPE_IS_TRIVIAL && YYLTYPE_IS_TRIVIAL

/* Print *YYLOCP on YYO.  Private, do not rely on its existence. */

YY_ATTRIBUTE_UNUSED
static unsigned
yy_location_print_ (FILE *yyo, YYLTYPE const * const yylocp)
{
  unsigned res = 0;
  int end_col = 0 != yylocp->last_column ? yylocp->last_column - 1 : 0;
  if (0 <= yylocp->first_line)
    {
      res += YYFPRINTF (yyo, "%d", yylocp->first_line);
      if (0 <= yylocp->first_column)
        res += YYFPRINTF (yyo, ".%d", yylocp->first_column);
    }
  if (0 <= yylocp->last_line)
    {
      if (yylocp->first_line < yylocp->last_line)
        {
          res += YYFPRINTF (yyo, "-%d", yylocp->last_line);
          if (0 <= end_col)
            res += YYFPRINTF (yyo, ".%d", end_col);
        }
      else if (0 <= end_col && yylocp->first_column < end_col)
        res += YYFPRINTF (yyo, "-%d", end_col);
    }
  return res;
 }

#  define YY_LOCATION_PRINT(File, Loc)          \
  yy_location_print_ (File, &(Loc))

# else
#  define YY_LOCATION_PRINT(File, Loc) ((void) 0)
# endif
#endif


# define YY_SYMBOL_PRINT(Title, Type, Value, Location)                    \
do {                                                                      \
  if (yydebug)                                                            \
    {                                                                     \
      YYFPRINTF (stderr, "%s ", Title);                                   \
      yy_symbol_print (stderr,                                            \
                  Type, Value, Location); \
      YYFPRINTF (stderr, "\n");                                           \
    }                                                                     \
} while (0)


/*----------------------------------------.
| Print this symbol's value on YYOUTPUT.  |
`----------------------------------------*/

static void
yy_symbol_value_print (FILE *yyoutput, int yytype, YYSTYPE const * const yyvaluep, YYLTYPE const * const yylocationp)
{
  FILE *yyo = yyoutput;
  YYUSE (yyo);
  YYUSE (yylocationp);
  if (!yyvaluep)
    return;
# ifdef YYPRINT
  if (yytype < YYNTOKENS)
    YYPRINT (yyoutput, yytoknum[yytype], *yyvaluep);
# endif
  YYUSE (yytype);
}


/*--------------------------------.
| Print this symbol on YYOUTPUT.  |
`--------------------------------*/

static void
yy_symbol_print (FILE *yyoutput, int yytype, YYSTYPE const * const yyvaluep, YYLTYPE const * const yylocationp)
{
  YYFPRINTF (yyoutput, "%s %s (",
             yytype < YYNTOKENS ? "token" : "nterm", yytname[yytype]);

  YY_LOCATION_PRINT (yyoutput, *yylocationp);
  YYFPRINTF (yyoutput, ": ");
  yy_symbol_value_print (yyoutput, yytype, yyvaluep, yylocationp);
  YYFPRINTF (yyoutput, ")");
}

/*------------------------------------------------------------------.
| yy_stack_print -- Print the state stack from its BOTTOM up to its |
| TOP (included).                                                   |
`------------------------------------------------------------------*/

static void
yy_stack_print (yytype_int16 *yybottom, yytype_int16 *yytop)
{
  YYFPRINTF (stderr, "Stack now");
  for (; yybottom <= yytop; yybottom++)
    {
      int yybot = *yybottom;
      YYFPRINTF (stderr, " %d", yybot);
    }
  YYFPRINTF (stderr, "\n");
}

# define YY_STACK_PRINT(Bottom, Top)                            \
do {                                                            \
  if (yydebug)                                                  \
    yy_stack_print ((Bottom), (Top));                           \
} while (0)


/*------------------------------------------------.
| Report that the YYRULE is going to be reduced.  |
`------------------------------------------------*/

static void
yy_reduce_print (yytype_int16 *yyssp, YYSTYPE *yyvsp, YYLTYPE *yylsp, int yyrule)
{
  unsigned long int yylno = yyrline[yyrule];
  int yynrhs = yyr2[yyrule];
  int yyi;
  YYFPRINTF (stderr, "Reducing stack by rule %d (line %lu):\n",
             yyrule - 1, yylno);
  /* The symbols being reduced.  */
  for (yyi = 0; yyi < yynrhs; yyi++)
    {
      YYFPRINTF (stderr, "   $%d = ", yyi + 1);
      yy_symbol_print (stderr,
                       yystos[yyssp[yyi + 1 - yynrhs]],
                       &(yyvsp[(yyi + 1) - (yynrhs)])
                       , &(yylsp[(yyi + 1) - (yynrhs)])                       );
      YYFPRINTF (stderr, "\n");
    }
}

# define YY_REDUCE_PRINT(Rule)          \
do {                                    \
  if (yydebug)                          \
    yy_reduce_print (yyssp, yyvsp, yylsp, Rule); \
} while (0)

/* Nonzero means print parse trace.  It is left uninitialized so that
   multiple parsers can coexist.  */
int yydebug;
#else /* !YYDEBUG */
# define YYDPRINTF(Args)
# define YY_SYMBOL_PRINT(Title, Type, Value, Location)
# define YY_STACK_PRINT(Bottom, Top)
# define YY_REDUCE_PRINT(Rule)
#endif /* !YYDEBUG */


/* YYINITDEPTH -- initial size of the parser's stacks.  */
#ifndef YYINITDEPTH
# define YYINITDEPTH 200
#endif

/* YYMAXDEPTH -- maximum size the stacks can grow to (effective only
   if the built-in stack extension method is used).

   Do not make this value too large; the results are undefined if
   YYSTACK_ALLOC_MAXIMUM < YYSTACK_BYTES (YYMAXDEPTH)
   evaluated with infinite-precision integer arithmetic.  */

#ifndef YYMAXDEPTH
# define YYMAXDEPTH 10000
#endif


#if YYERROR_VERBOSE

# ifndef yystrlen
#  if defined __GLIBC__ && defined _STRING_H
#   define yystrlen strlen
#  else
/* Return the length of YYSTR.  */
static YYSIZE_T
yystrlen (const char *yystr)
{
  YYSIZE_T yylen;
  for (yylen = 0; yystr[yylen]; yylen++)
    continue;
  return yylen;
}
#  endif
# endif

# ifndef yystpcpy
#  if defined __GLIBC__ && defined _STRING_H && defined _GNU_SOURCE
#   define yystpcpy stpcpy
#  else
/* Copy YYSRC to YYDEST, returning the address of the terminating '\0' in
   YYDEST.  */
static char *
yystpcpy (char *yydest, const char *yysrc)
{
  char *yyd = yydest;
  const char *yys = yysrc;

  while ((*yyd++ = *yys++) != '\0')
    continue;

  return yyd - 1;
}
#  endif
# endif

# ifndef yytnamerr
/* Copy to YYRES the contents of YYSTR after stripping away unnecessary
   quotes and backslashes, so that it's suitable for yyerror.  The
   heuristic is that double-quoting is unnecessary unless the string
   contains an apostrophe, a comma, or backslash (other than
   backslash-backslash).  YYSTR is taken from yytname.  If YYRES is
   null, do not copy; instead, return the length of what the result
   would have been.  */
static YYSIZE_T
yytnamerr (char *yyres, const char *yystr)
{
  if (*yystr == '"')
    {
      YYSIZE_T yyn = 0;
      char const *yyp = yystr;

      for (;;)
        switch (*++yyp)
          {
          case '\'':
          case ',':
            goto do_not_strip_quotes;

          case '\\':
            if (*++yyp != '\\')
              goto do_not_strip_quotes;
            /* Fall through.  */
          default:
            if (yyres)
              yyres[yyn] = *yyp;
            yyn++;
            break;

          case '"':
            if (yyres)
              yyres[yyn] = '\0';
            return yyn;
          }
    do_not_strip_quotes: ;
    }

  if (! yyres)
    return yystrlen (yystr);

  return yystpcpy (yyres, yystr) - yyres;
}
# endif

/* Copy into *YYMSG, which is of size *YYMSG_ALLOC, an error message
   about the unexpected token YYTOKEN for the state stack whose top is
   YYSSP.

   Return 0 if *YYMSG was successfully written.  Return 1 if *YYMSG is
   not large enough to hold the message.  In that case, also set
   *YYMSG_ALLOC to the required number of bytes.  Return 2 if the
   required number of bytes is too large to store.  */
static int
yysyntax_error (YYSIZE_T *yymsg_alloc, char **yymsg,
                yytype_int16 *yyssp, int yytoken)
{
  YYSIZE_T yysize0 = yytnamerr (YY_NULLPTR, yytname[yytoken]);
  YYSIZE_T yysize = yysize0;
  enum { YYERROR_VERBOSE_ARGS_MAXIMUM = 5 };
  /* Internationalized format string. */
  const char *yyformat = YY_NULLPTR;
  /* Arguments of yyformat. */
  char const *yyarg[YYERROR_VERBOSE_ARGS_MAXIMUM];
  /* Number of reported tokens (one for the "unexpected", one per
     "expected"). */
  int yycount = 0;

  /* There are many possibilities here to consider:
     - If this state is a consistent state with a default action, then
       the only way this function was invoked is if the default action
       is an error action.  In that case, don't check for expected
       tokens because there are none.
     - The only way there can be no lookahead present (in yychar) is if
       this state is a consistent state with a default action.  Thus,
       detecting the absence of a lookahead is sufficient to determine
       that there is no unexpected or expected token to report.  In that
       case, just report a simple "syntax error".
     - Don't assume there isn't a lookahead just because this state is a
       consistent state with a default action.  There might have been a
       previous inconsistent state, consistent state with a non-default
       action, or user semantic action that manipulated yychar.
     - Of course, the expected token list depends on states to have
       correct lookahead information, and it depends on the parser not
       to perform extra reductions after fetching a lookahead from the
       scanner and before detecting a syntax error.  Thus, state merging
       (from LALR or IELR) and default reductions corrupt the expected
       token list.  However, the list is correct for canonical LR with
       one exception: it will still contain any token that will not be
       accepted due to an error action in a later state.
  */
  if (yytoken != YYEMPTY)
    {
      int yyn = yypact[*yyssp];
      yyarg[yycount++] = yytname[yytoken];
      if (!yypact_value_is_default (yyn))
        {
          /* Start YYX at -YYN if negative to avoid negative indexes in
             YYCHECK.  In other words, skip the first -YYN actions for
             this state because they are default actions.  */
          int yyxbegin = yyn < 0 ? -yyn : 0;
          /* Stay within bounds of both yycheck and yytname.  */
          int yychecklim = YYLAST - yyn + 1;
          int yyxend = yychecklim < YYNTOKENS ? yychecklim : YYNTOKENS;
          int yyx;

          for (yyx = yyxbegin; yyx < yyxend; ++yyx)
            if (yycheck[yyx + yyn] == yyx && yyx != YYTERROR
                && !yytable_value_is_error (yytable[yyx + yyn]))
              {
                if (yycount == YYERROR_VERBOSE_ARGS_MAXIMUM)
                  {
                    yycount = 1;
                    yysize = yysize0;
                    break;
                  }
                yyarg[yycount++] = yytname[yyx];
                {
                  YYSIZE_T yysize1 = yysize + yytnamerr (YY_NULLPTR, yytname[yyx]);
                  if (! (yysize <= yysize1
                         && yysize1 <= YYSTACK_ALLOC_MAXIMUM))
                    return 2;
                  yysize = yysize1;
                }
              }
        }
    }

  switch (yycount)
    {
# define YYCASE_(N, S)                      \
      case N:                               \
        yyformat = S;                       \
      break
      YYCASE_(0, YY_("syntax error"));
      YYCASE_(1, YY_("syntax error, unexpected %s"));
      YYCASE_(2, YY_("syntax error, unexpected %s, expecting %s"));
      YYCASE_(3, YY_("syntax error, unexpected %s, expecting %s or %s"));
      YYCASE_(4, YY_("syntax error, unexpected %s, expecting %s or %s or %s"));
      YYCASE_(5, YY_("syntax error, unexpected %s, expecting %s or %s or %s or %s"));
# undef YYCASE_
    }

  {
    YYSIZE_T yysize1 = yysize + yystrlen (yyformat);
    if (! (yysize <= yysize1 && yysize1 <= YYSTACK_ALLOC_MAXIMUM))
      return 2;
    yysize = yysize1;
  }

  if (*yymsg_alloc < yysize)
    {
      *yymsg_alloc = 2 * yysize;
      if (! (yysize <= *yymsg_alloc
             && *yymsg_alloc <= YYSTACK_ALLOC_MAXIMUM))
        *yymsg_alloc = YYSTACK_ALLOC_MAXIMUM;
      return 1;
    }

  /* Avoid sprintf, as that infringes on the user's name space.
     Don't have undefined behavior even if the translation
     produced a string with the wrong number of "%s"s.  */
  {
    char *yyp = *yymsg;
    int yyi = 0;
    while ((*yyp = *yyformat) != '\0')
      if (*yyp == '%' && yyformat[1] == 's' && yyi < yycount)
        {
          yyp += yytnamerr (yyp, yyarg[yyi++]);
          yyformat += 2;
        }
      else
        {
          yyp++;
          yyformat++;
        }
  }
  return 0;
}
#endif /* YYERROR_VERBOSE */

/*-----------------------------------------------.
| Release the memory associated to this symbol.  |
`-----------------------------------------------*/

static void
yydestruct (const char *yymsg, int yytype, YYSTYPE *yyvaluep, YYLTYPE *yylocationp)
{
  YYUSE (yyvaluep);
  YYUSE (yylocationp);
  if (!yymsg)
    yymsg = "Deleting";
  YY_SYMBOL_PRINT (yymsg, yytype, yyvaluep, yylocationp);

  YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
  YYUSE (yytype);
  YY_IGNORE_MAYBE_UNINITIALIZED_END
}




/*----------.
| yyparse.  |
`----------*/

int
yyparse (void)
{
/* The lookahead symbol.  */
int yychar;


/* The semantic value of the lookahead symbol.  */
/* Default value used for initialization, for pacifying older GCCs
   or non-GCC compilers.  */
YY_INITIAL_VALUE (static YYSTYPE yyval_default;)
YYSTYPE yylval YY_INITIAL_VALUE (= yyval_default);

/* Location data for the lookahead symbol.  */
static YYLTYPE yyloc_default
# if defined YYLTYPE_IS_TRIVIAL && YYLTYPE_IS_TRIVIAL
  = { 1, 1, 1, 1 }
# endif
;
YYLTYPE yylloc = yyloc_default;

    /* Number of syntax errors so far.  */
    int yynerrs;

    int yystate;
    /* Number of tokens to shift before error messages enabled.  */
    int yyerrstatus;

    /* The stacks and their tools:
       'yyss': related to states.
       'yyvs': related to semantic values.
       'yyls': related to locations.

       Refer to the stacks through separate pointers, to allow yyoverflow
       to reallocate them elsewhere.  */

    /* The state stack.  */
    yytype_int16 yyssa[YYINITDEPTH];
    yytype_int16 *yyss;
    yytype_int16 *yyssp;

    /* The semantic value stack.  */
    YYSTYPE yyvsa[YYINITDEPTH];
    YYSTYPE *yyvs;
    YYSTYPE *yyvsp;

    /* The location stack.  */
    YYLTYPE yylsa[YYINITDEPTH];
    YYLTYPE *yyls;
    YYLTYPE *yylsp;

    /* The locations where the error started and ended.  */
    YYLTYPE yyerror_range[3];

    YYSIZE_T yystacksize;

  int yyn;
  int yyresult;
  /* Lookahead token as an internal (translated) token number.  */
  int yytoken = 0;
  /* The variables used to return semantic value and location from the
     action routines.  */
  YYSTYPE yyval;
  YYLTYPE yyloc;

#if YYERROR_VERBOSE
  /* Buffer for error messages, and its allocated size.  */
  char yymsgbuf[128];
  char *yymsg = yymsgbuf;
  YYSIZE_T yymsg_alloc = sizeof yymsgbuf;
#endif

#define YYPOPSTACK(N)   (yyvsp -= (N), yyssp -= (N), yylsp -= (N))

  /* The number of symbols on the RHS of the reduced rule.
     Keep to zero when no symbol should be popped.  */
  int yylen = 0;

  yyssp = yyss = yyssa;
  yyvsp = yyvs = yyvsa;
  yylsp = yyls = yylsa;
  yystacksize = YYINITDEPTH;

  YYDPRINTF ((stderr, "Starting parse\n"));

  yystate = 0;
  yyerrstatus = 0;
  yynerrs = 0;
  yychar = YYEMPTY; /* Cause a token to be read.  */
  yylsp[0] = yylloc;
  goto yysetstate;

/*------------------------------------------------------------.
| yynewstate -- Push a new state, which is found in yystate.  |
`------------------------------------------------------------*/
 yynewstate:
  /* In all cases, when you get here, the value and location stacks
     have just been pushed.  So pushing a state here evens the stacks.  */
  yyssp++;

 yysetstate:
  *yyssp = yystate;

  if (yyss + yystacksize - 1 <= yyssp)
    {
      /* Get the current used size of the three stacks, in elements.  */
      YYSIZE_T yysize = yyssp - yyss + 1;

#ifdef yyoverflow
      {
        /* Give user a chance to reallocate the stack.  Use copies of
           these so that the &'s don't force the real ones into
           memory.  */
        YYSTYPE *yyvs1 = yyvs;
        yytype_int16 *yyss1 = yyss;
        YYLTYPE *yyls1 = yyls;

        /* Each stack pointer address is followed by the size of the
           data in use in that stack, in bytes.  This used to be a
           conditional around just the two extra args, but that might
           be undefined if yyoverflow is a macro.  */
        yyoverflow (YY_("memory exhausted"),
                    &yyss1, yysize * sizeof (*yyssp),
                    &yyvs1, yysize * sizeof (*yyvsp),
                    &yyls1, yysize * sizeof (*yylsp),
                    &yystacksize);

        yyls = yyls1;
        yyss = yyss1;
        yyvs = yyvs1;
      }
#else /* no yyoverflow */
# ifndef YYSTACK_RELOCATE
      goto yyexhaustedlab;
# else
      /* Extend the stack our own way.  */
      if (YYMAXDEPTH <= yystacksize)
        goto yyexhaustedlab;
      yystacksize *= 2;
      if (YYMAXDEPTH < yystacksize)
        yystacksize = YYMAXDEPTH;

      {
        yytype_int16 *yyss1 = yyss;
        union yyalloc *yyptr =
          (union yyalloc *) YYSTACK_ALLOC (YYSTACK_BYTES (yystacksize));
        if (! yyptr)
          goto yyexhaustedlab;
        YYSTACK_RELOCATE (yyss_alloc, yyss);
        YYSTACK_RELOCATE (yyvs_alloc, yyvs);
        YYSTACK_RELOCATE (yyls_alloc, yyls);
#  undef YYSTACK_RELOCATE
        if (yyss1 != yyssa)
          YYSTACK_FREE (yyss1);
      }
# endif
#endif /* no yyoverflow */

      yyssp = yyss + yysize - 1;
      yyvsp = yyvs + yysize - 1;
      yylsp = yyls + yysize - 1;

      YYDPRINTF ((stderr, "Stack size increased to %lu\n",
                  (unsigned long int) yystacksize));

      if (yyss + yystacksize - 1 <= yyssp)
        YYABORT;
    }

  YYDPRINTF ((stderr, "Entering state %d\n", yystate));

  if (yystate == YYFINAL)
    YYACCEPT;

  goto yybackup;

/*-----------.
| yybackup.  |
`-----------*/
yybackup:

  /* Do appropriate processing given the current state.  Read a
     lookahead token if we need one and don't already have one.  */

  /* First try to decide what to do without reference to lookahead token.  */
  yyn = yypact[yystate];
  if (yypact_value_is_default (yyn))
    goto yydefault;

  /* Not known => get a lookahead token if don't already have one.  */

  /* YYCHAR is either YYEMPTY or YYEOF or a valid lookahead symbol.  */
  if (yychar == YYEMPTY)
    {
      YYDPRINTF ((stderr, "Reading a token: "));
      yychar = yylex (&yylval, &yylloc);
    }

  if (yychar <= YYEOF)
    {
      yychar = yytoken = YYEOF;
      YYDPRINTF ((stderr, "Now at end of input.\n"));
    }
  else
    {
      yytoken = YYTRANSLATE (yychar);
      YY_SYMBOL_PRINT ("Next token is", yytoken, &yylval, &yylloc);
    }

  /* If the proper action on seeing token YYTOKEN is to reduce or to
     detect an error, take that action.  */
  yyn += yytoken;
  if (yyn < 0 || YYLAST < yyn || yycheck[yyn] != yytoken)
    goto yydefault;
  yyn = yytable[yyn];
  if (yyn <= 0)
    {
      if (yytable_value_is_error (yyn))
        goto yyerrlab;
      yyn = -yyn;
      goto yyreduce;
    }

  /* Count tokens shifted since error; after three, turn off error
     status.  */
  if (yyerrstatus)
    yyerrstatus--;

  /* Shift the lookahead token.  */
  YY_SYMBOL_PRINT ("Shifting", yytoken, &yylval, &yylloc);

  /* Discard the shifted token.  */
  yychar = YYEMPTY;

  yystate = yyn;
  YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
  *++yyvsp = yylval;
  YY_IGNORE_MAYBE_UNINITIALIZED_END
  *++yylsp = yylloc;
  goto yynewstate;


/*-----------------------------------------------------------.
| yydefault -- do the default action for the current state.  |
`-----------------------------------------------------------*/
yydefault:
  yyn = yydefact[yystate];
  if (yyn == 0)
    goto yyerrlab;
  goto yyreduce;


/*-----------------------------.
| yyreduce -- Do a reduction.  |
`-----------------------------*/
yyreduce:
  /* yyn is the number of a rule to reduce with.  */
  yylen = yyr2[yyn];

  /* If YYLEN is nonzero, implement the default value of the action:
     '$$ = $1'.

     Otherwise, the following line sets YYVAL to garbage.
     This behavior is undocumented and Bison
     users should not rely upon it.  Assigning to YYVAL
     unconditionally makes the parser a bit smaller, and it avoids a
     GCC warning that YYVAL may be used uninitialized.  */
  yyval = yyvsp[1-yylen];

  /* Default location.  */
  YYLLOC_DEFAULT (yyloc, (yylsp - yylen), yylen);
  YY_REDUCE_PRINT (yyn);
  switch (yyn)
    {
        case 2:
#line 75 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        parse_tree = (yyvsp[-1].sv_node);
        YYACCEPT;
    }
#line 1589 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 3:
#line 80 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        parse_tree = std::make_shared<Help>();
        YYACCEPT;
    }
#line 1598 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 4:
#line 85 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        parse_tree = nullptr;
        YYACCEPT;
    }
#line 1607 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 5:
#line 90 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        parse_tree = nullptr;
        YYACCEPT;
    }
#line 1616 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 11:
#line 106 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<TxnBegin>();
    }
#line 1624 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 12:
#line 110 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<TxnCommit>();
    }
#line 1632 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 13:
#line 114 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<TxnAbort>();
    }
#line 1640 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 14:
#line 118 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<TxnRollback>();
    }
#line 1648 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 15:
#line 125 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<ShowTables>();
    }
#line 1656 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 16:
#line 129 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<ShowIndex>((yyvsp[0].sv_str));
    }
#line 1664 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 17:
#line 136 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<SetStmt>((yyvsp[-2].sv_setKnobType), (yyvsp[0].sv_bool));
    }
#line 1672 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 18:
#line 140 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<SetIsolationLevelStmt>(SV_ISOLATION_SNAPSHOT);
    }
#line 1680 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 19:
#line 144 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<SetIsolationLevelStmt>(SV_ISOLATION_SERIALIZABLE);
    }
#line 1688 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 20:
#line 151 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<CreateTable>((yyvsp[-3].sv_str), (yyvsp[-1].sv_fields));
    }
#line 1696 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 21:
#line 155 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<DropTable>((yyvsp[0].sv_str));
    }
#line 1704 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 22:
#line 159 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<DescTable>((yyvsp[0].sv_str));
    }
#line 1712 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 23:
#line 163 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<CreateIndex>((yyvsp[-3].sv_str), (yyvsp[-1].sv_strs));
    }
#line 1720 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 24:
#line 167 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<DropIndex>((yyvsp[-3].sv_str), (yyvsp[-1].sv_strs));
    }
#line 1728 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 25:
#line 171 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<CreateStaticCheckpoint>();
    }
#line 1736 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 26:
#line 178 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<InsertStmt>((yyvsp[-4].sv_str), (yyvsp[-1].sv_vals));
    }
#line 1744 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 27:
#line 182 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<DeleteStmt>((yyvsp[-1].sv_str), (yyvsp[0].sv_conds));
    }
#line 1752 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 28:
#line 186 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<UpdateStmt>((yyvsp[-3].sv_str), (yyvsp[-1].sv_set_clauses), (yyvsp[0].sv_conds));
    }
#line 1760 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 29:
#line 190 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        // 构建表列表
        std::vector<std::string> tables;
        tables.push_back((yyvsp[-6].sv_table_alias).first);  // 第一个表
        
        // 添加 JOIN 的表
        for (const auto& join_expr : (yyvsp[-5].sv_join_exprs)) {
            tables.push_back(join_expr->right);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>((yyvsp[-8].sv_bounds), tables, (yyvsp[-4].sv_conds), (yyvsp[-3].sv_cols), (yyvsp[-2].sv_havings), (yyvsp[-1].sv_orderbys), (yyvsp[0].sv_int));
        
        // 添加第一个表的别名
        if (!(yyvsp[-6].sv_table_alias).second.empty()) {
            select_stmt->tab_aliases[(yyvsp[-6].sv_table_alias).second] = (yyvsp[-6].sv_table_alias).first;
        }
        
        // 添加 JOIN 表的别名
        for (const auto& join_expr : (yyvsp[-5].sv_join_exprs)) {
            if (!join_expr->right_alias.empty()) {
                select_stmt->tab_aliases[join_expr->right_alias] = join_expr->right;
            }
        }
        
        // 处理 JOIN 子句
        select_stmt->jointree = (yyvsp[-5].sv_join_exprs);
        
        (yyval.sv_node) = select_stmt;
    }
#line 1794 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 30:
#line 220 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        // 逗号分隔多表查询 (FROM t, d)
        std::vector<std::string> tables;
        for (const auto& ta : (yyvsp[-5].sv_table_aliases)) {
            tables.push_back(ta.first);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>((yyvsp[-7].sv_bounds), tables, (yyvsp[-4].sv_conds), (yyvsp[-3].sv_cols), (yyvsp[-2].sv_havings), (yyvsp[-1].sv_orderbys), (yyvsp[0].sv_int));
        
        // 处理别名
        for (const auto& ta : (yyvsp[-5].sv_table_aliases)) {
            if (!ta.second.empty()) {
                select_stmt->tab_aliases[ta.second] = ta.first;
            }
        }
        
        (yyval.sv_node) = select_stmt;
    }
#line 1817 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 31:
#line 239 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        std::vector<std::string> tables;
        tables.push_back((yyvsp[-5].sv_table_alias).first);
        
        for (const auto& join_expr : (yyvsp[-4].sv_join_exprs)) {
            tables.push_back(join_expr->right);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>((yyvsp[-7].sv_bounds), tables, (yyvsp[-3].sv_conds), (yyvsp[-2].sv_cols), (yyvsp[-1].sv_havings), (yyvsp[0].sv_orderbys));
        
        if (!(yyvsp[-5].sv_table_alias).second.empty()) {
            select_stmt->tab_aliases[(yyvsp[-5].sv_table_alias).second] = (yyvsp[-5].sv_table_alias).first;
        }
        
        for (const auto& join_expr : (yyvsp[-4].sv_join_exprs)) {
            if (!join_expr->right_alias.empty()) {
                select_stmt->tab_aliases[join_expr->right_alias] = join_expr->right;
            }
        }
        
        select_stmt->jointree = (yyvsp[-4].sv_join_exprs);
        
        (yyval.sv_node) = std::make_shared<ExplainStmt>(false, select_stmt);
    }
#line 1846 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 32:
#line 264 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        // EXPLAIN SELECT ... FROM t1, t2 WHERE ...（逗号分隔多表）
        std::vector<std::string> tables;
        for (const auto& ta : (yyvsp[-4].sv_table_aliases)) {
            tables.push_back(ta.first);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>((yyvsp[-6].sv_bounds), tables, (yyvsp[-3].sv_conds), (yyvsp[-2].sv_cols), (yyvsp[-1].sv_havings), (yyvsp[0].sv_orderbys));
        
        for (const auto& ta : (yyvsp[-4].sv_table_aliases)) {
            if (!ta.second.empty()) {
                select_stmt->tab_aliases[ta.second] = ta.first;
            }
        }
        
        (yyval.sv_node) = std::make_shared<ExplainStmt>(false, select_stmt);
    }
#line 1868 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 33:
#line 282 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        std::vector<std::string> tables;
        tables.push_back((yyvsp[-5].sv_table_alias).first);
        
        for (const auto& join_expr : (yyvsp[-4].sv_join_exprs)) {
            tables.push_back(join_expr->right);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>((yyvsp[-7].sv_bounds), tables, (yyvsp[-3].sv_conds), (yyvsp[-2].sv_cols), (yyvsp[-1].sv_havings), (yyvsp[0].sv_orderbys));
        
        if (!(yyvsp[-5].sv_table_alias).second.empty()) {
            select_stmt->tab_aliases[(yyvsp[-5].sv_table_alias).second] = (yyvsp[-5].sv_table_alias).first;
        }
        
        for (const auto& join_expr : (yyvsp[-4].sv_join_exprs)) {
            if (!join_expr->right_alias.empty()) {
                select_stmt->tab_aliases[join_expr->right_alias] = join_expr->right;
            }
        }
        
        select_stmt->jointree = (yyvsp[-4].sv_join_exprs);
        
        (yyval.sv_node) = std::make_shared<ExplainStmt>(true, select_stmt);
    }
#line 1897 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 34:
#line 307 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        // EXPLAIN ANALYZE SELECT ... FROM t1, t2 WHERE ...（逗号分隔多表）
        std::vector<std::string> tables;
        for (const auto& ta : (yyvsp[-4].sv_table_aliases)) {
            tables.push_back(ta.first);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>((yyvsp[-6].sv_bounds), tables, (yyvsp[-3].sv_conds), (yyvsp[-2].sv_cols), (yyvsp[-1].sv_havings), (yyvsp[0].sv_orderbys));
        
        for (const auto& ta : (yyvsp[-4].sv_table_aliases)) {
            if (!ta.second.empty()) {
                select_stmt->tab_aliases[ta.second] = ta.first;
            }
        }
        
        (yyval.sv_node) = std::make_shared<ExplainStmt>(true, select_stmt);
    }
#line 1919 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 35:
#line 325 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<UnionStmt>((yyvsp[-4].sv_select_stmts), (yyvsp[0].sv_orderbys));
    }
#line 1927 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 36:
#line 329 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<UnionStmt>((yyvsp[-3].sv_select_stmts), (yyvsp[0].sv_orderbys));
    }
#line 1935 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 37:
#line 336 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_fields) = std::vector<std::shared_ptr<Field>>{(yyvsp[0].sv_field)};
    }
#line 1943 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 38:
#line 340 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_fields).push_back((yyvsp[0].sv_field));
    }
#line 1951 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 39:
#line 347 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_strs) = std::vector<std::string>{(yyvsp[0].sv_str)};
    }
#line 1959 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 40:
#line 351 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_strs).push_back((yyvsp[0].sv_str));
    }
#line 1967 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 41:
#line 358 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_field) = std::make_shared<ColDef>((yyvsp[-1].sv_str), (yyvsp[0].sv_type_len));
    }
#line 1975 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 42:
#line 365 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_type_len) = std::make_shared<TypeLen>(SV_TYPE_INT, sizeof(int));
    }
#line 1983 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 43:
#line 369 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_type_len) = std::make_shared<TypeLen>(SV_TYPE_STRING, (yyvsp[-1].sv_int));
    }
#line 1991 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 44:
#line 373 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_type_len) = std::make_shared<TypeLen>(SV_TYPE_FLOAT, sizeof(float));
    }
#line 1999 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 45:
#line 380 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_vals) = std::vector<std::shared_ptr<Value>>{(yyvsp[0].sv_val)};
    }
#line 2007 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 46:
#line 384 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_vals).push_back((yyvsp[0].sv_val));
    }
#line 2015 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 47:
#line 391 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_val) = std::make_shared<IntLit>((yyvsp[0].sv_int));
    }
#line 2023 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 48:
#line 395 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_val) = std::make_shared<IntLit>(-(yyvsp[0].sv_int));
    }
#line 2031 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 49:
#line 399 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_val) = std::make_shared<FloatLit>((yyvsp[0].sv_float));
    }
#line 2039 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 50:
#line 403 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_val) = std::make_shared<FloatLit>(-(yyvsp[0].sv_float));
    }
#line 2047 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 51:
#line 407 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_val) = std::make_shared<StringLit>((yyvsp[0].sv_str));
    }
#line 2055 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 52:
#line 411 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_val) = std::make_shared<BoolLit>((yyvsp[0].sv_bool));
    }
#line 2063 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 53:
#line 418 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_cond) = std::make_shared<BinaryExpr>((yyvsp[-2].sv_col), (yyvsp[-1].sv_comp_op), (yyvsp[0].sv_expr));
    }
#line 2071 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 54:
#line 424 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    { /* ignore*/ }
#line 2077 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 55:
#line 426 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_conds) = (yyvsp[0].sv_conds);
    }
#line 2085 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 56:
#line 433 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_conds) = std::vector<std::shared_ptr<BinaryExpr>>{(yyvsp[0].sv_cond)};
    }
#line 2093 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 57:
#line 437 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_conds).push_back((yyvsp[0].sv_cond));
    }
#line 2101 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 58:
#line 444 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_col) = std::make_shared<Col>((yyvsp[-2].sv_str), (yyvsp[0].sv_str));
    }
#line 2109 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 59:
#line 448 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_col) = std::make_shared<Col>("", (yyvsp[0].sv_str));
    }
#line 2117 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 60:
#line 455 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_cols) = std::vector<std::shared_ptr<Col>>{(yyvsp[0].sv_col)};
    }
#line 2125 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 61:
#line 459 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_cols).push_back((yyvsp[0].sv_col));
    }
#line 2133 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 62:
#line 466 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_comp_op) = SV_OP_EQ;
    }
#line 2141 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 63:
#line 470 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_comp_op) = SV_OP_LT;
    }
#line 2149 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 64:
#line 474 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_comp_op) = SV_OP_GT;
    }
#line 2157 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 65:
#line 478 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_comp_op) = SV_OP_NE;
    }
#line 2165 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 66:
#line 482 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_comp_op) = SV_OP_LE;
    }
#line 2173 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 67:
#line 486 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_comp_op) = SV_OP_GE;
    }
#line 2181 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 68:
#line 493 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_expr) = std::static_pointer_cast<Expr>((yyvsp[0].sv_val));
    }
#line 2189 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 69:
#line 497 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_expr) = std::static_pointer_cast<Expr>((yyvsp[0].sv_col));
    }
#line 2197 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 70:
#line 504 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_set_clauses) = std::vector<std::shared_ptr<SetClause>>{(yyvsp[0].sv_set_clause)};
    }
#line 2205 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 71:
#line 508 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_set_clauses).push_back((yyvsp[0].sv_set_clause));
    }
#line 2213 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 72:
#line 515 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_set_clause) = std::make_shared<SetClause>((yyvsp[-2].sv_str), (yyvsp[0].sv_val));
    }
#line 2221 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 73:
#line 519 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_set_clause) = std::make_shared<SetClause>((yyvsp[-4].sv_str), (yyvsp[-2].sv_col), SV_ARITH_ADD, (yyvsp[0].sv_val));
    }
#line 2229 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 74:
#line 523 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_set_clause) = std::make_shared<SetClause>((yyvsp[-4].sv_str), (yyvsp[-2].sv_col), SV_ARITH_SUB, (yyvsp[0].sv_val));
    }
#line 2237 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 75:
#line 527 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_set_clause) = std::make_shared<SetClause>((yyvsp[-4].sv_str), (yyvsp[-2].sv_col), SV_ARITH_MUL, (yyvsp[0].sv_val));
    }
#line 2245 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 76:
#line 534 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = (yyvsp[0].sv_str);
    }
#line 2253 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 77:
#line 538 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = "count";
    }
#line 2261 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 78:
#line 542 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = "sum";
    }
#line 2269 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 79:
#line 546 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = "max";
    }
#line 2277 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 80:
#line 550 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = "min";
    }
#line 2285 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 81:
#line 554 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = "avg";
    }
#line 2293 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 82:
#line 558 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = "asc";
    }
#line 2301 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 83:
#line 562 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = "desc";
    }
#line 2309 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 84:
#line 566 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = "group";
    }
#line 2317 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 85:
#line 570 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = "having";
    }
#line 2325 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 86:
#line 574 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = "order";
    }
#line 2333 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 87:
#line 578 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = "by";
    }
#line 2341 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 88:
#line 582 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = "limit";
    }
#line 2349 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 89:
#line 586 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = "";
    }
#line 2357 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 90:
#line 601 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-1].sv_col)), AGG_COL, std::move((yyvsp[0].sv_str)));
    }
#line 2365 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 91:
#line 605 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::make_shared<Col>("", ""), AGG_COUNT, std::move((yyvsp[0].sv_str)));
    }
#line 2373 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 92:
#line 609 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_COUNT, std::move((yyvsp[0].sv_str)));
    }
#line 2381 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 93:
#line 613 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_MAX, std::move((yyvsp[0].sv_str)));
    }
#line 2389 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 94:
#line 617 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_MIN, std::move((yyvsp[0].sv_str)));
    }
#line 2397 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 95:
#line 621 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_SUM, std::move((yyvsp[0].sv_str)));
    }
#line 2405 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 96:
#line 625 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_AVG, std::move((yyvsp[0].sv_str)));
    }
#line 2413 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 97:
#line 632 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_bounds) = {};
    }
#line 2421 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 98:
#line 636 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_bounds) = std::vector<std::shared_ptr<BoundExpr>>{(yyvsp[0].sv_bound)};
    }
#line 2429 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 99:
#line 640 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_bounds).push_back((yyvsp[0].sv_bound));
    }
#line 2437 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 100:
#line 647 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_cols) = std::move((yyvsp[0].sv_cols));
    }
#line 2445 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 101:
#line 651 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_cols) = {};
    }
#line 2453 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 102:
#line 658 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_having) = std::make_shared<HavingExpr>(std::move((yyvsp[-2].sv_bound)), (yyvsp[-1].sv_comp_op), std::move((yyvsp[0].sv_expr)));
    }
#line 2461 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 103:
#line 665 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_havings) = std::vector<std::shared_ptr<HavingExpr>>{(yyvsp[0].sv_having)};
    }
#line 2469 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 104:
#line 669 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_havings).push_back((yyvsp[0].sv_having));
    }
#line 2477 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 105:
#line 673 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_havings) = {};
    }
#line 2485 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 106:
#line 703 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_table_aliases) = std::vector<std::pair<std::string, std::string>>{(yyvsp[0].sv_table_alias)};
    }
#line 2493 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 107:
#line 707 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_table_aliases).push_back((yyvsp[0].sv_table_alias));
    }
#line 2501 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 108:
#line 714 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_table_alias) = std::make_pair((yyvsp[0].sv_str), std::string(""));  // 表名，无别名
    }
#line 2509 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 109:
#line 718 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_table_alias) = std::make_pair((yyvsp[-1].sv_str), (yyvsp[0].sv_str));  // 表名，别名
    }
#line 2517 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 110:
#line 725 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_join_exprs) = std::vector<std::shared_ptr<JoinExpr>>{};
    }
#line 2525 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 111:
#line 729 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_join_exprs).push_back((yyvsp[0].sv_join_expr));
    }
#line 2533 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 112:
#line 736 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        auto join_expr = std::make_shared<JoinExpr>("", (yyvsp[-2].sv_table_alias).first, (yyvsp[0].sv_conds), INNER_JOIN);
        join_expr->right_alias = (yyvsp[-2].sv_table_alias).second;  // 保存右表别名
        (yyval.sv_join_expr) = join_expr;
    }
#line 2543 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 113:
#line 742 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        // JOIN without ON (conditions come from WHERE clause)
        auto join_expr = std::make_shared<JoinExpr>("", (yyvsp[0].sv_table_alias).first, std::vector<std::shared_ptr<BinaryExpr>>{}, INNER_JOIN);
        join_expr->right_alias = (yyvsp[0].sv_table_alias).second;
        (yyval.sv_join_expr) = join_expr;
    }
#line 2554 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 114:
#line 760 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_int) = (yyvsp[0].sv_int);
    }
#line 2562 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 115:
#line 764 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_int) = -1;
    }
#line 2570 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 116:
#line 771 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        std::vector<std::string> tables;
        tables.push_back((yyvsp[-4].sv_table_alias).first);
        
        for (const auto& join_expr : (yyvsp[-3].sv_join_exprs)) {
            tables.push_back(join_expr->right);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>((yyvsp[-6].sv_bounds), tables, (yyvsp[-2].sv_conds), (yyvsp[-1].sv_cols), (yyvsp[0].sv_havings), std::vector<std::shared_ptr<OrderBy>>{});
        
        if (!(yyvsp[-4].sv_table_alias).second.empty()) {
            select_stmt->tab_aliases[(yyvsp[-4].sv_table_alias).second] = (yyvsp[-4].sv_table_alias).first;
        }
        
        for (const auto& join_expr : (yyvsp[-3].sv_join_exprs)) {
            if (!join_expr->right_alias.empty()) {
                select_stmt->tab_aliases[join_expr->right_alias] = join_expr->right;
            }
        }
        
        select_stmt->jointree = (yyvsp[-3].sv_join_exprs);
        
        (yyval.sv_node) = select_stmt;
    }
#line 2599 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 117:
#line 799 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_select_stmts) = std::vector<std::shared_ptr<SelectStmt>>();
        (yyval.sv_select_stmts).push_back(std::dynamic_pointer_cast<SelectStmt>((yyvsp[-2].sv_node)));
        (yyval.sv_select_stmts).push_back(std::dynamic_pointer_cast<SelectStmt>((yyvsp[0].sv_node)));
    }
#line 2609 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 118:
#line 805 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_select_stmts).push_back(std::dynamic_pointer_cast<SelectStmt>((yyvsp[0].sv_node)));
    }
#line 2617 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 119:
#line 812 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    { 
        (yyval.sv_orderby) = std::make_shared<OrderBy>((yyvsp[-1].sv_col), (yyvsp[0].sv_orderby_dir));
    }
#line 2625 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 120:
#line 819 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_orderbys) = std::vector<std::shared_ptr<OrderBy>>{(yyvsp[0].sv_orderby)};
    }
#line 2633 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 121:
#line 823 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_orderbys).push_back((yyvsp[0].sv_orderby));
    }
#line 2641 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 122:
#line 830 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_orderbys) = (yyvsp[0].sv_orderbys);
    }
#line 2649 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 123:
#line 834 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_orderbys) = std::vector<std::shared_ptr<OrderBy>>{};
    }
#line 2657 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 124:
#line 840 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    { (yyval.sv_orderby_dir) = OrderBy_ASC;     }
#line 2663 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 125:
#line 841 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    { (yyval.sv_orderby_dir) = OrderBy_DESC;    }
#line 2669 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 126:
#line 842 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    { (yyval.sv_orderby_dir) = OrderBy_DEFAULT; }
#line 2675 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 127:
#line 846 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    { (yyval.sv_setKnobType) = EnableNestLoop; }
#line 2681 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 128:
#line 847 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    { (yyval.sv_setKnobType) = EnableSortMerge; }
#line 2687 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;


#line 2691 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
      default: break;
    }
  /* User semantic actions sometimes alter yychar, and that requires
     that yytoken be updated with the new translation.  We take the
     approach of translating immediately before every use of yytoken.
     One alternative is translating here after every semantic action,
     but that translation would be missed if the semantic action invokes
     YYABORT, YYACCEPT, or YYERROR immediately after altering yychar or
     if it invokes YYBACKUP.  In the case of YYABORT or YYACCEPT, an
     incorrect destructor might then be invoked immediately.  In the
     case of YYERROR or YYBACKUP, subsequent parser actions might lead
     to an incorrect destructor call or verbose syntax error message
     before the lookahead is translated.  */
  YY_SYMBOL_PRINT ("-> $$ =", yyr1[yyn], &yyval, &yyloc);

  YYPOPSTACK (yylen);
  yylen = 0;
  YY_STACK_PRINT (yyss, yyssp);

  *++yyvsp = yyval;
  *++yylsp = yyloc;

  /* Now 'shift' the result of the reduction.  Determine what state
     that goes to, based on the state we popped back to and the rule
     number reduced by.  */

  yyn = yyr1[yyn];

  yystate = yypgoto[yyn - YYNTOKENS] + *yyssp;
  if (0 <= yystate && yystate <= YYLAST && yycheck[yystate] == *yyssp)
    yystate = yytable[yystate];
  else
    yystate = yydefgoto[yyn - YYNTOKENS];

  goto yynewstate;


/*--------------------------------------.
| yyerrlab -- here on detecting error.  |
`--------------------------------------*/
yyerrlab:
  /* Make sure we have latest lookahead translation.  See comments at
     user semantic actions for why this is necessary.  */
  yytoken = yychar == YYEMPTY ? YYEMPTY : YYTRANSLATE (yychar);

  /* If not already recovering from an error, report this error.  */
  if (!yyerrstatus)
    {
      ++yynerrs;
#if ! YYERROR_VERBOSE
      yyerror (&yylloc, YY_("syntax error"));
#else
# define YYSYNTAX_ERROR yysyntax_error (&yymsg_alloc, &yymsg, \
                                        yyssp, yytoken)
      {
        char const *yymsgp = YY_("syntax error");
        int yysyntax_error_status;
        yysyntax_error_status = YYSYNTAX_ERROR;
        if (yysyntax_error_status == 0)
          yymsgp = yymsg;
        else if (yysyntax_error_status == 1)
          {
            if (yymsg != yymsgbuf)
              YYSTACK_FREE (yymsg);
            yymsg = (char *) YYSTACK_ALLOC (yymsg_alloc);
            if (!yymsg)
              {
                yymsg = yymsgbuf;
                yymsg_alloc = sizeof yymsgbuf;
                yysyntax_error_status = 2;
              }
            else
              {
                yysyntax_error_status = YYSYNTAX_ERROR;
                yymsgp = yymsg;
              }
          }
        yyerror (&yylloc, yymsgp);
        if (yysyntax_error_status == 2)
          goto yyexhaustedlab;
      }
# undef YYSYNTAX_ERROR
#endif
    }

  yyerror_range[1] = yylloc;

  if (yyerrstatus == 3)
    {
      /* If just tried and failed to reuse lookahead token after an
         error, discard it.  */

      if (yychar <= YYEOF)
        {
          /* Return failure if at end of input.  */
          if (yychar == YYEOF)
            YYABORT;
        }
      else
        {
          yydestruct ("Error: discarding",
                      yytoken, &yylval, &yylloc);
          yychar = YYEMPTY;
        }
    }

  /* Else will try to reuse lookahead token after shifting the error
     token.  */
  goto yyerrlab1;


/*---------------------------------------------------.
| yyerrorlab -- error raised explicitly by YYERROR.  |
`---------------------------------------------------*/
yyerrorlab:

  /* Pacify compilers like GCC when the user code never invokes
     YYERROR and the label yyerrorlab therefore never appears in user
     code.  */
  if (/*CONSTCOND*/ 0)
     goto yyerrorlab;

  yyerror_range[1] = yylsp[1-yylen];
  /* Do not reclaim the symbols of the rule whose action triggered
     this YYERROR.  */
  YYPOPSTACK (yylen);
  yylen = 0;
  YY_STACK_PRINT (yyss, yyssp);
  yystate = *yyssp;
  goto yyerrlab1;


/*-------------------------------------------------------------.
| yyerrlab1 -- common code for both syntax error and YYERROR.  |
`-------------------------------------------------------------*/
yyerrlab1:
  yyerrstatus = 3;      /* Each real token shifted decrements this.  */

  for (;;)
    {
      yyn = yypact[yystate];
      if (!yypact_value_is_default (yyn))
        {
          yyn += YYTERROR;
          if (0 <= yyn && yyn <= YYLAST && yycheck[yyn] == YYTERROR)
            {
              yyn = yytable[yyn];
              if (0 < yyn)
                break;
            }
        }

      /* Pop the current state because it cannot handle the error token.  */
      if (yyssp == yyss)
        YYABORT;

      yyerror_range[1] = *yylsp;
      yydestruct ("Error: popping",
                  yystos[yystate], yyvsp, yylsp);
      YYPOPSTACK (1);
      yystate = *yyssp;
      YY_STACK_PRINT (yyss, yyssp);
    }

  YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
  *++yyvsp = yylval;
  YY_IGNORE_MAYBE_UNINITIALIZED_END

  yyerror_range[2] = yylloc;
  /* Using YYLLOC is tempting, but would change the location of
     the lookahead.  YYLOC is available though.  */
  YYLLOC_DEFAULT (yyloc, yyerror_range, 2);
  *++yylsp = yyloc;

  /* Shift the error token.  */
  YY_SYMBOL_PRINT ("Shifting", yystos[yyn], yyvsp, yylsp);

  yystate = yyn;
  goto yynewstate;


/*-------------------------------------.
| yyacceptlab -- YYACCEPT comes here.  |
`-------------------------------------*/
yyacceptlab:
  yyresult = 0;
  goto yyreturn;

/*-----------------------------------.
| yyabortlab -- YYABORT comes here.  |
`-----------------------------------*/
yyabortlab:
  yyresult = 1;
  goto yyreturn;

#if !defined yyoverflow || YYERROR_VERBOSE
/*-------------------------------------------------.
| yyexhaustedlab -- memory exhaustion comes here.  |
`-------------------------------------------------*/
yyexhaustedlab:
  yyerror (&yylloc, YY_("memory exhausted"));
  yyresult = 2;
  /* Fall through.  */
#endif

yyreturn:
  if (yychar != YYEMPTY)
    {
      /* Make sure we have latest lookahead translation.  See comments at
         user semantic actions for why this is necessary.  */
      yytoken = YYTRANSLATE (yychar);
      yydestruct ("Cleanup: discarding lookahead",
                  yytoken, &yylval, &yylloc);
    }
  /* Do not reclaim the symbols of the rule whose action triggered
     this YYABORT or YYACCEPT.  */
  YYPOPSTACK (yylen);
  YY_STACK_PRINT (yyss, yyssp);
  while (yyssp != yyss)
    {
      yydestruct ("Cleanup: popping",
                  yystos[*yyssp], yyvsp, yylsp);
      YYPOPSTACK (1);
    }
#ifndef yyoverflow
  if (yyss != yyssa)
    YYSTACK_FREE (yyss);
#endif
#if YYERROR_VERBOSE
  if (yymsg != yymsgbuf)
    YYSTACK_FREE (yymsg);
#endif
  return yyresult;
}
#line 853 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1906  */

