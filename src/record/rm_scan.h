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
// 文件作用：全表扫描迭代器（RmScan）。按页内位图找下一个有效槽位，遍历
//   整个数据文件的全部记录。接口对齐 RecScan 基类：
//   next() —— 前进到下一有效槽位；is_end() —— 是否结束；rid() —— 当前位置。
// 实现见 rm_scan.cpp。被 SeqScanExecutor（executor_seq_scan.h）驱动。
// ============================================================================

#include "rm_defs.h"

class RmFileHandle;

class RmScan : public RecScan {
    const RmFileHandle *file_handle_;
    Rid rid_;
public:
    /** @brief 构造：初始化到第一个有效记录位置（页 1 槽位 -1，内部调用 next 定位） */
    RmScan(const RmFileHandle *file_handle);

    /** @brief 前进到下一个有效记录（逐页查位图，跨页推进） */
    void next() override;

    /** @brief 是否已越过最后一个记录页 */
    bool is_end() const override;

    /** @return 当前记录位置（页号 + 槽号） */
    Rid rid() const override;
};
