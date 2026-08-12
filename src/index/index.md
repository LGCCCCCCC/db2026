# index/ B+ 树索引层注释文档

> 2026 备赛注释工程：本目录所有文件均已补充函数级注释（仅增加，未改动任何代码）。
> 模块职责：B+ 树索引的完整实现 —— 文件级生命周期（IxManager）、节点视图与整树句柄
> （IxNodeHandle / IxNodeHandleGuard / IxIndexHandle）、正/逆序扫描（IxScan / IxReverseScan）、
> 基础定义与文件布局（IxFileHdr / IxPageHdr / Iid）。
> 被 sm_manager（建表建索引、崩溃恢复索引重建）、执行器（IndexScan / INLJ / 索引聚合）直接调用。

## 文件清单

| 文件 | 作用 |
|---|---|
| ix.h | 汇总头：聚合 ix_scan.h 与 ix_manager.h，供上层一键引用 |
| ix_defs.h | 基础定义：页布局常量（0 文件头 / 1 叶链头 / 2 根页）、墓碑/空闲页标记、IxFileHdr（文件头，含序列化）、IxPageHdr（页头）、Iid（页号+槽位定位符） |
| ix_manager.h | 索引文件生命周期：文件名生成、create_index（写文件头 + 初始化叶链头/根页）、open/destroy/close_index |
| ix_index_handle.h | 核心声明：ix_compare（单列/复合键比较）、Operation/LatchMode 枚举、IxNodeHandle（节点视图）、IxNodeHandleGuard（RAII 页级 latch）、IxIndexHandle（整树句柄） |
| ix_index_handle.cpp | 核心实现：节点插入删除/查找、树分裂与父链维护、insert_entry/delete_entry/bulk_load、lower/upper_bound、predecessor、fetch/create 节点 guard |
| ix_scan.h | 扫描迭代器声明：IxScan（正序 [lower, upper)，页级 Shared latch 跨 next 保持）、IxReverseScan（逆序，ORDER BY DESC+LIMIT 下推用） |
| ix_scan.cpp | 扫描实现：next/rid/current_key 推进、跨叶锁序（至多持一个叶锁，先 reset 再 fetch）、move_prev_from 逆序回跳 |
| CMakeLists.txt | 构建配置（非注释对象） |

## 核心函数索引

### ix_defs.h
- 常量：`IX_NO_PAGE / IX_PAGE_TOMBSTONE(-2) / IX_PAGE_DRAINING(-3) / IX_PAGE_FREE(-4)`（next_free_page_no 复用为标记）、
  `IX_FILE_HDR_PAGE(0) / IX_LEAF_HEADER_PAGE(1) / IX_INIT_ROOT_PAGE(2) / IX_INIT_NUM_PAGES(3) / IX_MAX_COL_LEN(512)`
- `IxFileHdr`：默认/带参构造、`update_tot_len`（重算序列化长度）、`serialize` / `deserialize`（固定偏移布局，对称断言）
- `IxPageHdr`：页头（parent / num_key / is_leaf / prev_leaf / next_leaf）
- `Iid`：`operator==` / `operator!=`（页号+槽位相等判定）

### ix_manager.h（IxManager）
- `get_index_name`（两个重载）：表文件名 + 列名列表/ColMeta 列表 → "<表>_<列1>_<列2>...".idx
- `exists`（两个重载）：索引文件是否存在
- `create_index`：生成文件名 → 建/开文件 → 计算 btree_order（页内容量 n 最大值）→ 写文件头(0 页)、
  叶链头(1 页)、根叶(2 页)（首/尾叶指针初始指向根页）→ 回写 fd2pageno → 关闭
- `destroy_index`（两个重载）：删除索引文件；`open_index`：打开并构造 IxIndexHandle；
  `close_index`：序列化文件头写 0 页 → 刷全部缓冲页 → 关 fd

### ix_index_handle.h / .cpp
- 键比较：`ix_compare`（单列 int/float/string 分派，string 按定长 memcmp；复合键逐列比较首列不等即返回）
- `IxNodeHandle`（单节点视图）：`get_size/set_size`、`get_physical_key_capacity`（btree_order+1，含 high key 槽位）、
  `get_max_size/min_size`（分裂阈值 btree_order / btree_order/2）、key/rid 区访问（`get_key/get_rid/set_key/set_high_key/set_rid`）、
  `lower_bound/upper_bound`（二分定位插入/查找点）、`find_child_by_first_key/find_child_index`（内节点子指针定位）、
  `has_high_key/key_belongs_here`（high key 语义）、`leaf_lookup/internal_lookup`（叶/内节点查找）、
  `insert_pairs/insert/erase_pair/remove`（键值对增删）、叶链（`get_next_leaf/get_prev_leaf/set_next_leaf/...`）、
  墓碑/空闲（`is_tombstone/mark_tombstone/clear_tombstone/is_free_page/mark_free_page`）、`assert_valid`
- `IxNodeHandleGuard`（RAII）：构造（latch+pin）、`operator->/get`、`mark_dirty/unlock`、`reset`
  （解锁→unpin 固定顺序，保证"锁持有期 ⊂ pin 持有期"）、`latch`（None/Shared/Exclusive）、`move_from/clear`
- `IxIndexHandle`（整树句柄）：
  - 查询：`get_value`（键 → rid 列表）、`lower_bound/upper_bound`（Iid 边界）、
    `predecessor`（给定上界的前驱，inclusive 可含界，索引 MIN/MAX 聚合用）、`leaf_begin/leaf_end`
  - 写路径：`insert_entry`（两阶段定位：根到叶下探收集祖先 + 自底向上分裂维护）、`delete_entry`（两个重载：
    仅键 / 键+rid）、`bulk_load`（有序 (key,rid) 批量自底向上建树，崩溃恢复重建索引用，enforce_unique 唯一性校验）
  - 结构维护：`split`（节点分裂，high key 上提）、`insert_into_parent`（父链插入）、
    `maintain_child/maintain_parent`（分裂后父子链接修复）、`update_root_page_no/update_last_leaf_page_no`
  - 节点获取：`fetch_node_guard`（按页号取 guard）、`create_node_guard`（空闲页分配或追加新页）、
    `fetch_next_live_leaf`（沿右链跳墓碑/空叶）、`find_leaf_page_for_write`（写路径两阶段下探收集祖先）、
    `fetch_parent_for_child`、`safe_next_leaf`（持锁下读右链）
  - 其他：`root_page_no`、`flush_file_hdr`、`GetFd`

### ix_scan.h / .cpp
- `IxScan`（正序）：`next`（槽位推进，叶满沿右链进下一叶，跳过墓碑/空叶，末端钳制 end_）、`is_end`（iid_==end_）、
  `rid`（当前键值对堆 Rid）、`current_key`（零取堆记录直接读复合键，供索引 MIN/COUNT 聚合）、`iid`
- `IxReverseScan`（逆序）：`move_prev_from`（逆序前驱，墓碑/空叶沿 prev_leaf 回跳）、`pin_current_leaf`、
  `next`（槽 0 沿 prev_leaf 链回跳，越界置 end_）、`is_end`、`rid`、`iid`

## 关键设计说明

- **文件页布局**：0 页文件头（IxFileHdr）→ 1 页叶链头（prev/next 均指向根页）→ 2 页根叶 →
  3 页起空闲页分配（free list / 追加）。节点页 = IxPageHdr + keys 区（keys_size=(btree_order+1)*col_tot_len）+ rids 区。
- **high key 语义**：每叶在槽位 btree_order 额外存 high key（= 右邻首键），`key_belongs_here` 用它判断键归属；
  分裂时旧叶补 high key 并创建新叶，保证查找/扫描不越界。
- **页级 latch（B1b）**：节点访问经 IxNodeHandleGuard（RAII，move-only），latch 模式 None/Shared/Exclusive；
  reset() 固定"解锁→unpin"顺序保证锁持有期 ⊂ pin 持有期。
- **扫描锁序（审计结论）**：任一时刻至多持一个叶的 Shared latch（跨叶先 reset 再 fetch）→ 扫描间/扫描与写者无死锁；
  next_leaf 指针在持锁下经 safe_next_leaf 读取恒稳定；delete_entry 不合并不回收页 → 页号永不复用，
  扫描无"读到被复用页"的悬空风险；不持整树共享锁 → 长扫描不阻塞写者。
- **写路径两阶段定位**：insert/delete 先持有整树共享锁 find_leaf_page_for_write 下探（顺带收集祖先页号），
  释放树锁后对目标叶取 Exclusive latch，再自底向上分裂/维护父链 —— 避免长路径独占树锁拖死并发读。
- **批量装载（bulk_load）**：崩溃恢复重建索引走"全表扫描收集有序 (key,rid) + 自底向上建树"，
  O(N) 替代逐条 insert 的 O(N log N)；`enforce_unique` 由调用方控制唯一性校验。
- **墓碑防御**：分裂产生的旧叶/空叶可标记墓碑（-2），扫描 next() 与 fetch_next_live_leaf 防御性跳过，
  当前版本 delete_entry 不产生墓碑，相关路径仅作健壮性兜底。
