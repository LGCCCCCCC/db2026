/* A Bison parser, made by GNU Bison 3.8.2.  */

/* Bison interface for Yacc-like parsers in C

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

/* DO NOT RELY ON FEATURES THAT ARE NOT DOCUMENTED in the manual,
   especially those whose name start with YY_ or yy_.  They are
   private implementation details that can be changed or removed.  */

#ifndef YY_YY_WORKSPACE_SRC_PARSER_YACC_TAB_H_INCLUDED
# define YY_YY_WORKSPACE_SRC_PARSER_YACC_TAB_H_INCLUDED
/* Debug traces.  */
#ifndef YYDEBUG
# define YYDEBUG 0
#endif
#if YYDEBUG
extern int yydebug;
#endif

/* Token kinds.  */
#ifndef YYTOKENTYPE
# define YYTOKENTYPE
  enum yytokentype
  {
    YYEMPTY = -2,
    YYEOF = 0,                     /* "end of file"  */
    YYerror = 256,                 /* error  */
    YYUNDEF = 257,                 /* "invalid token"  */
    SHOW = 258,                    /* SHOW  */
    TABLES = 259,                  /* TABLES  */
    CREATE = 260,                  /* CREATE  */
    TABLE = 261,                   /* TABLE  */
    DROP = 262,                    /* DROP  */
    DESC = 263,                    /* DESC  */
    INSERT = 264,                  /* INSERT  */
    INTO = 265,                    /* INTO  */
    VALUES = 266,                  /* VALUES  */
    DELETE = 267,                  /* DELETE  */
    FROM = 268,                    /* FROM  */
    ASC = 269,                     /* ASC  */
    ORDER = 270,                   /* ORDER  */
    BY = 271,                      /* BY  */
    WHERE = 272,                   /* WHERE  */
    UPDATE = 273,                  /* UPDATE  */
    SET = 274,                     /* SET  */
    SELECT = 275,                  /* SELECT  */
    INT = 276,                     /* INT  */
    CHAR = 277,                    /* CHAR  */
    FLOAT = 278,                   /* FLOAT  */
    INDEX = 279,                   /* INDEX  */
    AND = 280,                     /* AND  */
    BETWEEN = 281,                 /* BETWEEN  */
    IN = 282,                      /* IN  */
    LIKE = 283,                    /* LIKE  */
    IS = 284,                      /* IS  */
    NULL_ = 285,                   /* NULL_  */
    JOIN = 286,                    /* JOIN  */
    ON = 287,                      /* ON  */
    EXIT = 288,                    /* EXIT  */
    HELP = 289,                    /* HELP  */
    TXN_BEGIN = 290,               /* TXN_BEGIN  */
    TXN_COMMIT = 291,              /* TXN_COMMIT  */
    TXN_ABORT = 292,               /* TXN_ABORT  */
    TXN_ROLLBACK = 293,            /* TXN_ROLLBACK  */
    ORDER_BY = 294,                /* ORDER_BY  */
    ENABLE_NESTLOOP = 295,         /* ENABLE_NESTLOOP  */
    ENABLE_SORTMERGE = 296,        /* ENABLE_SORTMERGE  */
    ENABLE_HASHJOIN = 297,         /* ENABLE_HASHJOIN  */
    EXPLAIN = 298,                 /* EXPLAIN  */
    ANALYZE = 299,                 /* ANALYZE  */
    EXISTS = 300,                  /* EXISTS  */
    COUNT = 301,                   /* COUNT  */
    MAX = 302,                     /* MAX  */
    MIN = 303,                     /* MIN  */
    SUM = 304,                     /* SUM  */
    AVG = 305,                     /* AVG  */
    AS = 306,                      /* AS  */
    GROUP = 307,                   /* GROUP  */
    HAVING = 308,                  /* HAVING  */
    UNION = 309,                   /* UNION  */
    LIMIT = 310,                   /* LIMIT  */
    DISTINCT = 311,                /* DISTINCT  */
    OFFSET = 312,                  /* OFFSET  */
    ALL = 313,                     /* ALL  */
    TRANSACTION = 314,             /* TRANSACTION  */
    ISOLATION = 315,               /* ISOLATION  */
    LEVEL = 316,                   /* LEVEL  */
    SNAPSHOT = 317,                /* SNAPSHOT  */
    SERIALIZABLE = 318,            /* SERIALIZABLE  */
    STATIC_CHECKPOINT = 319,       /* STATIC_CHECKPOINT  */
    READ = 320,                    /* READ  */
    UNCOMMITTED = 321,             /* UNCOMMITTED  */
    COMMITTED = 322,               /* COMMITTED  */
    REPEATABLE = 323,              /* REPEATABLE  */
    LOAD = 324,                    /* LOAD  */
    OUTPUT_FILE = 325,             /* OUTPUT_FILE  */
    OFF = 326,                     /* OFF  */
    LEFT = 327,                    /* LEFT  */
    RIGHT = 328,                   /* RIGHT  */
    FULL = 329,                    /* FULL  */
    OUTER = 330,                   /* OUTER  */
    SEMI = 331,                    /* SEMI  */
    ANTI = 332,                    /* ANTI  */
    OR = 333,                      /* OR  */
    NOT = 334,                     /* NOT  */
    LEQ = 335,                     /* LEQ  */
    NEQ = 336,                     /* NEQ  */
    GEQ = 337,                     /* GEQ  */
    T_EOF = 338,                   /* T_EOF  */
    IDENTIFIER = 339,              /* IDENTIFIER  */
    VALUE_STRING = 340,            /* VALUE_STRING  */
    FILE_PATH = 341,               /* FILE_PATH  */
    VALUE_INT = 342,               /* VALUE_INT  */
    VALUE_FLOAT = 343,             /* VALUE_FLOAT  */
    VALUE_BOOL = 344               /* VALUE_BOOL  */
  };
  typedef enum yytokentype yytoken_kind_t;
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


#endif /* !YY_YY_WORKSPACE_SRC_PARSER_YACC_TAB_H_INCLUDED  */
