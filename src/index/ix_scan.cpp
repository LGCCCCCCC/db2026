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
    // 防御：已到终点直接返回，避免越界推进。
    if (is_end()) return;
    std::lock_guard<std::recursive_mutex> guard(ih_->root_latch_);
    IxNodeHandle *node = ih_->fetch_node(iid_.page_no);
    // increment slot no
    iid_.slot_no++;
    if (iid_.page_no != ih_->file_hdr_->last_leaf_ && iid_.slot_no >= node->get_size()) {
        // go to next leaf
        iid_.slot_no = 0;
        iid_.page_no = node->get_next_leaf();
    } else if (iid_.page_no == ih_->file_hdr_->last_leaf_ && iid_.slot_no >= node->get_size()) {
        // 到达最后一个叶子的末尾：钳制到 end_，保证 is_end() 一定成立。
        //
        // 关键修复：is_end() 用精确相等 iid_ == end_ 判断。若扫描范围为空/反向
        // （lower_ 在遍历序上落在 end_ 之后，例如范围谓词无匹配行），iid_ 会一路
        // 向后推进，永远追不上位于其“身后”的 end_。此前 next() 在最后一个叶子上
        // 不做任何钳制，slot_no 会越过 get_size() 后无限自增，导致 is_end() 永不
        // 成立 —— 调用方 load_pending_index() 的 while(!scan_->is_end()) 陷入死循环，
        // 持有全局执行锁 g_execute_mutex 不放，使所有连接线程冻结（进程存活但无响应）。
        // 到达最后叶子末尾即代表已扫完全部可达位置，强制钳到 end_ 终止扫描；
        // 空范围内被途径的行均不满足谓词，会被上层 cmp_conds 过滤，不影响正确性。
        iid_ = end_;
    }
    ih_->buffer_pool_manager_->unpin_page(node->get_page_id(), false);
    delete node;
}

Rid IxScan::rid() const {
    std::lock_guard<std::recursive_mutex> guard(ih_->root_latch_);
    return ih_->get_rid(iid_);
}

void IxScan::current_key(std::string *out) const {
    std::lock_guard<std::recursive_mutex> guard(ih_->root_latch_);
    IxNodeHandle *node = ih_->fetch_node(iid_.page_no);
    out->assign(node->get_key(iid_.slot_no), ih_->file_hdr_->col_tot_len_);
    ih_->buffer_pool_manager_->unpin_page(node->get_page_id(), false);
    delete node;
}