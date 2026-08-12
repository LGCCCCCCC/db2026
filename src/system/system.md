# system/ 系统目录管理层（SmManager）注释文档

> 2026 备赛注释工程：本目录文件已补充函数级注释（仅增加，未改动任何代码）。
> 模块职责：系统目录（System Catalog）管理。维护数据库元数据（表 / 索引 / 列），
> 提供建库删库、建表删表、建索引删索引等 DDL 接口，供 planner / 执行器 / 恢复模块使用。
> 每个数据库 = 同名文件夹（.rm 数据文件 + .ix 索引文件 + meta 目录信息文件）。

## 文件清单

| 文件 | 作用 |
|---|---|
| sm.h | 汇总头：聚合引用 sm_manager.h / sm_meta.h / sm_defs.h（上层统一 include 入口） |
| sm_defs.h | 系统目录管理公共定义（include defs.h 并声明目录文件命名常量等） |
| sm_meta.h | 元数据结构：ColMeta（列）、IndexMeta（索引）、TabMeta（表）、DbMeta（库），含全套流序列化操作符 |
| sm_manager.h | SmManager 声明：元数据容器（db_ / fhs_ / ihs_）、DDL 接口、崩溃恢复索引重建 |
| sm_manager.cpp | SmManager 实现：库生命周期、表/索引 DDL、show/desc、崩溃后索引全量重建 |

## 核心函数索引

### sm_meta.h（元数据结构）
- `ColMeta`：列元数据 —— 成员（tab_name/name/type/len/offset/index）、`operator<<` / `operator>>`（空格分隔序列化/反序列化）
- `IndexMeta`：索引元数据 —— 成员（tab_name/col_tot_len/col_num/cols）、`operator<<` / `operator>>`（多行序列化）
- `TabMeta`：表元数据 —— 默认/拷贝构造、`is_col`（列存在判定）、`is_index`（索引存在判定，按列名顺序匹配）、
  `get_index_meta`（按列名集合取索引迭代器，未命中抛 IndexNotFoundError）、`get_col`（按列名取列迭代器）、
  `operator<<` / `operator>>`（表 + 列 + 索引多行序列化）
- `DbMeta`：数据库元数据 —— `is_table`（表存在判定）、`SetTabMeta`（覆盖/插入表元数据）、
  `get_table`（按表名取元数据，未命中抛 TableNotFoundError）、`operator<<` / `operator>>`（库级序列化）

### sm_manager.h / sm_manager.cpp（SmManager）
- 构造（注入四个管理器引用）与访问器（get_bpm / get_rm_manager / get_ix_manager / get_disk_manager）
- `flush_all_pages`：全量刷盘（数据页/索引页 → 文件头 → 元数据，SIGKILL 不留下中间态）
- `is_dir`：路径是否为文件夹；`create_db`：建目录 + 空元数据 + 日志 + 干净关闭标记；
  `drop_db`：递归删除目录；`open_db`：加载元数据 → 打开表/索引文件 → 崩溃检测（marker 缺失）→
  修正文件头 → 重建索引 → 打开日志；`close_db`：刷盘 → 关句柄 → 截断日志 → 写 marker
- `flush_meta`：DbMeta 序列化写入 meta 文件
- `show_tables`：Wire 路径 META→ROW*→RESULT_END / 文本路径 RecordPrinter 双实现；
  `desc_table`：Field/Type/Index 表格；`show_index`：索引列表（output.txt + 客户端缓冲）
- `create_table`：列偏移连续分配 → 创建记录文件 → 登记元数据；`drop_table`：删索引 → 关/删数据文件 → 移除元数据
- `create_index`：查重/清残留文件 → 建索引文件 → 全表扫描逐行插 B+ 树（唯一性校验，重复即回滚删文件）→ 更新元数据；
  `drop_index`（两个重载：按列名集合 / 按列元数据集合委托）
- `rebuild_indexes_after_crash`：崩溃恢复专用 —— 丢弃可能半落盘的旧索引树，全表扫描批量收集
  (key,rid) + bulk_load 自底向上建树（O(N) 替代逐条插入的 O(N log N)，千万级行秒级完成）

## 关键设计说明

- **元数据持久化**：ColMeta/IndexMeta/TabMeta/DbMeta 逐层重载 `operator<< / >>`，以空格/换行分隔的
  纯文本格式写入 DB_META_NAME；open_db 用同一组操作符读回，保证加载与存储格式严格对称。
- **干净关闭标记（DB_CLEAN_SHUTDOWN_MARKER）**：正常 close_db 写标记；open_db 发现标记缺失判定上次
  进程崩溃，触发 `rebuild_indexes_after_crash` —— 数据页是崩溃后最可靠的事实来源，索引因此与数据一致。
- **刷盘顺序**：数据/索引页先落盘（含 WAL-before-page 屏障），再刷文件头（避免文件头指向未初始化页），
  最后刷元数据，确保任意时刻 SIGKILL 不留下不一致中间态。
- **索引唯一性**：create_index 逐行 insert_entry，返回 IX_NO_PAGE 即重复键，回滚（关句柄 + 删文件）抛异常。
