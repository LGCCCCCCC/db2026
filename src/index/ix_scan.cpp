/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

// ============================================================================
// 文件头注释（2026 备赛注释工程：仅增加注释，未改动任何代码）
// ----------------------------------------------------------------------------
// 文件作用：IxScan / IxReverseScan 实现。
//   IxScan::IxScan —— 从 lower 定位起始 live 叶（处理哨兵 lower / 空树钳制到 end_）
//   IxScan::next   —— 槽位自增，叶满后沿右链推进并跳过墓碑/空叶，链表末端钳制 end_
//   IxReverseScan  —— 从 upper 前驱沿 prev_leaf 链逆序推进到 begin_
//   ixscan_diag    —— 无缓冲诊断输出（gdb 下 std::cerr 可能因缓冲丢失）
// ============================================================================

#include "ix_scan.h"
#include "ix_index_handle.h"

#include <cstdio>
#include <unistd.h>

namespace {
// 无缓冲诊断输出（gdb 下 std::cerr 可能因缓冲丢失）
void ixscan_diag(const char *tag, int iid_p, int iid_s, int end_p, int end_s, int guard_page,
                 int mode, int size, int tomb, int free_p, int leaf, int next,
                 int root, int first, int last, int num_pages) {
    char buf[640];
    int n = snprintf(buf, sizeof(buf),
                     "%s iid={p=%d,s=%d} end={p=%d,s=%d} guard_page=%d mode=%d size=%d tomb=%d free=%d leaf=%d next=%d "
                     "fhead={root=%d first=%d last=%d npages=%d}\n",
                     tag, iid_p, iid_s, end_p, end_s, guard_page, mode, size, tomb, free_p, leaf, next,
                     root, first, last, num_pages);
    if (n < 0) n = 0;
    if (n >= (int)sizeof(buf)) n = (int)sizeof(buf) - 1;
    (void)!write(STDERR_FILENO, buf, (size_t)n);
}
}  // namespace

/**
 * @brief 构造 IxScan：从 lower 定位起始 live 叶并持其 Shared latch。
 * lower 落在哨兵位置（空树快照）时改为从文件头首叶重新开始；
 * 树确实为空时钳制到 end_（保证 is_end() 恒成立）。
 */
IxScan::IxScan(const IxIndexHandle *ih, const Iid &lower, const Iid &upper, BufferPoolManager *bpm)
    : ih_(ih), iid_(lower), end_(upper) {
    (void)bpm;  // B1b：节点获取经 ih_ 的 fetch_node_guard，不再直接使用缓冲池
    if (iid_ == end_) {
        return;  // 空扫描
    }
    // 定位起始叶。lower 可能落在哨兵位置（IX_LEAF_HEADER_PAGE / IX_NO_PAGE）：
    // 这是 lower_bound/leaf_begin 计算时树为空（或目标叶恰为空叶）的快照，
    // 而 end_ 是真实位置（树随后被并发插入变非空）。此时从文件头首叶重新开始，
    // 保证扫描覆盖 [begin, end_) 的全部数据，避免 current_guard_ 为空导致 rid() 崩溃。
    page_id_t start_page = iid_.page_no;
    if (start_page == IX_LEAF_HEADER_PAGE || start_page == IX_NO_PAGE) {
        std::shared_lock<std::shared_mutex> lock(ih_->root_latch_);
        start_page = ih_->file_hdr_->first_leaf_;
    }
    if (start_page == IX_LEAF_HEADER_PAGE || start_page == IX_NO_PAGE) {
        // 树确实为空（first_leaf 也是哨兵）：钳制到 end_，保证 is_end() 一定成立
        iid_ = end_;
        return;
    }
    current_guard_ = ih_->fetch_next_live_leaf(start_page, LatchMode::Shared);
    if (!current_guard_) {
        iid_ = end_;
    } else {
        iid_.page_no = current_guard_->get_page_no();
        // 若 lower 的 slot 已越过首个 live 叶（叶被跳过/长度变化），从 slot 0 重新开始
        if (iid_.page_no != start_page || iid_.slot_no > current_guard_->get_size()) {
            iid_.slot_no = 0;
        }
        // lower 恰好等于该叶的 size（位于叶末尾）：推进到下一个 live 叶
        if (iid_.slot_no == current_guard_->get_size()) {
            page_id_t next_leaf = current_guard_->get_next_leaf();
            current_guard_.reset();
            current_guard_ = ih_->fetch_next_live_leaf(next_leaf, LatchMode::Shared);
            if (!current_guard_) {
                iid_ = end_;
            } else {
                iid_.page_no = current_guard_->get_page_no();
                iid_.slot_no = 0;
            }
        }
    }
}

/**
 * @brief 推进到下一个键值对：槽位自增，叶满则沿右链推进（跳过墓碑/空叶），
 * 到达链表末端时钳制到 end_（保证 is_end() 成立）。
 * 前置防御：guard 状态异常（空/非 Shared/非叶/槽越界）时打印诊断并 abort。
 */
void IxScan::next() {
    // 防御：已到终点直接返回，避免越界推进（配合 is_end() 的精确相等语义）
    if (is_end()) return;
    if (!current_guard_ || current_guard_.latch_mode() != LatchMode::Shared ||
        !current_guard_->is_leaf_page() || iid_.slot_no >= current_guard_->get_size()) {
        ixscan_diag("[IXSCAN-NEXT-BUG]", iid_.page_no, iid_.slot_no, end_.page_no, end_.slot_no,
                    current_guard_ ? current_guard_->get_page_no() : -1,
                    (int)current_guard_.latch_mode(),
                    current_guard_ ? current_guard_->get_size() : -1,
                    current_guard_ ? current_guard_->is_tombstone() : -1,
                    current_guard_ ? current_guard_->is_free_page() : -1,
                    current_guard_ ? current_guard_->is_leaf_page() : -1,
                    current_guard_ ? current_guard_->get_next_leaf() : -1,
                    ih_->file_hdr_->root_page_, ih_->file_hdr_->first_leaf_,
                    ih_->file_hdr_->last_leaf_, ih_->file_hdr_->num_pages_);
        abort();
    }

    // increment slot no
    iid_.slot_no++;
    while (iid_.slot_no >= current_guard_->get_size()) {
        // 当前叶已扫完：沿右链推进到下一叶（跳过墓碑/空叶）
        page_id_t next_leaf = ih_->safe_next_leaf(current_guard_.get());
        if (next_leaf == IX_LEAF_HEADER_PAGE || next_leaf == IX_NO_PAGE) {
            // 到达链表末端：钳制到 end_，保证 is_end() 一定成立
            iid_ = end_;
            return;
        }
        current_guard_.reset();
        current_guard_ = ih_->fetch_node_guard(next_leaf, LatchMode::Shared);
        iid_.slot_no = 0;
        iid_.page_no = next_leaf;
        // 跳过墓碑/空叶
        while (current_guard_->is_tombstone() || current_guard_->get_size() == 0) {
            next_leaf = ih_->safe_next_leaf(current_guard_.get());
            if (next_leaf == IX_LEAF_HEADER_PAGE || next_leaf == IX_NO_PAGE) {
                iid_ = end_;
                return;
            }
            current_guard_.reset();
            current_guard_ = ih_->fetch_node_guard(next_leaf, LatchMode::Shared);
            iid_.page_no = next_leaf;
        }
    }
}

/**
 * @brief 返回当前键值对的堆记录 Rid（即叶内 slot 对应的 rid）。
 * 前置防御：is_end 或 guard 状态异常时打印诊断并 abort。
 */
Rid IxScan::rid() const {
    if (is_end() || !current_guard_ || iid_.slot_no >= current_guard_->get_size()) {
        ixscan_diag("[IXSCAN-RID-BUG]", iid_.page_no, iid_.slot_no, end_.page_no, end_.slot_no,
                    current_guard_ ? current_guard_->get_page_no() : -1,
                    (int)current_guard_.latch_mode(),
                    current_guard_ ? current_guard_->get_size() : -1,
                    current_guard_ ? current_guard_->is_tombstone() : -1,
                    current_guard_ ? current_guard_->is_free_page() : -1,
                    current_guard_ ? current_guard_->is_leaf_page() : -1,
                    current_guard_ ? current_guard_->get_next_leaf() : -1,
                    ih_->file_hdr_->root_page_, ih_->file_hdr_->first_leaf_,
                    ih_->file_hdr_->last_leaf_, ih_->file_hdr_->num_pages_);
        abort();
    }
    return current_guard_->get_rid(iid_.slot_no);
}

/**
 * @brief 读取当前 iid 处的复合索引键（col_tot_len 字节）到 out。
 * 供索引聚合执行器（MIN/COUNT）在不取堆记录的情况下直接使用键值。
 */
void IxScan::current_key(std::string *out) const {
    assert(!is_end());
    assert(current_guard_);
    assert(iid_.slot_no < current_guard_->get_size());
    out->assign(current_guard_->get_key(iid_.slot_no),
                static_cast<size_t>(ih_->file_hdr_->col_tot_len_));
}

// ---------------------------------------------------------------------------
// IxReverseScan：从 upper 前一个元素逆序扫到 lower（含）。用于 ORDER BY 索引列
// DESC 且 LIMIT 下推的查询（如 TPC-C OrderStatus 的 orders 查询按 o_id DESC LIMIT 1），
// 让扫描器直接按索引逆序输出并提前短路，避免"全分区扫描 + 全排序"。
// 与 IxScan 的锁序一致：任一时刻至多持一个叶的 Shared latch。
// ---------------------------------------------------------------------------
/**
 * @brief 以 iid_.page_no 重新 pin 当前叶（Shared latch）。
 * 哨兵/结束态（end_）直接返回（不 pin，避免非法页号）。
 */
void IxReverseScan::pin_current_leaf() {
    if (end_ || iid_.page_no == IX_LEAF_HEADER_PAGE || iid_.page_no == IX_NO_PAGE) {
        return;
    }
    current_guard_ = ih_->fetch_node_guard(iid_.page_no, LatchMode::Shared);
}

/**
 * @brief 计算 from 的前一个元素（逆序意义）到 out。
 * from 为文件尾哨兵时从 last_leaf 末槽开始；from.slot_no>0 则同叶前移；
 * 否则沿 prev_leaf 链回跳（跳过墓碑/空叶）。单锁纪律：先读 prev 指针并
 * reset 释放当前叶锁，再 fetch prev 叶，任一时刻至多持一个叶的 Shared latch。
 * @return false 表示已越过链表头（无前驱）
 */
bool IxReverseScan::move_prev_from(const Iid &from, Iid *out) {
    if (from.page_no == IX_LEAF_HEADER_PAGE || from.page_no == IX_NO_PAGE) {
        // 范围终点是文件尾哨兵（leaf_end）：从 last_leaf 的最后 slot 开始
        std::shared_lock<std::shared_mutex> lock(ih_->root_latch_);
        page_id_t last = ih_->file_hdr_->last_leaf_;
        if (last == IX_LEAF_HEADER_PAGE || last == IX_NO_PAGE) {
            return false;
        }
        IxNodeHandleGuard node = ih_->fetch_node_guard(last, LatchMode::Shared);
        // 跳过墓碑/空叶：沿 prev_leaf 链回跳
        while (node && (node->is_tombstone() || node->get_size() == 0)) {
            page_id_t pp = node->get_prev_leaf();
            if (pp == IX_LEAF_HEADER_PAGE || pp == IX_NO_PAGE) {
                return false;
            }
            node.reset();
            node = ih_->fetch_node_guard(pp, LatchMode::Shared);
        }
        if (!node || !node->is_leaf_page() || node->get_size() == 0) {
            return false;
        }
        *out = {node->get_page_no(), node->get_size() - 1};
        return true;
    }

    IxNodeHandleGuard node = ih_->fetch_node_guard(from.page_no, LatchMode::Shared);
    if (!node || !node->is_leaf_page()) {
        return false;
    }
    if (from.slot_no > 0) {
        *out = {from.page_no, from.slot_no - 1};
        return true;
    }
    // slot 0：沿 prev_leaf 链回跳到上一个 live 叶的最后 slot。
    // 单锁纪律：先从当前叶读出 prev_page，reset 释放其 latch+pin 后再 fetch prev，
    // 任一时刻至多持一个叶的 Shared latch（与 IxScan 一致）。否则逆序 reader
    // "持叶 A shared 取 prev(A) shared" 与写路径 split "持叶 X exclusive 取
    // right(X) exclusive"（更新右邻 prev 指针）成环死锁。
    page_id_t prev_page = node->get_prev_leaf();
    node.reset();
    if (prev_page == IX_LEAF_HEADER_PAGE || prev_page == IX_NO_PAGE) {
        return false;
    }
    IxNodeHandleGuard prev = ih_->fetch_node_guard(prev_page, LatchMode::Shared);
    while (prev && (prev->is_tombstone() || prev->get_size() == 0)) {
        page_id_t pp = prev->get_prev_leaf();
        if (pp == IX_LEAF_HEADER_PAGE || pp == IX_NO_PAGE) {
            return false;
        }
        prev.reset();
        prev = ih_->fetch_node_guard(pp, LatchMode::Shared);
    }
    if (!prev || !prev->is_leaf_page() || prev->get_size() == 0) {
        return false;
    }
    *out = {prev->get_page_no(), prev->get_size() - 1};
    return true;
}

/**
 * @brief 构造 IxReverseScan：范围 [lower, upper) 逆序。从 upper 的前驱定位起始
 * Iid，pin 起始叶；起点落在墓碑/空叶时沿 prev 链回跳到 live 叶（单锁纪律）。
 * 空范围（lower == upper）直接置 end_。
 */
IxReverseScan::IxReverseScan(const IxIndexHandle *ih, const Iid &lower, const Iid &upper, BufferPoolManager *bpm)
    : ih_(ih), begin_(lower) {
    (void)bpm;
    if (lower == upper) {
        end_ = true;  // 空范围
        return;
    }
    if (!move_prev_from(upper, &iid_)) {
        end_ = true;
        return;
    }
    pin_current_leaf();
    // 起点落在墓碑/空叶：沿 prev 链回跳到 live 叶（单锁纪律：先释放当前叶锁再取前驱）
    while (!end_ && current_guard_ &&
           (current_guard_->is_tombstone() || current_guard_->get_size() == 0)) {
        current_guard_.reset();
        Iid next;
        if (!move_prev_from(iid_, &next)) {
            end_ = true;
            return;
        }
        iid_ = next;
        pin_current_leaf();
    }
    if (!end_ && (!current_guard_ || !current_guard_->is_leaf_page())) {
        end_ = true;
    }
}

/**
 * @brief 推进到前一个键值对：同叶槽位自减；槽 0 则先释放当前叶锁，
 * 沿 prev_leaf 链回跳到上一个 live 叶的末槽（跳过墓碑/空叶）。
 * 到达 begin_ 或链表头时置 end_ 并释放 guard。
 */
void IxReverseScan::next() {
    if (end_) return;
    if (iid_ == begin_) {
        end_ = true;
        current_guard_.reset();
        return;
    }
    // 防御：guard 状态异常时重新 pin
    if (!current_guard_ || current_guard_.latch_mode() != LatchMode::Shared ||
        !current_guard_->is_leaf_page() || iid_.slot_no >= current_guard_->get_size()) {
        pin_current_leaf();
    }
    if (!current_guard_) {
        end_ = true;
        return;
    }
    if (iid_.slot_no > 0) {
        iid_.slot_no--;
        return;
    }
    // 跨叶：单锁纪律，先释放当前叶锁再取上一个 live 叶的最后 slot
    current_guard_.reset();
    Iid next;
    if (!move_prev_from(iid_, &next)) {
        end_ = true;
        return;
    }
    iid_ = next;
    pin_current_leaf();
    // 跳过墓碑/空叶（每次 move_prev_from 前已释放当前叶锁）
    while (!end_ && current_guard_ &&
           (current_guard_->is_tombstone() || current_guard_->get_size() == 0)) {
        current_guard_.reset();
        Iid n2;
        if (!move_prev_from(iid_, &n2)) {
            end_ = true;
            return;
        }
        iid_ = n2;
        pin_current_leaf();
    }
}

/**
 * @brief 返回当前键值对的堆记录 Rid。
 * 结束态或 guard 异常（空/槽越界）时抛 IndexEntryNotFoundError。
 */
Rid IxReverseScan::rid() const {
    if (end_ || !current_guard_ || iid_.slot_no >= current_guard_->get_size()) {
        throw IndexEntryNotFoundError();
    }
    return current_guard_->get_rid(iid_.slot_no);
}
