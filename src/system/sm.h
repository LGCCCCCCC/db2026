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
// 文件作用：系统管理层汇总头。聚合引用：
//   sm_manager.h —— SmManager（库/表/索引 DDL 与元数据管理）
//   sm_meta.h    —— ColMeta / IndexMeta / TabMeta 等元数据结构
//   sm_defs.h    —— 系统管理公共定义
// 上层（executor / planner / portal）统一 include 本文件即可。
// ============================================================================

#include "sm_manager.h"
#include "sm_meta.h"
#include "sm_defs.h"
