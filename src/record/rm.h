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
// 文件作用：记录管理层（Record Manager）汇总头。聚合引用：
//   rm_scan.h —— 全表扫描迭代器
//   rm_manager.h —— 数据文件创建/打开/删除（RmManager）
//   rm_defs.h —— 记录层公共定义（RmRecord / Rid / TupleMeta 等）
// 上层（executor / system）统一 include 本文件获取记录层全部接口。
// ============================================================================

#include "rm_scan.h"
#include "rm_manager.h"
#include "rm_defs.h"
