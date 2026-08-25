# execution 模块 README（执行引擎 / 火山模型算子）—— 傻瓜式详解版
 
> 这是 RMDB 的**执行引擎**：把 optimizer 生成的 `Plan` 树变成"算子树"，再用火山模型
> （一次一行）把数据从底层算子逐层向上"吐"出来。所有算子都集成了 **2PL 锁 / MVCC 快照 / SSI 可串行化 / WAL 日志**。
> 本模块文件最多（22 个），但套路一致：**每个算子 = 构造 + beginTuple + nextTuple + is_end + Next**。

---

## 一、火山模型执行流程（先建立整体概念）

```
Plan 计划树（optimizer）
  ↓ Portal::convert_plan_executor（portal.h）逐层转成
算子树（本模块）
  例如 SELECT a FROM t WHERE a>1  →
      ProjectionExecutor
        └── FilterExecutor(conds)
              └── SeqScanExecutor(t)

执行：QlManager::select_from 驱动
  for (root->beginTuple(); !root->is_end(); root->nextTuple())
      rec = root->Next();   // 从树根拿一行
      // 根会递归地向下层算子要数据
```

每个算子的接口（继承自 `AbstractExecutor`）：
- `beginTuple()`：初始化并定位到第一条结果；
- `nextTuple()`：推进到下一条；
- `is_end()`：是否已结束；
- `Next()`：返回当前这条记录（`unique_ptr<RmRecord>`）；
- `cols()` / `tupleLen()`：输出列元数据 / 记录长度；
- `rid()`：当前记录的位置（供上层收集）。

---

## 二、文件清单

| 文件 | 一句话作用 |
| --- | --- |
| `execution_defs.h` | 基础头（引入 defs/errors），无实际定义 |
| `execution_common.h` | MVCC 辅助函数声明（ReconstructTuple / IsWriteWriteConflict，框架预留） |
| `execution.h` | 汇总头 |
| `executor_abstract.h` | **算子抽象基类** + `eval_conds_on_record`（SSI 谓词匹配） |
| `execution_manager.h` / `.cpp` | `QlManager`：驱动执行、SELECT 输出、DDL/命令/LOAD/EXPLAIN |
| `executor_seq_scan.h` | 顺序扫描算子 |
| `executor_index_scan.h` | 索引扫描算子 |
| `executor_insert.h` | INSERT 算子 |
| `executor_delete.h` | DELETE 算子 |
| `executor_update.h` | UPDATE 算子 |
| `executor_filter.h` | WHERE 过滤算子 |
| `executor_projection.h` | SELECT 投影算子 |
| `executor_nestedloop_join.h` | 嵌套循环连接（NLJ） |
| `executor_index_nested_loop_join.h` | 索引嵌套循环连接（INLJ） |
| `executor_limit.h` | LIMIT 算子 |
| `execution_sort.h` | 单列排序算子 |
| `executor_multi_sort.h` | 多列排序算子 |
| `executor_aggregate.h` | 聚合算子（v1） |
| `executor_aggregate_v2.h` | 聚合算子（v2，基于 Aggregator 抽象） |
| `aggregator.h` | 聚合器：COUNT/SUM/AVG/MAX/MIN |
| `executor_union.h` | UNION 算子（多路合并去重） |
| `CMakeLists.txt` | 编译成静态库 `execution` |

---

## 三、AbstractExecutor —— 算子基类（executor_abstract.h）

```cpp
class AbstractExecutor {
   public:
    Rid _abstract_rid;          // 一些算子用这个占位 rid
    Context *context_;          // 执行上下文（锁/日志/事务/MVCC/SSI 都从这里拿）

    virtual ~AbstractExecutor() = default;
    virtual size_t tupleLen() const { return 0; }
    virtual const std::vector<ColMeta> &cols() const;   // 输出列
    virtual std::string getType() { return "AbstractExecutor"; }
    virtual void beginTuple() {}
    virtual void nextTuple() {}
    virtual bool is_end() const { return true; }
    virtual Rid &rid() = 0;
    virtual std::unique_ptr<RmRecord> Next() = 0;
    virtual ColMeta get_col_offset(const TabCol &target) { return ColMeta(); }

    // 在列集合里按 (tab_name, col_name) 查找列（tab_name 空 = 只按列名）
    std::vector<ColMeta>::const_iterator get_col(const std::vector<ColMeta> &rec_cols,
                                                 const TabCol &target) { ... }
};

// ⭐ SSI 谓词精确匹配：判断一条记录是否满足条件集合
// 对"列-列比较 / 找不到列 / 类型不兼容 / rhs 未初始化"等无法精确判断的情况，
// 保守返回 true（宁可多建依赖，不能漏建），避免 SSI 漏检测。
inline bool eval_conds_on_record(const char* data, const std::vector<ColMeta>& cols,
                                 const std::vector<Condition>& conds) { ... }
```

> 📌 `eval_conds_on_record` 是 SSI 谓词读匹配的核心，Insert/Delete/Update 在 `on_write` 时用它判断
> "新/旧记录是否落在其他事务的谓词读范围内"。改它会影响 SER 级别的检测精度。

---

## 四、QlManager —— 总执行入口（execution_manager.cpp）

### 4.1 run_mutli_query —— DDL 执行

```cpp
void QlManager::run_mutli_query(std::shared_ptr<Plan> plan, Context *context) {
    if (auto x = std::dynamic_pointer_cast<DDLPlan>(plan)) {
        switch (x->tag) {
            case T_CreateTable: sm_manager_->create_table(x->tab_name_, x->cols_, context); break;
            case T_DropTable:
                sm_manager_->drop_table(x->tab_name_, context);
                // 清理 MVCC 版本链和 SSI 记录，避免旧数据干扰同名新表
                if (context->mvcc_mgr_) context->mvcc_mgr_->clear_table_versions(x->tab_name_);
                if (context->ssi_mgr_)  context->ssi_mgr_->clear_table(x->tab_name_);
                break;
            case T_CreateIndex: sm_manager_->create_index(x->tab_name_, x->tab_col_names_, context); break;
            case T_DropIndex:   sm_manager_->drop_index(x->tab_name_, x->tab_col_names_, context); break;
            default: throw InternalError("Unexpected field type");
        }
    }
}
```

### 4.2 run_cmd_utility —— 命令类执行

| 命令 | 行为 |
| --- | --- |
| `help` | 把 `help_info`（支持的 SQL 语法说明）写进结果缓冲 |
| `show tables` / `desc t` / `show index from t` | 调 SmManager 对应方法 |
| `begin` | `context->txn_->set_txn_mode(true)`（标记显式事务） |
| `commit` / `rollback` / `abort` | 只有 `txn_mode==true` 才真正调 `txn_mgr_->commit/abort`，然后 `*txn_id = INVALID_TXN_ID` |
| `create static_checkpoint` | ①刷日志缓冲 → ②记当前日志偏移 → ③写 CHECKPOINT 日志并刷盘 → ④`sm_manager_->flush_all_pages()` → ⑤把偏移写进 `checkpoint.meta` |
| `set enable_nestloop/sortmerge` | 调 `planner_->set_enable_*` |
| `set transaction isolation level ...` | 设置 `context->session_isolation_level_` |
| `load '文件' into 表` | 调 `run_load` |

### 4.3 run_load —— LOAD CSV 装载（性能题关键）

```cpp
void QlManager::run_load(std::shared_ptr<LoadPlan> plan, Context *context) {
    // 打开表句柄 + 收集所有索引句柄
    // 逐行读 CSV（第一行是表头，跳过）：
    //   for each line:
    //     按表列元数据解析每个字段（INT/FLOAT/STRING），转成 Value → init_raw → 拼 RmRecord
    //     fh->insert_record(rec) 插入堆表
    //     对每个索引提取 key → ih->insert_entry；返回 IX_NO_PAGE = 唯一冲突 → 回滚并抛错
    //     MVCC：check_insert_conflict → create_version
    //     SSI：add_write_record
    //     WAL：写 InsertLogRecord
}
```

> 📌 **装载性能**：LOAD 用隐式事务（每条 SQL 自动提交）+ 日志组提交（commit 不刷盘）。
> 想更快：调大 `BUFFER_POOL_SIZE`；或在比赛允许时关 `enable_logging`。

### 4.4 select_from —— SELECT 输出（结果格式在这里定）

```cpp
void QlManager::select_from(std::unique_ptr<AbstractExecutor> root,
                            std::vector<TabCol> sel_cols, Context *context) {
    // 1. 表头：优先别名 → 列名 → 空串（COUNT(*) 无列名）
    // 2. RecordPrinter 打印表头到客户端缓冲
    // 3. 关键：把要写 output.txt 的内容先缓存到 stringstream（不立刻写盘）
    //    —— 因为扫描过程中可能抛 TransactionAbortException（SSI 危险结构），
    //       若提前写了表头，output.txt 会残留表头，与标准答案不符
    // 4. 循环取数：
    //    for (beginTuple(); !is_end(); nextTuple()) {
    //        rec = root->Next();
    //        // 按列类型格式化：
    //        INT    → std::to_string(*(int*)buf)
    //        FLOAT  → std::to_string(*(float*)buf)
    //        STRING → std::string(buf, col.len) 再去掉尾随 '\0'
    //        rec_printer.print_record(columns, context);   // 写客户端缓冲
    //        file_buffer << 同样的行;                       // 缓存 output.txt 内容
    //    }
    // 5. 整个扫描成功完成（没抛异常）→ 才把 file_buffer 追加写进 output.txt
    // 6. 打印分隔线 + Total record(s): n
}
```

> 📌 **比赛高频**：SELECT 结果与标准答案不一致，先看这里三类格式化（尤其 FLOAT 用 to_string 会产生 "1.500000" 这样的六位小数，STRING 要 `resize(strlen(...))` 去尾部 0）。

### 4.5 run_dml / run_explain

- `run_dml(exec)`：直接 `exec->Next()` 驱动一次（Insert/Delete/Update 在一次 Next 里完成全部工作）。
- `run_explain(plan, ctx)`：
  - `EXPLAIN`（不 analyze）：`format_plan_without_stats` 输出计划树文本；
  - `EXPLAIN ANALYZE`：`execute_and_collect_stats` 真执行并统计每节点 rows，再 `format_plan_with_stats` 输出。
  - 输出穿透 Sort/MultiSort/Limit，只显示 Project/Filter/Scan/Join 四种节点；
  - 列名/表名按字典序排序，表名用别名显示（`get_display_name`）。

---

## 五、SeqScanExecutor —— 顺序扫描（executor_seq_scan.h）

### 5.1 成员

```cpp
class SeqScanExecutor : public AbstractExecutor {
    std::string tab_name_;              // 表名
    std::vector<Condition> conds_;      // 下推的条件
    RmFileHandle *fh_;                  // 表数据文件句柄
    std::vector<ColMeta> cols_;         // 输出列（= 表的所有列）
    size_t len_;                        // 一条记录长度（最后一列 offset+len）
    Rid rid_;                           // 当前记录位置
    std::unique_ptr<RecScan> scan_;     // RmScan（堆表扫描迭代器）
    std::unique_ptr<RmRecord> mvcc_current_rec_;   // 当前可见版本记录
    std::vector<std::pair<Rid, RmRecord>> extra_recs_;  // 补充扫描（物理缺失但快照可见）
    size_t extra_idx_ = 0;              // 补充扫描游标
    bool done_ = false;                 // 是否结束
    SmManager *sm_manager_;
};
```

### 5.2 beginTuple —— 开始扫描

```cpp
void beginTuple() override {
    // (1) SSI：记录谓词读 + 检测读端依赖（SER 级别），危险则 abort
    if (ssi_track_predicate_read())
        throw TransactionAbortException(context_->txn_->get_transaction_id(),
                                        AbortReason::SSI_DANGEROUS_STRUCTURE);

    // (2) 构建"补充记录"：物理上已被并发事务删除、但当前快照仍应看到的记录（MVCC 级别）
    build_extra_records();
    extra_idx_ = 0;
    done_ = false;

    scan_ = std::make_unique<RmScan>(fh_);   // 创建堆表扫描器
    advance();                               // 定位到第一条满足条件且可见的记录
}
```

### 5.3 advance —— 取下一行（核心）

```cpp
void advance() {
    // 阶段1：物理扫描
    while (scan_ != nullptr && !scan_->is_end()) {
        rid_ = scan_->rid();
        scan_->next();                                  // 先推进（RmScan 语义）
        auto rec = get_mvcc_record(rid_);               // 取 MVCC 可见版本
        if (rec == nullptr) continue;                   // 对当前快照不可见 → 跳过
        if (!eval_conds(cols_, fed_conds_, rec.get())) continue;   // 不满足 WHERE → 跳过
        mvcc_current_rec_ = std::move(rec);
        if (ssi_track_read(rid_))                       // SSI 点读跟踪（危险则抛异常）
            throw TransactionAbortException(...SSI_DANGEROUS_STRUCTURE);
        return;
    }
    // 阶段2：补充扫描（物理缺失但快照可见）
    while (extra_idx_ < extra_recs_.size()) {
        auto& er = extra_recs_[extra_idx_++];
        if (!eval_conds(cols_, fed_conds_, &er.second)) continue;
        rid_ = er.first;
        mvcc_current_rec_ = std::make_unique<RmRecord>(er.second);
        if (ssi_track_read(rid_)) throw ...;
        return;
    }
    done_ = true;                                       // 全部扫完
    mvcc_current_rec_ = nullptr;
}
```

### 5.4 get_mvcc_record —— 取可见版本（MVCC 快照读核心）

```cpp
std::unique_ptr<RmRecord> get_mvcc_record(const Rid& rid) {
    if (context_ == nullptr || context_->mvcc_mgr_ == nullptr || context_->txn_ == nullptr)
        return fh_->get_record(rid, context_);   // 无 MVCC 上下文 → 直接读物理文件
    if (!is_mvcc_level(context_->txn_->get_isolation_level()))
        return fh_->get_record(rid, context_);   // 非 SI/SER 级别 → 直接读物理文件

    std::unique_ptr<RmRecord> ver_record;
    int result = context_->mvcc_mgr_->get_visible_version(
        tab_name_, rid, context_->txn_->get_transaction_id(),
        context_->txn_->get_start_ts(), context_->txn_->get_active_at_begin(), ver_record);
    if (result == 0)  return fh_->get_record(rid, context_);   // 无版本链 → 物理读
    if (result == 1 && ver_record != nullptr) return ver_record;  // 有可见版本 → 返回版本
    return nullptr;                                          // 不可见
}
```

### 5.5 SSI 跟踪

- `ssi_track_predicate_read()`：beginTuple 时调用，`add_predicate_read` + 查表级不可见写入者（精确谓词匹配）。
- `ssi_track_read(rid)`：读到有效记录后调用，`add_read_record`（点读）+ 查该 rid 的不可见写入者 → `on_read`。

> 📌 **这段是全系统快照读 + SSI 读跟踪的样板**，IndexScan / INLJ 的 MVCC/SSI 逻辑都模仿它。

---

## 六、IndexScanExecutor —— 索引扫描（executor_index_scan.h）

### 6.1 特点

- 用 B+ 树范围 `[lower, upper]` 只扫命中区间，而不是全表；
- 构造时：把条件的左右操作数交换，保证 lhs 在**当前表**（比较符用 `swap_op` 反转）；
- 用 `IxScan(ih_, lower_, upper_, bpm)` 遍历；
- 同样带 MVCC 补充扫描 + 与索引流**归并**（保证输出仍按索引键升序）。

### 6.2 构造（关键：条件交换 + 取索引句柄）

```cpp
static std::map<CompOp, CompOp> swap_op = {
    {OP_EQ, OP_EQ}, {OP_NE, OP_NE}, {OP_LT, OP_GT},
    {OP_GT, OP_LT}, {OP_LE, OP_GE}, {OP_GE, OP_LE},
};

IndexScanExecutor(...) {
    // 交换条件左右，确保 lhs 是当前表列
    for (auto &cond : conds_)
        if (cond.lhs_col.tab_name != tab_name_) {
            std::swap(cond.lhs_col, cond.rhs_col);
            cond.op = swap_op.at(cond.op);
        }
    // 取索引句柄
    const auto index_name = sm_manager_->get_ix_manager()->get_index_name(tab_name_, index_col_names_);
    ih_ = sm_manager_->ihs_[index_name].get();
}
```

### 6.3 beginTuple —— 计算索引范围并开始扫描

```cpp
void beginTuple() override {
    // (1) SSI 谓词读跟踪（同 SeqScan）
    // (2) 构造 lower_key / upper_key（按索引列顺序逐列分析条件）：
    //     - 该列有等值条件(eq) → 下界和上界都填该值，继续下一列
    //     - 该列有范围条件(gt/lt) → 填进对应边界，然后停止匹配后续列（最左匹配）
    //     - 该列无条件 → 停止；剩余列填 MIN/MAX（set_remaining_all_min/max）
    //     lower_op / upper_op 决定开闭区间（OP_GE/OP_LE 闭，OP_GT/OP_LT 开）
    // (3) 用 ih_->lower_bound(lower_key) / ih_->upper_bound(upper_key) 得到 Iid 范围
    // (4) build_extra_records() + IxScan + load_pending_index() + produce_merged() 归并发射
}
```

### 6.4 补充记录与归并（MVCC 快照隔离的关键修复）

```cpp
void build_extra_records() {
    // 1. 物理不存在但快照可见的记录（并发 DELETE 后索引项也被摘除）→ get_visible_absent_records
    // 2. 物理存在但索引键被并发 UPDATE 修改的记录（MVCC 旧版本与物理不同）→ get_visible_updated_records
    // 3. 按谓词过滤 + 按索引键升序排序（extra_recs_）
}

void produce_merged() {
    // 两路升序流归并：
    //   索引流前瞻 pend_idx_rec_（load_pending_index 预取下一条命中且可见的记录）
    //   补充记录 extra_recs_
    // 同一 rid 去重（优先用索引流版本）；每次发射前 ssi_do_point_read(rid_) 记录点读
}
```

> 📌 **为什么需要补充扫描**：快照隔离下，并发事务 DELETE 会真的把记录和索引项删掉，
> 但当前事务的快照"应该还能看到"这条记录。不补回来就会漏读（违反 SI）。

### 6.5 条件求值

- `cmp_cond(rec, cond)`：单条件比较（支持 INT/FLOAT 互转，用 `ix_compare`）；
- `cmp_conds(rec, conds)`：全部满足才返回 true；
- `cmp_index_key(a, b)`：按索引列比较两条记录的索引键（归并用）。

---

## 七、InsertExecutor —— INSERT（executor_insert.h）

### 7.1 Next() 完整流程（一次 Next 完成插入）

```cpp
std::unique_ptr<RmRecord> Next() override {
    // (1) 2PL：非 MVCC 级别 → 对表加意向排他锁（IX）
    if (context_ && context_->txn_ && context_->lock_mgr_ &&
        !is_mvcc_level(context_->txn_->get_isolation_level())) {
        context_->lock_mgr_->lock_IX_on_table(context_->txn_, fh_->GetFd());
    }

    // (2) 构造记录缓冲：逐列把 Value 序列化进 RmRecord
    RmRecord rec(fh_->get_file_hdr().record_size);
    for (size_t i = 0; i < values_.size(); i++) {
        auto &col = tab_.cols[i];
        auto &val = values_[i];
        // INT → FLOAT 隐式转换；其它类型不匹配抛错
        if (col.type == TYPE_FLOAT && val.type == TYPE_INT) val.set_float((float)val.int_val);
        else if (col.type != val.type) throw IncompatibleTypeError(...);
        val.init_raw(col.len);                       // 序列化
        memcpy(rec.data + col.offset, val.raw->data, col.len);
    }

    // (3) 插入堆表
    rid_ = fh_->insert_record(rec.data, context_);

    // (4) 维护所有索引（提取 key → insert_entry；IX_NO_PAGE = 唯一冲突）
    for (size_t i = 0; i < tab_.indexes.size(); ++i) {
        auto ih = sm_manager_->ihs_.at(get_index_name(tab_name_, tab_.indexes[i].cols)).get();
        char* key = build_key(rec, tab_.indexes[i]);
        page_id_t r = ih->insert_entry(key, rid_, context_->txn_);
        if (r == IX_NO_PAGE) {
            // 唯一冲突 → 回滚已插入的记录 + 前面已插入的索引 → 抛错
            fh_->delete_record(rid_, context_);
            for (size_t k = 0; k < i; ++k) { /* 删前面索引 */ }
            throw InternalError("Duplicate key violates unique index constraint");
        }
    }

    // (5) MVCC：写写冲突检测（该 rid 是否有活跃 DELETE 标记）
    if (context_->mvcc_mgr_ && context_->txn_ && is_mvcc_level(...)) {
        bool ok = context_->mvcc_mgr_->check_insert_conflict(tab_name_, rid_, ...);
        if (!ok) { /* 回滚物理插入+索引 */ throw TransactionAbortException(..., WRITE_WRITE_CONFLICT); }
        context_->mvcc_mgr_->create_version(tab_name_, rid_, rec, txn_id);  // 创建新版本
    }

    // (6) 记录写操作到事务（abort 回滚用）
    context_->txn_->append_write_record(new WriteRecord(WType::INSERT_TUPLE, tab_name_, rid_));

    // (7) SSI（SER 级别）：add_write_record + on_write（新记录是否满足他人谓词读）
    bool danger = context_->ssi_mgr_->on_write(txn_id, tab_name_, rid_,
        [rec_data, &cols](const std::vector<Condition>& conds) {
            return eval_conds_on_record(rec_data, cols, conds);
        });
    if (danger) throw TransactionAbortException(..., SSI_DANGEROUS_STRUCTURE);

    // (8) WAL：写 InsertLogRecord（commit 时统一刷盘）
    InsertLogRecord log_rec(txn_id, rec, rid_, tab_name_);
    ...
    return nullptr;
}
```

> 📌 顺序很重要：**先物理插入 → 再索引 → 再 MVCC 检测 → 再写集合 → 再 SSI → 再 WAL**。
> 任何一步失败都要回滚之前所有步骤（代码里都做了）。

---

## 八、DeleteExecutor —— DELETE（executor_delete.h）

**前置**：Portal 在构造 DeleteExecutor 之前，已经用扫描把满足 WHERE 的 rid 全部收集到 `rids_`
（扫描时 `context->ssi_no_read_track_ = true`，**不记录读**，因为 DELETE 的 WHERE 扫描不该算作读集合）。

```cpp
std::unique_ptr<RmRecord> Next() override {
    for (auto &rid : rids_) {
        // (1) 2PL：对记录加行排他锁（非 MVCC 级别）
        context_->lock_mgr_->lock_exclusive_on_record(context_->txn_, rid, tab_fd);

        // (2) MVCC：取可见旧记录（版本链或物理文件）
        auto rec = get_visible_record(rid);   // 不可见则 continue

        // (3) MVCC：写写冲突检测 + 标记旧版本删除
        bool ok = context_->mvcc_mgr_->mark_delete(tab_name_, rid, txn_id, start_ts, active_at_begin, rec.get());
        if (!ok) throw TransactionAbortException(..., WRITE_WRITE_CONFLICT);

        // (4) SSI：add_write_record + on_write（被删的旧记录是否满足他人谓词读）
        bool danger = context_->ssi_mgr_->on_write(txn_id, tab_name_, rid,
            [old_data, &cols](const std::vector<Condition>& conds) {
                return eval_conds_on_record(old_data, cols, conds);
            });
        if (danger) throw TransactionAbortException(..., SSI_DANGEROUS_STRUCTURE);

        // (5) 记录写操作（保存旧记录，abort 时恢复）
        context_->txn_->append_write_record(new WriteRecord(WType::DELETE_TUPLE, tab_name_, rid, *rec));

        // (6) 先删索引 key
        for (auto &index : tab_.indexes) { ih->delete_entry(key, txn); }
        // (7) 再删物理记录
        fh_->delete_record(rid, context_);
        // (8) WAL：写 DeleteLogRecord
    }
    return nullptr;
}
```

---

## 九、UpdateExecutor —— UPDATE（executor_update.h）

**前置**：同 DELETE，先收集 rid 列表。

```cpp
std::unique_ptr<RmRecord> Next() override {
    for (auto &rid : rids_) {
        // (1) 2PL：行排他锁（非 MVCC）
        // (2) MVCC：取可见旧记录 rec
        // (3) MVCC：mark_delete（写写冲突检测 + 标记旧版本删除）
        // (4) 记录写操作（保存旧记录）WriteRecord(UPDATE_TUPLE, rid, *rec)

        RmRecord new_rec(fh_->get_file_hdr().record_size);
        memcpy(new_rec.data, rec->data, ...);          // 拷贝旧记录

        // (5) 索引：删除旧 key（所有索引）
        for (auto &index : tab_.indexes) ih->delete_entry(old_key, txn);

        // (6) 应用 SET 子句（支持自引用算术 col = ref_col op value）
        for (auto &sc : set_clauses_) {
            auto col = tab_.get_col(sc.lhs.col_name);
            if (sc.is_self_ref) {
                // 读取 ref_col 当前值，按 arith_op 做 + - * 运算，写回新值
            } else {
                // 类型兼容检查 + INT/FLOAT 互转 + memcpy 写入
            }
        }

        // (7) MVCC：先 create_version（新版本）再物理 update_record
        context_->mvcc_mgr_->create_version(tab_name_, rid, new_rec, txn_id);
        fh_->update_record(rid, new_rec.data, context_);

        // (8) SSI：旧记录或新记录满足他人谓词读 → abort
        bool danger = context_->ssi_mgr_->on_write(txn_id, tab_name_, rid,
            [old, newd, &cols](const std::vector<Condition>& conds) {
                return eval_conds_on_record(old, cols, conds) ||
                       eval_conds_on_record(newd, cols, conds);
            });

        // (9) 索引：插入新 key；唯一冲突 → 回滚记录到旧值 + 重插旧 key → 抛错
        page_id_t r = ih->insert_entry(new_key, rid, txn);
        if (r == IX_NO_PAGE) {
            fh_->update_record(rid, rec->data, context_);
            /* 重插所有旧 key */
            throw InternalError("Duplicate key violates unique index constraint");
        }
        // (10) WAL：写 UpdateLogRecord
    }
    return nullptr;
}
```

> 📌 UPDATE 的 SET 支持 `score = score + 10` 这种自引用（`SetClause.is_self_ref`），
> 计算逻辑在"应用 SET 子句"那一段；想支持新的算术符（除法）→ `common/common.h` 的 `ArithOp` 加枚举 + 这里加分支。

---

## 十、FilterExecutor —— 过滤（executor_filter.h）

包装一个子算子，逐行判断 WHERE 条件，只把满足的传上去。

```cpp
class FilterExecutor : public AbstractExecutor {
    std::unique_ptr<AbstractExecutor> prev_;   // 子算子
    std::vector<Condition> conds_;             // 过滤条件
    std::vector<ColMeta> cols_;                // 子算子的输出列
    size_t len_;
    std::unique_ptr<RmRecord> current_rec_;    // 缓存当前满足条件的记录
};

void beginTuple() override {
    prev_->beginTuple();
    current_rec_ = nullptr;
    while (!prev_->is_end()) {
        auto rec = prev_->Next();
        if (rec && eval_conds(cols_, fed_conds_, rec.get())) { current_rec_ = std::move(rec); return; }
        prev_->nextTuple();
    }
}
// nextTuple 同理：先推进子算子，再找下一条满足条件的
```

**条件求值 eval_cond**：从记录里取 `lhs` 字节 → 取 `rhs`（值或另一列）→
类型相同用 `ix_compare`；INT/FLOAT 互相比较时转成 float 比较；其它类型不匹配抛错。
**修改点**：加新类型比较逻辑就在这里（还有 `executor_index_scan.h` 的 `cmp_cond`）。

---

## 十一、ProjectionExecutor —— 投影（executor_projection.h）

按 SELECT 列把记录"裁剪"成更短的新记录（重排列 offset）。

```cpp
class ProjectionExecutor : public AbstractExecutor {
    std::unique_ptr<AbstractExecutor> prev_;   // 子算子
    std::vector<ColMeta> cols_;                // 投影后的列（offset 从 0 重新排列）
    size_t len_;                               // 投影后记录长度
    std::vector<size_t> sel_idxs_;             // 每列在子算子列里的下标
    std::unique_ptr<RmRecord> current_proj_rec_;
};

// 构造：对每个 sel_col 用 get_col 找到子算子列下标，重排 offset，累加 len_
// Next()：make_proj_record —— 从子记录里按 sel_idxs_ memcpy 各列到新记录
// 注意：Next() 返回拷贝（make_unique<RmRecord>(*current_proj_rec_)），保留缓存供上层多次使用
```

> 📌 投影下推后，Join 左右子树也会出现 Projection（只保留连接列），减少连接时拷贝的数据量。

---

## 十二、NestedLoopJoinExecutor —— 嵌套循环连接 NLJ（executor_nestedloop_join.h）

```cpp
// 执行逻辑（左表为外表/驱动表，右表为内表）：
//   for each tuple_r in left:
//       for each tuple_s in right:
//           if condition(r, s): output(r || s)

class NestedLoopJoinExecutor {
    std::unique_ptr<AbstractExecutor> left_, right_;   // 左（外表）右（内表）
    std::vector<Condition> fed_conds_;                 // 连接条件
    std::unique_ptr<RmRecord> left_rec_;               // 当前左表记录
    std::unique_ptr<RmRecord> right_rec_cache_;        // 当前匹配的右表记录
};

void beginTuple() {
    left_->beginTuple();
    left_rec_ = left_->Next();
    right_->beginTuple();
    find_next_match();          // 找第一条满足连接条件的配对
}

void find_next_match() {
    while (!is_end_) {
        while (!right_->is_end()) {                    // 内层：扫右表
            auto r = right_->Next();
            if (r && eval_join_conds(left_rec_.get(), r.get())) {
                right_rec_cache_ = std::move(r);       // 命中，缓存
                return;
            }
            right_->nextTuple();
        }
        left_->nextTuple();                            // 外层：换左表下一行
        if (left_->is_end()) { is_end_ = true; return; }
        left_rec_ = left_->Next();
        right_->beginTuple();                          // 重置右表扫描
    }
}

// Next()：拼接左右记录（左段 + 右段，右段列 offset 已在构造时 += left_->tupleLen()）
```

> 复杂度 O(N×M)。连接列有索引时 optimizer 会改用 INLJ（见下）。

---

## 十三、IndexNestedLoopJoinExecutor —— 索引嵌套循环连接 INLJ（executor_index_nested_loop_join.h）

```cpp
// 右表连接列上有索引时使用：对外表每一行，提取连接键，用索引快速定位内表匹配行。
// 复杂度 O(N × logM)。

class IndexNestedLoopJoinExecutor {
    std::unique_ptr<AbstractExecutor> left_;     // 外表
    SmManager *sm_manager_;
    std::string right_tab_name_;                 // 内表名
    std::vector<Condition> join_conds_;          // 连接条件
    IxIndexHandle *right_ih_;                    // 内表索引
    std::vector<std::pair<Rid, std::unique_ptr<RmRecord>>> right_matches_;  // 内表匹配缓存
    size_t right_match_idx_;
};

void find_right_matches() {
    right_matches_.clear();
    // 从 join_conds_ 里提取"连接列 = 左表某列"的键值（从 left_rec_ 取值）
    // 用 ih_->get_value(key, &rids, txn) 在索引中查找匹配 rid
    // 对每个 rid：get_mvcc_record 取可见版本 + ssi_track_right_read（SSI 点读跟踪）
    // 若版本可见且满足其它条件 → 加入 right_matches_
}

void beginTuple() {
    left_->beginTuple(); ...
    find_right_matches();
    // 当前左行无匹配 → 继续下一个左行，直到有匹配或结束
}
// nextTuple：先消费当前左行的剩余匹配（right_match_idx_++），
//           没有了再推进左表，重新 find_right_matches()
```

> 和 SeqScan 一样含 MVCC 可见性读取与 SSI 跟踪（`ssi_track_right_read`），保证快照语义。

---

## 十四、LimitExecutor —— LIMIT（executor_limit.h）

```cpp
class LimitExecutor {
    std::unique_ptr<AbstractExecutor> prev_;
    size_t limit_;   // 最多输出行数
    size_t count_;   // 当前已输出行数
};
bool is_end() const { return count_ >= limit_ || prev_->is_end(); }
// beginTuple：count_=0；nextTuple：count_++ 再推进子算子；Next：透传子算子记录
```

---

## 十五、SortExecutor / MultiSortExecutor —— 排序

**套路**：`beginTuple` 时把子算子**全部记录收集进内存** → `std::sort` → 之后按索引输出。

```cpp
// SortExecutor（单列）：
void beginTuple() {
    sorted_records_.clear();
    prev_->beginTuple();
    while (!prev_->is_end()) { sorted_records_.push_back(prev_->Next()); prev_->nextTuple(); }
    if (sorted_records_.empty()) { is_end_ = true; return; }
    std::sort(sorted_records_.begin(), sorted_records_.end(),
        [&](auto& a, auto& b) {
            int cmp = ix_compare(a->data + sort_col_.offset, b->data + sort_col_.offset,
                                 sort_col_.type, sort_col_.len);
            return is_desc_ ? (cmp > 0) : (cmp < 0);   // DESC 取反
        });
    current_idx_ = 0;
}
```

```cpp
// MultiSortExecutor（多列 ORDER BY a, b DESC）：
std::sort(..., [&](auto& a, auto& b) {
    for (size_t i = 0; i < sort_cols_.size(); i++) {
        int cmp = ix_compare(a->data + sort_cols_[i].offset, b->data + sort_cols_[i].offset,
                             sort_cols_[i].type, sort_cols_[i].len);
        if (cmp != 0) return sort_is_descs_[i] ? (cmp > 0) : (cmp < 0);   // 逐列比较
    }
    return false;   // 完全相等
});
```

> ⚠️ 内存排序：大数据量 ORDER BY 会占内存（所有行都在 vector 里）。比赛如果 ORDER BY 大表很慢，
> 可以考虑外排，但工作量较大。

---

## 十六、聚合：aggregator.h + executor_aggregate.h(v1) + executor_aggregate_v2.h

### 16.1 Aggregator 抽象（aggregator.h）—— 每个聚合函数的"计算器"

```cpp
class Aggregator {
   public:
    virtual ~Aggregator() = default;
    virtual void accumulate(const Value& value) = 0;   // 累积一个值
    virtual Value evaluate() = 0;                      // 计算最终结果
    virtual void reset() = 0;
    virtual std::unique_ptr<Aggregator> clone() const = 0;
};
```

**现有实现**（都在 aggregator.h）：

| 类 | 行为要点 |
| --- | --- |
| `CountAggregator` | 计数（COUNT(*) / COUNT(列)），返回 TYPE_INT |
| `SumAggregator` | 累加，首值定类型；INT+INT 保持 INT，混入 FLOAT 变 FLOAT；空表返回 0 |
| `AvgAggregator` | 内部维护 SUM 和 COUNT，evaluate 返回 `sum/count`（FLOAT）；空表返回 0.0 |
| `MaxAggregator` | 比较取最大（INT/FLOAT/STRING 都支持）；空表返回 0 |
| `MinAggregator` | 比较取最小 |

> 📌 **新增聚合函数（如 MEDIAN / COUNT DISTINCT）**：
> 1. 在 `aggregator.h` 写一个新类继承 `Aggregator`；
> 2. 在 `executor_aggregate_v2.h` 的 `createAggregator` 里注册；
> 3. 在 `parser/ast.h` 的 `AggType` 加枚举、`lex.l`/`yacc.y` 加关键字；
> 4. v1（executor_aggregate.h）如果也要支持，需同步它的合并逻辑。

### 16.2 AggregateHashTableV2（executor_aggregate_v2.h）—— 分组哈希表

```cpp
struct AggregateKey { std::vector<Value> group_bys; };          // GROUP BY 键
struct AggregateValue {
    std::vector<std::unique_ptr<Aggregator>> aggregators;        // SELECT 的聚合器
    std::vector<std::unique_ptr<Aggregator>> having_aggregators; // HAVING 的聚合器
    std::unique_ptr<RmRecord> first_record;                      // 第一条记录（非聚合列输出用）
};

class AggregateHashTableV2 {
    void insertCombine(const AggregateKey& key,
                       const std::vector<Value>& values,
                       const std::vector<Value>& having_values,
                       std::unique_ptr<RmRecord> record) {
        auto it = hash_table_.find(key);
        if (it == hash_table_.end()) {
            // 新分组：按 agg_types_ 创建聚合器并累积第一个值；保存第一条记录
        } else {
            // 已有分组：把值累积进已有聚合器
        }
    }
    bool evaluateHaving(const AggregateValue& agg_val, const std::vector<Condition>& having_conds);
    // 对每个 HAVING 条件：evaluate 出聚合值 → 与 rhs 比较（支持 COUNT/SUM/AVG/MAX/MIN）
};
```

### 16.3 AggregateExecutorV2 —— 聚合算子主流程

```cpp
void beginTuple() override {
    ht_ 清空;
    prev_->beginTuple();
    while (!prev_->is_end()) {
        auto rec = prev_->Next();
        // 1. 构造 GROUP BY 键（从 rec 里取 group_by 列的值）
        // 2. 构造聚合输入值（从 rec 里取每个聚合函数对应的列值）
        // 3. 构造 HAVING 输入值
        // 4. ht_.insertCombine(key, values, having_values, std::move(rec))
        prev_->nextTuple();
    }
    // 遍历哈希表：evaluateHaving 不满足的组过滤掉，其余存入结果列表
    it_ = 结果列表.begin();
}

std::unique_ptr<RmRecord> Next() override {
    // 对当前组：逐列 evaluate 聚合器 → 序列化进输出记录（len_ 在构造时算好）
}
```

> 构造时（构造函数）会为每个 SELECT 列确定：输入列下标、输出列类型
> （`COUNT`→INT、`AVG`→FLOAT）、输出列名（别名 / "COUNT(*)"）。

### 16.4 AggregateExecutor（v1，executor_aggregate.h）

- 用 `AggregateHashTable`（手写的聚合值合并逻辑，无 Aggregator 抽象）；
- 功能与 v2 等价，维护 `insertion_order_`（按插入顺序输出）和 `avg_counts_`（AVG 计数）；
- **比赛改聚合优先改 v2**（v1 保留兼容）。

> ⚠️ 两套聚合都编译进来了；`portal.h` / planner 里用的是哪套要看 `convert_plan_executor`
> 对 `AggregatePlan` 的转换（v2 较新，通常用 v2）。

---

## 十七、UnionExecutor —— UNION（executor_union.h）

```cpp
class UnionExecutor {
    std::vector<std::unique_ptr<AbstractExecutor>> children_;  // 各分支算子
    std::vector<ColMeta> output_cols_;   // 统一后的输出列（类型提升）
    size_t output_len_;
    std::vector<std::unique_ptr<RmRecord>> results_;  // 去重后的结果集
    size_t current_idx_;
};

void beginTuple() {
    results_.clear();
    // 1. 从所有子算子收集元组
    // 2. 类型转换：INT→FLOAT、CHAR(n)→CHAR(max(n,m))（统一到 output_cols_）
    // 3. 基于排序去重（把结果按字节排序，相邻相同则去重）
    // 4. current_idx_ = 0
}
```

> 输出顺序由排序去重决定（近似有序）；UNION 语义 = 合并 + 去重。

---

## 十八、傻瓜式修改指南（照抄）

### 18.1 修改 SELECT 输出格式

打开 `execution_manager.cpp` 的 `select_from`，找到格式化三段：

```cpp
if (col.type == TYPE_INT)    { int val = *(int*)rec_buf; col_str = std::to_string(val); }
else if (col.type == TYPE_FLOAT) { float val = *(float*)rec_buf; col_str = std::to_string(val); }
else if (col.type == TYPE_STRING) {
    col_str = std::string((char*)rec_buf, col.len);
    col_str.resize(strlen(col_str.c_str()));   // 去掉尾部 '\0'
}
```

- FLOAT 想保留两位小数？改成：
  ```cpp
  char buf[32]; snprintf(buf, sizeof(buf), "%.2f", val); col_str = buf;
  ```
  （⚠️ 会改变所有 FLOAT 输出，务必与判题标准一致再改）

### 18.2 新增一个聚合函数（完整链路，照抄步骤）

以 MEDIAN 为例：
1. `parser/ast.h`：`enum AggType` 加 `AGG_MEDIAN`；
2. `parser/lex.l`：加 `"MEDIAN" { return MEDIAN; }`；`parser/yacc.y`：加 token + `agg_func` 分支；
3. `execution/aggregator.h`：写 `MedianAggregator`（内部存所有值，evaluate 时排序取中位数）；
4. `execution/executor_aggregate_v2.h`：`createAggregator` 加
   ```cpp
   case AGG_MEDIAN: return std::make_unique<MedianAggregator>();
   ```
5. 若 v1 也要支持，在 `executor_aggregate.h` 的 `generateInitialAggregateValue` / `combineAggregateValues` 同步。

### 18.3 修改 LIMIT 语义（比如支持 LIMIT offset, count）

`executor_limit.h` 加 `offset_` 字段，`beginTuple` 里先跳过前 offset 条即可；
同时 `parser/yacc.y` 的 `opt_limit_clause` 与 `ast::SelectStmt` 的 limit 字段要扩展。

### 18.4 新增一个算子（完整步骤）

1. `optimizer/plan.h`：PlanTag 加枚举 + 新计划类；
2. `planner.cpp`：生成该计划节点；
3. `portal.h`：`convert_plan_executor` 加分支 → new 新执行器；
4. `execution/`：新建 `executor_xxx.h`，继承 `AbstractExecutor`，实现构造 + beginTuple/nextTuple/is_end/Next/cols/tupleLen/rid；
5. `execution/CMakeLists.txt`：如果是 .cpp 需要加进 SOURCES（当前全是头文件，无需改）；
6. EXPLAIN 打印：`execution_manager.cpp` 的 `format_plan_recursive` 加分支。

### 18.5 修改排序（稳定排序 / 自定义比较）

`execution_sort.h` 与 `executor_multi_sort.h` 的 `std::sort` 比较器里改：
- 想**稳定排序**（同键保持原顺序）→ 换成 `std::stable_sort`；
- 想按多列且混合升降序 → 已经在 `MultiSortExecutor` 实现，改 `sort_is_descs_` 的来源即可。

### 18.6 修改 SSI 谓词匹配精度

`executor_abstract.h` 的 `eval_conds_on_record`：
- 现在"列-列比较、找不到列、类型不兼容、rhs 未初始化"一律保守返回 true；
- 想更精确 → 在这些分支实现真正的求值（注意不能漏建依赖，否则 SER 测试会错）。

### 18.7 修改 output.txt 写入行为

- 想**每条 SELECT 都写 output.txt**（去掉缓存）→ 删掉 `select_from` 里的 stringstream 缓存，直接写文件
  （⚠️ 会导致 SSI abort 时残留表头，与标准答案不符，不建议）；
- 想**关掉 output.txt** → 客户端执行 `set output_file off`（`rmdb.cpp` 处理）。

---

## 十九、常见问题排查

| 现象 | 排查路径 |
| --- | --- |
| SELECT 输出与答案差一位小数 / 多了空串 | 见 18.1 格式化逻辑 |
| 快照隔离下漏读/多读 | 查 `get_mvcc_record` / `build_extra_records`（SeqScan、IndexScan） |
| SER 级别莫名 abort | 查各执行器 `ssi_track_*` / `on_write` 调用点与 `eval_conds_on_record` |
| INSERT 报 Duplicate key 但数据没重复 | 查索引维护顺序与 `IxNodeHandle::insert` 唯一性判断 |
| LOAD 很慢 | 调大缓冲池；确认日志是组提交；必要时关 `enable_logging` |
| 聚合结果不对 | 查 `AggregateExecutorV2` 的键构造与输出列类型（COUNT→INT、AVG→FLOAT） |
| UNION 顺序不对 | 查 `UnionExecutor` 的去重与排序逻辑 |
| 某个算子行为没变 | 确认改动的是被 `portal.h` 实际使用的那套（如 v1/v2 聚合） |
