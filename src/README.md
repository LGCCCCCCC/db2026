# src 目录 README（总目录 / 快速导航）

> 本文件是 `src` 目录的**总索引**。`src` 下**每个子文件夹**都有一份独立且**非常详细（傻瓜式）**的 `README.md`，
> 逐文件、逐函数、带代码片段地讲清楚"作用 + 核心代码 + 参数设置 + 怎么改"。比赛现场先来这里定位，再进子模块看细节。

---

## 一、一条 SQL 从输入到执行的全流程

```
SQL 文本（客户端发来）
  ↓ parser（lex.l / yacc.y）：词法 + 语法分析
AST 语法树
  ↓ analyze：语义分析（查表/查列/类型检查/聚合解析）
Query 查询对象
  ↓ optimizer：计划生成（选索引 / 选连接 / 谓词下推 / 排序 / 聚合）
Plan 执行计划树
  ↓ portal.h：Plan → 执行器算子树
执行器（execution）：火山模型逐行执行
  ↓ 底层服务
transaction（事务/并发） ← system（元数据/DDL） ← recovery（日志/恢复）
      ↓
index（B+树索引） ← record（堆表） ← storage（缓冲池/磁盘） ← replacer（LRU）
      ↓
common（全局参数/上下文/公共结构）
```

**各模块按"底层 → 上层"一览：**

| 层 | 模块 | 一句话职责 |
| --- | --- | --- |
| 地基 | common | 全局参数(config.h)、执行上下文(Context)、公共数据结构、异常 |
| 存储 | storage | 磁盘文件 + 缓冲池（页缓存/换入换出） |
| 存储 | replacer | 缓冲池替换策略（LRU） |
| 存储 | record | 堆表文件：记录增删改查 + 顺序扫描 |
| 存储 | index | B+ 树索引：查找/插入/分裂/删除/合并/范围扫描 |
| 元数据 | system | 元数据(db.meta) + DDL 语句执行 |
| 事务 | transaction | 2PL 锁 + MVCC 快照隔离 + SSI 可串行化 + 事务生命周期 |
| 日志 | recovery | WAL 日志 + 崩溃恢复（analyze/redo/undo） |
| 前端 | parser | SQL 词法/语法分析（Flex+Bison）→ AST |
| 前端 | analyze | 语义分析：AST → Query |
| 前端 | optimizer | 查询优化 + 执行计划生成 |
| 执行 | execution | 执行引擎：所有算子 + QlManager |
| 测试 | test | 性能测试数据（TPC-C 风格 CSV） |

---

## 二、全部子模块 README 目录（13 个）

| 模块 | 路径 | 详细文档 |
| --- | --- | --- |
| analyze | `src/analyze/` | [analyze/README.md](analyze/README.md) |
| common | `src/common/` | [common/README.md](common/README.md) |
| execution | `src/execution/` | [execution/README.md](execution/README.md) |
| index | `src/index/` | [index/README.md](index/README.md) |
| optimizer | `src/optimizer/` | [optimizer/README.md](optimizer/README.md) |
| parser | `src/parser/` | [parser/README.md](parser/README.md) |
| record | `src/record/` | [record/README.md](record/README.md) |
| recovery | `src/recovery/` | [recovery/README.md](recovery/README.md) |
| replacer | `src/replacer/` | [replacer/README.md](replacer/README.md) |
| storage | `src/storage/` | [storage/README.md](storage/README.md) |
| system | `src/system/` | [system/README.md](system/README.md) |
| test | `src/test/` | [test/README.md](test/README.md) |
| transaction | `src/transaction/` | [transaction/README.md](transaction/README.md) |

---

## 三、src 根目录文件说明

| 文件 | 作用 | 说明 |
| --- | --- | --- |
| `rmdb.cpp` | **服务器主程序**：构建全局管理器、TCP 监听（端口 8765）、客户端线程、SQL 执行主循环、crash 命令、SIGINT 处理 | 全局对象都在这里 new；`Context` 的 `mvcc_mgr_/ssi_mgr_` 在这里挂载 |
| `portal.h` | **Portal**：把 Plan 转成算子树（convert_plan_executor），并分派执行 | 新算子要在这里注册 |
| `defs.h` | 基础类型：`ColType`（INT/FLOAT/STRING）、`Rid`（记录位置）、`RecScan`（扫描抽象） | 全系统共用 |
| `errors.h` | 业务异常类（表/库/列/索引/记录/文件不存在等） | 报错文案在这改 |
| `record_printer.h` | SELECT 结果表格化输出（列宽 16，超长截断） | 输出格式辅助 |
| `unit_test.cpp` | gtest 单元测试（缓冲池/LRU/磁盘/记录） | 构建 `unit_test` |
| `CMakeLists.txt` | 顶层构建：注册 13 个子模块，生成 `rmdb` / `unit_test` | 新增模块要在这里注册 |

---

## 四、比赛现场快速定位速查表（一页版）

| 想改什么 | 具体文件 |
| --- | --- |
| 缓冲池大小 / 页大小 / 日志开关 | `common/config.h` |
| 默认隔离级别 | `common/context.h` + `rmdb.cpp`（两处） |
| 服务器端口 / 死锁检测周期 | `rmdb.cpp` |
| 单条记录最大长度 | `record/rm_defs.h`（`RM_MAX_RECORD_SIZE`） |
| 新增 SQL 关键字/语法 | `parser/lex.l` + `parser/yacc.y` + `parser/ast.h` |
| 列/表校验、类型兼容 | `analyze/analyze.cpp`（`check_column` / `check_clause`） |
| 聚合函数解析 | `analyze/analyze.cpp` + `execution/aggregator.h` |
| 走不走索引（最左匹配） | `optimizer/planner.cpp`（`get_index_cols`） |
| 连接方式（NLJ/INLJ/SMJ） | `optimizer/planner.cpp`（`make_one_rel` / `check_index_join`）+ `planner.h` 开关 |
| 排序 / LIMIT | `execution/execution_sort.h` / `executor_multi_sort.h` / `executor_limit.h` |
| 聚合实现 | `execution/aggregator.h` / `executor_aggregate_v2.h` |
| SELECT 输出格式（INT/FLOAT/STRING） | `execution/execution_manager.cpp`（`select_from`） |
| EXPLAIN 输出 | `execution/execution_manager.cpp`（`format_plan_recursive`） |
| B+ 树键比较规则 | `index/ix_index_handle.h`（`ix_compare`） |
| B+ 树节点容量 | `common/config.h`（`PAGE_SIZE`）+ `index/ix_manager.h`（btree_order 公式） |
| 唯一性约束 | `index/ix_index_handle.cpp`（`insert_entry` 返回 IX_NO_PAGE）+ 各写执行器 |
| 2PL 锁 / wait-die | `transaction/concurrency/lock_manager.cpp` |
| MVCC 快照隔离 | `transaction/mvcc_manager.h` |
| SSI 可串行化 | `transaction/ssi_manager.h` |
| 事务提交/回滚 | `transaction/transaction_manager.cpp` |
| 崩溃恢复 | `recovery/log_recovery.cpp` |
| 静态检查点 | `execution/execution_manager.cpp`（T_StaticCheckpoint）+ `recovery/` |
| 元数据 / DDL | `system/sm_manager.cpp` |
| 缓冲池替换策略 | `replacer/lru_replacer.cpp` |
| 页/缓冲池实现 | `storage/buffer_pool_manager.cpp`、`disk_manager.cpp` |
| 测试数据 | `test/performance_test/table_data/` |

---

## 五、每份 README 的统一"傻瓜式"结构

每份子模块 README 都包含：
1. **模块定位 + 在系统中的位置**（数据流 / 依赖关系）；
2. **文件清单**（每个文件一句话作用）；
3. **核心数据结构逐个字段讲解**（带注释的代码）；
4. **核心函数逐个讲解**（带真实代码片段 + 行内注释）；
5. **参数设置表**（默认值、含义、怎么调）；
6. **傻瓜式修改指南**（"想改 X → 打开文件 Y → 找到函数 Z → 改成这样"）；
7. **常见问题排查表**（现象 → 排查路径）。

---

*生成日期：2026-08-13。本总目录索引 src 下全部 13 个子模块的 README。*
