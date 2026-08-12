/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#pragma once

// ============================================================================
// 文件头注释（2026 备赛注释工程：仅增加注释，未改动任何代码）
// ----------------------------------------------------------------------------
// 文件作用：B+ 树索引核心。含三个层次：
//   IxNodeHandle     —— 单节点视图（页内 keys/rids 布局、二分查找、
//                        insert/erase 键值对、high key / 右链 / 墓碑语义）
//   IxNodeHandleGuard—— RAII 节点句柄（页级 latch + pin 生命周期，move-only；
//                        reset() 顺序 = 解锁 → unpin，保证"锁持有期 ⊂ pin 持有期"）
//   IxIndexHandle    —— 整棵 B+ 树句柄（根/叶链、insert_entry / delete_entry /
//                        get_value / bulk_load / predecessor、lower/upper_bound，
//                        树结构锁 root_latch_ + 页级 latch，写路径两阶段定位）
// 配套定义见 ix_defs.h（文件头/页头/常量），扫描见 ix_scan.h。
// ============================================================================

#include <mutex>
#include <shared_mutex>
#include <utility>
#include <vector>

#include "ix_defs.h"
#include "transaction/transaction.h"

class IxScan;

enum class Operation { FIND = 0, INSERT, DELETE };  // 三种操作：查找、插入、删除

// B1b 页级 latch 模式：None（不加锁，仅 pin）/ Shared（共享读）/ Exclusive（排他写）
enum class LatchMode { None = 0, Shared, Exclusive };

static const bool binary_search = false;

/**
 * @brief 单列键值比较（int/float/string 三种类型按列类型分派）
 * @param a 左键值原始字节
 * @param b 右键值原始字节
 * @param type 列类型（TYPE_INT / TYPE_FLOAT / TYPE_STRING）
 * @param col_len 定长列长度（仅 string 用 memcmp 比较 col_len 字节）
 * @return -1 / 0 / 1（a<b / a==b / a>b）
 */
inline int ix_compare(const char *a, const char *b, ColType type, int col_len) {
    switch (type) {
        case TYPE_INT: {
            int ia = *(int *)a;
            int ib = *(int *)b;
            return (ia < ib) ? -1 : ((ia > ib) ? 1 : 0);
        }
        case TYPE_FLOAT: {
            float fa = *(float *)a;
            float fb = *(float *)b;
            return (fa < fb) ? -1 : ((fa > fb) ? 1 : 0);
        }
        case TYPE_STRING:
            return memcmp(a, b, col_len);
        default:
            throw InternalError("Unexpected data type");
    }
}

/**
 * @brief 复合键值比较：逐列比较（与列定义顺序一致），首列不等即返回
 * @param a 复合键原始字节（各列按 col_lens 连续拼接）
 * @param b 同上
 * @param col_types 各列类型
 * @param col_lens 各列长度
 * @return -1 / 0 / 1
 */
inline int ix_compare(const char* a, const char* b, const std::vector<ColType>& col_types, const std::vector<int>& col_lens) {
    int offset = 0;
    for(size_t i = 0; i < col_types.size(); ++i) {
        int res = ix_compare(a + offset, b + offset, col_types[i], col_lens[i]);
        if(res != 0) return res;
        offset += col_lens[i];
    }
    return 0;
}

/* 管理B+树中的每个节点 */
class IxNodeHandle {
    friend class IxIndexHandle;
    friend class IxScan;
    friend class IxReverseScan;

   private:
    const IxFileHdr *file_hdr;      // 节点所在文件的头部信息
    Page *page;                     // 存储节点的页面
    IxPageHdr *page_hdr;            // page->data的第一部分，指针指向首地址，长度为sizeof(IxPageHdr)
    char *keys;                     // page->data的第二部分，指针指向首地址，长度为file_hdr->keys_size，每个key的长度为file_hdr->col_len
    Rid *rids;                      // page->data的第三部分，指针指向首地址

   public:
    IxNodeHandle() = default;

    /** @brief 由文件头 + 页帧构造节点视图：从页内偏移映射 page_hdr/keys/rids 三段 */
    IxNodeHandle(const IxFileHdr *file_hdr_, Page *page_) : file_hdr(file_hdr_), page(page_) {
        page_hdr = reinterpret_cast<IxPageHdr *>(page->get_data());
        keys = page->get_data() + sizeof(IxPageHdr);
        rids = reinterpret_cast<Rid *>(keys + file_hdr->keys_size_);
    }

    /** @brief 返回节点当前键值对数量 */
    int get_size() const { return page_hdr->num_key; }

    /** @brief 设置节点键值对数量 */
    void set_size(int size) { page_hdr->num_key = size; }

    // B1b 语义：btree_order = 分裂触发阈值（节点 size 达到即分裂），
    // 物理槽位容量 = btree_order + 1（其中下标 btree_order 的槽位存放 high key）。
    /** @brief 物理可容纳的键值对上限（= btree_order + 1，含 high key 槽位） */
    int get_physical_key_capacity() const { return file_hdr->btree_order_ + 1; }

    /** @brief 键值对数量上限（达到即分裂） */
    int get_max_size() const { return file_hdr->btree_order_; }

    /** @brief 键值对数量下限（合并阈值参考） */
    int get_min_size() const { return get_max_size() / 2; }

    /** @brief 取第 i 个键的 int 值（仅 int 索引便利读取） */
    int key_at(int i) const { return *(int *)get_key(i); }

    /* 得到第i个孩子结点的page_no */
    page_id_t value_at(int i) const { return get_rid(i).page_no; }

    /** @brief 返回节点所在页的页号 */
    page_id_t get_page_no() const { return page->get_page_id().page_no; }

    /** @brief 返回节点所在页的 PageId */
    PageId get_page_id() const { return page->get_page_id(); }

    /** @brief 返回叶链上右邻叶页号（仅叶节点有效） */
    page_id_t get_next_leaf() const { return page_hdr->next_leaf; }

    /* 右链：复用 next_leaf 字段。叶节点为右邻叶页号，内部节点为右邻兄弟页号 */
    page_id_t right_link() const { return page_hdr->next_leaf; }

    /** @brief 返回叶链上左邻叶页号（仅叶节点有效） */
    page_id_t get_prev_leaf() const { return page_hdr->prev_leaf; }

    /** @brief 返回父节点页号 */
    page_id_t get_parent_page_no() const { return page_hdr->parent; }

    /** @brief 是否为叶节点 */
    bool is_leaf_page() const { return page_hdr->is_leaf; }

    /** @brief 是否为根节点（无父指针） */
    bool is_root_page() const { return get_parent_page_no() == INVALID_PAGE_ID; }

    /** @brief 是否为墓碑/排空叶（已从父摘除或等待回收，扫描需跳过） */
    bool is_tombstone() const {
        return page_hdr->next_free_page_no == IX_PAGE_TOMBSTONE ||
               page_hdr->next_free_page_no == IX_PAGE_DRAINING;
    }

    /** @brief 是否处于排空（回收中）状态 */
    bool is_draining() const { return page_hdr->next_free_page_no == IX_PAGE_DRAINING; }

    /** @brief 是否为空闲页（已回收，parent 字段置 IX_PAGE_FREE） */
    bool is_free_page() const { return page_hdr->parent == IX_PAGE_FREE; }

    /** @brief 标记为墓碑（逻辑删除，扫描跳过） */
    void mark_tombstone() { page_hdr->next_free_page_no = IX_PAGE_TOMBSTONE; }

    /** @brief 标记为排空中（回收过程状态） */
    void mark_draining() { page_hdr->next_free_page_no = IX_PAGE_DRAINING; }

    /** @brief 清除墓碑标记，恢复正常可用状态 */
    void clear_tombstone() { page_hdr->next_free_page_no = IX_NO_PAGE; }

    /** @brief 标记为空闲页并清空内容（next_free_page_no 接入空闲页链表） */
    void mark_free_page(page_id_t next_free_page_no) {
        page_hdr->next_free_page_no = next_free_page_no;
        page_hdr->parent = IX_PAGE_FREE;
        page_hdr->num_key = 0;
        page_hdr->is_leaf = true;
        page_hdr->prev_leaf = IX_NO_PAGE;
        page_hdr->next_leaf = IX_NO_PAGE;
    }

    /** @brief 设置叶链右邻（仅叶节点） */
    void set_next_leaf(page_id_t page_no) { page_hdr->next_leaf = page_no; }

    /** @brief 设置右链（叶节点为右邻叶，内部节点为右邻兄弟） */
    void set_right_link(page_id_t page_no) { page_hdr->next_leaf = page_no; }

    /** @brief 设置叶链左邻（仅叶节点） */
    void set_prev_leaf(page_id_t page_no) { page_hdr->prev_leaf = page_no; }

    /** @brief 设置父节点页号 */
    void set_parent_page_no(page_id_t parent) { page_hdr->parent = parent; }

    /** @brief 返回第 key_idx 个键的原始字节指针 */
    char *get_key(int key_idx) const { return keys + key_idx * file_hdr->col_tot_len_; }

    // high key 槽位：物理容量为 btree_order+1，下标 get_max_size() = btree_order 天然存在
    char *high_key() const {
        assert(get_max_size() < get_physical_key_capacity());
        return get_key(get_max_size());
    }

    /** @brief 返回第 rid_idx 个 rid（值拷贝） */
    Rid get_rid(int rid_idx) const { return rids[rid_idx]; }

    /** @brief 返回第 rid_idx 个 rid 的指针（批量移动用） */
    Rid *get_rid_ptr(int rid_idx) const { return &rids[rid_idx]; }

    /** @brief 写第 key_idx 个键 */
    void set_key(int key_idx, const char *key) { memcpy(keys + key_idx * file_hdr->col_tot_len_, key, file_hdr->col_tot_len_); }

    /** @brief 写 high key（用于右链跳转的上界判断） */
    void set_high_key(const char *key) { memcpy(high_key(), key, file_hdr->col_tot_len_); }

    /** @brief 写第 rid_idx 个 rid */
    void set_rid(int rid_idx, const Rid &rid) { rids[rid_idx] = rid; }

    /**
     * @brief 二分查找第一个 >= target 的键位置（[0, num_key)）
     * @param target 目标键
     * @return 槽位下标；全部小于 target 时返回 num_key
     */
    int lower_bound(const char *target) const;

    /**
     * @brief 二分查找第一个 > target 的键位置
     * @param target 目标键
     * @return 槽位下标；全部 <= target 时返回 num_key
     */
    int upper_bound(const char *target) const;

    // 是否有右链/right_link（决定 high key 是否有效）
    bool has_high_key() const;

    // key 是否属于本节点（false 表示需沿右链跳到右兄弟）
    bool key_belongs_here(const char *key) const;

    /** @brief 调试断言：校验节点结构一致性（仅 NDEBUG 关闭时生效） */
    void assert_valid() const;

    /** @brief 按孩子首键查找孩子槽位下标（内部节点用，找不到返回 -1） */
    int find_child_by_first_key(const char *child_first_key) const;

    /** @brief 按孩子页号查找孩子槽位下标（内部节点用，找不到返回 -1） */
    int find_child_index(page_id_t child_page_no) const {
        for (int rid_idx = 0; rid_idx < page_hdr->num_key; rid_idx++) {
            if (get_rid(rid_idx).page_no == child_page_no) {
                return rid_idx;
            }
        }
        return -1;
    }

    /** @brief 在 pos 处插入 n 个连续键值对（pos 之后的数据后移） */
    void insert_pairs(int pos, const char *key, const Rid *rid, int n);

    /** @brief 内部节点：返回 target 键应落入的孩子节点页号（upper_bound - 1） */
    page_id_t internal_lookup(const char *key) const;

    /** @brief 叶节点精确查找：key 存在则写出 rid（value 可为空）并返回 true */
    bool leaf_lookup(const char *key, Rid *value);

    /** @brief 插入单个键值对（键重复则不插入），返回插入后键值对数量 */
    int insert(const char *key, const Rid &value);

    // 用于在结点中的指定位置插入单个键值对
    void insert_pair(int pos, const char *key, const Rid &rid) { insert_pairs(pos, key, &rid, 1); }

    /** @brief 删除 pos 处的单个键值对（pos 之后的数据前移） */
    void erase_pair(int pos);

    /** @brief 删除指定 key 的键值对（不存在则不操作），返回删除后的键值对数量 */
    int remove(const char *key);
};

// B1b RAII 节点句柄：持有 Page* + IxNodeHandle 视图 + latch 模式 + dirty 标记。
// reset() 顺序 = 解锁 → unpin，保证"锁持有期 ⊂ pin 持有期"。move-only。
class IxNodeHandleGuard {
   public:
    IxNodeHandleGuard() = default;

    /** @brief 构造：绑定页并按其模式加 latch（None 仅 pin 不加锁） */
    IxNodeHandleGuard(BufferPoolManager *buffer_pool_manager, const IxFileHdr *file_hdr, Page *page,
                      LatchMode latch_mode = LatchMode::None)
        : buffer_pool_manager_(buffer_pool_manager), page_(page), node_(file_hdr, page) {
        latch(latch_mode);
    }

    /** @brief 析构：自动解锁 + unpin（RAII） */
    ~IxNodeHandleGuard() { reset(); }

    IxNodeHandleGuard(const IxNodeHandleGuard &) = delete;
    IxNodeHandleGuard &operator=(const IxNodeHandleGuard &) = delete;

    /** @brief 移动构造：接管对方资源并使其置空（move-only，防双份锁/unpin） */
    IxNodeHandleGuard(IxNodeHandleGuard &&other) noexcept { move_from(std::move(other)); }

    /** @brief 移动赋值：先释放自身再接管对方资源 */
    IxNodeHandleGuard &operator=(IxNodeHandleGuard &&other) noexcept {
        if (this != &other) {
            reset();
            move_from(std::move(other));
        }
        return *this;
    }

    /** @brief 判空：guard 是否绑定有效页面 */
    explicit operator bool() const { return page_ != nullptr; }

    /** @brief 访问节点视图（非 const） */
    IxNodeHandle *operator->() {
        assert(page_ != nullptr);
        return &node_;
    }

    /** @brief 访问节点视图（const） */
    const IxNodeHandle *operator->() const {
        assert(page_ != nullptr);
        return &node_;
    }

    /** @brief 获取节点视图引用（非 const） */
    IxNodeHandle &get() {
        assert(page_ != nullptr);
        return node_;
    }

    /** @brief 获取节点视图引用（const） */
    const IxNodeHandle &get() const {
        assert(page_ != nullptr);
        return node_;
    }

    /** @brief 标记页面脏（unpin 时带脏落盘） */
    void mark_dirty() {
        assert(page_ != nullptr);
        dirty_ = true;
    }

    /** @brief 按当前 latch 模式解锁（None 空操作） */
    void unlock() {
        if (page_ == nullptr || latch_mode_ == LatchMode::None) {
            return;
        }
        if (latch_mode_ == LatchMode::Shared) {
            page_->r_unlatch();
        } else {
            page_->w_unlatch();
        }
        latch_mode_ = LatchMode::None;
    }

    /** @brief 返回当前 latch 模式 */
    LatchMode latch_mode() const { return latch_mode_; }

    /** @brief 返回绑定页的 PageId */
    PageId page_id() const {
        assert(page_ != nullptr);
        return page_->get_page_id();
    }

    /** @brief 释放句柄：校验节点一致性 → 解锁 → unpin（带脏标记）→ 清空状态 */
    void reset() {
        if (page_ == nullptr) {
            return;
        }
        if (latch_mode_ != LatchMode::None) {
            node_.assert_valid();
        }
        unlock();
        PageId page_id = page_->get_page_id();
        bool ok = buffer_pool_manager_->unpin_page(page_id, dirty_);
        assert(ok);
        (void)ok;
        clear();
    }

   private:
    /** @brief 按模式对页面加 latch（构造时调用） */
    void latch(LatchMode latch_mode) {
        assert(page_ != nullptr || latch_mode == LatchMode::None);
        if (latch_mode == LatchMode::Shared) {
            page_->r_latch();
        } else if (latch_mode == LatchMode::Exclusive) {
            page_->w_latch();
        }
        latch_mode_ = latch_mode;
    }

    /** @brief 接管对方全部状态并清空对方（移动语义内部实现） */
    void move_from(IxNodeHandleGuard &&other) {
        buffer_pool_manager_ = other.buffer_pool_manager_;
        page_ = other.page_;
        node_ = other.node_;
        dirty_ = other.dirty_;
        latch_mode_ = other.latch_mode_;
        other.clear();
    }

    /** @brief 将所有成员置为默认值（防悬垂引用） */
    void clear() {
        buffer_pool_manager_ = nullptr;
        page_ = nullptr;
        node_ = IxNodeHandle();
        dirty_ = false;
        latch_mode_ = LatchMode::None;
    }

    BufferPoolManager *buffer_pool_manager_ = nullptr;
    Page *page_ = nullptr;
    IxNodeHandle node_;
    bool dirty_ = false;
    LatchMode latch_mode_ = LatchMode::None;
};

/* B+树 */
class IxIndexHandle {
    friend class IxScan;
    friend class IxReverseScan;
    friend class IxManager;

   private:
    DiskManager *disk_manager_;
    BufferPoolManager *buffer_pool_manager_;
    int fd_;                                    // 存储B+树的文件
    IxFileHdr* file_hdr_;                       // 存了root_page，但其初始化为2（第0页存FILE_HDR_PAGE，第1页存LEAF_HEADER_PAGE）

    // B1b 树结构锁：仅保护文件头字段（root_page_/first_leaf_/last_leaf_/num_pages_）。
    // 读路径仅在读取文件头字段时短暂持 shared_lock（随后沿页级 latch 遍历）；
    // 写路径（insert_entry/delete_entry/bulk_load）持 unique_lock 贯穿（保守策略：
    // 写与写仍互斥，正确性风险最小；查找/点查走页级共享锁）。
    mutable std::shared_mutex root_latch_;

   public:
    /** @brief 打开索引文件：读 0 页文件头并把页分配起点钳制到磁盘既有树范围（崩溃恢复安全，见 .cpp） */
    IxIndexHandle(DiskManager *disk_manager, BufferPoolManager *buffer_pool_manager, int fd);

    ~IxIndexHandle() { delete file_hdr_; }

    /** @brief 返回索引文件描述符 */
    int GetFd() const { return fd_; }

    // 持久化索引文件头（page 0），记录 num_pages_ 等字段。
    // 每次 create_node() 分配新页后调用，保证崩溃后重启时
    // 分配起点（构造函数中 max(num_pages_, 物理页数)）始终落在既有树之外。
    void flush_file_hdr();

    // for search
    bool get_value(const char *key, std::vector<Rid> *result, Transaction *transaction);

    // 返回严格小于 upper_key（inclusive=false）或小于等于 upper_key（inclusive=true）的最大键值对。
    // 用于 MIN/MAX 索引聚合执行器的 O(log N) 前驱查找。
    bool predecessor(const char *upper_key, std::string *key, Rid *rid, bool inclusive = false);

    // for insert
    page_id_t insert_entry(const char *key, const Rid &value, Transaction *transaction);

    // 从 (key, rid) 列表批量构建整棵 B+ 树（自底向上，O(N)），
    // 取代崩溃恢复阶段逐条 insert_entry 的 O(N log N) 重建。
    void bulk_load(std::vector<std::pair<std::string, Rid>> &entries, bool enforce_unique = false);

    // for delete
    bool delete_entry(const char *key, Transaction *transaction);

    // 按 (key, rid) 精确删除：非唯一索引下同 key 可能跨叶/叶内多处存在，
    // 回滚（abort / 唯一冲突 / 键变化 UPDATE 删旧键）路径必须按 rid 精确恢复，
    // 否则 key-only 删除会误删其他物理行的索引条目（  的
    // delete_entry(key, value, txn)）。TPC-C 虽全为数据内唯一键，但非唯一辅助索引
    // （如 order 的 (o_w_id,o_d_id,o_c_id)）与一般场景依赖此语义。
    bool delete_entry(const char *key, const Rid &value, Transaction *transaction);

    /** @brief 返回第一个 >= key 的 (页号, 槽位)（扫描起始点；无则 leaf_end()） */
    Iid lower_bound(const char *key);

    /** @brief 返回第一个 > key 的 (页号, 槽位)（扫描终点；无则 leaf_end()） */
    Iid upper_bound(const char *key);

    /** @brief 返回扫描结束位置（最后一个叶的末尾之后，IxScan 的 end_） */
    Iid leaf_end() const;

    /** @brief 返回扫描起始位置（第一个非空叶的第一个槽位，IxScan 的 lower 用） */
    Iid leaf_begin() const;

   private:
    // 读取文件头 root_page_（读路径用，短暂持 shared_lock）
    page_id_t root_page_no() const;

    // 以下两个函数不加锁，仅限写路径在已持有 unique_lock 时调用
    void update_root_page_no(page_id_t root) { file_hdr_->root_page_ = root; }

    void update_last_leaf_page_no(page_id_t last) { file_hdr_->last_leaf_ = last; }

    // for get/create node（页级 guard 化）
    IxNodeHandleGuard fetch_node_guard(int page_no, LatchMode latch_mode = LatchMode::None) const;

    // flush_immediately=false：不逐节点强制写盘，由调用方（如 bulk_load）在
    // 结束时统一 flush_all_pages + flush_file_hdr，避免建树期间每次同步写盘。
    // 调用方必须已持有树 unique_lock（num_pages_++ 不加锁）。
    IxNodeHandleGuard create_node_guard(LatchMode latch_mode = LatchMode::None, bool flush_immediately = true);

    // 写路径内部：沿右链查找包含 child_page_no 的父节点（排他 latch）
    IxNodeHandleGuard fetch_parent_for_child(page_id_t parent_page_no, page_id_t child_page_no) const;

    // 写路径内部：两阶段定位叶（共享下行收集 ancestors → 排他重取目标叶 + 右链重试）
    IxNodeHandleGuard find_leaf_page_for_write(const char *key, std::vector<page_id_t> *ancestors) const;

    // 读/写路径共用：从给定 root 出发，单节点 Shared latch 下行，右链/tombstone 跳转。
    // root_page 由调用方传入：读路径用 root_page_no()（持 shared_lock），
    // 写路径直接传 file_hdr_->root_page_（已持 unique_lock）。
    // take_tree_lock=true（读路径，默认）：下探全程持树读锁 shared（对齐
    // tree_latch_ 语义），与写路径的 unique_lock 互斥，导航期间树结构不可变，杜绝
    // "并发分裂中间态 → 右链跳转死循环"。写路径（find_leaf_page_for_write）已持
    // unique_lock，必须传 take_tree_lock=false，否则 std::shared_mutex 重入未定义。
    std::pair<IxNodeHandleGuard, bool> find_leaf_page_guard(page_id_t root_page, const char *key, Operation operation,
                                                            Transaction *transaction, bool find_first = false,
                                                            std::vector<page_id_t> *ancestors = nullptr,
                                                            bool take_tree_lock = true) const;

    // for split / insert_into_parent（私有，仅写路径调用）
    IxNodeHandleGuard split(IxNodeHandleGuard &node);

    void insert_into_parent(IxNodeHandleGuard &old_node, const char *key, IxNodeHandleGuard &new_node,
                            Transaction *transaction, std::vector<page_id_t> *ancestors);

    // 自链保护：next_leaf 指向自身说明链表损坏
    page_id_t safe_next_leaf(const IxNodeHandle &node) const;

    // 从 page_no 开始沿右链跳过墓碑/空叶，返回第一个 live 叶（无则返回空 guard）
    IxNodeHandleGuard fetch_next_live_leaf(page_id_t page_no, LatchMode latch_mode) const;

    // 内部实现（无整树锁，仅页级 latch）
    Iid lower_bound_internal(const char *key) const;

    Iid upper_bound_internal(const char *key) const;

    Iid leaf_end_internal() const;

    Iid leaf_begin_internal() const;

    // 将node的第child_idx个孩子结点的父节点置为node（内部节点分裂后维护）
    void maintain_child(IxNodeHandle *node, int child_idx);

    // 从 node 开始沿父链向上更新父节点的分隔键（ maintain_parent 语义）：
    // node 的首 key 发生变化（新键插入叶首 / 删除后叶首键变大）时，父节点中指向该
    // child 的 key 必须同步更新，否则从根导航 internal_lookup 可能进入错误子树
    // （父分隔键过时 → 点查 miss 返回 0 行）。逐层上抛直到根或 key 已一致。
    // 调用方必须已持有树 unique_lock（写路径）。内部节点第 0 个 key 是占位符，
    // 但其值仍代表首孩子的首 key，上抛时以此继续，保证链路完整。
    void maintain_parent(IxNodeHandle *node);
};
