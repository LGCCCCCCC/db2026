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
// 文件作用：执行层定义聚合头。集中引入执行所需的全局定义：
//   defs.h（RmRecord / Value / TabCol 等核心数据结构）
//   errors.h（各异常类型）
// 所有执行器（execution/*.h）统一从此文件起步，避免重复 include。
// ============================================================================

#include "defs.h"
#include "errors.h"
