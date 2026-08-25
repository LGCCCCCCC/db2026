# common 模块 README（公共基础模块）—— 傻瓜式详解版

> 这个文件夹是**全系统的"地基"**：所有模块（record / index / storage / transaction / execution / optimizer / parser）
> 都依赖这里的 4 个文件。你比赛中 90% 的"改参数"动作都发生在这个文件夹里。
> **请务必先读本 README，再去看其它模块。**

---

## 一、本模块在系统中的位置

```
parser(语法树) → analyze(语义) → optimizer(计划) → execution(执行)
                                                      ↓ 都依赖
                                          ┌───────── common ─────────┐
                                          │ config.h  全局参数        │
                                          │ context.h 执行上下文      │
                                          │ common.h  公共数据结构    │
                                          │ exception.h 异常体系      │
                                          └──────────────────────────┘
```

---

## 二、文件清单

| 文件 | 作用（一句话） |
| --- | --- |
| `config.h` | **全局参数配置文件**：页面大小、缓冲池大小、日志开关、各种 ID 类型等。改参数先来这。 |
| `context.h` | 定义 `Context` 类：把锁管理器、日志管理器、事务、输出缓冲、隔离级别、MVCC/SSI 指针打包成一个"执行上下文"，SQL 执行全链路传递它。 |
| `common.h` | 定义通用数据结构：`Value`（SQL 值）、`TabCol`（列引用）、`Condition`（WHERE 条件）、`SetClause`（SET 子句）、`CompOp`（比较符）、`ArithOp`（算术符）。 |
| `exception.h` | 统一异常体系 `Exception` / `ExceptionType`，全系统抛错/接错都用它。 |
| `CMakeLists.txt` | 构建脚本（当前为空，common 是纯头文件模块，不需要编译成库）。 |

---

## 三、config.h —— 参数设置（最常改的文件，逐项讲透）

### 3.1 你一定会用到的常量（完整表格）

下面这些常量全部定义在 `config.h` 里，**改完保存重新编译即可生效**：

| 常量名 | 默认值 | 含义 | 比赛现场怎么调 |
| --- | --- | --- | --- |
| `BUFFER_LENGTH` | 8192 | 客户端通信缓冲区字节数（接收 SQL、发送结果） | 一般不动；如果一条 SQL 很长（比如 LOAD 路径或长字符串）被截断，可以调大 |
| `PAGE_SIZE` | 4096 | **每个数据页/索引页大小（字节），4KB** | 一般不动。改大（如 8192）会减少页数量、增加单页 I/O，需要重新跑全量测试 |
| `BUFFER_POOL_SIZE` | 65536 | **缓冲池帧数**，65536 × 4KB = **256MB** | **比赛最常调**。内存充足时改大到 `262144`（1GB，代码里已注释了示例）能显著提升大数据量装载/查询速度 |
| `LOG_BUFFER_SIZE` | 1024 × 4096 = 4MB | 日志缓冲区大小 | 日志写得多时适当调大，减少刷盘次数 |
| `BUCKET_SIZE` | 50 | 可扩展哈希桶大小（框架预留） | 一般不动 |
| `INVALID_FRAME_ID` | -1 | 无效帧号 | 不要改 |
| `INVALID_PAGE_ID` | -1 | 无效页号 | 不要改 |
| `INVALID_TXN_ID` | -1 | 无效事务 ID | 不要改 |
| `INVALID_TIMESTAMP` | -1 | 无效时间戳 | 不要改 |
| `INVALID_LSN` | -1 | 无效日志序列号 | 不要改 |
| `TXN_START_ID` | 1LL<<62 | 事务 ID 起始值 | 不要改 |
| `HEADER_PAGE_ID` | 0 | 文件头所在页号 | 不要改 |
| `LOG_FILE_NAME` | "db.log" | WAL 日志文件名 | 一般不动 |
| `DB_META_NAME` | "db.meta" | 数据库元数据文件名 | 一般不动 |
| `REPLACER_TYPE` | "LRU" | 缓冲池替换策略 | 当前只有 LRU 实现；若实现 CLOCK 等新策略，把这里改成对应名字并修改 `BufferPoolManager` 构造函数 |

### 3.2 类型别名（config.h 里的 using）

```cpp
using frame_id_t   = int32_t;   // 帧号：页在缓冲池中的位置（一帧 = 一页）
using page_id_t    = int32_t;   // 页号
using txn_id_t     = int64_t;   // 事务 ID
using lsn_t        = int32_t;   // 日志序列号
using slot_offset_t = size_t;   // 槽位偏移
using oid_t        = uint16_t;
using timestamp_t  = int64_t;   // 并发控制时间戳（MVCC 用）
```

### 3.3 三个"外部变量"（在 rmdb.cpp 里初始化）

`config.h` 只声明，真正的赋值在 `src/rmdb.cpp` 的 main 函数附近：

| 变量 | 作用 | 在哪改 |
| --- | --- | --- |
| `cycle_detection_interval` | 死锁检测周期（毫秒） | `rmdb.cpp` main 里 `cycle_detection_interval = std::chrono::milliseconds(...)` |
| `enable_logging` | 是否开启 WAL 日志（原子布尔） | `rmdb.cpp` 里 `enable_logging = true/false` |
| `log_timeout` | 日志定期刷盘周期 | `rmdb.cpp` 里初始化 |

> ⚠️ **比赛提速提示**：如果把 `enable_logging` 置为 `false`，装载/写入会快很多，但**崩溃后无法恢复**，按题目要求谨慎使用。

### 3.4 傻瓜式修改示例

**示例 1：把缓冲池从 256MB 扩到 1GB**

打开 `src/common/config.h`，找到这一行：

```cpp
static constexpr int BUFFER_POOL_SIZE = 65536;   // size of buffer pool 256MB
```

改成：

```cpp
static constexpr int BUFFER_POOL_SIZE = 262144;  // size of buffer pool 1GB
```

保存后重新编译即可。

**示例 2：把页大小改成 8KB**

```cpp
static constexpr int PAGE_SIZE = 8192;   // 8KB
```

⚠️ 注意：改完 `PAGE_SIZE` 后，`record/rm_defs.h` 里每页记录数公式、`index/ix_manager.h` 里 B+ 树阶数公式会自动跟着变，一般无需手动改，但要全量回归测试。

---

## 四、context.h —— 执行上下文 Context（逐字段讲）

### 4.1 什么是 Context？

每条 SQL 执行时，`rmdb.cpp` 会 `new` 一个 `Context`，把"这次请求需要的一切"都塞进去，
从 parser 一路传到执行器。**想在某条语句里拿到锁管理器/日志/事务/隔离级别，就通过 `context->xxx` 拿。**

### 4.2 Context 类的完整代码（带注释）

```cpp
class Context {
public:
    Context (LockManager *lock_mgr, LogManager *log_mgr,
             Transaction *txn, char *data_send = nullptr, int *offset = &const_offset)
        : lock_mgr_(lock_mgr), log_mgr_(log_mgr), txn_(txn),
          data_send_(data_send), offset_(offset), mvcc_mgr_(nullptr), ssi_mgr_(nullptr) {
            ellipsis_ = false;
            session_isolation_level_ = IsolationLevel::REPEATABLE_READ;  // 默认隔离级别
          }

    LockManager *lock_mgr_;                 // 锁管理器（2PL 加锁）
    LogManager  *log_mgr_;                  // 日志管理器（WAL）
    Transaction *txn_;                      // 当前事务
    char        *data_send_;                // 结果缓冲区（写给客户端的字节流）
    int         *offset_;                   // 结果缓冲区写入偏移
    bool         ellipsis_;                 // 结果是否被截断
    IsolationLevel session_isolation_level_; // 当前会话隔离级别（默认 REPEATABLE_READ）
    MvccManager *mvcc_mgr_;                 // MVCC 版本管理器（SI/SER 用）
    SsiManager  *ssi_mgr_;                  // SSI 依赖管理器（SERIALIZABLE 用）
    bool ssi_no_read_track_ = false;        // true = 扫描不记录 SSI 读集合（UPDATE/DELETE 收集 rid 用）
    bool output_file_on_   = true;          // 是否把结果写进 output.txt（set output_file off 控制）
};
```

### 4.3 关键字段逐个解释

| 字段 | 解释 | 谁在用它 |
| --- | --- | --- |
| `lock_mgr_` | 全局锁管理器指针 | Insert/Delete/Update 执行器加 2PL 锁 |
| `log_mgr_` | 全局日志管理器指针 | 执行器写 INSERT/DELETE/UPDATE 日志 |
| `txn_` | 当前事务对象（含写集合/锁集合/撤销日志） | 所有执行器 |
| `data_send_ / offset_` | 客户端结果缓冲区与写入位置 | `select_from`、`record_printer.h` 输出 |
| `session_isolation_level_` | 当前会话隔离级别，**默认 REPEATABLE_READ** | 执行器用 `is_mvcc_level(...)` / `is_ssi_level(...)` 判断走哪套并发控制 |
| `mvcc_mgr_` | MVCC 版本管理器（由 TransactionManager 持有） | 扫描/增删改执行器做快照读与写写冲突 |
| `ssi_mgr_` | SSI 依赖管理器 | SER 级别执行器做读写跟踪 |
| `ssi_no_read_track_` | 为 true 时扫描不记录读（Portal 在 UPDATE/DELETE 收集 rid 前会临时打开） | SeqScan / IndexScan |
| `output_file_on_` | 是否写 output.txt（`set output_file off` 会置 false） | `select_from`、`show_tables` 等 |

### 4.4 mvcc_mgr_ / ssi_mgr_ 在哪赋值？（很重要）

它们**不是**在构造函数里赋值的，而是在 `src/rmdb.cpp` 的 `client_handler` 中每来一条请求时赋值：

```cpp
// rmdb.cpp 第 179~187 行（每次处理一条 SQL 前）
Context *context = new Context(lock_manager.get(), log_manager.get(), nullptr, data_send, &offset);
context->mvcc_mgr_ = txn_manager->get_mvcc_manager();      // 挂上 MVCC 管理器
context->ssi_mgr_  = txn_manager->get_ssi_manager();       // 挂上 SSI 管理器
context->session_isolation_level_ = session_isolation_level;  // 会话隔离级别
context->output_file_on_ = session_output_file_on;
context->txn_->set_isolation_level(session_isolation_level);
```

> 想自己临时加一个"上下文开关"，就照这个模式：在 `context.h` 加字段 → 在 `rmdb.cpp` 这里初始化 → 在执行器里读取。

### 4.5 傻瓜式修改示例：把默认隔离级别改成 SNAPSHOT ISOLATION

改 `context.h` 构造函数里这一行：

```cpp
session_isolation_level_ = IsolationLevel::REPEATABLE_READ;  // 改这里
```

改成：

```cpp
session_isolation_level_ = IsolationLevel::SNAPSHOT_ISOLATION;
```

⚠️ 同时还要改 `rmdb.cpp` 第 104 行的 `session_isolation_level` 初始值，否则会被它覆盖：

```cpp
IsolationLevel session_isolation_level = IsolationLevel::SNAPSHOT_ISOLATION;  // rmdb.cpp
```

---

## 五、common.h —— 通用数据结构（逐类讲）

### 5.1 Value —— SQL 值的统一表示（最重要）

任何 SQL 里的**字面量、列的值、INSERT 的值、WHERE 比较的右值**，最终都变成 `Value`。
它用联合体存 int/float，用 `std::string` 存字符串，还带一个 `raw`（序列化后的定长字节缓冲）。

```cpp
struct Value {
    ColType type;            // TYPE_INT / TYPE_FLOAT / TYPE_STRING
    union {
        int   int_val;
        float float_val;
    };
    std::string str_val;     // 字符串值
    std::shared_ptr<RmRecord> raw;   // 定长字节缓冲（init_raw 后有效，比较/写盘用）

    void set_int(int v)   { type = TYPE_INT;   int_val = v; }
    void set_float(float v){ type = TYPE_FLOAT; float_val = v; }
    void set_str(std::string s){ type = TYPE_STRING; str_val = std::move(s); }

    // 把值按列长度序列化进 raw（INT 4 字节 / FLOAT 4 字节 / STRING len 字节，不足补 0）
    void init_raw(int len) {
        raw = std::make_shared<RmRecord>(len);
        if (type == TYPE_INT)     { *(int*)(raw->data)   = int_val; }
        else if (type == TYPE_FLOAT) { *(float*)(raw->data) = float_val; }
        else if (type == TYPE_STRING) {
            if (len < (int)str_val.size()) throw StringOverflowError();  // 字符串太长会抛错
            memset(raw->data, 0, len);
            memcpy(raw->data, str_val.c_str(), str_val.size());
        }
    }
};
```

**要点**：
- `init_raw(len)` 是**把 Value 变成磁盘上字节**的关键一步。INSERT / WHERE 比较 / 索引键提取之前，都必须先调它。
- 字符串超长会抛 `StringOverflowError`（定义在 `errors.h`）。
- 拷贝/移动构造、赋值都已重载，可以放心放进 vector / map。

### 5.2 TabCol —— 列引用

```cpp
struct TabCol {
    std::string tab_name;   // 表名（可为空，空 = 只在全表里按列名找）
    std::string col_name;   // 列名
    std::string alias;      // AS 别名
};
```
用于表示 `t1.a`、`a`（不带表名）、`a AS x`。

### 5.3 Condition —— 一条 WHERE 条件

```cpp
enum CompOp { OP_EQ, OP_NE, OP_LT, OP_GT, OP_LE, OP_GE };   // = <> < > <= >=

struct Condition {
    AggType  agg_type;   // 聚合类型（HAVING 用，普通 WHERE 是 AGG_COL）
    TabCol   lhs_col;    // 左操作数列
    CompOp   op;         // 比较符
    bool     is_rhs_val; // true = 右操作数是值；false = 右操作数是列
    TabCol   rhs_col;    // 右操作数列（is_rhs_val=false 时有效）
    Value    rhs_val;    // 右操作数值（is_rhs_val=true 时有效）
};
```

**解读**：`WHERE t1.a > 5` → `lhs_col={t1,a}, op=OP_GT, is_rhs_val=true, rhs_val=5`；
`WHERE t1.a = t2.b` → `is_rhs_val=false, rhs_col={t2,b}`。

### 5.4 SetClause —— UPDATE 的 SET 子句（含自引用算术）

```cpp
enum ArithOp { ARITH_NONE, ARITH_ADD, ARITH_SUB, ARITH_MUL };

struct SetClause {
    TabCol  lhs;                 // 被赋值的列
    Value   rhs;                 // 直接赋的值
    bool    is_self_ref = false; // 是否为自引用表达式（例如 score = score + 10）
    TabCol  ref_col;             // 自引用里被引用的列
    ArithOp arith_op = ARITH_NONE; // 算术操作符
};
```

### 5.5 傻瓜式修改示例：让字符串比较不区分大小写

字符串比较在很多地方走 `index/ix_index_handle.h` 的 `ix_compare`（INT/FLOAT/STRING 三种）。
要全局改成不区分大小写，改 `ix_compare` 的 `TYPE_STRING` 分支：

```cpp
case TYPE_STRING:
    return memcmp(a, b, col_len);   // 现在：逐字节比（区分大小写）
```

可改成逐字符 `tolower` 后比较（性能稍差但功能正确）：

```cpp
case TYPE_STRING: {
    for (int i = 0; i < col_len; i++) {
        char ca = tolower(static_cast<unsigned char>(a[i]));
        char cb = tolower(static_cast<unsigned char>(b[i]));
        if (ca != cb) return ca < cb ? -1 : 1;
    }
    return 0;
}
```

---

## 六、exception.h —— 异常体系（怎么抛、怎么接）

### 6.1 ExceptionType 枚举

```cpp
enum class ExceptionType {
  INVALID = 0, OUT_OF_RANGE = 1, CONVERSION = 2, UNKNOWN_TYPE = 3,
  DECIMAL = 4, MISMATCH_TYPE = 5, DIVIDE_BY_ZERO = 6, INCOMPATIBLE_TYPE = 8,
  OUT_OF_MEMORY = 9, NOT_IMPLEMENTED = 11, EXECUTION = 12,
};
```

### 6.2 Exception 类行为

```cpp
class Exception : public std::runtime_error {
  // 构造函数里：
  //   #ifndef NDEBUG   // 非 Release（Debug 编译）时
  //     把 "Message :: xxx" 或 "Exception Type :: xxx, Message :: xxx" 打印到 stderr
};
extern std::atomic<bool> global_disable_execution_exception_print;  // 全局开关
```

- **Debug 编译**下抛异常会打印到终端（方便定位）；**Release 编译**（定义了 NDEBUG）不打印。
- `global_disable_execution_exception_print = true` 可以单独关掉执行异常打印（比赛现场嫌刷屏可用）。

### 6.3 常用子类

| 子类 | 用途 |
| --- | --- |
| `NotImplementedException` | 功能未实现 |
| `ExecutionException` | 执行期异常 |

> 业务层的错误（表不存在、列不存在等）不在 exception.h，而在 `src/errors.h`（如 `TableNotFoundError`、`ColumnNotFoundError`），那是另一套 `RMDBError` 体系，`rmdb.cpp` 顶层统一捕获并输出错误信息。

---

## 七、常见问题排查（傻瓜式）

| 现象 | 原因 / 排查路径 |
| --- | --- |
| 编译报错 "cannot open source file common/config.h" | 说明头文件路径没包含进来；`src/CMakeLists.txt` 有 `include_directories(${CMAKE_CURRENT_SOURCE_DIR})`，一般不会出现，检查是否改了目录结构 |
| 内存占用高、装载慢 | 调大 `BUFFER_POOL_SIZE`（config.h） |
| 结果输出被截断 | `BUFFER_LENGTH`（config.h）或 `record_printer.h` 的 `COL_WIDTH` |
| 想临时关掉日志提速 | `rmdb.cpp` 里 `enable_logging = false` |
| 某个执行器想拿 MVCC/SSI 管理器拿不到（nullptr） | 检查 `rmdb.cpp` 是否在 new Context 后执行了 `context->mvcc_mgr_ = ...`；只有那两行赋值了才非空 |
