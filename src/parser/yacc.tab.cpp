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
    LOAD = 310,
    OUTPUT_FILE = 311,
    OFF = 312,
    LEQ = 313,
    NEQ = 314,
    GEQ = 315,
    T_EOF = 316,
    IDENTIFIER = 317,
    VALUE_STRING = 318,
    FILE_PATH = 319,
    VALUE_INT = 320,
    VALUE_FLOAT = 321,
    VALUE_BOOL = 322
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

#line 208 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:358  */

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
#define YYFINAL  58
/* YYLAST -- Last index in YYTABLE.  */
#define YYLAST   280

/* YYNTOKENS -- Number of terminals.  */
#define YYNTOKENS  79
/* YYNNTS -- Number of nonterminals.  */
#define YYNNTS  44
/* YYNRULES -- Number of rules.  */
#define YYNRULES  132
/* YYNSTATES -- Number of states.  */
#define YYNSTATES  286

/* YYTRANSLATE[YYX] -- Symbol number corresponding to YYX as returned
   by yylex, with out-of-bounds checking.  */
#define YYUNDEFTOK  2
#define YYMAXUTOK   322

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
      70,    71,    78,    77,    72,    73,    74,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,    68,
      75,    69,    76,     2,     2,     2,     2,     2,     2,     2,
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
      55,    56,    57,    58,    59,    60,    61,    62,    63,    64,
      65,    66,    67
};

#if YYDEBUG
  /* YYRLINE[YYN] -- Source line where rule number YYN was defined.  */
static const yytype_uint16 yyrline[] =
{
       0,    75,    75,    80,    85,    90,    98,    99,   100,   101,
     102,   103,   107,   114,   118,   122,   126,   133,   137,   144,
     148,   152,   159,   163,   167,   171,   175,   179,   186,   190,
     194,   198,   228,   247,   272,   290,   315,   333,   337,   344,
     348,   355,   359,   366,   373,   377,   381,   388,   392,   399,
     403,   407,   411,   415,   419,   426,   433,   434,   441,   445,
     452,   456,   463,   467,   474,   478,   482,   486,   490,   494,
     501,   505,   512,   516,   523,   527,   531,   535,   542,   546,
     550,   554,   558,   562,   566,   570,   574,   578,   582,   586,
     590,   595,   609,   613,   617,   621,   625,   629,   633,   640,
     644,   648,   655,   660,   666,   673,   677,   682,   711,   715,
     722,   726,   734,   737,   744,   750,   768,   773,   779,   807,
     813,   820,   827,   831,   838,   843,   849,   850,   851,   855,
     856,   859,   861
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
  "LOAD", "OUTPUT_FILE", "OFF", "LEQ", "NEQ", "GEQ", "T_EOF", "IDENTIFIER",
  "VALUE_STRING", "FILE_PATH", "VALUE_INT", "VALUE_FLOAT", "VALUE_BOOL",
  "';'", "'='", "'('", "')'", "','", "'-'", "'.'", "'<'", "'>'", "'+'",
  "'*'", "$accept", "start", "stmt", "loadStmt", "txnStmt", "dbStmt",
  "setStmt", "ddl", "dml", "fieldList", "colNameList", "field", "type",
  "valueList", "value", "condition", "optWhereClause", "whereClause",
  "col", "colList", "op", "expr", "setClauses", "setClause", "asClause",
  "select_item", "select_list", "group_by_clause", "having_clause",
  "having_clauses", "tableRefsSimple", "tableRefSimple", "joinClauses",
  "joinClause", "opt_limit_clause", "selectStmt", "union_list",
  "order_clause", "order_clause_list", "opt_order_clause_list",
  "opt_asc_desc", "set_knob_type", "tbName", "colName", YY_NULLPTR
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
     315,   316,   317,   318,   319,   320,   321,   322,    59,    61,
      40,    41,    44,    45,    46,    60,    62,    43,    42
};
# endif

#define YYPACT_NINF -157

#define yypact_value_is_default(Yystate) \
  (!!((Yystate) == (-157)))

#define YYTABLE_NINF -132

#define yytable_value_is_error(Yytable_value) \
  0

  /* YYPACT[STATE-NUM] -- Index in YYTABLE of the portion describing
     STATE-NUM.  */
static const yytype_int16 yypact[] =
{
     133,    26,    12,    17,   -35,    52,    72,   -35,    47,   178,
    -157,  -157,  -157,  -157,  -157,  -157,    11,    23,  -157,    89,
      30,  -157,  -157,  -157,  -157,  -157,  -157,  -157,    87,   -35,
     -35,  -157,   -35,   -35,  -157,  -157,   -35,   -35,    83,  -157,
    -157,    54,    49,    46,    60,    67,    69,    73,    74,  -157,
      78,  -157,   -11,    95,  -157,   178,   153,   167,  -157,  -157,
     -35,   116,   117,  -157,   123,   184,   179,   135,   147,   137,
     -20,   145,   145,   145,   145,   160,  -157,   -22,    85,   135,
       3,   178,   -35,  -157,   135,   135,   135,   139,   145,  -157,
    -157,    -5,  -157,   141,    61,  -157,   140,   143,   144,   152,
     158,   162,  -157,  -157,  -157,  -157,  -157,  -157,  -157,  -157,
    -157,  -157,  -157,  -157,  -157,   192,     0,   208,   174,  -157,
    -157,   -35,     7,  -157,   -12,  -157,   112,    86,  -157,    88,
     180,  -157,   212,   166,   135,  -157,   165,   189,  -157,    78,
      78,    78,    78,    78,    78,   178,   197,   -28,   -35,   203,
      48,  -157,     0,   208,   -35,  -157,   135,  -157,   181,  -157,
    -157,  -157,   135,  -157,  -157,  -157,  -157,  -157,   113,   110,
    -157,   145,  -157,  -157,  -157,  -157,  -157,  -157,   165,  -157,
    -157,    33,  -157,  -157,  -157,  -157,  -157,  -157,  -157,     8,
     192,   192,    -7,  -157,   233,   204,   -35,   203,  -157,   203,
      48,     0,   208,  -157,   187,  -157,  -157,  -157,  -157,   180,
    -157,  -157,  -157,  -157,   180,   180,   180,   -35,  -157,  -157,
     193,   239,   145,    85,    39,   236,   204,   204,   203,   203,
      48,   194,  -157,  -157,  -157,  -157,  -157,   239,   248,  -157,
    -157,   195,   166,  -157,    85,   218,   145,    39,    39,   204,
     204,   203,  -157,    48,  -157,   145,   145,   165,  -157,   205,
    -157,   212,   218,  -157,    39,    39,   204,   203,    76,  -157,
     196,  -157,  -157,  -157,  -157,  -157,  -157,    39,   204,  -157,
    -157,  -157,   145,  -157,   244,  -157
};

  /* YYDEFACT[STATE-NUM] -- Default reduction number in state STATE-NUM.
     Performed when YYTABLE does not specify something else to do.  Zero
     means the default is an error.  */
static const yytype_uint8 yydefact[] =
{
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       4,     3,    13,    14,    15,    16,     0,     0,     5,     0,
       0,    11,     9,     6,    10,     7,     8,    17,     0,     0,
       0,    27,     0,     0,   131,    24,     0,     0,     0,   129,
     130,     0,     0,     0,     0,     0,     0,     0,   132,    99,
      91,   100,     0,     0,    61,     0,     0,     0,     1,     2,
       0,     0,     0,    23,     0,     0,    56,     0,     0,     0,
       0,     0,     0,     0,     0,     0,    92,     0,     0,     0,
       0,     0,     0,    18,     0,     0,     0,     0,     0,    29,
     132,    56,    72,     0,     0,    19,     0,     0,     0,     0,
       0,     0,    85,    84,    88,    89,    79,    81,    82,    80,
      83,    86,    87,    90,    78,     0,    56,   108,   110,   101,
      60,     0,     0,    12,     0,    39,     0,     0,    41,     0,
       0,    58,    57,     0,     0,    30,     0,     0,    21,    91,
      91,    91,    91,    91,    91,     0,     0,     0,     0,   103,
      56,   111,    56,   108,     0,    22,     0,    44,     0,    46,
      43,    25,     0,    26,    53,    49,    51,    54,     0,     0,
      47,     0,    68,    67,    69,    64,    65,    66,     0,    73,
      74,     0,    20,    93,    94,    95,    96,    97,    98,     0,
       0,     0,     0,   109,     0,   107,     0,   103,   113,   103,
      56,    56,   108,    40,     0,    42,    50,    52,    28,     0,
      59,    70,    71,    55,     0,     0,     0,     0,   119,   120,
       0,   125,     0,     0,   125,   115,   107,   107,   103,   103,
      56,     0,    48,    76,    75,    77,   112,   125,     0,    38,
      62,   102,     0,   105,     0,   117,     0,   125,   125,   107,
     107,   103,    45,    56,    37,     0,     0,     0,   106,     0,
      32,   114,   117,    34,   125,   125,   107,   103,   128,   122,
     124,    63,   104,   116,    31,    33,    36,   125,   107,   127,
     126,   121,     0,    35,   118,   123
};

  /* YYPGOTO[NTERM-NUM].  */
static const yytype_int16 yypgoto[] =
{
    -157,  -157,  -157,  -157,  -157,  -157,  -157,  -157,  -157,  -157,
     185,   119,  -157,  -157,  -121,   101,   -81,    27,   -66,  -157,
      32,    19,  -157,   146,   118,   -77,   -42,  -152,    34,   -95,
     -97,  -110,  -139,  -157,    15,    -6,  -157,    -3,  -157,  -156,
    -157,  -157,    -4,   -33
};

  /* YYDEFGOTO[NTERM-NUM].  */
static const yytype_int16 yydefgoto[] =
{
      -1,    19,    20,    21,    22,    23,    24,    25,    26,   124,
     127,   125,   160,   169,   211,   131,    89,   132,    50,   241,
     178,   213,    91,    92,    76,    51,    52,   195,   243,   224,
     116,   117,   150,   198,   260,   146,   147,   269,   270,   239,
     281,    42,    53,    54
};

  /* YYTABLE[YYPACT[STATE-NUM]] -- What to do in state STATE-NUM.  If
     positive, shift that token.  If negative, reduce the rule whose
     number is the opposite.  If YYTABLE_NINF, syntax error.  */
static const yytype_int16 yytable[] =
{
      35,   119,    77,    38,    97,    98,    99,   100,   101,   170,
     135,   153,    88,    80,   200,   180,   121,    88,    29,   191,
     154,   217,   133,    32,   152,    61,    62,    34,    63,    64,
      27,    55,    65,    66,    93,   149,    30,   220,   193,   122,
      34,    33,    48,   192,   202,   226,   120,   227,   115,    56,
      28,   126,   128,   128,   238,   221,    83,   201,    96,   155,
     156,    78,    36,   230,   244,    88,    31,   134,   245,   197,
     181,   199,   148,   118,   196,    78,   249,   250,   123,    78,
      78,   254,    39,    40,   279,    37,   225,    57,   232,    58,
     280,   262,   263,   233,   234,   235,    41,   253,    59,   266,
      60,    93,    67,   189,    68,   133,   214,   236,   275,   276,
     215,   216,   212,   137,   138,   278,    70,   118,    69,   228,
     229,   283,    75,   126,    43,    44,    45,    46,    47,   205,
      71,   247,   248,   157,   158,   159,     1,    72,     2,    73,
       3,     4,     5,    74,   118,     6,   242,    48,  -131,   251,
     118,     7,     8,     9,   264,   265,   240,   161,   162,   163,
     162,    10,    11,    12,    13,    14,    15,   242,   102,    79,
      16,   277,   267,    81,   103,   104,   105,    82,   206,   207,
     133,   208,   209,   284,   218,   219,    84,    85,    17,   268,
     271,   212,   118,    86,    18,    87,    88,    90,    94,   106,
     107,   108,   109,   110,    95,   111,   112,    48,   113,   130,
     136,   139,   145,   118,   140,   141,   268,    43,    44,    45,
      46,    47,   114,   142,   172,   173,   174,    48,   164,   143,
     165,   166,   167,   144,  -112,   175,   151,   171,   168,   182,
      48,   176,   177,   164,   190,   165,   166,   167,   194,   222,
     223,   204,   231,   168,   238,   237,    49,   183,   184,   185,
     186,   187,   188,   246,   255,   252,   259,   256,   282,   244,
     273,   129,   210,   261,   257,   203,   272,   274,   258,   285,
     179
};

static const yytype_uint16 yycheck[] =
{
       4,    78,    13,     7,    70,    71,    72,    73,    74,   130,
      91,   121,    17,    55,   153,   136,    13,    17,     6,    47,
      13,    13,    88,     6,   121,    29,    30,    62,    32,    33,
       4,    20,    36,    37,    67,   116,    24,    44,   148,    81,
      62,    24,    62,    71,   154,   197,    79,   199,    70,    38,
      24,    84,    85,    86,    15,    62,    60,   154,    78,    71,
      72,    72,    10,   202,    25,    17,    54,    72,   224,   150,
     136,   152,    72,    77,    26,    72,   228,   229,    82,    72,
      72,   237,    35,    36,     8,    13,   196,    64,   209,     0,
      14,   247,   248,   214,   215,   216,    49,   236,    68,   251,
      13,   134,    19,   145,    50,   171,    73,   217,   264,   265,
      77,    78,   178,    52,    53,   267,    70,   121,    69,   200,
     201,   277,    44,   156,    39,    40,    41,    42,    43,   162,
      70,   226,   227,    21,    22,    23,     3,    70,     5,    70,
       7,     8,     9,    70,   148,    12,   223,    62,    74,   230,
     154,    18,    19,    20,   249,   250,   222,    71,    72,    71,
      72,    28,    29,    30,    31,    32,    33,   244,     8,    74,
      37,   266,   253,    20,    14,    15,    16,    10,    65,    66,
     246,    71,    72,   278,   190,   191,    70,    70,    55,   255,
     256,   257,   196,    70,    61,    11,    17,    62,    51,    39,
      40,    41,    42,    43,    67,    45,    46,    62,    48,    70,
      69,    71,    20,   217,    71,    71,   282,    39,    40,    41,
      42,    43,    62,    71,    58,    59,    60,    62,    63,    71,
      65,    66,    67,    71,    26,    69,    62,    25,    73,    50,
      62,    75,    76,    63,    47,    65,    66,    67,    45,    16,
      46,    70,    65,    73,    15,    62,    78,   139,   140,   141,
     142,   143,   144,    27,    16,    71,    48,    72,    72,    25,
      65,    86,   171,   246,   242,   156,   257,   262,   244,   282,
     134
};

  /* YYSTOS[STATE-NUM] -- The (internal number of the) accessing
     symbol of state STATE-NUM.  */
static const yytype_uint8 yystos[] =
{
       0,     3,     5,     7,     8,     9,    12,    18,    19,    20,
      28,    29,    30,    31,    32,    33,    37,    55,    61,    80,
      81,    82,    83,    84,    85,    86,    87,     4,    24,     6,
      24,    54,     6,    24,    62,   121,    10,    13,   121,    35,
      36,    49,   120,    39,    40,    41,    42,    43,    62,    78,
      97,   104,   105,   121,   122,    20,    38,    64,     0,    68,
      13,   121,   121,   121,   121,   121,   121,    19,    50,    69,
      70,    70,    70,    70,    70,    44,   103,    13,    72,    74,
     105,    20,    10,   121,    70,    70,    70,    11,    17,    95,
      62,   101,   102,   122,    51,    67,    78,    97,    97,    97,
      97,    97,     8,    14,    15,    16,    39,    40,    41,    42,
      43,    45,    46,    48,    62,    70,   109,   110,   121,   104,
     122,    13,   105,   121,    88,    90,   122,    89,   122,    89,
      70,    94,    96,    97,    72,    95,    69,    52,    53,    71,
      71,    71,    71,    71,    71,    20,   114,   115,    72,    95,
     111,    62,   109,   110,    13,    71,    72,    21,    22,    23,
      91,    71,    72,    71,    63,    65,    66,    67,    73,    92,
      93,    25,    58,    59,    60,    69,    75,    76,    99,   102,
      93,    97,    50,   103,   103,   103,   103,   103,   103,   105,
      47,    47,    71,   110,    45,   106,    26,    95,   112,    95,
     111,   109,   110,    90,    70,   122,    65,    66,    71,    72,
      94,    93,    97,   100,    73,    77,    78,    13,   114,   114,
      44,    62,    16,    46,   108,   110,   106,   106,    95,    95,
     111,    65,    93,    93,    93,    93,   110,    62,    15,   118,
      97,    98,   104,   107,    25,   118,    27,   108,   108,   106,
     106,    95,    71,   111,   118,    16,    72,    99,   107,    48,
     113,    96,   118,   118,   108,   108,   106,    95,    97,   116,
     117,    97,   100,    65,   113,   118,   118,   108,   106,     8,
      14,   119,    72,   118,   108,   116
};

  /* YYR1[YYN] -- Symbol number of symbol that rule YYN derives.  */
static const yytype_uint8 yyr1[] =
{
       0,    79,    80,    80,    80,    80,    81,    81,    81,    81,
      81,    81,    82,    83,    83,    83,    83,    84,    84,    85,
      85,    85,    86,    86,    86,    86,    86,    86,    87,    87,
      87,    87,    87,    87,    87,    87,    87,    87,    87,    88,
      88,    89,    89,    90,    91,    91,    91,    92,    92,    93,
      93,    93,    93,    93,    93,    94,    95,    95,    96,    96,
      97,    97,    98,    98,    99,    99,    99,    99,    99,    99,
     100,   100,   101,   101,   102,   102,   102,   102,   103,   103,
     103,   103,   103,   103,   103,   103,   103,   103,   103,   103,
     103,   103,   104,   104,   104,   104,   104,   104,   104,   105,
     105,   105,   106,   106,   107,   108,   108,   108,   109,   109,
     110,   110,   111,   111,   112,   112,   113,   113,   114,   115,
     115,   116,   117,   117,   118,   118,   119,   119,   119,   120,
     120,   121,   122
};

  /* YYR2[YYN] -- Number of symbols on the right hand side of rule YYN.  */
static const yytype_uint8 yyr2[] =
{
       0,     2,     2,     1,     1,     1,     1,     1,     1,     1,
       1,     1,     4,     1,     1,     1,     1,     2,     4,     4,
       6,     5,     6,     3,     2,     6,     6,     2,     7,     4,
       5,    10,     9,    10,     9,    11,    10,     9,     8,     1,
       3,     1,     3,     2,     1,     4,     1,     1,     3,     1,
       2,     1,     2,     1,     1,     3,     0,     2,     1,     3,
       3,     1,     1,     3,     1,     1,     1,     1,     1,     1,
       1,     1,     1,     3,     3,     5,     5,     5,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     0,     2,     5,     5,     5,     5,     5,     5,     1,
       1,     3,     3,     0,     3,     2,     3,     0,     1,     3,
       1,     2,     0,     2,     4,     2,     2,     0,     8,     3,
       3,     2,     1,     3,     3,     0,     1,     1,     0,     1,
       1,     1,     1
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
#line 76 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        parse_tree = (yyvsp[-1].sv_node);
        YYACCEPT;
    }
#line 1596 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 3:
#line 81 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        parse_tree = std::make_shared<Help>();
        YYACCEPT;
    }
#line 1605 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 4:
#line 86 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        parse_tree = nullptr;
        YYACCEPT;
    }
#line 1614 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 5:
#line 91 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        parse_tree = nullptr;
        YYACCEPT;
    }
#line 1623 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 12:
#line 108 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<LoadStmt>((yyvsp[-2].sv_str), (yyvsp[0].sv_str));
    }
#line 1631 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 13:
#line 115 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<TxnBegin>();
    }
#line 1639 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 14:
#line 119 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<TxnCommit>();
    }
#line 1647 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 15:
#line 123 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<TxnAbort>();
    }
#line 1655 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 16:
#line 127 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<TxnRollback>();
    }
#line 1663 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 17:
#line 134 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<ShowTables>();
    }
#line 1671 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 18:
#line 138 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<ShowIndex>((yyvsp[0].sv_str));
    }
#line 1679 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 19:
#line 145 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<SetStmt>((yyvsp[-2].sv_setKnobType), (yyvsp[0].sv_bool));
    }
#line 1687 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 20:
#line 149 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<SetIsolationLevelStmt>(SV_ISOLATION_SNAPSHOT);
    }
#line 1695 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 21:
#line 153 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<SetIsolationLevelStmt>(SV_ISOLATION_SERIALIZABLE);
    }
#line 1703 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 22:
#line 160 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<CreateTable>((yyvsp[-3].sv_str), (yyvsp[-1].sv_fields));
    }
#line 1711 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 23:
#line 164 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<DropTable>((yyvsp[0].sv_str));
    }
#line 1719 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 24:
#line 168 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<DescTable>((yyvsp[0].sv_str));
    }
#line 1727 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 25:
#line 172 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<CreateIndex>((yyvsp[-3].sv_str), (yyvsp[-1].sv_strs));
    }
#line 1735 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 26:
#line 176 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<DropIndex>((yyvsp[-3].sv_str), (yyvsp[-1].sv_strs));
    }
#line 1743 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 27:
#line 180 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<CreateStaticCheckpoint>();
    }
#line 1751 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 28:
#line 187 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<InsertStmt>((yyvsp[-4].sv_str), (yyvsp[-1].sv_vals));
    }
#line 1759 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 29:
#line 191 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<DeleteStmt>((yyvsp[-1].sv_str), (yyvsp[0].sv_conds));
    }
#line 1767 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 30:
#line 195 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<UpdateStmt>((yyvsp[-3].sv_str), (yyvsp[-1].sv_set_clauses), (yyvsp[0].sv_conds));
    }
#line 1775 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 31:
#line 199 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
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
#line 1809 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 32:
#line 229 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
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
#line 1832 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 33:
#line 248 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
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
#line 1861 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 34:
#line 273 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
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
#line 1883 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 35:
#line 291 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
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
#line 1912 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 36:
#line 316 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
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
#line 1934 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 37:
#line 334 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<UnionStmt>((yyvsp[-4].sv_select_stmts), (yyvsp[0].sv_orderbys));
    }
#line 1942 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 38:
#line 338 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_node) = std::make_shared<UnionStmt>((yyvsp[-3].sv_select_stmts), (yyvsp[0].sv_orderbys));
    }
#line 1950 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 39:
#line 345 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_fields) = std::vector<std::shared_ptr<Field>>{(yyvsp[0].sv_field)};
    }
#line 1958 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 40:
#line 349 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_fields).push_back((yyvsp[0].sv_field));
    }
#line 1966 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 41:
#line 356 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_strs) = std::vector<std::string>{(yyvsp[0].sv_str)};
    }
#line 1974 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 42:
#line 360 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_strs).push_back((yyvsp[0].sv_str));
    }
#line 1982 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 43:
#line 367 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_field) = std::make_shared<ColDef>((yyvsp[-1].sv_str), (yyvsp[0].sv_type_len));
    }
#line 1990 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 44:
#line 374 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_type_len) = std::make_shared<TypeLen>(SV_TYPE_INT, sizeof(int));
    }
#line 1998 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 45:
#line 378 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_type_len) = std::make_shared<TypeLen>(SV_TYPE_STRING, (yyvsp[-1].sv_int));
    }
#line 2006 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 46:
#line 382 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_type_len) = std::make_shared<TypeLen>(SV_TYPE_FLOAT, sizeof(float));
    }
#line 2014 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 47:
#line 389 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_vals) = std::vector<std::shared_ptr<Value>>{(yyvsp[0].sv_val)};
    }
#line 2022 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 48:
#line 393 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_vals).push_back((yyvsp[0].sv_val));
    }
#line 2030 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 49:
#line 400 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_val) = std::make_shared<IntLit>((yyvsp[0].sv_int));
    }
#line 2038 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 50:
#line 404 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_val) = std::make_shared<IntLit>(-(yyvsp[0].sv_int));
    }
#line 2046 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 51:
#line 408 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_val) = std::make_shared<FloatLit>((yyvsp[0].sv_float));
    }
#line 2054 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 52:
#line 412 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_val) = std::make_shared<FloatLit>(-(yyvsp[0].sv_float));
    }
#line 2062 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 53:
#line 416 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_val) = std::make_shared<StringLit>((yyvsp[0].sv_str));
    }
#line 2070 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 54:
#line 420 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_val) = std::make_shared<BoolLit>((yyvsp[0].sv_bool));
    }
#line 2078 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 55:
#line 427 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_cond) = std::make_shared<BinaryExpr>((yyvsp[-2].sv_col), (yyvsp[-1].sv_comp_op), (yyvsp[0].sv_expr));
    }
#line 2086 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 56:
#line 433 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    { /* ignore*/ }
#line 2092 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 57:
#line 435 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_conds) = (yyvsp[0].sv_conds);
    }
#line 2100 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 58:
#line 442 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_conds) = std::vector<std::shared_ptr<BinaryExpr>>{(yyvsp[0].sv_cond)};
    }
#line 2108 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 59:
#line 446 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_conds).push_back((yyvsp[0].sv_cond));
    }
#line 2116 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 60:
#line 453 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_col) = std::make_shared<Col>((yyvsp[-2].sv_str), (yyvsp[0].sv_str));
    }
#line 2124 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 61:
#line 457 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_col) = std::make_shared<Col>("", (yyvsp[0].sv_str));
    }
#line 2132 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 62:
#line 464 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_cols) = std::vector<std::shared_ptr<Col>>{(yyvsp[0].sv_col)};
    }
#line 2140 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 63:
#line 468 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_cols).push_back((yyvsp[0].sv_col));
    }
#line 2148 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 64:
#line 475 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_comp_op) = SV_OP_EQ;
    }
#line 2156 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 65:
#line 479 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_comp_op) = SV_OP_LT;
    }
#line 2164 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 66:
#line 483 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_comp_op) = SV_OP_GT;
    }
#line 2172 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 67:
#line 487 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_comp_op) = SV_OP_NE;
    }
#line 2180 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 68:
#line 491 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_comp_op) = SV_OP_LE;
    }
#line 2188 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 69:
#line 495 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_comp_op) = SV_OP_GE;
    }
#line 2196 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 70:
#line 502 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_expr) = std::static_pointer_cast<Expr>((yyvsp[0].sv_val));
    }
#line 2204 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 71:
#line 506 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_expr) = std::static_pointer_cast<Expr>((yyvsp[0].sv_col));
    }
#line 2212 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 72:
#line 513 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_set_clauses) = std::vector<std::shared_ptr<SetClause>>{(yyvsp[0].sv_set_clause)};
    }
#line 2220 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 73:
#line 517 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_set_clauses).push_back((yyvsp[0].sv_set_clause));
    }
#line 2228 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 74:
#line 524 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_set_clause) = std::make_shared<SetClause>((yyvsp[-2].sv_str), (yyvsp[0].sv_val));
    }
#line 2236 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 75:
#line 528 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_set_clause) = std::make_shared<SetClause>((yyvsp[-4].sv_str), (yyvsp[-2].sv_col), SV_ARITH_ADD, (yyvsp[0].sv_val));
    }
#line 2244 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 76:
#line 532 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_set_clause) = std::make_shared<SetClause>((yyvsp[-4].sv_str), (yyvsp[-2].sv_col), SV_ARITH_SUB, (yyvsp[0].sv_val));
    }
#line 2252 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 77:
#line 536 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_set_clause) = std::make_shared<SetClause>((yyvsp[-4].sv_str), (yyvsp[-2].sv_col), SV_ARITH_MUL, (yyvsp[0].sv_val));
    }
#line 2260 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 78:
#line 543 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = (yyvsp[0].sv_str);
    }
#line 2268 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 79:
#line 547 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = "count";
    }
#line 2276 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 80:
#line 551 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = "sum";
    }
#line 2284 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 81:
#line 555 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = "max";
    }
#line 2292 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 82:
#line 559 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = "min";
    }
#line 2300 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 83:
#line 563 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = "avg";
    }
#line 2308 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 84:
#line 567 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = "asc";
    }
#line 2316 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 85:
#line 571 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = "desc";
    }
#line 2324 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 86:
#line 575 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = "group";
    }
#line 2332 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 87:
#line 579 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = "having";
    }
#line 2340 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 88:
#line 583 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = "order";
    }
#line 2348 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 89:
#line 587 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = "by";
    }
#line 2356 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 90:
#line 591 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = "limit";
    }
#line 2364 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 91:
#line 595 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_str) = "";
    }
#line 2372 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 92:
#line 610 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-1].sv_col)), AGG_COL, std::move((yyvsp[0].sv_str)));
    }
#line 2380 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 93:
#line 614 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::make_shared<Col>("", ""), AGG_COUNT, std::move((yyvsp[0].sv_str)));
    }
#line 2388 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 94:
#line 618 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_COUNT, std::move((yyvsp[0].sv_str)));
    }
#line 2396 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 95:
#line 622 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_MAX, std::move((yyvsp[0].sv_str)));
    }
#line 2404 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 96:
#line 626 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_MIN, std::move((yyvsp[0].sv_str)));
    }
#line 2412 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 97:
#line 630 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_SUM, std::move((yyvsp[0].sv_str)));
    }
#line 2420 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 98:
#line 634 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_AVG, std::move((yyvsp[0].sv_str)));
    }
#line 2428 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 99:
#line 641 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_bounds) = {};
    }
#line 2436 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 100:
#line 645 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_bounds) = std::vector<std::shared_ptr<BoundExpr>>{(yyvsp[0].sv_bound)};
    }
#line 2444 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 101:
#line 649 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_bounds).push_back((yyvsp[0].sv_bound));
    }
#line 2452 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 102:
#line 656 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_cols) = std::move((yyvsp[0].sv_cols));
    }
#line 2460 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 103:
#line 660 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_cols) = {};
    }
#line 2468 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 104:
#line 667 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_having) = std::make_shared<HavingExpr>(std::move((yyvsp[-2].sv_bound)), (yyvsp[-1].sv_comp_op), std::move((yyvsp[0].sv_expr)));
    }
#line 2476 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 105:
#line 674 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_havings) = std::vector<std::shared_ptr<HavingExpr>>{(yyvsp[0].sv_having)};
    }
#line 2484 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 106:
#line 678 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_havings).push_back((yyvsp[0].sv_having));
    }
#line 2492 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 107:
#line 682 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_havings) = {};
    }
#line 2500 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 108:
#line 712 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_table_aliases) = std::vector<std::pair<std::string, std::string>>{(yyvsp[0].sv_table_alias)};
    }
#line 2508 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 109:
#line 716 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_table_aliases).push_back((yyvsp[0].sv_table_alias));
    }
#line 2516 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 110:
#line 723 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_table_alias) = std::make_pair((yyvsp[0].sv_str), std::string(""));  // 表名，无别名
    }
#line 2524 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 111:
#line 727 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_table_alias) = std::make_pair((yyvsp[-1].sv_str), (yyvsp[0].sv_str));  // 表名，别名
    }
#line 2532 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 112:
#line 734 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_join_exprs) = std::vector<std::shared_ptr<JoinExpr>>{};
    }
#line 2540 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 113:
#line 738 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_join_exprs).push_back((yyvsp[0].sv_join_expr));
    }
#line 2548 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 114:
#line 745 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        auto join_expr = std::make_shared<JoinExpr>("", (yyvsp[-2].sv_table_alias).first, (yyvsp[0].sv_conds), INNER_JOIN);
        join_expr->right_alias = (yyvsp[-2].sv_table_alias).second;  // 保存右表别名
        (yyval.sv_join_expr) = join_expr;
    }
#line 2558 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 115:
#line 751 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        // JOIN without ON (conditions come from WHERE clause)
        auto join_expr = std::make_shared<JoinExpr>("", (yyvsp[0].sv_table_alias).first, std::vector<std::shared_ptr<BinaryExpr>>{}, INNER_JOIN);
        join_expr->right_alias = (yyvsp[0].sv_table_alias).second;
        (yyval.sv_join_expr) = join_expr;
    }
#line 2569 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 116:
#line 769 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_int) = (yyvsp[0].sv_int);
    }
#line 2577 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 117:
#line 773 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_int) = -1;
    }
#line 2585 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 118:
#line 780 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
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
#line 2614 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 119:
#line 808 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_select_stmts) = std::vector<std::shared_ptr<SelectStmt>>();
        (yyval.sv_select_stmts).push_back(std::dynamic_pointer_cast<SelectStmt>((yyvsp[-2].sv_node)));
        (yyval.sv_select_stmts).push_back(std::dynamic_pointer_cast<SelectStmt>((yyvsp[0].sv_node)));
    }
#line 2624 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 120:
#line 814 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_select_stmts).push_back(std::dynamic_pointer_cast<SelectStmt>((yyvsp[0].sv_node)));
    }
#line 2632 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 121:
#line 821 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    { 
        (yyval.sv_orderby) = std::make_shared<OrderBy>((yyvsp[-1].sv_col), (yyvsp[0].sv_orderby_dir));
    }
#line 2640 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 122:
#line 828 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_orderbys) = std::vector<std::shared_ptr<OrderBy>>{(yyvsp[0].sv_orderby)};
    }
#line 2648 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 123:
#line 832 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_orderbys).push_back((yyvsp[0].sv_orderby));
    }
#line 2656 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 124:
#line 839 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_orderbys) = (yyvsp[0].sv_orderbys);
    }
#line 2664 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 125:
#line 843 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    {
        (yyval.sv_orderbys) = std::vector<std::shared_ptr<OrderBy>>{};
    }
#line 2672 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 126:
#line 849 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    { (yyval.sv_orderby_dir) = OrderBy_ASC;     }
#line 2678 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 127:
#line 850 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    { (yyval.sv_orderby_dir) = OrderBy_DESC;    }
#line 2684 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 128:
#line 851 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    { (yyval.sv_orderby_dir) = OrderBy_DEFAULT; }
#line 2690 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 129:
#line 855 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    { (yyval.sv_setKnobType) = EnableNestLoop; }
#line 2696 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;

  case 130:
#line 856 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1646  */
    { (yyval.sv_setKnobType) = EnableSortMerge; }
#line 2702 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
    break;


#line 2706 "/workspace/db2026-main/rmdb/src/parser/yacc.tab.cpp" /* yacc.c:1646  */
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
#line 862 "/workspace/db2026-main/rmdb/src/parser/yacc.y" /* yacc.c:1906  */

