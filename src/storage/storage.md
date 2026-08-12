# storage/ 存储层

> 2026 备赛注释工程：本目录所有文件均已补充函数级注释（仅增加，未改动任何代码）。

## 模块职责

实现内存页缓存（BufferPoolManager）与底层磁盘 I/O（DiskManager），是全系统的存储底座：
- **页帧模型**：`Page` 是缓冲池与磁盘之间的统一数据块单位（PAGE_SIZE 字节 + 页级 latch + pin 计数 + 脏标记）
- **缓冲池**：页表映射 PageId→帧、LRU 驱逐、WAL 先行刷盘；B2-1 用 64 分片页表 + per-frame 锁消除整池锁热点
- **磁盘管理**：页读写（pread/pwrite）、页号分配、文件/目录生命周期、WAL 日志读写与 fdatasync 稳定化

## 文件清单与作用

| 文件 | 行数 | 作用 |
|---|---|---|
| page.h | 117 | `PageId`（fd+页号）、`Page`（数据区+页级 latch+pin+dirty）、页首 LSN 槽（B2-2）、PageIdHash |
| buffer_pool_manager.h | 169 | 缓冲池声明：分片页表 PageTableShard、free_list/slow_path 锁、per-frame 锁、锁序设计说明（B2-1） |
| buffer_pool_manager.cpp | 429 | 缓冲池实现：fetch/unpin/flush/set_page_lsn/new/delete/flush_all 全流程 + 分片路由辅助 |
| disk_manager.h | 139 | 磁盘管理器声明：页读写/页分配/目录与文件操作/日志读写/同步与截断 |
| disk_manager.cpp | 339 | 磁盘管理器实现：pread/pwrite 原子定位、稀疏文件补零、fdatasync 稳定化 |

## 核心类/函数索引

### page.h
- `PageId`：`operator==`/`operator<`（判等与排序）、`toString`（调试串）、`Get()`（64 位编码）
- `Page`：构造（清零 data_）、`get_page_id`/`get_data`/`is_dirty`、`get_page_lsn`/`set_page_lsn`（页首 8 字节 WAL LSN）、`r_latch`/`r_unlatch`/`w_latch`/`w_unlatch`（页级共享/排他锁）

### buffer_pool_manager.h / .cpp
- `fetch_page(PageId)`：命中即 pin；未命中经 victim 驱逐加载（快路径 shard 锁 + 慢路径 load 锁 double-check）
- `unpin_page(PageId, is_dirty)`：pin 减一，归零入 replacer 并标记脏
- `flush_page(PageId)`：立即写盘（WAL 先行按页 LSN 刷日志段）
- `set_page_lsn(PageId, lsn)`：写路径登记页 LSN（B2-2）
- `new_page` / `delete_page`：slow_path 串行化下的页分配/回收
- `flush_all_pages(fd)`：逐分片收集脏页候选，按最大页 LSN 批量刷盘
- 私有辅助：`page_table_shard_for`/`page_table_for`/`page_table_latch_for`/`page_load_latch_for`（分片路由）、`find_victim_page`（free_list→replacer）

### disk_manager.h / .cpp
- `write_page`/`read_page`：pread/pwrite 原子定位，read 对文件末尾之后的页按稀疏语义补零
- `allocate_page`/`deallocate_page`：页号游标自增（页号不复用，释放为空操作）
- `is_dir`/`create_dir`/`destroy_dir`、`is_file`/`create_file`/`destroy_file`/`open_file`/`close_file`/`get_file_size`/`get_file_name`/`get_file_fd`：目录与文件生命周期
- `read_log`/`write_log`/`sync_log`（fdatasync 稳定化）/`truncate_log`（正常关闭截断 WAL）
- `get_log_file_size`/`get_log_file_size64`（int64 版防 2GB 溢出）、`set_fd2pageno`/`get_fd2pageno`（页分配游标）

## 关键设计说明

- **B2-1 去整池锁**：64 分片页表（`hash(PageId)%64`）各自独立互斥，帧元数据由 per-frame 锁保护；未命中加载由 per-shard load 锁串行化。锁序恒为 `shard latch → frame latch`，杜绝反向锁序死锁（TSan 曾报 lock-order-inversion）。
- **WAL 先行（B2-2）**：页首 8 字节存该页最近一次修改的 WAL LSN；任何脏页写盘前 `flush_log_to_disk_until(page_lsn)` 只刷该页对应日志段，消除整缓冲 flush 热点。
- **崩溃恢复自愈**：read_page 对"文件头声称存在但未落盘"的页返回全零页，redo 按 bitmap 全空判断空闲并重新插入，避免已提交行永久丢失。
