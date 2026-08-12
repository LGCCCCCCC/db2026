# recovery/ 恢复层

> 2026 备赛注释工程：本目录所有文件均已补充函数级注释（仅增加，未改动任何代码）。

## 模块职责

实现 WAL（Write-Ahead Log）日志格式、日志管理器与 ARIES 三阶段崩溃恢复：
- **日志格式**：log_defs.h 定义日志头字段偏移常量；log_manager.h 定义 LogType 与各类型 LogRecord 子类（begin/commit/abort/insert/delete/update/checkpoint）
- **日志管理器**：LSN 分配、双缓冲组提交、后台 writer 线程落盘（fdatasync 后台执行）、WAL-before-page（按页 LSN 精确刷段）、静态检查点日志侧工作、写路径/检查点屏障
- **崩溃恢复**：analyze（扫描定事务归属）→ redo（重放已提交）→ undo（回滚未提交 + final 索引收敛），期间同步维护索引避免全量重建

## 文件清单与作用

| 文件 | 行数 | 作用 |
|---|---|---|
| log_defs.h | 43 | 日志头字段偏移常量（OFFSET_*）、LOG_HEADER_SIZE、FLUSH_TIMEOUT（纯常量，无函数） |
| log_manager.h | 615 | LogType 枚举 + LogRecord 基类及 7 个子类（序列化/反序列化/打印）；LogBuffer；LogManager（LSN/缓冲/组提交/writer 线程/检查点屏障）；WriteBarrierGuard |
| log_manager.cpp | 402 | LogManager 实现：组提交参数、writer_loop 主循环、write_checkpoint_log、flush_and_sync 等 |
| log_recovery.h | 187 | RecoveryManager 声明：三阶段接口 + 恢复辅助映射（redo/undo 集合、事务日志偏移、latest_committed_offsets、索引修复候选） |
| log_recovery.cpp | 1481 | 恢复实现：辅助函数（is_record_safe / insert_into_indexes / ensure_index_points_to 等）+ analyze / redo / undo + final 收敛 |

## 核心类/函数索引

### log_manager.h
- `LogRecord` 基类：`serialize`（头部 5 字段落 dest）/ `deserialize` / `format_print`
- 各子类（Begin/Commit/Abort/Insert/Delete/Update/Checkpoint）：默认构造（置 INVALID）、带参构造（计算 log_tot_len_ + 拷贝表名）、析构（释放 table_name_）、serialize/deserialize（数据区布局：记录 + Rid + 表名）、format_print
- `LogBuffer`：构造 + `is_full`
- `LogManager`：
  - `add_log_to_buffer`：追加待刷缓冲 + 分发 LSN（缓冲满先落盘）
  - `flush_log_to_disk` / `flush_log_to_disk_until` / `flush_and_sync`：落盘接口（立即刷 / 按目标 LSN / 组提交）
  - `request_flush_and_wait`：组提交核心请求-等待
  - `get_persist_lsn` / `get_persist_offset`（int64 版防 2GB 溢出）
  - `write_checkpoint_log`：检查点日志侧原子工作（刷缓冲 → 记偏移 → 追加 CHECKPOINT）
  - `initialize_after_recovery`：对齐 LSN 计数
  - `lock_write_barrier_shared` / `checkpoint_barrier`：写路径与检查点屏障
  - `writer_loop`：后台 writer 主循环（组提交等待窗 → 锁外 write+fdatasync）
  - `rethrow_writer_error_unlocked`：writer 错误向调用方传播
- `WriteBarrierGuard`：RAII 共享屏障守卫（构造加锁 / 析构解锁）

### log_manager.cpp
- 组提交参数：`GroupCommitMaxWaitUs`（RMDB_GROUP_COMMIT_WAIT_US）、`GroupCommitTargetWaiters`（RMDB_GROUP_COMMIT_TARGET_WAITERS）、`SlowDiagEnabled`

### log_recovery.h / .cpp
- `LogEntry` / `RedoLogsInPage`：恢复辅助结构
- `RecoveryManager`：`analyze` / `redo` / `undo` / `max_txn_id` / `max_lsn`
- 静态辅助函数：
  - `is_record_safe`：查 slot 是否有记录（正确处理 unpin）
  - `insert_into_indexes` / `delete_index_points_to` / `ensure_index_entry` / `delete_exact_index_entry` / `ensure_index_points_to` / `make_index_key`：恢复期索引维护（幂等 / 精确 (key,rid) 删除 / other_live_owner 保护）
- 成员函数：`ensure_page_exists`（补页）、`load_log_into_memory`（大块读入）、`log_at`（镜像定位）、`collect_committed_maps`（已提交映射）、`undo_log_record`（单条撤销）、`add_index_repair_candidate`（登记候选）、`repair_index_candidates`（final 收敛，≤4 轮）、`reconcile_current_indexes`（单候选收敛）、`repair_committed_insert_keys`（已提交 INSERT 键兜底）

## 关键设计说明

- **组提交双缓冲**：add_log_to_buffer 只追加 pending_buffer_；writer 换入 flush_buffer_ 后【锁外】write_log + sync_log，提交线程在 flush_cv_ 上等待共享同一次落盘。等待窗（默认 100us / 8 人）把慢盘上的多次 fdatasync 合并为一次。
- **WAL-before-page（B2-2）**：页首 8 字节存页 LSN；驱逐脏页前 `flush_log_to_disk_until(page_lsn)` 精确刷段；写执行器在 [物理写 → WAL 追加 → 设页 LSN] 全程持写路径共享屏障，与 STATIC_CHECKPOINT 的独占屏障互斥，杜绝"脏页先落盘而日志未追加"窗口。
- **恢复全量覆盖**：analyze/undo 必须扫描【整个 WAL】（含 checkpoint 前）——CHECKPOINT 的 flush_all_pages 会把在途未提交事务脏页一并刷盘，只从 checkpoint 起扫会漏掉这些事务导致未提交行残留。redo 只重放 checkpoint 之后已提交日志。
- **slot 归属保护（升级版第 3 步）**：纯 key 表字节相同无法用 memcmp 区分归属，undo 各分支按"该 rid 上是否存在晚于本日志的已提交写入"（latest_committed_offsets_）+ "字节相同的已提交值镜像"（latest_committed_values_，同值双胞胎保护）判定是否跳过物理撤销，避免误回滚已提交数据。
- **final 堆派生索引收敛（方案 3）**：bulk_load keep-first 重建索引时同 key 并发对的键可能分给已中止行；undo 后对候选行做收敛——活行确保索引项、死行清理悬挂项并把同键索引项重指向同 key 已提交行（repair_committed_insert_keys 兜底保证"每个已提交 INSERT 都有索引项"）。
