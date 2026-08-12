/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#pragma once

// ============================================================================
// 文件头注释（2026 备赛注释工程：仅增加注释，未改动任何代码）
// ----------------------------------------------------------------------------
// 文件作用：parser 对外接口定义。yyparse（Bison 语法分析入口）、yy_scan_string /
//   yy_delete_buffer（Flex 缓冲管理）与 reset_lexer_state（复位词法 start
//   condition，每次解析新语句前调用，防上一条语句的词法状态遗留影响切词）。
// ============================================================================

#include "defs.h"

// 语法分析入口（Bison yyparse）：解析当前缓冲区中的语句，归约结果存入 ast::parse_tree。
// 返回 0 表示成功；失败时调用 yyerror 输出错误位置与信息。
int yyparse();

typedef struct yy_buffer_state *YY_BUFFER_STATE;

// 创建 Flex 扫描缓冲区：把字符串 str 作为待解析 SQL（调用 yyparse 前使用）
YY_BUFFER_STATE yy_scan_string(const char *str);

// 释放由 yy_scan_string 创建的扫描缓冲区
void yy_delete_buffer(YY_BUFFER_STATE buffer);

// 把词法分析器的 start condition 复位为 INITIAL。
// 每次解析新语句前调用，避免上一条语句遗留的词法状态影响切词。
void reset_lexer_state();
