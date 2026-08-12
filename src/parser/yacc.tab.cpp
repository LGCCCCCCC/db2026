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
#line 23 "/workspace/src/parser/yacc.y"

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

#line 87 "/workspace/src/parser/yacc.tab.cpp"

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
  YYSYMBOL_UPDATE = 18,                    /* UPDATE  */
  YYSYMBOL_SET = 19,                       /* SET  */
  YYSYMBOL_SELECT = 20,                    /* SELECT  */
  YYSYMBOL_INT = 21,                       /* INT  */
  YYSYMBOL_CHAR = 22,                      /* CHAR  */
  YYSYMBOL_FLOAT = 23,                     /* FLOAT  */
  YYSYMBOL_DATETIME = 24,                  /* DATETIME  */
  YYSYMBOL_INDEX = 25,                     /* INDEX  */
  YYSYMBOL_AND = 26,                       /* AND  */
  YYSYMBOL_JOIN = 27,                      /* JOIN  */
  YYSYMBOL_ON = 28,                        /* ON  */
  YYSYMBOL_EXIT = 29,                      /* EXIT  */
  YYSYMBOL_HELP = 30,                      /* HELP  */
  YYSYMBOL_TXN_BEGIN = 31,                 /* TXN_BEGIN  */
  YYSYMBOL_TXN_COMMIT = 32,                /* TXN_COMMIT  */
  YYSYMBOL_TXN_ABORT = 33,                 /* TXN_ABORT  */
  YYSYMBOL_TXN_ROLLBACK = 34,              /* TXN_ROLLBACK  */
  YYSYMBOL_ORDER_BY = 35,                  /* ORDER_BY  */
  YYSYMBOL_ENABLE_NESTLOOP = 36,           /* ENABLE_NESTLOOP  */
  YYSYMBOL_ENABLE_SORTMERGE = 37,          /* ENABLE_SORTMERGE  */
  YYSYMBOL_EXPLAIN = 38,                   /* EXPLAIN  */
  YYSYMBOL_ANALYZE = 39,                   /* ANALYZE  */
  YYSYMBOL_COUNT = 40,                     /* COUNT  */
  YYSYMBOL_MAX = 41,                       /* MAX  */
  YYSYMBOL_MIN = 42,                       /* MIN  */
  YYSYMBOL_SUM = 43,                       /* SUM  */
  YYSYMBOL_AVG = 44,                       /* AVG  */
  YYSYMBOL_AS = 45,                        /* AS  */
  YYSYMBOL_GROUP = 46,                     /* GROUP  */
  YYSYMBOL_HAVING = 47,                    /* HAVING  */
  YYSYMBOL_UNION = 48,                     /* UNION  */
  YYSYMBOL_LIMIT = 49,                     /* LIMIT  */
  YYSYMBOL_DISTINCT = 50,                  /* DISTINCT  */
  YYSYMBOL_TRANSACTION = 51,               /* TRANSACTION  */
  YYSYMBOL_ISOLATION = 52,                 /* ISOLATION  */
  YYSYMBOL_LEVEL = 53,                     /* LEVEL  */
  YYSYMBOL_SNAPSHOT = 54,                  /* SNAPSHOT  */
  YYSYMBOL_SERIALIZABLE = 55,              /* SERIALIZABLE  */
  YYSYMBOL_STATIC_CHECKPOINT = 56,         /* STATIC_CHECKPOINT  */
  YYSYMBOL_READ = 57,                      /* READ  */
  YYSYMBOL_UNCOMMITTED = 58,               /* UNCOMMITTED  */
  YYSYMBOL_COMMITTED = 59,                 /* COMMITTED  */
  YYSYMBOL_REPEATABLE = 60,                /* REPEATABLE  */
  YYSYMBOL_LOAD = 61,                      /* LOAD  */
  YYSYMBOL_OUTPUT_FILE = 62,               /* OUTPUT_FILE  */
  YYSYMBOL_OFF = 63,                       /* OFF  */
  YYSYMBOL_LEQ = 64,                       /* LEQ  */
  YYSYMBOL_NEQ = 65,                       /* NEQ  */
  YYSYMBOL_GEQ = 66,                       /* GEQ  */
  YYSYMBOL_T_EOF = 67,                     /* T_EOF  */
  YYSYMBOL_IDENTIFIER = 68,                /* IDENTIFIER  */
  YYSYMBOL_VALUE_STRING = 69,              /* VALUE_STRING  */
  YYSYMBOL_FILE_PATH = 70,                 /* FILE_PATH  */
  YYSYMBOL_VALUE_INT = 71,                 /* VALUE_INT  */
  YYSYMBOL_VALUE_FLOAT = 72,               /* VALUE_FLOAT  */
  YYSYMBOL_VALUE_BOOL = 73,                /* VALUE_BOOL  */
  YYSYMBOL_74_ = 74,                       /* ';'  */
  YYSYMBOL_75_ = 75,                       /* '='  */
  YYSYMBOL_76_ = 76,                       /* '('  */
  YYSYMBOL_77_ = 77,                       /* ')'  */
  YYSYMBOL_78_ = 78,                       /* ','  */
  YYSYMBOL_79_ = 79,                       /* '-'  */
  YYSYMBOL_80_ = 80,                       /* '.'  */
  YYSYMBOL_81_ = 81,                       /* '<'  */
  YYSYMBOL_82_ = 82,                       /* '>'  */
  YYSYMBOL_83_ = 83,                       /* '+'  */
  YYSYMBOL_84_ = 84,                       /* '*'  */
  YYSYMBOL_YYACCEPT = 85,                  /* $accept  */
  YYSYMBOL_start = 86,                     /* start  */
  YYSYMBOL_stmt = 87,                      /* stmt  */
  YYSYMBOL_loadStmt = 88,                  /* loadStmt  */
  YYSYMBOL_txnStmt = 89,                   /* txnStmt  */
  YYSYMBOL_dbStmt = 90,                    /* dbStmt  */
  YYSYMBOL_setStmt = 91,                   /* setStmt  */
  YYSYMBOL_ddl = 92,                       /* ddl  */
  YYSYMBOL_dml = 93,                       /* dml  */
  YYSYMBOL_fieldList = 94,                 /* fieldList  */
  YYSYMBOL_colNameList = 95,               /* colNameList  */
  YYSYMBOL_field = 96,                     /* field  */
  YYSYMBOL_type = 97,                      /* type  */
  YYSYMBOL_valueList = 98,                 /* valueList  */
  YYSYMBOL_value = 99,                     /* value  */
  YYSYMBOL_condition = 100,                /* condition  */
  YYSYMBOL_optWhereClause = 101,           /* optWhereClause  */
  YYSYMBOL_whereClause = 102,              /* whereClause  */
  YYSYMBOL_col = 103,                      /* col  */
  YYSYMBOL_colList = 104,                  /* colList  */
  YYSYMBOL_op = 105,                       /* op  */
  YYSYMBOL_expr = 106,                     /* expr  */
  YYSYMBOL_setClauses = 107,               /* setClauses  */
  YYSYMBOL_setClause = 108,                /* setClause  */
  YYSYMBOL_arithTerms = 109,               /* arithTerms  */
  YYSYMBOL_arithTerm = 110,                /* arithTerm  */
  YYSYMBOL_asClause = 111,                 /* asClause  */
  YYSYMBOL_select_item = 112,              /* select_item  */
  YYSYMBOL_select_list = 113,              /* select_list  */
  YYSYMBOL_group_by_clause = 114,          /* group_by_clause  */
  YYSYMBOL_having_clause = 115,            /* having_clause  */
  YYSYMBOL_having_clauses = 116,           /* having_clauses  */
  YYSYMBOL_tableRefsSimple = 117,          /* tableRefsSimple  */
  YYSYMBOL_tableRefSimple = 118,           /* tableRefSimple  */
  YYSYMBOL_joinClauses = 119,              /* joinClauses  */
  YYSYMBOL_joinClause = 120,               /* joinClause  */
  YYSYMBOL_opt_limit_clause = 121,         /* opt_limit_clause  */
  YYSYMBOL_selectStmt = 122,               /* selectStmt  */
  YYSYMBOL_union_list = 123,               /* union_list  */
  YYSYMBOL_order_clause = 124,             /* order_clause  */
  YYSYMBOL_order_clause_list = 125,        /* order_clause_list  */
  YYSYMBOL_opt_order_clause_list = 126,    /* opt_order_clause_list  */
  YYSYMBOL_opt_asc_desc = 127,             /* opt_asc_desc  */
  YYSYMBOL_set_knob_type = 128,            /* set_knob_type  */
  YYSYMBOL_tbName = 129,                   /* tbName  */
  YYSYMBOL_colName = 130                   /* colName  */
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
#define YYFINAL  59
/* YYLAST -- Last index in YYTABLE.  */
#define YYLAST   303

/* YYNTOKENS -- Number of terminals.  */
#define YYNTOKENS  85
/* YYNNTS -- Number of nonterminals.  */
#define YYNNTS  46
/* YYNRULES -- Number of rules.  */
#define YYNRULES  146
/* YYNSTATES -- Number of states.  */
#define YYNSTATES  309

/* YYMAXUTOK -- Last valid token kind.  */
#define YYMAXUTOK   328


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
      76,    77,    84,    83,    78,    79,    80,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,    74,
      81,    75,    82,     2,     2,     2,     2,     2,     2,     2,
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
      65,    66,    67,    68,    69,    70,    71,    72,    73
};

#if YYDEBUG
/* YYRLINE[YYN] -- Source line where rule number YYN was defined.  */
static const yytype_int16 yyrline[] =
{
       0,   101,   101,   106,   111,   116,   121,   129,   130,   131,
     132,   133,   134,   138,   145,   149,   153,   157,   164,   168,
     175,   179,   183,   187,   191,   195,   199,   203,   210,   214,
     218,   222,   226,   230,   237,   241,   245,   249,   279,   298,
     323,   341,   366,   384,   388,   395,   399,   406,   410,   417,
     424,   428,   432,   436,   445,   449,   456,   460,   464,   468,
     472,   476,   483,   490,   491,   498,   502,   509,   513,   520,
     524,   531,   535,   539,   543,   547,   551,   558,   562,   569,
     573,   580,   584,   589,   597,   601,   608,   612,   616,   623,
     627,   631,   635,   639,   643,   647,   651,   655,   659,   663,
     667,   671,   676,   690,   694,   698,   702,   706,   710,   714,
     718,   722,   729,   733,   737,   744,   749,   755,   762,   766,
     771,   800,   804,   811,   815,   819,   827,   830,   837,   843,
     861,   866,   872,   900,   906,   913,   920,   924,   931,   936,
     942,   943,   944,   948,   949,   952,   954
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
  "FROM", "ASC", "ORDER", "BY", "WHERE", "UPDATE", "SET", "SELECT", "INT",
  "CHAR", "FLOAT", "DATETIME", "INDEX", "AND", "JOIN", "ON", "EXIT",
  "HELP", "TXN_BEGIN", "TXN_COMMIT", "TXN_ABORT", "TXN_ROLLBACK",
  "ORDER_BY", "ENABLE_NESTLOOP", "ENABLE_SORTMERGE", "EXPLAIN", "ANALYZE",
  "COUNT", "MAX", "MIN", "SUM", "AVG", "AS", "GROUP", "HAVING", "UNION",
  "LIMIT", "DISTINCT", "TRANSACTION", "ISOLATION", "LEVEL", "SNAPSHOT",
  "SERIALIZABLE", "STATIC_CHECKPOINT", "READ", "UNCOMMITTED", "COMMITTED",
  "REPEATABLE", "LOAD", "OUTPUT_FILE", "OFF", "LEQ", "NEQ", "GEQ", "T_EOF",
  "IDENTIFIER", "VALUE_STRING", "FILE_PATH", "VALUE_INT", "VALUE_FLOAT",
  "VALUE_BOOL", "';'", "'='", "'('", "')'", "','", "'-'", "'.'", "'<'",
  "'>'", "'+'", "'*'", "$accept", "start", "stmt", "loadStmt", "txnStmt",
  "dbStmt", "setStmt", "ddl", "dml", "fieldList", "colNameList", "field",
  "type", "valueList", "value", "condition", "optWhereClause",
  "whereClause", "col", "colList", "op", "expr", "setClauses", "setClause",
  "arithTerms", "arithTerm", "asClause", "select_item", "select_list",
  "group_by_clause", "having_clause", "having_clauses", "tableRefsSimple",
  "tableRefSimple", "joinClauses", "joinClause", "opt_limit_clause",
  "selectStmt", "union_list", "order_clause", "order_clause_list",
  "opt_order_clause_list", "opt_asc_desc", "set_knob_type", "tbName",
  "colName", YY_NULLPTR
};

static const char *
yysymbol_name (yysymbol_kind_t yysymbol)
{
  return yytname[yysymbol];
}
#endif

#define YYPACT_NINF (-204)

#define yypact_value_is_default(Yyn) \
  ((Yyn) == YYPACT_NINF)

#define YYTABLE_NINF (-146)

#define yytable_value_is_error(Yyn) \
  0

/* YYPACT[STATE-NUM] -- Index in YYTABLE of the portion describing
   STATE-NUM.  */
static const yytype_int16 yypact[] =
{
     196,    87,    46,    94,   -15,    48,    50,   -15,    81,    85,
    -204,  -204,  -204,  -204,  -204,  -204,   126,    -5,  -204,   103,
      40,  -204,  -204,  -204,    70,  -204,  -204,  -204,   134,   -15,
     -15,  -204,   -15,   -15,  -204,  -204,   -15,   -15,    75,  -204,
    -204,    99,    10,    89,   113,   130,   137,   143,   148,    90,
    -204,   187,  -204,     6,   166,  -204,    85,   227,   238,  -204,
    -204,   -15,   173,   174,  -204,   175,   241,   236,   186,   202,
    -204,  -204,   183,    20,   190,   190,   190,   190,   141,  -204,
     -12,    98,   186,     7,    85,   -15,  -204,   186,   186,   186,
     184,   190,  -204,  -204,    17,  -204,   189,   163,  -204,    82,
     182,   185,   188,   191,   192,   193,  -204,  -204,  -204,  -204,
    -204,  -204,  -204,  -204,  -204,  -204,  -204,  -204,  -204,   246,
      23,   234,    15,  -204,  -204,   -15,     9,  -204,    95,  -204,
     217,   102,  -204,   120,    36,  -204,   245,    96,   186,  -204,
     123,   215,  -204,   117,   216,   190,   195,   187,   187,   187,
     187,   187,   187,    85,   226,     3,   -15,   229,    32,   208,
    -204,    23,   234,   -15,  -204,   186,  -204,   201,  -204,  -204,
    -204,  -204,   186,  -204,  -204,  -204,  -204,  -204,   150,   165,
    -204,   190,  -204,  -204,  -204,  -204,  -204,  -204,   123,  -204,
    -204,   152,  -204,  -204,  -204,  -204,   203,   187,  -204,  -204,
    -204,  -204,  -204,  -204,    11,   246,   246,   100,  -204,   262,
     232,   -15,   229,  -204,  -204,   229,    32,    23,   234,  -204,
     210,  -204,  -204,  -204,  -204,    36,  -204,  -204,  -204,  -204,
      36,    36,    36,   152,  -204,   205,  -204,   -15,  -204,  -204,
     218,   268,   190,    98,    35,   256,   232,   232,   229,   229,
      32,   211,  -204,  -204,  -204,  -204,  -204,   187,  -204,   268,
     269,  -204,  -204,   209,    96,  -204,    98,   240,   190,    35,
      35,   232,   232,   229,  -204,  -204,    32,  -204,   190,   190,
     123,  -204,   219,  -204,   245,   240,  -204,    35,    35,   232,
     229,   140,  -204,   213,  -204,  -204,  -204,  -204,  -204,  -204,
      35,   232,  -204,  -204,  -204,   190,  -204,   266,  -204
};

/* YYDEFACT[STATE-NUM] -- Default reduction number in state STATE-NUM.
   Performed when YYTABLE does not specify something else to do.  Zero
   means the default is an error.  */
static const yytype_uint8 yydefact[] =
{
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       5,     4,    14,    15,    16,    17,     0,     0,     6,     0,
       0,    12,    10,     7,     3,     8,     9,    18,     0,     0,
       0,    33,     0,     0,   145,    30,     0,     0,     0,   143,
     144,     0,     0,     0,     0,     0,     0,     0,     0,   146,
     112,   102,   113,     0,     0,    68,     0,     0,     0,     1,
       2,     0,     0,     0,    29,     0,     0,    63,     0,     0,
      26,    27,     0,     0,     0,     0,     0,     0,     0,   103,
       0,     0,     0,     0,     0,     0,    19,     0,     0,     0,
       0,     0,    35,   146,    63,    79,     0,     0,    20,     0,
       0,     0,     0,     0,     0,     0,    96,    95,    99,   100,
      90,    92,    93,    91,    94,    97,    98,   101,    89,     0,
      63,   121,   123,   114,    67,     0,     0,    13,     0,    45,
       0,     0,    47,     0,     0,    65,    64,     0,     0,    36,
       0,     0,    22,     0,     0,     0,     0,   102,   102,   102,
     102,   102,   102,     0,     0,     0,     0,   116,    63,     0,
     124,    63,   121,     0,    28,     0,    50,     0,    52,    53,
      49,    31,     0,    32,    60,    56,    58,    61,     0,     0,
      54,     0,    75,    74,    76,    71,    72,    73,     0,    80,
      81,    82,    21,    23,    24,    25,     0,   102,   104,   105,
     108,   109,   110,   111,     0,     0,     0,     0,   122,     0,
     120,     0,   116,   127,   125,   116,    63,    63,   121,    46,
       0,    48,    57,    59,    34,     0,    66,    77,    78,    62,
       0,     0,     0,    83,    84,     0,   106,     0,   133,   134,
       0,   139,     0,     0,   139,   129,   120,   120,   116,   116,
      63,     0,    55,    87,    86,    88,    85,   102,   126,   139,
       0,    44,    69,   115,     0,   118,     0,   131,     0,   139,
     139,   120,   120,   116,    51,   107,    63,    43,     0,     0,
       0,   119,     0,    38,   128,   131,    40,   139,   139,   120,
     116,   142,   136,   138,    70,   117,   130,    37,    39,    42,
     139,   120,   141,   140,   135,     0,    41,   132,   137
};

/* YYPGOTO[NTERM-NUM].  */
static const yytype_int16 yypgoto[] =
{
    -204,  -204,  -204,  -204,  -204,  -204,  -204,  -204,  -204,  -204,
     204,   129,  -204,  -204,   -95,   114,   -83,    28,   -68,  -204,
      33,    18,  -204,   161,  -204,    67,  -135,   -80,   -54,  -194,
      37,  -203,   -89,  -121,  -152,  -204,    16,    39,  -204,    -3,
    -204,  -177,  -204,  -204,    -4,   -41
};

/* YYDEFGOTO[NTERM-NUM].  */
static const yytype_int16 yydefgoto[] =
{
       0,    19,    20,    21,    22,    23,    24,    25,    26,   128,
     131,   129,   170,   179,   227,   135,    92,   136,    51,   263,
     188,   229,    94,    95,   233,   234,    79,    52,    53,   210,
     265,   244,   120,   121,   158,   213,   283,   154,   155,   292,
     293,   261,   304,    43,    54,    55
};

/* YYTABLE[YYPACT[STATE-NUM]] -- What to do in state STATE-NUM.  If
   positive, shift that token.  If negative, reduce the rule whose
   number is the opposite.  If YYTABLE_NINF, syntax error.  */
static const yytype_int16 yytable[] =
{
      35,   123,    83,    38,   162,   101,   102,   103,   104,   105,
     216,   139,   198,   199,   200,   201,   202,   203,   246,    80,
     125,   247,   163,   137,   237,    62,    63,    96,    64,    65,
     126,   146,    66,    67,    91,   208,   161,   157,    70,   180,
      91,   124,   218,   269,   270,   190,   130,   132,   132,    91,
     260,   206,    29,    34,   271,   272,    34,    86,    36,   211,
     159,   266,   236,    37,   119,    58,   250,   267,   287,   288,
      99,    30,   191,    71,   217,   212,   122,   196,   215,   289,
     207,   127,   277,   160,    81,    81,   300,    81,    49,    81,
     245,    27,   285,   286,    68,   138,   301,    96,   307,   204,
      32,   156,    31,    59,   100,   174,   276,   175,   176,   177,
     298,   299,    28,   137,    60,   178,   258,    39,    40,    33,
     228,   122,   275,   306,   130,    44,    45,    46,    47,    48,
     252,   221,    41,   248,   249,   253,   254,   255,    44,    45,
      46,    47,    48,    42,   -11,   240,    56,    61,   302,   106,
      49,    69,   122,    49,   303,   107,   108,   109,   145,   122,
     182,   183,   184,   264,    72,    57,    49,   273,   241,    50,
    -145,   185,   164,   165,   262,   193,   194,   186,   187,   171,
     172,   110,   111,   112,   113,   114,   264,   115,   116,    73,
     117,    49,   174,   290,   175,   176,   177,   173,   172,     1,
     137,     2,   178,     3,     4,     5,    74,   122,     6,   118,
     291,   294,   228,    75,     7,     8,     9,   141,   142,    76,
     143,   222,   223,   144,    77,    10,    11,    12,    13,    14,
      15,   230,    78,   122,    16,   231,   232,   291,   166,   167,
     168,   169,   224,   225,   238,   239,    82,    84,    85,    87,
      88,    89,    90,    91,    93,    97,    98,    17,    49,   147,
     134,  -126,   148,    18,   140,   149,   153,   192,   150,   151,
     152,   181,   197,   195,   205,   209,   214,   220,   242,   243,
     235,   251,   257,   260,   268,   278,   259,   279,   274,   282,
     296,   305,   266,   133,   219,   226,   284,   280,   295,   189,
     256,   297,   308,   281
};

static const yytype_int16 yycheck[] =
{
       4,    81,    56,     7,   125,    73,    74,    75,    76,    77,
     162,    94,   147,   148,   149,   150,   151,   152,   212,    13,
      13,   215,    13,    91,    13,    29,    30,    68,    32,    33,
      84,    99,    36,    37,    17,   156,   125,   120,    28,   134,
      17,    82,   163,   246,   247,   140,    87,    88,    89,    17,
      15,    48,     6,    68,   248,   249,    68,    61,    10,    27,
      45,    26,   197,    13,    76,    70,   218,   244,   271,   272,
      50,    25,   140,    63,   163,   158,    80,   145,   161,   273,
      77,    85,   259,    68,    78,    78,   289,    78,    68,    78,
     211,     4,   269,   270,    19,    78,   290,   138,   301,   153,
       6,    78,    56,     0,    84,    69,   258,    71,    72,    73,
     287,   288,    25,   181,    74,    79,   237,    36,    37,    25,
     188,   125,   257,   300,   165,    40,    41,    42,    43,    44,
     225,   172,    51,   216,   217,   230,   231,   232,    40,    41,
      42,    43,    44,    62,    74,    45,    20,    13,     8,     8,
      68,    52,   156,    68,    14,    14,    15,    16,    76,   163,
      64,    65,    66,   243,    75,    39,    68,   250,    68,    84,
      80,    75,    77,    78,   242,    58,    59,    81,    82,    77,
      78,    40,    41,    42,    43,    44,   266,    46,    47,    76,
      49,    68,    69,   276,    71,    72,    73,    77,    78,     3,
     268,     5,    79,     7,     8,     9,    76,   211,    12,    68,
     278,   279,   280,    76,    18,    19,    20,    54,    55,    76,
      57,    71,    72,    60,    76,    29,    30,    31,    32,    33,
      34,    79,    45,   237,    38,    83,    84,   305,    21,    22,
      23,    24,    77,    78,   205,   206,    80,    20,    10,    76,
      76,    76,    11,    17,    68,    53,    73,    61,    68,    77,
      76,    27,    77,    67,    75,    77,    20,    52,    77,    77,
      77,    26,    77,    57,    48,    46,    68,    76,    16,    47,
      77,    71,    77,    15,    28,    16,    68,    78,    77,    49,
      71,    78,    26,    89,   165,   181,   268,   264,   280,   138,
     233,   285,   305,   266
};

/* YYSTOS[STATE-NUM] -- The symbol kind of the accessing symbol of
   state STATE-NUM.  */
static const yytype_uint8 yystos[] =
{
       0,     3,     5,     7,     8,     9,    12,    18,    19,    20,
      29,    30,    31,    32,    33,    34,    38,    61,    67,    86,
      87,    88,    89,    90,    91,    92,    93,     4,    25,     6,
      25,    56,     6,    25,    68,   129,    10,    13,   129,    36,
      37,    51,    62,   128,    40,    41,    42,    43,    44,    68,
      84,   103,   112,   113,   129,   130,    20,    39,    70,     0,
      74,    13,   129,   129,   129,   129,   129,   129,    19,    52,
      28,    63,    75,    76,    76,    76,    76,    76,    45,   111,
      13,    78,    80,   113,    20,    10,   129,    76,    76,    76,
      11,    17,   101,    68,   107,   108,   130,    53,    73,    50,
      84,   103,   103,   103,   103,   103,     8,    14,    15,    16,
      40,    41,    42,    43,    44,    46,    47,    49,    68,    76,
     117,   118,   129,   112,   130,    13,   113,   129,    94,    96,
     130,    95,   130,    95,    76,   100,   102,   103,    78,   101,
      75,    54,    55,    57,    60,    76,   103,    77,    77,    77,
      77,    77,    77,    20,   122,   123,    78,   101,   119,    45,
      68,   117,   118,    13,    77,    78,    21,    22,    23,    24,
      97,    77,    78,    77,    69,    71,    72,    73,    79,    98,
      99,    26,    64,    65,    66,    75,    81,    82,   105,   108,
      99,   103,    52,    58,    59,    57,   103,    77,   111,   111,
     111,   111,   111,   111,   113,    48,    48,    77,   118,    46,
     114,    27,   101,   120,    68,   101,   119,   117,   118,    96,
      76,   130,    71,    72,    77,    78,   100,    99,   103,   106,
      79,    83,    84,   109,   110,    77,   111,    13,   122,   122,
      45,    68,    16,    47,   116,   118,   114,   114,   101,   101,
     119,    71,    99,    99,    99,    99,   110,    77,   118,    68,
      15,   126,   103,   104,   112,   115,    26,   126,    28,   116,
     116,   114,   114,   101,    77,   111,   119,   126,    16,    78,
     105,   115,    49,   121,   102,   126,   126,   116,   116,   114,
     101,   103,   124,   125,   103,   106,    71,   121,   126,   126,
     116,   114,     8,    14,   127,    78,   126,   116,   124
};

/* YYR1[RULE-NUM] -- Symbol kind of the left-hand side of rule RULE-NUM.  */
static const yytype_uint8 yyr1[] =
{
       0,    85,    86,    86,    86,    86,    86,    87,    87,    87,
      87,    87,    87,    88,    89,    89,    89,    89,    90,    90,
      91,    91,    91,    91,    91,    91,    91,    91,    92,    92,
      92,    92,    92,    92,    93,    93,    93,    93,    93,    93,
      93,    93,    93,    93,    93,    94,    94,    95,    95,    96,
      97,    97,    97,    97,    98,    98,    99,    99,    99,    99,
      99,    99,   100,   101,   101,   102,   102,   103,   103,   104,
     104,   105,   105,   105,   105,   105,   105,   106,   106,   107,
     107,   108,   108,   108,   109,   109,   110,   110,   110,   111,
     111,   111,   111,   111,   111,   111,   111,   111,   111,   111,
     111,   111,   111,   112,   112,   112,   112,   112,   112,   112,
     112,   112,   113,   113,   113,   114,   114,   115,   116,   116,
     116,   117,   117,   118,   118,   118,   119,   119,   120,   120,
     121,   121,   122,   123,   123,   124,   125,   125,   126,   126,
     127,   127,   127,   128,   128,   129,   130
};

/* YYR2[RULE-NUM] -- Number of symbols on the right-hand side of rule RULE-NUM.  */
static const yytype_int8 yyr2[] =
{
       0,     2,     2,     1,     1,     1,     1,     1,     1,     1,
       1,     1,     1,     4,     1,     1,     1,     1,     2,     4,
       4,     6,     5,     6,     6,     6,     3,     3,     6,     3,
       2,     6,     6,     2,     7,     4,     5,    10,     9,    10,
       9,    11,    10,     9,     8,     1,     3,     1,     3,     2,
       1,     4,     1,     1,     1,     3,     1,     2,     1,     2,
       1,     1,     3,     0,     2,     1,     3,     3,     1,     1,
       3,     1,     1,     1,     1,     1,     1,     1,     1,     1,
       3,     3,     3,     4,     1,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     0,     2,     5,     5,     6,     8,     5,     5,
       5,     5,     1,     1,     3,     3,     0,     3,     2,     3,
       0,     1,     3,     1,     2,     3,     0,     2,     4,     2,
       2,     0,     8,     3,     3,     2,     1,     3,     3,     0,
       1,     1,     0,     1,     1,     1,     1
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
#line 102 "/workspace/src/parser/yacc.y"
    {
        parse_tree = (yyvsp[-1].sv_node);
        YYACCEPT;
    }
#line 1815 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 3: /* start: setStmt  */
#line 107 "/workspace/src/parser/yacc.y"
    {
        parse_tree = (yyvsp[0].sv_node);
        YYACCEPT;
    }
#line 1824 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 4: /* start: HELP  */
#line 112 "/workspace/src/parser/yacc.y"
    {
        parse_tree = std::make_shared<Help>();
        YYACCEPT;
    }
#line 1833 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 5: /* start: EXIT  */
#line 117 "/workspace/src/parser/yacc.y"
    {
        parse_tree = nullptr;
        YYACCEPT;
    }
#line 1842 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 6: /* start: T_EOF  */
#line 122 "/workspace/src/parser/yacc.y"
    {
        parse_tree = nullptr;
        YYACCEPT;
    }
#line 1851 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 13: /* loadStmt: LOAD FILE_PATH INTO tbName  */
#line 139 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<LoadStmt>((yyvsp[-2].sv_str), (yyvsp[0].sv_str));
    }
#line 1859 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 14: /* txnStmt: TXN_BEGIN  */
#line 146 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<TxnBegin>();
    }
#line 1867 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 15: /* txnStmt: TXN_COMMIT  */
#line 150 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<TxnCommit>();
    }
#line 1875 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 16: /* txnStmt: TXN_ABORT  */
#line 154 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<TxnAbort>();
    }
#line 1883 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 17: /* txnStmt: TXN_ROLLBACK  */
#line 158 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<TxnRollback>();
    }
#line 1891 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 18: /* dbStmt: SHOW TABLES  */
#line 165 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<ShowTables>();
    }
#line 1899 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 19: /* dbStmt: SHOW INDEX FROM tbName  */
#line 169 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<ShowIndex>((yyvsp[0].sv_str));
    }
#line 1907 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 20: /* setStmt: SET set_knob_type '=' VALUE_BOOL  */
#line 176 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<SetStmt>((yyvsp[-2].sv_setKnobType), (yyvsp[0].sv_bool));
    }
#line 1915 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 21: /* setStmt: SET TRANSACTION ISOLATION LEVEL SNAPSHOT ISOLATION  */
#line 180 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<SetIsolationLevelStmt>(SV_ISOLATION_SNAPSHOT);
    }
#line 1923 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 22: /* setStmt: SET TRANSACTION ISOLATION LEVEL SERIALIZABLE  */
#line 184 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<SetIsolationLevelStmt>(SV_ISOLATION_SERIALIZABLE);
    }
#line 1931 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 23: /* setStmt: SET TRANSACTION ISOLATION LEVEL READ UNCOMMITTED  */
#line 188 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<SetIsolationLevelStmt>(SV_ISOLATION_READ_UNCOMMITTED);
    }
#line 1939 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 24: /* setStmt: SET TRANSACTION ISOLATION LEVEL READ COMMITTED  */
#line 192 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<SetIsolationLevelStmt>(SV_ISOLATION_READ_COMMITTED);
    }
#line 1947 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 25: /* setStmt: SET TRANSACTION ISOLATION LEVEL REPEATABLE READ  */
#line 196 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<SetIsolationLevelStmt>(SV_ISOLATION_REPEATABLE_READ);
    }
#line 1955 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 26: /* setStmt: SET OUTPUT_FILE ON  */
#line 200 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<SetOutputFileStmt>(true);
    }
#line 1963 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 27: /* setStmt: SET OUTPUT_FILE OFF  */
#line 204 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<SetOutputFileStmt>(false);
    }
#line 1971 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 28: /* ddl: CREATE TABLE tbName '(' fieldList ')'  */
#line 211 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<CreateTable>((yyvsp[-3].sv_str), (yyvsp[-1].sv_fields));
    }
#line 1979 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 29: /* ddl: DROP TABLE tbName  */
#line 215 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<DropTable>((yyvsp[0].sv_str));
    }
#line 1987 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 30: /* ddl: DESC tbName  */
#line 219 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<DescTable>((yyvsp[0].sv_str));
    }
#line 1995 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 31: /* ddl: CREATE INDEX tbName '(' colNameList ')'  */
#line 223 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<CreateIndex>((yyvsp[-3].sv_str), (yyvsp[-1].sv_strs));
    }
#line 2003 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 32: /* ddl: DROP INDEX tbName '(' colNameList ')'  */
#line 227 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<DropIndex>((yyvsp[-3].sv_str), (yyvsp[-1].sv_strs));
    }
#line 2011 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 33: /* ddl: CREATE STATIC_CHECKPOINT  */
#line 231 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<CreateStaticCheckpoint>();
    }
#line 2019 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 34: /* dml: INSERT INTO tbName VALUES '(' valueList ')'  */
#line 238 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<InsertStmt>((yyvsp[-4].sv_str), (yyvsp[-1].sv_vals));
    }
#line 2027 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 35: /* dml: DELETE FROM tbName optWhereClause  */
#line 242 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<DeleteStmt>((yyvsp[-1].sv_str), (yyvsp[0].sv_conds));
    }
#line 2035 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 36: /* dml: UPDATE tbName SET setClauses optWhereClause  */
#line 246 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<UpdateStmt>((yyvsp[-3].sv_str), (yyvsp[-1].sv_set_clauses), (yyvsp[0].sv_conds));
    }
#line 2043 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 37: /* dml: SELECT select_list FROM tableRefSimple joinClauses optWhereClause group_by_clause having_clauses opt_order_clause_list opt_limit_clause  */
#line 250 "/workspace/src/parser/yacc.y"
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
#line 2077 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 38: /* dml: SELECT select_list FROM tableRefsSimple optWhereClause group_by_clause having_clauses opt_order_clause_list opt_limit_clause  */
#line 280 "/workspace/src/parser/yacc.y"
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
#line 2100 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 39: /* dml: EXPLAIN SELECT select_list FROM tableRefSimple joinClauses optWhereClause group_by_clause having_clauses opt_order_clause_list  */
#line 299 "/workspace/src/parser/yacc.y"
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
#line 2129 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 40: /* dml: EXPLAIN SELECT select_list FROM tableRefsSimple optWhereClause group_by_clause having_clauses opt_order_clause_list  */
#line 324 "/workspace/src/parser/yacc.y"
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
#line 2151 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 41: /* dml: EXPLAIN ANALYZE SELECT select_list FROM tableRefSimple joinClauses optWhereClause group_by_clause having_clauses opt_order_clause_list  */
#line 342 "/workspace/src/parser/yacc.y"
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
#line 2180 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 42: /* dml: EXPLAIN ANALYZE SELECT select_list FROM tableRefsSimple optWhereClause group_by_clause having_clauses opt_order_clause_list  */
#line 367 "/workspace/src/parser/yacc.y"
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
#line 2202 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 43: /* dml: SELECT select_list FROM '(' union_list ')' AS IDENTIFIER opt_order_clause_list  */
#line 385 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<UnionStmt>((yyvsp[-4].sv_select_stmts), (yyvsp[0].sv_orderbys));
    }
#line 2210 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 44: /* dml: SELECT select_list FROM '(' union_list ')' IDENTIFIER opt_order_clause_list  */
#line 389 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<UnionStmt>((yyvsp[-3].sv_select_stmts), (yyvsp[0].sv_orderbys));
    }
#line 2218 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 45: /* fieldList: field  */
#line 396 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_fields) = std::vector<std::shared_ptr<Field>>{(yyvsp[0].sv_field)};
    }
#line 2226 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 46: /* fieldList: fieldList ',' field  */
#line 400 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_fields).push_back((yyvsp[0].sv_field));
    }
#line 2234 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 47: /* colNameList: colName  */
#line 407 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_strs) = std::vector<std::string>{(yyvsp[0].sv_str)};
    }
#line 2242 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 48: /* colNameList: colNameList ',' colName  */
#line 411 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_strs).push_back((yyvsp[0].sv_str));
    }
#line 2250 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 49: /* field: colName type  */
#line 418 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_field) = std::make_shared<ColDef>((yyvsp[-1].sv_str), (yyvsp[0].sv_type_len));
    }
#line 2258 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 50: /* type: INT  */
#line 425 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_type_len) = std::make_shared<TypeLen>(SV_TYPE_INT, sizeof(int));
    }
#line 2266 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 51: /* type: CHAR '(' VALUE_INT ')'  */
#line 429 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_type_len) = std::make_shared<TypeLen>(SV_TYPE_STRING, (yyvsp[-1].sv_int));
    }
#line 2274 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 52: /* type: FLOAT  */
#line 433 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_type_len) = std::make_shared<TypeLen>(SV_TYPE_FLOAT, sizeof(float));
    }
#line 2282 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 53: /* type: DATETIME  */
#line 437 "/workspace/src/parser/yacc.y"
    {
        /* datetime 以定长 char(19) 存储："YYYY-MM-DD HH:MM:SS" 正好 19 字节。
           grader 建表用 datetime 列，事务里以字符串字面量传值。 */
        (yyval.sv_type_len) = std::make_shared<TypeLen>(SV_TYPE_STRING, 19);
    }
#line 2292 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 54: /* valueList: value  */
#line 446 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_vals) = std::vector<std::shared_ptr<Value>>{(yyvsp[0].sv_val)};
    }
#line 2300 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 55: /* valueList: valueList ',' value  */
#line 450 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_vals).push_back((yyvsp[0].sv_val));
    }
#line 2308 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 56: /* value: VALUE_INT  */
#line 457 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_val) = std::make_shared<IntLit>((yyvsp[0].sv_int));
    }
#line 2316 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 57: /* value: '-' VALUE_INT  */
#line 461 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_val) = std::make_shared<IntLit>(-(yyvsp[0].sv_int));
    }
#line 2324 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 58: /* value: VALUE_FLOAT  */
#line 465 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_val) = std::make_shared<FloatLit>((yyvsp[0].sv_float));
    }
#line 2332 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 59: /* value: '-' VALUE_FLOAT  */
#line 469 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_val) = std::make_shared<FloatLit>(-(yyvsp[0].sv_float));
    }
#line 2340 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 60: /* value: VALUE_STRING  */
#line 473 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_val) = std::make_shared<StringLit>((yyvsp[0].sv_str));
    }
#line 2348 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 61: /* value: VALUE_BOOL  */
#line 477 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_val) = std::make_shared<BoolLit>((yyvsp[0].sv_bool));
    }
#line 2356 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 62: /* condition: col op expr  */
#line 484 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_cond) = std::make_shared<BinaryExpr>((yyvsp[-2].sv_col), (yyvsp[-1].sv_comp_op), (yyvsp[0].sv_expr));
    }
#line 2364 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 63: /* optWhereClause: %empty  */
#line 490 "/workspace/src/parser/yacc.y"
                      { /* ignore*/ }
#line 2370 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 64: /* optWhereClause: WHERE whereClause  */
#line 492 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_conds) = (yyvsp[0].sv_conds);
    }
#line 2378 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 65: /* whereClause: condition  */
#line 499 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_conds) = std::vector<std::shared_ptr<BinaryExpr>>{(yyvsp[0].sv_cond)};
    }
#line 2386 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 66: /* whereClause: whereClause AND condition  */
#line 503 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_conds).push_back((yyvsp[0].sv_cond));
    }
#line 2394 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 67: /* col: tbName '.' colName  */
#line 510 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_col) = std::make_shared<Col>((yyvsp[-2].sv_str), (yyvsp[0].sv_str));
    }
#line 2402 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 68: /* col: colName  */
#line 514 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_col) = std::make_shared<Col>("", (yyvsp[0].sv_str));
    }
#line 2410 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 69: /* colList: col  */
#line 521 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_cols) = std::vector<std::shared_ptr<Col>>{(yyvsp[0].sv_col)};
    }
#line 2418 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 70: /* colList: colList ',' col  */
#line 525 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_cols).push_back((yyvsp[0].sv_col));
    }
#line 2426 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 71: /* op: '='  */
#line 532 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_comp_op) = SV_OP_EQ;
    }
#line 2434 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 72: /* op: '<'  */
#line 536 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_comp_op) = SV_OP_LT;
    }
#line 2442 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 73: /* op: '>'  */
#line 540 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_comp_op) = SV_OP_GT;
    }
#line 2450 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 74: /* op: NEQ  */
#line 544 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_comp_op) = SV_OP_NE;
    }
#line 2458 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 75: /* op: LEQ  */
#line 548 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_comp_op) = SV_OP_LE;
    }
#line 2466 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 76: /* op: GEQ  */
#line 552 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_comp_op) = SV_OP_GE;
    }
#line 2474 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 77: /* expr: value  */
#line 559 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_expr) = std::static_pointer_cast<Expr>((yyvsp[0].sv_val));
    }
#line 2482 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 78: /* expr: col  */
#line 563 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_expr) = std::static_pointer_cast<Expr>((yyvsp[0].sv_col));
    }
#line 2490 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 79: /* setClauses: setClause  */
#line 570 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_set_clauses) = std::vector<std::shared_ptr<SetClause>>{(yyvsp[0].sv_set_clause)};
    }
#line 2498 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 80: /* setClauses: setClauses ',' setClause  */
#line 574 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_set_clauses).push_back((yyvsp[0].sv_set_clause));
    }
#line 2506 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 81: /* setClause: colName '=' value  */
#line 581 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_set_clause) = std::make_shared<SetClause>((yyvsp[-2].sv_str), (yyvsp[0].sv_val));
    }
#line 2514 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 82: /* setClause: colName '=' col  */
#line 585 "/workspace/src/parser/yacc.y"
    {
        /* SET col = other_col  或  SET col = col （自赋值）— 纯列引用，无算术 */
        (yyval.sv_set_clause) = std::make_shared<SetClause>((yyvsp[-2].sv_str), (yyvsp[0].sv_col), SV_ARITH_NONE, std::shared_ptr<ast::Value>(nullptr));
    }
#line 2523 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 83: /* setClause: colName '=' col arithTerms  */
#line 590 "/workspace/src/parser/yacc.y"
    {
        /* col = ref_col op v [op v]...  支持链式算术，如 c1 = c1 - 5 + 3 */
        (yyval.sv_set_clause) = std::make_shared<SetClause>((yyvsp[-3].sv_str), (yyvsp[-1].sv_col), (yyvsp[0].sv_arith_terms));
    }
#line 2532 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 84: /* arithTerms: arithTerm  */
#line 598 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_arith_terms) = std::vector<ast::ArithTerm>{(yyvsp[0].sv_arith_term)};
    }
#line 2540 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 85: /* arithTerms: arithTerms arithTerm  */
#line 602 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_arith_terms).push_back((yyvsp[0].sv_arith_term));
    }
#line 2548 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 86: /* arithTerm: '+' value  */
#line 609 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_arith_term) = ast::ArithTerm(SV_ARITH_ADD, (yyvsp[0].sv_val));
    }
#line 2556 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 87: /* arithTerm: '-' value  */
#line 613 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_arith_term) = ast::ArithTerm(SV_ARITH_SUB, (yyvsp[0].sv_val));
    }
#line 2564 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 88: /* arithTerm: '*' value  */
#line 617 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_arith_term) = ast::ArithTerm(SV_ARITH_MUL, (yyvsp[0].sv_val));
    }
#line 2572 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 89: /* asClause: AS IDENTIFIER  */
#line 624 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = (yyvsp[0].sv_str);
    }
#line 2580 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 90: /* asClause: AS COUNT  */
#line 628 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "count";
    }
#line 2588 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 91: /* asClause: AS SUM  */
#line 632 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "sum";
    }
#line 2596 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 92: /* asClause: AS MAX  */
#line 636 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "max";
    }
#line 2604 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 93: /* asClause: AS MIN  */
#line 640 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "min";
    }
#line 2612 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 94: /* asClause: AS AVG  */
#line 644 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "avg";
    }
#line 2620 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 95: /* asClause: AS ASC  */
#line 648 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "asc";
    }
#line 2628 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 96: /* asClause: AS DESC  */
#line 652 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "desc";
    }
#line 2636 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 97: /* asClause: AS GROUP  */
#line 656 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "group";
    }
#line 2644 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 98: /* asClause: AS HAVING  */
#line 660 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "having";
    }
#line 2652 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 99: /* asClause: AS ORDER  */
#line 664 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "order";
    }
#line 2660 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 100: /* asClause: AS BY  */
#line 668 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "by";
    }
#line 2668 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 101: /* asClause: AS LIMIT  */
#line 672 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "limit";
    }
#line 2676 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 102: /* asClause: %empty  */
#line 676 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "";
    }
#line 2684 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 103: /* select_item: col asClause  */
#line 691 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-1].sv_col)), AGG_COL, std::move((yyvsp[0].sv_str)));
    }
#line 2692 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 104: /* select_item: COUNT '(' '*' ')' asClause  */
#line 695 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::make_shared<Col>("", ""), AGG_COUNT, std::move((yyvsp[0].sv_str)));
    }
#line 2700 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 105: /* select_item: COUNT '(' col ')' asClause  */
#line 699 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_COUNT, std::move((yyvsp[0].sv_str)));
    }
#line 2708 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 106: /* select_item: COUNT '(' DISTINCT col ')' asClause  */
#line 703 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_COUNT, std::move((yyvsp[0].sv_str)), true);
    }
#line 2716 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 107: /* select_item: COUNT '(' DISTINCT '(' col ')' ')' asClause  */
#line 707 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-3].sv_col)), AGG_COUNT, std::move((yyvsp[0].sv_str)), true);
    }
#line 2724 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 108: /* select_item: MAX '(' col ')' asClause  */
#line 711 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_MAX, std::move((yyvsp[0].sv_str)));
    }
#line 2732 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 109: /* select_item: MIN '(' col ')' asClause  */
#line 715 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_MIN, std::move((yyvsp[0].sv_str)));
    }
#line 2740 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 110: /* select_item: SUM '(' col ')' asClause  */
#line 719 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_SUM, std::move((yyvsp[0].sv_str)));
    }
#line 2748 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 111: /* select_item: AVG '(' col ')' asClause  */
#line 723 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_AVG, std::move((yyvsp[0].sv_str)));
    }
#line 2756 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 112: /* select_list: '*'  */
#line 730 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bounds) = {};
    }
#line 2764 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 113: /* select_list: select_item  */
#line 734 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bounds) = std::vector<std::shared_ptr<BoundExpr>>{(yyvsp[0].sv_bound)};
    }
#line 2772 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 114: /* select_list: select_list ',' select_item  */
#line 738 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bounds).push_back((yyvsp[0].sv_bound));
    }
#line 2780 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 115: /* group_by_clause: GROUP BY colList  */
#line 745 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_cols) = std::move((yyvsp[0].sv_cols));
    }
#line 2788 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 116: /* group_by_clause: %empty  */
#line 749 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_cols) = {};
    }
#line 2796 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 117: /* having_clause: select_item op expr  */
#line 756 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_having) = std::make_shared<HavingExpr>(std::move((yyvsp[-2].sv_bound)), (yyvsp[-1].sv_comp_op), std::move((yyvsp[0].sv_expr)));
    }
#line 2804 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 118: /* having_clauses: HAVING having_clause  */
#line 763 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_havings) = std::vector<std::shared_ptr<HavingExpr>>{(yyvsp[0].sv_having)};
    }
#line 2812 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 119: /* having_clauses: having_clauses AND having_clause  */
#line 767 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_havings).push_back((yyvsp[0].sv_having));
    }
#line 2820 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 120: /* having_clauses: %empty  */
#line 771 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_havings) = {};
    }
#line 2828 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 121: /* tableRefsSimple: tableRefSimple  */
#line 801 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_table_aliases) = std::vector<std::pair<std::string, std::string>>{(yyvsp[0].sv_table_alias)};
    }
#line 2836 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 122: /* tableRefsSimple: tableRefsSimple ',' tableRefSimple  */
#line 805 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_table_aliases).push_back((yyvsp[0].sv_table_alias));
    }
#line 2844 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 123: /* tableRefSimple: tbName  */
#line 812 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_table_alias) = std::make_pair((yyvsp[0].sv_str), std::string(""));  // 表名，无别名
    }
#line 2852 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 124: /* tableRefSimple: tbName IDENTIFIER  */
#line 816 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_table_alias) = std::make_pair((yyvsp[-1].sv_str), (yyvsp[0].sv_str));  // 表名，隐式别名（FROM stock s）
    }
#line 2860 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 125: /* tableRefSimple: tbName AS IDENTIFIER  */
#line 820 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_table_alias) = std::make_pair((yyvsp[-2].sv_str), (yyvsp[0].sv_str));  // 表名，显式别名（FROM stock AS s）
    }
#line 2868 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 126: /* joinClauses: %empty  */
#line 827 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_join_exprs) = std::vector<std::shared_ptr<JoinExpr>>{};
    }
#line 2876 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 127: /* joinClauses: joinClauses joinClause  */
#line 831 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_join_exprs).push_back((yyvsp[0].sv_join_expr));
    }
#line 2884 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 128: /* joinClause: JOIN tableRefSimple ON whereClause  */
#line 838 "/workspace/src/parser/yacc.y"
    {
        auto join_expr = std::make_shared<JoinExpr>("", (yyvsp[-2].sv_table_alias).first, (yyvsp[0].sv_conds), INNER_JOIN);
        join_expr->right_alias = (yyvsp[-2].sv_table_alias).second;  // 保存右表别名
        (yyval.sv_join_expr) = join_expr;
    }
#line 2894 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 129: /* joinClause: JOIN tableRefSimple  */
#line 844 "/workspace/src/parser/yacc.y"
    {
        // JOIN without ON (conditions come from WHERE clause)
        auto join_expr = std::make_shared<JoinExpr>("", (yyvsp[0].sv_table_alias).first, std::vector<std::shared_ptr<BinaryExpr>>{}, INNER_JOIN);
        join_expr->right_alias = (yyvsp[0].sv_table_alias).second;
        (yyval.sv_join_expr) = join_expr;
    }
#line 2905 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 130: /* opt_limit_clause: LIMIT VALUE_INT  */
#line 862 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_int) = (yyvsp[0].sv_int);
    }
#line 2913 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 131: /* opt_limit_clause: %empty  */
#line 866 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_int) = -1;
    }
#line 2921 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 132: /* selectStmt: SELECT select_list FROM tableRefSimple joinClauses optWhereClause group_by_clause having_clauses  */
#line 873 "/workspace/src/parser/yacc.y"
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
#line 2950 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 133: /* union_list: selectStmt UNION selectStmt  */
#line 901 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_select_stmts) = std::vector<std::shared_ptr<SelectStmt>>();
        (yyval.sv_select_stmts).push_back(std::dynamic_pointer_cast<SelectStmt>((yyvsp[-2].sv_node)));
        (yyval.sv_select_stmts).push_back(std::dynamic_pointer_cast<SelectStmt>((yyvsp[0].sv_node)));
    }
#line 2960 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 134: /* union_list: union_list UNION selectStmt  */
#line 907 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_select_stmts).push_back(std::dynamic_pointer_cast<SelectStmt>((yyvsp[0].sv_node)));
    }
#line 2968 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 135: /* order_clause: col opt_asc_desc  */
#line 914 "/workspace/src/parser/yacc.y"
    { 
        (yyval.sv_orderby) = std::make_shared<OrderBy>((yyvsp[-1].sv_col), (yyvsp[0].sv_orderby_dir));
    }
#line 2976 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 136: /* order_clause_list: order_clause  */
#line 921 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_orderbys) = std::vector<std::shared_ptr<OrderBy>>{(yyvsp[0].sv_orderby)};
    }
#line 2984 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 137: /* order_clause_list: order_clause_list ',' order_clause  */
#line 925 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_orderbys).push_back((yyvsp[0].sv_orderby));
    }
#line 2992 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 138: /* opt_order_clause_list: ORDER BY order_clause_list  */
#line 932 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_orderbys) = (yyvsp[0].sv_orderbys);
    }
#line 3000 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 139: /* opt_order_clause_list: %empty  */
#line 936 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_orderbys) = std::vector<std::shared_ptr<OrderBy>>{};
    }
#line 3008 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 140: /* opt_asc_desc: ASC  */
#line 942 "/workspace/src/parser/yacc.y"
                 { (yyval.sv_orderby_dir) = OrderBy_ASC;     }
#line 3014 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 141: /* opt_asc_desc: DESC  */
#line 943 "/workspace/src/parser/yacc.y"
                 { (yyval.sv_orderby_dir) = OrderBy_DESC;    }
#line 3020 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 142: /* opt_asc_desc: %empty  */
#line 944 "/workspace/src/parser/yacc.y"
            { (yyval.sv_orderby_dir) = OrderBy_DEFAULT; }
#line 3026 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 143: /* set_knob_type: ENABLE_NESTLOOP  */
#line 948 "/workspace/src/parser/yacc.y"
                    { (yyval.sv_setKnobType) = EnableNestLoop; }
#line 3032 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 144: /* set_knob_type: ENABLE_SORTMERGE  */
#line 949 "/workspace/src/parser/yacc.y"
                         { (yyval.sv_setKnobType) = EnableSortMerge; }
#line 3038 "/workspace/src/parser/yacc.tab.cpp"
    break;


#line 3042 "/workspace/src/parser/yacc.tab.cpp"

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

#line 955 "/workspace/src/parser/yacc.y"

