/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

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

void IxScan::current_key(std::string *out) const {
    assert(!is_end());
    assert(current_guard_);
    assert(iid_.slot_no < current_guard_->get_size());
    out->assign(current_guard_->get_key(iid_.slot_no),
                static_cast<size_t>(ih_->file_hdr_->col_tot_len_));
}
