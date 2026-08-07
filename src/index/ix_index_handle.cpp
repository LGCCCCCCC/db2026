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

#include <algorithm>
#include <cstring>
#include <mutex>
#include <shared_mutex>

#include "ix_scan.h"

/**
 * @brief 在当前node中查找第一个>=target的key_idx
 *
 * @return key_idx，范围为[0,num_key)，如果返回的key_idx=num_key，则表示target大于最后一个key
 * @note 返回key index（同时也是rid index），作为slot no
 */
int IxNodeHandle::lower_bound(const char *target) const {
    int left = 0;
    int right = page_hdr->num_key;
    while (left < right) {
        int mid = (left + right) / 2;
        if (ix_compare(get_key(mid), target, file_hdr->col_types_, file_hdr->col_lens_) < 0) {
            left = mid + 1;
        } else {
            right = mid;
        }
    }
    return left;
}

/**
 * @brief 在当前node中查找第一个>target的key_idx
 *
 * @return key_idx，范围为[1,num_key)，如果返回的key_idx=num_key，则表示target大于等于最后一个key
 * @note 注意此处的范围从1开始
 */
int IxNodeHandle::upper_bound(const char *target) const {
    int left = 0;
    int right = page_hdr->num_key;
    while (left < right) {
        int mid = (left + right) / 2;
        if (ix_compare(get_key(mid), target, file_hdr->col_types_, file_hdr->col_lens_) <= 0) {
            left = mid + 1;
        } else {
            right = mid;
        }
    }
    return left;
}

/**
 * @brief 用于叶子结点根据key来查找该结点中的键值对
 * 值value作为传出参数，函数返回是否查找成功
 *
 * @param key 目标key
 * @param[out] value 传出参数，目标key对应的Rid
 * @return 目标key是否存在
 */
bool IxNodeHandle::leaf_lookup(const char *key, Rid **value) {
    int pos = lower_bound(key);
    if (pos < get_size() && ix_compare(get_key(pos), key, file_hdr->col_types_, file_hdr->col_lens_) == 0) {
        *value = get_rid(pos);
        return true;
    }
    return false;
}

/**
 * 用于内部结点（非叶子节点）查找目标key所在的孩子结点（子树）
 * @param key 目标key
 * @return page_id_t 目标key所在的孩子节点（子树）的存储页面编号
 */
page_id_t IxNodeHandle::internal_lookup(const char *key) {
    int pos = lower_bound(key);
    if (pos < get_size() && ix_compare(get_key(pos), key, file_hdr->col_types_, file_hdr->col_lens_) == 0) {
        return value_at(pos);
    }
    pos--;
    if (pos < 0) {
        pos = 0;
    }
    return value_at(pos);
}

/**
 * @brief 在指定位置插入n个连续的键值对
 * 将key的前n位插入到原来keys中的pos位置；将rid的前n位插入到原来rids中的pos位置
 *
 * @param pos 要插入键值对的位置
 * @param (key, rid) 连续键值对的起始地址，也就是第一个键值对，可以通过(key, rid)来获取n个键值对
 * @param n 键值对数量
 * @note [0,pos)           [pos,num_key)
 *                            key_slot
 *                            /      \
 *                           /        \
 *       [0,pos)     [pos,pos+n)   [pos+n,num_key+n)
 *                      key           key_slot
 */
void IxNodeHandle::insert_pairs(int pos, const char *key, const Rid *rid, int n) {
    assert(pos >= 0 && pos <= get_size());
    int move_num = get_size() - pos;
    if (move_num > 0) {
        memmove(get_key(pos + n), get_key(pos), move_num * file_hdr->col_tot_len_);
        memmove(get_rid(pos + n), get_rid(pos), move_num * sizeof(Rid));
    }
    memcpy(get_key(pos), key, n * file_hdr->col_tot_len_);
    memcpy(get_rid(pos), rid, n * sizeof(Rid));
    set_size(get_size() + n);
}

/**
 * @brief 用于在结点中插入单个键值对。
 * 函数返回插入后的键值对数量
 *
 * @param (key, value) 要插入的键值对
 * @return int 键值对数量
 */
int IxNodeHandle::insert(const char *key, const Rid &value) {
    int pos = lower_bound(key);
    if (pos < get_size() && ix_compare(get_key(pos), key, file_hdr->col_types_, file_hdr->col_lens_) == 0) {
        throw UniqueConstraintError();
    }
    insert_pair(pos, key, value);
    return get_size();
}

/**
 * @brief 用于在结点中的指定位置删除单个键值对
 *
 * @param pos 要删除键值对的位置
 */
void IxNodeHandle::erase_pair(int pos) {
    assert(pos >= 0 && pos < get_size());
    int move_num = get_size() - pos - 1;
    if (move_num > 0) {
        memmove(get_key(pos), get_key(pos + 1), move_num * file_hdr->col_tot_len_);
        memmove(get_rid(pos), get_rid(pos + 1), move_num * sizeof(Rid));
    }
    set_size(get_size() - 1);
}

/**
 * @brief 用于在结点中删除指定key的键值对。函数返回删除后的键值对数量
 *
 * @param key 要删除的键值对key值
 * @return 完成删除操作后的键值对数量
 */
int IxNodeHandle::remove(const char *key) {
    int pos = lower_bound(key);
    if (pos < get_size() && ix_compare(get_key(pos), key, file_hdr->col_types_, file_hdr->col_lens_) == 0) {
        erase_pair(pos);
    }
    return get_size();
}

IxIndexHandle::IxIndexHandle(DiskManager *disk_manager, BufferPoolManager *buffer_pool_manager, int fd)
    : disk_manager_(disk_manager), buffer_pool_manager_(buffer_pool_manager), fd_(fd) {
    char buf[PAGE_SIZE] = {};
    disk_manager_->read_page(fd, IX_FILE_HDR_PAGE, buf, PAGE_SIZE);

    int serialized_length = 0;
    int serialized_col_count = 0;
    memcpy(&serialized_length, buf, sizeof(serialized_length));
    memcpy(&serialized_col_count, buf + sizeof(int) + sizeof(page_id_t) + sizeof(int) +
                                      sizeof(page_id_t),
           sizeof(serialized_col_count));
    if (serialized_col_count <= 0 || serialized_col_count > 64) {
        throw InternalError("invalid index file header");
    }
    const int expected_length = static_cast<int>(sizeof(page_id_t) * 4 + sizeof(int) * 6 +
                                                 (sizeof(ColType) + sizeof(int)) *
                                                     serialized_col_count);
    if (serialized_length != expected_length || serialized_length > PAGE_SIZE) {
        throw InternalError("invalid index file header");
    }

    file_hdr_ = new IxFileHdr();
    file_hdr_->deserialize(buf);
    
    const std::int64_t file_bytes =
        disk_manager_->get_file_size(disk_manager_->get_file_name(fd));
    const int physical_pages = file_bytes <= 0
                                   ? IX_INIT_NUM_PAGES
                                   : static_cast<int>((file_bytes + PAGE_SIZE - 1) / PAGE_SIZE);
    if (physical_pages < IX_INIT_NUM_PAGES || file_hdr_->col_tot_len_ <= 0 ||
        file_hdr_->col_tot_len_ > IX_MAX_COL_LEN || file_hdr_->btree_order_ <= 2 ||
        file_hdr_->keys_size_ != (file_hdr_->btree_order_ + 1) * file_hdr_->col_tot_len_ ||
        file_hdr_->root_page_ < IX_INIT_ROOT_PAGE || file_hdr_->root_page_ >= physical_pages) {
        delete file_hdr_;
        file_hdr_ = nullptr;
        throw InternalError("invalid index metadata bounds");
    }
    file_hdr_->num_pages_ = std::max(file_hdr_->num_pages_, physical_pages);
    disk_manager_->set_fd2pageno(fd, file_hdr_->num_pages_);

    auto read_node = [&](page_id_t page_no, char *page_buf, IxPageHdr **page_hdr) {
        if (page_no < IX_INIT_ROOT_PAGE || page_no >= physical_pages) {
            throw InternalError("index metadata references an invalid page");
        }
        disk_manager_->read_page(fd_, page_no, page_buf, PAGE_SIZE);
        *page_hdr = reinterpret_cast<IxPageHdr *>(page_buf);
        if ((*page_hdr)->num_key < 0 || (*page_hdr)->num_key > file_hdr_->btree_order_ + 1) {
            throw InternalError("invalid index node header");
        }
    };

    bool repaired_header = false;
    page_id_t root_page = file_hdr_->root_page_;
    for (int depth = 0; depth < 64; ++depth) {
        char page_buf[PAGE_SIZE] = {};
        IxPageHdr *page_hdr = nullptr;
        read_node(root_page, page_buf, &page_hdr);
        if (page_hdr->parent == IX_NO_PAGE) {
            break;
        }
        if (depth == 63) {
            throw InternalError("index parent chain is cyclic");
        }
        root_page = page_hdr->parent;
    }
    if (root_page != file_hdr_->root_page_) {
        file_hdr_->root_page_ = root_page;
        repaired_header = true;
    }

    auto edge_leaf = [&](bool right_edge) {
        page_id_t page_no = root_page;
        for (int depth = 0; depth < 64; ++depth) {
            char page_buf[PAGE_SIZE] = {};
            IxPageHdr *page_hdr = nullptr;
            read_node(page_no, page_buf, &page_hdr);
            if (page_hdr->is_leaf) {
                return page_no;
            }
            if (page_hdr->num_key <= 0) {
                throw InternalError("empty internal index node");
            }
            const int child_no = right_edge ? page_hdr->num_key - 1 : 0;
            const auto *rids = reinterpret_cast<const Rid *>(
                page_buf + sizeof(IxPageHdr) + file_hdr_->keys_size_);
            page_no = rids[child_no].page_no;
        }
        throw InternalError("index tree depth exceeds recovery limit");
    };

    const page_id_t first_leaf = edge_leaf(false);
    const page_id_t last_leaf = edge_leaf(true);
    if (file_hdr_->first_leaf_ != first_leaf || file_hdr_->last_leaf_ != last_leaf) {
        file_hdr_->first_leaf_ = first_leaf;
        file_hdr_->last_leaf_ = last_leaf;
        repaired_header = true;
    }
    if (repaired_header) {
        flush_file_hdr();
    }
}

IxIndexHandle::~IxIndexHandle() {
    delete file_hdr_;
}

/**
 * @brief 用于查找指定键所在的叶子结点
 * @param key 要查找的目标key值
 * @param operation 查找到目标键值对后要进行的操作类型
 * @param transaction 事务参数，如果不需要则默认传入nullptr
 * @return [leaf node] and [root_is_latched] 返回目标叶子结点以及根结点是否加锁
 * @note need to Unlatch and unpin the leaf node outside!
 * 注意：用了FindLeafPage之后一定要unlatch叶结点，否则下次latch该结点会堵塞！
 */
std::pair<IxNodeHandle *, bool> IxIndexHandle::find_leaf_page(const char *key, Operation operation,
                                                            Transaction *transaction, bool find_first) {
    IxNodeHandle *node = fetch_node(file_hdr_->root_page_);
    while (!node->is_leaf_page()) {
        page_id_t child_page_no = find_first ? node->value_at(0) : node->internal_lookup(key);
        buffer_pool_manager_->unpin_page(node->get_page_id(), false);
        delete node;
        node = fetch_node(child_page_no);
    }
    return std::make_pair(node, false);
}

/**
 * @brief 用于查找指定键在叶子结点中的对应的值result
 *
 * @param key 查找的目标key值
 * @param result 用于存放结果的容器
 * @param transaction 事务指针
 * @return bool 返回目标键值对是否存在
 */
bool IxIndexHandle::get_value(const char *key, std::vector<Rid> *result, Transaction *transaction) {
    std::shared_lock<WriterPreferredSharedMutex> guard(root_latch_);
    auto [leaf, root_is_latched] = find_leaf_page(key, Operation::FIND, transaction);
    int pos = leaf->lower_bound(key);
    bool found = false;
    while (true) {
        while (pos < leaf->get_size()) {
            if (ix_compare(leaf->get_key(pos), key, file_hdr_->col_types_, file_hdr_->col_lens_) != 0) {
                buffer_pool_manager_->unpin_page(leaf->get_page_id(), false);
                delete leaf;
                return found;
            }
            result->push_back(*leaf->get_rid(pos));
            found = true;
            pos++;
        }
        if (leaf->get_next_leaf() == IX_LEAF_HEADER_PAGE) {
            break;
        }
        page_id_t next_page = leaf->get_next_leaf();
        buffer_pool_manager_->unpin_page(leaf->get_page_id(), false);
        delete leaf;
        leaf = fetch_node(next_page);
        pos = 0;
    }
    buffer_pool_manager_->unpin_page(leaf->get_page_id(), false);
    delete leaf;
    return found;
}

bool IxIndexHandle::get_unique_value(const char *key, Rid *result, Transaction *transaction) {
    std::shared_lock<WriterPreferredSharedMutex> guard(root_latch_);
    auto [leaf, root_is_latched] = find_leaf_page(key, Operation::FIND, transaction);
    int pos = leaf->lower_bound(key);
    bool found = false;
    if (pos < leaf->get_size() &&
        ix_compare(leaf->get_key(pos), key, file_hdr_->col_types_, file_hdr_->col_lens_) == 0) {
        *result = *leaf->get_rid(pos);
        found = true;
    }
    buffer_pool_manager_->unpin_page(leaf->get_page_id(), false);
    delete leaf;
    return found;
}

/**
 * @brief  将传入的一个node拆分(Split)成两个结点，在node的右边生成一个新结点new node
 * @param node 需要拆分的结点
 * @return 拆分得到的new_node
 * @note need to unpin the new node outside
 * 注意：本函数执行完毕后，原node和new node都需要在函数外面进行unpin
 */
IxNodeHandle *IxIndexHandle::split(IxNodeHandle *node) {
    IxNodeHandle *new_node = create_node();
    new_node->page_hdr->is_leaf = node->page_hdr->is_leaf;
    new_node->page_hdr->parent = node->page_hdr->parent;
    new_node->page_hdr->num_key = 0;
    new_node->page_hdr->next_free_page_no = IX_NO_PAGE;

    int total = node->get_size();
    int move_start = total / 2;
    int move_num = total - move_start;
    new_node->insert_pairs(0, node->get_key(move_start), node->get_rid(move_start), move_num);
    node->set_size(move_start);

    if (node->is_leaf_page()) {
        new_node->set_prev_leaf(node->get_page_no());
        new_node->set_next_leaf(node->get_next_leaf());
        if (node->get_next_leaf() != IX_LEAF_HEADER_PAGE) {
            IxNodeHandle *next = fetch_node(node->get_next_leaf());
            next->set_prev_leaf(new_node->get_page_no());
            buffer_pool_manager_->unpin_page(next->get_page_id(), true);
            delete next;
        }
        node->set_next_leaf(new_node->get_page_no());
        if (file_hdr_->last_leaf_ == node->get_page_no()) {
            file_hdr_->last_leaf_ = new_node->get_page_no();
        }
    } else {
        new_node->set_prev_leaf(IX_NO_PAGE);
        new_node->set_next_leaf(IX_NO_PAGE);
        for (int i = 0; i < new_node->get_size(); ++i) {
            maintain_child(new_node, i);
        }
    }
    return new_node;
}

/**
 * @brief Insert key & value pair into internal page after split
 * 拆分(Split)后，向上找到old_node的父结点
 * 将new_node的第一个key插入到父结点，其位置在 父结点指向old_node的孩子指针 之后
 * 如果插入后>=maxsize，则必须继续拆分父结点，然后在其父结点的父结点再插入，即需要递归
 * 直到找到的old_node为根结点时，结束递归（此时将会新建一个根R，关键字为key，old_node和new_node为其孩子）
 *
 * @param (old_node, new_node) 原结点为old_node，old_node被分裂之后产生了新的右兄弟结点new_node
 * @param key 要插入parent的key
 * @note 一个结点插入了键值对之后需要分裂，分裂后左半部分的键值对保留在原结点，在参数中称为old_node，
 * 右半部分的键值对分裂为新的右兄弟节点，在参数中称为new_node（参考Split函数来理解old_node和new_node）
 * @note 本函数执行完毕后，new node和old node都需要在函数外面进行unpin
 */
void IxIndexHandle::insert_into_parent(IxNodeHandle *old_node, const char *key, IxNodeHandle *new_node,
                                     Transaction *transaction) {
    if (old_node->is_root_page()) {
        IxNodeHandle *root = create_node();
        root->page_hdr->is_leaf = false;
        root->page_hdr->parent = IX_NO_PAGE;
        root->page_hdr->num_key = 0;
        Rid old_rid{old_node->get_page_no(), -1};
        Rid new_rid{new_node->get_page_no(), -1};
        root->insert_pair(0, old_node->get_key(0), old_rid);
        root->insert_pair(1, new_node->get_key(0), new_rid);
        old_node->set_parent_page_no(root->get_page_no());
        new_node->set_parent_page_no(root->get_page_no());
        update_root_page_no(root->get_page_no());
        buffer_pool_manager_->unpin_page(root->get_page_id(), true);
        delete root;
        return;
    }

    IxNodeHandle *parent = fetch_node(old_node->get_parent_page_no());
    int pos = parent->find_child(old_node) + 1;
    Rid new_rid{new_node->get_page_no(), -1};
    parent->insert_pair(pos, new_node->get_key(0), new_rid);
    new_node->set_parent_page_no(parent->get_page_no());
    if (parent->get_size() > file_hdr_->btree_order_) {
        IxNodeHandle *new_parent = split(parent);
        insert_into_parent(parent, new_parent->get_key(0), new_parent, transaction);
        buffer_pool_manager_->unpin_page(new_parent->get_page_id(), true);
        delete new_parent;
    }
    buffer_pool_manager_->unpin_page(parent->get_page_id(), true);
    delete parent;
}

/**
 * @brief 将指定键值对插入到B+树中
 * @param (key, value) 要插入的键值对
 * @param transaction 事务指针
 * @return page_id_t 插入到的叶结点的page_no
 */
page_id_t IxIndexHandle::insert_entry(const char *key, const Rid &value, Transaction *transaction) {
    std::unique_lock<WriterPreferredSharedMutex> guard(root_latch_);
    const std::uint64_t previous_structure_version = structure_version_;
    auto [leaf, root_is_latched] = find_leaf_page(key, Operation::INSERT, transaction);
    int old_size = leaf->get_size();
    try {
        leaf->insert(key, value);
    } catch (...) {
        buffer_pool_manager_->unpin_page(leaf->get_page_id(), false);
        delete leaf;
        throw;
    }
    if (leaf->get_size() == old_size) {
        page_id_t page_no = leaf->get_page_no();
        buffer_pool_manager_->unpin_page(leaf->get_page_id(), false);
        delete leaf;
        return page_no;
    }
    if (leaf->get_size() > file_hdr_->btree_order_) {
        IxNodeHandle *new_leaf = split(leaf);
        insert_into_parent(leaf, new_leaf->get_key(0), new_leaf, transaction);
        buffer_pool_manager_->unpin_page(new_leaf->get_page_id(), true);
        delete new_leaf;
    } else if (leaf->lower_bound(key) == 0) {
        maintain_parent(leaf);
    }
    page_id_t page_no = leaf->get_page_no();
    buffer_pool_manager_->unpin_page(leaf->get_page_id(), true);
    delete leaf;
    persist_structure_if_changed(previous_structure_version);
    return page_no;
}

/**
 * @brief 用于删除B+树中含有指定key的键值对
 * @param key 要删除的key值
 * @param transaction 事务指针
 */
bool IxIndexHandle::delete_entry(const char *key, Transaction *transaction) {
    std::unique_lock<WriterPreferredSharedMutex> guard(root_latch_);
    const std::uint64_t previous_structure_version = structure_version_;
    auto [leaf, root_is_latched] = find_leaf_page(key, Operation::DELETE, transaction);
    int old_size = leaf->get_size();
    leaf->remove(key);
    bool deleted = leaf->get_size() != old_size;
    if (deleted && leaf->get_size() >= leaf->get_min_size()) {
        maintain_parent(leaf);
    }
    if (deleted && leaf->get_size() < leaf->get_min_size()) {
        coalesce_or_redistribute(leaf, transaction, &root_is_latched);
    }
    buffer_pool_manager_->unpin_page(leaf->get_page_id(), deleted);
    delete leaf;
    persist_structure_if_changed(previous_structure_version);
    return deleted;
}

bool IxIndexHandle::delete_entry(const char *key, const Rid &value, Transaction *transaction) {
    std::unique_lock<WriterPreferredSharedMutex> guard(root_latch_);
    const std::uint64_t previous_structure_version = structure_version_;
    auto [leaf, root_is_latched] = find_leaf_page(key, Operation::DELETE, transaction);
    bool deleted = false;
    int pos = leaf->lower_bound(key);
    while (!deleted) {
        while (pos < leaf->get_size()) {
            if (ix_compare(leaf->get_key(pos), key, file_hdr_->col_types_, file_hdr_->col_lens_) != 0) {
                buffer_pool_manager_->unpin_page(leaf->get_page_id(), false);
                delete leaf;
                return false;
            }
            Rid *rid = leaf->get_rid(pos);
            if (rid->page_no == value.page_no && rid->slot_no == value.slot_no) {
                leaf->erase_pair(pos);
                deleted = true;
                break;
            }
            pos++;
        }
        if (deleted || leaf->get_next_leaf() == IX_LEAF_HEADER_PAGE) {
            break;
        }
        page_id_t next_page = leaf->get_next_leaf();
        buffer_pool_manager_->unpin_page(leaf->get_page_id(), false);
        delete leaf;
        leaf = fetch_node(next_page);
        pos = 0;
    }
    if (deleted && leaf->get_size() >= leaf->get_min_size()) {
        maintain_parent(leaf);
    }
    if (deleted && leaf->get_size() < leaf->get_min_size()) {
        coalesce_or_redistribute(leaf, transaction, &root_is_latched);
    }
    buffer_pool_manager_->unpin_page(leaf->get_page_id(), deleted);
    delete leaf;
    persist_structure_if_changed(previous_structure_version);
    return deleted;
}

/**
 * @brief 用于处理合并和重分配的逻辑，用于删除键值对后调用
 *
 * @param node 执行完删除操作的结点
 * @param transaction 事务指针
 * @param root_is_latched 传出参数：根节点是否上锁，用于并发操作
 * @return 是否需要删除结点
 * @note User needs to first find the sibling of input page.
 * If sibling's size + input page's size >= 2 * page's minsize, then redistribute.
 * Otherwise, merge(Coalesce).
 */
bool IxIndexHandle::coalesce_or_redistribute(IxNodeHandle *node, Transaction *transaction, bool *root_is_latched) {
    if (node->is_root_page()) {
        return adjust_root(node);
    }
    if (node->get_size() >= node->get_min_size()) {
        maintain_parent(node);
        return false;
    }

    IxNodeHandle *parent = fetch_node(node->get_parent_page_no());
    int index = parent->find_child(node);
    int neighbor_index = index == 0 ? 1 : index - 1;
    IxNodeHandle *neighbor = fetch_node(parent->value_at(neighbor_index));

    if (neighbor->get_size() + node->get_size() >= node->get_min_size() * 2) {
        redistribute(neighbor, node, parent, index);
        buffer_pool_manager_->unpin_page(neighbor->get_page_id(), true);
        delete neighbor;
        buffer_pool_manager_->unpin_page(parent->get_page_id(), true);
        delete parent;
        return false;
    }

    bool parent_deleted = coalesce(&neighbor, &node, &parent, index, transaction, root_is_latched);
    buffer_pool_manager_->unpin_page(neighbor->get_page_id(), true);
    delete neighbor;
    buffer_pool_manager_->unpin_page(parent->get_page_id(), true);
    delete parent;
    return parent_deleted;
}

/**
 * @brief 用于当根结点被删除了一个键值对之后的处理
 * @param old_root_node 原根节点
 * @return bool 根结点是否需要被删除
 * @note size of root page can be less than min size and this method is only called within coalesce_or_redistribute()
 */
bool IxIndexHandle::adjust_root(IxNodeHandle *old_root_node) {
    if (!old_root_node->is_leaf_page() && old_root_node->get_size() == 1) {
        page_id_t child_page_no = old_root_node->value_at(0);
        IxNodeHandle *child = fetch_node(child_page_no);
        child->set_parent_page_no(IX_NO_PAGE);
        update_root_page_no(child_page_no);
        buffer_pool_manager_->unpin_page(child->get_page_id(), true);
        delete child;
        return true;
    }
    if (old_root_node->is_leaf_page() && old_root_node->get_size() == 0) {
        file_hdr_->first_leaf_ = old_root_node->get_page_no();
        file_hdr_->last_leaf_ = old_root_node->get_page_no();
        old_root_node->set_prev_leaf(IX_LEAF_HEADER_PAGE);
        old_root_node->set_next_leaf(IX_LEAF_HEADER_PAGE);
        ++structure_version_;
        return false;
    }
    return false;
}

/**
 * @brief 重新分配node和兄弟结点neighbor_node的键值对
 * Redistribute key & value pairs from one page to its sibling page. If index == 0, move sibling page's first key
 * & value pair into end of input "node", otherwise move sibling page's last key & value pair into head of input "node".
 *
 * @param neighbor_node sibling page of input "node"
 * @param node input from method coalesceOrRedistribute()
 * @param parent the parent of "node" and "neighbor_node"
 * @param index node在parent中的rid_idx
 * @note node是之前刚被删除过一个key的结点
 * index=0，则neighbor是node后继结点，表示：node(left)      neighbor(right)
 * index>0，则neighbor是node前驱结点，表示：neighbor(left)  node(right)
 * 注意更新parent结点的相关kv对
 */
void IxIndexHandle::redistribute(IxNodeHandle *neighbor_node, IxNodeHandle *node, IxNodeHandle *parent, int index) {
    if (index == 0) {
        int move_idx = 0;
        node->insert_pair(node->get_size(), neighbor_node->get_key(move_idx), *neighbor_node->get_rid(move_idx));
        neighbor_node->erase_pair(move_idx);
        if (!node->is_leaf_page()) {
            maintain_child(node, node->get_size() - 1);
        }
    } else {
        int move_idx = neighbor_node->get_size() - 1;
        node->insert_pair(0, neighbor_node->get_key(move_idx), *neighbor_node->get_rid(move_idx));
        neighbor_node->erase_pair(move_idx);
        if (!node->is_leaf_page()) {
            maintain_child(node, 0);
        }
    }
    int node_rank = parent->find_child(node);
    int neighbor_rank = parent->find_child(neighbor_node);
    memcpy(parent->get_key(node_rank), node->get_key(0), file_hdr_->col_tot_len_);
    memcpy(parent->get_key(neighbor_rank), neighbor_node->get_key(0), file_hdr_->col_tot_len_);
    maintain_parent(parent);
}

/**
 * @brief 合并(Coalesce)函数是将node和其直接前驱进行合并，也就是和它左边的neighbor_node进行合并；
 * 假设node一定在右边。如果上层传入的index=0，说明node在左边，那么交换node和neighbor_node，保证node在右边；合并到左结点，实际上就是删除了右结点；
 * Move all the key & value pairs from one page to its sibling page, and notify buffer pool manager to delete this page.
 * Parent page must be adjusted to take info of deletion into account. Remember to deal with coalesce or redistribute
 * recursively if necessary.
 *
 * @param neighbor_node sibling page of input "node" (neighbor_node是node的前结点)
 * @param node input from method coalesceOrRedistribute() (node结点是需要被删除的)
 * @param parent parent page of input "node"
 * @param index node在parent中的rid_idx
 * @return true means parent node should be deleted, false means no deletion happend
 * @note Assume that *neighbor_node is the left sibling of *node (neighbor -> node)
 */
bool IxIndexHandle::coalesce(IxNodeHandle **neighbor_node, IxNodeHandle **node, IxNodeHandle **parent, int index,
                             Transaction *transaction, bool *root_is_latched) {
    ++structure_version_;
    IxNodeHandle *left = index == 0 ? *node : *neighbor_node;
    IxNodeHandle *right = index == 0 ? *neighbor_node : *node;

    int old_left_size = left->get_size();
    if (right->get_size() > 0) {
        left->insert_pairs(old_left_size, right->get_key(0), right->get_rid(0), right->get_size());
    }
    if (!left->is_leaf_page()) {
        for (int i = old_left_size; i < left->get_size(); ++i) {
            maintain_child(left, i);
        }
    } else {
        left->set_next_leaf(right->get_next_leaf());
        if (right->get_next_leaf() != IX_LEAF_HEADER_PAGE) {
            IxNodeHandle *next = fetch_node(right->get_next_leaf());
            next->set_prev_leaf(left->get_page_no());
            buffer_pool_manager_->unpin_page(next->get_page_id(), true);
            delete next;
        } else {
            file_hdr_->last_leaf_ = left->get_page_no();
        }
    }

    int remove_idx = (*parent)->find_child(right);
    (*parent)->erase_pair(remove_idx);
    if (left->get_size() > 0) {
        maintain_parent(left);
    }

    right->set_size(0);
    right->set_parent_page_no(IX_NO_PAGE);
    if ((*parent)->is_root_page() || (*parent)->get_size() < (*parent)->get_min_size()) {
        return coalesce_or_redistribute(*parent, transaction, root_is_latched);
    }
    maintain_parent(*parent);
    return false;
}

/**
 * @brief 这里把iid转换成了rid，即iid的slot_no作为node的rid_idx(key_idx)
 * node其实就是把slot_no作为键值对数组的下标
 * 换而言之，每个iid对应的索引槽存了一对(key,rid)，指向了(要建立索引的属性首地址,插入/删除记录的位置)
 *
 * @param iid
 * @return Rid
 * @note iid和rid存的不是一个东西，rid是上层传过来的记录位置，iid是索引内部生成的索引槽位置
 */
Rid IxIndexHandle::get_rid(const Iid &iid) const {
    IxNodeHandle *node = fetch_node(iid.page_no);
    if (iid.slot_no >= node->get_size()) {
        buffer_pool_manager_->unpin_page(node->get_page_id(), false);
        delete node;
        throw IndexEntryNotFoundError();
    }
    Rid rid = *node->get_rid(iid.slot_no);
    buffer_pool_manager_->unpin_page(node->get_page_id(), false);  // unpin it!
    delete node;
    return rid;
}

/**
 * @brief FindLeafPage + lower_bound
 *
 * @param key
 * @return Iid
 * @note 上层传入的key本来是int类型，通过(const char *)&key进行了转换
 * 可用*(int *)key转换回去
 */
Iid IxIndexHandle::lower_bound(const char *key) {
    auto [leaf, root_is_latched] = find_leaf_page(key, Operation::FIND, nullptr);
    Iid iid{leaf->get_page_no(), leaf->lower_bound(key)};
    while (iid.slot_no == leaf->get_size() && leaf->get_next_leaf() != IX_LEAF_HEADER_PAGE) {
        page_id_t next_page = leaf->get_next_leaf();
        buffer_pool_manager_->unpin_page(leaf->get_page_id(), false);
        delete leaf;
        leaf = fetch_node(next_page);
        iid = {leaf->get_page_no(), 0};
    }
    buffer_pool_manager_->unpin_page(leaf->get_page_id(), false);
    delete leaf;
    return iid;
}

/**
 * @brief FindLeafPage + upper_bound
 *
 * @param key
 * @return Iid
 */
Iid IxIndexHandle::upper_bound(const char *key) {
    auto [leaf, root_is_latched] = find_leaf_page(key, Operation::FIND, nullptr);
    Iid iid{leaf->get_page_no(), leaf->upper_bound(key)};
    while (iid.slot_no == leaf->get_size() && leaf->get_next_leaf() != IX_LEAF_HEADER_PAGE) {
        page_id_t next_page = leaf->get_next_leaf();
        buffer_pool_manager_->unpin_page(leaf->get_page_id(), false);
        delete leaf;
        leaf = fetch_node(next_page);
        iid = {leaf->get_page_no(), 0};
    }
    buffer_pool_manager_->unpin_page(leaf->get_page_id(), false);
    delete leaf;
    return iid;
}

bool IxIndexHandle::range_is_empty(const char *lower_key, const char *upper_key, const Iid &lower,
                                   const Iid &upper) const {
    // Leaf page numbers are allocation identifiers, not positions in key
    // order. A split can splice a newer, higher-numbered page before an older
    // page, so only keys and identical cursors can determine an empty range.
    return lower == upper ||
           ix_compare(lower_key, upper_key, file_hdr_->col_types_, file_hdr_->col_lens_) > 0;
}

/**
 * @brief 指向最后一个叶子的最后一个结点的后一个
 * 用处在于可以作为IxScan的最后一个
 *
 * @return Iid
 */
Iid IxIndexHandle::leaf_end() const {
    IxNodeHandle *node = fetch_node(file_hdr_->last_leaf_);
    Iid iid = {.page_no = file_hdr_->last_leaf_, .slot_no = node->get_size()};
    buffer_pool_manager_->unpin_page(node->get_page_id(), false);  // unpin it!
    delete node;
    return iid;
}

/**
 * @brief 指向第一个叶子的第一个结点
 * 用处在于可以作为IxScan的第一个
 *
 * @return Iid
 */
Iid IxIndexHandle::leaf_begin() const {
    Iid iid = {.page_no = file_hdr_->first_leaf_, .slot_no = 0};
    return iid;
}

/**
 * @brief 获取一个指定结点
 *
 * @param page_no
 * @return IxNodeHandle*
 * @note pin the page, remember to unpin it outside!
 */
IxNodeHandle *IxIndexHandle::fetch_node(int page_no) const {
    Page *page = buffer_pool_manager_->fetch_page(PageId{fd_, page_no});
    if (page == nullptr) {
        throw InternalError("buffer pool exhausted while fetching an index page");
    }
    IxNodeHandle *node = new IxNodeHandle(file_hdr_, page);
    
    return node;
}

/**
 * @brief 创建一个新结点
 *
 * @return IxNodeHandle*
 * @note pin the page, remember to unpin it outside!
 * 注意：对于Index的处理是，删除某个页面后，认为该被删除的页面是free_page
 * 而first_free_page实际上就是最新被删除的页面，初始为IX_NO_PAGE
 * 在最开始插入时，一直是create node，那么first_page_no一直没变，一直是IX_NO_PAGE
 * 与Record的处理不同，Record将未插入满的记录页认为是free_page
 */
IxNodeHandle *IxIndexHandle::create_node() {
    PageId new_page_id = {.fd = fd_, .page_no = INVALID_PAGE_ID};
    // 从3开始分配page_no，第一次分配之后，new_page_id.page_no=3，file_hdr_.num_pages=4
    Page *page = buffer_pool_manager_->new_page(&new_page_id);
    if (page == nullptr) {
        throw InternalError("buffer pool exhausted while creating an index page");
    }
    file_hdr_->num_pages_ = std::max(file_hdr_->num_pages_, new_page_id.page_no + 1);
    ++structure_version_;
    return new IxNodeHandle(file_hdr_, page);
}

void IxIndexHandle::persist_structure_if_changed(std::uint64_t previous_version) {
    if (structure_version_ == previous_version) {
        return;
    }
    // Flush every dirty page of this index before publishing a root/leaf/header
    // pointer. This runs only for split/merge/root changes, not for ordinary
    // point updates, and leaves recovery with a structurally complete tree.
    buffer_pool_manager_->flush_dirty_pages(fd_);
    flush_file_hdr();
}

/**
 * @brief 从node开始更新其父节点的第一个key，一直向上更新直到根节点
 *
 * @param node
 */
void IxIndexHandle::maintain_parent(IxNodeHandle *node) {
    if (node->get_size() == 0) {
        return;
    }
    page_id_t curr_page_no = node->get_page_no();
    page_id_t parent_page_no = node->get_parent_page_no();
    std::vector<char> first_key(file_hdr_->col_tot_len_);
    memcpy(first_key.data(), node->get_key(0), file_hdr_->col_tot_len_);

    while (parent_page_no != IX_NO_PAGE) {
        IxNodeHandle *parent = fetch_node(parent_page_no);
        IxNodeHandle *curr = fetch_node(curr_page_no);
        int rank = parent->find_child(curr);
        buffer_pool_manager_->unpin_page(curr->get_page_id(), false);
        delete curr;

        char *parent_key = parent->get_key(rank);
        if (memcmp(parent_key, first_key.data(), file_hdr_->col_tot_len_) == 0) {
            buffer_pool_manager_->unpin_page(parent->get_page_id(), false);
            delete parent;
            break;
        }
        memcpy(parent_key, first_key.data(), file_hdr_->col_tot_len_);
        curr_page_no = parent->get_page_no();
        parent_page_no = parent->get_parent_page_no();
        memcpy(first_key.data(), parent->get_key(0), file_hdr_->col_tot_len_);
        buffer_pool_manager_->unpin_page(parent->get_page_id(), true);
        delete parent;
    }
}

/**
 * @brief 要删除leaf之前调用此函数，更新leaf前驱结点的next指针和后继结点的prev指针
 *
 * @param leaf 要删除的leaf
 */
void IxIndexHandle::erase_leaf(IxNodeHandle *leaf) {
    assert(leaf->is_leaf_page());

    IxNodeHandle *prev = fetch_node(leaf->get_prev_leaf());
    prev->set_next_leaf(leaf->get_next_leaf());
    buffer_pool_manager_->unpin_page(prev->get_page_id(), true);
    delete prev;

    IxNodeHandle *next = fetch_node(leaf->get_next_leaf());
    next->set_prev_leaf(leaf->get_prev_leaf());  // 注意此处是SetPrevLeaf()
    buffer_pool_manager_->unpin_page(next->get_page_id(), true);
    delete next;
}

/**
 * @brief 删除node时，更新file_hdr_.num_pages
 *
 * @param node
 */
void IxIndexHandle::release_node_handle(IxNodeHandle &node) {
    file_hdr_->num_pages_--;
}

/**
 * @brief 将node的第child_idx个孩子结点的父节点置为node
 */
void IxIndexHandle::maintain_child(IxNodeHandle *node, int child_idx) {
    if (!node->is_leaf_page()) {
        //  Current node is inner node, load its child and set its parent to current node
        int child_page_no = node->value_at(child_idx);
        IxNodeHandle *child = fetch_node(child_page_no);
        child->set_parent_page_no(node->get_page_no());
        buffer_pool_manager_->unpin_page(child->get_page_id(), true);
        delete child;
    }
}
