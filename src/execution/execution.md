# execution/ 查询执行层

> 2026 备赛注释工程：本目录文件分两批补充函数级注释（仅增加，未改动任何代码）。
> 批次 7：管理类与基础设施（execution_manager / executor_abstract / aggregator / execution_sort 等）；
> 批次 8：全部 executor_*.h 执行器实现（seq_scan / index_scan / insert / delete / update / filter / projection /
> nestedloop_join / index_nested_loop_join / aggregate / aggregate_v2 / limit / multi_sort / union /
> minmax_index_aggregate / count_index_aggregate）。

## 模块职责

火山模型（Volcano Iterator Model）查询执行层：将 optimizer 产出的物理计划树转换为执行器树并驱动输出：
- **QlManager（execution_manager）**：语句执行分发中心——DDL / 命令类语句 / SELECT 输出 / LOAD / EXPLAIN / DML
- **AbstractExecutor（executor_abstract.h）**：执行器统一迭代协议基类（beginTuple/nextTuple/Next/is_end + 输出元数据接口）
- **Aggregator（aggregator.h）**：聚合计算器族（COUNT/SUM/AVG/MAX/MIN），供聚合执行器逐列实例化
- **SortExecutor（execution_sort.h）**：单列排序执行器（物化 + 排序 + 逐行输出）
- **execution_common.h**：MVCC 版本可见性公共辅助（ReconstructTuple / IsWriteWriteConflict）

## 文件清单与作用（批次 7 部分）

| 文件 | 作用 |
|---|---|
| execution.h | 执行层汇总头（引入 execution_defs.h / execution_manager.h），纯 include 无函数 |
| execution_defs.h | 执行层定义聚合头（defs.h + errors.h），纯 include 无函数 |
| execution_manager.h | QlManager 类声明：run_mutli_query / run_cmd_utility / run_explain / select_from / run_load / run_dml + EXPLAIN ANALYZE 统计辅助私有方法 |
| execution_manager.cpp | QlManager 实现：DDL 分发、命令语句（help/show/desc/事务/检查点/SET/LOAD）、SELECT 三路径输出（Wire EXEC_BATCH / EXEC_STREAM / CLI+output.txt）、EXPLAIN [ANALYZE] 计划树格式化与行数统计 |
| execution_common.h | MVCC 公共辅助声明：ReconstructTuple（撤销日志重建可见版本）、IsWriteWriteConflict（写写冲突判定） |
| executor_abstract.h | AbstractExecutor 基类 + eval_conds_on_record（SSI 谓词读精确匹配）；定义迭代协议与列元数据接口（含 null_flags 旁路通道） |
| aggregator.h | 聚合计算器族：Aggregator 抽象基类 + Count/Sum/Avg/Max/Min 五个实现 + createAggregator 工厂（全 Doxygen 注释，未重复添加） |
| execution_sort.h | SortExecutor：物化子执行器全部记录 → 按排序列 ix_compare 升/降序排序 → 逐行输出 |

## 文件清单与作用（批次 8 部分）

| 文件 | 作用 |
|---|---|
| executor_filter.h | FilterExecutor：条件过滤执行器（AND 语义 eval_conds，INT/FLOAT 跨类型比较） |
| executor_seq_scan.h | SeqScanExecutor：顺序扫描执行器（SSI 谓词读 + MVCC 补充记录集合 + advance 推进） |
| executor_index_scan.h | IndexScanExecutor：索引扫描执行器（范围定位 / all_eq 点查 / ORDER BY+LIMIT 下推三路，补充记录归并） |
| executor_projection.h | ProjectionExecutor：投影执行器（按投影顺序重排列元数据，缓存记录供 NLJ 复用） |
| executor_insert.h | InsertExecutor：插入执行器（2PL 表锁 → 物理插入 → 逐索引插入 → MVCC 冲突检测 → create_version → 写集/SSI 追踪） |
| executor_delete.h | DeleteExecutor：删除执行器（MVCC 可见性 → mark_delete 冲突检测 → SSI 反依赖 → WAL 先写 + 索引摘除 + 物理删除） |
| executor_update.h | UpdateExecutor：更新执行器（SET 子句应用 → 键变化检测 → 先 create_version → 索引先插新键 → 物理更新 → 删旧键） |
| executor_nestedloop_join.h | NestedLoopJoinExecutor：嵌套循环连接（O(\|L\|·\|R\|)，按 join_conds_ 逐对比较） |
| executor_index_nested_loop_join.h | IndexNestedLoopJoinExecutor：索引嵌套循环连接（O(\|L\|·log\|R\|)，复合索引"等值前缀+连接键"构造完整键） |
| executor_limit.h | LimitExecutor：LIMIT 行数截断执行器（计数器 + 透传） |
| executor_multi_sort.h | MultiSortExecutor：多列排序执行器（物化 + 按排序列逐列比较排序） |
| executor_aggregate.h | AggregateExecutor v1：无 GROUP BY 整表聚合（COUNT/SUM/AVG/MAX/MIN + HAVING + DISTINCT） |
| executor_aggregate_v2.h | AggregateExecutorV2：GROUP BY 哈希聚合（Aggregator 抽象族 + HAVING 过滤） |
| executor_count_index_aggregate.h | CountIndexAggregateExecutor：索引 COUNT 聚合（前缀等值 + 索引叶扫描计数，替代全表哈希） |
| executor_minmax_index_aggregate.h | MinMaxIndexAggregateExecutor：索引 MIN/MAX 聚合（有序取首/尾键，O(log N)） |
| executor_union.h | UnionExecutor：UNION 集合算子（多子树收集 → 类型转换 → 排序去重输出） |

## 核心函数索引

### execution_manager.h（QlManager）
- `QlManager(sm_manager, txn_mgr, planner)`：构造，绑定存储/事务/规划管理器
- `run_mutli_query(plan, context)`：DDL 执行（create/drop table、create/drop index）
- `run_cmd_utility(plan, txn_id, context)`：命令类语句（HELP/SHOW TABLES/DESC/SHOW INDEX/事务 begin/commit/abort/rollback/静态检查点/SetKnob/SetIsolationLevel/SetOutputFile/LoadPlan）
- `run_explain(plan, context)`：EXPLAIN（仅打印计划树）/ EXPLAIN ANALYZE（执行并附 rows= 统计）
- `select_from(executorTreeRoot, sel_cols, context)`：SELECT 输出——Wire EXEC_BATCH（BatchResultCollector 收集）、Wire EXEC_STREAM（META→ROW*→RESULT_END）、CLI 表格 + output.txt（缓存到扫描成功后再写）
- `run_load(plan, context, txn_id)`：LOAD CSV 批量导入（去 WAL 化，结束 flush_all_pages）
- `run_dml(exec)`：DML 执行（insert/delete/update，驱动执行器取一次结果）

### execution_manager.cpp（实现）
- `run_checkpoint_with_gate`：检查点主体（独占写屏障 → 写 CHECKPOINT 日志 → 刷全部脏页 → 原子发布恢复起点），显式与自动 checkpoint 共用
- `publish_restart_offset`：原子发布恢复起点偏移（tmp+rename，SIGKILL 不产生半写偏移）
- `execute_and_collect_stats` / `collect_stats_helper`：ANALYZE 行数统计（临时禁用 SSI 追踪；INLJ 右表按命中行数、NLJ 内表乘以外表行数）
- `format_plan_recursive` / `format_plan_with_stats` / `format_plan_without_stats`：EXPLAIN 计划树格式化（穿透 Sort/Limit；Project/Filter/Scan/Join 四种节点输出）
- `collect_table_names` / `comp_op_to_str` / `value_to_str` / `get_display_name`：格式化辅助
- `reset_row_counts` / `multiply_row_counts` / `update_scan_rows`：统计辅助

### executor_abstract.h
- `eval_conds_on_record(data, cols, conds)`：判断记录是否满足条件集（SSI 谓词读；无法精确判断时保守匹配）
- 迭代协议：`beginTuple` / `nextTuple` / `Next` / `is_end` / `rid`
- 输出元数据：`tupleLen` / `cols` / `getType` / `get_col` / `get_col_offset` / `null_flags`

### execution_sort.h（SortExecutor）
- `SortExecutor(prev, sel_col, is_desc)`：构造（从子节点列解析排序列元数据）
- `beginTuple`：物化全部输入 → ix_compare 排序 → 定位首行
- `nextTuple` / `Next` / `is_end` / `cols` / `tupleLen` / `rid` / `getType`

### execution_common.h
- `ReconstructTuple`：基础元组 + 撤销日志链重建可见版本（空 optional = 不可见）
- `IsWriteWriteConflict`：元组时间戳 vs 事务快照的写写冲突判定

## 关键设计说明

- **三路 SELECT 输出**：Wire EXEC_BATCH（帧收集）、Wire EXEC_STREAM（类型化流）、CLI/文本（表格 + output.txt）；output.txt 内容缓存在内存，扫描成功后才写入，SSI abort 时不残留表头。
- **NULL 旁路通道**：RmRecord 是定长字节无法表达 SQL NULL，`null_flags()` 按输出列顺序返回 NULL 标记（如空输入上的 MIN/MAX 必须返回 NULL）。
- **EXPLAIN ANALYZE 统计**：统计期间临时禁用 SSI 追踪避免污染并发依赖；INLJ 右子树只统计命中行数，NLJ 内表按外表行数乘算；行数不准确时保守继承子节点。
- **LOAD 去 WAL 化**：批量导入不写逐行 WAL / 不做分批提交（消除崩溃恢复 undo 误删窗口），持久性依赖装载结束的 flush_all_pages；唯一索引冲突时回滚已插记录与索引。
- **检查点主体复用**：显式 CREATE STATIC_CHECKPOINT 与后台自动 checkpoint 共用 run_checkpoint_with_gate；前置 gate 保证无在途事务，写屏障保证 WAL-before-page。
- **聚合器工厂**：createAggregator 按 AggType 分派；Aggregator clone 用于分组独立状态。

## 批次 8 核心函数索引（executor_*.h）

### executor_filter.h（FilterExecutor）
- `FilterExecutor(child, conds)`：构造（绑定子执行器与过滤条件，继承输出列/元组长）
- `beginTuple`：找第一条满足条件的记录（子执行器推进 + eval_conds 判定）
- `nextTuple`：推进到下一条满足条件记录；`Next`：move 语义返回缓存记录
- `eval_cond` / `eval_conds`：单条件评估（INT/FLOAT 跨类型比较）与 AND 语义全条件评估
- `get_col`：按 TabCol 查找输出列；`rid`/`cols`/`is_end`/`tupleLen`：透传

### executor_seq_scan.h（SeqScanExecutor）
- `SeqScanExecutor(sm_manager, tab_name, conds, context)`：构造（加载列与元组长）
- `beginTuple`：SSI 谓词读 + 构建 MVCC 补充记录集合 + advance 推进
- `nextTuple`：advance；`eval_conds`/`compare_values`/`eval_cond`：条件评估（跨类型比较 + 运算符判定）
- `get_mvcc_record`：MVCC 可见版本获取（已有详细注释跳过）

### executor_index_scan.h（IndexScanExecutor）
- 兼容构造 / 全参构造：绑定索引元数据与句柄，交换条件左右操作数（swap_op 对调比较符），all_eq_ 判定
- `beginTuple`：三路初始化——all_eq 点查（精确键 get_value 逐候选重建版本链 + 键级补漏）、
  ORDER BY+LIMIT 下推（索引正/逆序收集有序行短路）、范围扫描（lower_/upper_ 键区间 + 补充记录归并）
- `nextTuple`：点查/有序路径逐条输出候选行，范围路径继续两路归并
- `cmp_index_key`：按索引列序比较两记录索引键；`Next`/`rid`/`cols`/`tupleLen`/`is_end`/`getType`
- 私有辅助（已注释跳过）：set_remaining_all_max/min、cmp_cond(s)、build_extra_records、load_pending_index、produce_merged、get_mvcc_record、ssi_do_point_read

### executor_projection.h（ProjectionExecutor）
- `ProjectionExecutor(child, sel_cols)`：构造（按投影顺序重排列元数据）
- `beginTuple`/`nextTuple`：取行并投影缓存；`Next`：拷贝返回（保留缓存供 NLJ 多次访问）
- `make_proj_record`：按 sel_idxs_ 从输入行逐列 memcpy；`rid`：返回占位

### executor_insert.h（InsertExecutor）
- `InsertExecutor(sm_manager, tab_name, values, context)`：构造（校验列数）
- `Next`：执行插入——2PL 表锁 → 构造记录 → 物理插入（WAL/屏障/延迟可见）→ 逐索引插入 →
  MVCC 冲突检测 → create_version → 写集/SSI 追踪；唯一键冲突回滚抛 TransactionAbortException

### executor_delete.h（DeleteExecutor）
- `DeleteExecutor(...)`：构造（绑定表名/条件/待删 RID 列表）
- `Next`：写路径并发控制（MVCC 不取行锁）→ MVCC 可见性检查 → mark_delete 冲突检测 →
  SSI 反依赖 → 写集记录 → WAL 先写 + 索引摘除（register_deleted_key 键级补漏）+ 物理删除

### executor_update.h（UpdateExecutor）
- `UpdateExecutor(...)`：构造
- `Next`：逐 RID 取可见旧记录 → mark_delete → 预构建旧键 → 应用 SET 子句（自引用算术链）→
  键变化检测 → 先 create_version → 键变化索引先插新键 → 物理更新（WAL 先写）→ 删旧键
- 辅助：register_changed_column / register_moved_key 补漏登记

### executor_nestedloop_join.h（NestedLoopJoinExecutor）
- 构造：拼接输出列（右列 offset 前移左表元组长）
- `nextTuple`：内表下移继续查找；`Next`：拼接左右记录
- `beginTuple`/`find_next_match`/`eval_join_conds`/`compare_values`/`eval_cond`：连接匹配与评估

### executor_index_nested_loop_join.h（IndexNestedLoopJoinExecutor）
- 构造：解析右表元数据/索引句柄，拼接输出列
- `beginTuple`：左表取首行 → find_right_matches；`nextTuple`：先耗尽当前左行匹配再推进
- `Next`：拼接左右记录；`is_end`/`tupleLen`/`cols`/`rid`/`getType`
- 私有辅助（已注释跳过）：get_mvcc_record、ssi_track_right_read、index_key_offset、
  col_in_prefix、col_is_join_key、right_residual_pass、compare_cell、find_right_matches

### executor_limit.h（LimitExecutor）
- `LimitExecutor(child, num)`：构造；`beginTuple`：重置计数器；`nextTuple`：计数加一并透传
- `Next`/`rid`/`is_end`/`cols`/`tupleLen`/`getType`：透传

### executor_multi_sort.h（MultiSortExecutor）
- 构造：绑定子执行器与排序列/方向；`beginTuple`：物化并按排序列逐列比较排序
- `nextTuple`/`Next`/`rid`/`is_end`/`cols`/`tupleLen`/`getType`

### executor_aggregate.h（AggregateExecutor v1）
- `AggregateHashTable`：`value_key`（去重键）、`generateInitialAggregateValue`（初始聚合值）、
  `combineAggregateValues`（合并：COUNT 累加 / MAX·MIN 比较 / SUM·AVG 双精度累加）、
  `insertCombine`（插入或合并分组，登记 DISTINCT/双精度和/AVG 计数/插入顺序）
- `AggregateExecutor`：构造（解析选择列/HAVING/GROUP BY 输入索引 + 输出列元数据）、
  `beginTuple`（遍历累积 + HAVING 定位）、`nextTuple`、`Next`（空表默认值 / 分组行生成）、
  `cmp_cond`（HAVING 过滤比较）、`null_flags`（空输入 MAX/MIN NULL 旁路）

### executor_aggregate_v2.h（AggregateExecutorV2）
- `AggregateHashTableV2`：`insertCombine`（Aggregator 族累积）、`evaluateHaving`（HAVING 过滤）、
  `cmp_cond`（INT/FLOAT 提升比较）、迭代器/容器接口
- `AggregateExecutorV2`：构造（四步元数据收集）、`beginTuple`（Phase1 聚合 / Phase2 HAVING / Phase3 空表）、
  `nextTuple`、`Next`（GROUP BY 列 + 聚合列输出）、`rid`/`is_end`/`cols`/`tupleLen`/`getType`
- 私有辅助（已 Doxygen 注释跳过）：extractValue、writeValueToRecord、extractHavingAggTypes

### executor_count_index_aggregate.h（CountIndexAggregateExecutor）
- 构造：收集等值前缀与残余条件，预构建 prefix+极值后缀扫描键，输出列固定 INT COUNT
- `beginTuple`：探测无版本链快速路径 → count_visible_entries 分区计数 → 写回结果
- `count_visible_entries`：索引叶扫描计数（index_only 直接计数 / 逐条目可见性判定 + 补充删除行）
- `rid_key`（去重键）、`fetch_visible_record`、`collect_visible_absent`（补充删除行）、
  `nextTuple`/`is_end`/`tupleLen`/`cols`/`Next`/`null_flags`

### executor_minmax_index_aggregate.h（MinMaxIndexAggregateExecutor）
- 构造：定位被聚合列索引键偏移，收集等值前缀与残余条件，预构建搜索键
- `beginTuple`：按 AGG_MIN/AGG_MAX 调 find_min_value / find_max_value；空结果置 NULL
- `find_min_value`：正向扫描取第一个前缀匹配可见条目；`find_max_value`：predecessor 逆序取前驱
- `entry_ok`（可见性+残余条件）、`write_output`、`value_less/greater_than_output`（补充归并）、
  `collect_visible_absent`、`fetch_visible_record`、`rid_key`

### executor_union.h（UnionExecutor）
- 构造：绑定子执行器列表与统一输出列/长度
- `beginTuple`：多子树收集元组 → 逐列类型转换（INT→FLOAT、CHAR 取长）→ 排序去重
- `nextTuple`/`Next`/`rid`/`is_end`/`cols`/`tupleLen`/`getType`；`compare_records`：全列逐列比较

## 关键设计说明（补充：批次 8 执行器）

- **三路索引扫描（IndexScan）**：all_eq 点查（每索引列恰一个 OP_EQ 常量 → 精确键逐候选重建版本链 + 键级补漏）、
  ORDER BY+LIMIT 下推（索引序天然有序 → 达 limit 短路）、范围扫描（逐列填充键区间 + 补充记录归并）。
- **补充记录集合（MVCC 补漏）**：物理/索引上已消失但快照仍可见的记录（并发 DELETE/改键），
  索引扫描无法经 B+ 树看到，需从 MvccManager 补回；有界扫描用 KeyRangeFilter 键区间精确短路。
- **索引聚合改写**：planner 把单表 COUNT/MIN/MAX 改写为索引聚合——COUNT 前缀等值后叶扫描计数，
  MIN/MAX 取区间首/尾键，O(log N + k) 替代全表哈希聚合；空结果 COUNT=0、MIN/MAX 为 NULL。
- **写路径 WAL-before-page**：INSERT 物理先写 + 延迟可见（PinnedGuard/PublishGuard），
  UPDATE/DELETE 先写 WAL 再改页；索引维护"先插新键后删旧键"消除键移动的不可见窗口。
- **INLJ 复合键构造**："右表等值常量前缀 + 连接键"填充完整索引键；残余过滤（right_residual_pass）
  保证切到 INLJ 后与 NLJ+Scan 语义一致（连接键列不被常量覆盖时须重新过滤）。
