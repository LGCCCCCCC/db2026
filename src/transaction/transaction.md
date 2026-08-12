# transaction/ 事务层

> 2026 备赛注释工程：本目录所有文件均已补充函数级注释（仅增加，未改动任何代码）。

## 模块职责

实现事务管理、锁管理与并发控制（MVCC 多版本 + SSI 可串行化快照隔离 + 传统 2PL）：
- **事务对象**：Transaction 的 UndoLog 回滚链、锁集合、写集合、隔离级别与状态机
- **MVCC**：每条记录的多版本链、快照读可见性、first-committer-wins 写写冲突检测、Watermark 支撑的版本回收水位、64 分片版本存储
- **SSI**：读/写集合追踪 + rw 反依赖图 + 危险结构检测（Tin ->rw Tpivot ->rw Tout）
- **传统锁管理**：行/表级 S/X/IS/IX/SIX 锁 + wait-die 死锁预防 + MVCC 写路径 No-Wait 行锁
- **事务管理器**：begin/commit/abort 生命周期 + 静态检查点屏障（freeze → drain → 排空）

## 文件清单与作用

| 文件 | 行数 | 作用 |
|---|---|---|
| txn_defs.h | 228 | 公共定义：TransactionState / IsolationLevel / WType / WriteRecord / UndoLink / LockDataId / AbortReason / TransactionAbortException |
| transaction.h | 229 | `Transaction` 类：身份/快照/隔离级别/状态机/WAL 链/写集合/索引页集/锁集合/MVCC 时间戳与版本操作集合 |
| transaction_manager.h | 264 | `VersionUndoLink` 转换、`CheckpointBarrierGuard`（RAII 屏障）、`TransactionManager`（begin/commit/abort/写集合/水位） |
| transaction_manager.cpp | 456 | 事务生命周期实现：begin 时间戳快照、commit 发布 + last_commit_ts 推进、abort 物理回滚 + 版本链清理、checkpoint gate |
| watermark.h / watermark.cpp | 56/89 | `Watermark`：事务提交时间戳的有序集合，支撑活跃事务 min start_ts 的 O(1) 查询（AddTxn/RemoveTxn/UpdateCommitTs/FinishTxn） |
| mvcc_manager.h | 2117 | `MvccManager`：版本链存储（64 分片）、可见性判定、写写冲突检测、版本回收、退役队列 GC |
| ssi_manager.h | 460 | `SsiManager`：点读/谓词读/写集合追踪 + rw 依赖图 + SSI 危险结构检测 + GC |
| concurrency/lock_manager.h | 90 | `LockManager`：LockMode/GroupLockMode/LockRequest/LockRequestQueue + 加锁接口声明 |
| concurrency/lock_manager.cpp | 644 | 加锁实现：行/表级各类锁 + wait-die + No-Wait 行锁 + 退避重试 + unlock |

## 核心类/函数索引

### mvcc_manager.h（其余文件详见各自文件头注释）
- 版本链：`create_version` / `mark_delete`（O(1) 快速路径 + 全链回退）/ `commit_versions` / `abort_versions` / `gc_versions`
- 可见性：`compute_visible_nolock` / `get_visible_absent_records` / `get_visible_updated_records` / `get_visible_changed_key_records`（两阶段扫描防锁序死锁）
- 冲突检测：`check_insert_conflict` / `is_rid_reusable`（槽位安全复用判定）
- 时间戳与活跃集：`get_current_ts` / `alloc_commit_ts` / `add_active_txn[_with_ts]` / `remove_active_txn` / `get_min_active_start_ts`（Watermark O(1)）
- 退役队列：`sweep_unsettled_sets`（预算制收敛）+ `flush_retired` / `drain_retired`

### transaction.h
- `Transaction`：构造、getter/setter 组（identity/state/mvcc/write_set/lock_set/undo_log/version 操作集）、`GetUndoLog` / `AppendUndoLog`

### transaction_manager.h / .cpp
- `VersionUndoLink::FromOptionalUndoLink`：版本链链接字段转换
- `CheckpointBarrierGuard`：移动构造/赋值/析构/reset（RAII 屏障）
- `TransactionManager`：`begin`（last_commit_ts 快照）/ `commit`（发布 + 水位推进）/ `abort`（物理回滚 + 版本清理 + 时间戳回退）、写集合登记、`request_checkpoint_gate` / `release_checkpoint_request` / `acquire_checkpoint_shared_guard`（静态检查点三阶段）

### watermark.h / .cpp
- `Watermark`：构造、`AddTxn`（登记 start_ts）、`RemoveTxn`、`UpdateCommitTs`（提交时替换）、`FinishTxn`（清理）、`GetWatermark`（min start_ts，空集返回 INVALID_TS）

### ssi_manager.h
- 读集合：`clear_table` / `add_read_record` / `add_predicate_read`
- 写集合：`add_write_record` / `register_txn_start`
- 依赖检测：`on_write`（检查点读与谓词读建立 reader→writer）/ `on_read`（不可见写入者建立 reader→writer）
- 生命周期：`commit_txn`（保留读集合/依赖边供检测）/ `cleanup_txn`（清状态 + 定期 GC）
- 私有：`add_rw_dep_nolock` / `get_start_ts_nolock` / `get_commit_ts_nolock` / `are_concurrent` / `check_dangerous_structure_nolock` / `is_tout_before_tin` / `gc_nolock`

### concurrency/lock_manager.h / .cpp
- `lock_shared_on_record` / `lock_exclusive_on_record`：wait-die 版行锁
- `lock_exclusive_on_record_nowait` / `_retry`：MVCC 写路径 No-Wait 行锁（冲突即失败 / 有限退避重试）
- `lock_shared_on_table` / `lock_exclusive_on_table` / `lock_IS_on_table` / `lock_IX_on_table`：表级锁
- `unlock`：释放锁 + 更新组模式 + 唤醒等待者 + 空队列清理

## 关键设计说明

- **锁序纪律**：`RM.latch_ → version_shard_latch → latch_` 恒单向；持分片锁时不回调 is_present（改为两阶段扫描），杜绝反向锁序死锁。
- **No-Wait 行锁防死锁**：MVCC 写路径不参与 wait-die 的 cv_.wait（避免 g_execute_mutex 下环状死锁），冲突即失败由调用方 abort 或退避重试（RMDB_LOCK_RETRIES/RETRY_US 调节）。
- **SSI 只作用于 SER 事务**：非 SER 事务不登记读/写集合，commit_txn 对无 SSI 状态的事务直接清理，避免大数据装载下集合无限膨胀。
