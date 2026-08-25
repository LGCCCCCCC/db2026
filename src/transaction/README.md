# transaction 模块 README（事务与并发控制）—— 傻瓜式详解版

> 本模块是 RMDB 的**事务与并发控制核心**，也是比赛"并发/隔离级别测试"的主战场：
> - 事务对象与事务管理器（begin / commit / abort）
> - 2PL 锁管理器（行锁 + 表锁 + 意向锁，wait-die 死锁预防）
> - **MVCC 快照隔离（SI）**：版本链、可见性、写写冲突检测、垃圾回收
> - **SSI 可串行化（SERIALIZABLE）**：读/写集合、rw 反依赖、危险结构检测
> - Watermark（水位，MVCC GC 用，当前为预留实现）

---

## 一、本模块在系统中的位置

```
执行器（SeqScan/Insert/Delete/Update/INLJ…）在读写时通过 Context 调用：
  context->txn_           —— 事务对象
  context->lock_mgr_      —— 2PL 锁
  context->mvcc_mgr_      —— MVCC 版本/可见性/冲突
  context->ssi_mgr_       —— SSI 依赖检测
      ↓
transaction 模块
  ├── transaction.h / transaction_manager.* —— 事务生命周期
  ├── concurrency/lock_manager.*            —— 2PL 锁
  ├── mvcc_manager.h                        —— 快照隔离
  ├── ssi_manager.h                         —— 可串行化
  └── watermark.*                           —— 水位（预留）
```

---

## 二、文件清单

| 文件 | 作用 |
| --- | --- |
| `txn_defs.h` | 基础类型：`TransactionState / IsolationLevel / WType / WriteRecord / LockDataId / AbortReason / TransactionAbortException`。 |
| `transaction.h` | `Transaction` 事务对象：状态、时间戳、写集合、锁集合、撤销日志。 |
| `transaction_manager.h` | `TransactionManager` 声明：begin/commit/abort + MVCC/SSI 管理器 + 版本链接口。 |
| `transaction_manager.cpp` | begin / commit / abort 实现。 |
| `mvcc_manager.h` | `MvccManager`：版本链、可见性、写写冲突、GC（37KB，头文件实现）。 |
| `ssi_manager.h` | `SsiManager`：读写集、rw 依赖、危险结构检测（18KB，头文件实现）。 |
| `watermark.h` / `watermark.cpp` | `Watermark` 水位类（AddTxn/RemoveTxn 当前为空实现，框架预留）。 |
| `concurrency/lock_manager.h` | `LockManager` 声明：锁模式、锁请求、锁队列。 |
| `concurrency/lock_manager.cpp` | 2PL 锁实现（wait-die）。 |
| `CMakeLists.txt` | 编译成静态库 `transaction`（链接 system、recovery、pthread）。 |

---

## 三、基础类型（txn_defs.h）

```cpp
enum class TransactionState { DEFAULT, GROWING, SHRINKING, COMMITTED, ABORTED };  // 2PL 两阶段状态

enum class IsolationLevel { READ_UNCOMMITTED, REPEATABLE_READ, READ_COMMITTED,
                            SNAPSHOT_ISOLATION, SERIALIZABLE };

inline bool is_mvcc_level(IsolationLevel level) {   // 是否走 MVCC 快照（SI 或 SER）
    return level == IsolationLevel::SNAPSHOT_ISOLATION || level == IsolationLevel::SERIALIZABLE;
}
inline bool is_ssi_level(IsolationLevel level) {    // 是否走 SSI（仅 SER）
    return level == IsolationLevel::SERIALIZABLE;
}

enum class WType { INSERT_TUPLE = 0, DELETE_TUPLE, UPDATE_TUPLE };   // 写操作类型

// 写记录（abort 回滚用）：INSERT 只存 rid；DELETE/UPDATE 还存旧记录值
class WriteRecord {
    WType wtype_; std::string tab_name_; Rid rid_; RmRecord record_;
};

enum class LockDataType { TABLE = 0, RECORD = 1 };   // 锁粒度

// 加锁对象 ID：表锁 = fd；记录锁 = fd + rid；Get() 生成 64 位哈希
class LockDataId { int fd_; Rid rid_; LockDataType type_; int64_t Get() const; };

enum class AbortReason { LOCK_ON_SHIRINKING, UPGRADE_CONFLICT, DEADLOCK_PREVENTION,
                         WRITE_WRITE_CONFLICT, SSI_DANGEROUS_STRUCTURE };

// 事务中止异常：携带 txn_id 与原因，rmdb.cpp 顶层捕获后输出 "abort"
class TransactionAbortException : public std::exception { ... };
```

---

## 四、Transaction 对象（transaction.h）

```cpp
class Transaction {
    bool txn_mode_;                    // true=显式事务(begin)；false=单条语句隐式事务
    TransactionState state_;           // 状态
    IsolationLevel isolation_level_;   // 隔离级别
    std::thread::id thread_id_;        // 所属线程
    lsn_t prev_lsn_;                   // 事务最后一条日志的 LSN（WAL 链）
    txn_id_t txn_id_;                  // 事务 ID
    timestamp_t start_ts_;             // 开始时间戳（MVCC 快照）
    std::set<txn_id_t> active_at_begin_;  // ⭐ 开始时活跃事务快照（MVCC 可见性用）
    std::shared_ptr<std::deque<WriteRecord*>> write_set_;            // 写集合（回滚用）
    std::shared_ptr<std::unordered_set<LockDataId>> lock_set_;       // 锁集合
    std::shared_ptr<std::deque<Page*>> index_latch_page_set_;        // 索引页维护（预留）
    std::shared_ptr<std::deque<Page*>> index_deleted_page_set_;      // 索引删除页（预留）
    std::atomic<timestamp_t> read_ts_{0};    // 读时间戳
    std::atomic<timestamp_t> commit_ts_{INVALID_TS};  // 提交时间戳
    std::vector<UndoLog> undo_logs_;     // 撤销日志（MVCC 版本链用）
    std::mutex latch_;                   // 访问 undo_logs_ 的锁
};
```

**UndoLink / UndoLog**（transaction.h，MVCC 版本链的链接）：
```cpp
struct UndoLink { txn_id_t prev_txn_; int prev_log_idx_; bool IsValid(); };  // 指向前一个版本
struct UndoLog {
    bool is_deleted_;                 // 删除标记
    std::vector<bool> modified_fields_;  // 被修改的字段
    std::vector<Value> tuple_;        // 修改后的字段值
    timestamp_t ts_;                  // 时间戳
    UndoLink prev_version_;           // 前一个版本
};
```

---

## 五、TransactionManager（transaction_manager.cpp）—— 事务生命周期

### 5.1 begin

```cpp
Transaction *TransactionManager::begin(Transaction* txn, LogManager* log_manager) {
    if (txn == nullptr) {
        txn_id_t txn_id = next_txn_id_++;
        txn = new Transaction(txn_id);
        txn->set_state(TransactionState::DEFAULT);
        { std::unique_lock<std::mutex> lock(latch_); txn_map[txn_id] = txn; }   // 注册到全局表
    } else { ... }

    // MVCC：设置开始时间戳 + 活跃事务快照，并登记为活跃
    txn->set_start_ts(mvcc_manager_.get_current_ts());            // 取当前时间戳（不递增）
    txn->set_active_at_begin(mvcc_manager_.get_active_txns_snapshot());
    mvcc_manager_.add_active_txn_with_ts(txn->get_transaction_id(), txn->get_start_ts());

    // SSI：注册开始时间戳（供 rw 依赖的区间重叠判断）
    ssi_manager_.register_txn_start(txn->get_transaction_id(), txn->get_start_ts());

    // WAL：写 BEGIN 日志
    if (log_manager != nullptr) {
        BeginLogRecord log_rec(txn->get_transaction_id());
        log_rec.prev_lsn_ = txn->get_prev_lsn();
        lsn_t lsn = log_manager->add_log_to_buffer(&log_rec);
        txn->set_prev_lsn(lsn);
    }
    return txn;
}
```

> 📌 begin 之后隔离级别才由调用方设置（`rmdb.cpp` 里 `context->txn_->set_isolation_level(...)`），所以 begin 里 MVCC 初始化是**无条件**做的。

### 5.2 commit

```cpp
void TransactionManager::commit(Transaction* txn, LogManager* log_manager) {
    // (1) WAL：写 COMMIT 日志（组提交，不立即刷盘！）
    if (log_manager != nullptr) { CommitLogRecord log_rec(txn->get_transaction_id()); ... }

    // (2) MVCC：分配提交时间戳 → 给本事务所有版本打上 create_ts/delete_ts
    timestamp_t commit_ts = mvcc_manager_.alloc_commit_ts();      // 递增分配
    mvcc_manager_.commit_versions(txn->get_transaction_id(), commit_ts);
    mvcc_manager_.remove_active_txn(txn->get_transaction_id());    // 移出活跃表
    // ⭐ 顺序不能反：先 commit_versions 再 remove_active_txn，
    //    否则并发事务的 mark_delete 会把"正在提交的版本"误判为 abort 版本，漏检写写冲突

    // (3) MVCC GC：每 5000 次提交触发一次版本清理
    static std::atomic<int> gc_commit_counter{0};
    if (++gc_commit_counter % 5000 == 0) {
        timestamp_t min_ts = mvcc_manager_.get_min_active_start_ts();
        mvcc_manager_.gc_versions(min_ts == INVALID_TS ? commit_ts + 1 : min_ts);
    }

    // (4) SSI：记录提交时间戳（供危险结构检测）
    ssi_manager_.commit_txn(txn->get_transaction_id(), commit_ts);

    // (5) 释放所有锁
    for (auto &lock_id : *txn->get_lock_set()) lock_manager_->unlock(txn, lock_id);

    // (6) 清空锁集、删除写集合里的 WriteRecord（防内存泄漏）
    txn->set_state(TransactionState::COMMITTED);
}
```

### 5.3 abort（回滚）

```cpp
void TransactionManager::abort(Transaction* txn, LogManager* log_manager) {
    // (0) MVCC：标记 aborting（让并发事务不再视其为活跃冲突方，避免"双回滚死锁"）
    mvcc_manager_.mark_aborting(txn->get_transaction_id());

    // (1) WAL：写 ABORT 日志
    // (2) 从后往前回滚写集合：
    //     while (!write_set->empty()) {
    //        WriteRecord *wr = write_set->back(); write_set->pop_back();
    //        switch (wr->GetWriteType()) {
    //          INSERT:  从索引删 key → fh->delete_record(rid)          // 撤销插入
    //          DELETE:  fh->insert_record(rid, 旧记录) → 重插索引 key   // 撤销删除
    //          UPDATE:  删新 key → update_record(旧值) → 重插旧 key     // 撤销更新
    //        }
    //        delete wr;
    //     }
    // (3) 释放所有锁、清空锁集/写集
    // (4) 刷日志
    // (5) MVCC：abort_versions（移除本事务创建的版本、清除删除标记）+ remove_active_txn
    // (6) SSI：cleanup_txn
    // (7) txn->set_state(ABORTED)
}
```

---

## 六、全局状态（transaction_manager.h）

```cpp
static std::unordered_map<txn_id_t, Transaction *> txn_map;   // 全局事务表
std::shared_mutex txn_map_mutex_;
std::mutex stmt_cc_latch_;   // 语句级并发控制串行锁（SI/SER 用）：把"写写冲突检测+版本创建+SSI检测+提交/回滚"原子化

// MVCC 版本信息：页 → 槽位 → VersionUndoLink
struct PageVersionInfo { std::shared_mutex mutex_; std::unordered_map<slot_offset_t, VersionUndoLink> prev_version_; };
std::unordered_map<page_id_t, std::shared_ptr<PageVersionInfo>> version_info_;
```

**版本链接口**（UpdateUndoLink / UpdateVersionLink / GetUndoLink / GetVersionLink / GetUndoLog / GetWatermark / GarbageCollection）——框架为完整 MVCC 预留，当前主要逻辑在 `MvccManager` 里。

---

## 七、LockManager（concurrency/lock_manager.cpp）—— 2PL 锁

### 7.1 锁模式与数据结构

```cpp
class LockManager {
    enum class LockMode { SHARED, EXLUCSIVE, INTENTION_SHARED, INTENTION_EXCLUSIVE, S_IX };
    enum class GroupLockMode { NON_LOCK, IS, IX, S, X, SIX };

    class LockRequest {   // 一个加锁申请
        txn_id_t txn_id_; LockMode lock_mode_; bool granted_;
    };
    class LockRequestQueue {   // 一个数据项上的锁队列
        std::list<LockRequest> request_queue_;
        std::condition_variable cv_;          // 等待唤醒（wait-die 的 Wait 用）
        GroupLockMode group_lock_mode_ = NON_LOCK;
    };

    std::mutex latch_;                                        // 全局锁表互斥
    std::unordered_map<LockDataId, LockRequestQueue> lock_table_;  // 全局锁表
};
```

### 7.2 六种加锁接口

| 接口 | 锁模式 | 冲突规则（与其他事务已持有锁） |
| --- | --- | --- |
| `lock_shared_on_record` | S（记录） | 与 X 冲突 |
| `lock_exclusive_on_record` | X（记录） | 与任何锁冲突 |
| `lock_shared_on_table` | S（表） | 与 X / IX / SIX 冲突 |
| `lock_exclusive_on_table` | X（表） | 与任何锁冲突 |
| `lock_IS_on_table` | IS（表） | 与 X / SIX 冲突 |
| `lock_IX_on_table` | IX（表） | 与 S / X / SIX 冲突 |

### 7.3 统一加锁模板（以 lock_shared_on_record 为例）

```cpp
bool LockManager::lock_shared_on_record(Transaction* txn, const Rid& rid, int tab_fd) {
    LockDataId lock_data_id(tab_fd, rid, LockDataType::RECORD);
    std::unique_lock<std::mutex> lock(latch_);

    // 1. SHRINKING 阶段不能再加锁（2PL 收缩期）
    if (txn->get_state() == TransactionState::SHRINKING) {
        txn->set_state(TransactionState::ABORTED);
        throw TransactionAbortException(txn->get_transaction_id(), AbortReason::LOCK_ON_SHIRINKING);
    }
    auto& request_queue = lock_table_[lock_data_id];

    // 2. 已持有 → 直接返回（可重入）
    for (auto& r : request_queue.request_queue_)
        if (r.txn_id_ == txn->get_transaction_id() && r.granted_) return true;

    // 3. 检查冲突
    bool has_conflict = false;
    for (auto& r : request_queue.request_queue_)
        if (r.txn_id_ != txn->get_transaction_id() && r.granted_ && r.lock_mode_ == LockMode::EXLUCSIVE)
            { has_conflict = true; break; }

    if (!has_conflict) {                 // 4a. 无冲突 → 直接授予
        request_queue.request_queue_.emplace_back(txn->get_transaction_id(), LockMode::SHARED);
        request_queue.request_queue_.back().granted_ = true;
        request_queue.group_lock_mode_ = GroupLockMode::S;
        txn->get_lock_set()->insert(lock_data_id);
        return true;
    }

    // 4b. 有冲突 → wait-die 死锁预防：
    //     当前事务 ID 更大（更年轻）→ Die（自杀）；更小（更老）→ Wait（等条件变量）
    for (auto& r : request_queue.request_queue_)
        if (r.txn_id_ != txn->get_transaction_id() && r.granted_ &&
            txn->get_transaction_id() > r.txn_id_) {
            txn->set_state(TransactionState::ABORTED);
            throw TransactionAbortException(txn->get_transaction_id(), AbortReason::DEADLOCK_PREVENTION);
        }

    request_queue.request_queue_.emplace_back(txn->get_transaction_id(), LockMode::SHARED);
    request_queue.cv_.wait(lock, [&]() {   // Wait：阻塞等待被授予或被 abort
        if (txn->get_state() == TransactionState::ABORTED) return true;
        for (auto& req : request_queue.request_queue_)
            if (req.txn_id_ == txn->get_transaction_id() && req.granted_) return true;
        return false;
    });
    if (txn->get_state() == TransactionState::ABORTED) {   // 等待中被 abort → 清理并抛
        request_queue.request_queue_.remove_if(
            [txn](const LockRequest& req) { return req.txn_id_ == txn->get_transaction_id(); });
        throw TransactionAbortException(txn->get_transaction_id(), AbortReason::DEADLOCK_PREVENTION);
    }
    txn->get_lock_set()->insert(lock_data_id);
    return true;
}
```

> 📌 其它 5 个接口套路完全一致，只改 LockMode 与冲突判断。**想改 wait-die 为 wait-wound / no-wait** 就改这段。

### 7.4 unlock

```cpp
bool LockManager::unlock(Transaction* txn, LockDataId lock_data_id) {
    // 找到该数据项的队列 → 移除本事务的请求 → 重算组锁模式（取最强者）
    // → cv_.notify_all() 唤醒等待者 → 队列空则删除锁表项
}
```

---

## 八、MvccManager（mvcc_manager.h）—— 快照隔离

### 8.1 版本结构

```cpp
struct RecordVersion {
    RmRecord data;              // 版本数据
    timestamp_t create_ts;      // 创建时间戳（提交后才设置，未提交 = INVALID_TS）
    timestamp_t delete_ts;      // 删除时间戳（INVALID_TS = 未删除）
    txn_id_t created_by;        // 创建者事务
    txn_id_t deleted_by;        // 删除者事务（INVALID_TXN_ID = 未删除）
};
// 存储：version_store_[表名][Rid] = vector<RecordVersion>（版本链，新版本追加在尾部）
// 反向索引：txn_versions_[txn_id] = [(表名, Rid)]（提交/回滚快速定位）
// 删除记录集合：deleted_rids_[表名] = set<Rid>（补充扫描用）
```

### 8.2 时间戳管理

```cpp
timestamp_t get_current_ts() { return next_ts_.load(); }        // begin 时用，不递增
timestamp_t alloc_commit_ts() { return next_ts_.fetch_add(1); } // commit 时用，递增
```

### 8.3 可见性规则（compute_visible_nolock，核心）

```cpp
int compute_visible_nolock(versions, txn_id, start_ts, active_at_begin, out_record) {
    for (int i = versions.size()-1; i >= 0; i--) {   // 从最新向旧遍历
        const auto& ver = versions[i];
        // 规则A：自己创建的版本
        if (ver.created_by == txn_id) {
            if (ver.deleted_by == txn_id) continue;             // 自己删了自己的中间版本 → 继续看旧的
            if (ver.deleted_by == INVALID_TXN_ID) return 1;     // 可见
            return 1;                                            // 保守可见
        }
        // 规则B：其他事务创建的版本 → 判断"创建"是否在快照内
        bool create_visible = false;
        if (ver.created_by == INVALID_TXN_ID)      create_visible = (ver.create_ts == 0);
        else if (ver.create_ts == INVALID_TS)      create_visible = false;              // 未提交
        else if (ver.create_ts >= start_ts)        create_visible = false;              // 开始后才提交
        else if (active_at_begin.count(ver.created_by)) create_visible = false;         // 开始时还活跃
        else create_visible = true;
        if (!create_visible) continue;

        // 创建可见后，再判断"删除"是否可见
        if (ver.deleted_by == INVALID_TXN_ID) return 1;          // 没被删 → 可见
        if (ver.deleted_by == txn_id) return -1;                 // 被自己删了 → 不可见
        bool delete_visible = ...;                               // 删除是否在快照内（规则同创建）
        if (!delete_visible) return 1;                           // 删除不可见 → 记录仍可见
        return -1;                                               // 删除可见 → 不可见
    }
    return -1;
}
```

> 📌 这就是"快照隔离"的精髓：**每个事务看到的是它开始时那一刻的数据快照**。

### 8.4 写写冲突检测（mark_delete，核心）

```cpp
bool mark_delete(tab_name, rid, txn_id, start_ts, active_at_begin, old_data) {
    lock(version_latch_);
    auto& versions = version_store_[tab_name][rid];

    if (versions.empty()) {          // 版本链为空（纯物理数据）→ 创建占位版本
        if (old_data) { RecordVersion placeholder(*old_data, INVALID_TXN_ID);
                        placeholder.create_ts = 0; placeholder.deleted_by = txn_id;
                        versions.push_back(placeholder); ... }
        return true;
    }

    for (int i = versions.size()-1; i >= 0; i--) {
        auto& ver = versions[i];
        // 跳过"自己创建又自己删除"的中间版本
        // 自己创建且未删除 → 标记删除（同事务内多次 UPDATE）
        // 其他事务已删除：
        //    删除者仍活跃 → 写写冲突 → ww_conflict_abort
        //    删除提交且在本事务开始之后 → 冲突
        //    已提交且在本事务快照之前 → 跳过
        // 其他事务创建的版本：
        //    创建者仍活跃（未提交）→ 写写冲突
        //    创建者已不活跃且未提交（abort 了）→ 跳过
        //    已提交且在本事务开始之后 → 冲突
        //    无冲突 → 标记删除
    }
    return true;
}
```

> 📌 **比赛高频报错 `WRITE_WRITE_CONFLICT` 就来自这里**：两个并发事务同时改同一条记录。
> 想调整冲突判定（比如放宽），改 `mark_delete` 与 `check_insert_conflict`。

### 8.5 其它关键接口

| 接口 | 作用 |
| --- | --- |
| `create_version(tab, rid, data, txn)` | INSERT/UPDATE 创建新版本 |
| `check_insert_conflict(tab, rid, txn, ...)` | INSERT 前检查该 rid 是否有活跃事务的删除标记 |
| `commit_versions(txn, commit_ts)` | 给本事务所有版本打时间戳（用反向索引快速定位） |
| `abort_versions(txn)` | 回滚时移除本事务版本、清除删除标记 |
| `gc_versions(min_ts)` | GC：清理对所有活跃事务都不可见的旧版本 |
| `get_visible_version(...)` | 返回 0=无版本链 / 1=可见版本 / -1=不可见（执行器快照读入口） |
| `get_visible_absent_records(...)` | 物理缺失但快照可见的记录（SeqScan 补充） |
| `get_visible_updated_records(...)` | 物理存在但 MVCC 版本与物理不同的记录（IndexScan 补充） |
| `get_invisible_writers / get_invisible_writers_for_table` | 对本快照不可见的写入者（SSI on_read 用） |
| `clear_table_versions(tab)` | DROP TABLE 清理 |
| `mark_aborting / is_txn_active / get_active_txns_snapshot / get_min_active_start_ts` | 活跃事务管理（GC 与冲突判定用） |

---

## 九、SsiManager（ssi_manager.h）—— 可串行化快照隔离

### 9.1 数据结构

```cpp
class SsiManager {
    std::map<txn_id_t, std::set<std::pair<std::string, Rid>>> read_sets_;      // 事务 → 点读集合
    std::map<std::pair<std::string, Rid>, std::set<txn_id_t>> record_readers_; // 记录 → 读者集合
    std::map<txn_id_t, std::set<std::pair<std::string, Rid>>> write_sets_;     // 事务 → 写集合
    std::map<txn_id_t, std::vector<PredicateRead>> predicate_reads_;           // 事务 → 谓词读
    std::map<txn_id_t, std::set<txn_id_t>> rw_out_edges_;   // rw 依赖图：出边
    std::map<txn_id_t, std::set<txn_id_t>> rw_in_edges_;    // rw 依赖图：入边
    std::map<txn_id_t, timestamp_t> committed_txns_;        // 已提交事务及提交时间戳
    std::set<txn_id_t> aborted_txns_;                       // 已中止事务
    std::map<txn_id_t, timestamp_t> txn_start_ts_;          // 事务开始时间戳
    int gc_counter_ = 0;
    mutable std::mutex latch_;
};
struct PredicateRead { std::string tab_name; std::vector<Condition> conditions; };  // 谓词读（空条件=全表）
```

### 9.2 核心：on_write —— 写操作时建立 rw 反依赖

```cpp
bool on_write(txn_id_t writer, const std::string& tab_name, const Rid& rid,
              const std::function<bool(const std::vector<Condition>&)>& pred_matcher) {
    lock(latch_);
    if (aborted_txns_.count(writer)) return false;

    // 检查1：其他事务【点读】过这条记录 → 建立 reader →rw writer 依赖
    auto readers_it = record_readers_.find({tab_name, rid});
    if (readers_it != record_readers_.end())
        for (txn_id_t reader_id : readers_it->second) {
            if (reader_id == writer || aborted_txns_.count(reader_id)) continue;
            add_rw_dep_nolock(reader_id, writer);
            if (check_dangerous_structure_nolock(writer)) return true;   // 危险结构 → abort 当前事务
        }

    // 检查2：其他事务【谓词读】覆盖这条记录（用 pred_matcher 精确判断是否落在谓词内）
    for (auto& [reader_id, preds] : predicate_reads_) {
        if (reader_id == writer || aborted_txns_.count(reader_id)) continue;
        bool matched = false;
        for (auto& pr : preds) {
            if (pr.tab_name != tab_name) continue;
            if (pr.conditions.empty()) { matched = true; break; }       // 全表扫描谓词恒匹配
            if (pred_matcher && !pred_matcher(pr.conditions)) continue;  // 记录不满足谓词 → 跳过
            matched = true; break;
        }
        if (matched) {
            add_rw_dep_nolock(reader_id, writer);
            if (check_dangerous_structure_nolock(writer)) return true;
        }
    }
    return false;
}
```

### 9.3 核心：check_dangerous_structure_nolock —— SSI 危险结构检测

```cpp
// 检测三种模式（current_txn 是触发新依赖的事务，也是回滚对象）：
// 模式1：current 是 Tpivot → Tin ->rw current ->rw Tout，且 Tin==Tout 或 Tout 先于 Tin 提交
// 模式2：current 是 Tout → Tin ->rw Tpivot ->rw current
// 模式3：current 是 Tin  → current ->rw Tpivot ->rw Tout
// 每个模式都要求执行区间重叠（are_concurrent）且满足提交顺序条件（is_tout_before_tin）
bool check_dangerous_structure_nolock(txn_id_t current_txn) { ... }
```

> 📌 **比赛高频报错 `SSI_DANGEROUS_STRUCTURE` 就来自这里**（SERIALIZABLE 级别）。
> 想放宽/收紧可串行化检测，改 `on_write / on_read` 与 `check_dangerous_structure_nolock`。

### 9.4 其它接口

| 接口 | 作用 |
| --- | --- |
| `add_read_record / add_predicate_read / add_write_record` | 记录读写（执行器扫描/写操作调用） |
| `on_read(reader, tab, invisible_writers)` | 读时：对快照不可见的写入者 → 建依赖 → 危险结构检测 |
| `register_txn_start / commit_txn / cleanup_txn` | 事务生命周期；非 SER 事务直接清理（防内存膨胀） |
| `clear_table(tab)` | DROP TABLE 清理 |
| `are_concurrent / is_tout_before_tin / gc_nolock` | 内部工具：区间重叠判断、提交顺序判断、GC |

---

## 十、Watermark（watermark.h / watermark.cpp）

```cpp
class Watermark {
    timestamp_t commit_ts_;          // 最新提交时间戳
    timestamp_t watermark_;          // 水位（= 当前活跃事务的最小读时间戳）
    std::map<timestamp_t, int> current_reads_;   // 读时间戳 → 计数
    void AddTxn(read_ts);            // 加入一个读时间戳（当前为空实现）
    void RemoveTxn(read_ts);         // 移除（当前为空实现）
    void UpdateCommitTs(ts);         // 更新提交时间戳
    timestamp_t GetWatermark();      // 取水位
};
```
> 当前 `AddTxn/RemoveTxn` 是空实现（框架预留），MVCC GC 实际用的是 `MvccManager` 自己的活跃事务时间戳统计。一般不用改。

---

## 十一、参数设置

| 参数 | 位置 | 说明 |
| --- | --- | --- |
| 默认隔离级别 REPEATABLE_READ | `context.h` + `rmdb.cpp` | 会话默认；比赛用 `SET TRANSACTION ISOLATION LEVEL ...` 切换 |
| `ConcurrencyMode` | `transaction_manager.h` | `TWO_PHASE_LOCKING / BASIC_TO / MVCC`（当前 2PL + MVCC） |
| MVCC GC 触发（每 5000 次提交） | `transaction_manager.cpp commit` | 调大减少 GC 开销、调小减少内存 |
| SSI GC 触发（每 50 次清理） | `ssi_manager.h cleanup_txn` | 同上 |
| wait-die 策略 | `lock_manager.cpp` | 年轻自杀、年老等待 |

---

## 十二、傻瓜式修改指南

### 12.1 减少 DEADLOCK_PREVENTION abort（放宽死锁预防）

`lock_manager.cpp` 的 wait-die 分支：
```cpp
if (txn->get_transaction_id() > r.txn_id_) { /* Die */ }
```
想改成"总是等待"（即不用 wait-die，改用检测/超时）→ 删掉自杀分支，靠 `cv_.wait` 等待 + 外部超时唤醒。⚠️ 可能引入真实死锁，慎用。

### 12.2 修改 MVCC 写写冲突判定

`mvcc_manager.h` 的 `mark_delete`：想"同一条记录并发 UPDATE 不 abort 而是后者覆盖"（last-write-wins）→ 去掉冲突分支，直接标记删除。⚠️ 会破坏快照隔离正确性，仅当题目允许。

### 12.3 调整隔离级别默认值

见 `common/README.md`：改 `context.h` 构造函数 + `rmdb.cpp` 的 `session_isolation_level`。

### 12.4 调试并发问题

- 想打印每个事务的锁/写集合：在 `commit/abort` 入口临时 `std::cerr` 输出 `txn->get_transaction_id()` 与 `lock_set_->size()`；
- 想打印 MVCC 版本链：在 `get_visible_version` 里输出 `versions.size()` 与每个版本的 create_ts/deleted_by。

---

## 十三、常见问题排查

| 现象 | 排查路径 |
| --- | --- |
| 并发测试报 abort（DEADLOCK_PREVENTION） | wait-die：年轻事务自杀。多事务抢锁时正常，符合预期 |
| SI/SER 报 WRITE_WRITE_CONFLICT | `mark_delete / check_insert_conflict` 冲突判定；看是否两个事务同时写同一条 |
| SER 报 SSI_DANGEROUS_STRUCTURE | `ssi_manager.h` 危险结构检测；想放宽见 12 节 |
| 内存随测试时间膨胀 | MVCC `gc_versions` 触发频率（5000）、SSI `gc_nolock` 频率（50） |
| commit 后数据丢失 | 检查 `commit_versions` 是否先于 `remove_active_txn`（顺序反了会漏检/丢版本） |
| abort 后物理数据残留 | 检查 `abort` 回滚循环是否覆盖全部 WriteRecord 类型（INSERT/DELETE/UPDATE 三分支） |
