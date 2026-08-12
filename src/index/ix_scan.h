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
// 文件作用：索引扫描迭代器。
//   IxScan        —— 正序遍历叶子结点 [lower, upper)。扫描全程持当前叶的页级
//                     Shared latch（跨 next() 保持），沿右链（next_leaf）推进，
//                     next() 读取的 next 指针在持锁下恒稳定；空叶/墓碑防御性跳过。
//   IxReverseScan —— 逆序遍历 [lower, upper)，沿 prev_leaf 链推进，供
//                     ORDER BY DESC + LIMIT 下推（复用索引有序性）。
// 两者均实现 RecScan 接口，供 IndexScan / INLJ / 索引聚合执行器使用；
// 跨叶锁序（至多持一个叶的 Shared latch，先 reset 再 fetch）详见 IxScan 类上注释。
// ============================================================================

#include <string>

#include "ix_defs.h"
#include "ix_index_handle.h"

// 用于遍历叶子结点
// 用于直接遍历叶子结点，而不用findleafpage来得到叶子结点
// B1b：扫描全程持目标叶的页级 Shared latch（current_guard_），跨 next() 保持；
// 沿右链推进时逐叶解锁+unpin，不再持有整树共享锁。
//
// 【跨叶页 pin/latch 时序（审计结论 2026-08-06，无需改动）】
//   1. 任一时刻至多持一个叶的 Shared latch：跨叶先 current_guard_.reset()（解锁+unpin）
//      再 fetch 下一叶，不存在两个叶锁叠放 → 扫描间/扫描与写者间无死锁。
//   2. next_leaf 指针均在持当前叶锁时经 safe_next_leaf 读取；叶链的任何修改（分裂时
//      set_next_leaf/set_prev_leaf）都需对被改叶取 Exclusive latch，与扫描的 Shared
//      互斥 → 读到的 next 指针在解锁前恒稳定，扫描不会跳叶或循环。
//   3. 分裂只把当前叶右半移到新页（新页插在右邻之前），扫描在持锁下已消费当前叶全部
//      slot；若分裂发生在释放锁后，被移到新页的键此前已被本扫描读取，随后经 next 链
//      继续覆盖新叶 → 无丢键。上界（end_）叶分裂后扫描继续沿链推进，仅多扫若干越界键
//      （由 executor 谓词过滤），不漏数据。
//   4. delete_entry 不合并、不产生墓碑、不回收页（mark_free_page 无调用点）：空叶/墓碑
//      跳过循环（next() 与 fetch_next_live_leaf）只做防御，页号永不被回收复用 → 扫描
//      跨越期间不存在"读到被复用页"的悬空指针风险。
//   5. 不持整树共享锁 → 长扫描不阻塞写者（insert/delete 的 unique_lock），利于并行性能；
//      树结构导航期间（find_leaf_page_guard 下探）仍短暂持整树读锁，保证下行安全。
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

    /** @brief 推进到下一个键值对（叶满则沿右链进下一叶并跳过墓碑/空叶，末端钳制 end_） */
    void next() override;

    /** @brief 扫描是否结束（iid_ 与 end_ 精确相等） */
    bool is_end() const override { return iid_ == end_; }

    /** @brief 返回当前键值对对应的堆记录 Rid */
    Rid rid() const override;

    // 读取当前 iid 处的复合索引键（col_tot_len 字节）到 out。
    // 供索引聚合执行器（MIN/COUNT）在不取堆记录的情况下直接使用键值。
    void current_key(std::string *out) const;

    const Iid &iid() const { return iid_; }
};

// 逆序遍历叶子结点（索引有序 + ORDER BY DESC + LIMIT 下推用）。
// 语义与 IxScan 互补：IxScan 从 lower 正向扫到 upper；本类从 upper 的前一个元素
// 逆序扫到 lower（含），即覆盖 [lower, upper) 的倒序。当前叶 guard 跨 next() 保持，
// 沿 prev_leaf 链逆序推进（跳过墓碑/空叶），锁序与 IxScan 一致：任一时刻至多持
// 一个叶的 Shared latch，跨叶先 reset 再 fetch，无两叶锁叠放 → 与写者无死锁。
class IxReverseScan : public RecScan {
    const IxIndexHandle *ih_;
    Iid iid_;   // 当前元素
    Iid begin_; // 逆序下界（含，等于 executor 的 lower_）；iid_ 递减至 begin_ 后结束
    bool end_ = false;
    // 当前叶 guard（Shared latch），跨 next() 保持，覆盖 iid_ 所在叶
    IxNodeHandleGuard current_guard_;

    // 给定 from（范围终点或当前元素），计算其前一个元素（逆序意义下）。
    // from 落在墓碑/空叶时沿 prev_leaf 链回跳到上一个 live 叶。
    // 返回 false 表示已越过链表头（无前驱）。
    bool move_prev_from(const Iid &from, Iid *out);

    // 以 iid_.page_no 重新 pin 当前叶（Shared latch）
    void pin_current_leaf();

   public:
    // begin/end 语义与 IxScan 相同（[lower, upper)），只是方向为逆序。
    // bpm 不再使用（节点获取经 ih_ 完成）。
    IxReverseScan(const IxIndexHandle *ih, const Iid &lower, const Iid &upper, BufferPoolManager *bpm);

    // 持有页级 latch（不可拷贝）
    IxReverseScan(const IxReverseScan &) = delete;
    IxReverseScan &operator=(const IxReverseScan &) = delete;

    /** @brief 推进到前一个键值对（槽 0 则沿 prev_leaf 链回跳，越界置 end_） */
    void next() override;

    /** @brief 扫描是否结束（逆序已越过 begin_） */
    bool is_end() const override { return end_; }

    /** @brief 返回当前键值对对应的堆记录 Rid */
    Rid rid() const override;

    /** @brief 返回当前 Iid（调试/边界判断用） */
    const Iid &iid() const { return iid_; }
};
