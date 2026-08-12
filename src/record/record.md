# record/ 记录管理层

> 2026 备赛注释工程：本目录所有文件均已补充函数级注释（仅增加，未改动任何代码）。

## 模块职责

管理表数据文件（.rm）的创建/打开/删除以及页级记录 CRUD：
- **文件生命周期**：RmManager 负责数据文件的 create/open/close/destroy 与文件头初始化
- **页级操作**：RmFileHandle 提供 get/insert/delete/update 单记录操作与高效全表扫描
- **记录载体**：RmRecord（定长字节流 + size）、Rid（页号+槽号）、TupleMeta（MVCC 元数据）
- **槽位管理**：Bitmap 位图标记页内槽位占用，页头维护空闲页链（first_free_page_no）加速分配

## 文件清单与作用

| 文件 | 行数 | 作用 |
|---|---|---|
| rm.h | 23 | 记录层汇总头：统一 include rm_scan/rm_manager/rm_defs |
| rm_defs.h | 151 | 公共定义：RmRecord / Rid / TupleMeta / RmFileHdr / RmPageHdr 及页号常量 |
| bitmap.h | 72 | 位图工具：init/set/reset/is_set、next_bit/first_bit（找空闲/占用槽） |
| rm_manager.h | 95 | 记录管理器：数据文件 create/destroy/open/close |
| rm_file_handle.h | 187 | 页级句柄：RmPageHandle 页封装 + RmFileHandle CRUD 与待发布插入登记 |
| rm_file_handle.cpp | 448 | CRUD 实现：insert 空闲链遍历（can_reuse 过滤）、delete 摘链、unlink_free_page 等 |
| rm_scan.h | 41 | 全表扫描迭代器声明（RecScan 接口） |
| rm_scan.cpp | 86 | 扫描实现：逐页位图找下一个有效槽位 |

## 核心类/函数索引

### rm_defs.h
- `RmRecord`：默认/拷贝/移动构造与赋值（移动为 O(1) 指针偷窃，供 MVCC 版本链搬移）、`RmRecord(size)` / `RmRecord(size, data)`、`SetData`、`Deserialize`（首 4 字节 size）、析构
- `TupleMeta`：`operator==`/`operator!=`（时间戳 + 删除标记判等）
- `RmFileHdr` / `RmPageHdr`：文件头与页头布局

### bitmap.h
- `init`（清 0）、`set`/`reset`（位置位/复位）、`is_set`（查位）
- `next_bit(bit, bm, max_n, curr)`：从 curr+1 起找下一个 0/1 位；`first_bit`：从头找第一个
- 私有：`get_bucket`（字节下标）、`get_bit`（字节内掩码，高位在前）

### rm_manager.h
- `create_file(filename, record_size)`：写文件头（计算 num_records_per_page 与 bitmap_size）到 0 页
- `destroy_file` / `open_file`（返回 RmFileHandle）/ `close_file`（写回文件头 + flush_all_pages）

### rm_file_handle.h / .cpp
- `get_record(rid, ctx)`：共享锁内 fetch 页 + bitmap 校验 + memcpy（异常前 unpin 防泄漏）
- `insert_record(buf, ctx, can_reuse, defer_visibility, keep_pinned)`：沿空闲页链找可复用槽（can_reuse 过滤 MVCC 版本链阻塞槽），页满摘链，否则新建页；defer_visibility 登记「待发布插入」
- `insert_record(rid, buf)`：指定位置插入（页满摘链维护"链中页必有空闲槽"不变量）
- `delete_record` / `update_record`：bitmap 复位/覆盖 + 页满变未满时 release_page_handle 回链
- `publish_insert(rid)`：发布待发布插入，使其对外可见
- `scan_records(fn)`：全表扫描，每页仅 fetch/unpin 一次（重建索引关键加速）
- `rebuild_file_hdr_from_disk`：崩溃恢复专用，以磁盘实际大小修正 num_pages
- `create_new_page_handle` / `fetch_page_handle` / `create_page_handle` / `release_page_handle` / `unlink_free_page`：页分配与空闲链维护

### rm_scan.h / .cpp
- `RmScan::RmScan`（定位首个有效记录）、`next`（共享锁内逐页位图推进）、`is_end`、`rid`

## 关键设计说明

- **写者优先共享锁**：RmFileHandle 读路径（get_record/is_record/get_file_hdr/RmScan）持共享锁并行，写路径持排他锁；锁序 `RM.latch_ → version_shard_latch → latch_` 与 MVCC 层保持一致。
- **待发布插入**：物理行写入 slot 后、MVCC 版本链建立前登记 pending_inserts_，期间对外不可见，杜绝并发扫描把未提交插入当已提交数据读出（脏读）。
- **MVCC 延迟槽位回收**：insert 通过 can_reuse（MvccManager::is_rid_reusable）跳过"物理空闲但版本链仍被活跃快照需要"的槽位，只跳过不摘链，水位推进后空间可复用。
- **空闲链防环**：页满必须摘链、unlink_free_page 带步数上限，防止"页满留链 → 删除后回链 → 链成环 → 遍历死循环"（32 客户端冻结根因）。
- **WAL-before-page**：insert/delete/update 支持 keep_pinned，由调用方在 WAL 日志追加 + set_page_lsn 后显式 unpin，关闭"物理写已落盘但日志仍在内存缓冲"的驱逐窗口。
