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
  YYSYMBOL_PARAM = 68,                     /* PARAM  */
  YYSYMBOL_IDENTIFIER = 69,                /* IDENTIFIER  */
  YYSYMBOL_VALUE_STRING = 70,              /* VALUE_STRING  */
  YYSYMBOL_FILE_PATH = 71,                 /* FILE_PATH  */
  YYSYMBOL_VALUE_INT = 72,                 /* VALUE_INT  */
  YYSYMBOL_VALUE_FLOAT = 73,               /* VALUE_FLOAT  */
  YYSYMBOL_VALUE_BOOL = 74,                /* VALUE_BOOL  */
  YYSYMBOL_75_ = 75,                       /* ';'  */
  YYSYMBOL_76_ = 76,                       /* '='  */
  YYSYMBOL_77_ = 77,                       /* '('  */
  YYSYMBOL_78_ = 78,                       /* ')'  */
  YYSYMBOL_79_ = 79,                       /* ','  */
  YYSYMBOL_80_ = 80,                       /* '-'  */
  YYSYMBOL_81_ = 81,                       /* '.'  */
  YYSYMBOL_82_ = 82,                       /* '<'  */
  YYSYMBOL_83_ = 83,                       /* '>'  */
  YYSYMBOL_84_ = 84,                       /* '+'  */
  YYSYMBOL_85_ = 85,                       /* '*'  */
  YYSYMBOL_YYACCEPT = 86,                  /* $accept  */
  YYSYMBOL_start = 87,                     /* start  */
  YYSYMBOL_stmt = 88,                      /* stmt  */
  YYSYMBOL_loadStmt = 89,                  /* loadStmt  */
  YYSYMBOL_txnStmt = 90,                   /* txnStmt  */
  YYSYMBOL_dbStmt = 91,                    /* dbStmt  */
  YYSYMBOL_setStmt = 92,                   /* setStmt  */
  YYSYMBOL_ddl = 93,                       /* ddl  */
  YYSYMBOL_dml = 94,                       /* dml  */
  YYSYMBOL_fieldList = 95,                 /* fieldList  */
  YYSYMBOL_colNameList = 96,               /* colNameList  */
  YYSYMBOL_field = 97,                     /* field  */
  YYSYMBOL_type = 98,                      /* type  */
  YYSYMBOL_valueList = 99,                 /* valueList  */
  YYSYMBOL_value = 100,                    /* value  */
  YYSYMBOL_condition = 101,                /* condition  */
  YYSYMBOL_optWhereClause = 102,           /* optWhereClause  */
  YYSYMBOL_whereClause = 103,              /* whereClause  */
  YYSYMBOL_col = 104,                      /* col  */
  YYSYMBOL_colList = 105,                  /* colList  */
  YYSYMBOL_op = 106,                       /* op  */
  YYSYMBOL_expr = 107,                     /* expr  */
  YYSYMBOL_setClauses = 108,               /* setClauses  */
  YYSYMBOL_setClause = 109,                /* setClause  */
  YYSYMBOL_arithTerms = 110,               /* arithTerms  */
  YYSYMBOL_arithTerm = 111,                /* arithTerm  */
  YYSYMBOL_asClause = 112,                 /* asClause  */
  YYSYMBOL_select_item = 113,              /* select_item  */
  YYSYMBOL_select_list = 114,              /* select_list  */
  YYSYMBOL_group_by_clause = 115,          /* group_by_clause  */
  YYSYMBOL_having_clause = 116,            /* having_clause  */
  YYSYMBOL_having_clauses = 117,           /* having_clauses  */
  YYSYMBOL_tableRefsSimple = 118,          /* tableRefsSimple  */
  YYSYMBOL_tableRefSimple = 119,           /* tableRefSimple  */
  YYSYMBOL_joinClauses = 120,              /* joinClauses  */
  YYSYMBOL_joinClause = 121,               /* joinClause  */
  YYSYMBOL_opt_limit_clause = 122,         /* opt_limit_clause  */
  YYSYMBOL_selectStmt = 123,               /* selectStmt  */
  YYSYMBOL_union_list = 124,               /* union_list  */
  YYSYMBOL_order_clause = 125,             /* order_clause  */
  YYSYMBOL_order_clause_list = 126,        /* order_clause_list  */
  YYSYMBOL_opt_order_clause_list = 127,    /* opt_order_clause_list  */
  YYSYMBOL_opt_asc_desc = 128,             /* opt_asc_desc  */
  YYSYMBOL_set_knob_type = 129,            /* set_knob_type  */
  YYSYMBOL_tbName = 130,                   /* tbName  */
  YYSYMBOL_colName = 131                   /* colName  */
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
#define YYLAST   307

/* YYNTOKENS -- Number of terminals.  */
#define YYNTOKENS  86
/* YYNNTS -- Number of nonterminals.  */
#define YYNNTS  46
/* YYNRULES -- Number of rules.  */
#define YYNRULES  147
/* YYNSTATES -- Number of states.  */
#define YYNSTATES  310

/* YYMAXUTOK -- Last valid token kind.  */
#define YYMAXUTOK   329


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
      77,    78,    85,    84,    79,    80,    81,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,    75,
      82,    76,    83,     2,     2,     2,     2,     2,     2,     2,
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
      65,    66,    67,    68,    69,    70,    71,    72,    73,    74
};

#if YYDEBUG
/* YYRLINE[YYN] -- Source line where rule number YYN was defined.  */
static const yytype_int16 yyrline[] =
{
       0,    78,    78,    83,    88,    93,    98,   106,   107,   108,
     109,   110,   111,   115,   122,   126,   130,   134,   141,   145,
     152,   156,   160,   164,   168,   172,   176,   180,   187,   191,
     195,   199,   203,   207,   214,   218,   222,   226,   256,   275,
     300,   318,   343,   361,   365,   372,   376,   383,   387,   394,
     401,   405,   409,   413,   422,   426,   433,   437,   441,   445,
     449,   453,   457,   466,   473,   474,   481,   485,   492,   496,
     503,   507,   514,   518,   522,   526,   530,   534,   541,   545,
     552,   556,   563,   567,   572,   580,   584,   591,   595,   599,
     606,   610,   614,   618,   622,   626,   630,   634,   638,   642,
     646,   650,   654,   659,   673,   677,   681,   685,   689,   693,
     697,   701,   705,   712,   716,   720,   727,   732,   738,   745,
     749,   754,   783,   787,   794,   798,   802,   810,   813,   820,
     826,   844,   849,   855,   883,   889,   896,   903,   907,   914,
     919,   925,   926,   927,   931,   932,   935,   937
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
  "PARAM", "IDENTIFIER", "VALUE_STRING", "FILE_PATH", "VALUE_INT",
  "VALUE_FLOAT", "VALUE_BOOL", "';'", "'='", "'('", "')'", "','", "'-'",
  "'.'", "'<'", "'>'", "'+'", "'*'", "$accept", "start", "stmt",
  "loadStmt", "txnStmt", "dbStmt", "setStmt", "ddl", "dml", "fieldList",
  "colNameList", "field", "type", "valueList", "value", "condition",
  "optWhereClause", "whereClause", "col", "colList", "op", "expr",
  "setClauses", "setClause", "arithTerms", "arithTerm", "asClause",
  "select_item", "select_list", "group_by_clause", "having_clause",
  "having_clauses", "tableRefsSimple", "tableRefSimple", "joinClauses",
  "joinClause", "opt_limit_clause", "selectStmt", "union_list",
  "order_clause", "order_clause_list", "opt_order_clause_list",
  "opt_asc_desc", "set_knob_type", "tbName", "colName", YY_NULLPTR
};

static const char *
yysymbol_name (yysymbol_kind_t yysymbol)
{
  return yytname[yysymbol];
}
#endif

#define YYPACT_NINF (-182)

#define yypact_value_is_default(Yyn) \
  ((Yyn) == YYPACT_NINF)

#define YYTABLE_NINF (-147)

#define yytable_value_is_error(Yyn) \
  0

/* YYPACT[STATE-NUM] -- Index in YYTABLE of the portion describing
   STATE-NUM.  */
static const yytype_int16 yypact[] =
{
     137,    49,    40,    80,   -31,    30,    79,   -31,    26,   171,
    -182,  -182,  -182,  -182,  -182,  -182,    89,    12,  -182,   118,
      50,  -182,  -182,  -182,    76,  -182,  -182,  -182,    88,   -31,
     -31,  -182,   -31,   -31,  -182,  -182,   -31,   -31,   122,  -182,
    -182,   102,    24,    98,    81,    99,   105,   107,   111,   109,
    -182,   148,  -182,    -6,   116,  -182,   171,   179,   193,  -182,
    -182,   -31,   130,   133,  -182,   141,   220,   219,   178,   198,
    -182,  -182,   185,    -3,   192,   192,   192,   192,   186,  -182,
      47,    70,   178,    -1,   171,   -31,  -182,   178,   178,   178,
     187,   192,  -182,  -182,   -11,  -182,   189,    93,  -182,    66,
     184,   188,   190,   191,   194,   195,  -182,  -182,  -182,  -182,
    -182,  -182,  -182,  -182,  -182,  -182,  -182,  -182,  -182,   243,
      19,   240,    -2,  -182,  -182,   -31,     5,  -182,   -23,  -182,
     201,    82,  -182,    94,   180,  -182,   244,   113,   178,  -182,
     169,   222,  -182,   147,   214,   192,   197,   148,   148,   148,
     148,   148,   148,   171,   228,    -7,   -31,   231,   106,   209,
    -182,    19,   240,   -31,  -182,   178,  -182,   202,  -182,  -182,
    -182,  -182,   178,  -182,  -182,  -182,  -182,  -182,  -182,   144,
     166,  -182,   192,  -182,  -182,  -182,  -182,  -182,  -182,   169,
    -182,  -182,   101,  -182,  -182,  -182,  -182,   203,   148,  -182,
    -182,  -182,  -182,  -182,  -182,    14,   243,   243,     0,  -182,
     264,   235,   -31,   231,  -182,  -182,   231,   106,    19,   240,
    -182,   211,  -182,  -182,  -182,  -182,   180,  -182,  -182,  -182,
    -182,   180,   180,   180,   101,  -182,   206,  -182,   -31,  -182,
    -182,   216,   271,   192,    70,   100,   259,   235,   235,   231,
     231,   106,   210,  -182,  -182,  -182,  -182,  -182,   148,  -182,
     271,   273,  -182,  -182,   212,   113,  -182,    70,   241,   192,
     100,   100,   235,   235,   231,  -182,  -182,   106,  -182,   192,
     192,   169,  -182,   221,  -182,   244,   241,  -182,   100,   100,
     235,   231,    46,  -182,   213,  -182,  -182,  -182,  -182,  -182,
    -182,   100,   235,  -182,  -182,  -182,   192,  -182,   268,  -182
};

/* YYDEFACT[STATE-NUM] -- Default reduction number in state STATE-NUM.
   Performed when YYTABLE does not specify something else to do.  Zero
   means the default is an error.  */
static const yytype_uint8 yydefact[] =
{
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       5,     4,    14,    15,    16,    17,     0,     0,     6,     0,
       0,    12,    10,     7,     3,     8,     9,    18,     0,     0,
       0,    33,     0,     0,   146,    30,     0,     0,     0,   144,
     145,     0,     0,     0,     0,     0,     0,     0,     0,   147,
     113,   103,   114,     0,     0,    69,     0,     0,     0,     1,
       2,     0,     0,     0,    29,     0,     0,    64,     0,     0,
      26,    27,     0,     0,     0,     0,     0,     0,     0,   104,
       0,     0,     0,     0,     0,     0,    19,     0,     0,     0,
       0,     0,    35,   147,    64,    80,     0,     0,    20,     0,
       0,     0,     0,     0,     0,     0,    97,    96,   100,   101,
      91,    93,    94,    92,    95,    98,    99,   102,    90,     0,
      64,   122,   124,   115,    68,     0,     0,    13,     0,    45,
       0,     0,    47,     0,     0,    66,    65,     0,     0,    36,
       0,     0,    22,     0,     0,     0,     0,   103,   103,   103,
     103,   103,   103,     0,     0,     0,     0,   117,    64,     0,
     125,    64,   122,     0,    28,     0,    50,     0,    52,    53,
      49,    31,     0,    32,    62,    60,    56,    58,    61,     0,
       0,    54,     0,    76,    75,    77,    72,    73,    74,     0,
      81,    82,    83,    21,    23,    24,    25,     0,   103,   105,
     106,   109,   110,   111,   112,     0,     0,     0,     0,   123,
       0,   121,     0,   117,   128,   126,   117,    64,    64,   122,
      46,     0,    48,    57,    59,    34,     0,    67,    78,    79,
      63,     0,     0,     0,    84,    85,     0,   107,     0,   134,
     135,     0,   140,     0,     0,   140,   130,   121,   121,   117,
     117,    64,     0,    55,    88,    87,    89,    86,   103,   127,
     140,     0,    44,    70,   116,     0,   119,     0,   132,     0,
     140,   140,   121,   121,   117,    51,   108,    64,    43,     0,
       0,     0,   120,     0,    38,   129,   132,    40,   140,   140,
     121,   117,   143,   137,   139,    71,   118,   131,    37,    39,
      42,   140,   121,   142,   141,   136,     0,    41,   133,   138
};

/* YYPGOTO[NTERM-NUM].  */
static const yytype_int16 yypgoto[] =
{
    -182,  -182,  -182,  -182,  -182,  -182,  -182,  -182,  -182,  -182,
     207,   132,  -182,  -182,  -129,   117,   -86,    29,   -60,  -182,
      35,    20,  -182,   157,  -182,    68,  -128,   -80,   -47,  -155,
      36,  -110,  -115,  -121,  -160,  -182,    18,    51,  -182,     1,
    -182,  -181,  -182,  -182,    -4,   -38
};

/* YYDEFGOTO[NTERM-NUM].  */
static const yytype_int16 yydefgoto[] =
{
       0,    19,    20,    21,    22,    23,    24,    25,    26,   128,
     131,   129,   170,   180,   228,   135,    92,   136,    51,   264,
     189,   230,    94,    95,   234,   235,    79,    52,    53,   211,
     266,   245,   120,   121,   158,   214,   284,   154,   155,   293,
     294,   262,   305,    43,    54,    55
};

/* YYTABLE[YYPACT[STATE-NUM]] -- What to do in state STATE-NUM.  If
   positive, shift that token.  If negative, reduce the rule whose
   number is the opposite.  If YYTABLE_NINF, syntax error.  */
static const yytype_int16 yytable[] =
{
      35,   123,   217,    38,   162,   181,    91,    80,   139,    83,
     161,   191,   125,   101,   102,   103,   104,   105,   163,   199,
     200,   201,   202,   203,   204,    62,    63,   238,    64,    65,
      96,   137,    66,    67,   157,   209,    91,   126,    34,   146,
      36,   207,   219,   159,   124,   241,    29,    99,   218,   130,
     132,   132,    70,    27,   303,   164,   165,    86,   247,   251,
     304,   248,    39,    40,   268,    30,    49,   160,   138,   242,
     237,   208,   213,    81,    28,   216,   122,    41,    81,   278,
     192,   127,   100,    58,    81,   197,    32,    71,    42,   286,
     287,   246,    37,    81,   272,   273,    31,   253,   156,   277,
      96,    61,   254,   255,   256,    33,   205,   299,   300,    56,
      44,    45,    46,    47,    48,   261,    34,   259,    59,   290,
     307,   122,   137,    91,   119,    60,   267,   130,    57,   229,
     276,   249,   250,   212,   222,    49,   302,   270,   271,    49,
       1,    68,     2,   145,     3,     4,     5,   141,   142,     6,
     143,   -11,   122,   144,    69,     7,     8,     9,    73,   122,
     171,   172,   288,   289,   265,   274,    10,    11,    12,    13,
      14,    15,   173,   172,    72,    16,    74,   183,   184,   185,
     301,   231,    75,   263,    76,   232,   233,   265,    77,   186,
    -146,   291,   308,    78,   106,   187,   188,    82,    17,    84,
     107,   108,   109,    85,    18,   194,   195,    87,   122,   137,
      88,    44,    45,    46,    47,    48,   223,   224,    89,   292,
     295,   229,   166,   167,   168,   169,   110,   111,   112,   113,
     114,    90,   115,   116,   122,   117,    91,   174,    49,   175,
      49,   176,   177,   178,   225,   226,   292,    93,   174,   179,
     175,    97,   176,   177,   178,   118,    50,   239,   240,    98,
     179,    49,   147,   153,   134,   140,   148,  -127,   149,   150,
     182,   196,   151,   152,   193,   198,   206,   210,   215,   221,
     243,   236,   244,   252,   258,   260,   261,   269,   275,   279,
     283,   280,   306,   297,   267,   190,   133,   220,   285,   227,
     281,   296,   257,   282,   298,     0,     0,   309
};

static const yytype_int16 yycheck[] =
{
       4,    81,   162,     7,   125,   134,    17,    13,    94,    56,
     125,   140,    13,    73,    74,    75,    76,    77,    13,   147,
     148,   149,   150,   151,   152,    29,    30,    13,    32,    33,
      68,    91,    36,    37,   120,   156,    17,    84,    69,    99,
      10,    48,   163,    45,    82,    45,     6,    50,   163,    87,
      88,    89,    28,     4,     8,    78,    79,    61,   213,   219,
      14,   216,    36,    37,   245,    25,    69,    69,    79,    69,
     198,    78,   158,    79,    25,   161,    80,    51,    79,   260,
     140,    85,    85,    71,    79,   145,     6,    63,    62,   270,
     271,   212,    13,    79,   249,   250,    56,   226,    79,   259,
     138,    13,   231,   232,   233,    25,   153,   288,   289,    20,
      40,    41,    42,    43,    44,    15,    69,   238,     0,   274,
     301,   125,   182,    17,    77,    75,    26,   165,    39,   189,
     258,   217,   218,    27,   172,    69,   291,   247,   248,    69,
       3,    19,     5,    77,     7,     8,     9,    54,    55,    12,
      57,    75,   156,    60,    52,    18,    19,    20,    77,   163,
      78,    79,   272,   273,   244,   251,    29,    30,    31,    32,
      33,    34,    78,    79,    76,    38,    77,    64,    65,    66,
     290,    80,    77,   243,    77,    84,    85,   267,    77,    76,
      81,   277,   302,    45,     8,    82,    83,    81,    61,    20,
      14,    15,    16,    10,    67,    58,    59,    77,   212,   269,
      77,    40,    41,    42,    43,    44,    72,    73,    77,   279,
     280,   281,    21,    22,    23,    24,    40,    41,    42,    43,
      44,    11,    46,    47,   238,    49,    17,    68,    69,    70,
      69,    72,    73,    74,    78,    79,   306,    69,    68,    80,
      70,    53,    72,    73,    74,    69,    85,   206,   207,    74,
      80,    69,    78,    20,    77,    76,    78,    27,    78,    78,
      26,    57,    78,    78,    52,    78,    48,    46,    69,    77,
      16,    78,    47,    72,    78,    69,    15,    28,    78,    16,
      49,    79,    79,    72,    26,   138,    89,   165,   269,   182,
     265,   281,   234,   267,   286,    -1,    -1,   306
};

/* YYSTOS[STATE-NUM] -- The symbol kind of the accessing symbol of
   state STATE-NUM.  */
static const yytype_uint8 yystos[] =
{
       0,     3,     5,     7,     8,     9,    12,    18,    19,    20,
      29,    30,    31,    32,    33,    34,    38,    61,    67,    87,
      88,    89,    90,    91,    92,    93,    94,     4,    25,     6,
      25,    56,     6,    25,    69,   130,    10,    13,   130,    36,
      37,    51,    62,   129,    40,    41,    42,    43,    44,    69,
      85,   104,   113,   114,   130,   131,    20,    39,    71,     0,
      75,    13,   130,   130,   130,   130,   130,   130,    19,    52,
      28,    63,    76,    77,    77,    77,    77,    77,    45,   112,
      13,    79,    81,   114,    20,    10,   130,    77,    77,    77,
      11,    17,   102,    69,   108,   109,   131,    53,    74,    50,
      85,   104,   104,   104,   104,   104,     8,    14,    15,    16,
      40,    41,    42,    43,    44,    46,    47,    49,    69,    77,
     118,   119,   130,   113,   131,    13,   114,   130,    95,    97,
     131,    96,   131,    96,    77,   101,   103,   104,    79,   102,
      76,    54,    55,    57,    60,    77,   104,    78,    78,    78,
      78,    78,    78,    20,   123,   124,    79,   102,   120,    45,
      69,   118,   119,    13,    78,    79,    21,    22,    23,    24,
      98,    78,    79,    78,    68,    70,    72,    73,    74,    80,
      99,   100,    26,    64,    65,    66,    76,    82,    83,   106,
     109,   100,   104,    52,    58,    59,    57,   104,    78,   112,
     112,   112,   112,   112,   112,   114,    48,    48,    78,   119,
      46,   115,    27,   102,   121,    69,   102,   120,   118,   119,
      97,    77,   131,    72,    73,    78,    79,   101,   100,   104,
     107,    80,    84,    85,   110,   111,    78,   112,    13,   123,
     123,    45,    69,    16,    47,   117,   119,   115,   115,   102,
     102,   120,    72,   100,   100,   100,   100,   111,    78,   119,
      69,    15,   127,   104,   105,   113,   116,    26,   127,    28,
     117,   117,   115,   115,   102,    78,   112,   120,   127,    16,
      79,   106,   116,    49,   122,   103,   127,   127,   117,   117,
     115,   102,   104,   125,   126,   104,   107,    72,   122,   127,
     127,   117,   115,     8,    14,   128,    79,   127,   117,   125
};

/* YYR1[RULE-NUM] -- Symbol kind of the left-hand side of rule RULE-NUM.  */
static const yytype_uint8 yyr1[] =
{
       0,    86,    87,    87,    87,    87,    87,    88,    88,    88,
      88,    88,    88,    89,    90,    90,    90,    90,    91,    91,
      92,    92,    92,    92,    92,    92,    92,    92,    93,    93,
      93,    93,    93,    93,    94,    94,    94,    94,    94,    94,
      94,    94,    94,    94,    94,    95,    95,    96,    96,    97,
      98,    98,    98,    98,    99,    99,   100,   100,   100,   100,
     100,   100,   100,   101,   102,   102,   103,   103,   104,   104,
     105,   105,   106,   106,   106,   106,   106,   106,   107,   107,
     108,   108,   109,   109,   109,   110,   110,   111,   111,   111,
     112,   112,   112,   112,   112,   112,   112,   112,   112,   112,
     112,   112,   112,   112,   113,   113,   113,   113,   113,   113,
     113,   113,   113,   114,   114,   114,   115,   115,   116,   117,
     117,   117,   118,   118,   119,   119,   119,   120,   120,   121,
     121,   122,   122,   123,   124,   124,   125,   126,   126,   127,
     127,   128,   128,   128,   129,   129,   130,   131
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
       1,     1,     1,     3,     0,     2,     1,     3,     3,     1,
       1,     3,     1,     1,     1,     1,     1,     1,     1,     1,
       1,     3,     3,     3,     4,     1,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     0,     2,     5,     5,     6,     8,     5,
       5,     5,     5,     1,     1,     3,     3,     0,     3,     2,
       3,     0,     1,     3,     1,     2,     3,     0,     2,     4,
       2,     2,     0,     8,     3,     3,     2,     1,     3,     3,
       0,     1,     1,     0,     1,     1,     1,     1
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
#line 79 "/workspace/src/parser/yacc.y"
    {
        parse_tree = (yyvsp[-1].sv_node);
        YYACCEPT;
    }
#line 1815 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 3: /* start: setStmt  */
#line 84 "/workspace/src/parser/yacc.y"
    {
        parse_tree = (yyvsp[0].sv_node);
        YYACCEPT;
    }
#line 1824 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 4: /* start: HELP  */
#line 89 "/workspace/src/parser/yacc.y"
    {
        parse_tree = std::make_shared<Help>();
        YYACCEPT;
    }
#line 1833 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 5: /* start: EXIT  */
#line 94 "/workspace/src/parser/yacc.y"
    {
        parse_tree = nullptr;
        YYACCEPT;
    }
#line 1842 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 6: /* start: T_EOF  */
#line 99 "/workspace/src/parser/yacc.y"
    {
        parse_tree = nullptr;
        YYACCEPT;
    }
#line 1851 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 13: /* loadStmt: LOAD FILE_PATH INTO tbName  */
#line 116 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<LoadStmt>((yyvsp[-2].sv_str), (yyvsp[0].sv_str));
    }
#line 1859 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 14: /* txnStmt: TXN_BEGIN  */
#line 123 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<TxnBegin>();
    }
#line 1867 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 15: /* txnStmt: TXN_COMMIT  */
#line 127 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<TxnCommit>();
    }
#line 1875 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 16: /* txnStmt: TXN_ABORT  */
#line 131 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<TxnAbort>();
    }
#line 1883 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 17: /* txnStmt: TXN_ROLLBACK  */
#line 135 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<TxnRollback>();
    }
#line 1891 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 18: /* dbStmt: SHOW TABLES  */
#line 142 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<ShowTables>();
    }
#line 1899 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 19: /* dbStmt: SHOW INDEX FROM tbName  */
#line 146 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<ShowIndex>((yyvsp[0].sv_str));
    }
#line 1907 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 20: /* setStmt: SET set_knob_type '=' VALUE_BOOL  */
#line 153 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<SetStmt>((yyvsp[-2].sv_setKnobType), (yyvsp[0].sv_bool));
    }
#line 1915 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 21: /* setStmt: SET TRANSACTION ISOLATION LEVEL SNAPSHOT ISOLATION  */
#line 157 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<SetIsolationLevelStmt>(SV_ISOLATION_SNAPSHOT);
    }
#line 1923 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 22: /* setStmt: SET TRANSACTION ISOLATION LEVEL SERIALIZABLE  */
#line 161 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<SetIsolationLevelStmt>(SV_ISOLATION_SERIALIZABLE);
    }
#line 1931 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 23: /* setStmt: SET TRANSACTION ISOLATION LEVEL READ UNCOMMITTED  */
#line 165 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<SetIsolationLevelStmt>(SV_ISOLATION_READ_UNCOMMITTED);
    }
#line 1939 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 24: /* setStmt: SET TRANSACTION ISOLATION LEVEL READ COMMITTED  */
#line 169 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<SetIsolationLevelStmt>(SV_ISOLATION_READ_COMMITTED);
    }
#line 1947 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 25: /* setStmt: SET TRANSACTION ISOLATION LEVEL REPEATABLE READ  */
#line 173 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<SetIsolationLevelStmt>(SV_ISOLATION_REPEATABLE_READ);
    }
#line 1955 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 26: /* setStmt: SET OUTPUT_FILE ON  */
#line 177 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<SetOutputFileStmt>(true);
    }
#line 1963 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 27: /* setStmt: SET OUTPUT_FILE OFF  */
#line 181 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<SetOutputFileStmt>(false);
    }
#line 1971 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 28: /* ddl: CREATE TABLE tbName '(' fieldList ')'  */
#line 188 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<CreateTable>((yyvsp[-3].sv_str), (yyvsp[-1].sv_fields));
    }
#line 1979 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 29: /* ddl: DROP TABLE tbName  */
#line 192 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<DropTable>((yyvsp[0].sv_str));
    }
#line 1987 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 30: /* ddl: DESC tbName  */
#line 196 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<DescTable>((yyvsp[0].sv_str));
    }
#line 1995 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 31: /* ddl: CREATE INDEX tbName '(' colNameList ')'  */
#line 200 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<CreateIndex>((yyvsp[-3].sv_str), (yyvsp[-1].sv_strs));
    }
#line 2003 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 32: /* ddl: DROP INDEX tbName '(' colNameList ')'  */
#line 204 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<DropIndex>((yyvsp[-3].sv_str), (yyvsp[-1].sv_strs));
    }
#line 2011 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 33: /* ddl: CREATE STATIC_CHECKPOINT  */
#line 208 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<CreateStaticCheckpoint>();
    }
#line 2019 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 34: /* dml: INSERT INTO tbName VALUES '(' valueList ')'  */
#line 215 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<InsertStmt>((yyvsp[-4].sv_str), (yyvsp[-1].sv_vals));
    }
#line 2027 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 35: /* dml: DELETE FROM tbName optWhereClause  */
#line 219 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<DeleteStmt>((yyvsp[-1].sv_str), (yyvsp[0].sv_conds));
    }
#line 2035 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 36: /* dml: UPDATE tbName SET setClauses optWhereClause  */
#line 223 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<UpdateStmt>((yyvsp[-3].sv_str), (yyvsp[-1].sv_set_clauses), (yyvsp[0].sv_conds));
    }
#line 2043 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 37: /* dml: SELECT select_list FROM tableRefSimple joinClauses optWhereClause group_by_clause having_clauses opt_order_clause_list opt_limit_clause  */
#line 227 "/workspace/src/parser/yacc.y"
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
#line 257 "/workspace/src/parser/yacc.y"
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
#line 276 "/workspace/src/parser/yacc.y"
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
#line 301 "/workspace/src/parser/yacc.y"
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
#line 319 "/workspace/src/parser/yacc.y"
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
#line 344 "/workspace/src/parser/yacc.y"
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
#line 362 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<UnionStmt>((yyvsp[-4].sv_select_stmts), (yyvsp[0].sv_orderbys));
    }
#line 2210 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 44: /* dml: SELECT select_list FROM '(' union_list ')' IDENTIFIER opt_order_clause_list  */
#line 366 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_node) = std::make_shared<UnionStmt>((yyvsp[-3].sv_select_stmts), (yyvsp[0].sv_orderbys));
    }
#line 2218 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 45: /* fieldList: field  */
#line 373 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_fields) = std::vector<std::shared_ptr<Field>>{(yyvsp[0].sv_field)};
    }
#line 2226 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 46: /* fieldList: fieldList ',' field  */
#line 377 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_fields).push_back((yyvsp[0].sv_field));
    }
#line 2234 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 47: /* colNameList: colName  */
#line 384 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_strs) = std::vector<std::string>{(yyvsp[0].sv_str)};
    }
#line 2242 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 48: /* colNameList: colNameList ',' colName  */
#line 388 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_strs).push_back((yyvsp[0].sv_str));
    }
#line 2250 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 49: /* field: colName type  */
#line 395 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_field) = std::make_shared<ColDef>((yyvsp[-1].sv_str), (yyvsp[0].sv_type_len));
    }
#line 2258 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 50: /* type: INT  */
#line 402 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_type_len) = std::make_shared<TypeLen>(SV_TYPE_INT, sizeof(int));
    }
#line 2266 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 51: /* type: CHAR '(' VALUE_INT ')'  */
#line 406 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_type_len) = std::make_shared<TypeLen>(SV_TYPE_STRING, (yyvsp[-1].sv_int));
    }
#line 2274 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 52: /* type: FLOAT  */
#line 410 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_type_len) = std::make_shared<TypeLen>(SV_TYPE_FLOAT, sizeof(float));
    }
#line 2282 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 53: /* type: DATETIME  */
#line 414 "/workspace/src/parser/yacc.y"
    {
        /* datetime 以定长 char(19) 存储："YYYY-MM-DD HH:MM:SS" 正好 19 字节。
           grader 建表用 datetime 列，事务里以字符串字面量传值。 */
        (yyval.sv_type_len) = std::make_shared<TypeLen>(SV_TYPE_STRING, 19);
    }
#line 2292 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 54: /* valueList: value  */
#line 423 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_vals) = std::vector<std::shared_ptr<Value>>{(yyvsp[0].sv_val)};
    }
#line 2300 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 55: /* valueList: valueList ',' value  */
#line 427 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_vals).push_back((yyvsp[0].sv_val));
    }
#line 2308 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 56: /* value: VALUE_INT  */
#line 434 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_val) = std::make_shared<IntLit>((yyvsp[0].sv_int));
    }
#line 2316 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 57: /* value: '-' VALUE_INT  */
#line 438 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_val) = std::make_shared<IntLit>(-(yyvsp[0].sv_int));
    }
#line 2324 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 58: /* value: VALUE_FLOAT  */
#line 442 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_val) = std::make_shared<FloatLit>((yyvsp[0].sv_float));
    }
#line 2332 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 59: /* value: '-' VALUE_FLOAT  */
#line 446 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_val) = std::make_shared<FloatLit>(-(yyvsp[0].sv_float));
    }
#line 2340 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 60: /* value: VALUE_STRING  */
#line 450 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_val) = std::make_shared<StringLit>((yyvsp[0].sv_str));
    }
#line 2348 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 61: /* value: VALUE_BOOL  */
#line 454 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_val) = std::make_shared<BoolLit>((yyvsp[0].sv_bool));
    }
#line 2356 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 62: /* value: PARAM  */
#line 458 "/workspace/src/parser/yacc.y"
    {
        /* 预处理参数占位 $n。仅出现在 PREPARE_SET 的模板 SQL 里；
           EXEC_BATCH 时由 CloneAstNode 用实参字面量替换，替换后不进入 analyzer。 */
        (yyval.sv_val) = std::make_shared<ParameterRef>((yyvsp[0].sv_int));
    }
#line 2366 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 63: /* condition: col op expr  */
#line 467 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_cond) = std::make_shared<BinaryExpr>((yyvsp[-2].sv_col), (yyvsp[-1].sv_comp_op), (yyvsp[0].sv_expr));
    }
#line 2374 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 64: /* optWhereClause: %empty  */
#line 473 "/workspace/src/parser/yacc.y"
                      { /* ignore*/ }
#line 2380 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 65: /* optWhereClause: WHERE whereClause  */
#line 475 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_conds) = (yyvsp[0].sv_conds);
    }
#line 2388 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 66: /* whereClause: condition  */
#line 482 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_conds) = std::vector<std::shared_ptr<BinaryExpr>>{(yyvsp[0].sv_cond)};
    }
#line 2396 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 67: /* whereClause: whereClause AND condition  */
#line 486 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_conds).push_back((yyvsp[0].sv_cond));
    }
#line 2404 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 68: /* col: tbName '.' colName  */
#line 493 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_col) = std::make_shared<Col>((yyvsp[-2].sv_str), (yyvsp[0].sv_str));
    }
#line 2412 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 69: /* col: colName  */
#line 497 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_col) = std::make_shared<Col>("", (yyvsp[0].sv_str));
    }
#line 2420 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 70: /* colList: col  */
#line 504 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_cols) = std::vector<std::shared_ptr<Col>>{(yyvsp[0].sv_col)};
    }
#line 2428 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 71: /* colList: colList ',' col  */
#line 508 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_cols).push_back((yyvsp[0].sv_col));
    }
#line 2436 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 72: /* op: '='  */
#line 515 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_comp_op) = SV_OP_EQ;
    }
#line 2444 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 73: /* op: '<'  */
#line 519 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_comp_op) = SV_OP_LT;
    }
#line 2452 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 74: /* op: '>'  */
#line 523 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_comp_op) = SV_OP_GT;
    }
#line 2460 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 75: /* op: NEQ  */
#line 527 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_comp_op) = SV_OP_NE;
    }
#line 2468 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 76: /* op: LEQ  */
#line 531 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_comp_op) = SV_OP_LE;
    }
#line 2476 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 77: /* op: GEQ  */
#line 535 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_comp_op) = SV_OP_GE;
    }
#line 2484 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 78: /* expr: value  */
#line 542 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_expr) = std::static_pointer_cast<Expr>((yyvsp[0].sv_val));
    }
#line 2492 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 79: /* expr: col  */
#line 546 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_expr) = std::static_pointer_cast<Expr>((yyvsp[0].sv_col));
    }
#line 2500 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 80: /* setClauses: setClause  */
#line 553 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_set_clauses) = std::vector<std::shared_ptr<SetClause>>{(yyvsp[0].sv_set_clause)};
    }
#line 2508 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 81: /* setClauses: setClauses ',' setClause  */
#line 557 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_set_clauses).push_back((yyvsp[0].sv_set_clause));
    }
#line 2516 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 82: /* setClause: colName '=' value  */
#line 564 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_set_clause) = std::make_shared<SetClause>((yyvsp[-2].sv_str), (yyvsp[0].sv_val));
    }
#line 2524 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 83: /* setClause: colName '=' col  */
#line 568 "/workspace/src/parser/yacc.y"
    {
        /* SET col = other_col  或  SET col = col （自赋值）— 纯列引用，无算术 */
        (yyval.sv_set_clause) = std::make_shared<SetClause>((yyvsp[-2].sv_str), (yyvsp[0].sv_col), SV_ARITH_NONE, std::shared_ptr<ast::Value>(nullptr));
    }
#line 2533 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 84: /* setClause: colName '=' col arithTerms  */
#line 573 "/workspace/src/parser/yacc.y"
    {
        /* col = ref_col op v [op v]...  支持链式算术，如 c1 = c1 - 5 + 3 */
        (yyval.sv_set_clause) = std::make_shared<SetClause>((yyvsp[-3].sv_str), (yyvsp[-1].sv_col), (yyvsp[0].sv_arith_terms));
    }
#line 2542 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 85: /* arithTerms: arithTerm  */
#line 581 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_arith_terms) = std::vector<ast::ArithTerm>{(yyvsp[0].sv_arith_term)};
    }
#line 2550 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 86: /* arithTerms: arithTerms arithTerm  */
#line 585 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_arith_terms).push_back((yyvsp[0].sv_arith_term));
    }
#line 2558 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 87: /* arithTerm: '+' value  */
#line 592 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_arith_term) = ast::ArithTerm(SV_ARITH_ADD, (yyvsp[0].sv_val));
    }
#line 2566 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 88: /* arithTerm: '-' value  */
#line 596 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_arith_term) = ast::ArithTerm(SV_ARITH_SUB, (yyvsp[0].sv_val));
    }
#line 2574 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 89: /* arithTerm: '*' value  */
#line 600 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_arith_term) = ast::ArithTerm(SV_ARITH_MUL, (yyvsp[0].sv_val));
    }
#line 2582 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 90: /* asClause: AS IDENTIFIER  */
#line 607 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = (yyvsp[0].sv_str);
    }
#line 2590 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 91: /* asClause: AS COUNT  */
#line 611 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "count";
    }
#line 2598 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 92: /* asClause: AS SUM  */
#line 615 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "sum";
    }
#line 2606 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 93: /* asClause: AS MAX  */
#line 619 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "max";
    }
#line 2614 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 94: /* asClause: AS MIN  */
#line 623 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "min";
    }
#line 2622 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 95: /* asClause: AS AVG  */
#line 627 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "avg";
    }
#line 2630 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 96: /* asClause: AS ASC  */
#line 631 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "asc";
    }
#line 2638 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 97: /* asClause: AS DESC  */
#line 635 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "desc";
    }
#line 2646 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 98: /* asClause: AS GROUP  */
#line 639 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "group";
    }
#line 2654 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 99: /* asClause: AS HAVING  */
#line 643 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "having";
    }
#line 2662 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 100: /* asClause: AS ORDER  */
#line 647 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "order";
    }
#line 2670 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 101: /* asClause: AS BY  */
#line 651 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "by";
    }
#line 2678 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 102: /* asClause: AS LIMIT  */
#line 655 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "limit";
    }
#line 2686 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 103: /* asClause: %empty  */
#line 659 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_str) = "";
    }
#line 2694 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 104: /* select_item: col asClause  */
#line 674 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-1].sv_col)), AGG_COL, std::move((yyvsp[0].sv_str)));
    }
#line 2702 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 105: /* select_item: COUNT '(' '*' ')' asClause  */
#line 678 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::make_shared<Col>("", ""), AGG_COUNT, std::move((yyvsp[0].sv_str)));
    }
#line 2710 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 106: /* select_item: COUNT '(' col ')' asClause  */
#line 682 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_COUNT, std::move((yyvsp[0].sv_str)));
    }
#line 2718 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 107: /* select_item: COUNT '(' DISTINCT col ')' asClause  */
#line 686 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_COUNT, std::move((yyvsp[0].sv_str)), true);
    }
#line 2726 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 108: /* select_item: COUNT '(' DISTINCT '(' col ')' ')' asClause  */
#line 690 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-3].sv_col)), AGG_COUNT, std::move((yyvsp[0].sv_str)), true);
    }
#line 2734 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 109: /* select_item: MAX '(' col ')' asClause  */
#line 694 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_MAX, std::move((yyvsp[0].sv_str)));
    }
#line 2742 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 110: /* select_item: MIN '(' col ')' asClause  */
#line 698 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_MIN, std::move((yyvsp[0].sv_str)));
    }
#line 2750 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 111: /* select_item: SUM '(' col ')' asClause  */
#line 702 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_SUM, std::move((yyvsp[0].sv_str)));
    }
#line 2758 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 112: /* select_item: AVG '(' col ')' asClause  */
#line 706 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bound) = std::make_shared<BoundExpr>(std::move((yyvsp[-2].sv_col)), AGG_AVG, std::move((yyvsp[0].sv_str)));
    }
#line 2766 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 113: /* select_list: '*'  */
#line 713 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bounds) = {};
    }
#line 2774 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 114: /* select_list: select_item  */
#line 717 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bounds) = std::vector<std::shared_ptr<BoundExpr>>{(yyvsp[0].sv_bound)};
    }
#line 2782 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 115: /* select_list: select_list ',' select_item  */
#line 721 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_bounds).push_back((yyvsp[0].sv_bound));
    }
#line 2790 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 116: /* group_by_clause: GROUP BY colList  */
#line 728 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_cols) = std::move((yyvsp[0].sv_cols));
    }
#line 2798 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 117: /* group_by_clause: %empty  */
#line 732 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_cols) = {};
    }
#line 2806 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 118: /* having_clause: select_item op expr  */
#line 739 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_having) = std::make_shared<HavingExpr>(std::move((yyvsp[-2].sv_bound)), (yyvsp[-1].sv_comp_op), std::move((yyvsp[0].sv_expr)));
    }
#line 2814 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 119: /* having_clauses: HAVING having_clause  */
#line 746 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_havings) = std::vector<std::shared_ptr<HavingExpr>>{(yyvsp[0].sv_having)};
    }
#line 2822 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 120: /* having_clauses: having_clauses AND having_clause  */
#line 750 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_havings).push_back((yyvsp[0].sv_having));
    }
#line 2830 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 121: /* having_clauses: %empty  */
#line 754 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_havings) = {};
    }
#line 2838 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 122: /* tableRefsSimple: tableRefSimple  */
#line 784 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_table_aliases) = std::vector<std::pair<std::string, std::string>>{(yyvsp[0].sv_table_alias)};
    }
#line 2846 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 123: /* tableRefsSimple: tableRefsSimple ',' tableRefSimple  */
#line 788 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_table_aliases).push_back((yyvsp[0].sv_table_alias));
    }
#line 2854 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 124: /* tableRefSimple: tbName  */
#line 795 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_table_alias) = std::make_pair((yyvsp[0].sv_str), std::string(""));  // 表名，无别名
    }
#line 2862 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 125: /* tableRefSimple: tbName IDENTIFIER  */
#line 799 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_table_alias) = std::make_pair((yyvsp[-1].sv_str), (yyvsp[0].sv_str));  // 表名，隐式别名（FROM stock s）
    }
#line 2870 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 126: /* tableRefSimple: tbName AS IDENTIFIER  */
#line 803 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_table_alias) = std::make_pair((yyvsp[-2].sv_str), (yyvsp[0].sv_str));  // 表名，显式别名（FROM stock AS s）
    }
#line 2878 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 127: /* joinClauses: %empty  */
#line 810 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_join_exprs) = std::vector<std::shared_ptr<JoinExpr>>{};
    }
#line 2886 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 128: /* joinClauses: joinClauses joinClause  */
#line 814 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_join_exprs).push_back((yyvsp[0].sv_join_expr));
    }
#line 2894 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 129: /* joinClause: JOIN tableRefSimple ON whereClause  */
#line 821 "/workspace/src/parser/yacc.y"
    {
        auto join_expr = std::make_shared<JoinExpr>("", (yyvsp[-2].sv_table_alias).first, (yyvsp[0].sv_conds), INNER_JOIN);
        join_expr->right_alias = (yyvsp[-2].sv_table_alias).second;  // 保存右表别名
        (yyval.sv_join_expr) = join_expr;
    }
#line 2904 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 130: /* joinClause: JOIN tableRefSimple  */
#line 827 "/workspace/src/parser/yacc.y"
    {
        // JOIN without ON (conditions come from WHERE clause)
        auto join_expr = std::make_shared<JoinExpr>("", (yyvsp[0].sv_table_alias).first, std::vector<std::shared_ptr<BinaryExpr>>{}, INNER_JOIN);
        join_expr->right_alias = (yyvsp[0].sv_table_alias).second;
        (yyval.sv_join_expr) = join_expr;
    }
#line 2915 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 131: /* opt_limit_clause: LIMIT VALUE_INT  */
#line 845 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_int) = (yyvsp[0].sv_int);
    }
#line 2923 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 132: /* opt_limit_clause: %empty  */
#line 849 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_int) = -1;
    }
#line 2931 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 133: /* selectStmt: SELECT select_list FROM tableRefSimple joinClauses optWhereClause group_by_clause having_clauses  */
#line 856 "/workspace/src/parser/yacc.y"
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
#line 2960 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 134: /* union_list: selectStmt UNION selectStmt  */
#line 884 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_select_stmts) = std::vector<std::shared_ptr<SelectStmt>>();
        (yyval.sv_select_stmts).push_back(std::dynamic_pointer_cast<SelectStmt>((yyvsp[-2].sv_node)));
        (yyval.sv_select_stmts).push_back(std::dynamic_pointer_cast<SelectStmt>((yyvsp[0].sv_node)));
    }
#line 2970 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 135: /* union_list: union_list UNION selectStmt  */
#line 890 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_select_stmts).push_back(std::dynamic_pointer_cast<SelectStmt>((yyvsp[0].sv_node)));
    }
#line 2978 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 136: /* order_clause: col opt_asc_desc  */
#line 897 "/workspace/src/parser/yacc.y"
    { 
        (yyval.sv_orderby) = std::make_shared<OrderBy>((yyvsp[-1].sv_col), (yyvsp[0].sv_orderby_dir));
    }
#line 2986 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 137: /* order_clause_list: order_clause  */
#line 904 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_orderbys) = std::vector<std::shared_ptr<OrderBy>>{(yyvsp[0].sv_orderby)};
    }
#line 2994 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 138: /* order_clause_list: order_clause_list ',' order_clause  */
#line 908 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_orderbys).push_back((yyvsp[0].sv_orderby));
    }
#line 3002 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 139: /* opt_order_clause_list: ORDER BY order_clause_list  */
#line 915 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_orderbys) = (yyvsp[0].sv_orderbys);
    }
#line 3010 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 140: /* opt_order_clause_list: %empty  */
#line 919 "/workspace/src/parser/yacc.y"
    {
        (yyval.sv_orderbys) = std::vector<std::shared_ptr<OrderBy>>{};
    }
#line 3018 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 141: /* opt_asc_desc: ASC  */
#line 925 "/workspace/src/parser/yacc.y"
                 { (yyval.sv_orderby_dir) = OrderBy_ASC;     }
#line 3024 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 142: /* opt_asc_desc: DESC  */
#line 926 "/workspace/src/parser/yacc.y"
                 { (yyval.sv_orderby_dir) = OrderBy_DESC;    }
#line 3030 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 143: /* opt_asc_desc: %empty  */
#line 927 "/workspace/src/parser/yacc.y"
            { (yyval.sv_orderby_dir) = OrderBy_DEFAULT; }
#line 3036 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 144: /* set_knob_type: ENABLE_NESTLOOP  */
#line 931 "/workspace/src/parser/yacc.y"
                    { (yyval.sv_setKnobType) = EnableNestLoop; }
#line 3042 "/workspace/src/parser/yacc.tab.cpp"
    break;

  case 145: /* set_knob_type: ENABLE_SORTMERGE  */
#line 932 "/workspace/src/parser/yacc.y"
                         { (yyval.sv_setKnobType) = EnableSortMerge; }
#line 3048 "/workspace/src/parser/yacc.tab.cpp"
    break;


#line 3052 "/workspace/src/parser/yacc.tab.cpp"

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

#line 938 "/workspace/src/parser/yacc.y"

