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
// 文件作用：B+ 树索引实现。
//   节点操作 —— lower_bound / upper_bound / insert / erase（IxNodeHandle）
//   索引操作 —— get_value / insert_entry / delete_entry / bulk_load（批量自底向上建树）
//   导航维护 —— find_leaf_page_guard 两阶段定位（写路径收集祖先）、split /
//               insert_into_parent、maintain_parent（叶首键变化上抛更新父分隔键）
//   慢路径诊断 —— IdxSlowDiagEnabled / IdxSlowMs（RMDB_SLOW_DIAG=1 时打印
//               单条索引语句超阈值 STALL，RMDB_IDX_SLOW_MS 默认 1000ms）
// ============================================================================

#include "ix_index_handle.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>

#include "ix_scan.h"

// 慢路径诊断（RMDB_SLOW_DIAG=1）：单次索引 insert/get 超阈值（RMDB_IDX_SLOW_MS，
// 默认 1000ms）时打印，用于定位 32 客户端下索引路径的单语句 STALL。
static bool IdxSlowDiagEnabled() {
    static const bool enabled = [] {
        const char *e = std::getenv("RMDB_SLOW_DIAG");
        return e != nullptr && e[0] != '0';
    }();
    return enabled;
}
static int IdxSlowMs() {
    static const int ms = [] {
        const char *e = std::getenv("RMDB_IDX_SLOW_MS");
        return e != nullptr ? std::max(1, std::atoi(e)) : 1000;
    }();
    return ms;
}
// 相对启动的毫秒时钟（诊断打印用）
static long long idx_now_ms() {
    static const auto t0 = std::chrono::steady_clock::now();
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now() - t0).count();
}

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
 * @note 注意此处的范围从1开始，是为内部节点设计的（内部节点第0个key是占位符）。
 *       叶子上需要 l=0 起始的上界二分，请使用 IxIndexHandle::upper_bound_internal 内的内联二分。
 */
int IxNodeHandle::upper_bound(const char *target) const {
    // 二分查找第一个>target的key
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

int IxNodeHandle::find_child_by_first_key(const char *child_first_key) const {
    assert(page_hdr->num_key > 0);
    int rid_idx = upper_bound(child_first_key) - 1;
    if (rid_idx < 0) {
        rid_idx = 0;
    }
    while (rid_idx > 0 &&
           ix_compare(get_key(rid_idx - 1), child_first_key, file_hdr->col_types_, file_hdr->col_lens_) == 0) {
        --rid_idx;
    }
    return rid_idx;
}

bool IxNodeHandle::has_high_key() const {
    if (is_tombstone() || is_free_page()) {
        return false;
    }
    page_id_t link = right_link();
    if (is_leaf_page()) {
        return link != IX_LEAF_HEADER_PAGE && link != IX_NO_PAGE;
    }
    return link != IX_NO_PAGE;
}

/**
 * @brief 判断 key 是否属于本节点（false 表示应沿右链跳到右兄弟）
 * 墓碑/空闲页恒返回 false；无 high key（最右叶）恒返回 true；
 * 本节点最大 key 已越过 high key 视为分裂中间态，key 仍归本节点。
 */
bool IxNodeHandle::key_belongs_here(const char *key) const {
    if (is_tombstone() || is_free_page()) {
        return false;
    }
    if (!has_high_key()) {
        return true;
    }
    // 本节点最大 key 已越过 high key（分裂中间态），此时 key 仍属于本节点，交给调用方处理
    if (get_size() > 0 &&
        ix_compare(get_key(get_size() - 1), high_key(), file_hdr->col_types_, file_hdr->col_lens_) > 0) {
        return true;
    }
    return ix_compare(key, high_key(), file_hdr->col_types_, file_hdr->col_lens_) < 0;
}

/**
 * @brief 调试断言：校验节点结构一致性（仅 NDEBUG 关闭时生效）
 * 检查 file_hdr/page 非空、size 在 [0, max] 内、空闲页 size 为 0、
 * 墓碑仅出现在叶且 size 为 0、右链/叶链指针合法且不自指。
 */
void IxNodeHandle::assert_valid() const {
#ifndef NDEBUG
    assert(file_hdr != nullptr);
    assert(page != nullptr);
    assert(get_physical_key_capacity() == get_max_size() + 1);
    assert(get_size() >= 0 && get_size() <= get_max_size());

    if (is_free_page()) {
        assert(get_size() == 0);
        return;
    }
    if (is_tombstone()) {
        assert(is_leaf_page());
        assert(get_size() == 0);
    }

    page_id_t link = right_link();
    if (link != IX_NO_PAGE && link != IX_LEAF_HEADER_PAGE) {
        assert(link >= IX_INIT_ROOT_PAGE);
        assert(link != get_page_no());
    }
    if (is_leaf_page()) {
        assert(link == IX_LEAF_HEADER_PAGE || link == IX_NO_PAGE || link >= IX_INIT_ROOT_PAGE);
    } else {
        assert(link == IX_NO_PAGE || link >= IX_INIT_ROOT_PAGE);
    }
#endif
}

/**
 * @brief 用于叶子结点根据key来查找该结点中的键值对
 * 值value作为传出参数，函数返回是否查找成功
 *
 * @param key 目标key
 * @param[out] value 传出参数，目标key对应的Rid
 * @return 目标key是否存在
 */
bool IxNodeHandle::leaf_lookup(const char *key, Rid *value) {
    int pos = lower_bound(key);
    if (pos < get_size() &&
        ix_compare(get_key(pos), key, file_hdr->col_types_, file_hdr->col_lens_) == 0) {
        if (value != nullptr) {
            *value = get_rid(pos);
        }
        return true;
    }
    return false;
}

/**
 * 用于内部结点（非叶子节点）查找目标key所在的孩子结点（子树）
 * @param key 目标key
 * @return page_id_t 目标key所在的孩子节点（子树）的存储页面编号
 */
page_id_t IxNodeHandle::internal_lookup(const char *key) const {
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
    assert(n >= 0);
    assert(get_size() + n <= get_max_size());

    // 获取当前位置的key和rid指针
    char *cur_key = get_key(pos);
    Rid *cur_rid = get_rid_ptr(pos);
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
    int pos = lower_bound(key);

    // 检查key是否已存在（唯一性约束）
    if (pos < page_hdr->num_key &&
        ix_compare(key, get_key(pos), file_hdr->col_types_, file_hdr->col_lens_) == 0) {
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
    Rid *cur_rid = get_rid_ptr(pos);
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
    int pos = lower_bound(key);

    // 如果找到了key，删除它
    if (pos < page_hdr->num_key &&
        ix_compare(key, get_key(pos), file_hdr->col_types_, file_hdr->col_lens_) == 0) {
        erase_pair(pos);
    }

    return page_hdr->num_key;
}

/**
 * @brief 打开索引文件句柄：读 0 页文件头反序列化为 file_hdr_。
 * 关键：fd2pageno 为纯内存计数器，重启后归零，若从 0 开始分配页号会在崩溃恢复
 * redo 分裂时复用既有 B+ 树节点页 → 树结构损坏。故分配起点取
 * max(文件头 num_pages_, 物理文件页数)，保证新页永远落在既有树之外。
 */
IxIndexHandle::IxIndexHandle(DiskManager *disk_manager, BufferPoolManager *buffer_pool_manager, int fd)
    : disk_manager_(disk_manager), buffer_pool_manager_(buffer_pool_manager), fd_(fd) {
    // init file_hdr_
    char* buf = new char[PAGE_SIZE];
    memset(buf, 0, PAGE_SIZE);
    disk_manager_->read_page(fd, IX_FILE_HDR_PAGE, buf, PAGE_SIZE);
    file_hdr_ = new IxFileHdr();
    file_hdr_->deserialize(buf);
    delete[] buf;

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
 * @brief 从给定 root 出发查找指定键所在的叶子结点。
 *
 * B1b 页级 latch 版：全程至多持一个节点的 Shared latch（下行即释放父），
 * 沿右链/tombstone 跳转处理并发分裂的中间态。不持整树锁（root_page 由调用方
 * 传入：读路径用 root_page_no() 短暂持 shared_lock 读取；写路径在已持
 * unique_lock 时直接读 file_hdr_->root_page_）。
 *
 * @param root_page 起始根节点页号
 * @param key 要查找的目标key值
 * @param operation 查找到目标键值对后要进行的操作类型
 * @param transaction 事务参数（保留，未使用）
 * @param find_first 为 true 时沿 prev_leaf 链回跳找同 key 的首叶（处理墓碑/重复 key）
 * @param ancestors 非空时收集下行路径上的内部节点 page_no（供写路径 insert_into_parent 使用）
 * @return [目标叶子 guard] 与 [root_is_latched]（恒 false，本实现不再整树加锁）
 * @note 返回的 guard 持有页级 Shared latch，调用方在 guard 析构时自动解锁+unpin
 */
std::pair<IxNodeHandleGuard, bool> IxIndexHandle::find_leaf_page_guard(page_id_t root_page, const char *key,
                                                                       Operation operation, Transaction *transaction,
                                                                       bool find_first,
                                                                       std::vector<page_id_t> *ancestors,
                                                                       bool take_tree_lock) const {
    (void)operation;
    (void)transaction;
    // 对齐 tree_latch_ 语义：读路径下探全程持树读锁（shared），与写路径
    // （insert_entry/delete_entry 的 unique_lock）互斥 —— 导航期间树结构不可变，
    // 杜绝"并发分裂中间态 → key_belongs_here 右链跳转 → 死循环"（云端 Payment
    // batch 卡死 60,000s 的根因方向）。写路径已持 unique_lock（find_leaf_page_for_write
    // 传 take_tree_lock=false），std::shared_mutex 不可重入，故按调用方决定。
    std::shared_lock<std::shared_mutex> tree_lock(root_latch_, std::defer_lock);
    if (take_tree_lock) {
        tree_lock.lock();
    }
    if (root_page == IX_NO_PAGE) {
        return std::make_pair(IxNodeHandleGuard{}, false);
    }
    IxNodeHandleGuard node = fetch_node_guard(root_page, LatchMode::Shared);
    // 防御：下探步数上限（正常树高 < 32；4096 足够容纳右链跳跃，超限即结构损坏/死循环）
    const int kMaxDescentSteps = 4096;
    int descent_steps = 0;
    while (true) {
        if (++descent_steps > kMaxDescentSteps) {
            throw InternalError("IxIndexHandle::find_leaf_page_guard: descent exceeded max steps (corrupted tree)");
        }
        // 跳过墓碑节点（防御：本阶段在线 delete 不产生墓碑，但扫描/恢复路径可能残留）
        while (node->is_tombstone()) {
            page_id_t next_page_no = node->right_link();
            if (next_page_no == IX_NO_PAGE || next_page_no == IX_LEAF_HEADER_PAGE) {
                return std::make_pair(IxNodeHandleGuard{}, false);
            }
            node.reset();
            node = fetch_node_guard(next_page_no, LatchMode::Shared);
        }
        // 并发分裂中间态：key 不属于本节点则沿右链跳转到右兄弟
        while (!node->key_belongs_here(key)) {
            page_id_t next_page_no = node->right_link();
            if (next_page_no == IX_NO_PAGE || next_page_no == IX_LEAF_HEADER_PAGE) {
                return std::make_pair(std::move(node), false);
            }
            node.reset();
            node = fetch_node_guard(next_page_no, LatchMode::Shared);
        }
        if (node->is_leaf_page()) {
            break;
        }
        // 内部节点：取孩子下行（若提供 ancestors 则收集当前内部节点）
        page_id_t child_page_no = node->internal_lookup(key);
        if (ancestors != nullptr) {
            ancestors->push_back(node->get_page_no());
        }
        node.reset();
        node = fetch_node_guard(child_page_no, LatchMode::Shared);
    }
    if (find_first) {
        // 沿 prev_leaf 链回跳：找第一个首 key 与目标 key 相同的叶（跳过墓碑/空叶）
        while (node->get_prev_leaf() != IX_LEAF_HEADER_PAGE && node->get_size() > 0 &&
               ix_compare(node->get_key(0), key, file_hdr_->col_types_, file_hdr_->col_lens_) == 0) {
            page_id_t current_page_no = node->get_page_no();
            page_id_t prev_leaf = node->get_prev_leaf();
            node.reset();
            IxNodeHandleGuard prev = fetch_node_guard(prev_leaf, LatchMode::Shared);
            while (prev->is_tombstone()) {
                page_id_t prev_next = prev->right_link();
                if (prev_next == IX_NO_PAGE || prev_next == IX_LEAF_HEADER_PAGE || prev_next == current_page_no) {
                    break;
                }
                prev.reset();
                prev = fetch_node_guard(prev_next, LatchMode::Shared);
            }
            if (prev->is_tombstone()) {
                prev.reset();
                node = fetch_node_guard(current_page_no, LatchMode::Shared);
                break;
            }
            if (prev->get_size() == 0 ||
                ix_compare(prev->get_key(prev->get_size() - 1), key, file_hdr_->col_types_, file_hdr_->col_lens_) != 0) {
                prev.reset();
                node = fetch_node_guard(current_page_no, LatchMode::Shared);
                break;
            }
            node = std::move(prev);
        }
    }
    return std::make_pair(std::move(node), false);
}

/**
 * @brief 用于查找指定键在叶子结点中的对应的值result
 *
 * @param key 查找的目标key值
 * @param result 用于存放结果的容器
 * @param transaction 事务指针（保留，未使用）
 * @return bool 返回目标键值对是否存在
 */
bool IxIndexHandle::get_value(const char *key, std::vector<Rid> *result, Transaction *transaction) {
    (void)transaction;
    // 读路径：仅短暂持树 shared_lock 读取 root_page_，随后持页级 Shared latch 下行
    auto [leaf, _] = find_leaf_page_guard(root_page_no(), key, Operation::FIND, nullptr, false);
    if (!leaf) {
        return false;
    }
    // 收集目标叶及其右邻叶中与该 key 精确相等的全部 rid（ get_value
    // 语义：非唯一索引下同一 key 可能因分裂/重分配分布在相邻两叶，只扫单叶会漏行）。
    // 持叶级 Shared latch 期间叶内容稳定，lower_bound + 全键相等校验即可定位。
    bool found = false;
    while (true) {
        // 跳过墓碑/空叶（防御：并发分裂留下的中间态）
        while (leaf && (leaf->is_tombstone() || leaf->get_size() == 0)) {
            page_id_t next_page_no = safe_next_leaf(leaf.get());
            if (next_page_no == IX_NO_PAGE || next_page_no == IX_LEAF_HEADER_PAGE) {
                return found;
            }
            leaf.reset();
            leaf = fetch_node_guard(next_page_no, LatchMode::Shared);
        }
        if (!leaf) {
            return found;
        }
        int pos = leaf->lower_bound(key);
        while (pos < leaf->get_size() &&
               ix_compare(leaf->get_key(pos), key, file_hdr_->col_types_, file_hdr_->col_lens_) == 0) {
            if (result != nullptr) {
                result->push_back(leaf->get_rid(pos));
            }
            found = true;
            ++pos;
        }
        // 若本叶还有更大 key（pos 未到 size），则后续叶的 key 只会更大，无需继续
        if (pos < leaf->get_size()) {
            break;
        }
        // 本叶已扫到末尾：若同 key 条目可能延伸到右邻叶，则继续沿右链收集
        page_id_t next_page_no = safe_next_leaf(leaf.get());
        if (next_page_no == IX_NO_PAGE || next_page_no == IX_LEAF_HEADER_PAGE) {
            break;
        }
        leaf.reset();
        leaf = fetch_node_guard(next_page_no, LatchMode::Shared);
    }
    return found;
}

/**
 * @brief  将传入的一个node拆分(Split)成两个结点，在node的右边生成一个新结点new node
 * @param node 需要拆分的结点（必须已持 Exclusive latch）
 * @return 拆分得到的new_node（Exclusive latch，调用方负责最终释放）
 * @note 本函数执行完毕后，原node和new node都保持 Exclusive latch，由调用方管理
 */
IxNodeHandleGuard IxIndexHandle::split(IxNodeHandleGuard &node) {
    assert(node.latch_mode() == LatchMode::Exclusive);
    // 创建新节点（默认崩溃安全：逐节点 flush + 同步文件头）
    IxNodeHandleGuard new_node = create_node_guard(LatchMode::Exclusive);
    new_node->page_hdr->next_free_page_no = IX_NO_PAGE;
    new_node->page_hdr->parent = node->get_parent_page_no();
    new_node->page_hdr->num_key = 0;
    new_node->page_hdr->is_leaf = node->is_leaf_page();
    new_node->page_hdr->prev_leaf = IX_NO_PAGE;
    new_node->page_hdr->next_leaf = IX_NO_PAGE;

    // 继承右链与 high key
    page_id_t old_right_link = node->right_link();
    bool inherit_high_key = node->has_high_key();
    std::vector<char> inherited_high_key(file_hdr_->col_tot_len_);
    if (inherit_high_key) {
        memcpy(inherited_high_key.data(), node->high_key(), file_hdr_->col_tot_len_);
    }

    // 右半部分移入新节点（split_index = size/2），原节点保留左半
    int split_index = node->get_size() / 2;
    int move_count = node->get_size() - split_index;
    new_node->insert_pairs(0, node->get_key(split_index), node->get_rid_ptr(split_index), move_count);
    node->set_size(split_index);
    new_node->set_right_link(old_right_link);
    if (inherit_high_key) {
        new_node->set_high_key(inherited_high_key.data());
    }
    node->set_high_key(new_node->get_key(0));
    node->set_right_link(new_node->get_page_no());
    new_node.mark_dirty();

    if (node->is_leaf_page()) {
        // 维护叶子双向链表
        new_node->set_prev_leaf(node->get_page_no());
        if (old_right_link != IX_LEAF_HEADER_PAGE && old_right_link != IX_NO_PAGE) {
            IxNodeHandleGuard next = fetch_node_guard(old_right_link, LatchMode::Exclusive);
            if (!inherit_high_key && next->get_size() > 0) {
                new_node->set_high_key(next->get_key(0));
            }
            next->set_prev_leaf(new_node->get_page_no());
            next.mark_dirty();
        } else {
            // 原节点是最右叶：更新文件头 last_leaf_（写路径已持 unique_lock）
            update_last_leaf_page_no(new_node->get_page_no());
        }
        node.mark_dirty();
    } else {
        // 内部节点分裂：维护 new_node 孩子的父指针
        for (int i = 0; i < new_node->get_size(); ++i) {
            maintain_child(&new_node.get(), i);
        }
        node.mark_dirty();
    }
    node->assert_valid();
    new_node->assert_valid();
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
 * @param ancestors 写路径下行时收集的祖先页号列表（back = 叶的父），递归分裂父节点时逐层使用
 * @note 调用方必须已持树 unique_lock；本函数内可能短暂持多个 Exclusive latch（split 语义）
 */
void IxIndexHandle::insert_into_parent(IxNodeHandleGuard &old_node, const char *key, IxNodeHandleGuard &new_node,
                                       Transaction *transaction, std::vector<page_id_t> *ancestors) {
    (void)transaction;
    assert(old_node.latch_mode() == LatchMode::Exclusive);
    assert(new_node.latch_mode() == LatchMode::Exclusive);
    bool split_current_root = old_node->get_page_no() == file_hdr_->root_page_ &&
                              (ancestors == nullptr || ancestors->empty());
    if (split_current_root) {
        // 分裂的是根：新建一层根
        IxNodeHandleGuard root = create_node_guard(LatchMode::Exclusive);
        root->page_hdr->next_free_page_no = IX_NO_PAGE;
        root->page_hdr->parent = IX_NO_PAGE;
        root->page_hdr->num_key = 0;
        root->page_hdr->is_leaf = false;
        root->page_hdr->prev_leaf = IX_NO_PAGE;
        root->page_hdr->next_leaf = IX_NO_PAGE;
        Rid old_child{old_node->get_page_no(), -1};
        Rid new_child{new_node->get_page_no(), -1};
        root->insert_pair(0, old_node->get_key(0), old_child);
        root->insert_pair(1, key, new_child);
        old_node->set_parent_page_no(root->get_page_no());
        new_node->set_parent_page_no(root->get_page_no());
        update_root_page_no(root->get_page_no());
        old_node.mark_dirty();
        new_node.mark_dirty();
        root.mark_dirty();
        return;
    }
    // 取父节点页号：优先用 ancestors（back），否则用 old_node 的父指针
    page_id_t parent_page_no = IX_NO_PAGE;
    if (ancestors != nullptr && !ancestors->empty()) {
        parent_page_no = ancestors->back();
        ancestors->pop_back();
    }
    if (parent_page_no == IX_NO_PAGE) {
        parent_page_no = old_node->get_parent_page_no();
    }
    // 沿右链查找真正包含 old_node 的父节点（父可能已分裂/父指针过时）
    IxNodeHandleGuard parent = fetch_parent_for_child(parent_page_no, old_node->get_page_no());
    if (!parent) {
        throw InternalError("IxIndexHandle::insert_into_parent could not find parent downlink");
    }
    int child_idx = parent->find_child_index(old_node->get_page_no());
    assert(child_idx >= 0);
    Rid new_child{new_node->get_page_no(), -1};
    parent->insert_pair(child_idx + 1, key, new_child);
    new_node->set_parent_page_no(parent->get_page_no());
    new_node.mark_dirty();
    parent.mark_dirty();
    // 父节点也满：递归分裂父
    if (parent->get_size() >= parent->get_max_size()) {
        IxNodeHandleGuard new_parent = split(parent);
        insert_into_parent(parent, new_parent->get_key(0), new_parent, transaction, ancestors);
    }
}

/**
 * @brief 将指定键值对插入到B+树中
 * @param (key, value) 要插入的键值对
 * @param transaction 事务指针（保留，未使用）
 * @return page_id_t 插入到的叶结点的page_no；IX_NO_PAGE 表示 key 已存在（唯一性冲突）
 *
 * B1b 两阶段写路径：① 共享下行定位叶并收集 ancestors → ② 排他重取目标叶 + 右链重试。
 * 保守策略：本函数全程持树 unique_lock（写与写仍互斥），仅页级 latch 让读路径并行。
 */
page_id_t IxIndexHandle::insert_entry(const char *key, const Rid &value, Transaction *transaction) {
    const auto t_entry0 = std::chrono::steady_clock::now();
    std::unique_lock<std::shared_mutex> guard(root_latch_);  // 写路径：排他，RAII 异常安全释放
    const auto t_lock_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                               std::chrono::steady_clock::now() - t_entry0).count();
    if (IdxSlowDiagEnabled() && t_lock_ms >= 100) {
        fprintf(stderr, "[IDX-WAIT] t=%lld idx=%p op=insert wait_ms=%lld\n",
                idx_now_ms(), (void*)this, t_lock_ms);
    }
    std::vector<page_id_t> ancestors;
    IxNodeHandleGuard leaf = find_leaf_page_for_write(key, &ancestors);
    if (!leaf) {
        throw InternalError("find_leaf_page_for_write returned null leaf");
    }
    assert(leaf.latch_mode() == LatchMode::Exclusive);
    // 唯一性检查：key 已存在则返回失败标志
    if (leaf->leaf_lookup(key, nullptr)) {
        return IX_NO_PAGE;
    }
    leaf->insert(key, value);
    leaf.mark_dirty();
    page_id_t target_page_no = leaf->get_page_no();
    // 节点满则分裂并向上传播；否则若新 key 插入叶首（成为该叶最小 key），
    // 父节点中指向该叶的分隔键过时，需沿父链维护（ insert_entry 的
    // else-if maintain_parent 分支）。缺此维护时从根导航 internal_lookup 会
    // 进入错误子树 → 点查 miss 返回 0 行。
    if (leaf->get_size() >= leaf->get_max_size()) {
        if (IdxSlowDiagEnabled()) {
            fprintf(stderr, "[IDX-SPLIT] t=%lld idx=%p op=insert\n", idx_now_ms(), (void*)this);
        }
        IxNodeHandleGuard new_leaf = split(leaf);
        if (ix_compare(key, new_leaf->get_key(0), file_hdr_->col_types_, file_hdr_->col_lens_) >= 0) {
            target_page_no = new_leaf->get_page_no();
        }
        insert_into_parent(leaf, new_leaf->get_key(0), new_leaf, transaction, &ancestors);
    } else if (leaf->lower_bound(key) == 0) {
        maintain_parent(&leaf.get());
    }
    if (IdxSlowDiagEnabled()) {
        const long long total_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                       std::chrono::steady_clock::now() - t_entry0).count();
        if (total_ms >= IdxSlowMs()) {
            fprintf(stderr, "[SLOW-IDX-INSERT] took_ms=%lld lock_wait_ms=%lld leaf_page=%d\n",
                    total_ms, t_lock_ms, target_page_no);
        }
    }
    return target_page_no;
}

/**
 * @brief 从 (key, rid) 列表批量构建整棵 B+ 树（自底向上，O(N)）
 *
 * 取代崩溃恢复阶段"全表扫描 + 逐条 insert_entry"的 O(N log N) 重建：
 * 排序后先填叶子层，再逐层向上构建内部节点，最后设置根节点。
 * 每个节点设置 right_link 与 high_key（B1b 右链跳转所需）。
 * 首/末叶子写入 file_hdr_->first_leaf_/last_leaf_，保证 IxScan 遍历正常。
 *
 * @param entries 待构建的键值对列表，会被原地排序。enforce_unique=false 时，
 *        相邻重复 key 保留最先出现者（与逐条 insert_entry 的"重复即跳过"语义一致）。
 * @param enforce_unique 为 true 时若检测到重复 key 抛出异常
 */
void IxIndexHandle::bulk_load(std::vector<std::pair<std::string, Rid>> &entries, bool enforce_unique) {
    std::unique_lock<std::shared_mutex> guard(root_latch_);  // 写路径：排他，RAII 异常安全释放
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
        // bulk_load 持树 unique_lock，节点不逐页刷盘（最后统一 flush_all_pages + flush_file_hdr）
        IxNodeHandleGuard leaf = create_node_guard(LatchMode::None, /*flush_immediately=*/false);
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
            // 把前一个叶子的 next 指针接到当前叶子，并设置 high key
            IxNodeHandleGuard prev = fetch_node_guard(prev_leaf, LatchMode::None);
            prev->set_next_leaf(cur_page);
            prev->set_high_key(leaf->get_key(0));
            prev.mark_dirty();
        } else {
            file_hdr_->first_leaf_ = cur_page;
        }
        leaf.mark_dirty();
        leaves.push_back(cur_page);
        prev_leaf = cur_page;
    }
    file_hdr_->last_leaf_ = leaves.back();

    auto t_phase1 = std::chrono::steady_clock::now();

    // ---- Phase 2: 逐层构建内部节点 ----
    // 每个内部节点的 key[i] = 第 i+1 个孩子的最小 key（第 0 个 key 为占位符，
    // 与 upper_bound 从 l=1 开始的语义一致），value_at(i) = 第 i 个孩子的 page_no。
    // 内部节点用 right_link（复用 next_leaf 字段）连接同层兄弟。
    std::vector<page_id_t> current_level = std::move(leaves);
    while (current_level.size() > 1) {
        std::vector<page_id_t> next_level;
        next_level.reserve(current_level.size() / node_load_limit + 1);
        size_t i = 0;
        page_id_t prev_internal = IX_NO_PAGE;
        while (i < current_level.size()) {
            IxNodeHandleGuard internal = create_node_guard(LatchMode::None, /*flush_immediately=*/false);
            internal->page_hdr->next_free_page_no = IX_NO_PAGE;
            internal->page_hdr->parent = IX_NO_PAGE;
            internal->page_hdr->num_key = 0;
            internal->page_hdr->is_leaf = false;
            internal->page_hdr->prev_leaf = IX_NO_PAGE;
            internal->page_hdr->next_leaf = IX_NO_PAGE;

            int count = 0;
            while (i < current_level.size() && count < node_load_limit) {
                page_id_t child_no = current_level[i];
                IxNodeHandleGuard child = fetch_node_guard(child_no, LatchMode::None);
                internal->set_key(count, child->get_key(0));
                internal->set_rid(count, Rid{child_no, -1});
                child->set_parent_page_no(internal->get_page_no());
                child.mark_dirty();
                ++count;
                ++i;
            }
            internal->set_size(count);
            page_id_t cur_page = internal->get_page_no();
            if (prev_internal != IX_NO_PAGE) {
                // 复用 next_leaf 字段作为内部节点的右链，并设置 high key
                IxNodeHandleGuard prev = fetch_node_guard(prev_internal, LatchMode::None);
                prev->set_right_link(cur_page);
                prev->set_high_key(internal->get_key(0));
                prev.mark_dirty();
            }
            internal.mark_dirty();
            next_level.push_back(cur_page);
            prev_internal = cur_page;
        }
        current_level = std::move(next_level);
    }

    auto t_phase2 = std::chrono::steady_clock::now();

    // ---- Phase 3: 设置根节点 ----
    update_root_page_no(current_level[0]);
    IxNodeHandleGuard root = fetch_node_guard(current_level[0], LatchMode::None);
    root->set_parent_page_no(IX_NO_PAGE);
    root.mark_dirty();

    // 全量落盘：create_node_guard 已逐节点分配页并持久化文件头（崩溃安全），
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
 * @param transaction 事务指针（保留，未使用）
 *
 * B1b 语义：只删叶内 key，不做节点合并/回收（删除不合并）。
 * 空叶保留在叶子链表上，扫描通过跳过空叶保证遍历正确性。
 */
bool IxIndexHandle::delete_entry(const char *key, Transaction *transaction) {
    (void)transaction;
    const auto t_del0 = std::chrono::steady_clock::now();
    std::unique_lock<std::shared_mutex> guard(root_latch_);  // 写路径：排他，RAII 异常安全释放
    const auto t_lock_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                               std::chrono::steady_clock::now() - t_del0).count();
    if (IdxSlowDiagEnabled() && t_lock_ms >= 100) {
        fprintf(stderr, "[IDX-WAIT] t=%lld idx=%p op=delete wait_ms=%lld\n",
                idx_now_ms(), (void*)this, t_lock_ms);
    }
    std::vector<page_id_t> ancestors;
    IxNodeHandleGuard leaf = find_leaf_page_for_write(key, &ancestors);
    if (!leaf) {
        return false;
    }
    assert(leaf.latch_mode() == LatchMode::Exclusive);
    int old_size = leaf->get_size();
    int new_size = leaf->remove(key);
    bool removed = new_size != old_size;
    if (removed) {
        leaf.mark_dirty();
        // 保留空叶在链上：删除不合并、不产生墓碑、不回收页。
        // 空叶仍是合法的 B+ 树路由节点，可接受后续同范围插入。
    }
    return removed;
}

/**
 * @brief 按 (key, rid) 精确删除B+树中的键值对（ ）
 * @param key 要删除的key值
 * @param value 要删除条目的 rid（非唯一索引下同 key 有多条时必须精确匹配）
 * @param transaction 事务指针（保留，未使用）
 *
 * 从 key 所在的叶开始沿右链扫描所有与 key 相等的条目，删除 rid 精确匹配者。
 * 与 key-only delete_entry 的区别：回滚路径（abort INSERT/唯一冲突/键变化
 * UPDATE 删旧键/DELETE）必须删除"本行自己的条目"——若只按 key 删会误删同
 * key 的其他物理行条目（并发点查漏行 / 返回错误 rid 的根因）。B1b 语义一致：
 * 只删叶内条目，不做节点合并/回收，空叶保留在链上。
 */
bool IxIndexHandle::delete_entry(const char *key, const Rid &value, Transaction *transaction) {
    (void)transaction;
    const auto t_del0 = std::chrono::steady_clock::now();
    std::unique_lock<std::shared_mutex> guard(root_latch_);  // 写路径：排他，RAII 异常安全释放
    const auto t_lock_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                               std::chrono::steady_clock::now() - t_del0).count();
    if (IdxSlowDiagEnabled() && t_lock_ms >= 100) {
        fprintf(stderr, "[IDX-WAIT] t=%lld idx=%p op=delete2 wait_ms=%lld\n",
                idx_now_ms(), (void*)this, t_lock_ms);
    }
    std::vector<page_id_t> ancestors;
    IxNodeHandleGuard leaf = find_leaf_page_for_write(key, &ancestors);
    if (!leaf) {
        return false;
    }
    assert(leaf.latch_mode() == LatchMode::Exclusive);
    int chain_steps = 0;
    while (true) {
        if (++chain_steps > 4096) {
            throw InternalError("IxIndexHandle::delete_entry(key,rid): leaf chain exceeded max steps (corrupted tree)");
        }
        int pos = leaf->lower_bound(key);
        while (pos < leaf->get_size()) {
            if (ix_compare(leaf->get_key(pos), key, file_hdr_->col_types_, file_hdr_->col_lens_) != 0) {
                break;  // 本叶后续键均大于 key：需沿右链继续检查
            }
            Rid rid = leaf->get_rid(pos);
            if (rid.page_no == value.page_no && rid.slot_no == value.slot_no) {
                leaf->erase_pair(pos);
                leaf.mark_dirty();
                return true;
            }
            ++pos;
        }
        // 沿右链推进：跳过空叶/墓碑叶（与 IxScan 遍历语义一致）
        page_id_t next = leaf->get_next_leaf();
        if (next == IX_LEAF_HEADER_PAGE || next == IX_NO_PAGE) {
            break;
        }
        IxNodeHandleGuard next_leaf = fetch_next_live_leaf(next, LatchMode::Exclusive);
        if (!next_leaf) {
            break;
        }
        // 右叶最小键已大于 key ⇒ 后续叶不可能再命中（叶链键单调不减）
        if (next_leaf->get_size() > 0 &&
            ix_compare(next_leaf->get_key(0), key, file_hdr_->col_types_, file_hdr_->col_lens_) > 0) {
            break;
        }
        leaf = std::move(next_leaf);
    }
    return false;
}

/**
 * @brief 读取文件头 root_page_（读路径用，短暂持 shared_lock）
 */
page_id_t IxIndexHandle::root_page_no() const {
    std::shared_lock<std::shared_mutex> tree_lock(root_latch_);
    return file_hdr_->root_page_;
}

/**
 * @brief 自链保护：next_leaf 指向自身说明链表损坏
 */
page_id_t IxIndexHandle::safe_next_leaf(const IxNodeHandle &node) const {
    page_id_t next_leaf = node.get_next_leaf();
    if (next_leaf == node.get_page_no()) {
        throw InternalError("IxIndexHandle detected self-linked leaf");
    }
    return next_leaf;
}

/**
 * @brief 从 page_no 开始沿右链跳过墓碑/空叶，返回第一个 live 叶（无则返回空 guard）
 */
IxNodeHandleGuard IxIndexHandle::fetch_next_live_leaf(page_id_t page_no, LatchMode latch_mode) const {
    const int kMaxChainSteps = 4096;
    int chain_steps = 0;
    while (page_no != IX_LEAF_HEADER_PAGE && page_no != IX_NO_PAGE) {
        if (++chain_steps > kMaxChainSteps) {
            throw InternalError("IxIndexHandle::fetch_next_live_leaf: leaf chain exceeded max steps (corrupted tree)");
        }
        IxNodeHandleGuard node = fetch_node_guard(page_no, latch_mode);
        if (!node->is_tombstone() && node->get_size() > 0) {
            return node;
        }
        page_no = safe_next_leaf(node.get());
        node.reset();
    }
    return IxNodeHandleGuard{};
}

/**
 * @brief 内部实现（无整树锁，仅页级 shared latch）：FindLeafPage + lower_bound
 */
Iid IxIndexHandle::lower_bound_internal(const char *key) const {
    auto [leaf, _] = find_leaf_page_guard(root_page_no(), key, Operation::FIND, nullptr, true);
    if (!leaf) {
        return leaf_end_internal();
    }
    // 防御：叶链推进步数上限（正常跨页有限，超限即右链损坏/死循环）
    const int kMaxLeafSteps = 4096;
    int leaf_steps = 0;
    while (true) {
        if (++leaf_steps > kMaxLeafSteps) {
            throw InternalError("IxIndexHandle::lower_bound_internal: leaf chain exceeded max steps (corrupted tree)");
        }
        int pos = leaf->lower_bound(key);
        if (pos < leaf->get_size()) {
            return Iid{leaf->get_page_no(), pos};
        }
        if (leaf->get_next_leaf() == IX_LEAF_HEADER_PAGE || leaf->get_next_leaf() == IX_NO_PAGE) {
            leaf.reset();
            return leaf_end_internal();
        }
        page_id_t next_leaf = safe_next_leaf(leaf.get());
        leaf.reset();
        leaf = fetch_next_live_leaf(next_leaf, LatchMode::Shared);
        if (!leaf) {
            return leaf_end_internal();
        }
    }
}

/**
 * @brief 内部实现（无整树锁，仅页级 shared latch）：FindLeafPage + upper_bound（叶子版）
 */
Iid IxIndexHandle::upper_bound_internal(const char *key) const {
    auto [leaf, _] = find_leaf_page_guard(root_page_no(), key, Operation::FIND, nullptr, true);
    if (!leaf) {
        return leaf_end_internal();
    }
    // 防御：叶链推进步数上限（正常跨页有限，超限即右链损坏/死循环）
    const int kMaxLeafSteps = 4096;
    int leaf_steps = 0;
    while (true) {
        if (++leaf_steps > kMaxLeafSteps) {
            throw InternalError("IxIndexHandle::upper_bound_internal: leaf chain exceeded max steps (corrupted tree)");
        }
        // 叶子节点的 upper_bound：第一个 > key 的位置，从 l=0 开始
        // （不能用 IxNodeHandle::upper_bound，它是为内部节点占位符 key[0] 设计的）
        int l = 0, r = leaf->get_size();
        while (l < r) {
            int mid = (l + r) >> 1;
            int cmp = ix_compare(key, leaf->get_key(mid), file_hdr_->col_types_, file_hdr_->col_lens_);
            if (cmp < 0) {
                r = mid;
            } else {
                l = mid + 1;
            }
        }
        int pos = l;
        if (pos < leaf->get_size()) {
            return Iid{leaf->get_page_no(), pos};
        }
        if (leaf->get_next_leaf() == IX_LEAF_HEADER_PAGE || leaf->get_next_leaf() == IX_NO_PAGE) {
            leaf.reset();
            return leaf_end_internal();
        }
        page_id_t next_leaf = safe_next_leaf(leaf.get());
        leaf.reset();
        leaf = fetch_next_live_leaf(next_leaf, LatchMode::Shared);
        if (!leaf) {
            return leaf_end_internal();
        }
    }
}

/** @brief 薄封装：返回第一个 >= key 的 Iid（内部实现见 lower_bound_internal） */
Iid IxIndexHandle::lower_bound(const char *key) {
    return lower_bound_internal(key);
}

/** @brief 薄封装：返回第一个 > key 的 Iid（内部实现见 upper_bound_internal） */
Iid IxIndexHandle::upper_bound(const char *key) {
    return upper_bound_internal(key);
}

/**
 * @brief 返回严格小于（inclusive=false）或小于等于（inclusive=true）upper_key 的最大键值对。
 *
 * 先 find_leaf_page_guard 定位 upper_key 所在的叶子，在叶子上做 l=0 的
 * 上界（inclusive）/下界（inclusive=false）二分，取其前一个 slot；
 * 若该叶子没有更小的键，则沿 prev_leaf 链回跳（跳过空叶/墓碑叶）取最后一个 slot。
 * 用于 MIN/MAX 索引聚合执行器。
 *
 * @param upper_key 上界键（复合索引全列字节）
 * @param[out] key 找到的键（col_tot_len 字节）
 * @param[out] rid 找到的 Rid
 * @param inclusive true 时允许返回等于 upper_key 的键
 * @return 是否找到前驱（false = 树上不存在任何 <=/upper_key 的键）
 */
bool IxIndexHandle::predecessor(const char *upper_key, std::string *key, Rid *rid, bool inclusive) {
    if (upper_key == nullptr || key == nullptr || rid == nullptr) {
        return false;
    }
    // 读路径：仅页级 shared latch，无整树锁
    auto [leaf, _] = find_leaf_page_guard(root_page_no(), upper_key, Operation::FIND, nullptr, false);
    if (!leaf) {
        return false;
    }

    // 叶子节点二分：找第一个 > upper_key 的位置（inclusive），
    // 或第一个 >= upper_key 的位置（!inclusive）。前驱 = pos - 1。
    int l = 0, r = leaf->get_size();
    while (l < r) {
        int mid = (l + r) >> 1;
        int cmp = ix_compare(upper_key, leaf->get_key(mid), file_hdr_->col_types_, file_hdr_->col_lens_);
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

    // 当前叶子没有更小的键，沿 prev_leaf 链回跳（跳过空叶/墓碑叶）
    while (slot < 0) {
        page_id_t prev_leaf = leaf->get_prev_leaf();
        if (prev_leaf == IX_LEAF_HEADER_PAGE || prev_leaf == IX_NO_PAGE) {
            return false;
        }
        leaf.reset();
        leaf = fetch_node_guard(prev_leaf, LatchMode::Shared);
        while (leaf->is_tombstone() || leaf->get_size() == 0) {
            prev_leaf = leaf->get_prev_leaf();
            if (prev_leaf == IX_LEAF_HEADER_PAGE || prev_leaf == IX_NO_PAGE) {
                return false;
            }
            leaf.reset();
            leaf = fetch_node_guard(prev_leaf, LatchMode::Shared);
        }
        slot = leaf->get_size() - 1;
    }

    key->assign(leaf->get_key(slot), static_cast<size_t>(file_hdr_->col_tot_len_));
    *rid = leaf->get_rid(slot);
    return true;
}

/**
 * @brief 指向最后一个叶子的最后一个结点的后一个
 * 用处在于可以作为IxScan的最后一个
 *
 * @return Iid
 */
Iid IxIndexHandle::leaf_end_internal() const {
    page_id_t root_page;
    page_id_t last_leaf;
    {
        std::shared_lock<std::shared_mutex> tree_lock(root_latch_);
        root_page = file_hdr_->root_page_;
        last_leaf = file_hdr_->last_leaf_;
    }
    if (root_page == IX_NO_PAGE || last_leaf == IX_LEAF_HEADER_PAGE || last_leaf == IX_NO_PAGE) {
        return Iid{IX_LEAF_HEADER_PAGE, 0};
    }
    IxNodeHandleGuard node = fetch_node_guard(last_leaf, LatchMode::Shared);
    // 沿右链找到链表末端（last_leaf 一般是末端，防御性验证）
    while (node->get_next_leaf() != IX_LEAF_HEADER_PAGE && node->get_next_leaf() != IX_NO_PAGE) {
        page_id_t next_leaf = safe_next_leaf(node.get());
        node.reset();
        node = fetch_node_guard(next_leaf, LatchMode::Shared);
    }
    // 末端叶为空/墓碑：向左回退找最后一个 live 叶
    while (node->is_tombstone() || node->get_size() == 0) {
        page_id_t prev_leaf = node->get_prev_leaf();
        if (prev_leaf == IX_LEAF_HEADER_PAGE || prev_leaf == IX_NO_PAGE) {
            return Iid{IX_LEAF_HEADER_PAGE, 0};
        }
        node.reset();
        node = fetch_node_guard(prev_leaf, LatchMode::Shared);
    }
    return Iid{.page_no = node->get_page_no(), .slot_no = node->get_size()};
}

/**
 * @brief 指向第一个叶子的第一个结点
 * 用处在于可以作为IxScan的第一个
 *
 * @return Iid
 */
Iid IxIndexHandle::leaf_begin_internal() const {
    page_id_t root_page;
    page_id_t first_leaf;
    {
        std::shared_lock<std::shared_mutex> tree_lock(root_latch_);
        root_page = file_hdr_->root_page_;
        first_leaf = file_hdr_->first_leaf_;
    }
    if (root_page == IX_NO_PAGE || first_leaf == IX_LEAF_HEADER_PAGE || first_leaf == IX_NO_PAGE) {
        return Iid{IX_LEAF_HEADER_PAGE, 0};
    }
    IxNodeHandleGuard node = fetch_node_guard(first_leaf, LatchMode::Shared);
    // 首叶为空/墓碑：沿右链跳过
    while (node->is_tombstone() || node->get_size() == 0) {
        page_id_t next_leaf = safe_next_leaf(node.get());
        if (next_leaf == IX_LEAF_HEADER_PAGE || next_leaf == IX_NO_PAGE) {
            return Iid{IX_LEAF_HEADER_PAGE, 0};
        }
        node.reset();
        node = fetch_node_guard(next_leaf, LatchMode::Shared);
    }
    return Iid{.page_no = node->get_page_no(), .slot_no = 0};
}

/** @brief 薄封装：返回扫描结束位置（内部实现见 leaf_end_internal） */
Iid IxIndexHandle::leaf_end() const {
    return leaf_end_internal();
}

/** @brief 薄封装：返回扫描起始位置（内部实现见 leaf_begin_internal） */
Iid IxIndexHandle::leaf_begin() const {
    return leaf_begin_internal();
}

/**
 * @brief 获取一个指定结点
 *
 * @param page_no
 * @return IxNodeHandleGuard
 * @note pin the page，guard 析构时自动解锁+unpin
 */
IxNodeHandleGuard IxIndexHandle::fetch_node_guard(int page_no, LatchMode latch_mode) const {
    if (page_no == IX_NO_PAGE || page_no == IX_LEAF_HEADER_PAGE) {
        throw InternalError("IxIndexHandle::fetch_node_guard called with sentinel page");
    }
    Page *page = buffer_pool_manager_->fetch_page(PageId{fd_, page_no});
    if (page == nullptr) {
        throw InternalError("BufferPoolManager::fetch_page failed in IxIndexHandle::fetch_node_guard");
    }
    return IxNodeHandleGuard(buffer_pool_manager_, file_hdr_, page, latch_mode);
}

/**
 * @brief 创建一个新结点
 *
 * @return IxNodeHandleGuard
 * @note pin the page，guard 析构时自动解锁+unpin
 * 注意：对于Index的处理是，删除某个页面后，认为该被删除的页面是free_page
 * 而first_free_page实际上就是最新被删除的页面，初始为IX_NO_PAGE
 * 在最开始插入时，一直是create node，那么first_page_no一直没变，一直是IX_NO_PAGE
 * 与Record的处理不同，Record将未插入满的记录页认为是free_page
 * @note 调用方必须已持树 unique_lock（file_hdr_->num_pages_++ 不加锁）
 */
IxNodeHandleGuard IxIndexHandle::create_node_guard(LatchMode latch_mode, bool flush_immediately) {
    file_hdr_->num_pages_++;

    PageId new_page_id = {.fd = fd_, .page_no = INVALID_PAGE_ID};
    // 从3开始分配page_no，第一次分配之后，new_page_id.page_no=3，file_hdr_.num_pages=4
    Page *page = buffer_pool_manager_->new_page(&new_page_id);
    if (page == nullptr) {
        throw InternalError("BufferPoolManager::new_page failed in IxIndexHandle::create_node_guard");
    }

    if (flush_immediately) {
        // 新节点立即落盘 + 同步索引文件头（page 0）：
        // 1) 保证任何已被刷盘的节点引用的子节点都存在于物理文件——崩溃后 redo 导航
        //    绝不会遇到"父节点指向但磁盘缺失"的空白页（否则会把零页当内部节点继续下钻）；
        // 2) 文件头 num_pages 随分配持久化，配合构造函数中 max(num_pages, 物理页数)
        //    的分配起点，重启后新节点永远落在既有节点范围之外。
        buffer_pool_manager_->flush_page(new_page_id);
        flush_file_hdr();
    }

    return IxNodeHandleGuard(buffer_pool_manager_, file_hdr_, page, latch_mode);
}

/**
 * @brief 持久化索引文件头（0 页）。每次分配新页（create_node_guard）后调用，
 * 使崩溃恢复的页分配起点（构造函数 max(num_pages_, 物理页数)）保持正确。
 */
void IxIndexHandle::flush_file_hdr() {
    int len = file_hdr_->tot_len_;
    char* buf = new char[len];
    file_hdr_->serialize(buf);
    disk_manager_->write_page(fd_, IX_FILE_HDR_PAGE, buf, len);
    delete[] buf;
}

/**
 * @brief 从 parent_page_no 开始（沿右链）查找包含 child_page_no 的父节点
 *
 * 写路径内部使用：父节点可能已分裂，child 的父指针可能过时，
 * 因此从起点沿右链验证 find_child_index(child) >= 0 直到找到真正的父。
 * @return 父节点 guard（Exclusive latch），找不到则返回空 guard
 */
IxNodeHandleGuard IxIndexHandle::fetch_parent_for_child(page_id_t parent_page_no, page_id_t child_page_no) const {
    if (parent_page_no == IX_NO_PAGE || parent_page_no == IX_LEAF_HEADER_PAGE) {
        return IxNodeHandleGuard{};
    }
    IxNodeHandleGuard parent = fetch_node_guard(parent_page_no, LatchMode::Exclusive);
    while (parent && parent->find_child_index(child_page_no) < 0) {
        page_id_t next_parent = parent->right_link();
        if (next_parent == IX_NO_PAGE || next_parent == IX_LEAF_HEADER_PAGE) {
            return IxNodeHandleGuard{};
        }
        parent.reset();
        parent = fetch_node_guard(next_parent, LatchMode::Exclusive);
    }
    return parent;
}

/**
 * @brief 写路径内部：两阶段定位目标叶（调用方必须已持树 unique_lock）
 *
 * 阶段一：页级 Shared latch 从根下行，收集 ancestors（内部节点页号列表）；
 * 阶段二：释放共享锁后，对目标叶重取 Exclusive latch，并用 key_belongs_here
 * 沿右链重试（处理并发分裂后 key 实际落入右兄弟的中间态）。
 *
 * @return 目标叶 guard（Exclusive latch），找不到则返回空 guard
 */
IxNodeHandleGuard IxIndexHandle::find_leaf_page_for_write(const char *key, std::vector<page_id_t> *ancestors) const {
    if (ancestors != nullptr) {
        ancestors->clear();
    }
    // 已持树 unique_lock：直接读 file_hdr_->root_page_（不再加锁），
    // 传 take_tree_lock=false 避免 std::shared_mutex 重入
    auto [candidate, _] = find_leaf_page_guard(file_hdr_->root_page_, key, Operation::FIND, nullptr, false, ancestors,
                                               false);
    if (!candidate) {
        return IxNodeHandleGuard{};
    }
    assert(candidate.latch_mode() == LatchMode::Shared);
    page_id_t leaf_page_no = candidate->get_page_no();
    candidate.reset();

    // 阶段二：排他重取目标叶 + 右链重试
    IxNodeHandleGuard leaf = fetch_node_guard(leaf_page_no, LatchMode::Exclusive);
    while (leaf && !leaf->key_belongs_here(key)) {
        page_id_t next_page_no = leaf->right_link();
        if (next_page_no == IX_NO_PAGE || next_page_no == IX_LEAF_HEADER_PAGE) {
            if (leaf->is_tombstone()) {
                return IxNodeHandleGuard{};
            }
            break;
        }
        leaf.reset();
        leaf = fetch_node_guard(next_page_no, LatchMode::Exclusive);
    }
    assert(!leaf || leaf->is_leaf_page());
    return leaf;
}

/**
 * @brief 将node的第child_idx个孩子结点的父节点置为node
 */
void IxIndexHandle::maintain_child(IxNodeHandle *node, int child_idx) {
    if (!node->is_leaf_page()) {
        //  Current node is inner node, load its child and set its parent to current node
        int child_page_no = node->value_at(child_idx);
        IxNodeHandleGuard child = fetch_node_guard(child_page_no, LatchMode::None);
        child->set_parent_page_no(node->get_page_no());
        child.mark_dirty();
    }
}

/**
 * @brief 从 node 开始沿父链向上更新父节点的分隔键（ maintain_parent 语义）
 *
 * node 的首 key 发生变化（新键插入叶首 / 删除后叶首键变大）时，父节点中指向该
 * child 的 key 必须同步更新，否则从根导航 internal_lookup 可能进入错误子树
 * （父分隔键过时 → 点查 miss 返回 0 行）。逐层上抛直到根或 key 已一致。
 * 调用方必须已持有树 unique_lock（写路径）。内部节点第 0 个 key 是占位符，
 * 但其值仍代表首孩子的首 key，上抛时以此继续，保证链路完整。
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
        IxNodeHandleGuard parent = fetch_node_guard(parent_page_no, LatchMode::Exclusive);
        if (!parent) {
            break;
        }
        int rank = parent->find_child_index(curr_page_no);
        if (rank < 0) {
            break;
        }
        char *parent_key = parent->get_key(rank);
        if (memcmp(parent_key, first_key.data(), file_hdr_->col_tot_len_) == 0) {
            break;
        }
        memcpy(parent_key, first_key.data(), file_hdr_->col_tot_len_);
        parent.mark_dirty();
        curr_page_no = parent->get_page_no();
        parent_page_no = parent->get_parent_page_no();
        memcpy(first_key.data(), parent->get_key(0), file_hdr_->col_tot_len_);
    }
}
