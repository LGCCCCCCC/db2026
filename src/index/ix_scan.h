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

#include <string>

#include "ix_defs.h"
#include "ix_index_handle.h"

// 用于遍历叶子结点
// 用于直接遍历叶子结点，而不用findleafpage来得到叶子结点
// B1b：扫描全程持目标叶的页级 Shared latch（current_guard_），跨 next() 保持；
// 沿右链推进时逐叶解锁+unpin，不再持有整树共享锁。
class IxScan : public RecScan {
    const IxIndexHandle *ih_;
    Iid iid_;  // 初始为lower（用于遍历的指针）
    Iid end_;  // 初始为upper
    // B1b 当前叶 guard（Shared latch）：跨 next() 保持，覆盖 iid_ 所在叶。
    // 空 guard 表示没有起始 live 叶（整树为空），此时 iid_ 被钳制为 end_。
    IxNodeHandleGuard current_guard_;

   public:
    // 保留 4 参构造（兼容 executor 调用点）。bpm 不再使用（节点获取经 ih_ 完成）。
    IxScan(const IxIndexHandle *ih, const Iid &lower, const Iid &upper, BufferPoolManager *bpm);

    // 持有页级 latch（不可拷贝）
    IxScan(const IxScan &) = delete;
    IxScan &operator=(const IxScan &) = delete;

    void next() override;

    bool is_end() const override { return iid_ == end_; }

    Rid rid() const override;

    // 读取当前 iid 处的复合索引键（col_tot_len 字节）到 out。
    // 供索引聚合执行器（MIN/COUNT）在不取堆记录的情况下直接使用键值。
    void current_key(std::string *out) const;

    const Iid &iid() const { return iid_; }
};
