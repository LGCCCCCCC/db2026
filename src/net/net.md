# net/ 网络协议层（Wire Protocol）注释文档

> 2026 备赛注释工程：本目录文件已补充函数级注释（仅增加，未改动任何代码）。
> 模块职责：实现 RMDB 与测评系统之间的公开字节级网络协议（决赛版本，附件 A）。
> 每条客户端连接一个线程，循环执行：握手校验 → 读 frame → 按 tag 分发（EXEC_STREAM /
> PREPARE_SET / EXEC_BATCH）→ 委托 analyze → optimize → portal 管线执行 SQL →
> wire_response 编码输出。所有多字节整数均为大端序（big-endian）。

## 文件清单

| 文件 | 作用 |
|---|---|
| wire_protocol.h | 协议常量（frame tag / SQL type / 状态码）、大端读写工具、有界读游标 ReadCursor、frame 头编解码、列类型映射 |
| wire_io.h | 底层 socket I/O：循环读写完整 header 与 payload；握手校验；完整 frame 读取 |
| wire_response.h | 响应构造：EXEC_STREAM 流式编码（META→ROW*→RESULT_END）与 EXEC_BATCH 结果收集器 |
| wire_session.h | 连接级会话状态：PREPARE_SET 安装的语句字典 PreparedDict、参数绑定槽位、计划缓存元数据 |
| wire_intent.h | 写意向预留（write-intent reservation）：真 No-Wait 热点行级意向锁 IntentManager（分片哈希表） |
| wire_connection.h | 连接处理声明：全局依赖注入 WireDeps、bind_params 与 handle_wire_connection 声明 |
| wire_connection.cpp | 连接处理实现：请求循环、三种 tag 分发、A3 参数绑定/模板缓存/P1 计划树缓存、写意向预检、事务生命周期管理 |
| CMakeLists.txt | 构建配置（非注释对象） |

## 核心函数索引

### wire_protocol.h
- `put_u16 / put_u32 / put_u64 / put_i32 / put_bytes`：大端整数/字节追加写入输出缓冲
- `get_u16 / get_u32 / get_u64 / get_i32`：从内存指针解析大端整数
- `ReadCursor`：有界读游标 —— `remaining`（剩余字节）、`eof`（到末尾）、`need`（越界校验）、
  `u8/u16/u32/i32`（大端读取前移）、`bytes`（零拷贝 n 字节读取）
- `FrameHeader`：frame 头内存表示；`encode_frame_header` / `decode_frame_header`：线上 8 字节头编解码
- `coltype_to_wire`：内部 ColType → 线协议 SqlType 映射

### wire_io.h
- `read_exact`：循环读取恰好 n 字节（EINTR 重试，对端关闭返回 false）
- `write_all`：循环写出恰好 n 字节；std::string 便捷重载
- `do_handshake`：读取客户端 8 字节，校验 magic 与 major 版本，原样回送
- `read_frame`：读取完整请求 frame（校验 reserved=0 与 payload ≤ 1 MiB，填充 header+payload）

### wire_response.h
- `encode_cell`：单个 cell 类型化编码（present 位 + INT32/FLOAT32/CHAR 值）
- `encode_column_def`：列定义编码（name_bytes + name + sql_type）
- `StreamResponse`：EXEC_STREAM 流式发送器 —— 构造/`ok`、`send_meta`、`send_row`（null_flags 输出
  present 位）、`send_result_end`、`send_command_ok`、`send_error`、`send_txn_abort`、私有 `send_frame`
- `BatchResultCollector`：EXEC_BATCH 结果收集器 —— 构造、`set_declared_types`（schema 对账）、
  `begin_query`（记 operation_index + 预留 row_count）、`add_row`（列数/类型校验后串联 cell）、
  `finish`（回填 row_count）、`row_count`

### wire_session.h
- `PreparedBindTarget`：A3 参数绑定槽位（kind 区分 COND_RHS/SET_RHS/SET_ARITH/INSERT_VALUE）
- `PreparedStatement`：单条已准备语句（参数类型/SQL 模板/schema/写意向元数据/cached_query/P1 计划树缓存）
- `PreparedDict`：连接级语句字典 —— `install`（原子替换 + 预计算可写表集合）、`clear`、
  `is_writable_table`、`has`、`find`、`order`、`size`

### wire_intent.h
- `IntentManager::try_acquire`：按 (shard, key) 全局序获取一组意向 key，真 No-Wait（timeout=0
  冲突立即失败）；`release`：释放 owner 持有的一组 key 并唤醒等待者；`shard_of`：高位混洗取模分片
- `intent_hash_init / intent_hash_bytes / intent_hash_str`：FNV-1a 64 位哈希（表名+参数字面量折叠成 key）

### wire_connection.h
- `WireDeps`：全局依赖注入结构（sm/txn/planner/optimizer/ql/portal/analyze/parser_mutex）
- `bind_params`：把 typed value 安全拼回 SQL 模板的 $n（CHAR 引号转义防注入）
- `handle_wire_connection`：处理单个已握手连接

### wire_connection.cpp
- 静态配置：`kIntentWaitTimeoutMs`（0ms 真 No-Wait）、`g_intent_backoff_ms`（重试节流退避）、
  `g_batch_release_enabled`（批级提前释放）、`g_intent_lock_enabled`（意向锁 A/B 开关）、
  `g_wire_debug`、`g_slow_diag/g_slow_ms`（慢路径诊断）、`g_abort_stats`、`g_parallel_exec`
- `wire_now_ms`：相对启动时钟；`abort_reason_name`：AbortReason → 诊断字符串
- 分类辅助：`sql_is_ddl` / `sql_is_readonly` / `stmt_is_txn_end` / `exec_should_parallel`
  （C1 全局执行锁并行档位判定）
- 参数绑定：`bind_params`、`format_float_literal`（定点十进制，词法器不接受科学计数法）、
  `quote_string_literal`、`decode_param_value`（typed cell 解码 + 字面量产出）
- A3 模板/计划缓存：`scan_value_tokens`（文档序值字面量扫描）、`deep_copy_value`、
  `clone_query_template`（深拷贝 Query 模板）、`locate_query_slot(_const)`（槽位定位）、
  `rebind_value`（就地重写标量+raw）、`bind_query_params`、`slot_type_matches`、
  `compile_query_bind_targets`（文档序锁步配对，判定可缓存性）、`collect_plan_value_slots`
  （P1 计划树内嵌 Value 槽位收集）
- 事务与执行：`prepare_txn`（复用/新建会话事务）、`execute_query_body`（plan→portal→run→drop
  + 异常回滚统一处理 + 隐式事务自动提交）、`execute_prepared_sql`（P1 缓存计划树快路径 /
  旧快路径兜底）、`execute_core`（文本 SQL：parse → analyze → execute_query_body）
- 分发处理：`handle_exec_stream`、`handle_prepare_set`（模板验证 + schema 提取 + 原子安装 +
  PREPARE_OK 回送）、`handle_exec_batch`（operation 解码 → 写意向预检 → 顺序执行 →
  结果收集 → BATCH_RESULT 构造）
- batch 辅助：`release_session_intents` / `abort_active_txn`（AUTO_ABORT 语义清理）、
  `send_batch_error`（解码前失败顶层 ERROR）、`send_batch_txn_abort`（意向冲突立即失败）、
  `execute_batch_op`（快/慢路径选择）
- 写意向元数据：`wi_lower`（小写归一）、`wi_read_ident`（标识符读取）、`wi_where_ordinals`
  （WHERE 等值 $n 提取）、`analyze_write_intent`（填充 intent_table/key_ordinals/is_write）、
  `validate_param_markers`（$n marker 稠密集合校验）

## 关键设计说明

- **双路径协议**：EXEC_STREAM（任意 SQL，流式 META→ROW*→RESULT_END）与
  PREPARE_SET / EXEC_BATCH（排名高频路径，连接级语句字典 + 批执行）。
- **A3 真预编译**：PREPARE 阶段 parse+analyze 得模板 Query（文档序对齐校验判定可缓存性），
  P1 再规划一次缓存计划树；EXEC_BATCH 快路径只按 plan_bind_slots 就地重写 plan 树内嵌
  Value（Value.raw 与 plan 树共享缓冲），零 clone、零 re-plan。
- **写意向预留（真 No-Wait）**：热点行级意向锁 key = hash(表名, WHERE 等值参数值)；
  按 (shard, key) 全局序获取无死锁，timeout=0 冲突立即失败（零 SQL 执行代价），
  tester 重试自然收敛到串行化速率；意向随事务持有、收尾批提前释放；正确性由
  MVCC mark_delete 兜底。20ms 短等待（convoy 放大）与逐 batch 释放的窗口均已被实测否决。
- **C1 并行执行开关**：RMDB_PARALLEL_EXEC 0/1/2/3 渐进放开全局执行锁；2PL 阻塞档位与
  DDL 恒串行（DDL 走独立 g_catalog_mutex），仅 MVCC 档位下 DML/SELECT 并行。
- **事务生命周期**：显式事务（BEGIN/COMMIT 分布在不同 batch 往返）跨 EXEC_BATCH 保持；
  隐式事务语句结束自动提交；AUTO_ABORT 下任何解码/执行失败必须先清理活动事务再回响应。
- **EXEC_BATCH 对账**：执行期输出 schema（列数/类型）必须与 PREPARE 声明一致，不一致
  立即抛异常，避免客户端按声明解码错位把"1 行"误读成 0 行/多行。
