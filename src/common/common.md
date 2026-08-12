# common/ 公共基础层

> 2026 备赛注释工程：本目录所有文件均已补充函数级注释（仅增加，未改动任何代码）。

## 模块职责

提供全库共享的基础设施：公共类型定义、执行上下文、全局配置、诊断打点、异常体系与并发原语。被 analyze/execution/parser/storage 等几乎所有上层模块依赖，是全系统最底层的公共层。

## 文件清单与作用

| 文件 | 行数 | 作用 |
|---|---|---|
| common.h | 204 | 公共类型：`TabCol`（表列引用）、`Value`（类型化值）、`CompOp`/`ArithOp` 运算符枚举、`Condition`（条件表达式）、`ArithStep`/`SetClause`（UPDATE SET 自引用表达式） |
| context.h | 79 | `Context` 执行上下文：贯穿单条 SQL 的会话状态（锁/日志管理器、当前事务、文本输出缓冲、MVCC/SSI 指针、会话隔离级别、Wire Protocol 输出通道） |
| config.h | 78 | 全局配置与常量：页大小/缓冲池大小、各类 INVALID 哨兵值、事务 ID 起点、日志与 checkpoint 命名、类型别名（frame_id_t/page_id_t/txn_id_t 等） |
| diag.h | 46 | 诊断打点：`DiagStampEnabled` 开关、`diag_abs_ms` 毫秒时钟、`diag_stamp` 单次 fprintf 式打点（RMDB_SLOW_DIAG=1 生效） |
| exception.h | 139 | 异常体系：`ExceptionType` 枚举 + `Exception` 基类（GetType / ExceptionTypeToString）+ `NotImplementedException` / `ExecutionException` 派生异常 |
| writer_preferred_shared_mutex.h | 76 | 写者优先共享互斥量：`lock_shared`/`unlock_shared` 多读者并行、写者等待时新读者不再进入（防写者饥饿）、`lock`/`unlock` 排他 |

## 核心类/函数索引

### common.h
- `struct TabCol`：表列引用（表名+列名+别名），`operator<` 提供字典序比较（map/set 的 key 用）
- `struct Value`：类型化值
  - 构造/析构：默认/拷贝/移动构造、拷贝/移动赋值、默认析构
  - `set_int` / `set_float` / `set_str`：按类型设置值
  - `init_raw(len)`：序列化为 RmRecord 原始字节缓冲（索引键/堆记录比较用）
  - `operator==`：按类型比较值相等
- `struct Condition`：WHERE/HAVING/ON 条件（聚合类型 + 左列 + 比较符 + 右值/右列）
- `struct SetClause`：UPDATE SET 子句（支持 `col = ref_col [op val]...` 自引用表达式链）

### context.h
- `Context::Context(...)`：构造函数，绑定执行依赖并默认 REPEATABLE_READ 隔离级别
- `Context::text_buffer_writable()`：旧文本协议缓冲区是否可写（Wire Protocol 路径 data_send_ 为 nullptr 时避免越界写）

### diag.h
- `DiagStampEnabled()`：环境变量 RMDB_SLOW_DIAG 开关（惰性求值一次）
- `diag_abs_ms()`：相对进程启动的绝对毫秒（steady_clock）
- `diag_stamp(fmt, ...)`：加 `[STAMP]` 前缀的诊断打点（时间戳 + 线程 id），关闭时零开销

### exception.h
- `Exception::Exception(msg[, print])` / `Exception::Exception(type, msg[, print])`：构造（DEBUG 下打印）
- `Exception::GetType()`：返回异常类型
- `Exception::ExceptionTypeToString(type)`：类型枚举 → 可读字符串
- `NotImplementedException(msg)` / `ExecutionException(msg)`：派生异常构造

### writer_preferred_shared_mutex.h
- `lock_shared()`：共享锁（无写者等待且无写者活跃时进入）
- `unlock_shared()`：释放共享锁（读者归零唤醒写者）
- `lock()`：排他锁（写者优先，等读者清空进入）
- `unlock()`：释放排他锁（唤醒所有等待者）

## 关键设计说明

- **Value 的 union 布局**：int/float 共享内存，string 走 `std::string`；`init_raw` 负责把值转成堆记录/索引键所需的字节格式。
- **写者优先锁**：`std::shared_mutex` 在读多写少时会写者饥饿，本实现用"写者等待时禁止新读者进入"保证写者有界等待；用于表数据文件句柄的记录级读并发化。
- **config.h 无函数**：纯常量定义文件，无需函数级注释。
