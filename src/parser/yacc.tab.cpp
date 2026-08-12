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
#line 1 "/workspace/src/parser/yacc.y"

#include "ast.h"
#include "yacc.tab.h"
#include <iostream>
#include <memory>

int yylex(YYSTYPE *yylval, YYLTYPE *yylloc);

void yyerror(YYLTYPE *locp, const char* s) {
    std::cerr << "Parser Error at line " << locp->first_line << " column " << locp->first_column << ": " << s << std::endl;
}

using namespace ast;

#line 86 "/workspace/src/parser/yacc.tab.cpp"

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
  YYSYMBOL_INDEX = 24,                     /* INDEX  */
  YYSYMBOL_AND = 25,                       /* AND  */
  YYSYMBOL_BETWEEN = 26,                   /* BETWEEN  */
  YYSYMBOL_IN = 27,                        /* IN  */
  YYSYMBOL_LIKE = 28,                      /* LIKE  */
  YYSYMBOL_IS = 29,                        /* IS  */
  YYSYMBOL_NULL_ = 30,                     /* NULL_  */
  YYSYMBOL_JOIN = 31,                      /* JOIN  */
  YYSYMBOL_ON = 32,                        /* ON  */
  YYSYMBOL_EXIT = 33,                      /* EXIT  */
  YYSYMBOL_HELP = 34,                      /* HELP  */
  YYSYMBOL_TXN_BEGIN = 35,                 /* TXN_BEGIN  */
  YYSYMBOL_TXN_COMMIT = 36,                /* TXN_COMMIT  */
  YYSYMBOL_TXN_ABORT = 37,                 /* TXN_ABORT  */
  YYSYMBOL_TXN_ROLLBACK = 38,              /* TXN_ROLLBACK  */
  YYSYMBOL_ORDER_BY = 39,                  /* ORDER_BY  */
  YYSYMBOL_ENABLE_NESTLOOP = 40,           /* ENABLE_NESTLOOP  */
  YYSYMBOL_ENABLE_SORTMERGE = 41,          /* ENABLE_SORTMERGE  */
  YYSYMBOL_ENABLE_HASHJOIN = 42,           /* ENABLE_HASHJOIN  */
  YYSYMBOL_EXPLAIN = 43,                   /* EXPLAIN  */
  YYSYMBOL_ANALYZE = 44,                   /* ANALYZE  */
  YYSYMBOL_EXISTS = 45,                    /* EXISTS  */
  YYSYMBOL_COUNT = 46,                     /* COUNT  */
  YYSYMBOL_MAX = 47,                       /* MAX  */
  YYSYMBOL_MIN = 48,                       /* MIN  */
  YYSYMBOL_SUM = 49,                       /* SUM  */
  YYSYMBOL_AVG = 50,                       /* AVG  */
  YYSYMBOL_AS = 51,                        /* AS  */
  YYSYMBOL_GROUP = 52,                     /* GROUP  */
  YYSYMBOL_HAVING = 53,                    /* HAVING  */
  YYSYMBOL_UNION = 54,                     /* UNION  */
  YYSYMBOL_LIMIT = 55,                     /* LIMIT  */
  YYSYMBOL_DISTINCT = 56,                  /* DISTINCT  */
  YYSYMBOL_OFFSET = 57,                    /* OFFSET  */
  YYSYMBOL_ALL = 58,                       /* ALL  */
  YYSYMBOL_TRANSACTION = 59,               /* TRANSACTION  */
  YYSYMBOL_ISOLATION = 60,                 /* ISOLATION  */
  YYSYMBOL_LEVEL = 61,                     /* LEVEL  */
  YYSYMBOL_SNAPSHOT = 62,                  /* SNAPSHOT  */
  YYSYMBOL_SERIALIZABLE = 63,              /* SERIALIZABLE  */
  YYSYMBOL_STATIC_CHECKPOINT = 64,         /* STATIC_CHECKPOINT  */
  YYSYMBOL_READ = 65,                      /* READ  */
  YYSYMBOL_UNCOMMITTED = 66,               /* UNCOMMITTED  */
  YYSYMBOL_COMMITTED = 67,                 /* COMMITTED  */
  YYSYMBOL_REPEATABLE = 68,                /* REPEATABLE  */
  YYSYMBOL_LOAD = 69,                      /* LOAD  */
  YYSYMBOL_OUTPUT_FILE = 70,               /* OUTPUT_FILE  */
  YYSYMBOL_OFF = 71,                       /* OFF  */
  YYSYMBOL_LEFT = 72,                      /* LEFT  */
  YYSYMBOL_RIGHT = 73,                     /* RIGHT  */
  YYSYMBOL_FULL = 74,                      /* FULL  */
  YYSYMBOL_OUTER = 75,                     /* OUTER  */
  YYSYMBOL_SEMI = 76,                      /* SEMI  */
  YYSYMBOL_ANTI = 77,                      /* ANTI  */
  YYSYMBOL_OR = 78,                        /* OR  */
  YYSYMBOL_NOT = 79,                       /* NOT  */
  YYSYMBOL_LEQ = 80,                       /* LEQ  */
  YYSYMBOL_NEQ = 81,                       /* NEQ  */
  YYSYMBOL_GEQ = 82,                       /* GEQ  */
  YYSYMBOL_T_EOF = 83,                     /* T_EOF  */
  YYSYMBOL_IDENTIFIER = 84,                /* IDENTIFIER  */
  YYSYMBOL_VALUE_STRING = 85,              /* VALUE_STRING  */
  YYSYMBOL_FILE_PATH = 86,                 /* FILE_PATH  */
  YYSYMBOL_VALUE_INT = 87,                 /* VALUE_INT  */
  YYSYMBOL_VALUE_FLOAT = 88,               /* VALUE_FLOAT  */
  YYSYMBOL_VALUE_BOOL = 89,                /* VALUE_BOOL  */
  YYSYMBOL_90_ = 90,                       /* ';'  */
  YYSYMBOL_91_ = 91,                       /* '='  */
  YYSYMBOL_92_ = 92,                       /* '('  */
  YYSYMBOL_93_ = 93,                       /* ')'  */
  YYSYMBOL_94_ = 94,                       /* ','  */
  YYSYMBOL_95_ = 95,                       /* '-'  */
  YYSYMBOL_96_ = 96,                       /* '.'  */
  YYSYMBOL_97_ = 97,                       /* '<'  */
  YYSYMBOL_98_ = 98,                       /* '>'  */
  YYSYMBOL_99_ = 99,                       /* '+'  */
  YYSYMBOL_100_ = 100,                     /* '*'  */
  YYSYMBOL_YYACCEPT = 101,                 /* $accept  */
  YYSYMBOL_start = 102,                    /* start  */
  YYSYMBOL_stmt = 103,                     /* stmt  */
  YYSYMBOL_loadStmt = 104,                 /* loadStmt  */
  YYSYMBOL_txnStmt = 105,                  /* txnStmt  */
  YYSYMBOL_dbStmt = 106,                   /* dbStmt  */
  YYSYMBOL_setStmt = 107,                  /* setStmt  */
  YYSYMBOL_ddl = 108,                      /* ddl  */
  YYSYMBOL_dml = 109,                      /* dml  */
  YYSYMBOL_fieldList = 110,                /* fieldList  */
  YYSYMBOL_colNameList = 111,              /* colNameList  */
  YYSYMBOL_field = 112,                    /* field  */
  YYSYMBOL_type = 113,                     /* type  */
  YYSYMBOL_valueList = 114,                /* valueList  */
  YYSYMBOL_valueLists = 115,               /* valueLists  */
  YYSYMBOL_value = 116,                    /* value  */
  YYSYMBOL_condition = 117,                /* condition  */
  YYSYMBOL_optWhereClause = 118,           /* optWhereClause  */
  YYSYMBOL_whereClause = 119,              /* whereClause  */
  YYSYMBOL_orClause = 120,                 /* orClause  */
  YYSYMBOL_andClause = 121,                /* andClause  */
  YYSYMBOL_col = 122,                      /* col  */
  YYSYMBOL_colList = 123,                  /* colList  */
  YYSYMBOL_op = 124,                       /* op  */
  YYSYMBOL_expr = 125,                     /* expr  */
  YYSYMBOL_setClauses = 126,               /* setClauses  */
  YYSYMBOL_setClause = 127,                /* setClause  */
  YYSYMBOL_asClause = 128,                 /* asClause  */
  YYSYMBOL_select_item = 129,              /* select_item  */
  YYSYMBOL_select_list = 130,              /* select_list  */
  YYSYMBOL_group_by_clause = 131,          /* group_by_clause  */
  YYSYMBOL_having_clause = 132,            /* having_clause  */
  YYSYMBOL_having_clauses = 133,           /* having_clauses  */
  YYSYMBOL_tableRefsSimple = 134,          /* tableRefsSimple  */
  YYSYMBOL_tableRefSimple = 135,           /* tableRefSimple  */
  YYSYMBOL_joinClauses = 136,              /* joinClauses  */
  YYSYMBOL_joinClause = 137,               /* joinClause  */
  YYSYMBOL_opt_limit_clause = 138,         /* opt_limit_clause  */
  YYSYMBOL_selectStmt = 139,               /* selectStmt  */
  YYSYMBOL_opt_distinct = 140,             /* opt_distinct  */
  YYSYMBOL_union_list = 141,               /* union_list  */
  YYSYMBOL_order_clause = 142,             /* order_clause  */
  YYSYMBOL_order_clause_list = 143,        /* order_clause_list  */
  YYSYMBOL_opt_order_clause_list = 144,    /* opt_order_clause_list  */
  YYSYMBOL_opt_asc_desc = 145,             /* opt_asc_desc  */
  YYSYMBOL_set_knob_type = 146,            /* set_knob_type  */
  YYSYMBOL_tbName = 147,                   /* tbName  */
  YYSYMBOL_colName = 148                   /* colName  */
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
#define YYFINAL  49
/* YYLAST -- Last index in YYTABLE.  */
#define YYLAST   445

/* YYNTOKENS -- Number of terminals.  */
#define YYNTOKENS  101
/* YYNNTS -- Number of nonterminals.  */
#define YYNNTS  48
/* YYNRULES -- Number of rules.  */
#define YYNRULES  181
/* YYNSTATES -- Number of states.  */
#define YYNSTATES  408

/* YYMAXUTOK -- Last valid token kind.  */
#define YYMAXUTOK   344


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
      92,    93,   100,    99,    94,    95,    96,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,    90,
      97,    91,    98,     2,     2,     2,     2,     2,     2,     2,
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
      65,    66,    67,    68,    69,    70,    71,    72,    73,    74,
      75,    76,    77,    78,    79,    80,    81,    82,    83,    84,
      85,    86,    87,    88,    89
};

#if YYDEBUG
/* YYRLINE[YYN] -- Source line where rule number YYN was defined.  */
static const yytype_int16 yyrline[] =
{
       0,    79,    79,    84,    89,    94,   102,   103,   104,   105,
     106,   107,   111,   118,   122,   126,   130,   137,   141,   148,
     152,   156,   160,   164,   168,   175,   179,   183,   187,   191,
     195,   202,   206,   210,   214,   218,   249,   269,   295,   314,
     340,   359,   363,   370,   374,   381,   385,   392,   399,   403,
     407,   414,   418,   425,   429,   436,   440,   444,   448,   452,
     456,   463,   467,   471,   475,   480,   484,   488,   493,   497,
     501,   505,   512,   513,   520,   525,   526,   541,   545,   549,
     553,   557,   562,   567,   574,   581,   585,   592,   596,   603,
     607,   611,   615,   619,   623,   630,   634,   641,   645,   652,
     656,   661,   665,   669,   676,   680,   684,   688,   692,   696,
     700,   704,   708,   712,   716,   720,   724,   729,   743,   747,
     751,   755,   761,   765,   769,   773,   780,   784,   788,   795,
     800,   806,   813,   817,   822,   851,   855,   862,   866,   874,
     877,   884,   890,   897,   903,   909,   915,   921,   927,   933,
     939,   945,   951,   957,   963,   969,   975,   981,   987,  1004,
    1008,  1013,  1019,  1048,  1049,  1053,  1060,  1067,  1071,  1079,
    1086,  1090,  1097,  1102,  1108,  1109,  1110,  1114,  1115,  1116,
    1119,  1121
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
  "CHAR", "FLOAT", "INDEX", "AND", "BETWEEN", "IN", "LIKE", "IS", "NULL_",
  "JOIN", "ON", "EXIT", "HELP", "TXN_BEGIN", "TXN_COMMIT", "TXN_ABORT",
  "TXN_ROLLBACK", "ORDER_BY", "ENABLE_NESTLOOP", "ENABLE_SORTMERGE",
  "ENABLE_HASHJOIN", "EXPLAIN", "ANALYZE", "EXISTS", "COUNT", "MAX", "MIN",
  "SUM", "AVG", "AS", "GROUP", "HAVING", "UNION", "LIMIT", "DISTINCT",
  "OFFSET", "ALL", "TRANSACTION", "ISOLATION", "LEVEL", "SNAPSHOT",
  "SERIALIZABLE", "STATIC_CHECKPOINT", "READ", "UNCOMMITTED", "COMMITTED",
  "REPEATABLE", "LOAD", "OUTPUT_FILE", "OFF", "LEFT", "RIGHT", "FULL",
  "OUTER", "SEMI", "ANTI", "OR", "NOT", "LEQ", "NEQ", "GEQ", "T_EOF",
  "IDENTIFIER", "VALUE_STRING", "FILE_PATH", "VALUE_INT", "VALUE_FLOAT",
  "VALUE_BOOL", "';'", "'='", "'('", "')'", "','", "'-'", "'.'", "'<'",
  "'>'", "'+'", "'*'", "$accept", "start", "stmt", "loadStmt", "txnStmt",
  "dbStmt", "setStmt", "ddl", "dml", "fieldList", "colNameList", "field",
  "type", "valueList", "valueLists", "value", "condition",
  "optWhereClause", "whereClause", "orClause", "andClause", "col",
  "colList", "op", "expr", "setClauses", "setClause", "asClause",
  "select_item", "select_list", "group_by_clause", "having_clause",
  "having_clauses", "tableRefsSimple", "tableRefSimple", "joinClauses",
  "joinClause", "opt_limit_clause", "selectStmt", "opt_distinct",
  "union_list", "order_clause", "order_clause_list",
  "opt_order_clause_list", "opt_asc_desc", "set_knob_type", "tbName",
  "colName", YY_NULLPTR
};

static const char *
yysymbol_name (yysymbol_kind_t yysymbol)
{
  return yytname[yysymbol];
}
#endif

#define YYPACT_NINF (-267)

#define yypact_value_is_default(Yyn) \
  ((Yyn) == YYPACT_NINF)

#define YYTABLE_NINF (-181)

#define yytable_value_is_error(Yyn) \
  0

/* YYPACT[STATE-NUM] -- Index in YYTABLE of the portion describing
   STATE-NUM.  */
static const yytype_int16 yypact[] =
{
     212,   123,    49,    20,   -62,    42,    63,   -62,   133,    30,
    -267,  -267,  -267,  -267,  -267,  -267,    19,   -24,  -267,    93,
      25,  -267,  -267,  -267,  -267,  -267,  -267,  -267,   124,   -62,
     -62,  -267,   -62,   -62,  -267,  -267,   -62,   -62,   150,  -267,
    -267,  -267,    91,   105,  -267,   193,    30,   198,   206,  -267,
    -267,   -62,   131,   137,  -267,   144,    -2,   227,   173,   203,
     181,   184,   186,   200,   202,   207,   177,  -267,   254,  -267,
       5,   215,  -267,   193,    30,   -62,  -267,   173,   173,   173,
     216,   173,    62,  -267,  -267,   -11,  -267,   231,   191,  -267,
      40,   240,   240,   240,   240,   219,  -267,    95,   236,   173,
       6,   193,  -267,   119,  -267,   275,   132,  -267,   196,   290,
     239,   233,   244,    22,    62,  -267,  -267,   260,   315,   234,
     173,  -267,   279,   285,  -267,   143,   284,   240,   258,   269,
     272,   277,   283,   291,  -267,  -267,  -267,  -267,  -267,  -267,
    -267,  -267,  -267,  -267,  -267,  -267,  -267,   352,    17,   117,
     306,  -267,  -267,   -62,     8,  -267,   173,  -267,   299,  -267,
    -267,  -267,   173,  -267,  -267,  -267,  -267,  -267,   242,   287,
    -267,   300,   382,   352,    62,  -267,   -43,    62,    84,   290,
     302,   310,   -22,   369,  -267,  -267,  -267,   305,  -267,  -267,
     279,  -267,  -267,   180,  -267,  -267,  -267,  -267,   307,   254,
     254,   254,   254,   254,   254,    30,   344,    50,   -62,   347,
     270,  -267,    17,   117,   -62,  -267,   316,  -267,  -267,  -267,
    -267,   290,   290,   216,   309,    77,  -267,   315,    26,    62,
    -267,   379,   116,  -267,  -267,   375,   314,   352,  -267,  -267,
    -267,   290,   290,   290,   254,  -267,  -267,  -267,  -267,  -267,
    -267,   193,    34,    99,   -26,  -267,   391,   355,   -62,    81,
      86,   111,   378,   380,   347,  -267,   347,   270,    17,   117,
     317,  -267,   289,   239,  -267,  -267,    62,  -267,   107,   290,
     293,   319,  -267,   116,   320,  -267,  -267,  -267,  -267,    11,
     352,  -267,   352,  -267,   330,   400,   240,   236,    16,   384,
     -62,   386,   -62,   387,   -62,   388,   -62,   -62,   355,   355,
     347,   347,   270,  -267,  -267,   129,  -267,  -267,  -267,  -267,
     295,   327,  -267,   -62,  -267,  -267,   400,   405,  -267,  -267,
     328,   237,  -267,   236,   368,    62,   392,   -62,   393,   -62,
     394,   -62,   395,   396,    16,    16,   355,   355,   347,  -267,
    -267,  -267,  -267,  -267,   240,   240,  -267,   279,  -267,   342,
    -267,  -267,    62,   398,    62,   399,    62,   401,    62,    62,
     368,  -267,    16,    16,   355,   270,   125,  -267,   338,  -267,
    -267,   377,  -267,    62,  -267,    62,  -267,    62,  -267,  -267,
    -267,  -267,  -267,    16,   347,  -267,  -267,  -267,   240,   348,
    -267,  -267,  -267,  -267,   355,  -267,  -267,   411
};

/* YYDEFACT[STATE-NUM] -- Default reduction number in state STATE-NUM.
   Performed when YYTABLE does not specify something else to do.  Zero
   means the default is an error.  */
static const yytype_uint8 yydefact[] =
{
       0,     0,     0,     0,     0,     0,     0,     0,     0,   163,
       4,     3,    13,    14,    15,    16,     0,     0,     5,     0,
       0,    11,     9,     6,    10,     7,     8,    17,     0,     0,
       0,    30,     0,     0,   180,    27,     0,     0,     0,   177,
     178,   179,     0,     0,   164,     0,   163,     0,     0,     1,
       2,     0,     0,     0,    26,     0,     0,    72,     0,     0,
       0,     0,     0,     0,     0,     0,   181,   126,   117,   127,
       0,     0,    86,     0,   163,     0,    18,     0,     0,     0,
       0,     0,     0,    33,   181,    72,    97,     0,     0,    19,
       0,     0,     0,     0,     0,     0,   118,     0,     0,     0,
       0,     0,    12,     0,    43,     0,     0,    45,     0,     0,
      31,     0,     0,     0,     0,    77,    73,    74,    75,     0,
       0,    34,     0,     0,    21,     0,     0,     0,     0,     0,
       0,     0,     0,     0,   111,   110,   114,   115,   105,   107,
     108,   106,   109,   112,   113,   116,   104,     0,    72,   135,
     137,   128,    85,     0,     0,    25,     0,    48,     0,    50,
      47,    28,     0,    29,    59,    55,    57,    60,     0,     0,
      51,     0,     0,     0,     0,    82,     0,     0,     0,     0,
       0,     0,     0,     0,    93,    92,    94,    89,    90,    91,
       0,    98,    99,   100,    20,    22,    23,    24,     0,   117,
     117,   117,   117,   117,   117,   163,     0,     0,     0,   130,
      72,   138,    72,   135,     0,    44,     0,    46,    56,    58,
      53,     0,     0,     0,     0,     0,    84,    76,     0,     0,
      78,     0,     0,    65,    66,     0,     0,     0,    95,    96,
      61,     0,     0,     0,   117,   119,   120,   122,   123,   124,
     125,     0,     0,     0,     0,   136,     0,   134,     0,     0,
       0,     0,     0,     0,   130,   140,   130,    72,    72,   135,
       0,    52,     0,    32,    70,    83,     0,    80,     0,     0,
       0,     0,    67,     0,     0,   102,   101,   103,   121,     0,
       0,   165,     0,   167,     0,   173,     0,     0,   173,   142,
       0,     0,     0,     0,     0,     0,     0,     0,   134,   134,
     130,   130,    72,    49,    54,     0,    79,    62,    63,    68,
       0,     0,    71,     0,   166,   168,   173,     0,    42,    87,
     129,     0,   132,     0,   161,     0,   144,     0,   148,     0,
     152,     0,   156,   158,   173,   173,   134,   134,   130,    81,
      64,    69,   139,    41,     0,     0,    89,     0,   133,     0,
      36,   141,     0,   146,     0,   150,     0,   154,     0,     0,
     161,    38,   173,   173,   134,    72,   176,   170,   172,    88,
     131,   159,   143,     0,   147,     0,   151,     0,   155,   157,
      35,    37,    40,   173,   130,   175,   174,   169,     0,     0,
     145,   149,   153,    39,   134,   171,   160,   162
};

/* YYPGOTO[NTERM-NUM].  */
static const yytype_int16 yypgoto[] =
{
    -267,  -267,  -267,  -267,  -267,  -267,  -267,  -267,  -267,  -267,
     101,   281,  -267,  -205,   217,  -120,   -93,   -84,   -14,  -109,
     261,   -45,  -267,   108,    85,  -267,   321,   157,   -95,   -63,
    -250,   110,  -266,  -130,  -142,  -200,  -267,    74,  -158,   -34,
    -267,    47,  -267,  -195,  -267,  -267,     0,    10
};

/* YYDEFGOTO[NTERM-NUM].  */
static const yytype_int16 yydefgoto[] =
{
       0,    19,    20,    21,    22,    23,    24,    25,    26,   103,
     106,   104,   160,   169,   110,   170,   115,    83,   116,   117,
     118,   119,   330,   190,   240,    85,    86,    96,    69,    70,
     257,   332,   298,   148,   149,   210,   265,   360,   206,    45,
     207,   377,   378,   328,   397,    43,    71,    72
};

/* YYTABLE[YYPACT[STATE-NUM]] -- What to do in state STATE-NUM.  If
   positive, shift that token.  If negative, reduce the rule whose
   number is the opposite.  If YYTABLE_NINF, syntax error.  */
static const yytype_int16 yytable[] =
{
      68,   121,   192,   151,    35,   176,    82,    38,   234,    80,
     100,   213,    73,   267,   308,   224,   309,   272,    97,   153,
     175,   214,    34,   212,   323,   294,    32,   280,    68,    52,
      53,   327,    54,    55,    82,   177,    56,    57,   154,    46,
     101,   333,   344,   345,    33,   129,   130,   131,   132,   133,
     226,    76,    36,    68,   205,    29,    68,   235,   295,   231,
     346,   347,    48,    47,   209,   225,   255,   112,    87,   312,
     238,   112,   269,    30,   281,   102,    37,   193,   320,   284,
     372,   373,   198,   120,   268,   230,    44,   105,   107,   107,
      81,   107,   290,    49,   291,   293,   127,   150,   374,    98,
      98,   271,    98,   334,   253,    98,    66,   112,   393,   152,
      66,   208,   300,    31,   174,    50,   299,   302,   276,   205,
     278,   285,   286,   287,    66,   321,   264,    27,   266,   112,
      87,   353,   324,   395,   325,   277,   205,    51,   407,   396,
     128,   113,   304,   254,   404,   239,    66,    28,  -139,   370,
     371,    59,   375,   150,   114,   177,   301,   292,   336,   317,
     338,   303,   340,   228,   342,   343,   105,   315,    66,    58,
     275,   251,   217,    39,    40,    41,   229,   391,   392,    34,
     108,   352,   111,   310,   311,   177,   305,   147,   289,  -139,
    -139,  -139,    42,  -139,  -139,   363,    60,   365,   403,   367,
     316,   164,   331,   165,   166,   167,    68,   177,   150,   195,
     196,   168,   155,   156,   150,     1,    75,     2,    74,     3,
       4,     5,   349,    77,     6,   161,   162,   134,   348,    78,
       7,     8,     9,   135,   136,   137,    79,   238,   331,    61,
      62,    63,    64,    65,    82,    10,    11,    12,    13,    14,
      15,   329,    68,   123,   124,    16,   125,    84,   150,   126,
     179,   180,   181,   182,    88,   138,   139,   140,   141,   142,
      89,   143,   144,  -180,   145,   241,    90,    66,    91,   242,
     243,    17,    61,    62,    63,    64,    65,    82,    68,   163,
     162,   394,    92,    67,    93,    18,   157,   158,   159,    94,
     150,   258,   150,   146,   150,    95,   150,   150,   109,   376,
     379,    99,   239,   183,   184,   185,   186,   184,   185,   186,
      66,   361,   122,   150,    66,   187,   172,   162,   356,   218,
     219,   188,   189,   171,   188,   189,   173,   150,   177,   150,
     178,   150,   259,   260,   261,   194,   262,   263,   382,   197,
     384,   199,   386,   376,   388,   389,   245,   246,   247,   248,
     249,   250,   200,    66,   164,   201,   165,   166,   167,   400,
     202,   401,   205,   402,   168,   164,   203,   165,   166,   167,
     220,   221,   314,   221,   204,   168,   318,   221,   350,   221,
     211,   216,   222,   223,   232,   233,   236,   237,   252,   256,
     244,   288,   274,   270,   279,   282,   283,   296,   297,   306,
     313,   307,   319,   322,   326,   327,   335,   337,   339,   341,
     351,   354,   355,   359,   362,   364,   366,   368,   369,   381,
     383,   385,   398,   387,   399,   406,   333,   215,   227,   357,
     273,   191,   380,   358,   390,   405
};

static const yytype_int16 yycheck[] =
{
      45,    85,   122,    98,     4,   114,    17,     7,    30,    11,
      73,   153,    46,   213,   264,   173,   266,   222,    13,    13,
     113,    13,    84,   153,    13,    51,     6,   232,    73,    29,
      30,    15,    32,    33,    17,    78,    36,    37,   101,    20,
      74,    25,   308,   309,    24,    90,    91,    92,    93,    94,
      93,    51,    10,    98,    20,     6,   101,    79,    84,   179,
     310,   311,    86,    44,   148,   174,   208,    45,    58,   269,
     190,    45,   214,    24,   232,    75,    13,   122,   283,   237,
     346,   347,   127,    94,   214,   178,    56,    77,    78,    79,
      92,    81,    58,     0,   252,   253,    56,    97,   348,    94,
      94,   221,    94,   298,    54,    94,    84,    45,   374,    99,
      84,    94,    31,    64,    92,    90,   258,    31,    92,    20,
     229,   241,   242,   243,    84,   283,   210,     4,   212,    45,
     120,   326,   290,     8,   292,   228,    20,    13,   404,    14,
     100,    79,    31,    93,   394,   190,    84,    24,    31,   344,
     345,    60,   352,   153,    92,    78,    75,    58,   300,   279,
     302,    75,   304,    79,   306,   307,   156,   276,    84,    19,
      93,   205,   162,    40,    41,    42,    92,   372,   373,    84,
      79,   323,    81,   267,   268,    78,    75,    92,   251,    72,
      73,    74,    59,    76,    77,   337,    91,   339,   393,   341,
      93,    85,   297,    87,    88,    89,   251,    78,   208,    66,
      67,    95,    93,    94,   214,     3,    10,     5,    20,     7,
       8,     9,    93,    92,    12,    93,    94,     8,   312,    92,
      18,    19,    20,    14,    15,    16,    92,   357,   333,    46,
      47,    48,    49,    50,    17,    33,    34,    35,    36,    37,
      38,   296,   297,    62,    63,    43,    65,    84,   258,    68,
      26,    27,    28,    29,    61,    46,    47,    48,    49,    50,
      89,    52,    53,    96,    55,    95,    92,    84,    92,    99,
     100,    69,    46,    47,    48,    49,    50,    17,   333,    93,
      94,   375,    92,   100,    92,    83,    21,    22,    23,    92,
     300,    31,   302,    84,   304,    51,   306,   307,    92,   354,
     355,    96,   357,    79,    80,    81,    82,    80,    81,    82,
      84,   335,    91,   323,    84,    91,    93,    94,    91,    87,
      88,    97,    98,    94,    97,    98,    92,   337,    78,   339,
      25,   341,    72,    73,    74,    60,    76,    77,   362,    65,
     364,    93,   366,   398,   368,   369,   199,   200,   201,   202,
     203,   204,    93,    84,    85,    93,    87,    88,    89,   383,
      93,   385,    20,   387,    95,    85,    93,    87,    88,    89,
      93,    94,    93,    94,    93,    95,    93,    94,    93,    94,
      84,    92,    92,    11,    92,    85,    27,    92,    54,    52,
      93,   244,    93,    87,    25,    30,    92,    16,    53,    31,
      93,    31,    93,    93,    84,    15,    32,    31,    31,    31,
      93,    16,    94,    55,    32,    32,    32,    32,    32,    87,
      32,    32,    94,    32,    57,    87,    25,   156,   177,   331,
     223,   120,   357,   333,   370,   398
};

/* YYSTOS[STATE-NUM] -- The symbol kind of the accessing symbol of
   state STATE-NUM.  */
static const yytype_uint8 yystos[] =
{
       0,     3,     5,     7,     8,     9,    12,    18,    19,    20,
      33,    34,    35,    36,    37,    38,    43,    69,    83,   102,
     103,   104,   105,   106,   107,   108,   109,     4,    24,     6,
      24,    64,     6,    24,    84,   147,    10,    13,   147,    40,
      41,    42,    59,   146,    56,   140,    20,    44,    86,     0,
      90,    13,   147,   147,   147,   147,   147,   147,    19,    60,
      91,    46,    47,    48,    49,    50,    84,   100,   122,   129,
     130,   147,   148,   140,    20,    10,   147,    92,    92,    92,
      11,    92,    17,   118,    84,   126,   127,   148,    61,    89,
      92,    92,    92,    92,    92,    51,   128,    13,    94,    96,
     130,   140,   147,   110,   112,   148,   111,   148,   111,    92,
     115,   111,    45,    79,    92,   117,   119,   120,   121,   122,
      94,   118,    91,    62,    63,    65,    68,    56,   100,   122,
     122,   122,   122,   122,     8,    14,    15,    16,    46,    47,
      48,    49,    50,    52,    53,    55,    84,    92,   134,   135,
     147,   129,   148,    13,   130,    93,    94,    21,    22,    23,
     113,    93,    94,    93,    85,    87,    88,    89,    95,   114,
     116,    94,    93,    92,    92,   117,   120,    78,    25,    26,
      27,    28,    29,    79,    80,    81,    82,    91,    97,    98,
     124,   127,   116,   122,    60,    66,    67,    65,   122,    93,
      93,    93,    93,    93,    93,    20,   139,   141,    94,   118,
     136,    84,   134,   135,    13,   112,    92,   148,    87,    88,
      93,    94,    92,    11,   139,   120,    93,   121,    79,    92,
     117,   116,    92,    85,    30,    79,    27,    92,   116,   122,
     125,    95,    99,   100,    93,   128,   128,   128,   128,   128,
     128,   140,    54,    54,    93,   135,    52,   131,    31,    72,
      73,    74,    76,    77,   118,   137,   118,   136,   134,   135,
      87,   116,   114,   115,    93,    93,    92,   117,   120,    25,
     114,   139,    30,    92,   139,   116,   116,   116,   128,   130,
      58,   139,    58,   139,    51,    84,    16,    53,   133,   135,
      31,    75,    31,    75,    31,    75,    31,    31,   131,   131,
     118,   118,   136,    93,    93,   120,    93,   116,    93,    93,
     114,   139,    93,    13,   139,   139,    84,    15,   144,   122,
     123,   129,   132,    25,   144,    32,   135,    31,   135,    31,
     135,    31,   135,   135,   133,   133,   131,   131,   118,    93,
      93,    93,   135,   144,    16,    94,    91,   124,   132,    55,
     138,   119,    32,   135,    32,   135,    32,   135,    32,    32,
     144,   144,   133,   133,   131,   136,   122,   142,   143,   122,
     125,    87,   119,    32,   119,    32,   119,    32,   119,   119,
     138,   144,   144,   133,   118,     8,    14,   145,    94,    57,
     119,   119,   119,   144,   131,   142,    87,   133
};

/* YYR1[RULE-NUM] -- Symbol kind of the left-hand side of rule RULE-NUM.  */
static const yytype_uint8 yyr1[] =
{
       0,   101,   102,   102,   102,   102,   103,   103,   103,   103,
     103,   103,   104,   105,   105,   105,   105,   106,   106,   107,
     107,   107,   107,   107,   107,   108,   108,   108,   108,   108,
     108,   109,   109,   109,   109,   109,   109,   109,   109,   109,
     109,   109,   109,   110,   110,   111,   111,   112,   113,   113,
     113,   114,   114,   115,   115,   116,   116,   116,   116,   116,
     116,   117,   117,   117,   117,   117,   117,   117,   117,   117,
     117,   117,   118,   118,   119,   120,   120,   121,   121,   121,
     121,   121,   121,   121,   121,   122,   122,   123,   123,   124,
     124,   124,   124,   124,   124,   125,   125,   126,   126,   127,
     127,   127,   127,   127,   128,   128,   128,   128,   128,   128,
     128,   128,   128,   128,   128,   128,   128,   128,   129,   129,
     129,   129,   129,   129,   129,   129,   130,   130,   130,   131,
     131,   132,   133,   133,   133,   134,   134,   135,   135,   136,
     136,   137,   137,   137,   137,   137,   137,   137,   137,   137,
     137,   137,   137,   137,   137,   137,   137,   137,   137,   138,
     138,   138,   139,   140,   140,   141,   141,   141,   141,   142,
     143,   143,   144,   144,   145,   145,   145,   146,   146,   146,
     147,   148
};

/* YYR2[RULE-NUM] -- Number of symbols on the right-hand side of rule RULE-NUM.  */
static const yytype_int8 yyr2[] =
{
       0,     2,     2,     1,     1,     1,     1,     1,     1,     1,
       1,     1,     4,     1,     1,     1,     1,     2,     4,     4,
       6,     5,     6,     6,     6,     6,     3,     2,     6,     6,
       2,     5,     8,     4,     5,    11,    10,    11,    10,    12,
      11,    10,     9,     1,     3,     1,     3,     2,     1,     4,
       1,     1,     3,     3,     5,     1,     2,     1,     2,     1,
       1,     3,     5,     5,     6,     3,     3,     4,     5,     6,
       4,     5,     0,     2,     1,     1,     3,     1,     3,     5,
       4,     6,     2,     4,     3,     3,     1,     1,     3,     1,
       1,     1,     1,     1,     1,     1,     1,     1,     3,     3,
       3,     5,     5,     5,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     0,     2,     5,
       5,     6,     5,     5,     5,     5,     1,     1,     3,     3,
       0,     3,     2,     3,     0,     1,     3,     1,     2,     0,
       2,     4,     2,     5,     3,     6,     4,     5,     3,     6,
       4,     5,     3,     6,     4,     5,     3,     5,     3,     2,
       4,     0,     9,     0,     1,     3,     4,     3,     4,     2,
       1,     3,     3,     0,     1,     1,     0,     1,     1,     1,
       1,     1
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
#line 80 "/workspace/src/parser/yacc.y"
    {
        parse_tree = (yyvsp[-1].sv_node);
        YYACCEPT;
    }
#line 1907 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 3: /* start: HELP  */
#line 85 "/workspace/src/parser/yacc.y"
    {
        parse_tree = std::make_shared<Help>();
        YYACCEPT;
    }
#line 1916 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 4: /* start: EXIT  */
#line 90 "/workspace/src/parser/yacc.y"
    {
        parse_tree = nullptr;
        YYACCEPT;
    }
#line 1925 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 5: /* start: T_EOF  */
#line 95 "/workspace/src/parser/yacc.y"
    {
        parse_tree = nullptr;
        YYACCEPT;
    }
#line 1934 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 12: /* loadStmt: LOAD FILE_PATH INTO tbName  */
#line 112 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<LoadStmt>((yyvsp[-2].sv_str), (yyvsp[0].sv_str));
    }
#line 1942 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 13: /* txnStmt: TXN_BEGIN  */
#line 119 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<TxnBegin>();
    }
#line 1950 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 14: /* txnStmt: TXN_COMMIT  */
#line 123 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<TxnCommit>();
    }
#line 1958 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 15: /* txnStmt: TXN_ABORT  */
#line 127 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<TxnAbort>();
    }
#line 1966 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 16: /* txnStmt: TXN_ROLLBACK  */
#line 131 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<TxnRollback>();
    }
#line 1974 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 17: /* dbStmt: SHOW TABLES  */
#line 138 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<ShowTables>();
    }
#line 1982 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 18: /* dbStmt: SHOW INDEX FROM tbName  */
#line 142 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<ShowIndex>((yyvsp[0].sv_str));
    }
#line 1990 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 19: /* setStmt: SET set_knob_type '=' VALUE_BOOL  */
#line 149 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<SetStmt>((yyvsp[-2].sv_setKnobType), (yyvsp[0].sv_bool));
    }
#line 1998 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 20: /* setStmt: SET TRANSACTION ISOLATION LEVEL SNAPSHOT ISOLATION  */
#line 153 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<SetIsolationLevelStmt>(SV_ISOLATION_SNAPSHOT);
    }
#line 2006 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 21: /* setStmt: SET TRANSACTION ISOLATION LEVEL SERIALIZABLE  */
#line 157 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<SetIsolationLevelStmt>(SV_ISOLATION_SERIALIZABLE);
    }
#line 2014 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 22: /* setStmt: SET TRANSACTION ISOLATION LEVEL READ UNCOMMITTED  */
#line 161 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<SetIsolationLevelStmt>(SV_ISOLATION_READ_UNCOMMITTED);
    }
#line 2022 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 23: /* setStmt: SET TRANSACTION ISOLATION LEVEL READ COMMITTED  */
#line 165 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<SetIsolationLevelStmt>(SV_ISOLATION_READ_COMMITTED);
    }
#line 2030 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 24: /* setStmt: SET TRANSACTION ISOLATION LEVEL REPEATABLE READ  */
#line 169 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<SetIsolationLevelStmt>(SV_ISOLATION_REPEATABLE_READ);
    }
#line 2038 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 25: /* ddl: CREATE TABLE tbName '(' fieldList ')'  */
#line 176 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<CreateTable>((yyvsp[-3].sv_str), (yyvsp[-1].sv_fields));
    }
#line 2046 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 26: /* ddl: DROP TABLE tbName  */
#line 180 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<DropTable>((yyvsp[0].sv_str));
    }
#line 2054 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 27: /* ddl: DESC tbName  */
#line 184 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<DescTable>((yyvsp[0].sv_str));
    }
#line 2062 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 28: /* ddl: CREATE INDEX tbName '(' colNameList ')'  */
#line 188 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<CreateIndex>((yyvsp[-3].sv_str), (yyvsp[-1].sv_strs));
    }
#line 2070 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 29: /* ddl: DROP INDEX tbName '(' colNameList ')'  */
#line 192 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<DropIndex>((yyvsp[-3].sv_str), (yyvsp[-1].sv_strs));
    }
#line 2078 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 30: /* ddl: CREATE STATIC_CHECKPOINT  */
#line 196 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<CreateStaticCheckpoint>();
    }
#line 2086 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 31: /* dml: INSERT INTO tbName VALUES valueLists  */
#line 203 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<InsertStmt>((yyvsp[-2].sv_str), (yyvsp[0].sv_value_lists));
    }
#line 2094 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 32: /* dml: INSERT INTO tbName '(' colNameList ')' VALUES valueLists  */
#line 207 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<InsertStmt>((yyvsp[-5].sv_str), (yyvsp[-3].sv_strs), (yyvsp[0].sv_value_lists));
    }
#line 2102 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 33: /* dml: DELETE FROM tbName optWhereClause  */
#line 211 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<DeleteStmt>((yyvsp[-1].sv_str), (yyvsp[0].sv_conds));
    }
#line 2110 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 34: /* dml: UPDATE tbName SET setClauses optWhereClause  */
#line 215 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<UpdateStmt>((yyvsp[-3].sv_str), (yyvsp[-1].sv_set_clauses), (yyvsp[0].sv_conds));
    }
#line 2118 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 35: /* dml: SELECT opt_distinct select_list FROM tableRefSimple joinClauses optWhereClause group_by_clause having_clauses opt_order_clause_list opt_limit_clause  */
#line 219 "/workspace/src/parser/yacc.y"
    {
        // 构建表列表
        std::vector<std::string> tables;
        tables.push_back((yyvsp[-6].sv_table_alias).first);  // 第一个表
        
        // 添加 JOIN 的表
        for (const auto& join_expr : (yyvsp[-5].sv_join_exprs)) {
            tables.push_back(join_expr->right);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>((yyvsp[-8].sv_bounds), tables, (yyvsp[-4].sv_conds), (yyvsp[-3].sv_cols), (yyvsp[-2].sv_havings), (yyvsp[-1].sv_orderbys), (yyvsp[0].sv_int_pair).first, (yyvsp[0].sv_int_pair).second);
        select_stmt->distinct = (yyvsp[-9].sv_bool);
        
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
#line 2153 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 36: /* dml: SELECT opt_distinct select_list FROM tableRefsSimple optWhereClause group_by_clause having_clauses opt_order_clause_list opt_limit_clause  */
#line 250 "/workspace/src/parser/yacc.y"
    {
        // 逗号分隔多表查询 (FROM t, d)
        std::vector<std::string> tables;
        for (const auto& ta : (yyvsp[-5].sv_table_aliases)) {
            tables.push_back(ta.first);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>((yyvsp[-7].sv_bounds), tables, (yyvsp[-4].sv_conds), (yyvsp[-3].sv_cols), (yyvsp[-2].sv_havings), (yyvsp[-1].sv_orderbys), (yyvsp[0].sv_int_pair).first, (yyvsp[0].sv_int_pair).second);
        select_stmt->distinct = (yyvsp[-8].sv_bool);
        
        // 处理别名
        for (const auto& ta : (yyvsp[-5].sv_table_aliases)) {
            if (!ta.second.empty()) {
                select_stmt->tab_aliases[ta.second] = ta.first;
            }
        }
        
        (yyval.sv_node) = select_stmt;
    }
#line 2177 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 37: /* dml: EXPLAIN SELECT opt_distinct select_list FROM tableRefSimple joinClauses optWhereClause group_by_clause having_clauses opt_order_clause_list  */
#line 270 "/workspace/src/parser/yacc.y"
    {
        std::vector<std::string> tables;
        tables.push_back((yyvsp[-5].sv_table_alias).first);
        
        for (const auto& join_expr : (yyvsp[-4].sv_join_exprs)) {
            tables.push_back(join_expr->right);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>((yyvsp[-7].sv_bounds), tables, (yyvsp[-3].sv_conds), (yyvsp[-2].sv_cols), (yyvsp[-1].sv_havings), (yyvsp[0].sv_orderbys));
        select_stmt->distinct = (yyvsp[-8].sv_bool);
        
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
#line 2207 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 38: /* dml: EXPLAIN SELECT opt_distinct select_list FROM tableRefsSimple optWhereClause group_by_clause having_clauses opt_order_clause_list  */
#line 296 "/workspace/src/parser/yacc.y"
    {
        // EXPLAIN SELECT ... FROM t1, t2 WHERE ...（逗号分隔多表）
        std::vector<std::string> tables;
        for (const auto& ta : (yyvsp[-4].sv_table_aliases)) {
            tables.push_back(ta.first);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>((yyvsp[-6].sv_bounds), tables, (yyvsp[-3].sv_conds), (yyvsp[-2].sv_cols), (yyvsp[-1].sv_havings), (yyvsp[0].sv_orderbys));
        select_stmt->distinct = (yyvsp[-7].sv_bool);
        
        for (const auto& ta : (yyvsp[-4].sv_table_aliases)) {
            if (!ta.second.empty()) {
                select_stmt->tab_aliases[ta.second] = ta.first;
            }
        }
        
        (yyval.sv_node) = std::make_shared<ExplainStmt>(false, select_stmt);
    }
#line 2230 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 39: /* dml: EXPLAIN ANALYZE SELECT opt_distinct select_list FROM tableRefSimple joinClauses optWhereClause group_by_clause having_clauses opt_order_clause_list  */
#line 315 "/workspace/src/parser/yacc.y"
    {
        std::vector<std::string> tables;
        tables.push_back((yyvsp[-5].sv_table_alias).first);
        
        for (const auto& join_expr : (yyvsp[-4].sv_join_exprs)) {
            tables.push_back(join_expr->right);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>((yyvsp[-7].sv_bounds), tables, (yyvsp[-3].sv_conds), (yyvsp[-2].sv_cols), (yyvsp[-1].sv_havings), (yyvsp[0].sv_orderbys));
        select_stmt->distinct = (yyvsp[-8].sv_bool);
        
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
#line 2260 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 40: /* dml: EXPLAIN ANALYZE SELECT opt_distinct select_list FROM tableRefsSimple optWhereClause group_by_clause having_clauses opt_order_clause_list  */
#line 341 "/workspace/src/parser/yacc.y"
    {
        // EXPLAIN ANALYZE SELECT ... FROM t1, t2 WHERE ...（逗号分隔多表）
        std::vector<std::string> tables;
        for (const auto& ta : (yyvsp[-4].sv_table_aliases)) {
            tables.push_back(ta.first);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>((yyvsp[-6].sv_bounds), tables, (yyvsp[-3].sv_conds), (yyvsp[-2].sv_cols), (yyvsp[-1].sv_havings), (yyvsp[0].sv_orderbys));
        select_stmt->distinct = (yyvsp[-7].sv_bool);
        
        for (const auto& ta : (yyvsp[-4].sv_table_aliases)) {
            if (!ta.second.empty()) {
                select_stmt->tab_aliases[ta.second] = ta.first;
            }
        }
        
        (yyval.sv_node) = std::make_shared<ExplainStmt>(true, select_stmt);
    }
#line 2283 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 41: /* dml: SELECT opt_distinct select_list FROM '(' union_list ')' AS IDENTIFIER opt_order_clause_list  */
#line 360 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<UnionStmt>((yyvsp[-4].sv_union_list_info).stmts, (yyvsp[0].sv_orderbys), (yyvsp[-4].sv_union_list_info).all);
    }
#line 2291 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 42: /* dml: SELECT opt_distinct select_list FROM '(' union_list ')' IDENTIFIER opt_order_clause_list  */
#line 364 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<UnionStmt>((yyvsp[-3].sv_union_list_info).stmts, (yyvsp[0].sv_orderbys), (yyvsp[-3].sv_union_list_info).all);
    }
#line 2299 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 43: /* fieldList: field  */
#line 371 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_fields) = std::vector<std::shared_ptr<Field>>{(yyvsp[0].sv_field)};
    }
#line 2307 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 44: /* fieldList: fieldList ',' field  */
#line 375 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_fields).push_back((yyvsp[0].sv_field));
    }
#line 2315 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 45: /* colNameList: colName  */
#line 382 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_strs) = std::vector<std::string>{(yyvsp[0].sv_str)};
    }
#line 2323 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 46: /* colNameList: colNameList ',' colName  */
#line 386 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_strs).push_back((yyvsp[0].sv_str));
    }
#line 2331 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 47: /* field: colName type  */
#line 393 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_field) = std::make_shared<ColDef>((yyvsp[-1].sv_str), (yyvsp[0].sv_type_len));
    }
#line 2339 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 48: /* type: INT  */
#line 400 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_type_len) = std::make_shared<TypeLen>(SV_TYPE_INT, sizeof(int));
    }
#line 2347 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 49: /* type: CHAR '(' VALUE_INT ')'  */
#line 404 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_type_len) = std::make_shared<TypeLen>(SV_TYPE_STRING, (yyvsp[-1].sv_int));
    }
#line 2355 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 50: /* type: FLOAT  */
#line 408 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_type_len) = std::make_shared<TypeLen>(SV_TYPE_FLOAT, sizeof(float));
    }
#line 2363 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 51: /* valueList: value  */
#line 415 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_vals) = std::vector<std::shared_ptr<Value>>{(yyvsp[0].sv_val)};
    }
#line 2371 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 52: /* valueList: valueList ',' value  */
#line 419 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_vals).push_back((yyvsp[0].sv_val));
    }
#line 2379 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 53: /* valueLists: '(' valueList ')'  */
#line 426 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_value_lists) = std::vector<std::vector<std::shared_ptr<Value>>>{(yyvsp[-1].sv_vals)};
    }
#line 2387 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 54: /* valueLists: valueLists ',' '(' valueList ')'  */
#line 430 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_value_lists).push_back((yyvsp[-1].sv_vals));
    }
#line 2395 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 55: /* value: VALUE_INT  */
#line 437 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_val) = std::make_shared<IntLit>((yyvsp[0].sv_int));
    }
#line 2403 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 56: /* value: '-' VALUE_INT  */
#line 441 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_val) = std::make_shared<IntLit>(-(yyvsp[0].sv_int));
    }
#line 2411 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 57: /* value: VALUE_FLOAT  */
#line 445 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_val) = std::make_shared<FloatLit>((yyvsp[0].sv_float));
    }
#line 2419 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 58: /* value: '-' VALUE_FLOAT  */
#line 449 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_val) = std::make_shared<FloatLit>(-(yyvsp[0].sv_float));
    }
#line 2427 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 59: /* value: VALUE_STRING  */
#line 453 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_val) = std::make_shared<StringLit>((yyvsp[0].sv_str));
    }
#line 2435 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 60: /* value: VALUE_BOOL  */
#line 457 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_val) = std::make_shared<BoolLit>((yyvsp[0].sv_bool));
    }
#line 2443 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 61: /* condition: col op expr  */
#line 464 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_cond) = std::make_shared<BinaryExpr>((yyvsp[-2].sv_col), (yyvsp[-1].sv_comp_op), (yyvsp[0].sv_expr));
    }
#line 2451 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 62: /* condition: col BETWEEN value AND value  */
#line 468 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_cond) = std::make_shared<BetweenExpr>((yyvsp[-4].sv_col), (yyvsp[-2].sv_val), (yyvsp[0].sv_val));
    }
#line 2459 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 63: /* condition: col IN '(' valueList ')'  */
#line 472 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_cond) = std::make_shared<InExpr>((yyvsp[-4].sv_col), (yyvsp[-1].sv_vals));
    }
#line 2467 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 64: /* condition: col NOT IN '(' valueList ')'  */
#line 476 "/workspace/src/parser/yacc.y"
    {
        // NOT IN 值列表：等价于 NOT (col=v1 OR col=v2 ...)，由 analyzer 展开
        (yyval.sv_cond) = std::make_shared<NotExpr>(std::make_shared<InExpr>((yyvsp[-5].sv_col), (yyvsp[-1].sv_vals)));
    }
#line 2476 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 65: /* condition: col LIKE VALUE_STRING  */
#line 481 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_cond) = std::make_shared<LikeExpr>((yyvsp[-2].sv_col), (yyvsp[0].sv_str));
    }
#line 2484 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 66: /* condition: col IS NULL_  */
#line 485 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_cond) = std::make_shared<IsNullExpr>((yyvsp[-2].sv_col), false);
    }
#line 2492 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 67: /* condition: col IS NOT NULL_  */
#line 489 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_cond) = std::make_shared<IsNullExpr>((yyvsp[-3].sv_col), true);
    }
#line 2500 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 68: /* condition: col IN '(' selectStmt ')'  */
#line 494 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_cond) = std::make_shared<SubQueryExpr>((yyvsp[-4].sv_col), std::dynamic_pointer_cast<ast::SelectStmt>((yyvsp[-1].sv_node)), false, true, false);
    }
#line 2508 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 69: /* condition: col NOT IN '(' selectStmt ')'  */
#line 498 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_cond) = std::make_shared<SubQueryExpr>((yyvsp[-5].sv_col), std::dynamic_pointer_cast<ast::SelectStmt>((yyvsp[-1].sv_node)), false, true, true);
    }
#line 2516 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 70: /* condition: EXISTS '(' selectStmt ')'  */
#line 502 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_cond) = std::make_shared<SubQueryExpr>(nullptr, std::dynamic_pointer_cast<ast::SelectStmt>((yyvsp[-1].sv_node)), true, false, false);
    }
#line 2524 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 71: /* condition: col '=' '(' selectStmt ')'  */
#line 506 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_cond) = std::make_shared<SubQueryExpr>((yyvsp[-4].sv_col), std::dynamic_pointer_cast<ast::SelectStmt>((yyvsp[-1].sv_node)), false, false, false);
    }
#line 2532 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 72: /* optWhereClause: %empty  */
#line 512 "/workspace/src/parser/yacc.y"
                      { /* ignore*/ }
#line 2538 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 73: /* optWhereClause: WHERE whereClause  */
#line 514 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_conds) = (yyvsp[0].sv_conds);
    }
#line 2546 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 74: /* whereClause: orClause  */
#line 520 "/workspace/src/parser/yacc.y"
                 { (yyval.sv_conds) = (yyvsp[0].sv_conds); }
#line 2552 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 75: /* orClause: andClause  */
#line 525 "/workspace/src/parser/yacc.y"
                  { (yyval.sv_conds) = (yyvsp[0].sv_conds); }
#line 2558 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 76: /* orClause: orClause OR andClause  */
#line 527 "/workspace/src/parser/yacc.y"
    {
        // 归一化：整个 OR 表达式用单个 OrExpr 表示，其 children 为各 OR 项（AND 组）
        std::vector<std::shared_ptr<TreeNode>> children;
        if ((yyvsp[-2].sv_conds).size() == 1 && std::dynamic_pointer_cast<OrExpr>((yyvsp[-2].sv_conds)[0])) {
            children = std::dynamic_pointer_cast<OrExpr>((yyvsp[-2].sv_conds)[0])->children;
        } else {
            children.push_back(std::make_shared<AndExpr>((yyvsp[-2].sv_conds)));
        }
        children.push_back(std::make_shared<AndExpr>((yyvsp[0].sv_conds)));
        (yyval.sv_conds) = { std::make_shared<OrExpr>(children) };
    }
#line 2574 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 77: /* andClause: condition  */
#line 542 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_conds) = std::vector<std::shared_ptr<TreeNode>>{(yyvsp[0].sv_cond)};
    }
#line 2582 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 78: /* andClause: andClause AND condition  */
#line 546 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_conds).push_back((yyvsp[0].sv_cond));
    }
#line 2590 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 79: /* andClause: andClause AND '(' orClause ')'  */
#line 550 "/workspace/src/parser/yacc.y"
    {
        for (auto& c : (yyvsp[-1].sv_conds)) (yyval.sv_conds).push_back(c);
    }
#line 2598 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 80: /* andClause: andClause AND NOT condition  */
#line 554 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_conds).push_back(std::make_shared<NotExpr>((yyvsp[0].sv_cond)));
    }
#line 2606 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 81: /* andClause: andClause AND NOT '(' orClause ')'  */
#line 558 "/workspace/src/parser/yacc.y"
    {
        // 德摩根：对括号内 orClause 各项取反后并入 AND 链
        for (auto& c : (yyvsp[-1].sv_conds)) (yyval.sv_conds).push_back(std::make_shared<NotExpr>(c));
    }
#line 2615 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 82: /* andClause: NOT condition  */
#line 563 "/workspace/src/parser/yacc.y"
    {
        // NOT 优先级高于 AND，只作用于单个条件
        (yyval.sv_conds) = std::vector<std::shared_ptr<TreeNode>>{std::make_shared<NotExpr>((yyvsp[0].sv_cond))};
    }
#line 2624 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 83: /* andClause: NOT '(' orClause ')'  */
#line 568 "/workspace/src/parser/yacc.y"
    {
        // 德摩根：对括号内 orClause 各项取反
        std::vector<std::shared_ptr<TreeNode>> v;
        for (auto& c : (yyvsp[-1].sv_conds)) v.push_back(std::make_shared<NotExpr>(c));
        (yyval.sv_conds) = v;
    }
#line 2635 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 84: /* andClause: '(' orClause ')'  */
#line 575 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_conds) = (yyvsp[-1].sv_conds);
    }
#line 2643 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 85: /* col: tbName '.' colName  */
#line 582 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_col) = std::make_shared<Col>((yyvsp[-2].sv_str), (yyvsp[0].sv_str));
    }
#line 2651 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 86: /* col: colName  */
#line 586 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_col) = std::make_shared<Col>("", (yyvsp[0].sv_str));
    }
#line 2659 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 87: /* colList: col  */
#line 593 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_cols) = std::vector<std::shared_ptr<Col>>{(yyvsp[0].sv_col)};
    }
#line 2667 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 88: /* colList: colList ',' col  */
#line 597 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_cols).push_back((yyvsp[0].sv_col));
    }
#line 2675 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 89: /* op: '='  */
#line 604 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_comp_op) = SV_OP_EQ;
    }
#line 2683 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 90: /* op: '<'  */
#line 608 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_comp_op) = SV_OP_LT;
    }
#line 2691 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 91: /* op: '>'  */
#line 612 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_comp_op) = SV_OP_GT;
    }
#line 2699 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 92: /* op: NEQ  */
#line 616 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_comp_op) = SV_OP_NE;
    }
#line 2707 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 93: /* op: LEQ  */
#line 620 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_comp_op) = SV_OP_LE;
    }
#line 2715 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 94: /* op: GEQ  */
#line 624 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_comp_op) = SV_OP_GE;
    }
#line 2723 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 95: /* expr: value  */
#line 631 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_expr) = std::static_pointer_cast<Expr>((yyvsp[0].sv_val));
    }
#line 2731 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 96: /* expr: col  */
#line 635 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_expr) = std::static_pointer_cast<Expr>((yyvsp[0].sv_col));
    }
#line 2739 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 97: /* setClauses: setClause  */
#line 642 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_set_clauses) = std::vector<std::shared_ptr<SetClause>>{(yyvsp[0].sv_set_clause)};
    }
#line 2747 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 98: /* setClauses: setClauses ',' setClause  */
#line 646 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_set_clauses).push_back((yyvsp[0].sv_set_clause));
    }
#line 2755 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 99: /* setClause: colName '=' value  */
#line 653 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_set_clause) = std::make_shared<SetClause>((yyvsp[-2].sv_str), (yyvsp[0].sv_val));
    }
#line 2763 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 100: /* setClause: colName '=' col  */
#line 657 "/workspace/src/parser/yacc.y"
    {
        // 纯列拷贝: colName = col（如 TPC-C: SET s_ytd = s_ytd）
        (yyval.sv_set_clause) = std::make_shared<SetClause>((yyvsp[-2].sv_str), (yyvsp[0].sv_col), SV_ARITH_NONE, nullptr);
    }
#line 2772 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 101: /* setClause: colName '=' col '+' value  */
#line 662 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_set_clause) = std::make_shared<SetClause>((yyvsp[-4].sv_str), (yyvsp[-2].sv_col), SV_ARITH_ADD, (yyvsp[0].sv_val));
    }
#line 2780 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 102: /* setClause: colName '=' col '-' value  */
#line 666 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_set_clause) = std::make_shared<SetClause>((yyvsp[-4].sv_str), (yyvsp[-2].sv_col), SV_ARITH_SUB, (yyvsp[0].sv_val));
    }
#line 2788 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 103: /* setClause: colName '=' col '*' value  */
#line 670 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_set_clause) = std::make_shared<SetClause>((yyvsp[-4].sv_str), (yyvsp[-2].sv_col), SV_ARITH_MUL, (yyvsp[0].sv_val));
    }
#line 2796 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 104: /* asClause: AS IDENTIFIER  */
#line 677 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = (yyvsp[0].sv_str);
    }
#line 2804 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 105: /* asClause: AS COUNT  */
#line 681 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "count";
    }
#line 2812 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 106: /* asClause: AS SUM  */
#line 685 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "sum";
    }
#line 2820 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 107: /* asClause: AS MAX  */
#line 689 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "max";
    }
#line 2828 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 108: /* asClause: AS MIN  */
#line 693 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "min";
    }
#line 2836 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 109: /* asClause: AS AVG  */
#line 697 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "avg";
    }
#line 2844 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 110: /* asClause: AS ASC  */
#line 701 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "asc";
    }
#line 2852 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 111: /* asClause: AS DESC  */
#line 705 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "desc";
    }
#line 2860 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 112: /* asClause: AS GROUP  */
#line 709 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "group";
    }
#line 2868 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 113: /* asClause: AS HAVING  */
#line 713 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "having";
    }
#line 2876 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 114: /* asClause: AS ORDER  */
#line 717 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "order";
    }
#line 2884 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 115: /* asClause: AS BY  */
#line 721 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "by";
    }
#line 2892 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 116: /* asClause: AS LIMIT  */
#line 725 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "limit";
    }
#line 2900 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 117: /* asClause: %empty  */
#line 729 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "";
    }
#line 2908 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 118: /* select_item: col asClause  */
#line 744 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-1].sv_col)), AGG_COL, std::move((yyvsp[0].sv_str)));
    }
#line 2916 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 119: /* select_item: COUNT '(' '*' ')' asClause  */
#line 748 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::make_shared<Col>("", ""), AGG_COUNT, std::move((yyvsp[0].sv_str)));
    }
#line 2924 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 120: /* select_item: COUNT '(' col ')' asClause  */
#line 752 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_COUNT, std::move((yyvsp[0].sv_str)));
    }
#line 2932 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 121: /* select_item: COUNT '(' DISTINCT col ')' asClause  */
#line 756 "/workspace/src/parser/yacc.y"
    {
        auto b = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_COUNT_DISTINCT, std::move((yyvsp[0].sv_str)));
        b->distinct = true;
        (yyval.sv_bound) = b;
    }
#line 2942 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 122: /* select_item: MAX '(' col ')' asClause  */
#line 762 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_MAX, std::move((yyvsp[0].sv_str)));
    }
#line 2950 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 123: /* select_item: MIN '(' col ')' asClause  */
#line 766 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_MIN, std::move((yyvsp[0].sv_str)));
    }
#line 2958 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 124: /* select_item: SUM '(' col ')' asClause  */
#line 770 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_SUM, std::move((yyvsp[0].sv_str)));
    }
#line 2966 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 125: /* select_item: AVG '(' col ')' asClause  */
#line 774 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_AVG, std::move((yyvsp[0].sv_str)));
    }
#line 2974 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 126: /* select_list: '*'  */
#line 781 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bounds) = {};
    }
#line 2982 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 127: /* select_list: select_item  */
#line 785 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bounds) = std::vector<std::shared_ptr<BoundExpr>>{(yyvsp[0].sv_bound)};
    }
#line 2990 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 128: /* select_list: select_list ',' select_item  */
#line 789 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bounds).push_back((yyvsp[0].sv_bound));
    }
#line 2998 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 129: /* group_by_clause: GROUP BY colList  */
#line 796 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_cols) = std::move((yyvsp[0].sv_cols));
    }
#line 3006 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 130: /* group_by_clause: %empty  */
#line 800 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_cols) = {};
    }
#line 3014 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 131: /* having_clause: select_item op expr  */
#line 807 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_having) = std::make_shared<HavingExpr>(std::move((yyvsp[-2].sv_bound)), (yyvsp[-1].sv_comp_op), std::move((yyvsp[0].sv_expr)));
    }
#line 3022 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 132: /* having_clauses: HAVING having_clause  */
#line 814 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_havings) = std::vector<std::shared_ptr<HavingExpr>>{(yyvsp[0].sv_having)};
    }
#line 3030 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 133: /* having_clauses: having_clauses AND having_clause  */
#line 818 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_havings).push_back((yyvsp[0].sv_having));
    }
#line 3038 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 134: /* having_clauses: %empty  */
#line 822 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_havings) = {};
    }
#line 3046 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 135: /* tableRefsSimple: tableRefSimple  */
#line 852 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_table_aliases) = std::vector<std::pair<std::string, std::string>>{(yyvsp[0].sv_table_alias)};
    }
#line 3054 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 136: /* tableRefsSimple: tableRefsSimple ',' tableRefSimple  */
#line 856 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_table_aliases).push_back((yyvsp[0].sv_table_alias));
    }
#line 3062 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 137: /* tableRefSimple: tbName  */
#line 863 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_table_alias) = std::make_pair((yyvsp[0].sv_str), std::string(""));  // 表名，无别名
    }
#line 3070 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 138: /* tableRefSimple: tbName IDENTIFIER  */
#line 867 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_table_alias) = std::make_pair((yyvsp[-1].sv_str), (yyvsp[0].sv_str));  // 表名，别名
    }
#line 3078 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 139: /* joinClauses: %empty  */
#line 874 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_join_exprs) = std::vector<std::shared_ptr<JoinExpr>>{};
    }
#line 3086 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 140: /* joinClauses: joinClauses joinClause  */
#line 878 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_join_exprs).push_back((yyvsp[0].sv_join_expr));
    }
#line 3094 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 141: /* joinClause: JOIN tableRefSimple ON whereClause  */
#line 885 "/workspace/src/parser/yacc.y"
    {
        auto join_expr = std::make_shared<JoinExpr>("", (yyvsp[-2].sv_table_alias).first, (yyvsp[0].sv_conds), INNER_JOIN);
        join_expr->right_alias = (yyvsp[-2].sv_table_alias).second;  // 保存右表别名
        (yyval.sv_join_expr) = join_expr;
    }
#line 3104 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 142: /* joinClause: JOIN tableRefSimple  */
#line 891 "/workspace/src/parser/yacc.y"
    {
        // JOIN without ON (conditions come from WHERE clause)
        auto join_expr = std::make_shared<JoinExpr>("", (yyvsp[0].sv_table_alias).first, std::vector<std::shared_ptr<TreeNode>>{}, INNER_JOIN);
        join_expr->right_alias = (yyvsp[0].sv_table_alias).second;
        (yyval.sv_join_expr) = join_expr;
    }
#line 3115 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 143: /* joinClause: LEFT JOIN tableRefSimple ON whereClause  */
#line 898 "/workspace/src/parser/yacc.y"
    {
        auto join_expr = std::make_shared<JoinExpr>("", (yyvsp[-2].sv_table_alias).first, (yyvsp[0].sv_conds), LEFT_JOIN);
        join_expr->right_alias = (yyvsp[-2].sv_table_alias).second;
        (yyval.sv_join_expr) = join_expr;
    }
#line 3125 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 144: /* joinClause: LEFT JOIN tableRefSimple  */
#line 904 "/workspace/src/parser/yacc.y"
    {
        auto join_expr = std::make_shared<JoinExpr>("", (yyvsp[0].sv_table_alias).first, std::vector<std::shared_ptr<TreeNode>>{}, LEFT_JOIN);
        join_expr->right_alias = (yyvsp[0].sv_table_alias).second;
        (yyval.sv_join_expr) = join_expr;
    }
#line 3135 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 145: /* joinClause: LEFT OUTER JOIN tableRefSimple ON whereClause  */
#line 910 "/workspace/src/parser/yacc.y"
    {
        auto join_expr = std::make_shared<JoinExpr>("", (yyvsp[-2].sv_table_alias).first, (yyvsp[0].sv_conds), LEFT_JOIN);
        join_expr->right_alias = (yyvsp[-2].sv_table_alias).second;
        (yyval.sv_join_expr) = join_expr;
    }
#line 3145 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 146: /* joinClause: LEFT OUTER JOIN tableRefSimple  */
#line 916 "/workspace/src/parser/yacc.y"
    {
        auto join_expr = std::make_shared<JoinExpr>("", (yyvsp[0].sv_table_alias).first, std::vector<std::shared_ptr<TreeNode>>{}, LEFT_JOIN);
        join_expr->right_alias = (yyvsp[0].sv_table_alias).second;
        (yyval.sv_join_expr) = join_expr;
    }
#line 3155 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 147: /* joinClause: RIGHT JOIN tableRefSimple ON whereClause  */
#line 922 "/workspace/src/parser/yacc.y"
    {
        auto join_expr = std::make_shared<JoinExpr>("", (yyvsp[-2].sv_table_alias).first, (yyvsp[0].sv_conds), RIGHT_JOIN);
        join_expr->right_alias = (yyvsp[-2].sv_table_alias).second;
        (yyval.sv_join_expr) = join_expr;
    }
#line 3165 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 148: /* joinClause: RIGHT JOIN tableRefSimple  */
#line 928 "/workspace/src/parser/yacc.y"
    {
        auto join_expr = std::make_shared<JoinExpr>("", (yyvsp[0].sv_table_alias).first, std::vector<std::shared_ptr<TreeNode>>{}, RIGHT_JOIN);
        join_expr->right_alias = (yyvsp[0].sv_table_alias).second;
        (yyval.sv_join_expr) = join_expr;
    }
#line 3175 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 149: /* joinClause: RIGHT OUTER JOIN tableRefSimple ON whereClause  */
#line 934 "/workspace/src/parser/yacc.y"
    {
        auto join_expr = std::make_shared<JoinExpr>("", (yyvsp[-2].sv_table_alias).first, (yyvsp[0].sv_conds), RIGHT_JOIN);
        join_expr->right_alias = (yyvsp[-2].sv_table_alias).second;
        (yyval.sv_join_expr) = join_expr;
    }
#line 3185 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 150: /* joinClause: RIGHT OUTER JOIN tableRefSimple  */
#line 940 "/workspace/src/parser/yacc.y"
    {
        auto join_expr = std::make_shared<JoinExpr>("", (yyvsp[0].sv_table_alias).first, std::vector<std::shared_ptr<TreeNode>>{}, RIGHT_JOIN);
        join_expr->right_alias = (yyvsp[0].sv_table_alias).second;
        (yyval.sv_join_expr) = join_expr;
    }
#line 3195 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 151: /* joinClause: FULL JOIN tableRefSimple ON whereClause  */
#line 946 "/workspace/src/parser/yacc.y"
    {
        auto join_expr = std::make_shared<JoinExpr>("", (yyvsp[-2].sv_table_alias).first, (yyvsp[0].sv_conds), FULL_JOIN);
        join_expr->right_alias = (yyvsp[-2].sv_table_alias).second;
        (yyval.sv_join_expr) = join_expr;
    }
#line 3205 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 152: /* joinClause: FULL JOIN tableRefSimple  */
#line 952 "/workspace/src/parser/yacc.y"
    {
        auto join_expr = std::make_shared<JoinExpr>("", (yyvsp[0].sv_table_alias).first, std::vector<std::shared_ptr<TreeNode>>{}, FULL_JOIN);
        join_expr->right_alias = (yyvsp[0].sv_table_alias).second;
        (yyval.sv_join_expr) = join_expr;
    }
#line 3215 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 153: /* joinClause: FULL OUTER JOIN tableRefSimple ON whereClause  */
#line 958 "/workspace/src/parser/yacc.y"
    {
        auto join_expr = std::make_shared<JoinExpr>("", (yyvsp[-2].sv_table_alias).first, (yyvsp[0].sv_conds), FULL_JOIN);
        join_expr->right_alias = (yyvsp[-2].sv_table_alias).second;
        (yyval.sv_join_expr) = join_expr;
    }
#line 3225 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 154: /* joinClause: FULL OUTER JOIN tableRefSimple  */
#line 964 "/workspace/src/parser/yacc.y"
    {
        auto join_expr = std::make_shared<JoinExpr>("", (yyvsp[0].sv_table_alias).first, std::vector<std::shared_ptr<TreeNode>>{}, FULL_JOIN);
        join_expr->right_alias = (yyvsp[0].sv_table_alias).second;
        (yyval.sv_join_expr) = join_expr;
    }
#line 3235 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 155: /* joinClause: SEMI JOIN tableRefSimple ON whereClause  */
#line 970 "/workspace/src/parser/yacc.y"
    {
        auto join_expr = std::make_shared<JoinExpr>("", (yyvsp[-2].sv_table_alias).first, (yyvsp[0].sv_conds), SEMI_JOIN);
        join_expr->right_alias = (yyvsp[-2].sv_table_alias).second;
        (yyval.sv_join_expr) = join_expr;
    }
#line 3245 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 156: /* joinClause: SEMI JOIN tableRefSimple  */
#line 976 "/workspace/src/parser/yacc.y"
    {
        auto join_expr = std::make_shared<JoinExpr>("", (yyvsp[0].sv_table_alias).first, std::vector<std::shared_ptr<TreeNode>>{}, SEMI_JOIN);
        join_expr->right_alias = (yyvsp[0].sv_table_alias).second;
        (yyval.sv_join_expr) = join_expr;
    }
#line 3255 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 157: /* joinClause: ANTI JOIN tableRefSimple ON whereClause  */
#line 982 "/workspace/src/parser/yacc.y"
    {
        auto join_expr = std::make_shared<JoinExpr>("", (yyvsp[-2].sv_table_alias).first, (yyvsp[0].sv_conds), ANTI_JOIN);
        join_expr->right_alias = (yyvsp[-2].sv_table_alias).second;
        (yyval.sv_join_expr) = join_expr;
    }
#line 3265 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 158: /* joinClause: ANTI JOIN tableRefSimple  */
#line 988 "/workspace/src/parser/yacc.y"
    {
        auto join_expr = std::make_shared<JoinExpr>("", (yyvsp[0].sv_table_alias).first, std::vector<std::shared_ptr<TreeNode>>{}, ANTI_JOIN);
        join_expr->right_alias = (yyvsp[0].sv_table_alias).second;
        (yyval.sv_join_expr) = join_expr;
    }
#line 3275 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 159: /* opt_limit_clause: LIMIT VALUE_INT  */
#line 1005 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_int_pair) = std::make_pair((yyvsp[0].sv_int), 0);
    }
#line 3283 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 160: /* opt_limit_clause: LIMIT VALUE_INT OFFSET VALUE_INT  */
#line 1009 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_int_pair) = std::make_pair((yyvsp[-2].sv_int), (yyvsp[0].sv_int));
    }
#line 3291 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 161: /* opt_limit_clause: %empty  */
#line 1013 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_int_pair) = std::make_pair(-1, 0);
    }
#line 3299 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 162: /* selectStmt: SELECT opt_distinct select_list FROM tableRefSimple joinClauses optWhereClause group_by_clause having_clauses  */
#line 1020 "/workspace/src/parser/yacc.y"
    {
        std::vector<std::string> tables;
        tables.push_back((yyvsp[-4].sv_table_alias).first);
        
        for (const auto& join_expr : (yyvsp[-3].sv_join_exprs)) {
            tables.push_back(join_expr->right);
        }
        
        auto select_stmt = std::make_shared<SelectStmt>((yyvsp[-6].sv_bounds), tables, (yyvsp[-2].sv_conds), (yyvsp[-1].sv_cols), (yyvsp[0].sv_havings), std::vector<std::shared_ptr<OrderBy>>{});
        select_stmt->distinct = (yyvsp[-7].sv_bool);
        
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
#line 3329 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 163: /* opt_distinct: %empty  */
#line 1048 "/workspace/src/parser/yacc.y"
                      { (yyval.sv_bool) = false; }
#line 3335 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 164: /* opt_distinct: DISTINCT  */
#line 1049 "/workspace/src/parser/yacc.y"
                 { (yyval.sv_bool) = true; }
#line 3341 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 165: /* union_list: selectStmt UNION selectStmt  */
#line 1054 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_union_list_info) = ast::SemValue::UnionListInfo();
        (yyval.sv_union_list_info).stmts.push_back(std::dynamic_pointer_cast<SelectStmt>((yyvsp[-2].sv_node)));
        (yyval.sv_union_list_info).stmts.push_back(std::dynamic_pointer_cast<SelectStmt>((yyvsp[0].sv_node)));
        (yyval.sv_union_list_info).all = false;
    }
#line 3352 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 166: /* union_list: selectStmt UNION ALL selectStmt  */
#line 1061 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_union_list_info) = ast::SemValue::UnionListInfo();
        (yyval.sv_union_list_info).stmts.push_back(std::dynamic_pointer_cast<SelectStmt>((yyvsp[-3].sv_node)));
        (yyval.sv_union_list_info).stmts.push_back(std::dynamic_pointer_cast<SelectStmt>((yyvsp[0].sv_node)));
        (yyval.sv_union_list_info).all = true;
    }
#line 3363 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 167: /* union_list: union_list UNION selectStmt  */
#line 1068 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_union_list_info).stmts.push_back(std::dynamic_pointer_cast<SelectStmt>((yyvsp[0].sv_node)));
    }
#line 3371 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 168: /* union_list: union_list UNION ALL selectStmt  */
#line 1072 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_union_list_info).stmts.push_back(std::dynamic_pointer_cast<SelectStmt>((yyvsp[0].sv_node)));
        (yyval.sv_union_list_info).all = true;
    }
#line 3380 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 169: /* order_clause: col opt_asc_desc  */
#line 1080 "/workspace/src/parser/yacc.y"
    { 
        (yyval.sv_orderby) = std::make_shared<OrderBy>((yyvsp[-1].sv_col), (yyvsp[0].sv_orderby_dir));
    }
#line 3388 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 170: /* order_clause_list: order_clause  */
#line 1087 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_orderbys) = std::vector<std::shared_ptr<OrderBy>>{(yyvsp[0].sv_orderby)};
    }
#line 3396 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 171: /* order_clause_list: order_clause_list ',' order_clause  */
#line 1091 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_orderbys).push_back((yyvsp[0].sv_orderby));
    }
#line 3404 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 172: /* opt_order_clause_list: ORDER BY order_clause_list  */
#line 1098 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_orderbys) = (yyvsp[0].sv_orderbys);
    }
#line 3412 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 173: /* opt_order_clause_list: %empty  */
#line 1102 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_orderbys) = std::vector<std::shared_ptr<OrderBy>>{};
    }
#line 3420 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 174: /* opt_asc_desc: ASC  */
#line 1108 "/workspace/src/parser/yacc.y"
                 { (yyval.sv_orderby_dir) = OrderBy_ASC;     }
#line 3426 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 175: /* opt_asc_desc: DESC  */
#line 1109 "/workspace/src/parser/yacc.y"
                 { (yyval.sv_orderby_dir) = OrderBy_DESC;    }
#line 3432 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 176: /* opt_asc_desc: %empty  */
#line 1110 "/workspace/src/parser/yacc.y"
            { (yyval.sv_orderby_dir) = OrderBy_DEFAULT; }
#line 3438 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 177: /* set_knob_type: ENABLE_NESTLOOP  */
#line 1114 "/workspace/src/parser/yacc.y"
                    { (yyval.sv_setKnobType) = EnableNestLoop; }
#line 3444 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 178: /* set_knob_type: ENABLE_SORTMERGE  */
#line 1115 "/workspace/src/parser/yacc.y"
                         { (yyval.sv_setKnobType) = EnableSortMerge; }
#line 3450 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 179: /* set_knob_type: ENABLE_HASHJOIN  */
#line 1116 "/workspace/src/parser/yacc.y"
                        { (yyval.sv_setKnobType) = EnableHashJoin; }
#line 3456 "/workspace/src/parser/yacc.tab.cpp"
    break;


#line 3460 "/workspace/src/parser/yacc.tab.cpp"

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

#line 1122 "/workspace/src/parser/yacc.y"

