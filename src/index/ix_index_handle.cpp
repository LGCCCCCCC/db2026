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

/**
 * @brief 在当前node中查找第一个>=target的key_idx
 *
 * @return key_idx，范围为[0,num_key)，如果返回的key_idx=num_key，则表示target大于最后一个key
 * @note 返回key index（同时也是rid index），作为slot no
 */
int IxNodeHandle::lower_bound(const char *target) const {
    // 二分查找第一个>=target的key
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
    // 查找key所在位置
    int pos = lower_bound(key);
    // 判断是否找到
    if (pos == page_hdr->num_key || ix_compare(key, get_key(pos), file_hdr->col_types_, file_hdr->col_lens_) != 0) {
        return false;
    }
    // 找到，返回Rid
    *value = get_rid(pos);
    return true;
}

/**
 * 用于内部结点（非叶子节点）查找目标key所在的孩子结点（子树）
 * @param key 目标key
 * @return page_id_t 目标key所在的孩子节点（子树）的存储页面编号
 */
page_id_t IxNodeHandle::internal_lookup(const char *key) {
    assert(!is_leaf_page());
    int pos = upper_bound(key) - 1;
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
    // 检查pos合法性
    if (pos < 0 || pos > page_hdr->num_key) {
        throw IndexEntryNotFoundError();
    }
    
    // 获取当前位置的key和rid指针
    char *cur_key = get_key(pos);
    Rid *cur_rid = get_rid(pos);
    int num_keys = page_hdr->num_key;
    int col_tot_len = file_hdr->col_tot_len_;
    
    // 为插入腾出空间：将pos及之后的数据向后移动n个位置
    if (pos < num_keys) {
        memmove(cur_key + n * col_tot_len, cur_key, (num_keys - pos) * col_tot_len);
        memmove(cur_rid + n, cur_rid, (num_keys - pos) * sizeof(Rid));
    }
    
    // 拷贝n个键值对到pos位置
    memcpy(cur_key, key, n * col_tot_len);
    memcpy(cur_rid, rid, n * sizeof(Rid));
    
    // 更新键数量
    page_hdr->num_key += n;
}

/**
 * @brief 用于在结点中插入单个键值对。
 * 函数返回插入后的键值对数量
 *
 * @param (key, value) 要插入的键值对
 * @return int 键值对数量
 */
int IxNodeHandle::insert(const char *key, const Rid &value) {
    // 查找插入位置
    int pos = lower_bound(key);
    
    // 检查key是否已存在（唯一性约束）
    if (pos < page_hdr->num_key && ix_compare(key, get_key(pos), file_hdr->col_types_, file_hdr->col_lens_) == 0) {
        // key重复，不插入，返回原size
        return page_hdr->num_key;
    }
    
    // 插入键值对
    insert_pair(pos, key, value);
    return page_hdr->num_key;
}

/**
 * @brief 用于在结点中的指定位置删除单个键值对
 *
 * @param pos 要删除键值对的位置
 */
void IxNodeHandle::erase_pair(int pos) {
    // 检查pos合法性
    if (pos < 0 || pos >= page_hdr->num_key) {
        throw IndexEntryNotFoundError();
    }
    
    // 获取当前位置的key和rid指针
    char *cur_key = get_key(pos);
    Rid *cur_rid = get_rid(pos);
    int num_keys = page_hdr->num_key;
    int col_tot_len = file_hdr->col_tot_len_;
    
    // 将pos+1及之后的数据向前移动
    memmove(cur_key, cur_key + col_tot_len, (num_keys - pos - 1) * col_tot_len);
    memmove(cur_rid, cur_rid + 1, (num_keys - pos - 1) * sizeof(Rid));
    
    // 更新键数量
    --page_hdr->num_key;
}

/**
 * @brief 用于在结点中删除指定key的键值对。函数返回删除后的键值对数量
 *
 * @param key 要删除的键值对key值
 * @return 完成删除操作后的键值对数量
 */
int IxNodeHandle::remove(const char *key) {
    // 查找key的位置
    int pos = lower_bound(key);
    
    // 如果找到了key，删除它
    if (pos < page_hdr->num_key && ix_compare(key, get_key(pos), file_hdr->col_types_, file_hdr->col_lens_) == 0) {
        erase_pair(pos);
    }
    
    return page_hdr->num_key;
}

IxIndexHandle::IxIndexHandle(DiskManager *disk_manager, BufferPoolManager *buffer_pool_manager, int fd)
    : disk_manager_(disk_manager), buffer_pool_manager_(buffer_pool_manager), fd_(fd) {
    // init file_hdr_
    disk_manager_->read_page(fd, IX_FILE_HDR_PAGE, (char *)&file_hdr_, sizeof(file_hdr_));
    char* buf = new char[PAGE_SIZE];
    memset(buf, 0, PAGE_SIZE);
    disk_manager_->read_page(fd, IX_FILE_HDR_PAGE, buf, PAGE_SIZE);
    file_hdr_ = new IxFileHdr();
    file_hdr_->deserialize(buf);
    delete[] buf;
    
    // disk_manager管理的fd对应的文件中，设置从file_hdr_->num_pages开始分配page_no
    disk_manager_->set_fd2pageno(fd, file_hdr_->num_pages_);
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
    (void)operation;
    (void)transaction;
    IxNodeHandle *node = fetch_node(file_hdr_->root_page_);
    while (!node->is_leaf_page()) {
        page_id_t child_page_no = find_first ? node->value_at(0) : node->internal_lookup(key);
        buffer_pool_manager_->unpin_page(node->get_page_id(), false);
        IxNodeHandle *child = fetch_node(child_page_no);
        delete node;
        node = child;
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
    auto [leaf, root_is_latched] = find_leaf_page(key, Operation::FIND, transaction);
    (void)root_is_latched;
    Rid *rid = nullptr;
    bool found = leaf->leaf_lookup(key, &rid);
    if (found) {
        result->push_back(*rid);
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
    new_node->page_hdr->next_free_page_no = IX_NO_PAGE;
    new_node->page_hdr->parent = node->get_parent_page_no();
    new_node->page_hdr->num_key = 0;
    new_node->page_hdr->is_leaf = node->is_leaf_page();
    new_node->page_hdr->prev_leaf = IX_NO_PAGE;
    new_node->page_hdr->next_leaf = IX_NO_PAGE;

    int total = node->get_size();
    int mid = total / 2;
    int move_num = total - mid;
    new_node->insert_pairs(0, node->get_key(mid), node->get_rid(mid), move_num);
    node->set_size(mid);

    if (node->is_leaf_page()) {
        new_node->set_prev_leaf(node->get_page_no());
        new_node->set_next_leaf(node->get_next_leaf());
        node->set_next_leaf(new_node->get_page_no());

        IxNodeHandle *next = fetch_node(new_node->get_next_leaf());
        next->set_prev_leaf(new_node->get_page_no());
        buffer_pool_manager_->unpin_page(next->get_page_id(), true);
        delete next;

        if (file_hdr_->last_leaf_ == node->get_page_no()) {
            file_hdr_->last_leaf_ = new_node->get_page_no();
        }
    } else {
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
    // 如果old_node是根节点
    if (old_node->is_root_page()) {
        // 创建新的根节点
        IxNodeHandle *new_root = create_node();
        new_root->page_hdr->parent = IX_NO_PAGE;
        new_root->page_hdr->num_key = 0;
        new_root->page_hdr->is_leaf = false;
        new_root->page_hdr->prev_leaf = IX_NO_PAGE;
        new_root->page_hdr->next_leaf = IX_NO_PAGE;
        
        // 插入两个孩子
        new_root->insert_pair(0, old_node->get_key(0), {old_node->get_page_no(), -1});
        new_root->insert_pair(1, key, {new_node->get_page_no(), -1});
        
        // 更新孩子的父指针
        old_node->set_parent_page_no(new_root->get_page_no());
        new_node->set_parent_page_no(new_root->get_page_no());
        
        // 更新根节点
        file_hdr_->root_page_ = new_root->get_page_no();
        
        buffer_pool_manager_->unpin_page(new_root->get_page_id(), true);
    } else {
        // 不是根节点，获取父节点
        IxNodeHandle *parent = fetch_node(old_node->get_parent_page_no());
        
        // 在父节点中插入新键
        int index = parent->find_child(old_node);
        parent->insert_pair(index + 1, key, {new_node->get_page_no(), -1});
        
        // 如果父节点也满了，递归分裂
        if (parent->get_size() >= parent->get_max_size()) {
            IxNodeHandle *new_parent = split(parent);
            insert_into_parent(parent, new_parent->get_key(0), new_parent, transaction);
            buffer_pool_manager_->unpin_page(new_parent->get_page_id(), true);
        }
        
        buffer_pool_manager_->unpin_page(parent->get_page_id(), true);
    }
}

/**
 * @brief 将指定键值对插入到B+树中
 * @param (key, value) 要插入的键值对
 * @param transaction 事务指针
 * @return page_id_t 插入到的叶结点的page_no
 */
page_id_t IxIndexHandle::insert_entry(const char *key, const Rid &value, Transaction *transaction) {
    auto [leaf, root_is_latched] = find_leaf_page(key, Operation::INSERT, transaction);
    (void)root_is_latched;
    int old_size = leaf->get_size();
    int new_size = leaf->insert(key, value);
    if (new_size == old_size) {
        buffer_pool_manager_->unpin_page(leaf->get_page_id(), false);
        delete leaf;
        return IX_NO_PAGE;
    }

    if (leaf->get_parent_page_no() != IX_NO_PAGE) {
        maintain_parent(leaf);
    }
    if (leaf->get_size() == leaf->get_max_size()) {
        IxNodeHandle *new_leaf = split(leaf);
        insert_into_parent(leaf, new_leaf->get_key(0), new_leaf, transaction);
        buffer_pool_manager_->unpin_page(new_leaf->get_page_id(), true);
        delete new_leaf;
    }
    page_id_t page_no = leaf->get_page_no();
    buffer_pool_manager_->unpin_page(leaf->get_page_id(), true);
    delete leaf;
    return page_no;
}

/**
 * @brief 用于删除B+树中含有指定key的键值对
 * @param key 要删除的key值
 * @param transaction 事务指针
 */
bool IxIndexHandle::delete_entry(const char *key, Transaction *transaction) {
    auto [leaf, root_is_latched] = find_leaf_page(key, Operation::DELETE, transaction);
    (void)root_is_latched;
    int old_size = leaf->get_size();
    int new_size = leaf->remove(key);
    if (new_size == old_size) {
        buffer_pool_manager_->unpin_page(leaf->get_page_id(), false);
        delete leaf;
        return false;
    }
    if (new_size > 0 && leaf->get_parent_page_no() != IX_NO_PAGE) {
        maintain_parent(leaf);
    }
    bool leaf_deleted = coalesce_or_redistribute(leaf, transaction, &root_is_latched);
    if (!leaf_deleted) {
        buffer_pool_manager_->unpin_page(leaf->get_page_id(), true);
        delete leaf;
    }
    return true;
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
    (void)transaction;
    (void)root_is_latched;
    if (node->is_root_page()) {
        return adjust_root(node);
    }
    // 只在结点被删空后才回收，轻微低于半满不处理：TPCC等场景下频繁的小批量删除（如Delivery对
    // new_orders的先进先出式删除）会让结点反复短暂跌破半满，若按半满阈值触发重分配/合并，
    // 每次delete都要多付一次兄弟/父结点访问的代价；只在彻底清空时才处理，既能避免空页无限堆积，
    // 又把这部分开销压缩到真正需要回收页面的时候。
    if (node->get_size() > 0) {
        return false;
    }

    IxNodeHandle *parent = fetch_node(node->get_parent_page_no());
    int index = parent->find_child(node);
    int neighbor_index = (index == 0) ? 1 : index - 1;
    IxNodeHandle *neighbor_node = fetch_node(parent->value_at(neighbor_index));

    bool node_deleted;
    {
        // 结点已经空了，直接并入兄弟结点即可，不需要重分配（向一个空结点"借"一个键值对没有意义）
        IxNodeHandle *orig_node = node;
        bool parent_underflow = coalesce(&neighbor_node, &node, &parent, index, transaction, root_is_latched);
        node_deleted = (neighbor_node != orig_node);
        if (node_deleted) {
            // neighbor_node是合并后存活的结点。只有当它不是调用方传入的原始node时，才由本函数负责释放；
            // 若coalesce内部发生了交换，neighbor_node可能就是原始node本身，其生命周期应交还给上层调用方，
            // 这里绝不能重复释放，否则上层再访问/释放该node会造成悬空指针
            buffer_pool_manager_->unpin_page(neighbor_node->get_page_id(), true);
            delete neighbor_node;
        }
        if (parent_underflow) {
            bool parent_deleted = coalesce_or_redistribute(parent, transaction, root_is_latched);
            if (parent_deleted) {
                // parent已经在递归调用内部释放，这里不能再重复释放
                return node_deleted;
            }
        }
    }
    buffer_pool_manager_->unpin_page(parent->get_page_id(), true);
    delete parent;
    return node_deleted;
}

/**
 * @brief 用于当根结点被删除了一个键值对之后的处理
 * @param old_root_node 原根节点
 * @return bool 根结点是否需要被删除
 * @note size of root page can be less than min size and this method is only called within coalesce_or_redistribute()
 */
bool IxIndexHandle::adjust_root(IxNodeHandle *old_root_node) {
    // 情况1：根是内部结点且只剩一个孩子，把这个孩子提升为新的根，原根结点被释放
    if (!old_root_node->is_leaf_page() && old_root_node->get_size() == 1) {
        page_id_t child_page_no = old_root_node->remove_and_return_only_child();
        IxNodeHandle *child = fetch_node(child_page_no);
        child->set_parent_page_no(IX_NO_PAGE);
        update_root_page_no(child_page_no);
        buffer_pool_manager_->unpin_page(child->get_page_id(), true);
        delete child;

        release_node_handle(*old_root_node);
        buffer_pool_manager_->unpin_page(old_root_node->get_page_id(), true);
        buffer_pool_manager_->delete_page(old_root_node->get_page_id());
        delete old_root_node;
        return true;
    }
    // 情况2：根是叶结点。此时它没有兄弟结点可供合并/借用，即使删空了也仍然是合法的空树根，
    // 不需要（也不应该）收缩掉，否则root_page_会变成IX_NO_PAGE，其余查找/插入逻辑并未处理这种状态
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
    (void)parent;  // parent中分隔key的更新统一交给maintain_parent处理，无需在此直接操作parent
    if (index == 0) {
        // neighbor_node是node的后继结点：node在左，neighbor在右，从neighbor开头借一个键值对放到node末尾
        node->insert_pair(node->get_size(), neighbor_node->get_key(0), *neighbor_node->get_rid(0));
        neighbor_node->erase_pair(0);
        if (!node->is_leaf_page()) {
            maintain_child(node, node->get_size() - 1);
        }
    } else {
        // neighbor_node是node的前驱结点：neighbor在左，node在右，从neighbor末尾借一个键值对放到node开头
        int last = neighbor_node->get_size() - 1;
        node->insert_pair(0, neighbor_node->get_key(last), *neighbor_node->get_rid(last));
        neighbor_node->erase_pair(last);
        if (!node->is_leaf_page()) {
            maintain_child(node, 0);
        }
    }
    // 借用后node和neighbor_node各自的首key都可能发生变化（node若之前为空，首key更是从无到有），
    // 统一交给maintain_parent向上修正父节点及祖先节点中的分隔key，避免遗漏边界情况
    maintain_parent(node);
    maintain_parent(neighbor_node);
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
    (void)transaction;
    (void)root_is_latched;
    // index是调用方传入时node在parent中的下标：若index=0，说明neighbor_node在node右边，
    // 需要交换二者，保证合并时neighbor_node（保留）在左，node（释放）在右
    if (index == 0) {
        std::swap(*neighbor_node, *node);
        index = 1;  // 交换后，将被释放的结点在parent中的下标固定为1
    }
    IxNodeHandle *left = *neighbor_node;
    IxNodeHandle *right = *node;

    int left_old_size = left->get_size();
    left->insert_pairs(left_old_size, right->get_key(0), right->get_rid(0), right->get_size());
    if (right->is_leaf_page()) {
        // 叶子结点合并前先修正叶子链表的前驱/后继指针，并同步file_hdr_.last_leaf_
        erase_leaf(right);
        if (file_hdr_->last_leaf_ == right->get_page_no()) {
            file_hdr_->last_leaf_ = left->get_page_no();
        }
    } else {
        // 内部结点合并后，被移动过来的孩子结点的父指针需要重新指向left
        for (int i = 0; i < right->get_size(); ++i) {
            maintain_child(left, left_old_size + i);
        }
    }

    // 从parent中删除指向right的键值对（right结点已经不存在了）
    (*parent)->erase_pair(index);

    release_node_handle(*right);
    buffer_pool_manager_->unpin_page(right->get_page_id(), true);
    buffer_pool_manager_->delete_page(right->get_page_id());
    delete right;
    *node = nullptr;

    return (*parent)->get_size() < (*parent)->get_min_size();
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
    Rid result = *node->get_rid(iid.slot_no);
    buffer_pool_manager_->unpin_page(node->get_page_id(), false);  // unpin it!
    delete node;
    return result;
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
    auto [node, root_is_latched] = find_leaf_page(key, Operation::FIND, nullptr);
    (void)root_is_latched;
    while (true) {
        int slot = node->lower_bound(key);
        if (slot < node->get_size()) {
            Iid iid = {.page_no = node->get_page_no(), .slot_no = slot};
            buffer_pool_manager_->unpin_page(node->get_page_id(), false);
            delete node;
            return iid;
        }
        if (node->get_next_leaf() == IX_LEAF_HEADER_PAGE) {
            Iid iid = {.page_no = node->get_page_no(), .slot_no = node->get_size()};
            buffer_pool_manager_->unpin_page(node->get_page_id(), false);
            delete node;
            return iid;
        }
        page_id_t next_page_no = node->get_next_leaf();
        buffer_pool_manager_->unpin_page(node->get_page_id(), false);
        delete node;
        node = fetch_node(next_page_no);
    }
}

/**
 * @brief FindLeafPage + upper_bound（叶子节点版）
 * 返回叶子节点中第一个 > key 的位置的 Iid。
 * 
 * 注意：IxNodeHandle::upper_bound 从 l=1 开始，是为内部节点设计的。
 * 叶子节点需要从 l=0 开始，所以这里在叶子上直接做二分查找。
 */
Iid IxIndexHandle::upper_bound(const char *key) {
    auto [node, root_is_latched] = find_leaf_page(key, Operation::FIND, nullptr);
    (void)root_is_latched;
    while (true) {
        int slot = node->upper_bound(key);
        if (slot < node->get_size()) {
            Iid iid = {.page_no = node->get_page_no(), .slot_no = slot};
            buffer_pool_manager_->unpin_page(node->get_page_id(), false);
            delete node;
            return iid;
        }
        if (node->get_next_leaf() == IX_LEAF_HEADER_PAGE) {
            Iid iid = {.page_no = node->get_page_no(), .slot_no = node->get_size()};
            buffer_pool_manager_->unpin_page(node->get_page_id(), false);
            delete node;
            return iid;
        }
        page_id_t next_page_no = node->get_next_leaf();
        buffer_pool_manager_->unpin_page(node->get_page_id(), false);
        delete node;
        node = fetch_node(next_page_no);
    }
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
    IxNodeHandle *node = fetch_node(file_hdr_->first_leaf_);
    while (node->get_size() == 0 && node->get_next_leaf() != IX_LEAF_HEADER_PAGE) {
        page_id_t next_page_no = node->get_next_leaf();
        buffer_pool_manager_->unpin_page(node->get_page_id(), false);
        delete node;
        node = fetch_node(next_page_no);
    }
    Iid iid = {.page_no = node->get_page_no(), .slot_no = 0};
    if (node->get_size() == 0) {
        iid.slot_no = node->get_size();
    }
    buffer_pool_manager_->unpin_page(node->get_page_id(), false);
    delete node;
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
    IxNodeHandle *node;
    file_hdr_->num_pages_++;

    PageId new_page_id = {.fd = fd_, .page_no = INVALID_PAGE_ID};
    // 从3开始分配page_no，第一次分配之后，new_page_id.page_no=3，file_hdr_.num_pages=4
    Page *page = buffer_pool_manager_->new_page(&new_page_id);
    node = new IxNodeHandle(file_hdr_, page);
    return node;
}

/**
 * @brief 从node开始更新其父节点的第一个key，一直向上更新直到根节点
 *
 * @param node
 */
void IxIndexHandle::maintain_parent(IxNodeHandle *node) {
    if (node->get_parent_page_no() == IX_NO_PAGE) {
        return;
    }
    IxNodeHandle *parent = fetch_node(node->get_parent_page_no());
    int rank = parent->find_child(node);
    char *parent_key = parent->get_key(rank);
    char *child_first_key = node->get_key(0);
    if (memcmp(parent_key, child_first_key, file_hdr_->col_tot_len_) != 0) {
        memcpy(parent_key, child_first_key, file_hdr_->col_tot_len_);  // 修改了parent node
        if (rank == 0) {
            maintain_parent(parent);
        }
    }
    // unpin不能放在assert里：NDEBUG构建会把assert整个删掉导致页面pin泄漏
    buffer_pool_manager_->unpin_page(parent->get_page_id(), true);
    delete parent;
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