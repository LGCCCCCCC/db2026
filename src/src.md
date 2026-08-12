# src/ 根目录注释文档

> 2026 备赛注释工程：本目录根级文件已补充函数级注释（仅增加，未改动任何代码）。
> 根目录文件为全局基础定义与进程入口：类型/异常定义、结果打印、Portal 层、服务端入口 main、单元测试。

## 文件清单

| 文件 | 作用 |
|---|---|
| defs.h | 全局通用定义：枚举流序列化模板、Rid（页号+槽位）、ColType/coltype2str、RecScan 扫描抽象基类 |
| errors.h | 异常体系：RMDBError 基类 + Internal/Unix/文件系统/RM/IX/SM/QL 各层派生异常 |
| portal.h | Portal 层：Plan → Executor 转换（convert_plan_executor 分派中心）、语句启动/执行/清理 |
| record_printer.h | RecordPrinter：定宽表格结果打印到 Context 缓冲（整行原子写入 + ellipsis 截断） |
| rmdb.cpp | 服务端入口：全局管理器构建、CLI/双协议通道、自动 checkpoint 线程、崩溃恢复、信号处理 |
| unit_test.cpp | Google Test 单元测试：LRU/BufferPool/存储/记录管理器测试与并发测试 |
| CMakeLists.txt | 构建配置（非注释对象） |

## 核心函数索引

### defs.h
- 枚举 `operator<< / >>` 模板：按底层整数值序列化枚举（SFINAE 限定枚举类型，元数据持久化依赖）
- `Rid`：物理行定位 —— `operator==`（页号+槽位相同）、`operator!=`、`operator<`（页号优先字典序）
- `coltype2str`：ColType → 字符串名称；`RecScan`：扫描抽象基类（next / is_end / rid 虚接口）

### errors.h
- `RMDBError`：异常基类（消息统一带 "Error: " 前缀，what()/get_msg_len()），派生类均为一句话构造函数（自明，未重复注释）

### portal.h
- `portalTag`：Portal 语句类别枚举（SELECT / DML / MULTI_QUERY / CMD_UTILITY / EXPLAIN）
- `PortalStmt`：语句包装（类别 + 输出列 + 执行器树根 + 计划树）
- `Portal::start`：计划 → PortalStmt（EXPLAIN 直通、Utility/DML 分派、SELECT 递归提取 sel_cols 与别名）
- `Portal::run`：按 tag 分发到 ql（run_explain / select_from / run_dml / run_mutli_query / run_cmd_utility）
- `Portal::drop`：清空资源；`Portal::convert_plan_executor`：Plan → Executor 递归转换分派中心
  （Projection → Filter → SeqScan/IndexScan → INLJ/NLJ → MultiSort/Sort → Aggregate → Union → Limit）
- 注意：UPDATE/DELETE 的 WHERE 扫描期间禁用 SSI 读跟踪（只做写端检查，不做读端依赖）

### record_printer.h
- `RecordPrinter` 构造：绑定列数；`print_separator`：分隔线逐列输出；
  `print_record`：整行原子写入（列超宽截断 "..."，放不下整行不发，避免半行被解析出错）；
  `print_record_count`：行数统计行（ellipsis_ 时 "..." 占位）

### rmdb.cpp
- 全局管理器构建：disk/buffer_pool/rm/ix/sm/lock/txn/planner/optimizer/ql/log/recovery/portal/analyze
- `auto_checkpoint_bytes`：checkpoint 阈值（默认 1GB，RMDB_AUTO_CHECKPOINT_BYTES 可覆盖）；
  `record_checkpoint_offset` / `get_last_checkpoint_offset`：WAL 增量判定偏移记录（惰性读 ckpt 文件）；
  `try_auto_checkpoint`：后台线程每 100ms 粗判 + 取 gate 后精判，执行检查点
- `sigint_handler`：只置 should_exit + longjmp（避免在信号处理器中做非 async-signal-safe 操作）；
  `crash_handler`：崩溃信号打印 backtrace 后恢复默认处理产生 core
- `SetTransaction`：复用/新建会话事务（清理已结束旧事务对象防 txn_map 增长）
- `client_handler`：每连接一线程 —— 前 4 字节协议探测（Wire 握手 / 旧文本 SQL）→ Wire 路径
  handle_wire_connection → 文本路径循环解析执行（含 set output_file 拦截、自动提交、异常回滚、
  RMDBError 回滚修复、语法错误 failure 判定）；连接关闭时回滚残留显式事务
- `start_server`：socket 初始化 → TCP_NODELAY（消 Nagle+延迟 ACK 累积延迟）→ accept 循环
  （堆分配 fd 防并发覆盖）→ 关闭时刷盘 + close_db
- `main`：注入日志管理器（WAL 先行）→ 信号注册 → 打开/创建库 → analyze/redo/undo 恢复 →
  LSN/事务 ID 推进 → 刷盘 → start_server

### unit_test.cpp
- 测试辅助：`mock_get_page`（mock 缓冲取页）、`check_disk`/`check_disk_all`（磁盘一致性校验）、
  `check_cache`/`check_cache_all`（缓冲池一致性校验）、`rand_buf`/`rand_fd`（随机数据/文件）、
  `rid_hash_t`/`rid_equal_t`（Rid 无序容器仿函数）、`check_equal`（记录文件全面校验）、`Rid operator<<`
- 测试类：`BigStorageTest` / `BufferPoolManagerTest` / `BufferPoolManagerConcurrencyTest`（SetUp/TearDown
  建目录、建文件、打开句柄 / 清理）
- 测试用例：`LRUReplacerTest`、`BufferPoolManagerTest`、`ConcurrencyTest`（5 线程 × 50 轮）、
  `StorageTest::SimpleTest`（磁盘/缓冲池随机读写 + 刷盘校验）、`RecordManagerTest::SimpleTest`
  （1000 轮随机插入/更新/删除 + 重开文件校验）

## 关键设计说明

- **双通道启动**：accept 后用 MSG_PEEK 探测前 4 字节 —— 匹配 "RMDB" 魔数走 Wire Protocol
  （handle_wire_connection），否则走旧文本协议（readline 式逐条 SQL）。
- **WAL-before-page**：main 中先把 log_manager 注入 buffer_pool_manager，保证页驱逐/刷盘前先刷日志。
- **崩溃恢复流水线**：analyze → initialize_after_recovery（LSN 续号）→ redo → undo →
  set_next_txn_id（事务 ID 推进到日志最大值之后，防止跨进程重启复用旧 ID 误删批次）。
- **自动 checkpoint**：WAL 增量达阈值才动作（默认 1GB），进度屏障 gate 冻结新事务等存量排空，
  检查点主体复用 run_checkpoint_with_gate；任何异常静默返回、下轮重试。
- **RMDBError 也必须回滚**：文本路径捕获 RMDBError 时若事务仍活跃则 abort + cleanup，
  否则已做的物理写入会被隐式自动提交污染最终状态（aborted transactions leave partial writes 根因）。
