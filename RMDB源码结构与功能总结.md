# RMDB 源码结构与功能总结

> 基于 `db2026-main/rmdb/src` 源码分析整理。
> RMDB 是中国人民大学数据库课程设计的教学型数据库管理系统（风格源自 CMU 15-445 BusTub），
> 实现了从 SQL 解析 → 语义分析 → 查询优化 → 执行器 → 存储引擎 → 索引 → 事务 → 恢复 → 网络协议的完整 DBMS 链路。

---

## 目录

1. [整体架构与模块划分](#1-整体架构与模块划分)
2. [执行器（基础算子）](#2-执行器基础算子)
3. [查询优化（Planner / Optimizer）](#3-查询优化planner--optimizer)
4. [存储引擎（缓冲池 / 磁盘管理）](#4-存储引擎缓冲池--磁盘管理)
5. [记录管理（Record Manager）](#5-记录管理record-manager)
6. [索引（B+ 树）](#6-索引b-树)
7. [事务与并发控制](#7-事务与并发控制)
8. [日志与恢复](#8-日志与恢复)
9. [系统管理（DDL / SmManager）](#9-系统管理ddl--smmanager)
10. [解析器与语义分析](#10-解析器与语义分析)
11. [网络协议（Wire Protocol）](#11-网络协议wire-protocol)
12. [其他功能](#12-其他功能)
13. [执行一条 SQL 的完整流程](#13-执行一条-sql-的完整流程)

---

## 1. 整体架构与模块划分

| 模块目录 | 职责 | 核心文件 |
|---|---|---|
| `parser/` | 词法/语法分析，生成 AST | `lex.l`、`yacc.y`、`ast.h`、`parse_node.h` |
| `analyze/` | 语义分析（列校验、条件规范化） | `analyze.cpp`、`analyze.h` |
| `optimizer/` | 逻辑优化 + 物理优化，生成查询计划 | `planner.cpp`、`plan.h`、`optimizer.h` |
| `execution/` | 火山模型执行器（算子） | `executor_*.h`、`execution_manager.cpp` |
| `record/` | 记录（表数据文件）管理 | `rm_file_handle.cpp`、`rm_scan.cpp`、`bitmap.h` |
| `index/` | B+ 树索引 | `ix_index_handle.cpp`、`ix_scan.cpp`、`ix_manager.h` |
| `storage/` | 缓冲池与磁盘管理 | `buffer_pool_manager.cpp`、`disk_manager.cpp`、`page.h` |
| `replacer/` | 页面替换策略 | `lru_replacer.cpp`、`replacer.h` |
| `transaction/` | 事务、2PL 锁、MVCC、SSI、时间戳水印 | `transaction_manager.cpp`、`concurrency/lock_manager.cpp`、`mvcc_manager.h`、`ssi_manager.h`、`watermark.h` |
| `recovery/` | WAL 日志、崩溃恢复（redo/undo） | `log_manager.cpp`、`log_recovery.cpp` |
| `system/` | 系统管理（建库/建表/建索引） | `sm_manager.cpp`、`sm.h`、`sm_meta.h` |
| `net/` | 网络连接与会话、线协议 | `wire_connection.cpp`、`wire_protocol.h`、`wire_session.h` |
| 根目录 | 入口与公共定义 | `rmdb.cpp`、`portal.h`、`defs.h`、`errors.h`、`record_printer.h` |

执行链路入口：`rmdb.cpp`（main/服务启动）→ `wire_connection.cpp`（读请求）→ `analyze`（语义分析）→ `optimizer`（Plan）→ `portal.h::Portal::start`（Plan→执行器树）→ `QlManager`（执行）→ `record/index` 访问数据。

---

## 2. 执行器（基础算子）

所有算子继承自 `AbstractExecutor`（`execution/executor_abstract.h`），实现火山模型接口：
`beginTuple()` / `nextTuple()` / `Next()` / `is_end()` / `cols()` / `tupleLen()` / `rid()`。
统一通过 `portal.h::Portal::convert_plan_executor()` 将 Plan 节点转为对应的执行器实例。

### 2.1 扫描类算子

| 算子 | 类名 / 文件 | 说明 | 关键函数 |
|---|---|---|---|
| 顺序扫描 | `SeqScanExecutor` — `execution/executor_seq_scan.h` | 全表扫描，支持条件过滤、MVCC 可见版本读取、SSI 谓词读追踪、"补充扫描"（补回被并发删除但快照仍可见的记录） | `beginTuple()`、`advance()`、`get_mvcc_record()`、`build_extra_records()`、`eval_conds()`、`ssi_track_read()`、`ssi_track_predicate_read()` |
| 索引扫描 | `IndexScanExecutor` — `execution/executor_index_scan.h` | 用 B+ 树范围扫描（支持复合索引等值前缀 + 范围条件构造键区间），含 MVCC 补充扫描归并、SSI 点读/谓词读、**ORDER BY + LIMIT 下推**（`has_ordered_` 走 `IxReverseScan` 逆序短路） | `beginTuple()`、`build_extra_records()`、`produce_merged()`、`get_mvcc_record()`、`cmp_cond(s)`、`ssi_do_point_read()`、`set_remaining_all_max/min()` |

### 2.2 连接（Join）算子

| 算子 | 类名 / 文件 | 复杂度 | 说明 | 关键函数 |
|---|---|---|---|---|
| 嵌套循环连接 NLJ | `NestedLoopJoinExecutor` — `execution/executor_nestedloop_join.h` | O(N×M) | 左表为外表（驱动表），右表为内表，逐行配对评估连接条件，输出左右记录拼接结果 | `beginTuple()`、`nextTuple()`、`find_next_match()`、`eval_join_conds()`、`compare_values()` |
| 索引嵌套循环连接 INLJ | `IndexNestedLoopJoinExecutor` — `execution/executor_index_nested_loop_join.h` | O(N×logM) | 内表连接列有可用索引时，由 planner 的 `check_index_join()` 决策；支持"等值常量前缀 + 连接键"构造索引键、前缀范围扫描、残余过滤（`right_residual_pass`） | `find_right_matches()`、`right_residual_pass()`、`compare_cell()`、`index_key_offset()`、`get_mvcc_record()` |

> 计划中还存在 `T_SortMerge`（SortMergeJoin）标记（`optimizer/plan.h`），但当前实际只实现了 NLJ 与 INLJ 两种连接算子。

### 2.3 一元算子（过滤 / 投影 / 排序 / 限制）

| 算子 | 类名 / 文件 | 说明 | 关键函数 |
|---|---|---|---|
| 过滤 | `FilterExecutor` — `execution/executor_filter.h` | 对子执行器输出逐行求值谓词（列-值 / 列-列，支持 INT↔FLOAT 类型提升） | `beginTuple()`、`nextTuple()`、`eval_conds()` |
| 投影 | `ProjectionExecutor` — `execution/executor_projection.h` | 按 `sel_cols` 抽取列、重排偏移，缓存当前投影记录（NLJ 多次访问同一行不失效） | `make_proj_record()`、`beginTuple()` |
| 单列排序 | `SortExecutor` — `execution/execution_sort.h` | 收集全部记录后按单列 `ix_compare` 排序，支持升降序 | `beginTuple()` |
| 多列排序 | `MultiSortExecutor` — `execution/executor_multi_sort.h` | 按多列 + 各自升降序进行排序（ORDER BY a, b DESC） | `beginTuple()` |
| 限制 | `LimitExecutor` — `execution/executor_limit.h` | 只输出前 n 行（LIMIT 语义） | `beginTuple()`、`is_end()` |

### 2.4 聚合算子

| 算子 | 类名 / 文件 | 说明 | 关键函数 |
|---|---|---|---|
| 哈希聚合 | `AggregateExecutor` — `execution/executor_aggregate.h` | 基于 `AggregateHashTable`（`unordered_map`）实现 GROUP BY 分组、COUNT/SUM/AVG/MIN/MAX（含 `COUNT(DISTINCT)`），HAVING 过滤；SUM/AVG 用 binary64 累加减小舍入误差；空输入 MIN/MAX 返回 NULL（通过 `null_flags()` 旁路传给协议层） | `insertCombine()`、`combineAggregateValues()`、`distinct_admit()`、`cmp_cond()`、`Next()` |
| 聚合（v2，未在主链使用） | `AggregateExecutor` — `execution/executor_aggregate_v2.h` | 另一版基于 `Aggregator` 类的聚合实现（`execution/aggregator.h`），当前 `portal.h` 实际使用 v1 | — |
| 索引 MIN/MAX | `MinMaxIndexAggregateExecutor` — `execution/executor_minmax_index_aggregate.h` | 用复合索引有序性 O(logN) 求解 MIN/MAX（前导列全等值 + 被聚合列紧跟其后）；`find_min_value` 正向取首键，`find_max_value` 用 `predecessor()` 逆序取前驱 | `find_min_value()`、`find_max_value()`、`fetch_visible_record()`、`collect_visible_absent()` |
| 索引 COUNT | `CountIndexAggregateExecutor` — `execution/executor_count_index_aggregate.h` | 对索引范围内条目计数（不取堆记录），支持 MVCC 可见性判定与补充记录 | `count_visible_entries()`、`collect_visible_absent()` |

### 2.5 集合算子

| 算子 | 类名 / 文件 | 说明 | 关键函数 |
|---|---|---|---|
| 并集 | `UnionExecutor` — `execution/executor_union.h` | 合并多个子执行器结果，做类型统一（INT→FLOAT、CHAR 取 max 长度）后排序去重（UNION 语义） | `beginTuple()`、`compare_records()` |

### 2.6 DML 写算子

| 算子 | 类名 / 文件 | 说明 | 关键函数 |
|---|---|---|---|
| 插入 | `InsertExecutor` — `execution/executor_insert.h` | 值→记录缓冲（INT→FLOAT 隐式转换），写数据文件 + 全部索引；唯一键冲突回滚并抛 `TransactionAbortException(UNIQUE_KEY_CONFLICT)`；MVCC 下延迟可见（`publish_insert`）、`create_version`、写写冲突检测；WAL-before-page 屏障 | `Next()` |
| 删除 | `DeleteExecutor` — `execution/executor_delete.h` | 对收集的 rid 逐个：MVCC 可见性检查 → `mark_delete` 写写冲突检测 → SSI `on_write` → 先写 DELETE WAL → 删索引（`register_deleted_key` 键级补漏登记）→ 物理删除 → 设页 LSN | `Next()` |
| 更新 | `UpdateExecutor` — `execution/executor_update.h` | 支持 SET 直接赋值与自引用算术表达式（`c = c - 5`，`arith_steps` 链式求值）；仅对**键变化**的索引做"先插新键→更新堆→删旧键"维护；`register_changed_column`/`register_moved_key` 登记；写 UPDATE WAL | `Next()` |

> 三个写执行器都遵循 **WAL-before-page** 契约：日志入缓冲 → 物理修改 → `set_page_lsn`，并用 `WriteBarrierGuard`（`recovery/log_manager.h`）与检查点互斥。

---

## 3. 查询优化（Planner / Optimizer）

入口：`optimizer.h::Optimizer::plan_query()` 分发（Help/Show/DDL/事务语句 → OtherPlan，其余 → `Planner::do_planner`）。

核心逻辑都在 `optimizer/planner.cpp`：

| 优化步骤 | 函数 | 说明 |
|---|---|---|
| 逻辑优化（谓词下推 + 等值传递） | `logical_optimization()` | ① **等值传递**：由 `A.x=B.y` 与 `B.y=v` 推导 `A.x=v`（最多迭代 8 轮，只新增不改删）；② 将单表谓词与跨表连接谓词分类，单表谓词下推到 Scan/Filter 叶子 |
| 物理优化（扫描方式选择） | `make_one_rel()` | 逐表调用 `get_index_cols()` 判断可用索引：有索引 → `ScanPlan(T_IndexScan)`（条件放进扫描节点）；无索引 → `ScanPlan(T_SeqScan)` + `FilterPlan` 包裹 |
| 索引匹配 | `get_index_cols()` | 按**最左匹配原则**匹配复合索引：等值条件可继续匹配后续列，范围条件可用但不能继续匹配，`!=`/列-列比较不使用索引；选择匹配列数最多的索引 |
| 连接计划生成 | `make_one_rel()`（join 部分） | 按 FROM 顺序确定外表/内表，依据连接条件构建左深连接树 `JoinPlan`，并调用 `check_index_join` 决定是否用 INLJ |
| INLJ 判定 | `check_index_join()` | 右表连接列是索引列、且其前所有索引列都被"等值常量或连接键"绑定（`bound_cols`）时启用 INLJ，把右表下推条件存入 `right_conds_` 交给 INLJ 执行器 |
| 聚合改写 | `try_minmax_index_aggregate()` / `try_count_index_aggregate()` | 单表 MIN/MAX（前导索引列全等值）改写为 `MinMaxIndexAggregatePlan`；COUNT 改写为 `CountIndexAggregatePlan`，避免全表哈希聚合 |
| 排序计划 | `generate_sort_plan()` | 生成 `SortPlan`/`MultiSortPlan`；若排序列是索引列且其前索引列全等值，则把 ORDER BY + LIMIT **下推到 `ScanPlan`**（`index_ordered_`/`index_order_desc_`/`index_limit_`），走索引有序短路 |
| LIMIT | `physical_optimization()` | 未下推时包一层 `LimitPlan` |
| 投影下推 | `apply_projection_pushdown()` / `apply_projection_pushdown_star()` | 穿透 Sort/Limit，将投影列下推到 Join 左右子树（保留 join 条件所需列）；聚合查询不做投影下推（聚合节点自带投影） |
| 顶层投影 | `generate_select_plan()` | 非聚合时最外层包 `ProjectionPlan`，`SELECT *` 标记 `show_star_` |
| UNION | `generate_union_plan()` | 解析 `UnionStmt`，生成 `UnionPlan`（多个子计划 + 统一输出列类型） |

计划节点定义：`optimizer/plan.h`（`PlanTag` 枚举 T_SeqScan / T_IndexScan / T_NestLoop / T_Sort / T_Projection / T_Filter / T_Aggregate / T_MinMaxIndexAggregate / T_CountIndexAggregate / T_Union / T_Load / T_Explain / T_SetIsolationLevel / T_StaticCheckpoint 等）。

计划打印：`optimizer/plan_printer.h`、`execution_manager.cpp::format_plan_recursive()`（EXPLAIN 输出 Scan/Filter/Project/Join 树，EXPLAIN ANALYZE 附带行数统计 `rows_`）。

---

## 4. 存储引擎（缓冲池 / 磁盘管理）

### 4.1 缓冲池 `BufferPoolManager` — `storage/buffer_pool_manager.h/.cpp`

- **分片页表**：64 个 `PageTableShard`（每片独立 mutex）+ `frame_latches_`（per-frame 锁）+ `page_load_shards_`（加载锁），消除整池锁热点（池 <64 帧时退化为单片）。
- **核心接口**：`fetch_page()` / `unpin_page()` / `new_page()` / `delete_page()` / `flush_page()` / `flush_all_pages()` / `set_page_lsn()` / `mark_dirty()`。
- **WAL 先行**：注入 `LogManager` 指针，脏页驱逐/刷盘前先 `flush_log_to_disk()`，保证日志先于数据页落盘。
- `set_page_lsn()`：写路径在生成 WAL 后调用，驱逐时按页 LSN 精确刷 WAL（`flush_log_to_disk_until`）。

### 4.2 磁盘管理 `DiskManager` — `storage/disk_manager.h/.cpp`

- 页式读写：`read_page()` / `write_page()`；`set_fd2pageno()` 维护 fd→页号映射；创建/删除/打开数据库文件。
- 崩溃恢复辅助：`rebuild_file_hdr_from_disk()`（以磁盘实际大小修正文件头）。

### 4.3 页面替换 `LRUReplacer` — `replacer/lru_replacer.cpp`（`replacer.h` 定义接口）

- LRU 策略：`victim()` / `pin()` / `unpin()`；`config.h` 中 `REPLACER_TYPE` 可配置（当前恒用 LRU）。

### 4.4 页结构 `Page` — `storage/page.h`

- 固定 4KB 数据页，包含 `page_id_`、`pin_count_`、`is_dirty_`、WAL LSN（页首 8 字节，`get_page_lsn`/`set_page_lsn`）、`data_` 数据区。

---

## 5. 记录管理（Record Manager）

### 5.1 表文件句柄 `RmFileHandle` — `record/rm_file_handle.cpp/.h`

- 页内布局：`RmPageHdr` + `bitmap`（槽位占用位图）+ `slots`（定长记录槽），`RmPageHandle` 封装页解析（`bitmap.h::Bitmap` 提供位图操作）。
- **核心接口**：
  - `insert_record()` — 找空闲槽写入，支持 `can_reuse` 槽位复用谓词（MVCC 下避免复用"物理删除但版本链仍被活跃快照需要"的槽位）、`defer_visibility` 延迟可见（先登记 `pending_inserts_`，`publish_insert()` 后可见）、`keep_pinned`（WAL 段期间保持页 pin）。
  - `get_record()` / `is_record()` / `delete_record()` / `update_record()`。
  - `scan_records()` — 崩溃恢复专用全表扫描（重建索引）。
  - `flush_file_hdr()` / `rebuild_file_hdr_from_disk()`。
- 并发：写者优先共享锁 `WriterPreferredSharedMutex`（`common/writer_preferred_shared_mutex.h`），读路径共享、写路径排他。

### 5.2 表扫描 `RmScan` — `record/rm_scan.cpp/.h`

- `RecScan` 接口（`record/rm_defs.h`），沿页链 + 槽位遍历所有记录：`next()` / `is_end()` / `rid()`。

### 5.3 表/列元数据

- `rm_defs.h`：`RmFileHdr`（记录大小、页数、bitmap 大小等）、`Rid`（page_no, slot_no）、`RmPageHdr`（num_records、next_free_page_no、first_free_page 等）。
- 表的列信息 `ColMeta`、表元数据 `TabMeta`、数据库元数据 `DbMeta` 定义在 `system/sm_meta.h`。

---

## 6. 索引（B+ 树）

### 6.1 索引句柄 `IxIndexHandle` — `index/ix_index_handle.cpp/.h`

- 实现 B+ 树索引（`IxNodeHandle` 封装节点，`IxFileHdr` 文件头）。
- **核心接口**：`find_leaf_page()`、`insert_entry()`（含节点分裂）、`delete_entry()`（含节点合并/重分布）、`lower_bound()` / `upper_bound()` / `get_value()` / `predecessor()`。
- **并发**：页级 latch（`LatchMode`：None/Shared/Exclusive），下探导航时短暂持整树读锁，扫描持目标叶 Shared latch 跨 next() 保持。
- 键比较：`ix_compare()`（`index/ix_index_handle.h`），支持 INT/FLOAT/STRING，含复合键多列比较版本。
- 文件管理：`IxManager`（`index/ix_manager.h`）负责索引文件打开/创建，索引名规则 `get_index_name(tab_name, cols)`。

### 6.2 索引扫描 `IxScan` / `IxReverseScan` — `index/ix_scan.cpp/.h`

- `IxScan`：在 `[lower, upper)` 区间正向遍历叶子节点，`current_key()` 输出复合索引键字节（供索引聚合直接用键值）。
- `IxReverseScan`：从 upper 前驱逆序遍历到 lower（ORDER BY DESC + LIMIT 下推用）。

---

## 7. 事务与并发控制

### 7.1 事务模型 `transaction/transaction.h`

- `Transaction`：事务 ID、状态机 `TransactionState`（GROWING/SHRINKING/COMMITTED/ABORTED，`txn_defs.h`）、隔离级别、写集 `WriteRecord`（回滚用，含 pre-image / post-image）、`prev_lsn_`（日志链）、checkpoint gate 持有。
- `WriteRecord` + `WType`（INSERT_TUPLE / DELETE_TUPLE / UPDATE_TUPLE）。
- `AbortReason` 枚举：`WRITE_WRITE_CONFLICT`、`SSI_DANGEROUS_STRUCTURE`、`TARGET_NOT_VISIBLE`、`UNIQUE_KEY_CONFLICT` 等，`TransactionAbortException` 承载。

### 7.2 事务管理器 `TransactionManager` — `transaction/transaction_manager.cpp/.h`

- 并发模式 `ConcurrencyMode`：`TWO_PHASE_LOCKING` / `BASIC_TO` / `MVCC`。
- `begin()` / `commit()` / `abort()`（提交/回滚版本链、释放锁、清理写集）。
- **静态检查点 gate**：`request_checkpoint_gate()` 独占屏障冻结新事务、排空存量事务。
- **后台维护线程** `maintenance_loop()`：定期 `GarbageCollection()`（版本链 GC）+ 水位推进。
- 版本链接口：`UpdateUndoLink` / `UpdateVersionLink`（与 MVCC 版本链交互）。

### 7.3 锁管理器 `LockManager` — `transaction/concurrency/lock_manager.cpp/.h`

- **2PL（wait-die）** 传统锁：`lock_shared_on_record` / `lock_exclusive_on_record` / `lock_shared_on_table` / `lock_exclusive_on_table` / `lock_IS_on_table` / `lock_IX_on_table` / `unlock`，另有 `nowait`/`nowait_retry` 变体。
- 锁粒度：`LockDataType`（TABLE / RECORD），`GroupLockMode`（IS/IX/S/X/SIX）。
- 注：MVCC 模式下 DML 写路径**不取行锁**（依赖 MVCC 写写冲突检测），仅非 MVCC（2PL）路径用锁。

### 7.4 MVCC 管理器 `MvccManager` — `transaction/mvcc_manager.h`

- **版本链**：`RecordVersion`（txn_id、begin_ts、end_ts、版本数据），`create_version()` / `abort_versions()` / `commit_versions()`。
- **可见性判定**：`get_visible_version()` / `is_visible()` / `compute_visible_nolock()`（基于快照 start_ts + `active_at_begin` 活跃事务集合）。
- **写写冲突**：`mark_delete()`（O(1) 链尾检测）、`check_insert_conflict()`。
- **补充扫描登记**（供 Scan/IndexScan 补回快照可见但物理缺失的记录）：
  - `register_deleted_key()` → `deleted_key_rids_`（键级，点查 O(1) 探测）
  - `register_moved_key()` → `moved_key_rids_`（键移动）
  - `register_changed_column()` → `changed_col_rids_`（列变化）
  - `get_visible_absent_records()` / `get_visible_moved_records_in_range()` / `get_visible_changed_key_records()` / `get_visible_updated_records()` / `probe_deleted_key_records()` / `probe_moved_key_records()`
  - `has_unsettled_in_key_range()`（`KeyRangeFilter` 键区间短路）、`table_has_unsettled_entries()`、`has_key_unsettled_entries()`
- **GC**：`gc_versions()` / `gc_retired_versions()` / `sweep_unsettled_sets()`（后台按水位清理）、`enqueue_retired_versions()`。
- **活跃事务追踪**：`add_active_txn()` / `remove_active_txn()` / `mark_aborting()` / `get_min_active_start_ts()`；与 `Watermark` 联动。

### 7.5 SSI（可串行化快照隔离）`SsiManager` — `transaction/ssi_manager.h`

- 追踪读写依赖：`add_read_record()`（点读）、`add_predicate_read()`（谓词读）、`add_write_record()`。
- **危险结构检测**：`on_read()` / `on_write()` → `check_dangerous_structure_nolock()`（rw 依赖图环检测），触发即抛 `SSI_DANGEROUS_STRUCTURE` abort。
- `register_txn_start()` / `commit_txn()` / `cleanup_txn()` / `gc_nolock()`。

### 7.6 时间戳水印 `Watermark` — `transaction/watermark.cpp/.h`

- 维护活跃读时间戳集合，`GetWatermark()` 返回最小活跃 start_ts（GC 安全水位），`FinishTxn()` 推进水位。

---

## 8. 日志与恢复

### 8.1 日志管理器 `LogManager` — `recovery/log_manager.cpp/.h`

- **日志类型**（`LogType`）：BEGIN / COMMIT / ABORT / INSERT / DELETE / UPDATE / CHECKPOINT。
- 日志记录类：`BeginLogRecord` / `CommitLogRecord` / `AbortLogRecord` / `InsertLogRecord` / `DeleteLogRecord`（含被删行 pre-image）/ `UpdateLogRecord`（含新旧值）/ `CheckpointLogRecord`。
- **核心接口**：`add_log_to_buffer()`（追加到 `LogBuffer`，返回 LSN）、`flush_log_to_disk()`、`flush_log_to_disk_until(lsn)`（按页 LSN 精确刷段）、`write_checkpoint_log()`。
- **WAL-before-page 契约**：`WriteBarrierGuard` RAII 与检查点屏障互斥；页 LSN 由 `set_page_lsn` 写入页首，驱逐按页 LSN 刷日志。
- 检查点元数据文件：`db.log.ckpt`（`CHECKPOINT_META_NAME`），`publish_restart_offset()`（`execution_manager.cpp`）tmp+rename 原子发布恢复起点。

### 8.2 恢复管理器 `RecoveryManager` — `recovery/log_recovery.cpp/.h`

- `analyze()`：从检查点偏移扫描日志，重建事务表/脏页表。
- `redo()`：重放已提交事务的修改；`undo()`：回滚未提交事务（含 `LogEntry`、`RedoLogsInPage` 结构）。
- 崩溃后重建索引：`sm_manager.h::rebuild_indexes_after_crash()`（配合 `RmFileHandle::scan_records`）。

---

## 9. 系统管理（DDL / SmManager）

`SmManager` — `system/sm_manager.cpp/.h`

| 功能 | 函数 |
|---|---|
| 建库/删库/开库/关库 | `create_db` / `drop_db` / `open_db` / `close_db` |
| 建表/删表 | `create_table` / `drop_table` |
| 建索引/删索引 | `create_index` / `drop_index`（两种重载）/ `show_index` |
| 元数据查询 | `show_tables` / `desc_table` |
| 元数据持久化 | `flush_meta` / `flush_all_pages` |
| 崩溃恢复辅助 | `rebuild_indexes_after_crash` |

- 目录文件元数据：`system/sm_meta.h`（`DbMeta` / `TabMeta` / `IndexMeta` / `ColMeta`）。
- DDL 执行入口：`execution_manager.cpp::QlManager::run_mutli_query()`。

---

## 10. 解析器与语义分析

### 10.1 词法/语法分析 `parser/`

- `lex.l`（→ `lex.yy.cpp`）+ `yacc.y`（→ `yacc.tab.cpp`）：Bison/Flex 生成，支持语法见 `ast.h` 与 `rmdb.cpp` 的 help 输出。
- **支持的 SQL**（`ast.h` 中 AST 节点）：CREATE/DROP TABLE、CREATE/DROP INDEX、INSERT、DELETE、UPDATE（含 SET 算术表达式 `ArithTerm`/`SetClause`）、SELECT（`SelectStmt`：多表 FROM + `JoinExpr` + WHERE `BinaryExpr` + `HavingExpr` + `OrderBy` + LIMIT + 列别名 + 聚合 `agg_types`）、UNION（`UnionStmt`）、EXPLAIN [ANALYZE]（`ExplainStmt`）、SET（`SetStmt` knob / `SetIsolationLevelStmt` / `SetOutputFileStmt`）、LOAD、BEGIN/COMMIT/ABORT/ROLLBACK、SHOW TABLES/INDEX、DESC、HELP、`CreateStaticCheckpoint`。
- 类型：INT / FLOAT / CHAR(n)（`ast::TypeLen`、`interp_sv_type`）。

### 10.2 语义分析 `analyze/analyze.cpp/.h`

- `Analyze`：`get_all_cols()`（收集涉及表全部列）、`get_clause()`（BinaryExpr → `Condition` 列表，`parser_defs.h` 定义 `Condition`/`TabCol`/`Value`/`CompOp`）、`check_clause()`（校验列存在性与条件合法性）。

---

## 11. 网络协议（Wire Protocol）

### 11.1 协议定义 `net/wire_protocol.h`

- 握手：8 字节 `"RMDB"` + major + minor（magic `HANDSHAKE_MAGIC`）。
- **Frame 格式**：8 字节头（payload 长度 u32 + tag u8 + flags u8 + reserved u16），payload 上限 1 MiB。
- **请求 Tag**（`ReqTag`）：`EXEC_STREAM`（0x20，流式执行）、`PREPARE_SET`（0x21，连接级语句字典）、`EXEC_BATCH`（0x22，批量执行已准备语句，排名高频路径，`FLAG_AUTO_ABORT`）。
- **响应 Tag**（`RespTag`）：`META` / `ROW` / `COMMAND_OK` / `RESULT_END` / `TRANSACTION_ABORT`（可重试）/ `ERROR` / `PREPARE_OK` / `BATCH_RESULT`。
- 类型编码：`SqlType`（INT32 / FLOAT32 / CHAR），多字节整数大端序。

### 11.2 会话与连接 `net/wire_session.h`、`wire_connection.cpp/.h`

- 每连接一个 `WireSession`，处理读帧、分发到执行链路、回写响应；`wire_intent.h`/`wire_io.h`/`wire_response.h` 提供批量结果收集（`BatchResultCollector`）与流式发送（`send_meta/send_row/send_result_end`）。
- 执行结果输出路径：`QlManager::select_from()` 按 `wire_batch_` / `wire_stream_` / 文本终端三种模式分流。

---

## 12. 其他功能

| 功能 | 实现位置 | 说明 |
|---|---|---|
| LOAD CSV | `QlManager::run_load()` — `execution/execution_manager.cpp`；`LoadPlan` — `optimizer/plan.h` | `LOAD file INTO table`，跳过表头、字段清洗、类型转换、批量插记录 + 索引；去 WAL 化（装载期独占），结束后 `flush_all_pages()` 落盘 |
| EXPLAIN [ANALYZE] | `QlManager::run_explain()` — `execution_manager.cpp`；`ExplainPlan` | 打印计划树；ANALYZE 模式真实执行并统计各节点 `rows_`（`collect_stats_helper`），SSI 追踪临时禁用 |
| SET 语句 | `SetKnobPlan` / `SetIsolationLevelPlan` / `SetOutputFilePlan` — `execution_manager.cpp::run_cmd_utility` | 开关 NLJ/SM 优化（`planner->set_enable_nestedloop_join` 等）、设置会话隔离级别（SNAPSHOT / SERIALIZABLE / READ_UNCOMMITTED / READ_COMMITTED / REPEATABLE_READ）、输出到 output.txt |
| 静态检查点 | `T_StaticCheckpoint` — `run_cmd_utility()`；`LogManager::write_checkpoint_log()` | gate 冻结事务 → 刷日志 → 写 CHECKPOINT → 刷全部脏页 → 原子发布恢复起点 |
| 事务语句 | `T_Transaction_begin/commit/abort/rollback` | 隐式/显式事务模式切换（`txn_mode`），commit/abort 由 `TransactionManager` 处理 |
| 记录打印 | `record_printer.h` | 终端表格化输出 |

---

## 13. 执行一条 SQL 的完整流程

以 `SELECT` 为例：

1. **网络层**：`wire_connection.cpp` 读取 frame → `wire_session.h` 解析出 SQL 字符串。
2. **解析**：`parser/lex.l` + `yacc.y` 生成 AST（`ast::SelectStmt`），封装为 `Query`（`analyze/analyze.h`）。
3. **语义分析**：`Analyze::get_clause` / `check_clause` 校验并生成 `Condition` 列表（`analyze/analyze.cpp`）。
4. **规划**：`optimizer.h::Optimizer::plan_query` → `Planner::do_planner` → `generate_select_plan`：
   - `logical_optimization`（等值传递 + 谓词下推分类）
   - `physical_optimization` → `make_one_rel`（`get_index_cols` 选索引扫描 / `check_index_join` 选 INLJ / 索引聚合改写 / ORDER BY+LIMIT 下推）
   - `apply_projection_pushdown`（投影下推）→ 顶层 `ProjectionPlan`
5. **执行器构建**：`portal.h::Portal::start` + `convert_plan_executor` 将 Plan 树转为算子树（`SeqScan`/`IndexScan`/`Filter`/`NLJ`/`INLJ`/`Aggregate`/`Sort`/`Projection`/`Limit`/`Union` 等）。
6. **执行**：`Portal::run` → `QlManager::select_from`（`execution_manager.cpp`）按火山模型拉取数据，MVCC 负责快照可见性，SSI 负责可串行化校验。
7. **输出**：按 `wire_batch_`（批量）/ `wire_stream_`（流式）或终端文本格式返回；`SET OUTPUT_FILE ON` 时同时写 `output.txt`。

写操作（INSERT/UPDATE/DELETE）：Portal 先执行子查询扫描收集 `rids`（SSI 读追踪临时禁用），再构造写执行器，执行器内部完成 MVCC 写写冲突检测、WAL 日志、索引维护、版本链发布/回滚。
