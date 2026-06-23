/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#include "ix_index_handle.h"
#include "ix_scan.h"

#include <shared_mutex>

int IxNodeHandle::lower_bound(const char *target) const {
    int l = 0, r = page_hdr->num_key;
    while (l < r) {
        int mid = (l + r) >> 1;
        int cmp = ix_compare(target, get_key(mid), file_hdr->col_types_, file_hdr->col_lens_);
        if (cmp <= 0) {
            r = mid;
        } else {
            l = mid + 1;
        }
    }
    return l;
}

int IxNodeHandle::upper_bound(const char *target) const {
    int l = 1, r = page_hdr->num_key;
    while (l < r) {
        int mid = (l + r) >> 1;
        int cmp = ix_compare(target, get_key(mid), file_hdr->col_types_, file_hdr->col_lens_);
        if (cmp < 0) {
            r = mid;
        } else {
            l = mid + 1;
        }
    }
    return r;
}

// 在节点中插入n个键值对，从pos位置开始
void IxNodeHandle::insert_pairs(int pos, const char *key, const Rid *rid, int n) {
    // 从pos开始，将所有现有元素后移n个位置
    int move_count = page_hdr->num_key - pos;
    if (move_count > 0) {
        memmove(get_key(pos + n), get_key(pos), move_count * file_hdr->col_tot_len_);
        memmove(get_rid(pos + n), get_rid(pos), move_count * sizeof(Rid));
    }
    // 插入新元素
    for (int i = 0; i < n; i++) {
        memcpy(get_key(pos + i), key + i * file_hdr->col_tot_len_, file_hdr->col_tot_len_);
        get_rid(pos + i)[0] = rid[i];
    }
    page_hdr->num_key += n;
}

// 删除pos位置的键值对
void IxNodeHandle::erase_pair(int pos) {
    int move_count = page_hdr->num_key - pos - 1;
    if (move_count > 0) {
        memmove(get_key(pos), get_key(pos + 1), move_count * file_hdr->col_tot_len_);
        memmove(get_rid(pos), get_rid(pos + 1), move_count * sizeof(Rid));
    }
    page_hdr->num_key--;
}

// 在内部节点中查找key应去的子节点
page_id_t IxNodeHandle::internal_lookup(const char *key) {
    int pos = upper_bound(key);
    // 如果pos==0，说明key比所有key都小，去第0个子节点
    return value_at(pos);
}

// 在叶子节点中查找key
bool IxNodeHandle::leaf_lookup(const char *key, Rid **value) {
    int pos = lower_bound(key);
    if (pos < page_hdr->num_key && ix_compare(key, get_key(pos), file_hdr->col_types_, file_hdr->col_lens_) == 0) {
        *value = get_rid(pos);
        return true;
    }
    return false;
}

// 插入键值对，返回新的大小（如果key已存在则返回旧大小）
int IxNodeHandle::insert(const char *key, const Rid &value) {
    int pos = lower_bound(key);
    // 检查是否重复（唯一索引）
    if (pos < page_hdr->num_key && ix_compare(key, get_key(pos), file_hdr->col_types_, file_hdr->col_lens_) == 0) {
        return page_hdr->num_key;  // 返回旧大小，表示未插入
    }
    insert_pair(pos, key, value);
    return page_hdr->num_key;
}

// 删除键值对，返回新的大小
int IxNodeHandle::remove(const char *key) {
    int pos = lower_bound(key);
    if (pos < page_hdr->num_key && ix_compare(key, get_key(pos), file_hdr->col_types_, file_hdr->col_lens_) == 0) {
        erase_pair(pos);
    }
    return page_hdr->num_key;
}

// ============= IxIndexHandle 实现 =============

IxIndexHandle::IxIndexHandle(DiskManager *disk_manager, BufferPoolManager *buffer_pool_manager, int fd)
    : disk_manager_(disk_manager), buffer_pool_manager_(buffer_pool_manager), fd_(fd) {
    // 读取文件头
    Page *page = buffer_pool_manager_->fetch_page(PageId{fd, IX_FILE_HDR_PAGE});
    file_hdr_ = reinterpret_cast<IxFileHdr *>(page->get_data());
}

// 查找包含key的叶子节点（并发控制：读操作用共享锁，写操作用排他锁）
std::pair<IxNodeHandle *, bool> IxIndexHandle::find_leaf_page(const char *key, Operation operation,
                                                            Transaction *transaction, bool find_first) {
    if (operation == Operation::FIND) {
        root_latch_.lock_shared();
    } else {
        root_latch_.lock();
    }

    IxNodeHandle *node = fetch_node(file_hdr_->root_page_);

    while (!node->is_leaf_page()) {
        page_id_t child_page_no;
        if (find_first) {
            child_page_no = node->value_at(0);
        } else {
            child_page_no = node->internal_lookup(key);
        }

        IxNodeHandle *child = fetch_node(child_page_no);
        buffer_pool_manager_->unpin_page(node->get_page_id(), false);
        delete node;
        node = child;
    }

    return {node, true};
}

bool IxIndexHandle::get_value(const char *key, std::vector<Rid> *result, Transaction *transaction) {
    auto [leaf_node, locked] = find_leaf_page(key, Operation::FIND, transaction, false);
    Rid *rid;
    if (leaf_node->leaf_lookup(key, &rid)) {
        result->emplace_back(*rid);
        buffer_pool_manager_->unpin_page(leaf_node->get_page_id(), false);
        delete leaf_node;
        root_latch_.unlock_shared();
        return true;
    }
    buffer_pool_manager_->unpin_page(leaf_node->get_page_id(), false);
    delete leaf_node;
    root_latch_.unlock_shared();
    return false;
}

page_id_t IxIndexHandle::insert_entry(const char *key, const Rid &value, Transaction *transaction) {
    auto [leaf_node, locked] = find_leaf_page(key, Operation::INSERT, transaction, false);

    int old_size = leaf_node->get_size();
    int new_size = leaf_node->insert(key, value);
    if (new_size == old_size) {
        buffer_pool_manager_->unpin_page(leaf_node->get_page_id(), false);
        delete leaf_node;
        root_latch_.unlock();
        return IX_NO_PAGE;
    }

    page_id_t ret = leaf_node->get_page_no();

    if (leaf_node->get_size() >= leaf_node->get_max_size()) {
        IxNodeHandle *new_node = split(leaf_node);
        if (leaf_node->get_page_no() == file_hdr_->last_leaf_) {
            file_hdr_->last_leaf_ = new_node->get_page_no();
        }
        insert_into_parent(leaf_node, new_node->get_key(0), new_node, transaction);
        if (ix_compare(key, new_node->get_key(0), file_hdr_->col_types_, file_hdr_->col_lens_) >= 0) {
            ret = new_node->get_page_no();
        }
        buffer_pool_manager_->unpin_page(new_node->get_page_id(), true);
        delete new_node;
    }

    buffer_pool_manager_->unpin_page(leaf_node->get_page_id(), true);
    delete leaf_node;
    root_latch_.unlock();
    return ret;
}

bool IxIndexHandle::delete_entry(const char *key, Transaction *transaction) {
    auto [leaf_node, locked] = find_leaf_page(key, Operation::DELETE, transaction, false);

    int old_size = leaf_node->get_size();
    int new_size = leaf_node->remove(key);
    if (new_size == old_size) {
        buffer_pool_manager_->unpin_page(leaf_node->get_page_id(), false);
        delete leaf_node;
        root_latch_.unlock();
        return false;
    }

    bool is_delete = coalesce_or_redistribute(leaf_node, transaction, &locked);

    buffer_pool_manager_->unpin_page(leaf_node->get_page_id(), true);
    delete leaf_node;
    if (locked) root_latch_.unlock();
    return true;
}

IxNodeHandle *IxIndexHandle::split(IxNodeHandle *node) {
    IxNodeHandle *new_node = create_node();
    int split_point = node->get_min_size();
    new_node->page_hdr->num_key = 0;
    new_node->page_hdr->is_leaf = node->is_leaf_page();
    new_node->page_hdr->parent = node->get_parent_page_no();

    if (node->is_leaf_page()) {
        new_node->set_prev_leaf(node->get_page_no());
        new_node->set_next_leaf(node->get_next_leaf());
        if (node->get_next_leaf() != IX_NO_PAGE) {
            IxNodeHandle *next_leaf = fetch_node(node->get_next_leaf());
            next_leaf->set_prev_leaf(new_node->get_page_no());
            buffer_pool_manager_->unpin_page(next_leaf->get_page_id(), true);
            delete next_leaf;
        }
        node->set_next_leaf(new_node->get_page_no());
    }

    int copy_count = node->get_size() - split_point;
    new_node->insert_pairs(0, node->get_key(split_point), node->get_rid(split_point), copy_count);
    node->set_size(split_point);

    return new_node;
}

void IxIndexHandle::insert_into_parent(IxNodeHandle *old_node, const char *key, IxNodeHandle *new_node,
                                     Transaction *transaction) {
    if (old_node->is_root_page()) {
        IxNodeHandle *new_root = create_node();
        new_root->page_hdr->parent = IX_NO_PAGE;
        new_root->page_hdr->num_key = 0;
        new_root->page_hdr->is_leaf = false;
        new_root->page_hdr->prev_leaf = IX_NO_PAGE;
        new_root->page_hdr->next_leaf = IX_NO_PAGE;
        new_root->insert_pair(0, old_node->get_key(0), {old_node->get_page_no(), -1});
        new_root->insert_pair(1, key, {new_node->get_page_no(), -1});
        old_node->set_parent_page_no(new_root->get_page_no());
        new_node->set_parent_page_no(new_root->get_page_no());
        file_hdr_->root_page_ = new_root->get_page_no();
        buffer_pool_manager_->unpin_page(new_root->get_page_id(), true);
        delete new_root;
    } else {
        IxNodeHandle *parent = fetch_node(old_node->get_parent_page_no());
        int index = parent->find_child(old_node);
        parent->insert_pair(index + 1, key, {new_node->get_page_no(), -1});
        if (parent->get_size() >= parent->get_max_size()) {
            IxNodeHandle *new_parent = split(parent);
            insert_into_parent(parent, new_parent->get_key(0), new_parent, transaction);
            buffer_pool_manager_->unpin_page(new_parent->get_page_id(), true);
            delete new_parent;
        }
        buffer_pool_manager_->unpin_page(parent->get_page_id(), true);
        delete parent;
    }
}

bool IxIndexHandle::coalesce_or_redistribute(IxNodeHandle *node, Transaction *transaction, bool *root_is_latched) {
    if (node->is_root_page()) {
        return adjust_root(node);
    }
    if (node->get_size() >= node->get_min_size()) {
        return false;
    }

    IxNodeHandle *parent = fetch_node(node->get_parent_page_no());
    int index = parent->find_child(node);
    int neighbor_index = (index == 0) ? 1 : index - 1;
    IxNodeHandle *neighbor = fetch_node(parent->value_at(neighbor_index));

    if (node->get_size() + neighbor->get_size() >= node->get_min_size() * 2) {
        redistribute(neighbor, node, parent, index);
        buffer_pool_manager_->unpin_page(parent->get_page_id(), true);
        buffer_pool_manager_->unpin_page(neighbor->get_page_id(), true);
        delete parent;
        delete neighbor;
        return false;
    } else {
        bool result = coalesce(&neighbor, &node, &parent, index, transaction, root_is_latched);
        buffer_pool_manager_->unpin_page(parent->get_page_id(), true);
        buffer_pool_manager_->unpin_page(neighbor->get_page_id(), true);
        delete parent;
        delete neighbor;
        return result;
    }
}

bool IxIndexHandle::adjust_root(IxNodeHandle *old_root_node) {
    if (old_root_node->is_leaf_page() && old_root_node->get_size() == 0) {
        file_hdr_->root_page_ = IX_INIT_ROOT_PAGE;
        return false;
    }
    if (!old_root_node->is_leaf_page() && old_root_node->get_size() == 1) {
        page_id_t child_page_no = old_root_node->remove_and_return_only_child();
        file_hdr_->root_page_ = child_page_no;
        IxNodeHandle *new_root = fetch_node(child_page_no);
        new_root->set_parent_page_no(IX_NO_PAGE);
        buffer_pool_manager_->unpin_page(new_root->get_page_id(), true);
        delete new_root;
        release_node_handle(*old_root_node);
        return true;
    }
    return false;
}

void IxIndexHandle::redistribute(IxNodeHandle *neighbor_node, IxNodeHandle *node, IxNodeHandle *parent, int index) {
    if (index == 0) {
        node->insert_pair(node->get_size(), neighbor_node->get_key(0), *neighbor_node->get_rid(0));
        neighbor_node->erase_pair(0);
        parent->set_key(index + 1, neighbor_node->get_key(0));
        if (!node->is_leaf_page()) {
            maintain_child(node, node->get_size() - 1);
        }
    } else {
        int last_idx = neighbor_node->get_size() - 1;
        node->insert_pair(0, neighbor_node->get_key(last_idx), *neighbor_node->get_rid(last_idx));
        neighbor_node->erase_pair(last_idx);
        parent->set_key(index, node->get_key(0));
        if (!node->is_leaf_page()) {
            maintain_child(node, 0);
        }
    }
}

bool IxIndexHandle::coalesce(IxNodeHandle **neighbor_node, IxNodeHandle **node, IxNodeHandle **parent, int index,
                             Transaction *transaction, bool *root_is_latched) {
    if (index == 0) {
        std::swap(neighbor_node, node);
        ++index;
    }
    IxNodeHandle *left = *neighbor_node;
    IxNodeHandle *right = *node;
    int prev_size = left->get_size();
    left->insert_pairs(prev_size, right->keys, right->rids, right->get_size());
    if (!right->is_leaf_page()) {
        for (int i = prev_size; i < left->get_size(); ++i) {
            maintain_child(left, i);
        }
    }
    // 维护叶子链表
    if (right->is_leaf_page()) {
        if (right->get_page_no() == file_hdr_->last_leaf_) {
            file_hdr_->last_leaf_ = left->get_page_no();
        }
        left->set_next_leaf(right->get_next_leaf());
        if (right->get_next_leaf() != IX_NO_PAGE) {
            IxNodeHandle *next_leaf = fetch_node(right->get_next_leaf());
            next_leaf->set_prev_leaf(left->get_page_no());
            buffer_pool_manager_->unpin_page(next_leaf->get_page_id(), true);
            delete next_leaf;
        }
    }
    erase_leaf(right);
    // 从父节点删除右子节点
    parent[0]->erase_pair(index);
    // 递归处理父节点
    buffer_pool_manager_->unpin_page(parent[0]->get_page_id(), true);
    buffer_pool_manager_->unpin_page(right->get_page_id(), true);
    bool result = coalesce_or_redistribute(*parent, transaction, root_is_latched);
    return result;
}

Iid IxIndexHandle::lower_bound(const char *key) {
    auto [leaf_node, locked] = find_leaf_page(key, Operation::FIND, nullptr, false);
    int pos = leaf_node->lower_bound(key);

    Iid iid;
    if (pos == leaf_node->get_size()) {
        if (leaf_node->get_page_no() == file_hdr_->last_leaf_) {
            iid = {leaf_node->get_page_no(), pos};
        } else {
            iid = {leaf_node->get_next_leaf(), 0};
        }
    } else {
        iid = {leaf_node->get_page_no(), pos};
    }

    buffer_pool_manager_->unpin_page(leaf_node->get_page_id(), false);
    delete leaf_node;
    root_latch_.unlock_shared();
    return iid;
}

Iid IxIndexHandle::upper_bound(const char *key) {
    auto [leaf_node, locked] = find_leaf_page(key, Operation::FIND, nullptr, false);

    int l = 0, r = leaf_node->get_size();
    while (l < r) {
        int mid = (l + r) >> 1;
        int cmp = ix_compare(key, leaf_node->get_key(mid), file_hdr_->col_types_, file_hdr_->col_lens_);
        if (cmp < 0) {
            r = mid;
        } else {
            l = mid + 1;
        }
    }
    int pos = l;

    Iid iid;
    if (pos == leaf_node->get_size()) {
        if (leaf_node->get_page_no() == file_hdr_->last_leaf_) {
            iid = {leaf_node->get_page_no(), pos};
        } else {
            iid = {leaf_node->get_next_leaf(), 0};
        }
    } else {
        iid = {leaf_node->get_page_no(), pos};
    }

    buffer_pool_manager_->unpin_page(leaf_node->get_page_id(), false);
    delete leaf_node;
    root_latch_.unlock_shared();
    return iid;
}

Iid IxIndexHandle::leaf_end() const {
    std::shared_lock<std::shared_mutex> guard(root_latch_);
    IxNodeHandle *node = fetch_node(file_hdr_->last_leaf_);
    Iid iid = {.page_no = file_hdr_->last_leaf_, .slot_no = node->get_size()};
    buffer_pool_manager_->unpin_page(node->get_page_id(), false);
    delete node;
    return iid;
}

Iid IxIndexHandle::leaf_begin() const {
    Iid iid = {.page_no = file_hdr_->first_leaf_, .slot_no = 0};
    return iid;
}

IxNodeHandle *IxIndexHandle::fetch_node(int page_no) const {
    Page *page = buffer_pool_manager_->fetch_page(PageId{fd_, page_no});
    IxNodeHandle *node = new IxNodeHandle(file_hdr_, page);
    return node;
}

IxNodeHandle *IxIndexHandle::create_node() {
    PageId page_id = {.fd = fd_, .page_no = INVALID_PAGE_ID};
    Page *page = buffer_pool_manager_->new_page(&page_id);
    IxNodeHandle *node = new IxNodeHandle(file_hdr_, page);
    return node;
}

void IxIndexHandle::maintain_parent(IxNodeHandle *node) {
    maintain_child(node, 0);
}

void IxIndexHandle::erase_leaf(IxNodeHandle *leaf) {
    if (leaf->get_page_no() == file_hdr_->first_leaf_) {
        file_hdr_->first_leaf_ = leaf->get_next_leaf();
    }
    // 清理前后叶子节点的指针
    IxNodeHandle *prev = nullptr;
    if (leaf->get_prev_leaf() != IX_NO_PAGE) {
        prev = fetch_node(leaf->get_prev_leaf());
        prev->set_next_leaf(leaf->get_next_leaf());
        buffer_pool_manager_->unpin_page(prev->get_page_id(), true);
        delete prev;
    }
    IxNodeHandle *next = nullptr;
    if (leaf->get_next_leaf() != IX_NO_PAGE) {
        next = fetch_node(leaf->get_next_leaf());
        next->set_prev_leaf(leaf->get_prev_leaf());
        buffer_pool_manager_->unpin_page(next->get_page_id(), true);
        delete next;
    }
    // 释放页面
    release_node_handle(*leaf);
    buffer_pool_manager_->delete_page(leaf->get_page_id());
}

void IxIndexHandle::release_node_handle(IxNodeHandle &node) {
    // B+树节点页面的资源释放，目前没有额外的操作
}

void IxIndexHandle::maintain_child(IxNodeHandle *node, int child_idx) {
    IxNodeHandle *child = fetch_node(node->get_rid(child_idx)->page_no);
    child->set_parent_page_no(node->get_page_no());
    buffer_pool_manager_->unpin_page(child->get_page_id(), true);
    delete child;
}

Rid IxIndexHandle::get_rid(const Iid &iid) const {
    IxNodeHandle *node = fetch_node(iid.page_no);
    if (iid.slot_no >= node->get_size()) {
        buffer_pool_manager_->unpin_page(node->get_page_id(), false);
        delete node;
        throw IndexEntryNotFoundError();
    }
    Rid result = *node->get_rid(iid.slot_no);
    buffer_pool_manager_->unpin_page(node->get_page_id(), false);
    delete node;
    return result;
}
