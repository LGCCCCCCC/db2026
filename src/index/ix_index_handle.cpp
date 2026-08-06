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
#include <chrono>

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
    // 二分查找第一个>target的key
    // 注意：从 l=1 开始，是因为内部节点的第0个 key 是占位符，
    // 所有比 key[0] 小的值都走第0个子节点，不需要比较 key[0]。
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
    // 在内部节点中查找key应该去哪个子节点
    // upper_bound找到第一个>key的位置，然后-1就是<=key的最大位置
    int pos = upper_bound(key) - 1;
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
    
    // 崩溃恢复的关键：fd2pageno 是纯内存计数器，进程重启后归零。
    // 若恢复后仍从 0/1 开始分配页号，redo 重放索引插入触发分裂时，
    // 新节点会复用磁盘上已有的 B+ 树节点页（页1叶子链表头、页2根节点、
    // 以及所有既有数据页），父节点 child 指针被打乱 → find_child 断言失败
    // （SIGABRT，即"中断数据库后直接重启"的崩溃）。因此分配起点取
    // "磁盘上既有树的实际范围"：max(文件头记录的 num_pages, 物理文件页数)，
    // 保证新分配的节点永远落在既有数据之外。
    int physical_pages = disk_manager_->get_file_size(disk_manager_->get_file_name(fd)) / PAGE_SIZE;
    disk_manager_->set_fd2pageno(fd, std::max(file_hdr_->num_pages_, physical_pages));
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
    // 并发控制：root_latch_ 必须由【调用方】以 RAII (std::lock_guard) 方式持有，
    // 保证任何异常路径都能释放，避免 latch 泄漏导致其他连接线程永久阻塞。
    // 因此这里不再手动 lock，返回的 is_root_locked 恒为 false（调用方不需再手动 unlock）。
    // 注意：所有 public 入口方法（get_value/insert_entry/delete_entry/lower_bound/
    // upper_bound/leaf_end）都已在函数开头用 lock_guard 持有 root_latch_。
    
    // 获取根节点
    IxNodeHandle *node = fetch_node(file_hdr_->root_page_);
    
    // 从根节点开始向下查找
    while (!node->is_leaf_page()) {
        page_id_t child_page_no;
        if (find_first) {
            // 找第一个叶子
            child_page_no = node->value_at(0);
        } else {
            // 根据key找对应的子节点
            child_page_no = node->internal_lookup(key);
        }
        
        IxNodeHandle *child = fetch_node(child_page_no);
        buffer_pool_manager_->unpin_page(node->get_page_id(), false);
        delete node;
        node = child;
    }
    
    // is_root_locked=false：锁由调用方的 lock_guard 持有，调用方无需再 unlock。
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
    std::lock_guard<std::recursive_mutex> guard(root_latch_);  // RAII：异常安全释放
    // 获取叶子节点
    auto [leaf_node, is_root_locked] = find_leaf_page(key, Operation::FIND, transaction, false);
    
    // 在叶子节点中查找
    Rid *rid;
    if (leaf_node->leaf_lookup(key, &rid)) {
        result->emplace_back(*rid);
        buffer_pool_manager_->unpin_page(leaf_node->get_page_id(), false);
        delete leaf_node;
        if (is_root_locked) root_latch_.unlock();
        return true;
    }
    
    buffer_pool_manager_->unpin_page(leaf_node->get_page_id(), false);
    delete leaf_node;
    if (is_root_locked) root_latch_.unlock();
    return false;
}

/**
 * @brief  将传入的一个node拆分(Split)成两个结点，在node的右边生成一个新结点new node
 * @param node 需要拆分的结点
 * @return 拆分得到的new_node
 * @note need to unpin the new node outside
 * 注意：本函数执行完毕后，原node和new node都需要在函数外面进行unpin
 */
IxNodeHandle *IxIndexHandle::split(IxNodeHandle *node) {
    // 创建新节点
    IxNodeHandle *new_node = create_node();
    
    // 计算分裂点（平均分配）
    int split_point = node->get_min_size();
    
    // 初始化新节点
    new_node->page_hdr->num_key = 0;
    new_node->page_hdr->is_leaf = node->is_leaf_page();
    new_node->page_hdr->parent = node->get_parent_page_no();
    
    // 如果是叶子节点，维护叶子链表
    if (node->is_leaf_page()) {
        new_node->set_prev_leaf(node->get_page_no());
        new_node->set_next_leaf(node->get_next_leaf());
        node->set_next_leaf(new_node->get_page_no());
        
        // 更新下一个叶子的prev指针
        if (new_node->get_next_leaf() != IX_LEAF_HEADER_PAGE) {
            IxNodeHandle *next_leaf = fetch_node(new_node->get_next_leaf());
            next_leaf->set_prev_leaf(new_node->get_page_no());
            buffer_pool_manager_->unpin_page(next_leaf->get_page_id(), true);
        }
    }
    
    // 将右半部分的键值对移到新节点
    int copy_size = node->get_size() - split_point;
    new_node->insert_pairs(0, node->get_key(split_point), node->get_rid(split_point), copy_size);
    
    // 更新原节点的大小
    node->set_size(split_point);
    
    // 如果是内部节点，维护孩子节点的父指针
    if (!new_node->is_leaf_page()) {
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
    std::lock_guard<std::recursive_mutex> guard(root_latch_);  // RAII：异常安全释放
    // 查找应该插入的叶子节点
    auto [leaf_node, is_root_locked] = find_leaf_page(key, Operation::INSERT, transaction, false);
    
    int old_size = leaf_node->get_size();
    // 在叶子节点中插入键值对（会检查唯一性）
    int new_size = leaf_node->insert(key, value);
    
    // 如果size没变，说明key重复
    if (new_size == old_size) {
        buffer_pool_manager_->unpin_page(leaf_node->get_page_id(), false);
        delete leaf_node;
        if (is_root_locked) root_latch_.unlock();
        return IX_NO_PAGE;  // 返回失败标志
    }
    
    page_id_t return_page_id = leaf_node->get_page_no();
    
    // 如果节点满了，需要分裂
    if (leaf_node->get_size() >= leaf_node->get_max_size()) {
        IxNodeHandle *new_node = split(leaf_node);
        
        // 如果是最右叶子节点，更新file_hdr
        if (leaf_node->get_page_no() == file_hdr_->last_leaf_) {
            file_hdr_->last_leaf_ = new_node->get_page_no();
        }
        
        // 向上插入
        insert_into_parent(leaf_node, new_node->get_key(0), new_node, transaction);
        
        // 判断插入的key在哪个节点
        if (ix_compare(key, new_node->get_key(0), file_hdr_->col_types_, file_hdr_->col_lens_) >= 0) {
            return_page_id = new_node->get_page_no();
        }
        
        buffer_pool_manager_->unpin_page(new_node->get_page_id(), true);
        delete new_node;
    }
    
    buffer_pool_manager_->unpin_page(leaf_node->get_page_id(), true);
    delete leaf_node;
    if (is_root_locked) root_latch_.unlock();
    return return_page_id;
}

/**
 * @brief 从 (key, rid) 列表批量构建整棵 B+ 树（自底向上，O(N)）
 *
 * 取代崩溃恢复阶段"全表扫描 + 逐条 insert_entry"的 O(N log N) 重建：
 * 排序后先填叶子层，再逐层向上构建内部节点，最后设置根节点。
 * 首/末叶子写入 file_hdr_->first_leaf_/last_leaf_，保证 IxScan 遍历正常。
 *
 * @param entries 待构建的键值对列表，会被原地排序。enforce_unique=false 时，
 *        相邻重复 key 保留最先出现者（与逐条 insert_entry 的"重复即跳过"语义一致）。
 * @param enforce_unique 为 true 时若检测到重复 key 抛出异常
 */
void IxIndexHandle::bulk_load(std::vector<std::pair<std::string, Rid>> &entries, bool enforce_unique) {
    std::lock_guard<std::recursive_mutex> guard(root_latch_);  // RAII：异常安全释放
    if (entries.empty()) {
        return;  // 保留 create_index 建好的空树
    }

    // 1. 排序：(key, page_no, slot_no)，保证查找/扫描的确定性顺序
    std::sort(entries.begin(), entries.end(), [this](const auto &a, const auto &b) {
        int cmp = ix_compare(a.first.data(), b.first.data(), file_hdr_->col_types_, file_hdr_->col_lens_);
        if (cmp != 0) return cmp < 0;
        if (a.second.page_no != b.second.page_no) return a.second.page_no < b.second.page_no;
        return a.second.slot_no < b.second.slot_no;
    });

    // 2. 去重（keep-first）或唯一性校验
    if (enforce_unique) {
        for (size_t i = 1; i < entries.size(); ++i) {
            if (ix_compare(entries[i - 1].first.data(), entries[i].first.data(),
                           file_hdr_->col_types_, file_hdr_->col_lens_) == 0) {
                throw RMDBError("Duplicate key");
            }
        }
    } else {
        size_t w = 0;
        for (size_t r = 0; r < entries.size(); ++r) {
            // 与"已保留的最后一个元素"比较：重复即跳过（保留最先出现者）。
            // 注意不能比较 entries[r-1]——它可能已被前面的 std::move 置为 moved-from。
            if (w > 0 && ix_compare(entries[w - 1].first.data(), entries[r].first.data(),
                                    file_hdr_->col_types_, file_hdr_->col_lens_) == 0) {
                continue;
            }
            if (w != r) entries[w] = std::move(entries[r]);
            ++w;
        }
        entries.resize(w);
    }

    // 每个节点装载的上限：为后续 insert 预留空间，避免批量装载后立刻触发分裂
    int node_load_limit = std::max(2, file_hdr_->btree_order_ - 1);
    file_hdr_->first_free_page_no_ = IX_NO_PAGE;

    auto t_sort0 = std::chrono::steady_clock::now();

    // ---- Phase 1: 构建叶子层（自底向上） ----
    std::vector<page_id_t> leaves;
    leaves.reserve(entries.size() / node_load_limit + 1);
    size_t idx = 0;
    page_id_t prev_leaf = IX_LEAF_HEADER_PAGE;
    while (idx < entries.size()) {
        IxNodeHandle *leaf = create_node(/*flush_immediately=*/false);
        leaf->page_hdr->next_free_page_no = IX_NO_PAGE;
        leaf->page_hdr->parent = IX_NO_PAGE;
        leaf->page_hdr->num_key = 0;
        leaf->page_hdr->is_leaf = true;
        leaf->page_hdr->prev_leaf = prev_leaf;
        leaf->page_hdr->next_leaf = IX_LEAF_HEADER_PAGE;

        int count = 0;
        while (idx < entries.size() && count < node_load_limit) {
            leaf->set_key(count, entries[idx].first.data());
            leaf->set_rid(count, entries[idx].second);
            ++idx;
            ++count;
        }
        leaf->set_size(count);
        page_id_t cur_page = leaf->get_page_no();
        if (prev_leaf != IX_LEAF_HEADER_PAGE) {
            // 把前一个叶子的 next 指针接到当前叶子
            IxNodeHandle *prev = fetch_node(prev_leaf);
            prev->set_next_leaf(cur_page);
            buffer_pool_manager_->unpin_page(prev->get_page_id(), true);
            delete prev;
        } else {
            file_hdr_->first_leaf_ = cur_page;
        }
        buffer_pool_manager_->unpin_page(leaf->get_page_id(), true);
        delete leaf;
        leaves.push_back(cur_page);
        prev_leaf = cur_page;
    }
    file_hdr_->last_leaf_ = leaves.back();

    auto t_phase1 = std::chrono::steady_clock::now();

    // ---- Phase 2: 逐层构建内部节点 ----
    // 每个内部节点的 key[i] = 第 i+1 个孩子的最小 key（第 0 个 key 为占位符，
    // 与 upper_bound 从 l=1 开始的语义一致），value_at(i) = 第 i 个孩子的 page_no。
    std::vector<page_id_t> current_level = std::move(leaves);
    while (current_level.size() > 1) {
        std::vector<page_id_t> next_level;
        next_level.reserve(current_level.size() / node_load_limit + 1);
        size_t i = 0;
        page_id_t prev_internal = IX_NO_PAGE;
        while (i < current_level.size()) {
            IxNodeHandle *internal = create_node(/*flush_immediately=*/false);
            internal->page_hdr->next_free_page_no = IX_NO_PAGE;
            internal->page_hdr->parent = IX_NO_PAGE;
            internal->page_hdr->num_key = 0;
            internal->page_hdr->is_leaf = false;
            internal->page_hdr->prev_leaf = IX_NO_PAGE;
            internal->page_hdr->next_leaf = IX_NO_PAGE;

            int count = 0;
            while (i < current_level.size() && count < node_load_limit) {
                page_id_t child_no = current_level[i];
                IxNodeHandle *child = fetch_node(child_no);
                internal->set_key(count, child->get_key(0));
                internal->set_rid(count, Rid{child_no, -1});
                child->set_parent_page_no(internal->get_page_no());
                buffer_pool_manager_->unpin_page(child->get_page_id(), true);
                delete child;
                ++count;
                ++i;
            }
            internal->set_size(count);
            page_id_t cur_page = internal->get_page_no();
            if (prev_internal != IX_NO_PAGE) {
                // 复用 next_leaf 字段作为内部节点的右链（与 IxPageHdr 布局一致）
                IxNodeHandle *prev = fetch_node(prev_internal);
                prev->set_next_leaf(cur_page);
                buffer_pool_manager_->unpin_page(prev->get_page_id(), true);
                delete prev;
            }
            buffer_pool_manager_->unpin_page(internal->get_page_id(), true);
            delete internal;
            next_level.push_back(cur_page);
            prev_internal = cur_page;
        }
        current_level = std::move(next_level);
    }

    auto t_phase2 = std::chrono::steady_clock::now();

    // ---- Phase 3: 设置根节点 ----
    update_root_page_no(current_level[0]);
    IxNodeHandle *root = fetch_node(current_level[0]);
    root->set_parent_page_no(IX_NO_PAGE);
    buffer_pool_manager_->unpin_page(root->get_page_id(), true);
    delete root;

    // 全量落盘：create_node 已逐节点刷过空页并持久化文件头（崩溃安全），
    // 这里再把本次写入的真实内容统一刷一遍，保证磁盘上的树完整一致。
    buffer_pool_manager_->flush_all_pages(fd_);
    flush_file_hdr();

    std::cerr << "[Recovery]     bulk inner: total=" << entries.size()
              << " sort_ms=" << std::chrono::duration_cast<std::chrono::milliseconds>(t_phase1 - t_sort0).count()
              << " nodes_ms=" << std::chrono::duration_cast<std::chrono::milliseconds>(t_phase2 - t_phase1).count()
              << " flush_ms=" << std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t_phase2).count()
              << std::endl;
}

/**
 * @brief 用于删除B+树中含有指定key的键值对
 * @param key 要删除的key值
 * @param transaction 事务指针
 */
bool IxIndexHandle::delete_entry(const char *key, Transaction *transaction) {
    std::lock_guard<std::recursive_mutex> guard(root_latch_);  // RAII：异常安全释放
    // 获取叶子节点
    auto [leaf_node, is_root_locked] = find_leaf_page(key, Operation::DELETE, transaction, false);
    
    int old_size = leaf_node->get_size();
    // 删除键值对
    int new_size = leaf_node->remove(key);
    
    // 如果size没变，说明key不存在
    if (new_size == old_size) {
        buffer_pool_manager_->unpin_page(leaf_node->get_page_id(), false);
        delete leaf_node;
        if (is_root_locked) root_latch_.unlock();
        return false;
    }
    
    // 删除后可能需要合并或重分配
    bool is_delete = coalesce_or_redistribute(leaf_node, transaction, &is_root_locked);
    
    buffer_pool_manager_->unpin_page(leaf_node->get_page_id(), true);
    delete leaf_node;
    if (is_root_locked) root_latch_.unlock();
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
    // 如果是根节点
    if (node->is_root_page()) {
        return adjust_root(node);
    }
    
    // 如果节点大小>=最小值，不需要处理
    if (node->get_size() >= node->get_min_size()) {
        return false;
    }
    
    // 获取父节点和兄弟节点
    IxNodeHandle *parent = fetch_node(node->get_parent_page_no());
    int index = parent->find_child(node);
    
    // 优先选择左兄弟
    int neighbor_index = (index == 0) ? 1 : index - 1;
    IxNodeHandle *neighbor = fetch_node(parent->value_at(neighbor_index));
    
    // 判断是重分配还是合并
    if (node->get_size() + neighbor->get_size() >= node->get_min_size() * 2) {
        // 重分配
        redistribute(neighbor, node, parent, index);
        buffer_pool_manager_->unpin_page(parent->get_page_id(), true);
        buffer_pool_manager_->unpin_page(neighbor->get_page_id(), true);
        return false;
    } else {
        // 合并
        bool result = coalesce(&neighbor, &node, &parent, index, transaction, root_is_latched);
        buffer_pool_manager_->unpin_page(parent->get_page_id(), true);
        buffer_pool_manager_->unpin_page(neighbor->get_page_id(), true);
        return result;
    }
}

/**
 * @brief 用于当根结点被删除了一个键值对之后的处理
 * @param old_root_node 原根节点
 * @return bool 根结点是否需要被删除
 * @note size of root page can be less than min size and this method is only called within coalesce_or_redistribute()
 */
bool IxIndexHandle::adjust_root(IxNodeHandle *old_root_node) {
    // 如果是叶子节点且大小为0
    if (old_root_node->is_leaf_page() && old_root_node->get_size() == 0) {
        file_hdr_->root_page_ = IX_INIT_ROOT_PAGE;
        return false;
    }
    
    // 如果是内部节点且只有一个孩子
    if (!old_root_node->is_leaf_page() && old_root_node->get_size() == 1) {
        page_id_t child_page_no = old_root_node->remove_and_return_only_child();
        file_hdr_->root_page_ = child_page_no;
        
        // 更新新根的父指针
        IxNodeHandle *new_root = fetch_node(child_page_no);
        new_root->set_parent_page_no(IX_NO_PAGE);
        buffer_pool_manager_->unpin_page(new_root->get_page_id(), true);
        
        // 释放旧根
        release_node_handle(*old_root_node);
        return true;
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
    // index==0: node在左，neighbor在右
    if (index == 0) {
        // 从neighbor(右)拿第一个给node(左)
        node->insert_pair(node->get_size(), neighbor_node->get_key(0), *neighbor_node->get_rid(0));
        neighbor_node->erase_pair(0);
        
        // 更新父节点中指向neighbor的key
        parent->set_key(index + 1, neighbor_node->get_key(0));
        
        // 如果是内部节点，维护孩子
        if (!node->is_leaf_page()) {
            maintain_child(node, node->get_size() - 1);
        }
    } else {
        // neighbor在左，node在右
        // 从neighbor(左)拿最后一个给node(右)
        int last_idx = neighbor_node->get_size() - 1;
        node->insert_pair(0, neighbor_node->get_key(last_idx), *neighbor_node->get_rid(last_idx));
        neighbor_node->erase_pair(last_idx);
        
        // 更新父节点中指向node的key
        parent->set_key(index, node->get_key(0));
        
        // 如果是内部节点，维护孩子
        if (!node->is_leaf_page()) {
            maintain_child(node, 0);
        }
    }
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
    // 保证neighbor在左，node在右
    if (index == 0) {
        std::swap(neighbor_node, node);
        ++index;
    }
    
    IxNodeHandle *left = *neighbor_node;
    IxNodeHandle *right = *node;
    int prev_size = left->get_size();
    
    // 将右节点的所有键值对移到左节点
    left->insert_pairs(prev_size, right->keys, right->rids, right->get_size());
    
    // 如果是内部节点，维护孩子的父指针
    if (!right->is_leaf_page()) {
        for (int i = prev_size; i < left->get_size(); ++i) {
            maintain_child(left, i);
        }
    } else {
        // 如果是叶子节点，维护叶子链表
        erase_leaf(right);
        
        // 如果right是最右叶子，更新file_hdr
        if (right->get_page_no() == file_hdr_->last_leaf_) {
            file_hdr_->last_leaf_ = left->get_page_no();
        }
    }
    
    // 释放右节点
    release_node_handle(*right);
    
    // 从父节点删除指向右节点的entry
    (*parent)->erase_pair(index);
    
    // 递归处理父节点
    return coalesce_or_redistribute(*parent, transaction, root_is_latched);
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
    std::lock_guard<std::recursive_mutex> guard(root_latch_);  // RAII：异常安全释放
    auto [leaf_node, is_root_locked] = find_leaf_page(key, Operation::FIND, nullptr, false);
    int pos = leaf_node->lower_bound(key);
    
    Iid iid;
    if (pos == leaf_node->get_size()) {
        if (leaf_node->get_page_no() == file_hdr_->last_leaf_) {
            iid = {leaf_node->get_page_no(), pos};
        } else {
            // 到下一个叶子的第一个位置
            iid = {leaf_node->get_next_leaf(), 0};
        }
    } else {
        iid = {leaf_node->get_page_no(), pos};
    }
    
    buffer_pool_manager_->unpin_page(leaf_node->get_page_id(), false);
    delete leaf_node;
    if (is_root_locked) root_latch_.unlock();
    return iid;
}

/**
 * @brief FindLeafPage + upper_bound（叶子节点版）
 * 返回叶子节点中第一个 > key 的位置的 Iid。
 * 
 * 注意：IxNodeHandle::upper_bound 从 l=1 开始，是为内部节点设计的。
 * 叶子节点需要从 l=0 开始，所以这里在叶子上直接做二分查找。
 */
Iid IxIndexHandle::upper_bound(const char *key) {
    std::lock_guard<std::recursive_mutex> guard(root_latch_);  // RAII：异常安全释放
    auto [leaf_node, is_root_locked] = find_leaf_page(key, Operation::FIND, nullptr, false);
    
    // 叶子节点的 upper_bound：第一个 > key 的位置，从 l=0 开始
    int l = 0, r = leaf_node->get_size();
    while (l < r) {
        int mid = (l + r) >> 1;
        int cmp = ix_compare(key, leaf_node->get_key(mid),
                             file_hdr_->col_types_, file_hdr_->col_lens_);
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
            // 到下一个叶子的第一个位置
            iid = {leaf_node->get_next_leaf(), 0};
        }
    } else {
        iid = {leaf_node->get_page_no(), pos};
    }
    
    buffer_pool_manager_->unpin_page(leaf_node->get_page_id(), false);
    delete leaf_node;
    if (is_root_locked) root_latch_.unlock();
    return iid;
}

/**
 * @brief 返回严格小于（inclusive=false）或小于等于（inclusive=true）upper_key 的最大键值对。
 *
 * 先 find_leaf_page 定位 upper_key 所在的叶子，在叶子上做 l=0 的
 * 上界（inclusive）/下界（inclusive=false）二分，取其前一个 slot；
 * 若该叶子没有更小的键，则沿 prev_leaf 链回跳（跳过空叶子）取最后一个 slot。
 * 用于 MIN/MAX 索引聚合执行器：MAX 从 prefix+max_suffix 开始逐次取前驱，
 * 配合前缀匹配即可在 O(log N + k) 内找到分区内最大值。
 *
 * @param upper_key 上界键（复合索引全列字节）
 * @param[out] key 找到的键（col_tot_len 字节）
 * @param[out] rid 找到的 Rid
 * @param inclusive true 时允许返回等于 upper_key 的键
 * @return 是否找到前驱（false = 树上不存在任何 <=/upper_key 的键）
 */
bool IxIndexHandle::predecessor(const char *upper_key, std::string *key, Rid *rid, bool inclusive) {
    std::lock_guard<std::recursive_mutex> guard(root_latch_);  // RAII：异常安全释放
    if (upper_key == nullptr || key == nullptr || rid == nullptr) {
        return false;
    }
    auto [leaf_node, is_root_locked] = find_leaf_page(upper_key, Operation::FIND, nullptr, false);

    // 叶子节点二分：找第一个 > upper_key 的位置（inclusive），
    // 或第一个 >= upper_key 的位置（!inclusive）。前驱 = pos - 1。
    int l = 0, r = leaf_node->get_size();
    while (l < r) {
        int mid = (l + r) >> 1;
        int cmp = ix_compare(upper_key, leaf_node->get_key(mid),
                             file_hdr_->col_types_, file_hdr_->col_lens_);
        bool key_gt_upper;
        if (inclusive) {
            key_gt_upper = (cmp < 0);   // key[mid] > upper_key
        } else {
            key_gt_upper = (cmp <= 0);  // key[mid] >= upper_key
        }
        if (key_gt_upper) {
            r = mid;
        } else {
            l = mid + 1;
        }
    }
    int slot = l - 1;

    // 当前叶子没有更小的键，沿 prev_leaf 链回跳（跳过空叶子）
    while (slot < 0) {
        page_id_t prev_leaf = leaf_node->get_prev_leaf();
        if (prev_leaf == IX_LEAF_HEADER_PAGE || prev_leaf == IX_NO_PAGE) {
            buffer_pool_manager_->unpin_page(leaf_node->get_page_id(), false);
            delete leaf_node;
            if (is_root_locked) root_latch_.unlock();
            return false;
        }
        buffer_pool_manager_->unpin_page(leaf_node->get_page_id(), false);
        delete leaf_node;
        leaf_node = fetch_node(prev_leaf);
        while (leaf_node->get_size() == 0) {
            prev_leaf = leaf_node->get_prev_leaf();
            if (prev_leaf == IX_LEAF_HEADER_PAGE || prev_leaf == IX_NO_PAGE) {
                buffer_pool_manager_->unpin_page(leaf_node->get_page_id(), false);
                delete leaf_node;
                if (is_root_locked) root_latch_.unlock();
                return false;
            }
            buffer_pool_manager_->unpin_page(leaf_node->get_page_id(), false);
            delete leaf_node;
            leaf_node = fetch_node(prev_leaf);
        }
        slot = leaf_node->get_size() - 1;
    }

    key->assign(leaf_node->get_key(slot), file_hdr_->col_tot_len_);
    *rid = *leaf_node->get_rid(slot);
    buffer_pool_manager_->unpin_page(leaf_node->get_page_id(), false);
    delete leaf_node;
    if (is_root_locked) root_latch_.unlock();
    return true;
}

/**
 * @brief 指向最后一个叶子的最后一个结点的后一个
 * 用处在于可以作为IxScan的最后一个
 *
 * @return Iid
 */
Iid IxIndexHandle::leaf_end() const {
    std::lock_guard<std::recursive_mutex> guard(root_latch_);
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
IxNodeHandle *IxIndexHandle::create_node(bool flush_immediately) {
    IxNodeHandle *node;
    file_hdr_->num_pages_++;

    PageId new_page_id = {.fd = fd_, .page_no = INVALID_PAGE_ID};
    // 从3开始分配page_no，第一次分配之后，new_page_id.page_no=3，file_hdr_.num_pages=4
    Page *page = buffer_pool_manager_->new_page(&new_page_id);
    node = new IxNodeHandle(file_hdr_, page);

    if (flush_immediately) {
        // 新节点立即落盘 + 同步索引文件头（page 0）：
        // 1) 保证任何已被刷盘的节点引用的子节点都存在于物理文件——崩溃后 redo 导航
        //    绝不会遇到"父节点指向但磁盘缺失"的空白页（否则会把零页当内部节点继续下钻）；
        // 2) 文件头 num_pages 随分配持久化，配合构造函数中 max(num_pages, 物理页数)
        //    的分配起点，重启后新节点永远落在既有节点范围之外。
        buffer_pool_manager_->flush_page(new_page_id);
        flush_file_hdr();
    }

    return node;
}

void IxIndexHandle::flush_file_hdr() {
    int len = file_hdr_->tot_len_;
    char* buf = new char[len];
    file_hdr_->serialize(buf);
    disk_manager_->write_page(fd_, IX_FILE_HDR_PAGE, buf, len);
    delete[] buf;
}

/**
 * @brief 从node开始更新其父节点的第一个key，一直向上更新直到根节点
 *
 * @param node
 */
void IxIndexHandle::maintain_parent(IxNodeHandle *node) {
    IxNodeHandle *curr = node;
    while (curr->get_parent_page_no() != IX_NO_PAGE) {
        // Load its parent
        IxNodeHandle *parent = fetch_node(curr->get_parent_page_no());
        int rank = parent->find_child(curr);
        char *parent_key = parent->get_key(rank);
        char *child_first_key = curr->get_key(0);
        if (memcmp(parent_key, child_first_key, file_hdr_->col_tot_len_) == 0) {
            assert(buffer_pool_manager_->unpin_page(parent->get_page_id(), true));
            break;
        }
        memcpy(parent_key, child_first_key, file_hdr_->col_tot_len_);  // 修改了parent node
        curr = parent;

        assert(buffer_pool_manager_->unpin_page(parent->get_page_id(), true));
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

    IxNodeHandle *next = fetch_node(leaf->get_next_leaf());
    next->set_prev_leaf(leaf->get_prev_leaf());  // 注意此处是SetPrevLeaf()
    buffer_pool_manager_->unpin_page(next->get_page_id(), true);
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
    }
}