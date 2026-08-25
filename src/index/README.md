# index 模块 README（B+ 树索引）—— 傻瓜式详解版

> 本模块实现**基于 B+ 树的索引**。它让"按索引列查找/范围查询"不必全表扫描，
> 是比赛性能题（TPC-C 类）的核心加速点。**这个 README 会把 B+ 树的每个函数讲透。**

---

## 一、本模块在系统中的位置

```
上层调用者：
  system/sm_manager.cpp      —— create_index / drop_index（建索引回填）
  execution/executor_index_scan.h —— 索引范围扫描（IndexScan）
  execution/executor_index_nested_loop_join.h —— INLJ 连接
  execution/executor_insert/delete/update —— 增删改时维护索引
      ↓ 调用
index 模块（IxManager / IxIndexHandle / IxNodeHandle / IxScan）
      ↓ 依赖
storage（DiskManager / BufferPoolManager 读写页）+ common/config.h（PAGE_SIZE）
```

---

## 二、文件清单

| 文件 | 作用 |
| --- | --- |
| `ix_defs.h` | 索引数据结构：`IxFileHdr`（文件头）、`IxPageHdr`（节点页头）、`Iid`（索引位置）与常量、`IxFileHdr` 序列化。 |
| `ix_index_handle.h` | `IxNodeHandle`（节点句柄）、`IxIndexHandle`（整棵树句柄）声明 + `ix_compare`（键比较）+ `Operation` 枚举。 |
| `ix_index_handle.cpp` | B+ 树全部核心算法（二分查找、插入/分裂、删除/合并/借键、叶子链维护）。 |
| `ix_manager.h` | `IxManager`：索引文件的创建/删除/打开/关闭 + 计算 B+ 树阶数。 |
| `ix_scan.h` / `ix_scan.cpp` | `IxScan`：叶节点顺序扫描迭代器（范围查询输出）。 |
| `ix.h` | 汇总头文件（include ix_scan + ix_manager）。 |
| `CMakeLists.txt` | 编译成静态库 `index`，链接 `storage`。 |

---

## 三、索引文件在磁盘上的布局（先建立整体概念）

```
第 0 页：IxFileHdr（文件头，含 root_page_、btree_order_、列信息等）
第 1 页：叶链表头（IX_LEAF_HEADER_PAGE，是一个特殊叶子，prev/next 指向根）
第 2 页：初始根节点（IX_INIT_ROOT_PAGE，空叶子）
第 3 页起：按需分配的 B+ 树节点
```

**每个节点页内部布局**：

```
┌───────────────────────────────────────────────┐
│ IxPageHdr（parent, num_key, is_leaf, prev_leaf, next_leaf） │
├───────────────────────────────────────────────┤
│ keys 区：num_key 个 key，每个 key 长 col_tot_len_ │
├───────────────────────────────────────────────┤
│ rids 区：num_key 个 Rid（内部节点存子节点页号，叶子节点存记录位置）│
└───────────────────────────────────────────────┘
```

---

## 四、常量与数据结构（ix_defs.h）

### 4.1 常量

```cpp
constexpr int IX_NO_PAGE         = -1;    // 无页标记
constexpr int IX_FILE_HDR_PAGE   = 0;     // 文件头页
constexpr int IX_LEAF_HEADER_PAGE = 1;    // 叶链表头页
constexpr int IX_INIT_ROOT_PAGE  = 2;     // 初始根页
constexpr int IX_INIT_NUM_PAGES  = 3;     // 初始页数
constexpr int IX_MAX_COL_LEN     = 512;   // 单索引列最大长度
```

### 4.2 IxFileHdr —— 索引文件头（字段逐个解释）

| 字段 | 含义 |
| --- | --- |
| `first_free_page_no_` | 文件中第一个空闲磁盘页（删除的节点页回收到这里，当前代码未深度使用） |
| `num_pages_` | 磁盘文件中的总页数 |
| `root_page_` | B+ 树根节点页号（初始 2） |
| `col_num_` | 索引包含的列数（复合索引 > 1） |
| `col_types_` | 每列的类型（vector<ColType>） |
| `col_lens_` | 每列的长度（vector<int>） |
| `col_tot_len_` | 所有列长度之和 = 单个 key 的字节数 |
| `btree_order_` | **每个节点最多能容纳的键值对数量**（B+ 树阶数） |
| `keys_size_` | `(btree_order_ + 1) * col_tot_len_`（keys 区预留大小，多留一个空位） |
| `first_leaf_` / `last_leaf_` | 叶链表首/尾页号 |
| `tot_len_` | 文件头序列化后的总字节数 |

`serialize / deserialize`：把文件头写入/读出第 0 页（先写 tot_len_，再逐字段）。

### 4.3 IxPageHdr —— 节点页头

```cpp
class IxPageHdr {
    page_id_t next_free_page_no;  // 预留（未使用）
    page_id_t parent;             // 父节点页号（根节点 = IX_NO_PAGE）
    int       num_key;            // 当前已插入的 key 数（key 下标 ∈ [0, num_key)）
    bool      is_leaf;            // 是否叶子节点
    page_id_t prev_leaf;          // 前一个叶子页号（仅叶子有效）
    page_id_t next_leaf;          // 后一个叶子页号（仅叶子有效）
};
```

### 4.4 Iid —— 索引位置

```cpp
class Iid {
    int page_no;   // 节点页号
    int slot_no;   // 节点内下标（等价于 key/rid 数组下标）
};
```
> 区别：`Iid` 是索引内部"槽位"；`Rid` 是上层"记录位置"。
> `Iid → Rid` 由 `IxIndexHandle::get_rid(iid)` 转换（读节点第 slot_no 个 rid）。

### 4.5 ix_compare —— 键比较（改比较规则就改这里）

```cpp
inline int ix_compare(const char *a, const char *b, ColType type, int col_len) {
    switch (type) {
        case TYPE_INT:    { int ia=*(int*)a, ib=*(int*)b; return (ia<ib)?-1:((ia>ib)?1:0); }
        case TYPE_FLOAT:  { float fa=*(float*)a, fb=*(float*)b; return (fa<fb)?-1:((fa>fb)?1:0); }
        case TYPE_STRING: return memcmp(a, b, col_len);   // 逐字节比较
    }
}
// 复合键：逐列比较，返回第一个非 0 结果
inline int ix_compare(const char* a, const char* b,
                      const std::vector<ColType>& col_types, const std::vector<int>& col_lens);
```

> 📌 新增索引支持的类型（如 DATE/BIGINT）→ 先在 `defs.h` 的 `ColType` 加枚举，再在这里加比较分支，然后 `record` 层与建表解析层同步。

---

## 五、IxNodeHandle —— 单个节点上的操作（ix_index_handle.cpp）

`IxNodeHandle` 封装"一个 B+ 树节点页"：`file_hdr`（拿到 col_tot_len_ 等）、`page`、`page_hdr`、`keys`、`rids`。

### 5.1 lower_bound —— 找第一个 >= target 的下标（二分）

```cpp
int IxNodeHandle::lower_bound(const char *target) const {
    int l = 0, r = page_hdr->num_key;
    while (l < r) {
        int mid = (l + r) >> 1;
        int cmp = ix_compare(target, get_key(mid), file_hdr->col_types_, file_hdr->col_lens_);
        if (cmp <= 0) r = mid; else l = mid + 1;
    }
    return l;   // 返回下标；若 == num_key 表示 target 大于所有 key
}
```

### 5.2 upper_bound —— 找第一个 > target 的下标（注意从 1 开始）

```cpp
int IxNodeHandle::upper_bound(const char *target) const {
    int l = 1, r = page_hdr->num_key;   // l=1：内部节点第 0 个 key 是占位符，不比较
    while (l < r) {
        int mid = (l + r) >> 1;
        int cmp = ix_compare(target, get_key(mid), file_hdr->col_types_, file_hdr->col_lens_);
        if (cmp < 0) r = mid; else l = mid + 1;
    }
    return r;
}
```

### 5.3 leaf_lookup —— 叶子节点精确查找

```cpp
bool IxNodeHandle::leaf_lookup(const char *key, Rid **value) {
    int pos = lower_bound(key);
    if (pos == page_hdr->num_key ||
        ix_compare(key, get_key(pos), file_hdr->col_types_, file_hdr->col_lens_) != 0)
        return false;                    // 没找到
    *value = get_rid(pos);               // 找到，返回 rid
    return true;
}
```

### 5.4 internal_lookup —— 内部节点找子节点

```cpp
page_id_t IxNodeHandle::internal_lookup(const char *key) {
    int pos = upper_bound(key) - 1;   // 第一个 >key 的位置 -1 = <=key 的最大位置
    return value_at(pos);             // 返回子节点页号
}
```

### 5.5 insert_pairs —— 在 pos 插入 n 个连续键值对（memmove 腾位）

```cpp
void IxNodeHandle::insert_pairs(int pos, const char *key, const Rid *rid, int n) {
    if (pos < 0 || pos > page_hdr->num_key) throw IndexEntryNotFoundError();
    char *cur_key = get_key(pos);
    Rid  *cur_rid = get_rid(pos);
    int num_keys = page_hdr->num_key, col_tot_len = file_hdr->col_tot_len_;
    if (pos < num_keys) {                                   // 把 pos 及之后整体后移 n 个位置
        memmove(cur_key + n * col_tot_len, cur_key, (num_keys - pos) * col_tot_len);
        memmove(cur_rid + n, cur_rid, (num_keys - pos) * sizeof(Rid));
    }
    memcpy(cur_key, key, n * col_tot_len);                  // 写入新键
    memcpy(cur_rid, rid, n * sizeof(Rid));                  // 写入新 rid
    page_hdr->num_key += n;
}
```

### 5.6 insert —— 节点内插入单个键值对（带唯一性检查）

```cpp
int IxNodeHandle::insert(const char *key, const Rid &value) {
    int pos = lower_bound(key);
    if (pos < page_hdr->num_key &&
        ix_compare(key, get_key(pos), file_hdr->col_types_, file_hdr->col_lens_) == 0)
        return page_hdr->num_key;      // key 已存在 → 不插入，返回原 size（上层据此判唯一冲突）
    insert_pair(pos, key, value);
    return page_hdr->num_key;
}
```

### 5.7 erase_pair / remove —— 节点内删除

```cpp
void IxNodeHandle::erase_pair(int pos) {       // 删除第 pos 个键值对
    if (pos < 0 || pos >= page_hdr->num_key) throw IndexEntryNotFoundError();
    memmove(get_key(pos), get_key(pos) + file_hdr->col_tot_len_,
            (page_hdr->num_key - pos - 1) * file_hdr->col_tot_len_);   // 前移
    memmove(get_rid(pos), get_rid(pos) + 1, (page_hdr->num_key - pos - 1) * sizeof(Rid));
    --page_hdr->num_key;
}

int IxNodeHandle::remove(const char *key) {    // 删除指定 key，返回删除后的 size
    int pos = lower_bound(key);
    if (pos < page_hdr->num_key &&
        ix_compare(key, get_key(pos), file_hdr->col_types_, file_hdr->col_lens_) == 0)
        erase_pair(pos);
    return page_hdr->num_key;
}
```

### 5.8 其它常用小函数（在头文件里内联实现）

| 函数 | 作用 |
| --- | --- |
| `get_max_size()` | `btree_order_ + 1`（节点最多键数，多留一个空位触发分裂） |
| `get_min_size()` | `get_max_size() / 2`（低于它触发合并/借键） |
| `get_key(i) / set_key(i,key)` | 读/写第 i 个 key |
| `get_rid(i) / set_rid(i,rid)` | 读/写第 i 个 rid |
| `value_at(i)` | 第 i 个 rid 的 page_no（内部节点取子节点页号） |
| `is_leaf_page() / is_root_page()` | 判断叶子/根 |
| `find_child(child)` | 在父节点中找 child 的下标（遍历 rids 找 page_no） |
| `remove_and_return_only_child()` | 根节点只剩 1 个孩子时，取出该孩子并清空根（adjust_root 用） |

---

## 六、IxIndexHandle —— 整棵 B+ 树的操作（核心算法）

### 6.1 构造函数（读文件头）

```cpp
IxIndexHandle::IxIndexHandle(DiskManager *dm, BufferPoolManager *bpm, int fd) {
    disk_manager_ = dm; buffer_pool_manager_ = bpm; fd_ = fd;
    // 从第 0 页读出 IxFileHdr（先整页读，再 deserialize）
    char* buf = new char[PAGE_SIZE]; memset(buf, 0, PAGE_SIZE);
    disk_manager_->read_page(fd, IX_FILE_HDR_PAGE, buf, PAGE_SIZE);
    file_hdr_ = new IxFileHdr();
    file_hdr_->deserialize(buf);
    // 让 DiskManager 知道这个文件已分配了 num_pages 个页
    int now = disk_manager_->get_fd2pageno(fd);
    disk_manager_->set_fd2pageno(fd, now + 1);
}
```

> 并发：整棵树有一把 `mutable std::recursive_mutex root_latch_`。`find_leaf_page` 加锁，
> 由上层 `get_value / insert_entry / delete_entry` 负责解锁（递归锁保证嵌套调用不死锁）。

### 6.2 find_leaf_page —— 从根下钻到叶子（所有操作的第一步）

```cpp
std::pair<IxNodeHandle *, bool> IxIndexHandle::find_leaf_page(
        const char *key, Operation operation, Transaction *transaction, bool find_first) {
    root_latch_.lock();                          // 加整树锁
    IxNodeHandle *node = fetch_node(file_hdr_->root_page_);
    while (!node->is_leaf_page()) {              // 非叶子就下钻
        page_id_t child_page_no;
        if (find_first) child_page_no = node->value_at(0);       // 找最左叶子
        else            child_page_no = node->internal_lookup(key); // 按 key 找子节点
        IxNodeHandle *child = fetch_node(child_page_no);
        buffer_pool_manager_->unpin_page(node->get_page_id(), false);  // 释放当前节点
        delete node;
        node = child;
    }
    return std::make_pair(node, true);           // 返回叶子（记得外面 unpin + 解锁！）
}
```

> ⚠️ **铁律**：用了 `find_leaf_page` 后，一定要在函数出口 `unpin_page(leaf...)` 并 `root_latch_.unlock()`，否则缓冲池 pin 泄漏 / 锁泄漏会死锁崩溃。

### 6.3 get_value —— 精确查找（等值查询入口）

```cpp
bool IxIndexHandle::get_value(const char *key, std::vector<Rid> *result, Transaction *transaction) {
    auto [leaf_node, is_root_locked] = find_leaf_page(key, Operation::FIND, transaction, false);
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
```

### 6.4 split —— 节点分裂（插入超满时）

```cpp
IxNodeHandle *IxIndexHandle::split(IxNodeHandle *node) {
    IxNodeHandle *new_node = create_node();            // 新建右侧兄弟
    int split_point = node->get_min_size();            // 分裂点：把后半段分给新节点
    new_node->page_hdr->num_key = 0;
    new_node->page_hdr->is_leaf = node->is_leaf_page();
    new_node->page_hdr->parent  = node->get_parent_page_no();

    if (node->is_leaf_page()) {                        // 叶子：维护双向链表
        new_node->set_prev_leaf(node->get_page_no());
        new_node->set_next_leaf(node->get_next_leaf());
        node->set_next_leaf(new_node->get_page_no());
        if (new_node->get_next_leaf() != IX_LEAF_HEADER_PAGE) {
            IxNodeHandle *next_leaf = fetch_node(new_node->get_next_leaf());
            next_leaf->set_prev_leaf(new_node->get_page_no());
            buffer_pool_manager_->unpin_page(next_leaf->get_page_id(), true);
        }
    }

    int copy_size = node->get_size() - split_point;    // 把右半段拷到新节点
    new_node->insert_pairs(0, node->get_key(split_point), node->get_rid(split_point), copy_size);
    node->set_size(split_point);                       // 原节点保留左半段

    if (!new_node->is_leaf_page())                     // 内部节点：更新孩子父指针
        for (int i = 0; i < new_node->get_size(); ++i) maintain_child(new_node, i);

    return new_node;
}
```

### 6.5 insert_into_parent —— 分裂后向上插入（递归）

```cpp
void IxIndexHandle::insert_into_parent(IxNodeHandle *old_node, const char *key,
                                       IxNodeHandle *new_node, Transaction *transaction) {
    if (old_node->is_root_page()) {
        // 根分裂：新建根，两个孩子是 old_node 和 new_node
        IxNodeHandle *new_root = create_node();
        new_root->page_hdr->parent = IX_NO_PAGE;
        new_root->page_hdr->num_key = 0;
        new_root->page_hdr->is_leaf = false;
        new_root->insert_pair(0, old_node->get_key(0), {old_node->get_page_no(), -1});
        new_root->insert_pair(1, key,                   {new_node->get_page_no(), -1});
        old_node->set_parent_page_no(new_root->get_page_no());
        new_node->set_parent_page_no(new_root->get_page_no());
        file_hdr_->root_page_ = new_root->get_page_no();   // 更新根
        buffer_pool_manager_->unpin_page(new_root->get_page_id(), true);
    } else {
        IxNodeHandle *parent = fetch_node(old_node->get_parent_page_no());
        int index = parent->find_child(old_node);           // 找到 old_node 在父节点中的位置
        parent->insert_pair(index + 1, key, {new_node->get_page_no(), -1});  // 插在它后面
        if (parent->get_size() >= parent->get_max_size()) { // 父节点也满了 → 继续分裂递归
            IxNodeHandle *new_parent = split(parent);
            insert_into_parent(parent, new_parent->get_key(0), new_parent, transaction);
            buffer_pool_manager_->unpin_page(new_parent->get_page_id(), true);
        }
        buffer_pool_manager_->unpin_page(parent->get_page_id(), true);
    }
}
```

### 6.6 insert_entry —— 索引插入（唯一性 + 分裂）【上层唯一冲突入口】

```cpp
page_id_t IxIndexHandle::insert_entry(const char *key, const Rid &value, Transaction *transaction) {
    auto [leaf_node, is_root_locked] = find_leaf_page(key, Operation::INSERT, transaction, false);

    int old_size = leaf_node->get_size();
    int new_size = leaf_node->insert(key, value);       // 内部会判重复
    if (new_size == old_size) {                          // size 没变 = key 重复
        buffer_pool_manager_->unpin_page(leaf_node->get_page_id(), false);
        delete leaf_node;
        if (is_root_locked) root_latch_.unlock();
        return IX_NO_PAGE;                               // ⭐ 返回 IX_NO_PAGE 表示唯一冲突
    }

    page_id_t return_page_id = leaf_node->get_page_no();

    if (leaf_node->get_size() >= leaf_node->get_max_size()) {  // 满了 → 分裂
        IxNodeHandle *new_node = split(leaf_node);
        if (leaf_node->get_page_no() == file_hdr_->last_leaf_)
            file_hdr_->last_leaf_ = new_node->get_page_no();   // 更新最右叶子
        insert_into_parent(leaf_node, new_node->get_key(0), new_node, transaction);
        if (ix_compare(key, new_node->get_key(0), file_hdr_->col_types_, file_hdr_->col_lens_) >= 0)
            return_page_id = new_node->get_page_no();          // key 落到了新节点
        buffer_pool_manager_->unpin_page(new_node->get_page_id(), true);
        delete new_node;
    }

    buffer_pool_manager_->unpin_page(leaf_node->get_page_id(), true);
    delete leaf_node;
    if (is_root_locked) root_latch_.unlock();
    return return_page_id;   // 成功返回所在叶子页号
}
```

> 📌 上层（`executor_insert.h` / `sm_manager.create_index`）拿到 `IX_NO_PAGE` 就认为**唯一键冲突**，会做回滚并抛"Duplicate key"。

### 6.7 delete_entry —— 索引删除（删除 + 再平衡）

```cpp
bool IxIndexHandle::delete_entry(const char *key, Transaction *transaction) {
    auto [leaf_node, is_root_locked] = find_leaf_page(key, Operation::DELETE, transaction, false);

    int old_size = leaf_node->get_size();
    int new_size = leaf_node->remove(key);
    if (new_size == old_size) {                          // key 不存在
        buffer_pool_manager_->unpin_page(leaf_node->get_page_id(), false);
        delete leaf_node;
        if (is_root_locked) root_latch_.unlock();
        return false;
    }

    bool is_delete = coalesce_or_redistribute(leaf_node, transaction, &is_root_locked); // 再平衡
    buffer_pool_manager_->unpin_page(leaf_node->get_page_id(), true);
    delete leaf_node;
    if (is_root_locked) root_latch_.unlock();
    return true;
}
```

### 6.8 coalesce_or_redistribute —— 决定"借键"还是"合并"

```cpp
bool IxIndexHandle::coalesce_or_redistribute(IxNodeHandle *node, Transaction *txn, bool *root_is_latched) {
    if (node->is_root_page()) return adjust_root(node);     // 根节点特殊处理

    if (node->get_size() >= node->get_min_size()) return false;  // 没低于下限，不用管

    IxNodeHandle *parent = fetch_node(node->get_parent_page_no());
    int index = parent->find_child(node);
    int neighbor_index = (index == 0) ? 1 : index - 1;      // 优先左兄弟
    IxNodeHandle *neighbor = fetch_node(parent->value_at(neighbor_index));

    if (node->get_size() + neighbor->get_size() >= node->get_min_size() * 2) {
        redistribute(neighbor, node, parent, index);        // 两兄弟合起来够分 → 借键
        buffer_pool_manager_->unpin_page(parent->get_page_id(), true);
        buffer_pool_manager_->unpin_page(neighbor->get_page_id(), true);
        return false;
    } else {
        bool result = coalesce(&neighbor, &node, &parent, index, txn, root_is_latched); // 不够 → 合并
        buffer_pool_manager_->unpin_page(parent->get_page_id(), true);
        buffer_pool_manager_->unpin_page(neighbor->get_page_id(), true);
        return result;
    }
}
```

### 6.9 adjust_root —— 根节点调整

```cpp
bool IxIndexHandle::adjust_root(IxNodeHandle *old_root_node) {
    if (old_root_node->is_leaf_page() && old_root_node->get_size() == 0) {
        file_hdr_->root_page_ = IX_INIT_ROOT_PAGE;   // 空根叶子：根复位到初始页
        return false;
    }
    if (!old_root_node->is_leaf_page() && old_root_node->get_size() == 1) {
        // 内部根只剩一个孩子 → 孩子直接成为新根
        page_id_t child_page_no = old_root_node->remove_and_return_only_child();
        file_hdr_->root_page_ = child_page_no;
        IxNodeHandle *new_root = fetch_node(child_page_no);
        new_root->set_parent_page_no(IX_NO_PAGE);
        buffer_pool_manager_->unpin_page(new_root->get_page_id(), true);
        release_node_handle(*old_root_node);   // 树高度减 1
        return true;
    }
    return false;
}
```

### 6.10 redistribute —— 借键（兄弟之间搬键值对）

```cpp
void IxIndexHandle::redistribute(IxNodeHandle *neighbor_node, IxNodeHandle *node,
                                 IxNodeHandle *parent, int index) {
    if (index == 0) {
        // node 在左、neighbor 在右：从右兄弟拿第一个给 node
        node->insert_pair(node->get_size(), neighbor_node->get_key(0), *neighbor_node->get_rid(0));
        neighbor_node->erase_pair(0);
        parent->set_key(index + 1, neighbor_node->get_key(0));   // 更新父节点边界键
        if (!node->is_leaf_page()) maintain_child(node, node->get_size() - 1);
    } else {
        // neighbor 在左、node 在右：从左兄弟拿最后一个给 node
        int last_idx = neighbor_node->get_size() - 1;
        node->insert_pair(0, neighbor_node->get_key(last_idx), *neighbor_node->get_rid(last_idx));
        neighbor_node->erase_pair(last_idx);
        parent->set_key(index, node->get_key(0));                // 更新父节点边界键
        if (!node->is_leaf_page()) maintain_child(node, 0);
    }
}
```

### 6.11 coalesce —— 合并（把右节点并进左节点，删掉右节点）

```cpp
bool IxIndexHandle::coalesce(IxNodeHandle **neighbor_node, IxNodeHandle **node,
                             IxNodeHandle **parent, int index,
                             Transaction *transaction, bool *root_is_latched) {
    if (index == 0) { std::swap(neighbor_node, node); ++index; }  // 保证 neighbor 在左、node 在右

    IxNodeHandle *left = *neighbor_node, *right = *node;
    int prev_size = left->get_size();
    left->insert_pairs(prev_size, right->keys, right->rids, right->get_size());  // 右并进左

    if (!right->is_leaf_page()) {
        for (int i = prev_size; i < left->get_size(); ++i) maintain_child(left, i);
    } else {
        erase_leaf(right);                                   // 叶子：摘出双向链表
        if (right->get_page_no() == file_hdr_->last_leaf_)
            file_hdr_->last_leaf_ = left->get_page_no();
    }

    release_node_handle(*right);                             // 页数减 1
    (*parent)->erase_pair(index);                            // 从父节点删掉指向 right 的项
    return coalesce_or_redistribute(*parent, transaction, root_is_latched);  // 递归处理父节点
}
```

### 6.12 范围查询：lower_bound / upper_bound / leaf_begin / leaf_end

```cpp
Iid IxIndexHandle::lower_bound(const char *key) {   // 全局下界：FindLeafPage + 节点内 lower_bound
    auto [leaf, locked] = find_leaf_page(key, Operation::FIND, nullptr, false);
    int pos = leaf->lower_bound(key);
    Iid iid;
    if (pos == leaf->get_size()) {
        if (leaf->get_page_no() == file_hdr_->last_leaf_) iid = {leaf->get_page_no(), pos};
        else iid = {leaf->get_next_leaf(), 0};        // 超出当前叶子 → 去下一个叶子头部
    } else {
        iid = {leaf->get_page_no(), pos};
    }
    buffer_pool_manager_->unpin_page(leaf->get_page_id(), false);
    delete leaf;
    if (locked) root_latch_.unlock();
    return iid;
}

Iid IxIndexHandle::upper_bound(const char *key) { ... }   // 同理，全局上界（开区间）
Iid IxIndexHandle::leaf_begin() const { return {file_hdr_->first_leaf_, 0}; }
Iid IxIndexHandle::leaf_end()   const { return {file_hdr_->last_leaf_, 最后叶子的 size}; }
```

> 上层 `IndexScanExecutor` 就用 `lower_bound/upper_bound` 得到的 `Iid` 构造 `IxScan(lower, upper)` 做范围扫描。

### 6.13 节点管理辅助

| 函数 | 作用 |
| --- | --- |
| `fetch_node(page_no)` | 从缓冲池取节点页并包装成 `IxNodeHandle`（**记住外面 unpin**） |
| `create_node()` | `num_pages_++` 后从缓冲池 `new_page` 分配新节点页 |
| `maintain_parent(node)` | 从 node 向上更新父节点的第一个 key，直到根 |
| `maintain_child(node, i)` | 把 node 第 i 个孩子节点的 parent 指向 node |
| `erase_leaf(leaf)` | 删除叶子前，更新其前后叶子的链表指针 |
| `release_node_handle(node)` | `num_pages_--`（页回收计数） |
| `get_rid(iid)` | 把 Iid 转成 Rid（校验 slot 越界） |

---

## 七、IxScan —— 叶节点顺序扫描（范围查询输出）

```cpp
class IxScan : public RecScan {
    const IxIndexHandle *ih_;   // 索引句柄
    Iid iid_;                   // 当前遍历位置（初始 = lower）
    Iid end_;                   // 结束位置（= upper）
    BufferPoolManager *bpm_;
};

void IxScan::next() {
    assert(!is_end());
    std::lock_guard<std::recursive_mutex> guard(ih_->root_latch_);   // 加整树锁
    IxNodeHandle *node = ih_->fetch_node(iid_.page_no);
    assert(node->is_leaf_page());
    iid_.slot_no++;
    if (iid_.page_no != ih_->file_hdr_->last_leaf_ && iid_.slot_no == node->get_size()) {
        // 当前叶子遍历完 → 通过 next_leaf 跳到下一个叶子
        iid_.slot_no = 0;
        iid_.page_no = node->get_next_leaf();
    }
    ih_->buffer_pool_manager_->unpin_page(node->get_page_id(), false);
    delete node;
}

Rid IxScan::rid() const {
    std::lock_guard<std::recursive_mutex> guard(ih_->root_latch_);
    return ih_->get_rid(iid_);   // Iid → Rid
}
```

`is_end()`：`iid_ == end_`。IndexScanExecutor 就是用它在索引范围内逐条取记录。

---

## 八、IxManager —— 索引文件的创建/打开/关闭

`ix_manager.h` 的 `IxManager` 提供文件级操作：

### 8.1 create_index —— 建索引文件（关键：算 B+ 树阶数）

```cpp
void create_index(const std::string &filename, const std::vector<ColMeta>& index_cols) {
    // ... 检查列长度合法（>0 且 <= IX_MAX_COL_LEN）
    // 算单键总长 col_tot_len
    // ⭐ B+ 树阶数公式：
    int btree_order = static_cast<int>((PAGE_SIZE - sizeof(IxPageHdr)) / (col_tot_len + sizeof(Rid)) - 1);
    assert(btree_order > 2);
    // 写文件头到第 0 页；第 1 页写叶链表头；第 2 页写空根叶子
}
```

> **改 B+ 树节点容量** = 改 `PAGE_SIZE`（common/config.h）或这个公式。
> 键越长（col_tot_len 越大）→ 每节点能装的键越少 → 树越高、I/O 越多。

### 8.2 open_index / close_index / destroy_index

- `open_index`：按"表名+列名"算出索引文件名（`get_index_name`），打开文件返回 `IxIndexHandle`。
- `close_index`：把 `IxFileHdr` 序列化写回第 0 页 → `flush_all_pages` → 关闭文件。
- `destroy_index`：删除索引文件。

索引文件名规则（`get_index_name`）：一般是 `表名 + 列名` 拼接（如 `tab(col1,col2)`），
可在 `ix_manager.h` 里查看具体拼接逻辑，DROP INDEX / open 都靠它定位文件。

---

## 九、傻瓜式修改指南

### 9.1 让字符串索引比较"不区分大小写"

改 `ix_index_handle.h` 的 `ix_compare`（TYPE_STRING 分支）：

```cpp
case TYPE_STRING:
    return memcmp(a, b, col_len);   // 改为逐字符 tolower 比较
```

### 9.2 支持新的索引类型（比如 BIGINT / DATE）

步骤：
1. `src/defs.h` 的 `enum ColType` 加 `TYPE_BIGINT`；
2. `ix_compare` 加 `case TYPE_BIGINT: { int64_t ia=*(int64_t*)a, ib=*(int64_t*)b; ... }`；
3. `common/common.h` 的 `Value` 加对应字段与 `init_raw` 分支；
4. parser（lex.l/yacc.y）解析 `BIGINT` 类型 → `analyze` 类型转换 → 建表（sm_manager）算长度。

> 注意：`record/rm_defs.h` 的 `RM_MAX_RECORD_SIZE` 与建表长度也要同步考虑。

### 9.3 调整 B+ 树节点容量（性能调优）

- 想让每节点装更多键（树更矮）→ 调大 `PAGE_SIZE`（注意这是全局页大小，影响所有模块）；
- 或者修改 `create_index` 里的 `btree_order` 公式（不推荐，可能破坏 split/merge 假设）。

### 9.4 唯一性约束在哪生效？

- **唯一性检测**在 `IxNodeHandle::insert`（key 重复 → size 不变 → 返回原 size）；
- `IxIndexHandle::insert_entry` 检测到 size 没变 → 返回 `IX_NO_PAGE`；
- 上层 `executor_insert.h / executor_update.h / sm_manager.create_index / execution_manager.run_load`
  收到 `IX_NO_PAGE` 后回滚并抛 "Duplicate key"。
- 想让索引**允许重复键** → 把 `insert` 里的重复检查去掉（会导致多行同键，需同时改 get_value 返回多个值——当前 get_value 只返回一个，改动较大，慎做）。

### 9.5 调试 B+ 树（打印节点）

在 `ix_index_handle.cpp` 里临时加一个递归打印函数（或在 insert_entry/delete_entry 入口打印）：

```cpp
// 简易打印：从根开始 DFS 打印每个节点的 keys
void debug_print(IxNodeHandle* n, int depth) {
    std::cerr << std::string(depth*2,' ') << "page=" << n->get_page_no()
              << " leaf=" << n->is_leaf_page() << " size=" << n->get_size() << std::endl;
    if (!n->is_leaf_page())
        for (int i=0;i<n->get_size();++i) {
            IxNodeHandle* c = fetch_node(n->value_at(i));
            debug_print(c, depth+1);
            buffer_pool_manager_->unpin_page(c->get_page_id(), false); delete c;
        }
}
```

---

## 十、常见问题排查

| 现象 | 排查路径 |
| --- | --- |
| 建索引报 `Invalid column length` | 列长 > `IX_MAX_COL_LEN`(512) 或 <= 0 |
| 唯一键重复但没报错 | 检查 `IxNodeHandle::insert` 的重复判断是否被改坏 |
| 插入后查询结果乱序/漏数据 | 检查 `split`/`insert_into_parent` 里 parent 边界键维护；检查叶子链表 `prev_leaf/next_leaf` |
| 删除后节点空/树崩溃 | 检查 `coalesce_or_redistribute`/`adjust_root` 的分支；确保 `erase_leaf` 更新链表 |
| 范围查询多读/少读 | 检查 `IxIndexHandle::lower_bound/upper_bound` 与 `IxScan::next` 的边界（last_leaf 处理） |
| 缓冲池耗尽崩溃 | 检查所有 `fetch_node/create_node` 是否配对 `unpin_page`（本代码已修复，别改坏） |
| 树高度异常 | 打印 root_page_ 和每层 size，看是否分裂/合并逻辑出错 |
