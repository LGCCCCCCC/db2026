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

/**
 * @brief
 * @todo 加上读锁（需要使用缓冲池得到page）
 */
void IxScan::pin_current() const {
    if (is_end()) {
        return;
    }
    if (node_ != nullptr && node_->get_page_no() == iid_.page_no) {
        return;
    }
    release_current();
    node_ = ih_->fetch_node(iid_.page_no);
    assert(node_->is_leaf_page());
}

void IxScan::release_current() const {
    if (node_ == nullptr) {
        return;
    }
    bpm_->unpin_page(node_->get_page_id(), false);
    delete node_;
    node_ = nullptr;
}

IxScan::~IxScan() {
    release_current();
}

void IxScan::next() {
    assert(!is_end());
    pin_current();
    assert(iid_.slot_no < node_->get_size());
    // increment slot no
    iid_.slot_no++;
    if (iid_.page_no != ih_->file_hdr_->last_leaf_ && iid_.slot_no == node_->get_size()) {
        // go to next leaf
        page_id_t next_leaf = node_->get_next_leaf();
        release_current();
        iid_.slot_no = 0;
        iid_.page_no = next_leaf;
    } else if (is_end()) {
        release_current();
    }
}

Rid IxScan::rid() const {
    pin_current();
    if (node_ == nullptr || iid_.slot_no >= node_->get_size()) {
        throw IndexEntryNotFoundError();
    }
    return *node_->get_rid(iid_.slot_no);
}

IxReverseScan::IxReverseScan(const IxIndexHandle *ih, const Iid &begin, const Iid &end, BufferPoolManager *bpm)
    : ih_(ih), begin_(begin), bpm_(bpm) {
    if (end == begin || !move_prev_from(end, &iid_)) {
        end_ = true;
    }
}

void IxReverseScan::pin_current() const {
    if (is_end()) {
        return;
    }
    if (node_ != nullptr && node_->get_page_no() == iid_.page_no) {
        return;
    }
    release_current();
    node_ = ih_->fetch_node(iid_.page_no);
    assert(node_->is_leaf_page());
}

void IxReverseScan::release_current() const {
    if (node_ == nullptr) {
        return;
    }
    bpm_->unpin_page(node_->get_page_id(), false);
    delete node_;
    node_ = nullptr;
}

IxReverseScan::~IxReverseScan() {
    release_current();
}

bool IxReverseScan::move_prev_from(Iid from, Iid *out) const {
    IxNodeHandle *node = ih_->fetch_node(from.page_no);
    assert(node->is_leaf_page());
    if (from.slot_no > 0) {
        *out = {from.page_no, from.slot_no - 1};
        bpm_->unpin_page(node->get_page_id(), false);
        delete node;
        return true;
    }

    page_id_t prev_page = node->get_prev_leaf();
    bpm_->unpin_page(node->get_page_id(), false);
    delete node;
    if (prev_page == IX_LEAF_HEADER_PAGE) {
        return false;
    }

    IxNodeHandle *prev = ih_->fetch_node(prev_page);
    if (prev->get_size() == 0) {
        bpm_->unpin_page(prev->get_page_id(), false);
        delete prev;
        return false;
    }
    *out = {prev_page, prev->get_size() - 1};
    bpm_->unpin_page(prev->get_page_id(), false);
    delete prev;
    return true;
}

void IxReverseScan::next() {
    assert(!is_end());
    if (iid_ == begin_) {
        end_ = true;
        release_current();
        return;
    }

    pin_current();
    if (iid_.slot_no > 0) {
        iid_.slot_no--;
        return;
    }

    page_id_t prev_page = node_->get_prev_leaf();
    release_current();
    if (prev_page == IX_LEAF_HEADER_PAGE) {
        end_ = true;
        return;
    }

    node_ = ih_->fetch_node(prev_page);
    if (node_->get_size() == 0) {
        release_current();
        end_ = true;
        return;
    }
    iid_ = {prev_page, node_->get_size() - 1};
}

Rid IxReverseScan::rid() const {
    pin_current();
    if (node_ == nullptr || iid_.slot_no >= node_->get_size()) {
        throw IndexEntryNotFoundError();
    }
    return *node_->get_rid(iid_.slot_no);
}
