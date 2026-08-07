/* A Bison parser, made by GNU Bison 3.8.2.  */

/* Bison implementation for Yacc-like parsers in C

   Copyright (C) 1984, 1989-1990, 2000-2015, 2018-2021 Free Software Foundation,
   Inc.

   This program is free software: you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation, either version 3 of the License, or
   (at your option) any later version.

   This program is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.

   You should have received a copy of the GNU General Public License
   along with this program.  If not, see <https://www.gnu.org/licenses/>.  */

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

/* DO NOT RELY ON FEATURES THAT ARE NOT DOCUMENTED in the manual,
   especially those whose name start with YY_ or yy_.  They are
   private implementation details that can be changed or removed.  */

/* All symbols defined below should begin with yy or YY, to avoid
   infringing on user name space.  This should be done even for local
   variables, as they might otherwise be expanded by user macros.
   There are some unavoidable exceptions within include files to
   define necessary library symbols; they are noted "INFRINGES ON
   USER NAME SPACE" below.  */

/* Identify Bison output, and Bison version.  */
#define YYBISON 30802

/* Bison version string.  */
#define YYBISON_VERSION "3.8.2"

/* Skeleton name.  */
#define YYSKELETON_NAME "yacc.c"

/* Pure parsers.  */
#define YYPURE 2

/* Push parsers.  */
#define YYPUSH 0

/* Pull parsers.  */
#define YYPULL 1




/* First part of user prologue.  */
#line 1 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"

#include "ast.h"
#include "yacc.tab.h"
#include <iostream>
#include <memory>

int yylex(YYSTYPE *yylval, YYLTYPE *yylloc);

void yyerror(YYLTYPE *locp, const char* s) {
    std::cerr << "Parser Error at line " << locp->first_line << " column " << locp->first_column << ": " << s << std::endl;
}

using namespace ast;

#line 86 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"

# ifndef YY_CAST
#  ifdef __cplusplus
#   define YY_CAST(Type, Val) static_cast<Type> (Val)
#   define YY_REINTERPRET_CAST(Type, Val) reinterpret_cast<Type> (Val)
#  else
#   define YY_CAST(Type, Val) ((Type) (Val))
#   define YY_REINTERPRET_CAST(Type, Val) ((Type) (Val))
#  endif
# endif
# ifndef YY_NULLPTR
#  if defined __cplusplus
#   if 201103L <= __cplusplus
#    define YY_NULLPTR nullptr
#   else
#    define YY_NULLPTR 0
#   endif
#  else
#   define YY_NULLPTR ((void*)0)
#  endif
# endif

#include "yacc.tab.h"
/* Symbol kind.  */
enum yysymbol_kind_t
{
  YYSYMBOL_YYEMPTY = -2,
  YYSYMBOL_YYEOF = 0,                      /* "end of file"  */
  YYSYMBOL_YYerror = 1,                    /* error  */
  YYSYMBOL_YYUNDEF = 2,                    /* "invalid token"  */
  YYSYMBOL_SHOW = 3,                       /* SHOW  */
  YYSYMBOL_TABLES = 4,                     /* TABLES  */
  YYSYMBOL_CREATE = 5,                     /* CREATE  */
  YYSYMBOL_TABLE = 6,                      /* TABLE  */
  YYSYMBOL_DROP = 7,                       /* DROP  */
  YYSYMBOL_DESC = 8,                       /* DESC  */
  YYSYMBOL_INSERT = 9,                     /* INSERT  */
  YYSYMBOL_INTO = 10,                      /* INTO  */
  YYSYMBOL_VALUES = 11,                    /* VALUES  */
  YYSYMBOL_DELETE = 12,                    /* DELETE  */
  YYSYMBOL_FROM = 13,                      /* FROM  */
  YYSYMBOL_ASC = 14,                       /* ASC  */
  YYSYMBOL_ORDER = 15,                     /* ORDER  */
  YYSYMBOL_BY = 16,                        /* BY  */
  YYSYMBOL_WHERE = 17,                     /* WHERE  */
  YYSYMBOL_GROUP = 18,                     /* GROUP  */
  YYSYMBOL_HAVING = 19,                    /* HAVING  */
  YYSYMBOL_UPDATE = 20,                    /* UPDATE  */
  YYSYMBOL_SET = 21,                       /* SET  */
  YYSYMBOL_SELECT = 22,                    /* SELECT  */
  YYSYMBOL_INT = 23,                       /* INT  */
  YYSYMBOL_CHAR = 24,                      /* CHAR  */
  YYSYMBOL_FLOAT = 25,                     /* FLOAT  */
  YYSYMBOL_INDEX = 26,                     /* INDEX  */
  YYSYMBOL_AND = 27,                       /* AND  */
  YYSYMBOL_JOIN = 28,                      /* JOIN  */
  YYSYMBOL_ON = 29,                        /* ON  */
  YYSYMBOL_EXPLAIN = 30,                   /* EXPLAIN  */
  YYSYMBOL_ANALYZE = 31,                   /* ANALYZE  */
  YYSYMBOL_AS = 32,                        /* AS  */
  YYSYMBOL_EXIT = 33,                      /* EXIT  */
  YYSYMBOL_HELP = 34,                      /* HELP  */
  YYSYMBOL_TXN_BEGIN = 35,                 /* TXN_BEGIN  */
  YYSYMBOL_TXN_COMMIT = 36,                /* TXN_COMMIT  */
  YYSYMBOL_TXN_ABORT = 37,                 /* TXN_ABORT  */
  YYSYMBOL_TXN_ROLLBACK = 38,              /* TXN_ROLLBACK  */
  YYSYMBOL_ORDER_BY = 39,                  /* ORDER_BY  */
  YYSYMBOL_ENABLE_NESTLOOP = 40,           /* ENABLE_NESTLOOP  */
  YYSYMBOL_ENABLE_SORTMERGE = 41,          /* ENABLE_SORTMERGE  */
  YYSYMBOL_TRANSACTION = 42,               /* TRANSACTION  */
  YYSYMBOL_ISOLATION = 43,                 /* ISOLATION  */
  YYSYMBOL_LEVEL = 44,                     /* LEVEL  */
  YYSYMBOL_SNAPSHOT = 45,                  /* SNAPSHOT  */
  YYSYMBOL_SERIALIZABLE = 46,              /* SERIALIZABLE  */
  YYSYMBOL_UNION = 47,                     /* UNION  */
  YYSYMBOL_COUNT = 48,                     /* COUNT  */
  YYSYMBOL_MAX = 49,                       /* MAX  */
  YYSYMBOL_MIN = 50,                       /* MIN  */
  YYSYMBOL_SUM = 51,                       /* SUM  */
  YYSYMBOL_AVG = 52,                       /* AVG  */
  YYSYMBOL_DISTINCT = 53,                  /* DISTINCT  */
  YYSYMBOL_LIMIT = 54,                     /* LIMIT  */
  YYSYMBOL_STATIC_CHECKPOINT = 55,         /* STATIC_CHECKPOINT  */
  YYSYMBOL_LEQ = 56,                       /* LEQ  */
  YYSYMBOL_NEQ = 57,                       /* NEQ  */
  YYSYMBOL_GEQ = 58,                       /* GEQ  */
  YYSYMBOL_T_EOF = 59,                     /* T_EOF  */
  YYSYMBOL_60_ = 60,                       /* '+'  */
  YYSYMBOL_61_ = 61,                       /* '-'  */
  YYSYMBOL_IDENTIFIER = 62,                /* IDENTIFIER  */
  YYSYMBOL_VALUE_STRING = 63,              /* VALUE_STRING  */
  YYSYMBOL_VALUE_INT = 64,                 /* VALUE_INT  */
  YYSYMBOL_VALUE_FLOAT = 65,               /* VALUE_FLOAT  */
  YYSYMBOL_VALUE_BOOL = 66,                /* VALUE_BOOL  */
  YYSYMBOL_PARAM = 67,                     /* PARAM  */
  YYSYMBOL_68_ = 68,                       /* ';'  */
  YYSYMBOL_69_ = 69,                       /* '='  */
  YYSYMBOL_70_ = 70,                       /* '('  */
  YYSYMBOL_71_ = 71,                       /* ')'  */
  YYSYMBOL_72_ = 72,                       /* '*'  */
  YYSYMBOL_73_ = 73,                       /* ','  */
  YYSYMBOL_74_ = 74,                       /* '.'  */
  YYSYMBOL_75_ = 75,                       /* '<'  */
  YYSYMBOL_76_ = 76,                       /* '>'  */
  YYSYMBOL_YYACCEPT = 77,                  /* $accept  */
  YYSYMBOL_start = 78,                     /* start  */
  YYSYMBOL_stmt = 79,                      /* stmt  */
  YYSYMBOL_txnStmt = 80,                   /* txnStmt  */
  YYSYMBOL_dbStmt = 81,                    /* dbStmt  */
  YYSYMBOL_setStmt = 82,                   /* setStmt  */
  YYSYMBOL_isolation_level = 83,           /* isolation_level  */
  YYSYMBOL_ddl = 84,                       /* ddl  */
  YYSYMBOL_dml = 85,                       /* dml  */
  YYSYMBOL_selectNoOrder = 86,             /* selectNoOrder  */
  YYSYMBOL_unionList = 87,                 /* unionList  */
  YYSYMBOL_fieldList = 88,                 /* fieldList  */
  YYSYMBOL_colNameList = 89,               /* colNameList  */
  YYSYMBOL_field = 90,                     /* field  */
  YYSYMBOL_type = 91,                      /* type  */
  YYSYMBOL_valueList = 92,                 /* valueList  */
  YYSYMBOL_value = 93,                     /* value  */
  YYSYMBOL_condition = 94,                 /* condition  */
  YYSYMBOL_optWhereClause = 95,            /* optWhereClause  */
  YYSYMBOL_whereClause = 96,               /* whereClause  */
  YYSYMBOL_col = 97,                       /* col  */
  YYSYMBOL_colList = 98,                   /* colList  */
  YYSYMBOL_op = 99,                        /* op  */
  YYSYMBOL_expr = 100,                     /* expr  */
  YYSYMBOL_predicateValue = 101,           /* predicateValue  */
  YYSYMBOL_setExpr = 102,                  /* setExpr  */
  YYSYMBOL_setClauses = 103,               /* setClauses  */
  YYSYMBOL_setClause = 104,                /* setClause  */
  YYSYMBOL_selector = 105,                 /* selector  */
  YYSYMBOL_select_item = 106,              /* select_item  */
  YYSYMBOL_select_item_list = 107,         /* select_item_list  */
  YYSYMBOL_agg_func = 108,                 /* agg_func  */
  YYSYMBOL_opt_group_clause = 109,         /* opt_group_clause  */
  YYSYMBOL_opt_having_clause = 110,        /* opt_having_clause  */
  YYSYMBOL_tableList = 111,                /* tableList  */
  YYSYMBOL_tableRef = 112,                 /* tableRef  */
  YYSYMBOL_optAlias = 113,                 /* optAlias  */
  YYSYMBOL_opt_order_clause = 114,         /* opt_order_clause  */
  YYSYMBOL_opt_order_clause_list = 115,    /* opt_order_clause_list  */
  YYSYMBOL_opt_limit_clause = 116,         /* opt_limit_clause  */
  YYSYMBOL_order_clause_items = 117,       /* order_clause_items  */
  YYSYMBOL_order_clause = 118,             /* order_clause  */
  YYSYMBOL_opt_asc_desc = 119,             /* opt_asc_desc  */
  YYSYMBOL_set_knob_type = 120,            /* set_knob_type  */
  YYSYMBOL_tbName = 121,                   /* tbName  */
  YYSYMBOL_colName = 122                   /* colName  */
};
typedef enum yysymbol_kind_t yysymbol_kind_t;




#ifdef short
# undef short
#endif

/* On compilers that do not define __PTRDIFF_MAX__ etc., make sure
   <limits.h> and (if available) <stdint.h> are included
   so that the code can choose integer types of a good width.  */

#ifndef __PTRDIFF_MAX__
# include <limits.h> /* INFRINGES ON USER NAME SPACE */
# if defined __STDC_VERSION__ && 199901 <= __STDC_VERSION__
#  include <stdint.h> /* INFRINGES ON USER NAME SPACE */
#  define YY_STDINT_H
# endif
#endif

/* Narrow types that promote to a signed type and that can represent a
   signed or unsigned integer of at least N bits.  In tables they can
   save space and decrease cache pressure.  Promoting to a signed type
   helps avoid bugs in integer arithmetic.  */

#ifdef __INT_LEAST8_MAX__
typedef __INT_LEAST8_TYPE__ yytype_int8;
#elif defined YY_STDINT_H
typedef int_least8_t yytype_int8;
#else
typedef signed char yytype_int8;
#endif

#ifdef __INT_LEAST16_MAX__
typedef __INT_LEAST16_TYPE__ yytype_int16;
#elif defined YY_STDINT_H
typedef int_least16_t yytype_int16;
#else
typedef short yytype_int16;
#endif

/* Work around bug in HP-UX 11.23, which defines these macros
   incorrectly for preprocessor constants.  This workaround can likely
   be removed in 2023, as HPE has promised support for HP-UX 11.23
   (aka HP-UX 11i v2) only through the end of 2022; see Table 2 of
   <https://h20195.www2.hpe.com/V2/getpdf.aspx/4AA4-7673ENW.pdf>.  */
#ifdef __hpux
# undef UINT_LEAST8_MAX
# undef UINT_LEAST16_MAX
# define UINT_LEAST8_MAX 255
# define UINT_LEAST16_MAX 65535
#endif

#if defined __UINT_LEAST8_MAX__ && __UINT_LEAST8_MAX__ <= __INT_MAX__
typedef __UINT_LEAST8_TYPE__ yytype_uint8;
#elif (!defined __UINT_LEAST8_MAX__ && defined YY_STDINT_H \
       && UINT_LEAST8_MAX <= INT_MAX)
typedef uint_least8_t yytype_uint8;
#elif !defined __UINT_LEAST8_MAX__ && UCHAR_MAX <= INT_MAX
typedef unsigned char yytype_uint8;
#else
typedef short yytype_uint8;
#endif

#if defined __UINT_LEAST16_MAX__ && __UINT_LEAST16_MAX__ <= __INT_MAX__
typedef __UINT_LEAST16_TYPE__ yytype_uint16;
#elif (!defined __UINT_LEAST16_MAX__ && defined YY_STDINT_H \
       && UINT_LEAST16_MAX <= INT_MAX)
typedef uint_least16_t yytype_uint16;
#elif !defined __UINT_LEAST16_MAX__ && USHRT_MAX <= INT_MAX
typedef unsigned short yytype_uint16;
#else
typedef int yytype_uint16;
#endif

#ifndef YYPTRDIFF_T
# if defined __PTRDIFF_TYPE__ && defined __PTRDIFF_MAX__
#  define YYPTRDIFF_T __PTRDIFF_TYPE__
#  define YYPTRDIFF_MAXIMUM __PTRDIFF_MAX__
# elif defined PTRDIFF_MAX
#  ifndef ptrdiff_t
#   include <stddef.h> /* INFRINGES ON USER NAME SPACE */
#  endif
#  define YYPTRDIFF_T ptrdiff_t
#  define YYPTRDIFF_MAXIMUM PTRDIFF_MAX
# else
#  define YYPTRDIFF_T long
#  define YYPTRDIFF_MAXIMUM LONG_MAX
# endif
#endif

#ifndef YYSIZE_T
# ifdef __SIZE_TYPE__
#  define YYSIZE_T __SIZE_TYPE__
# elif defined size_t
#  define YYSIZE_T size_t
# elif defined __STDC_VERSION__ && 199901 <= __STDC_VERSION__
#  include <stddef.h> /* INFRINGES ON USER NAME SPACE */
#  define YYSIZE_T size_t
# else
#  define YYSIZE_T unsigned
# endif
#endif

#define YYSIZE_MAXIMUM                                  \
  YY_CAST (YYPTRDIFF_T,                                 \
           (YYPTRDIFF_MAXIMUM < YY_CAST (YYSIZE_T, -1)  \
            ? YYPTRDIFF_MAXIMUM                         \
            : YY_CAST (YYSIZE_T, -1)))

#define YYSIZEOF(X) YY_CAST (YYPTRDIFF_T, sizeof (X))


/* Stored state numbers (used for stacks). */
typedef yytype_int16 yy_state_t;

/* State numbers in computations.  */
typedef int yy_state_fast_t;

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


#ifndef YY_ATTRIBUTE_PURE
# if defined __GNUC__ && 2 < __GNUC__ + (96 <= __GNUC_MINOR__)
#  define YY_ATTRIBUTE_PURE __attribute__ ((__pure__))
# else
#  define YY_ATTRIBUTE_PURE
# endif
#endif

#ifndef YY_ATTRIBUTE_UNUSED
# if defined __GNUC__ && 2 < __GNUC__ + (7 <= __GNUC_MINOR__)
#  define YY_ATTRIBUTE_UNUSED __attribute__ ((__unused__))
# else
#  define YY_ATTRIBUTE_UNUSED
# endif
#endif

/* Suppress unused-variable warnings by "using" E.  */
#if ! defined lint || defined __GNUC__
# define YY_USE(E) ((void) (E))
#else
# define YY_USE(E) /* empty */
#endif

/* Suppress an incorrect diagnostic about yylval being uninitialized.  */
#if defined __GNUC__ && ! defined __ICC && 406 <= __GNUC__ * 100 + __GNUC_MINOR__
# if __GNUC__ * 100 + __GNUC_MINOR__ < 407
#  define YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN                           \
    _Pragma ("GCC diagnostic push")                                     \
    _Pragma ("GCC diagnostic ignored \"-Wuninitialized\"")
# else
#  define YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN                           \
    _Pragma ("GCC diagnostic push")                                     \
    _Pragma ("GCC diagnostic ignored \"-Wuninitialized\"")              \
    _Pragma ("GCC diagnostic ignored \"-Wmaybe-uninitialized\"")
# endif
# define YY_IGNORE_MAYBE_UNINITIALIZED_END      \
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

#if defined __cplusplus && defined __GNUC__ && ! defined __ICC && 6 <= __GNUC__
# define YY_IGNORE_USELESS_CAST_BEGIN                          \
    _Pragma ("GCC diagnostic push")                            \
    _Pragma ("GCC diagnostic ignored \"-Wuseless-cast\"")
# define YY_IGNORE_USELESS_CAST_END            \
    _Pragma ("GCC diagnostic pop")
#endif
#ifndef YY_IGNORE_USELESS_CAST_BEGIN
# define YY_IGNORE_USELESS_CAST_BEGIN
# define YY_IGNORE_USELESS_CAST_END
#endif


#define YY_ASSERT(E) ((void) (0 && (E)))

#if 1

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
#endif /* 1 */

#if (! defined yyoverflow \
     && (! defined __cplusplus \
         || (defined YYLTYPE_IS_TRIVIAL && YYLTYPE_IS_TRIVIAL \
             && defined YYSTYPE_IS_TRIVIAL && YYSTYPE_IS_TRIVIAL)))

/* A type that is properly aligned for any stack member.  */
union yyalloc
{
  yy_state_t yyss_alloc;
  YYSTYPE yyvs_alloc;
  YYLTYPE yyls_alloc;
};

/* The size of the maximum gap between one aligned stack and the next.  */
# define YYSTACK_GAP_MAXIMUM (YYSIZEOF (union yyalloc) - 1)

/* The size of an array large to enough to hold all stacks, each with
   N elements.  */
# define YYSTACK_BYTES(N) \
     ((N) * (YYSIZEOF (yy_state_t) + YYSIZEOF (YYSTYPE) \
             + YYSIZEOF (YYLTYPE)) \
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
        YYPTRDIFF_T yynewbytes;                                         \
        YYCOPY (&yyptr->Stack_alloc, Stack, yysize);                    \
        Stack = &yyptr->Stack_alloc;                                    \
        yynewbytes = yystacksize * YYSIZEOF (*Stack) + YYSTACK_GAP_MAXIMUM; \
        yyptr += yynewbytes / YYSIZEOF (*yyptr);                        \
      }                                                                 \
    while (0)

#endif

#if defined YYCOPY_NEEDED && YYCOPY_NEEDED
/* Copy COUNT objects from SRC to DST.  The source and destination do
   not overlap.  */
# ifndef YYCOPY
#  if defined __GNUC__ && 1 < __GNUC__
#   define YYCOPY(Dst, Src, Count) \
      __builtin_memcpy (Dst, Src, YY_CAST (YYSIZE_T, (Count)) * sizeof (*(Src)))
#  else
#   define YYCOPY(Dst, Src, Count)              \
      do                                        \
        {                                       \
          YYPTRDIFF_T yyi;                      \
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
#define YYLAST   298

/* YYNTOKENS -- Number of terminals.  */
#define YYNTOKENS  77
/* YYNNTS -- Number of nonterminals.  */
#define YYNNTS  46
/* YYNRULES -- Number of rules.  */
#define YYNRULES  130
/* YYNSTATES -- Number of states.  */
#define YYNSTATES  266

/* YYMAXUTOK -- Last valid token kind.  */
#define YYMAXUTOK   320


/* YYTRANSLATE(TOKEN-NUM) -- Symbol number corresponding to TOKEN-NUM
   as returned by yylex, with out-of-bounds checking.  */
#define YYTRANSLATE(YYX)                                \
  (0 <= (YYX) && (YYX) <= YYMAXUTOK                     \
   ? YY_CAST (yysymbol_kind_t, yytranslate[YYX])        \
   : YYSYMBOL_YYUNDEF)

/* YYTRANSLATE[TOKEN-NUM] -- Symbol number corresponding to TOKEN-NUM
   as returned by yylex.  */
static const yytype_int8 yytranslate[] =
{
       0,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
      70,    71,    72,    60,    73,    61,    74,     2,     2,     2,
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
      55,    56,    57,    58,    59,    62,    63,    64,    65,    66,
      67
};

#if YYDEBUG
/* YYRLINE[YYN] -- Source line where rule number YYN was defined.  */
static const yytype_int16 yyrline[] =
{
       0,    76,    76,    81,    86,    91,    99,   100,   101,   102,
     108,   109,   113,   117,   121,   125,   132,   136,   143,   147,
     154,   158,   165,   169,   173,   177,   181,   185,   192,   196,
     200,   204,   210,   216,   223,   232,   236,   244,   248,   255,
     259,   266,   273,   277,   281,   288,   292,   299,   303,   307,
     311,   315,   322,   329,   330,   337,   341,   348,   352,   359,
     363,   370,   374,   378,   382,   386,   390,   397,   401,   405,
     409,   413,   417,   421,   428,   432,   436,   440,   446,   453,
     457,   461,   465,   469,   473,   480,   484,   491,   498,   502,
     506,   510,   515,   520,   525,   530,   538,   542,   550,   551,
     552,   553,   557,   561,   565,   569,   573,   577,   582,   588,
     596,   604,   605,   609,   616,   620,   624,   628,   632,   636,
     642,   646,   650,   658,   665,   666,   667,   671,   672,   675,
     677
};
#endif

/** Accessing symbol of state STATE.  */
#define YY_ACCESSING_SYMBOL(State) YY_CAST (yysymbol_kind_t, yystos[State])

#if 1
/* The user-facing name of the symbol whose (internal) number is
   YYSYMBOL.  No bounds checking.  */
static const char *yysymbol_name (yysymbol_kind_t yysymbol) YY_ATTRIBUTE_UNUSED;

/* YYTNAME[SYMBOL-NUM] -- String name of the symbol SYMBOL-NUM.
   First, the terminals, then, starting at YYNTOKENS, nonterminals.  */
static const char *const yytname[] =
{
  "\"end of file\"", "error", "\"invalid token\"", "SHOW", "TABLES",
  "CREATE", "TABLE", "DROP", "DESC", "INSERT", "INTO", "VALUES", "DELETE",
  "FROM", "ASC", "ORDER", "BY", "WHERE", "GROUP", "HAVING", "UPDATE",
  "SET", "SELECT", "INT", "CHAR", "FLOAT", "INDEX", "AND", "JOIN", "ON",
  "EXPLAIN", "ANALYZE", "AS", "EXIT", "HELP", "TXN_BEGIN", "TXN_COMMIT",
  "TXN_ABORT", "TXN_ROLLBACK", "ORDER_BY", "ENABLE_NESTLOOP",
  "ENABLE_SORTMERGE", "TRANSACTION", "ISOLATION", "LEVEL", "SNAPSHOT",
  "SERIALIZABLE", "UNION", "COUNT", "MAX", "MIN", "SUM", "AVG", "DISTINCT",
  "LIMIT", "STATIC_CHECKPOINT", "LEQ", "NEQ", "GEQ", "T_EOF", "'+'", "'-'",
  "IDENTIFIER", "VALUE_STRING", "VALUE_INT", "VALUE_FLOAT", "VALUE_BOOL",
  "PARAM", "';'", "'='", "'('", "')'", "'*'", "','", "'.'", "'<'", "'>'",
  "$accept", "start", "stmt", "txnStmt", "dbStmt", "setStmt",
  "isolation_level", "ddl", "dml", "selectNoOrder", "unionList",
  "fieldList", "colNameList", "field", "type", "valueList", "value",
  "condition", "optWhereClause", "whereClause", "col", "colList", "op",
  "expr", "predicateValue", "setExpr", "setClauses", "setClause",
  "selector", "select_item", "select_item_list", "agg_func",
  "opt_group_clause", "opt_having_clause", "tableList", "tableRef",
  "optAlias", "opt_order_clause", "opt_order_clause_list",
  "opt_limit_clause", "order_clause_items", "order_clause", "opt_asc_desc",
  "set_knob_type", "tbName", "colName", YY_NULLPTR
};

static const char *
yysymbol_name (yysymbol_kind_t yysymbol)
{
  return yytname[yysymbol];
}
#endif

#define YYPACT_NINF (-207)

#define yypact_value_is_default(Yyn) \
  ((Yyn) == YYPACT_NINF)

#define YYTABLE_NINF (-130)

#define yytable_value_is_error(Yyn) \
  0

/* YYPACT[STATE-NUM] -- Index in YYTABLE of the portion describing
   STATE-NUM.  */
static const yytype_int16 yypact[] =
{
     196,    11,     7,    14,   -17,    49,    60,   -17,    42,    53,
      59,  -207,  -207,  -207,  -207,  -207,  -207,  -207,    80,    26,
    -207,  -207,  -207,  -207,  -207,  -207,    87,   -17,   -17,  -207,
     -17,   -17,  -207,  -207,   -17,   -17,    97,  -207,  -207,    66,
      57,    64,  -207,  -207,  -207,  -207,    70,   114,   -23,  -207,
       3,    68,    77,  -207,   130,  -207,  -207,   -17,    83,    90,
    -207,    91,   159,   155,   113,   132,   120,    -6,   -45,   -17,
    -207,  -207,   -17,   107,   125,   113,   -51,  -207,   113,   113,
     113,   127,   194,  -207,  -207,   -12,  -207,   133,    41,  -207,
     -24,   135,   136,   176,     1,  -207,   -23,  -207,     1,  -207,
     138,  -207,  -207,  -207,   137,   199,     6,  -207,    88,    24,
    -207,    43,   158,   143,  -207,  -207,  -207,  -207,  -207,   101,
    -207,  -207,   192,  -207,    73,   129,   157,   113,  -207,   208,
     185,  -207,  -207,   125,   164,   -23,   -23,   -51,   189,   -35,
     -17,   -17,   223,  -207,   221,   -23,   125,   -17,  -207,   113,
    -207,   170,  -207,  -207,  -207,   113,  -207,    46,  -207,    36,
     117,   194,  -207,  -207,  -207,  -207,  -207,  -207,   194,   158,
     158,  -207,   125,  -207,   181,  -207,   202,  -207,   177,   -23,
    -207,  -207,   234,   176,   176,   -23,   220,  -207,   235,   200,
     237,   257,  -207,  -207,     1,  -207,   213,  -207,  -207,   158,
     -18,   207,   209,  -207,  -207,  -207,  -207,  -207,   210,   125,
     158,   158,  -207,   211,  -207,   -17,  -207,  -207,   223,   194,
     125,    -4,  -207,   125,   194,   223,   264,   212,  -207,   125,
     214,  -207,  -207,  -207,  -207,  -207,  -207,   -23,     1,  -207,
     192,    18,   215,  -207,  -207,  -207,   137,   192,   200,   268,
    -207,  -207,   216,  -207,  -207,  -207,  -207,  -207,  -207,   125,
    -207,   125,   218,  -207,  -207,  -207
};

/* YYDEFACT[STATE-NUM] -- Default reduction number in state STATE-NUM.
   Performed when YYTABLE does not specify something else to do.  Zero
   means the default is an error.  */
static const yytype_uint8 yydefact[] =
{
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     4,     3,    12,    13,    14,    15,     5,     0,     0,
      10,     6,    11,     7,     8,    16,     0,     0,     0,    27,
       0,     0,   129,    24,     0,     0,     0,   127,   128,     0,
       0,     0,    98,    99,   100,   101,   130,     0,   111,    96,
       0,     0,     0,    58,     0,     1,     2,     0,     0,     0,
      23,     0,     0,    53,     0,     0,     0,     0,     0,     0,
      90,   113,     0,     0,     0,     0,     0,    17,     0,     0,
       0,     0,     0,    29,   130,    53,    85,     0,     0,    18,
       0,     0,     0,     0,    53,   106,   111,   112,    53,    97,
       0,    57,    88,    59,    89,     0,     0,    37,     0,     0,
      39,     0,     0,     0,    49,    47,    48,    50,    51,     0,
      74,    55,    54,    68,     0,    67,     0,     0,    30,     0,
       0,    21,    19,     0,     0,   111,   111,     0,     0,     0,
       0,     0,   117,   110,   103,   111,     0,     0,    22,     0,
      42,     0,    44,    41,    25,     0,    26,     0,    45,     0,
       0,     0,    65,    64,    66,    61,    62,    63,     0,     0,
       0,    77,     0,    86,    79,    80,    87,    20,     0,   111,
      95,    92,     0,     0,     0,   111,   109,   107,     0,   120,
       0,   105,    91,    60,    53,    38,     0,    40,    28,     0,
       0,     0,     0,    78,    56,    52,    75,    76,     0,     0,
       0,     0,    83,     0,    93,     0,    35,    36,   117,     0,
       0,     0,    31,     0,     0,   117,   115,     0,    46,     0,
       0,    73,    70,    69,    84,    81,    82,   111,    53,    33,
     108,   126,   116,   121,   118,   119,   102,   104,   120,     0,
       9,    43,     0,    71,    94,    34,   125,   124,   123,     0,
      32,     0,     0,   122,   114,    72
};

/* YYPGOTO[NTERM-NUM].  */
static const yytype_int16 yypgoto[] =
{
    -207,  -207,  -207,  -207,  -207,  -207,  -207,  -207,  -207,   -77,
    -207,  -207,   206,   141,  -207,  -207,   -37,   131,   -84,  -170,
      -9,    71,  -207,   123,   174,  -207,  -207,   168,   160,   225,
    -207,    -3,  -207,  -207,   -69,   -19,   -94,  -207,  -175,    48,
    -207,  -206,  -207,  -207,     0,   -56
};

/* YYDEFGOTO[NTERM-NUM].  */
static const yytype_int16 yydefgoto[] =
{
       0,    18,    19,    20,    21,    22,   132,    23,    24,   138,
     139,   106,   109,   107,   153,   157,   120,   121,    83,   122,
     123,   104,   168,   124,   125,   176,    85,    86,   105,    49,
      50,   126,   191,   225,    94,    95,    70,   250,   189,   222,
     242,   243,   258,    40,    52,    53
};

/* YYTABLE[YYPACT[STATE-NUM]] -- What to do in state STATE-NUM.  If
   positive, shift that token.  If negative, reduce the rule whose
   number is the opposite.  If YYTABLE_NINF, syntax error.  */
static const yytype_int16 yytable[] =
{
      48,   128,   143,    98,    33,    82,    51,    36,    87,    69,
     142,    46,   184,    27,   144,    25,    72,    32,    82,   101,
      30,   102,   108,   110,   110,    93,   256,    58,    59,   140,
      60,    61,   257,    28,    62,    63,   185,    26,    46,    32,
      31,   180,   181,   239,    46,    32,   133,    90,    71,   240,
     248,   192,   229,   263,   247,   264,    46,    77,    92,    34,
     244,   127,    29,   245,    48,   100,    91,   103,    96,    97,
      51,    87,    96,    35,   141,   158,    73,   148,   194,   149,
      55,   134,    37,    38,    39,   214,   130,   131,   171,   200,
      54,   218,   174,   108,    56,   154,    71,   155,    46,   197,
      57,    41,    42,    43,    44,    45,   216,   217,   201,    65,
     226,   150,   151,   152,   156,    46,   155,   198,    64,   199,
     175,   186,   187,   171,   178,    47,    66,    68,   103,   162,
     163,   164,   206,   207,    67,    71,    71,   193,    74,   212,
      96,    96,   165,   254,  -129,    71,   238,    96,   166,   167,
     202,    75,    76,    78,   255,    41,    42,    43,    44,    45,
      79,    80,   228,   208,   114,   115,   116,   117,   118,    46,
      81,   119,    82,   235,   236,    84,    88,   169,   170,    71,
     114,   115,   116,   117,   118,    71,    89,    46,   203,   169,
     170,   230,   114,   115,   116,   117,   118,   112,   137,     1,
     234,     2,   129,     3,     4,     5,   135,   136,     6,   145,
     146,   241,   147,   159,   103,    96,     7,     8,     9,   161,
     252,   114,   115,   116,   117,   118,    10,   172,   177,    11,
      12,    13,    14,    15,    16,   179,   183,    71,   188,   190,
     196,   209,   113,    42,    43,    44,    45,   215,   213,   219,
     241,   220,   241,   223,   221,    17,    46,   114,   115,   116,
     117,   118,   210,   211,   119,   114,   115,   116,   117,   118,
      46,   114,   115,   116,   117,   118,   224,   227,   231,   249,
     232,   233,   237,   251,   261,   253,   111,   262,   259,   265,
     195,   205,   204,   160,   246,   173,   260,   182,    99
};

static const yytype_int16 yycheck[] =
{
       9,    85,    96,    72,     4,    17,     9,     7,    64,    32,
      94,    62,    47,     6,    98,     4,    13,    62,    17,    75,
       6,    72,    78,    79,    80,    70,     8,    27,    28,    28,
      30,    31,    14,    26,    34,    35,    71,    26,    62,    62,
      26,   135,   136,   218,    62,    62,    70,    53,    48,   219,
     225,   145,    70,   259,   224,   261,    62,    57,    67,    10,
      64,    73,    55,    67,    73,    74,    72,    76,    68,    69,
      73,   127,    72,    13,    73,   112,    73,    71,   147,    73,
       0,    90,    40,    41,    42,   179,    45,    46,   125,    53,
      31,   185,   129,   149,    68,    71,    96,    73,    62,   155,
      13,    48,    49,    50,    51,    52,   183,   184,    72,    43,
     194,    23,    24,    25,    71,    62,    73,    71,    21,    73,
     129,   140,   141,   160,   133,    72,    69,    13,   137,    56,
      57,    58,   169,   170,    70,   135,   136,   146,    70,   176,
     140,   141,    69,   237,    74,   145,   215,   147,    75,    76,
     159,    74,    22,    70,   238,    48,    49,    50,    51,    52,
      70,    70,   199,   172,    63,    64,    65,    66,    67,    62,
      11,    70,    17,   210,   211,    62,    44,    60,    61,   179,
      63,    64,    65,    66,    67,   185,    66,    62,    71,    60,
      61,   200,    63,    64,    65,    66,    67,    70,    22,     3,
     209,     5,    69,     7,     8,     9,    71,    71,    12,    71,
      73,   220,    13,    70,   223,   215,    20,    21,    22,    27,
     229,    63,    64,    65,    66,    67,    30,    70,    43,    33,
      34,    35,    36,    37,    38,    71,    47,   237,    15,    18,
      70,    60,    48,    49,    50,    51,    52,    13,    71,    29,
     259,    16,   261,    16,    54,    59,    62,    63,    64,    65,
      66,    67,    60,    61,    70,    63,    64,    65,    66,    67,
      62,    63,    64,    65,    66,    67,    19,    64,    71,    15,
      71,    71,    71,    71,    16,    71,    80,    71,    73,    71,
     149,   168,   161,   119,   223,   127,   248,   137,    73
};

/* YYSTOS[STATE-NUM] -- The symbol kind of the accessing symbol of
   state STATE-NUM.  */
static const yytype_int8 yystos[] =
{
       0,     3,     5,     7,     8,     9,    12,    20,    21,    22,
      30,    33,    34,    35,    36,    37,    38,    59,    78,    79,
      80,    81,    82,    84,    85,     4,    26,     6,    26,    55,
       6,    26,    62,   121,    10,    13,   121,    40,    41,    42,
     120,    48,    49,    50,    51,    52,    62,    72,    97,   106,
     107,   108,   121,   122,    31,     0,    68,    13,   121,   121,
     121,   121,   121,   121,    21,    43,    69,    70,    13,    32,
     113,   121,    13,    73,    70,    74,    22,   121,    70,    70,
      70,    11,    17,    95,    62,   103,   104,   122,    44,    66,
      53,    72,    97,    70,   111,   112,   121,   121,   111,   106,
      97,   122,    72,    97,    98,   105,    88,    90,   122,    89,
     122,    89,    70,    48,    63,    64,    65,    66,    67,    70,
      93,    94,    96,    97,   100,   101,   108,    73,    95,    69,
      45,    46,    83,    70,    97,    71,    71,    22,    86,    87,
      28,    73,    95,   113,    95,    71,    73,    13,    71,    73,
      23,    24,    25,    91,    71,    73,    71,    92,    93,    70,
     101,    27,    56,    57,    58,    69,    75,    76,    99,    60,
      61,    93,    70,   104,    93,    97,   102,    43,    97,    71,
     113,   113,   105,    47,    47,    71,   112,   112,    15,   115,
      18,   109,   113,    97,   111,    90,    70,   122,    71,    73,
      53,    72,    97,    71,    94,   100,    93,    93,    97,    60,
      60,    61,    93,    71,   113,    13,    86,    86,   113,    29,
      16,    54,   116,    16,    19,   110,    95,    64,    93,    70,
      97,    71,    71,    71,    97,    93,    93,    71,   111,   115,
      96,    97,   117,   118,    64,    67,    98,    96,   115,    15,
     114,    71,    97,    71,   113,    95,     8,    14,   119,    73,
     116,    16,    71,   118,   118,    71
};

/* YYR1[RULE-NUM] -- Symbol kind of the left-hand side of rule RULE-NUM.  */
static const yytype_int8 yyr1[] =
{
       0,    77,    78,    78,    78,    78,    79,    79,    79,    79,
      79,    79,    80,    80,    80,    80,    81,    81,    82,    82,
      83,    83,    84,    84,    84,    84,    84,    84,    85,    85,
      85,    85,    85,    85,    86,    87,    87,    88,    88,    89,
      89,    90,    91,    91,    91,    92,    92,    93,    93,    93,
      93,    93,    94,    95,    95,    96,    96,    97,    97,    98,
      98,    99,    99,    99,    99,    99,    99,   100,   100,   100,
     100,   100,   100,   100,   101,   101,   101,   101,   101,   102,
     102,   102,   102,   102,   102,   103,   103,   104,   105,   105,
     106,   106,   106,   106,   106,   106,   107,   107,   108,   108,
     108,   108,   109,   109,   110,   110,   111,   111,   111,   111,
     112,   113,   113,   113,   114,   114,   115,   115,   116,   116,
     116,   117,   117,   118,   119,   119,   119,   120,   120,   121,
     122
};

/* YYR2[RULE-NUM] -- Number of symbols on the right-hand side of rule RULE-NUM.  */
static const yytype_int8 yyr2[] =
{
       0,     2,     2,     1,     1,     1,     1,     1,     1,     8,
       1,     1,     1,     1,     1,     1,     2,     4,     4,     5,
       2,     1,     6,     3,     2,     6,     6,     2,     7,     4,
       5,     7,     9,     8,     5,     3,     3,     1,     3,     1,
       3,     2,     1,     4,     1,     1,     3,     1,     1,     1,
       1,     1,     3,     0,     2,     1,     3,     3,     1,     1,
       3,     1,     1,     1,     1,     1,     1,     1,     1,     4,
       4,     5,     7,     4,     1,     3,     3,     2,     3,     1,
       1,     3,     3,     2,     3,     1,     3,     3,     1,     1,
       2,     5,     5,     6,     8,     5,     1,     3,     1,     1,
       1,     1,     3,     0,     2,     0,     1,     3,     5,     3,
       2,     0,     2,     1,     3,     0,     3,     0,     2,     2,
       0,     1,     3,     2,     1,     1,     0,     1,     1,     1,
       1
};


enum { YYENOMEM = -2 };

#define yyerrok         (yyerrstatus = 0)
#define yyclearin       (yychar = YYEMPTY)

#define YYACCEPT        goto yyacceptlab
#define YYABORT         goto yyabortlab
#define YYERROR         goto yyerrorlab
#define YYNOMEM         goto yyexhaustedlab


#define YYRECOVERING()  (!!yyerrstatus)

#define YYBACKUP(Token, Value)                                    \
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

/* Backward compatibility with an undocumented macro.
   Use YYerror or YYUNDEF. */
#define YYERRCODE YYUNDEF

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


/* YYLOCATION_PRINT -- Print the location on the stream.
   This macro was not mandated originally: define only if we know
   we won't break user code: when these are the locations we know.  */

# ifndef YYLOCATION_PRINT

#  if defined YY_LOCATION_PRINT

   /* Temporary convenience wrapper in case some people defined the
      undocumented and private YY_LOCATION_PRINT macros.  */
#   define YYLOCATION_PRINT(File, Loc)  YY_LOCATION_PRINT(File, *(Loc))

#  elif defined YYLTYPE_IS_TRIVIAL && YYLTYPE_IS_TRIVIAL

/* Print *YYLOCP on YYO.  Private, do not rely on its existence. */

YY_ATTRIBUTE_UNUSED
static int
yy_location_print_ (FILE *yyo, YYLTYPE const * const yylocp)
{
  int res = 0;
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

#   define YYLOCATION_PRINT  yy_location_print_

    /* Temporary convenience wrapper in case some people defined the
       undocumented and private YY_LOCATION_PRINT macros.  */
#   define YY_LOCATION_PRINT(File, Loc)  YYLOCATION_PRINT(File, &(Loc))

#  else

#   define YYLOCATION_PRINT(File, Loc) ((void) 0)
    /* Temporary convenience wrapper in case some people defined the
       undocumented and private YY_LOCATION_PRINT macros.  */
#   define YY_LOCATION_PRINT  YYLOCATION_PRINT

#  endif
# endif /* !defined YYLOCATION_PRINT */


# define YY_SYMBOL_PRINT(Title, Kind, Value, Location)                    \
do {                                                                      \
  if (yydebug)                                                            \
    {                                                                     \
      YYFPRINTF (stderr, "%s ", Title);                                   \
      yy_symbol_print (stderr,                                            \
                  Kind, Value, Location); \
      YYFPRINTF (stderr, "\n");                                           \
    }                                                                     \
} while (0)


/*-----------------------------------.
| Print this symbol's value on YYO.  |
`-----------------------------------*/

static void
yy_symbol_value_print (FILE *yyo,
                       yysymbol_kind_t yykind, YYSTYPE const * const yyvaluep, YYLTYPE const * const yylocationp)
{
  FILE *yyoutput = yyo;
  YY_USE (yyoutput);
  YY_USE (yylocationp);
  if (!yyvaluep)
    return;
  YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
  YY_USE (yykind);
  YY_IGNORE_MAYBE_UNINITIALIZED_END
}


/*---------------------------.
| Print this symbol on YYO.  |
`---------------------------*/

static void
yy_symbol_print (FILE *yyo,
                 yysymbol_kind_t yykind, YYSTYPE const * const yyvaluep, YYLTYPE const * const yylocationp)
{
  YYFPRINTF (yyo, "%s %s (",
             yykind < YYNTOKENS ? "token" : "nterm", yysymbol_name (yykind));

  YYLOCATION_PRINT (yyo, yylocationp);
  YYFPRINTF (yyo, ": ");
  yy_symbol_value_print (yyo, yykind, yyvaluep, yylocationp);
  YYFPRINTF (yyo, ")");
}

/*------------------------------------------------------------------.
| yy_stack_print -- Print the state stack from its BOTTOM up to its |
| TOP (included).                                                   |
`------------------------------------------------------------------*/

static void
yy_stack_print (yy_state_t *yybottom, yy_state_t *yytop)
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
yy_reduce_print (yy_state_t *yyssp, YYSTYPE *yyvsp, YYLTYPE *yylsp,
                 int yyrule)
{
  int yylno = yyrline[yyrule];
  int yynrhs = yyr2[yyrule];
  int yyi;
  YYFPRINTF (stderr, "Reducing stack by rule %d (line %d):\n",
             yyrule - 1, yylno);
  /* The symbols being reduced.  */
  for (yyi = 0; yyi < yynrhs; yyi++)
    {
      YYFPRINTF (stderr, "   $%d = ", yyi + 1);
      yy_symbol_print (stderr,
                       YY_ACCESSING_SYMBOL (+yyssp[yyi + 1 - yynrhs]),
                       &yyvsp[(yyi + 1) - (yynrhs)],
                       &(yylsp[(yyi + 1) - (yynrhs)]));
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
# define YYDPRINTF(Args) ((void) 0)
# define YY_SYMBOL_PRINT(Title, Kind, Value, Location)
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


/* Context of a parse error.  */
typedef struct
{
  yy_state_t *yyssp;
  yysymbol_kind_t yytoken;
  YYLTYPE *yylloc;
} yypcontext_t;

/* Put in YYARG at most YYARGN of the expected tokens given the
   current YYCTX, and return the number of tokens stored in YYARG.  If
   YYARG is null, return the number of expected tokens (guaranteed to
   be less than YYNTOKENS).  Return YYENOMEM on memory exhaustion.
   Return 0 if there are more than YYARGN expected tokens, yet fill
   YYARG up to YYARGN. */
static int
yypcontext_expected_tokens (const yypcontext_t *yyctx,
                            yysymbol_kind_t yyarg[], int yyargn)
{
  /* Actual size of YYARG. */
  int yycount = 0;
  int yyn = yypact[+*yyctx->yyssp];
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
        if (yycheck[yyx + yyn] == yyx && yyx != YYSYMBOL_YYerror
            && !yytable_value_is_error (yytable[yyx + yyn]))
          {
            if (!yyarg)
              ++yycount;
            else if (yycount == yyargn)
              return 0;
            else
              yyarg[yycount++] = YY_CAST (yysymbol_kind_t, yyx);
          }
    }
  if (yyarg && yycount == 0 && 0 < yyargn)
    yyarg[0] = YYSYMBOL_YYEMPTY;
  return yycount;
}




#ifndef yystrlen
# if defined __GLIBC__ && defined _STRING_H
#  define yystrlen(S) (YY_CAST (YYPTRDIFF_T, strlen (S)))
# else
/* Return the length of YYSTR.  */
static YYPTRDIFF_T
yystrlen (const char *yystr)
{
  YYPTRDIFF_T yylen;
  for (yylen = 0; yystr[yylen]; yylen++)
    continue;
  return yylen;
}
# endif
#endif

#ifndef yystpcpy
# if defined __GLIBC__ && defined _STRING_H && defined _GNU_SOURCE
#  define yystpcpy stpcpy
# else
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
# endif
#endif

#ifndef yytnamerr
/* Copy to YYRES the contents of YYSTR after stripping away unnecessary
   quotes and backslashes, so that it's suitable for yyerror.  The
   heuristic is that double-quoting is unnecessary unless the string
   contains an apostrophe, a comma, or backslash (other than
   backslash-backslash).  YYSTR is taken from yytname.  If YYRES is
   null, do not copy; instead, return the length of what the result
   would have been.  */
static YYPTRDIFF_T
yytnamerr (char *yyres, const char *yystr)
{
  if (*yystr == '"')
    {
      YYPTRDIFF_T yyn = 0;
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
            else
              goto append;

          append:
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

  if (yyres)
    return yystpcpy (yyres, yystr) - yyres;
  else
    return yystrlen (yystr);
}
#endif


static int
yy_syntax_error_arguments (const yypcontext_t *yyctx,
                           yysymbol_kind_t yyarg[], int yyargn)
{
  /* Actual size of YYARG. */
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
  if (yyctx->yytoken != YYSYMBOL_YYEMPTY)
    {
      int yyn;
      if (yyarg)
        yyarg[yycount] = yyctx->yytoken;
      ++yycount;
      yyn = yypcontext_expected_tokens (yyctx,
                                        yyarg ? yyarg + 1 : yyarg, yyargn - 1);
      if (yyn == YYENOMEM)
        return YYENOMEM;
      else
        yycount += yyn;
    }
  return yycount;
}

/* Copy into *YYMSG, which is of size *YYMSG_ALLOC, an error message
   about the unexpected token YYTOKEN for the state stack whose top is
   YYSSP.

   Return 0 if *YYMSG was successfully written.  Return -1 if *YYMSG is
   not large enough to hold the message.  In that case, also set
   *YYMSG_ALLOC to the required number of bytes.  Return YYENOMEM if the
   required number of bytes is too large to store.  */
static int
yysyntax_error (YYPTRDIFF_T *yymsg_alloc, char **yymsg,
                const yypcontext_t *yyctx)
{
  enum { YYARGS_MAX = 5 };
  /* Internationalized format string. */
  const char *yyformat = YY_NULLPTR;
  /* Arguments of yyformat: reported tokens (one for the "unexpected",
     one per "expected"). */
  yysymbol_kind_t yyarg[YYARGS_MAX];
  /* Cumulated lengths of YYARG.  */
  YYPTRDIFF_T yysize = 0;

  /* Actual size of YYARG. */
  int yycount = yy_syntax_error_arguments (yyctx, yyarg, YYARGS_MAX);
  if (yycount == YYENOMEM)
    return YYENOMEM;

  switch (yycount)
    {
#define YYCASE_(N, S)                       \
      case N:                               \
        yyformat = S;                       \
        break
    default: /* Avoid compiler warnings. */
      YYCASE_(0, YY_("syntax error"));
      YYCASE_(1, YY_("syntax error, unexpected %s"));
      YYCASE_(2, YY_("syntax error, unexpected %s, expecting %s"));
      YYCASE_(3, YY_("syntax error, unexpected %s, expecting %s or %s"));
      YYCASE_(4, YY_("syntax error, unexpected %s, expecting %s or %s or %s"));
      YYCASE_(5, YY_("syntax error, unexpected %s, expecting %s or %s or %s or %s"));
#undef YYCASE_
    }

  /* Compute error message size.  Don't count the "%s"s, but reserve
     room for the terminator.  */
  yysize = yystrlen (yyformat) - 2 * yycount + 1;
  {
    int yyi;
    for (yyi = 0; yyi < yycount; ++yyi)
      {
        YYPTRDIFF_T yysize1
          = yysize + yytnamerr (YY_NULLPTR, yytname[yyarg[yyi]]);
        if (yysize <= yysize1 && yysize1 <= YYSTACK_ALLOC_MAXIMUM)
          yysize = yysize1;
        else
          return YYENOMEM;
      }
  }

  if (*yymsg_alloc < yysize)
    {
      *yymsg_alloc = 2 * yysize;
      if (! (yysize <= *yymsg_alloc
             && *yymsg_alloc <= YYSTACK_ALLOC_MAXIMUM))
        *yymsg_alloc = YYSTACK_ALLOC_MAXIMUM;
      return -1;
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
          yyp += yytnamerr (yyp, yytname[yyarg[yyi++]]);
          yyformat += 2;
        }
      else
        {
          ++yyp;
          ++yyformat;
        }
  }
  return 0;
}


/*-----------------------------------------------.
| Release the memory associated to this symbol.  |
`-----------------------------------------------*/

static void
yydestruct (const char *yymsg,
            yysymbol_kind_t yykind, YYSTYPE *yyvaluep, YYLTYPE *yylocationp)
{
  YY_USE (yyvaluep);
  YY_USE (yylocationp);
  if (!yymsg)
    yymsg = "Deleting";
  YY_SYMBOL_PRINT (yymsg, yykind, yyvaluep, yylocationp);

  YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
  YY_USE (yykind);
  YY_IGNORE_MAYBE_UNINITIALIZED_END
}






/*----------.
| yyparse.  |
`----------*/

int
yyparse (void)
{
/* Lookahead token kind.  */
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
    int yynerrs = 0;

    yy_state_fast_t yystate = 0;
    /* Number of tokens to shift before error messages enabled.  */
    int yyerrstatus = 0;

    /* Refer to the stacks through separate pointers, to allow yyoverflow
       to reallocate them elsewhere.  */

    /* Their size.  */
    YYPTRDIFF_T yystacksize = YYINITDEPTH;

    /* The state stack: array, bottom, top.  */
    yy_state_t yyssa[YYINITDEPTH];
    yy_state_t *yyss = yyssa;
    yy_state_t *yyssp = yyss;

    /* The semantic value stack: array, bottom, top.  */
    YYSTYPE yyvsa[YYINITDEPTH];
    YYSTYPE *yyvs = yyvsa;
    YYSTYPE *yyvsp = yyvs;

    /* The location stack: array, bottom, top.  */
    YYLTYPE yylsa[YYINITDEPTH];
    YYLTYPE *yyls = yylsa;
    YYLTYPE *yylsp = yyls;

  int yyn;
  /* The return value of yyparse.  */
  int yyresult;
  /* Lookahead symbol kind.  */
  yysymbol_kind_t yytoken = YYSYMBOL_YYEMPTY;
  /* The variables used to return semantic value and location from the
     action routines.  */
  YYSTYPE yyval;
  YYLTYPE yyloc;

  /* The locations where the error started and ended.  */
  YYLTYPE yyerror_range[3];

  /* Buffer for error messages, and its allocated size.  */
  char yymsgbuf[128];
  char *yymsg = yymsgbuf;
  YYPTRDIFF_T yymsg_alloc = sizeof yymsgbuf;

#define YYPOPSTACK(N)   (yyvsp -= (N), yyssp -= (N), yylsp -= (N))

  /* The number of symbols on the RHS of the reduced rule.
     Keep to zero when no symbol should be popped.  */
  int yylen = 0;

  YYDPRINTF ((stderr, "Starting parse\n"));

  yychar = YYEMPTY; /* Cause a token to be read.  */

  yylsp[0] = yylloc;
  goto yysetstate;


/*------------------------------------------------------------.
| yynewstate -- push a new state, which is found in yystate.  |
`------------------------------------------------------------*/
yynewstate:
  /* In all cases, when you get here, the value and location stacks
     have just been pushed.  So pushing a state here evens the stacks.  */
  yyssp++;


/*--------------------------------------------------------------------.
| yysetstate -- set current state (the top of the stack) to yystate.  |
`--------------------------------------------------------------------*/
yysetstate:
  YYDPRINTF ((stderr, "Entering state %d\n", yystate));
  YY_ASSERT (0 <= yystate && yystate < YYNSTATES);
  YY_IGNORE_USELESS_CAST_BEGIN
  *yyssp = YY_CAST (yy_state_t, yystate);
  YY_IGNORE_USELESS_CAST_END
  YY_STACK_PRINT (yyss, yyssp);

  if (yyss + yystacksize - 1 <= yyssp)
#if !defined yyoverflow && !defined YYSTACK_RELOCATE
    YYNOMEM;
#else
    {
      /* Get the current used size of the three stacks, in elements.  */
      YYPTRDIFF_T yysize = yyssp - yyss + 1;

# if defined yyoverflow
      {
        /* Give user a chance to reallocate the stack.  Use copies of
           these so that the &'s don't force the real ones into
           memory.  */
        yy_state_t *yyss1 = yyss;
        YYSTYPE *yyvs1 = yyvs;
        YYLTYPE *yyls1 = yyls;

        /* Each stack pointer address is followed by the size of the
           data in use in that stack, in bytes.  This used to be a
           conditional around just the two extra args, but that might
           be undefined if yyoverflow is a macro.  */
        yyoverflow (YY_("memory exhausted"),
                    &yyss1, yysize * YYSIZEOF (*yyssp),
                    &yyvs1, yysize * YYSIZEOF (*yyvsp),
                    &yyls1, yysize * YYSIZEOF (*yylsp),
                    &yystacksize);
        yyss = yyss1;
        yyvs = yyvs1;
        yyls = yyls1;
      }
# else /* defined YYSTACK_RELOCATE */
      /* Extend the stack our own way.  */
      if (YYMAXDEPTH <= yystacksize)
        YYNOMEM;
      yystacksize *= 2;
      if (YYMAXDEPTH < yystacksize)
        yystacksize = YYMAXDEPTH;

      {
        yy_state_t *yyss1 = yyss;
        union yyalloc *yyptr =
          YY_CAST (union yyalloc *,
                   YYSTACK_ALLOC (YY_CAST (YYSIZE_T, YYSTACK_BYTES (yystacksize))));
        if (! yyptr)
          YYNOMEM;
        YYSTACK_RELOCATE (yyss_alloc, yyss);
        YYSTACK_RELOCATE (yyvs_alloc, yyvs);
        YYSTACK_RELOCATE (yyls_alloc, yyls);
#  undef YYSTACK_RELOCATE
        if (yyss1 != yyssa)
          YYSTACK_FREE (yyss1);
      }
# endif

      yyssp = yyss + yysize - 1;
      yyvsp = yyvs + yysize - 1;
      yylsp = yyls + yysize - 1;

      YY_IGNORE_USELESS_CAST_BEGIN
      YYDPRINTF ((stderr, "Stack size increased to %ld\n",
                  YY_CAST (long, yystacksize)));
      YY_IGNORE_USELESS_CAST_END

      if (yyss + yystacksize - 1 <= yyssp)
        YYABORT;
    }
#endif /* !defined yyoverflow && !defined YYSTACK_RELOCATE */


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

  /* YYCHAR is either empty, or end-of-input, or a valid lookahead.  */
  if (yychar == YYEMPTY)
    {
      YYDPRINTF ((stderr, "Reading a token\n"));
      yychar = yylex (&yylval, &yylloc);
    }

  if (yychar <= YYEOF)
    {
      yychar = YYEOF;
      yytoken = YYSYMBOL_YYEOF;
      YYDPRINTF ((stderr, "Now at end of input.\n"));
    }
  else if (yychar == YYerror)
    {
      /* The scanner already issued an error message, process directly
         to error recovery.  But do not keep the error token as
         lookahead, it is too special and may lead us to an endless
         loop in error recovery. */
      yychar = YYUNDEF;
      yytoken = YYSYMBOL_YYerror;
      yyerror_range[1] = yylloc;
      goto yyerrlab1;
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
  yystate = yyn;
  YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
  *++yyvsp = yylval;
  YY_IGNORE_MAYBE_UNINITIALIZED_END
  *++yylsp = yylloc;

  /* Discard the shifted token.  */
  yychar = YYEMPTY;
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
| yyreduce -- do a reduction.  |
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

  /* Default location. */
  YYLLOC_DEFAULT (yyloc, (yylsp - yylen), yylen);
  yyerror_range[1] = yyloc;
  YY_REDUCE_PRINT (yyn);
  switch (yyn)
    {
  case 2: /* start: stmt ';'  */
#line 77 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        parse_tree = (yyvsp[-1].sv_node);
        YYACCEPT;
    }
#line 1788 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 3: /* start: HELP  */
#line 82 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        parse_tree = std::make_shared<Help>();
        YYACCEPT;
    }
#line 1797 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 4: /* start: EXIT  */
#line 87 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        parse_tree = nullptr;
        YYACCEPT;
    }
#line 1806 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 5: /* start: T_EOF  */
#line 92 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        parse_tree = nullptr;
        YYACCEPT;
    }
#line 1815 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 9: /* stmt: EXPLAIN ANALYZE SELECT selector FROM tableList optWhereClause opt_order_clause  */
#line 103 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        auto conds = (yyvsp[-2].sv_table_list).conds;
        conds.insert(conds.end(), (yyvsp[-1].sv_conds).begin(), (yyvsp[-1].sv_conds).end());
        (yyval.sv_node) = std::make_shared<ExplainAnalyze>(std::make_shared<SelectStmt>((yyvsp[-4].sv_cols), (yyvsp[-2].sv_table_list).tabs, conds, (yyvsp[0].sv_orderby)));
    }
#line 1825 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 12: /* txnStmt: TXN_BEGIN  */
#line 114 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<TxnBegin>();
    }
#line 1833 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 13: /* txnStmt: TXN_COMMIT  */
#line 118 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<TxnCommit>();
    }
#line 1841 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 14: /* txnStmt: TXN_ABORT  */
#line 122 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<TxnAbort>();
    }
#line 1849 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 15: /* txnStmt: TXN_ROLLBACK  */
#line 126 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<TxnRollback>();
    }
#line 1857 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 16: /* dbStmt: SHOW TABLES  */
#line 133 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<ShowTables>();
    }
#line 1865 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 17: /* dbStmt: SHOW INDEX FROM tbName  */
#line 137 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<ShowIndex>((yyvsp[0].sv_str));
    }
#line 1873 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 18: /* setStmt: SET set_knob_type '=' VALUE_BOOL  */
#line 144 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<SetStmt>((yyvsp[-2].sv_setKnobType), (yyvsp[0].sv_bool));
    }
#line 1881 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 19: /* setStmt: SET TRANSACTION ISOLATION LEVEL isolation_level  */
#line 148 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<SetIsolationStmt>((yyvsp[0].sv_isolation_level));
    }
#line 1889 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 20: /* isolation_level: SNAPSHOT ISOLATION  */
#line 155 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_isolation_level) = ISO_SNAPSHOT;
    }
#line 1897 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 21: /* isolation_level: SERIALIZABLE  */
#line 159 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_isolation_level) = ISO_SERIALIZABLE;
    }
#line 1905 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 22: /* ddl: CREATE TABLE tbName '(' fieldList ')'  */
#line 166 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<CreateTable>((yyvsp[-3].sv_str), (yyvsp[-1].sv_fields));
    }
#line 1913 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 23: /* ddl: DROP TABLE tbName  */
#line 170 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<DropTable>((yyvsp[0].sv_str));
    }
#line 1921 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 24: /* ddl: DESC tbName  */
#line 174 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<DescTable>((yyvsp[0].sv_str));
    }
#line 1929 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 25: /* ddl: CREATE INDEX tbName '(' colNameList ')'  */
#line 178 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<CreateIndex>((yyvsp[-3].sv_str), (yyvsp[-1].sv_strs));
    }
#line 1937 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 26: /* ddl: DROP INDEX tbName '(' colNameList ')'  */
#line 182 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<DropIndex>((yyvsp[-3].sv_str), (yyvsp[-1].sv_strs));
    }
#line 1945 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 27: /* ddl: CREATE STATIC_CHECKPOINT  */
#line 186 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<StaticCheckpoint>();
    }
#line 1953 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 28: /* dml: INSERT INTO tbName VALUES '(' valueList ')'  */
#line 193 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<InsertStmt>((yyvsp[-4].sv_str), (yyvsp[-1].sv_vals));
    }
#line 1961 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 29: /* dml: DELETE FROM tbName optWhereClause  */
#line 197 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<DeleteStmt>((yyvsp[-1].sv_str), (yyvsp[0].sv_conds));
    }
#line 1969 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 30: /* dml: UPDATE tbName SET setClauses optWhereClause  */
#line 201 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<UpdateStmt>((yyvsp[-3].sv_str), (yyvsp[-1].sv_set_clauses), (yyvsp[0].sv_conds));
    }
#line 1977 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 31: /* dml: SELECT '*' FROM tableList optWhereClause opt_order_clause_list opt_limit_clause  */
#line 205 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        auto conds = (yyvsp[-3].sv_table_list).conds;
        conds.insert(conds.end(), (yyvsp[-2].sv_conds).begin(), (yyvsp[-2].sv_conds).end());
        (yyval.sv_node) = std::make_shared<SelectStmt>(std::vector<std::shared_ptr<Col>>{}, (yyvsp[-3].sv_table_list).tabs, conds, (yyvsp[-1].sv_orderbys), (yyvsp[0].sv_int));
    }
#line 1987 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 32: /* dml: SELECT select_item_list FROM tableList optWhereClause opt_group_clause opt_having_clause opt_order_clause_list opt_limit_clause  */
#line 211 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        auto conds = (yyvsp[-5].sv_table_list).conds;
        conds.insert(conds.end(), (yyvsp[-4].sv_conds).begin(), (yyvsp[-4].sv_conds).end());
        (yyval.sv_node) = std::make_shared<SelectStmt>((yyvsp[-7].sv_select_items), (yyvsp[-5].sv_table_list).tabs, conds, (yyvsp[-3].sv_cols), (yyvsp[-2].sv_conds), (yyvsp[-1].sv_orderbys), (yyvsp[0].sv_int));
    }
#line 1997 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 33: /* dml: SELECT '*' FROM '(' unionList ')' optAlias opt_order_clause_list  */
#line 217 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<UnionSelect>((yyvsp[-3].sv_selects), (yyvsp[-1].sv_str), (yyvsp[0].sv_orderbys));
    }
#line 2005 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 34: /* selectNoOrder: SELECT selector FROM tableList optWhereClause  */
#line 224 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        auto conds = (yyvsp[-1].sv_table_list).conds;
        conds.insert(conds.end(), (yyvsp[0].sv_conds).begin(), (yyvsp[0].sv_conds).end());
        (yyval.sv_select) = std::make_shared<SelectStmt>((yyvsp[-3].sv_cols), (yyvsp[-1].sv_table_list).tabs, conds, nullptr);
    }
#line 2015 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 35: /* unionList: selectNoOrder UNION selectNoOrder  */
#line 233 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_selects) = std::vector<std::shared_ptr<SelectStmt>>{(yyvsp[-2].sv_select), (yyvsp[0].sv_select)};
    }
#line 2023 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 36: /* unionList: unionList UNION selectNoOrder  */
#line 237 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyvsp[-2].sv_selects).push_back((yyvsp[0].sv_select));
        (yyval.sv_selects) = (yyvsp[-2].sv_selects);
    }
#line 2032 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 37: /* fieldList: field  */
#line 245 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_fields) = std::vector<std::shared_ptr<Field>>{(yyvsp[0].sv_field)};
    }
#line 2040 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 38: /* fieldList: fieldList ',' field  */
#line 249 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_fields).push_back((yyvsp[0].sv_field));
    }
#line 2048 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 39: /* colNameList: colName  */
#line 256 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_strs) = std::vector<std::string>{(yyvsp[0].sv_str)};
    }
#line 2056 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 40: /* colNameList: colNameList ',' colName  */
#line 260 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_strs).push_back((yyvsp[0].sv_str));
    }
#line 2064 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 41: /* field: colName type  */
#line 267 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_field) = std::make_shared<ColDef>((yyvsp[-1].sv_str), (yyvsp[0].sv_type_len));
    }
#line 2072 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 42: /* type: INT  */
#line 274 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_type_len) = std::make_shared<TypeLen>(SV_TYPE_INT, sizeof(int));
    }
#line 2080 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 43: /* type: CHAR '(' VALUE_INT ')'  */
#line 278 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_type_len) = std::make_shared<TypeLen>(SV_TYPE_STRING, (yyvsp[-1].sv_int));
    }
#line 2088 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 44: /* type: FLOAT  */
#line 282 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_type_len) = std::make_shared<TypeLen>(SV_TYPE_FLOAT, sizeof(float));
    }
#line 2096 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 45: /* valueList: value  */
#line 289 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_vals) = std::vector<std::shared_ptr<Value>>{(yyvsp[0].sv_val)};
    }
#line 2104 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 46: /* valueList: valueList ',' value  */
#line 293 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_vals).push_back((yyvsp[0].sv_val));
    }
#line 2112 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 47: /* value: VALUE_INT  */
#line 300 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_val) = std::make_shared<IntLit>((yyvsp[0].sv_int));
    }
#line 2120 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 48: /* value: VALUE_FLOAT  */
#line 304 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_val) = std::make_shared<FloatLit>((yyvsp[0].sv_float));
    }
#line 2128 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 49: /* value: VALUE_STRING  */
#line 308 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_val) = std::make_shared<StringLit>((yyvsp[0].sv_str));
    }
#line 2136 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 50: /* value: VALUE_BOOL  */
#line 312 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_val) = std::make_shared<BoolLit>((yyvsp[0].sv_bool));
    }
#line 2144 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 51: /* value: PARAM  */
#line 316 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_val) = std::make_shared<ParamRef>((yyvsp[0].sv_int));
    }
#line 2152 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 52: /* condition: expr op expr  */
#line 323 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_cond) = std::make_shared<BinaryExpr>((yyvsp[-2].sv_expr), (yyvsp[-1].sv_comp_op), (yyvsp[0].sv_expr));
    }
#line 2160 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 53: /* optWhereClause: %empty  */
#line 329 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
                      { /* ignore*/ }
#line 2166 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 54: /* optWhereClause: WHERE whereClause  */
#line 331 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_conds) = (yyvsp[0].sv_conds);
    }
#line 2174 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 55: /* whereClause: condition  */
#line 338 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_conds) = std::vector<std::shared_ptr<BinaryExpr>>{(yyvsp[0].sv_cond)};
    }
#line 2182 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 56: /* whereClause: whereClause AND condition  */
#line 342 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_conds).push_back((yyvsp[0].sv_cond));
    }
#line 2190 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 57: /* col: tbName '.' colName  */
#line 349 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_col) = std::make_shared<Col>((yyvsp[-2].sv_str), (yyvsp[0].sv_str));
    }
#line 2198 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 58: /* col: colName  */
#line 353 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_col) = std::make_shared<Col>("", (yyvsp[0].sv_str));
    }
#line 2206 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 59: /* colList: col  */
#line 360 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_cols) = std::vector<std::shared_ptr<Col>>{(yyvsp[0].sv_col)};
    }
#line 2214 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 60: /* colList: colList ',' col  */
#line 364 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_cols).push_back((yyvsp[0].sv_col));
    }
#line 2222 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 61: /* op: '='  */
#line 371 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_comp_op) = SV_OP_EQ;
    }
#line 2230 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 62: /* op: '<'  */
#line 375 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_comp_op) = SV_OP_LT;
    }
#line 2238 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 63: /* op: '>'  */
#line 379 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_comp_op) = SV_OP_GT;
    }
#line 2246 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 64: /* op: NEQ  */
#line 383 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_comp_op) = SV_OP_NE;
    }
#line 2254 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 65: /* op: LEQ  */
#line 387 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_comp_op) = SV_OP_LE;
    }
#line 2262 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 66: /* op: GEQ  */
#line 391 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_comp_op) = SV_OP_GE;
    }
#line 2270 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 67: /* expr: predicateValue  */
#line 398 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_expr) = (yyvsp[0].sv_expr);
    }
#line 2278 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 68: /* expr: col  */
#line 402 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_expr) = std::static_pointer_cast<Expr>((yyvsp[0].sv_col));
    }
#line 2286 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 69: /* expr: agg_func '(' col ')'  */
#line 406 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_expr) = std::static_pointer_cast<Expr>(std::make_shared<AggExpr>((yyvsp[-3].sv_agg_type), (yyvsp[-1].sv_col), false));
    }
#line 2294 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 70: /* expr: COUNT '(' col ')'  */
#line 410 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_expr) = std::static_pointer_cast<Expr>(std::make_shared<AggExpr>(AGG_COUNT, (yyvsp[-1].sv_col), false));
    }
#line 2302 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 71: /* expr: COUNT '(' DISTINCT col ')'  */
#line 414 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_expr) = std::static_pointer_cast<Expr>(std::make_shared<AggExpr>(AGG_COUNT, (yyvsp[-1].sv_col), false, true));
    }
#line 2310 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 72: /* expr: COUNT '(' DISTINCT '(' col ')' ')'  */
#line 418 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_expr) = std::static_pointer_cast<Expr>(std::make_shared<AggExpr>(AGG_COUNT, (yyvsp[-2].sv_col), false, true));
    }
#line 2318 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 73: /* expr: COUNT '(' '*' ')'  */
#line 422 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_expr) = std::static_pointer_cast<Expr>(std::make_shared<AggExpr>(AGG_COUNT, nullptr, true));
    }
#line 2326 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 74: /* predicateValue: value  */
#line 429 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_expr) = std::static_pointer_cast<Expr>((yyvsp[0].sv_val));
    }
#line 2334 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 75: /* predicateValue: predicateValue '+' value  */
#line 433 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_expr) = std::static_pointer_cast<Expr>(std::make_shared<ArithExpr>((yyvsp[-2].sv_expr), '+', (yyvsp[0].sv_val)));
    }
#line 2342 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 76: /* predicateValue: predicateValue '-' value  */
#line 437 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_expr) = std::static_pointer_cast<Expr>(std::make_shared<ArithExpr>((yyvsp[-2].sv_expr), '-', (yyvsp[0].sv_val)));
    }
#line 2350 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 77: /* predicateValue: predicateValue value  */
#line 441 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        // The lexer keeps a sign attached to an adjacent numeric literal, so
        // "$1-20" arrives as PARAM followed by VALUE_INT(-20).
        (yyval.sv_expr) = std::static_pointer_cast<Expr>(std::make_shared<ArithExpr>((yyvsp[-1].sv_expr), '+', (yyvsp[0].sv_val)));
    }
#line 2360 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 78: /* predicateValue: '(' predicateValue ')'  */
#line 447 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_expr) = (yyvsp[-1].sv_expr);
    }
#line 2368 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 79: /* setExpr: value  */
#line 454 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_expr) = std::static_pointer_cast<Expr>((yyvsp[0].sv_val));
    }
#line 2376 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 80: /* setExpr: col  */
#line 458 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_expr) = std::static_pointer_cast<Expr>((yyvsp[0].sv_col));
    }
#line 2384 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 81: /* setExpr: setExpr '+' value  */
#line 462 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_expr) = std::static_pointer_cast<Expr>(std::make_shared<ArithExpr>((yyvsp[-2].sv_expr), '+', (yyvsp[0].sv_val)));
    }
#line 2392 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 82: /* setExpr: setExpr '-' value  */
#line 466 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_expr) = std::static_pointer_cast<Expr>(std::make_shared<ArithExpr>((yyvsp[-2].sv_expr), '-', (yyvsp[0].sv_val)));
    }
#line 2400 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 83: /* setExpr: setExpr value  */
#line 470 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_expr) = std::static_pointer_cast<Expr>(std::make_shared<ArithExpr>((yyvsp[-1].sv_expr), '+', (yyvsp[0].sv_val)));
    }
#line 2408 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 84: /* setExpr: value '+' col  */
#line 474 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_expr) = std::static_pointer_cast<Expr>(std::make_shared<ArithExpr>((yyvsp[-2].sv_val), '+', (yyvsp[0].sv_col)));
    }
#line 2416 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 85: /* setClauses: setClause  */
#line 481 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_set_clauses) = std::vector<std::shared_ptr<SetClause>>{(yyvsp[0].sv_set_clause)};
    }
#line 2424 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 86: /* setClauses: setClauses ',' setClause  */
#line 485 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_set_clauses).push_back((yyvsp[0].sv_set_clause));
    }
#line 2432 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 87: /* setClause: colName '=' setExpr  */
#line 492 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_set_clause) = std::make_shared<SetClause>((yyvsp[-2].sv_str), (yyvsp[0].sv_expr));
    }
#line 2440 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 88: /* selector: '*'  */
#line 499 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_cols) = {};
    }
#line 2448 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 90: /* select_item: col optAlias  */
#line 507 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_select_item) = std::make_shared<SelectItem>(std::static_pointer_cast<Expr>((yyvsp[-1].sv_col)), (yyvsp[0].sv_str));
    }
#line 2456 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 91: /* select_item: agg_func '(' col ')' optAlias  */
#line 511 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_select_item) = std::make_shared<SelectItem>(
            std::static_pointer_cast<Expr>(std::make_shared<AggExpr>((yyvsp[-4].sv_agg_type), (yyvsp[-2].sv_col), false)), (yyvsp[0].sv_str));
    }
#line 2465 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 92: /* select_item: COUNT '(' col ')' optAlias  */
#line 516 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_select_item) = std::make_shared<SelectItem>(
            std::static_pointer_cast<Expr>(std::make_shared<AggExpr>(AGG_COUNT, (yyvsp[-2].sv_col), false)), (yyvsp[0].sv_str));
    }
#line 2474 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 93: /* select_item: COUNT '(' DISTINCT col ')' optAlias  */
#line 521 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_select_item) = std::make_shared<SelectItem>(
            std::static_pointer_cast<Expr>(std::make_shared<AggExpr>(AGG_COUNT, (yyvsp[-2].sv_col), false, true)), (yyvsp[0].sv_str));
    }
#line 2483 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 94: /* select_item: COUNT '(' DISTINCT '(' col ')' ')' optAlias  */
#line 526 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_select_item) = std::make_shared<SelectItem>(
            std::static_pointer_cast<Expr>(std::make_shared<AggExpr>(AGG_COUNT, (yyvsp[-3].sv_col), false, true)), (yyvsp[0].sv_str));
    }
#line 2492 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 95: /* select_item: COUNT '(' '*' ')' optAlias  */
#line 531 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_select_item) = std::make_shared<SelectItem>(
            std::static_pointer_cast<Expr>(std::make_shared<AggExpr>(AGG_COUNT, nullptr, true)), (yyvsp[0].sv_str));
    }
#line 2501 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 96: /* select_item_list: select_item  */
#line 539 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_select_items) = std::vector<std::shared_ptr<SelectItem>>{(yyvsp[0].sv_select_item)};
    }
#line 2509 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 97: /* select_item_list: select_item_list ',' select_item  */
#line 543 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyvsp[-2].sv_select_items).push_back((yyvsp[0].sv_select_item));
        (yyval.sv_select_items) = (yyvsp[-2].sv_select_items);
    }
#line 2518 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 98: /* agg_func: MAX  */
#line 550 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
          { (yyval.sv_agg_type) = AGG_MAX; }
#line 2524 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 99: /* agg_func: MIN  */
#line 551 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
          { (yyval.sv_agg_type) = AGG_MIN; }
#line 2530 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 100: /* agg_func: SUM  */
#line 552 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
          { (yyval.sv_agg_type) = AGG_SUM; }
#line 2536 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 101: /* agg_func: AVG  */
#line 553 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
          { (yyval.sv_agg_type) = AGG_AVG; }
#line 2542 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 102: /* opt_group_clause: GROUP BY colList  */
#line 558 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_cols) = (yyvsp[0].sv_cols);
    }
#line 2550 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 103: /* opt_group_clause: %empty  */
#line 561 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
                    { (yyval.sv_cols) = {}; }
#line 2556 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 104: /* opt_having_clause: HAVING whereClause  */
#line 566 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_conds) = (yyvsp[0].sv_conds);
    }
#line 2564 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 105: /* opt_having_clause: %empty  */
#line 569 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
                    { (yyval.sv_conds) = {}; }
#line 2570 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 106: /* tableList: tableRef  */
#line 574 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_table_list).tabs = std::vector<TableRef>{(yyvsp[0].sv_table_ref)};
    }
#line 2578 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 107: /* tableList: tableList ',' tableRef  */
#line 578 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyvsp[-2].sv_table_list).tabs.push_back((yyvsp[0].sv_table_ref));
        (yyval.sv_table_list) = (yyvsp[-2].sv_table_list);
    }
#line 2587 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 108: /* tableList: tableList JOIN tableRef ON whereClause  */
#line 583 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyvsp[-4].sv_table_list).tabs.push_back((yyvsp[-2].sv_table_ref));
        (yyvsp[-4].sv_table_list).conds.insert((yyvsp[-4].sv_table_list).conds.end(), (yyvsp[0].sv_conds).begin(), (yyvsp[0].sv_conds).end());
        (yyval.sv_table_list) = (yyvsp[-4].sv_table_list);
    }
#line 2597 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 109: /* tableList: tableList JOIN tableRef  */
#line 589 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyvsp[-2].sv_table_list).tabs.push_back((yyvsp[0].sv_table_ref));
        (yyval.sv_table_list) = (yyvsp[-2].sv_table_list);
    }
#line 2606 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 110: /* tableRef: tbName optAlias  */
#line 597 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_table_ref).tab_name = (yyvsp[-1].sv_str);
        (yyval.sv_table_ref).alias = (yyvsp[0].sv_str);
    }
#line 2615 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 111: /* optAlias: %empty  */
#line 604 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
                      { (yyval.sv_str) = ""; }
#line 2621 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 112: /* optAlias: AS tbName  */
#line 606 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_str) = (yyvsp[0].sv_str);
    }
#line 2629 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 113: /* optAlias: tbName  */
#line 610 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_str) = (yyvsp[0].sv_str);
    }
#line 2637 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 114: /* opt_order_clause: ORDER BY order_clause  */
#line 617 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_orderby) = (yyvsp[0].sv_orderby);
    }
#line 2645 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 115: /* opt_order_clause: %empty  */
#line 620 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
                      { /* ignore*/ }
#line 2651 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 116: /* opt_order_clause_list: ORDER BY order_clause_items  */
#line 625 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_orderbys) = (yyvsp[0].sv_orderbys);
    }
#line 2659 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 117: /* opt_order_clause_list: %empty  */
#line 628 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
                      { (yyval.sv_orderbys) = {}; }
#line 2665 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 118: /* opt_limit_clause: LIMIT VALUE_INT  */
#line 633 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_int) = (yyvsp[0].sv_int);
    }
#line 2673 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 119: /* opt_limit_clause: LIMIT PARAM  */
#line 637 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        // Values <= -2 encode a zero-based prepared parameter index. SelectStmt
        // decodes the marker while retaining zero as the schema-build limit.
        (yyval.sv_int) = -(yyvsp[0].sv_int) - 1;
    }
#line 2683 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 120: /* opt_limit_clause: %empty  */
#line 642 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
                      { (yyval.sv_int) = -1; }
#line 2689 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 121: /* order_clause_items: order_clause  */
#line 647 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_orderbys) = std::vector<std::shared_ptr<OrderBy>>{(yyvsp[0].sv_orderby)};
    }
#line 2697 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 122: /* order_clause_items: order_clause_items ',' order_clause  */
#line 651 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyvsp[-2].sv_orderbys).push_back((yyvsp[0].sv_orderby));
        (yyval.sv_orderbys) = (yyvsp[-2].sv_orderbys);
    }
#line 2706 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 123: /* order_clause: col opt_asc_desc  */
#line 659 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
    {
        (yyval.sv_orderby) = std::make_shared<OrderBy>((yyvsp[-1].sv_col), (yyvsp[0].sv_orderby_dir));
    }
#line 2714 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 124: /* opt_asc_desc: ASC  */
#line 665 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
                 { (yyval.sv_orderby_dir) = OrderBy_ASC;     }
#line 2720 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 125: /* opt_asc_desc: DESC  */
#line 666 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
                 { (yyval.sv_orderby_dir) = OrderBy_DESC;    }
#line 2726 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 126: /* opt_asc_desc: %empty  */
#line 667 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
            { (yyval.sv_orderby_dir) = OrderBy_DEFAULT; }
#line 2732 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 127: /* set_knob_type: ENABLE_NESTLOOP  */
#line 671 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
                    { (yyval.sv_setKnobType) = EnableNestLoop; }
#line 2738 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;

  case 128: /* set_knob_type: ENABLE_SORTMERGE  */
#line 672 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"
                         { (yyval.sv_setKnobType) = EnableSortMerge; }
#line 2744 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"
    break;


#line 2748 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.tab.cpp"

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
  YY_SYMBOL_PRINT ("-> $$ =", YY_CAST (yysymbol_kind_t, yyr1[yyn]), &yyval, &yyloc);

  YYPOPSTACK (yylen);
  yylen = 0;

  *++yyvsp = yyval;
  *++yylsp = yyloc;

  /* Now 'shift' the result of the reduction.  Determine what state
     that goes to, based on the state we popped back to and the rule
     number reduced by.  */
  {
    const int yylhs = yyr1[yyn] - YYNTOKENS;
    const int yyi = yypgoto[yylhs] + *yyssp;
    yystate = (0 <= yyi && yyi <= YYLAST && yycheck[yyi] == *yyssp
               ? yytable[yyi]
               : yydefgoto[yylhs]);
  }

  goto yynewstate;


/*--------------------------------------.
| yyerrlab -- here on detecting error.  |
`--------------------------------------*/
yyerrlab:
  /* Make sure we have latest lookahead translation.  See comments at
     user semantic actions for why this is necessary.  */
  yytoken = yychar == YYEMPTY ? YYSYMBOL_YYEMPTY : YYTRANSLATE (yychar);
  /* If not already recovering from an error, report this error.  */
  if (!yyerrstatus)
    {
      ++yynerrs;
      {
        yypcontext_t yyctx
          = {yyssp, yytoken, &yylloc};
        char const *yymsgp = YY_("syntax error");
        int yysyntax_error_status;
        yysyntax_error_status = yysyntax_error (&yymsg_alloc, &yymsg, &yyctx);
        if (yysyntax_error_status == 0)
          yymsgp = yymsg;
        else if (yysyntax_error_status == -1)
          {
            if (yymsg != yymsgbuf)
              YYSTACK_FREE (yymsg);
            yymsg = YY_CAST (char *,
                             YYSTACK_ALLOC (YY_CAST (YYSIZE_T, yymsg_alloc)));
            if (yymsg)
              {
                yysyntax_error_status
                  = yysyntax_error (&yymsg_alloc, &yymsg, &yyctx);
                yymsgp = yymsg;
              }
            else
              {
                yymsg = yymsgbuf;
                yymsg_alloc = sizeof yymsgbuf;
                yysyntax_error_status = YYENOMEM;
              }
          }
        yyerror (&yylloc, yymsgp);
        if (yysyntax_error_status == YYENOMEM)
          YYNOMEM;
      }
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
  /* Pacify compilers when the user code never invokes YYERROR and the
     label yyerrorlab therefore never appears in user code.  */
  if (0)
    YYERROR;
  ++yynerrs;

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

  /* Pop stack until we find a state that shifts the error token.  */
  for (;;)
    {
      yyn = yypact[yystate];
      if (!yypact_value_is_default (yyn))
        {
          yyn += YYSYMBOL_YYerror;
          if (0 <= yyn && yyn <= YYLAST && yycheck[yyn] == YYSYMBOL_YYerror)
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
                  YY_ACCESSING_SYMBOL (yystate), yyvsp, yylsp);
      YYPOPSTACK (1);
      yystate = *yyssp;
      YY_STACK_PRINT (yyss, yyssp);
    }

  YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
  *++yyvsp = yylval;
  YY_IGNORE_MAYBE_UNINITIALIZED_END

  yyerror_range[2] = yylloc;
  ++yylsp;
  YYLLOC_DEFAULT (*yylsp, yyerror_range, 2);

  /* Shift the error token.  */
  YY_SYMBOL_PRINT ("Shifting", YY_ACCESSING_SYMBOL (yyn), yyvsp, yylsp);

  yystate = yyn;
  goto yynewstate;


/*-------------------------------------.
| yyacceptlab -- YYACCEPT comes here.  |
`-------------------------------------*/
yyacceptlab:
  yyresult = 0;
  goto yyreturnlab;


/*-----------------------------------.
| yyabortlab -- YYABORT comes here.  |
`-----------------------------------*/
yyabortlab:
  yyresult = 1;
  goto yyreturnlab;


/*-----------------------------------------------------------.
| yyexhaustedlab -- YYNOMEM (memory exhaustion) comes here.  |
`-----------------------------------------------------------*/
yyexhaustedlab:
  yyerror (&yylloc, YY_("memory exhausted"));
  yyresult = 2;
  goto yyreturnlab;


/*----------------------------------------------------------.
| yyreturnlab -- parsing is finished, clean up and return.  |
`----------------------------------------------------------*/
yyreturnlab:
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
                  YY_ACCESSING_SYMBOL (+*yyssp), yyvsp, yylsp);
      YYPOPSTACK (1);
    }
#ifndef yyoverflow
  if (yyss != yyssa)
    YYSTACK_FREE (yyss);
#endif
  if (yymsg != yymsgbuf)
    YYSTACK_FREE (yymsg);
  return yyresult;
}

#line 678 "/home/workspace/rmdb_fix_aggregate_test2/src/parser/yacc.y"

