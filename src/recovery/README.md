# recovery 模块 README（WAL 日志与崩溃恢复）—— 傻瓜式详解版

> 本模块实现 **WAL（Write-Ahead Logging，先写日志再写数据）** 与 **ARIES 风格的崩溃恢复**。
> 流程：系统正常运行时，每条 INSERT/DELETE/UPDATE 都先写日志（`LogManager`）；
> 崩溃重启后，用 `RecoveryManager` 的 **analyze → redo → undo** 三阶段把数据库恢复到一致状态。
> 比赛如果测试"crash 后数据不丢"，就靠这个模块。

---

## 一、本模块在系统中的位置

```
执行器（Insert/Delete/Update）写数据前 → 调 LogManager::add_log_to_buffer 写日志
      ↓
recovery 模块
  ├── LogManager       —— 日志缓冲 + 刷盘（组提交）
  ├── LogRecord 系列    —— 各种日志记录类（BEGIN/INSERT/DELETE/UPDATE/COMMIT/ABORT/CHECKPOINT）
  └── RecoveryManager  —— 重启后 analyze/redo/undo
      ↓ 依赖
storage（DiskManager 读写字/日志）+ system（SmManager 访问表）+ record（RmFileHandle 恢复数据）
```

---

## 二、文件清单

| 文件 | 作用 |
| --- | --- |
| `log_defs.h` | 日志在磁盘上的**头部布局**常量（各字段偏移、`LOG_HEADER_SIZE`）。 |
| `log_manager.h` | `LogType` 枚举、`LogRecord` 基类与所有日志记录类、`LogBuffer`、`LogManager`。 |
| `log_manager.cpp` | `add_log_to_buffer`（分配 LSN、写缓冲、满则刷盘）与 `flush_log_to_disk`。 |
| `log_recovery.h` | `RecoveryManager` 声明：analyze / redo / undo 与恢复状态。 |
| `log_recovery.cpp` | 三阶段恢复实现 + 检查点文件 `checkpoint.meta` 读写。 |
| `CMakeLists.txt` | 编译成静态库 `recovery` 与动态库 `recoverys`。 |

---

## 三、日志记录格式（log_defs.h / log_manager.h）

### 3.1 头部布局

```
┌─────────┬─────────┬────────────┬─────────┬─────────┬──────────────┐
│ log_type│ lsn     │ log_tot_len│ log_tid │ prev_lsn│ data...      │
│  (4B)   │ (4B)    │   (4B)     │  (8B)   │  (4B)   │  (按类型)     │
└─────────┴─────────┴────────────┴─────────┴─────────┴──────────────┘
offset: 0    4         8           12       20        24 (=LOG_HEADER_SIZE)
```

### 3.2 LogType 枚举

```cpp
enum LogType: int { UPDATE=0, INSERT=1, DELETE=2, begin, commit, ABORT, CHECKPOINT };
```

### 3.3 日志记录类（log_manager.h）

| 类 | 额外数据（在 data 区） | 用途 |
| --- | --- | --- |
| `LogRecord`（基类） | 无 | 头部字段：`log_type_ / lsn_ / log_tot_len_ / log_tid_ / prev_lsn_` |
| `BeginLogRecord` | 无 | 事务开始 |
| `CommitLogRecord` | 无 | 事务提交 |
| `AbortLogRecord` | 无 | 事务中止 |
| `CheckpointLogRecord` | 无 | 静态检查点标记 |
| `InsertLogRecord` | `insert_value_`(记录数据) + `rid_` + `table_name_` | 插入 |
| `DeleteLogRecord` | `delete_value_` + `rid_` + `table_name_` | 删除 |
| `UpdateLogRecord` | `old_value_` + `new_value_` + `rid_` + `table_name_` | 更新 |

每个类实现 `serialize / deserialize / format_print`。
> ⚠️ `InsertLogRecord` 析构会 `delete[] table_name_`（修过大数据装载的 MB 级内存泄漏），别改回泄漏版本。

### 3.4 LogBuffer / LogManager

```cpp
class LogBuffer {
    char buffer_[LOG_BUFFER_SIZE+1];   // 4MB 日志缓冲
    int  offset_;                      // 已写字节数
    bool is_full(int append_size);     // 装不装得下
};

class LogManager {
    std::atomic<lsn_t> global_lsn_{0};   // 全局日志号，递增分配
    std::mutex latch_;                   // 缓冲互斥锁
    LogBuffer log_buffer_;               // 日志缓冲
    lsn_t persist_lsn_;                  // 已刷盘的最后 LSN
    DiskManager* disk_manager_;
};
```

---

## 四、LogManager 实现（log_manager.cpp）

```cpp
// 分配 LSN 并把日志写进缓冲（满了先刷盘）
lsn_t LogManager::add_log_to_buffer(LogRecord* log_record) {
    std::unique_lock<std::mutex> lock(latch_);
    lsn_t lsn = global_lsn_++;              // 分配 LSN
    log_record->lsn_ = lsn;
    if (log_buffer_.is_full(log_record->log_tot_len_)) {   // 缓冲满 → 先整块刷盘
        disk_manager_->write_log(log_buffer_.buffer_, log_buffer_.offset_);
        persist_lsn_ = global_lsn_ - 1;
        log_buffer_.offset_ = 0;
    }
    log_record->serialize(log_buffer_.buffer_ + log_buffer_.offset_);  // 序列化进缓冲
    log_buffer_.offset_ += log_record->log_tot_len_;
    return lsn;
}

// 把缓冲内容刷到磁盘
void LogManager::flush_log_to_disk() {
    std::unique_lock<std::mutex> lock(latch_);
    if (log_buffer_.offset_ > 0) {
        disk_manager_->write_log(log_buffer_.buffer_, log_buffer_.offset_);
        persist_lsn_ = global_lsn_ - 1;
        log_buffer_.offset_ = 0;
    }
}
```

> 📌 **组提交优化**：commit 时只 `add_log_to_buffer`（不立刻刷盘），日志在**缓冲写满**、**crash/关机路径**、**静态检查点**时统一刷盘。这样百万级单条 INSERT 自动提交不会产生百万次 write() 系统调用（装载提速的关键）。

---

## 五、RecoveryManager（log_recovery.cpp）—— 崩溃恢复三阶段

启动时调用顺序：`analyze() → redo() → undo()`（在 `rmdb.cpp` 打开数据库后调用）。

### 5.1 analyze —— 分析日志，划分 redo/undo 事务

```cpp
void RecoveryManager::analyze() {
    redo_list_.clear(); undo_list_.clear(); log_entries_.clear();
    if (disk_manager_->GetLogFd() == -1) return;

    // 从 checkpoint.meta 读取检查点偏移（没有则从 0 开始）
    int start_offset = 0;
    std::ifstream ckpt_in(CHECKPOINT_FILE);
    if (ckpt_in.is_open()) { ckpt_in >> start_offset; ckpt_in.close(); }

    int offset = start_offset;
    char header_buf[LOG_HEADER_SIZE];
    while (true) {
        int bytes_read = disk_manager_->read_log(header_buf, LOG_HEADER_SIZE, offset);
        if (bytes_read < LOG_HEADER_SIZE) break;         // 日志读完了
        LogRecord header; header.deserialize(header_buf);
        if (header.log_tot_len_ < LOG_HEADER_SIZE || header.log_tot_len_ > LOG_BUFFER_SIZE)
            break;                                       // 坏日志，停止

        switch (header.log_type_) {
            case LogType::begin:  undo_list_.insert(header.log_tid_); break;   // 未提交候选
            case LogType::commit:
                undo_list_.erase(header.log_tid_);
                redo_list_.insert(header.log_tid_);      // 已提交候选
                break;
            default:
                // 操作日志：记录 (offset, type, txn_id, tot_len)，供 redo/undo 读取
                log_entries_.push_back({offset, header.log_type_, header.log_tid_, header.log_tot_len_});
                break;
        }
        offset += header.log_tot_len_;
    }
}
```

### 5.2 redo —— 重放已提交事务的操作

```cpp
void RecoveryManager::redo() {
    // 只处理 redo_list_ 中的事务，正向遍历 log_entries_
    for (auto& entry : log_entries_) {
        if (redo_list_.find(entry.txn_id) == redo_list_.end()) continue;
        // 读整条日志 → 按类型执行：
        //   INSERT ：若记录不存在 → 重新插入
        //   DELETE ：若记录仍存在 → 删除
        //   UPDATE ：把记录更新为 new_value_
    }
    // 恢复完成后重建所有索引（insert_into_indexes 保留但不再调用）
}
```

### 5.3 undo —— 撤销未提交事务的操作

```cpp
void RecoveryManager::undo() {
    // 从 log_entries_ 【倒序】处理 undo_list_ 中的事务
    for (int i = (int)log_entries_.size() - 1; i >= 0; --i) {
        if (undo_list_.find(entry.txn_id) == undo_list_.end()) continue;
        //   INSERT → 删除该记录
        //   DELETE → 重新插入原记录（ensure_page_exists 保证页面存在）
        //   UPDATE → 恢复 old_value_
    }
}
```

### 5.4 辅助函数

| 函数 | 作用 |
| --- | --- |
| `is_record_safe(bpm, fh, rid)` | 安全判断槽位是否有记录（正确 unpin，避免批量调用耗尽缓冲池） |
| `ensure_page_exists(fh, page_no)` | 目标页不存在时用 `create_new_page_handle` 补页并正确 unpin |
| `insert_into_indexes / delete_from_indexes` | 框架保留（恢复后重建索引，已不再调用） |

---

## 六、参数设置

| 参数 | 位置 | 说明 |
| --- | --- | --- |
| `FLUSH_TIMEOUT = 3s` | `log_defs.h` | 定期刷盘超时（当前未主动启用定时刷盘） |
| `LOG_BUFFER_SIZE = 4MB` | `common/config.h` | 日志缓冲大小，影响刷盘频率 |
| `CHECKPOINT_FILE = "checkpoint.meta"` | `log_recovery.cpp` | 检查点偏移文件 |
| `enable_logging` | `rmdb.cpp` / `common/config.h` | 关闭可提速但失去恢复能力 |

---

## 七、傻瓜式修改指南

### 7.1 静态检查点在哪触发？

`execution_manager.cpp` 的 `run_cmd_utility` 里 `T_StaticCheckpoint`：
①刷日志缓冲 → ②记当前日志偏移 → ③写 CHECKPOINT 日志并刷盘 → ④`sm_manager_->flush_all_pages()`（只刷脏页）→ ⑤把偏移写进 `checkpoint.meta`。
SQL：`create static_checkpoint;`

### 7.2 恢复太慢？

- 检查点做得越频繁，`analyze` 从越靠后的偏移开始扫描，恢复越快（代价是检查点本身耗时）；
- 日志缓冲区调大（`LOG_BUFFER_SIZE`）减少刷盘次数。

### 7.3 想关闭日志（比赛提速，牺牲恢复）

`rmdb.cpp` 里把 `enable_logging = false`；同时 `RecoveryManager::analyze` 会因 `GetLogFd()==-1` 直接返回。
⚠️ crash 恢复测试会失败，仅在题目允许时使用。

---

## 八、常见问题排查

| 现象 | 排查路径 |
| --- | --- |
| 恢复后数据缺失/多余 | 检查 `checkpoint.meta` 偏移是否被污染；检查 analyze 的 begin/commit 分类 |
| 恢复报 `bad log at offset` | 日志文件损坏或 `checkpoint.meta` 偏移错；删掉 `db.log` + `checkpoint.meta` 重建数据库（测试环境） |
| 恢复后索引与数据不一致 | 本框架恢复后重建索引；若手动改了 redo/undo 的索引维护要小心 |
| 装载慢 | 保持组提交（commit 不刷盘）+ 只刷脏页检查点，别改回每条 commit 刷盘 |
