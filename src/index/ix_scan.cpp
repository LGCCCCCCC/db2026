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

/**
 * @brief 
 * @todo 加上读锁（需要使用缓冲池得到page）
 */
void IxScan::next() {
    if (is_end()) return;
    std::lock_guard<std::recursive_mutex> guard(ih_->root_latch_);
    IxNodeHandle *node = ih_->fetch_node(iid_.page_no);
    assert(node->is_leaf_page());
    // increment slot no
    iid_.slot_no++;
    // 用 >= 而非 ==：即使当前 slot_no 因空区间/反向区间起点已经越过 size，
    // 也能进入翻页逻辑，而不是永远卡在同一个叶子上无限 ++。
    while (iid_.slot_no >= node->get_size()) {
        if (iid_.page_no == ih_->file_hdr_->last_leaf_) {
            // 已到最后一个叶子的末尾：强制对齐 end_，保证 is_end() 必然成立，
            // 避免空区间/反向区间导致 iid_ 永远追不上 end_ 而死循环。
            iid_ = end_;
            ih_->buffer_pool_manager_->unpin_page(node->get_page_id(), false);
            delete node;
            return;
        }
        // 前往下一个叶子
        page_id_t next_leaf = node->get_next_leaf();
        iid_.slot_no = 0;
        iid_.page_no = next_leaf;
        ih_->buffer_pool_manager_->unpin_page(node->get_page_id(), false);
        delete node;
        if (next_leaf == IX_LEAF_HEADER_PAGE || next_leaf == IX_NO_PAGE) {
            // 链表尽头哨兵：同样强制对齐 end_
            iid_ = end_;
            return;
        }
        node = ih_->fetch_node(iid_.page_no);
        // 若已经到达 end_ 所在页且 slot 也已到位，循环条件会自然退出
        if (iid_.page_no == end_.page_no && iid_.slot_no >= end_.slot_no) {
            break;
        }
    }
    ih_->buffer_pool_manager_->unpin_page(node->get_page_id(), false);
    delete node;
}

Rid IxScan::rid() const {
    std::lock_guard<std::recursive_mutex> guard(ih_->root_latch_);
    return ih_->get_rid(iid_);
}