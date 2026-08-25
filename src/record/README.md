# record 模块 README（堆表记录管理）—— 傻瓜式详解版

> 本模块实现**表数据文件（堆文件）**的底层：页面布局、Bitmap 空闲槽、记录的增删改查、全表顺序扫描。
> 执行器（SeqScan / Insert / Delete / Update）直接调这里的 `RmFileHandle`。**想理解"一行数据在磁盘上长什么样"，先看这里。**

---

## 一、本模块在系统中的位置

```
execution（各执行器）→ system（建表/删表）
      ↓
record 模块
  ├── RmManager       —— 表文件的创建/删除/打开/关闭
  ├── RmFileHandle    —— 单条记录 CRUD（插入/删除/更新/查找）
  ├── RmScan          —— 全表顺序扫描
  └── Bitmap          —— 页内槽位占用位图
      ↓
storage（缓冲池/磁盘）+ common/config.h（PAGE_SIZE）
```

---

## 二、文件清单

| 文件 | 作用 |
| --- | --- |
| `rm_defs.h` | 核心数据结构：`RmFileHdr`（文件头）、`RmPageHdr`（页头）、`RmRecord`（记录）、`TupleMeta`、常量与页面布局。 |
| `rm_file_handle.h` | `RmFileHandle` 与 `RmPageHandle` 声明。 |
| `rm_file_handle.cpp` | 记录 CRUD 与页面分配/释放实现。 |
| `rm_manager.h` | `RmManager`：表文件级管理（建/删/开/关）。 |
| `rm_scan.h` / `rm_scan.cpp` | `RmScan`：全表扫描迭代器。 |
| `bitmap.h` | `Bitmap`：位图工具（1=槽占用，0=空闲）。 |
| `rm.h` | 汇总头文件。 |
| `CMakeLists.txt` | 编译成静态库 `record` 与动态库 `records`。 |

---

## 三、页面布局（先建立整体概念）

```
表数据文件（如 student）：
┌──────────┬──────────┬──────────┬──────────┬──────────┐
│ 第0页     │ 第1页     │ 第2页     │ ...       │ 第n页     │
│ RmFileHdr│ 数据页    │ 数据页    │           │ 数据页    │
└──────────┴──────────┴──────────┴──────────┴──────────┘

每个数据页内部：
┌──────────────────────────────────────────────────┐
│ 前4字节: LSN（Page::OFFSET_LSN，WAL 用）            │
├──────────────────────────────────────────────────┤
│ RmPageHdr（next_free_page_no, num_records）        │  ← 从 data+OFFSET_PAGE_HDR 开始
├──────────────────────────────────────────────────┤
│ bitmap（占用位图，长度 bitmap_size）                │
├──────────────────────────────────────────────────┤
│ slots（记录区，每个 slot = record_size 字节）       │
└──────────────────────────────────────────────────┘
```

**常量（rm_defs.h）**：
- `RM_NO_PAGE = -1`：无空闲页标记。
- `RM_FILE_HDR_PAGE = 0`：文件头页。
- `RM_FIRST_RECORD_PAGE = 1`：第一个数据页。
- `RM_MAX_RECORD_SIZE = 512`：**单条记录最大字节数**。建表时整行长度（所有列 len 之和）超过它 → `create_file` 抛 `InvalidRecordSizeError`。

---

## 四、核心数据结构（rm_defs.h）

### 4.1 RmFileHdr（文件头，写在磁盘第 0 页）

```cpp
struct RmFileHdr {
    int record_size;           // 每条记录大小（定长，建表后不变）
    int num_pages;             // 已分配的页面数（初始 1）
    int num_records_per_page;  // 每页最多能存多少条记录
    int first_free_page_no;    // 当前第一个有空位的页（初始 -1）
    int bitmap_size;           // 每页 bitmap 字节数
};
```

### 4.2 RmPageHdr（页头）

```cpp
struct RmPageHdr {
    int next_free_page_no;   // 页满后指向下一个有空位的页（初始 -1）
    int num_records;         // 当前页已存记录数（初始 0）
};
```

### 4.3 RmRecord（记录）

```cpp
struct RmRecord {
    char* data;           // 记录数据
    int   size;           // 记录大小
    bool  allocated_;     // 是否已分配 data
    // 构造：RmRecord(size) 分配；RmRecord(size, data) 拷贝；Deserialize 从字节流还原
    void Deserialize(const char* data_) {
        size = *(const int*)data_;           // 前 4 字节是 size
        data = new char[size];
        memcpy(data, data_ + sizeof(int), size);
    }
};
```

### 4.4 TupleMeta

```cpp
struct TupleMeta {
    timestamp_t ts_;         // 时间戳（MVCC 用）
    bool is_deleted_;        // 是否已删除标记（MVCC 用）
};
```

---

## 五、RmManager（rm_manager.h）—— 表文件级管理

```cpp
class RmManager {
    DiskManager *disk_manager_;
    BufferPoolManager *buffer_pool_manager_;

    // 创建表文件并初始化文件头
    void create_file(const std::string& filename, int record_size) {
        if (record_size < 1 || record_size > RM_MAX_RECORD_SIZE)
            throw InvalidRecordSizeError(record_size);
        disk_manager_->create_file(filename);
        int fd = disk_manager_->open_file(filename);
        RmFileHdr file_hdr{};
        file_hdr.record_size = record_size;
        file_hdr.num_pages = 1;
        file_hdr.first_free_page_no = RM_NO_PAGE;
        // ⭐ 每页记录数公式（保证 页头+bitmap+记录 ≤ PAGE_SIZE）：
        file_hdr.num_records_per_page =
            (BITMAP_WIDTH * (PAGE_SIZE - 1 - (int)sizeof(RmFileHdr)) + 1) / (1 + record_size * BITMAP_WIDTH);
        file_hdr.bitmap_size = (file_hdr.num_records_per_page + BITMAP_WIDTH - 1) / BITMAP_WIDTH;
        disk_manager_->write_page(fd, RM_FILE_HDR_PAGE, (char*)&file_hdr, sizeof(file_hdr));  // 直接写盘，不经缓冲池
        disk_manager_->close_file(fd);
    }

    std::unique_ptr<RmFileHandle> open_file(const std::string& filename);   // 打开并返回句柄
    void close_file(const RmFileHandle* file_handle);   // 写回文件头 + flush_all_pages + close
    void destroy_file(const std::string& filename);     // 删除文件
};
```

> 📌 建表行超长（> 512 字节）就在这里报错。比赛若需要更长行，改 `RM_MAX_RECORD_SIZE`（record/rm_defs.h），同时该公式会自动算出每页记录数。

---

## 六、RmPageHandle / RmFileHandle（rm_file_handle.h）

### 6.1 RmPageHandle —— 页面句柄（把一页拆成 页头/bitmap/slots）

```cpp
struct RmPageHandle {
    const RmFileHdr *file_hdr;   // 文件头
    Page *page;                  // 缓冲池里的页
    RmPageHdr *page_hdr;         // → data + OFFSET_PAGE_HDR
    char *bitmap;                // → 页头之后
    char *slots;                 // → bitmap 之后
    char* get_slot(int slot_no) const { return slots + slot_no * file_hdr->record_size; }
};
```

### 6.2 RmFileHandle —— 单条记录 CRUD（rm_file_handle.cpp）

| 函数 | 核心逻辑 | 注意 |
| --- | --- | --- |
| `get_record(rid, ctx)` | `fetch_page_handle` 取页 → Bitmap 判断槽有效（无效**先 unpin 再抛** `RecordNotFoundError`）→ 拷贝记录 | ⭐ 抛异常前必须 unpin，否则大数据量 pin 泄漏导致缓冲池耗尽崩溃 |
| `insert_record(buf, ctx)` | `create_page_handle()` 拿有空位的页 → `Bitmap::first_bit(false,...)` 找空闲槽 → memcpy → 置位、num_records++ → 页满则更新 `first_free_page_no` → 标脏 unpin | 返回新记录 Rid |
| `insert_record(rid, buf)` | 指定槽位插入（MVCC/回滚恢复用），槽已占用直接返回 | 不移动数据 |
| `delete_record(rid, ctx)` | 取页 → 若删除前页是满的 → 删除后调 `release_page_handle` 把页挂回空闲链 | 返回前 unpin |
| `update_record(rid, buf, ctx)` | 槽有效则 memcpy 新数据 | 标脏 unpin |
| `fetch_page_handle(page_no)` | 校验页号（越界抛 `PageNotExistError`）→ `bpm->fetch_page`（nullptr 抛 `InternalError`）→ 构造句柄 | ⭐ 处理 nullptr 防崩溃 |
| `create_new_page_handle()` | `bpm->new_page` 分配新页 → 初始化页头/bitmap → `num_pages++`、`first_free_page_no` 指向新页 | 新页也要记得外面 unpin |
| `create_page_handle()` | 有 `first_free_page_no` 就用它，否则 `create_new_page_handle` | **插入的页分配入口** |
| `release_page_handle(page)` | 页从满变未满时：`page_hdr->next_free_page_no = file_hdr.first_free_page_no; file_hdr.first_free_page_no = 本页号` | 头插法维护空闲链 |

**并发**：`RmFileHandle` 有 `mutable std::mutex latch_`，所有 CRUD 都 `std::lock_guard` 加锁。

---

## 七、Bitmap（bitmap.h）—— 槽位占用管理

```cpp
static constexpr int BITMAP_WIDTH = 8;
static constexpr unsigned BITMAP_HIGHEST_BIT = 0x80u;   // 高位在前

class Bitmap {
    static void init(char *bm, int size);               // 全部置 0
    static void set(char *bm, int pos);                 // pos 位置 1
    static void reset(char *bm, int pos);               // pos 位置 0
    static bool is_set(const char *bm, int pos);        // 判断 pos 位
    static int  next_bit(bool bit, const char *bm, int max_n, int curr);  // 找下一个为 bit 的位
    static int  first_bit(bool bit, const char *bm, int max_n);           // 找第一个为 bit 的位
};
```

---

## 八、RmScan（rm_scan.cpp）—— 全表顺序扫描

```cpp
RmScan::RmScan(const RmFileHandle *file_handle) {
    rid_.page_no = RM_FIRST_RECORD_PAGE;   // 从第 1 页开始
    rid_.slot_no = -1;
    next();                                // 找第一条有效记录
}

void RmScan::next() {
    while (rid_.page_no < file_handle_->file_hdr_.num_pages) {
        RmPageHandle page_handle = file_handle_->fetch_page_handle(rid_.page_no);
        rid_.slot_no = Bitmap::next_bit(true, page_handle.bitmap,
                                        file_handle_->file_hdr_.num_records_per_page, rid_.slot_no);
        file_handle_->buffer_pool_manager_->unpin_page(PageId{file_handle_->fd_, rid_.page_no}, false);
        if (rid_.slot_no < file_handle_->file_hdr_.num_records_per_page) return;  // 找到占用槽
        rid_.page_no++;                    // 当前页扫完 → 下一页
        rid_.slot_no = -1;
    }
}
bool RmScan::is_end() const { return rid_.page_no >= file_handle_->file_hdr_.num_pages; }
```

---

## 九、参数设置

| 参数 | 位置 | 说明 |
| --- | --- | --- |
| `RM_MAX_RECORD_SIZE = 512` | `rm_defs.h` | 单条记录上限，建表超长报错 |
| 每页记录数公式 | `rm_manager.h create_file` | 由 `PAGE_SIZE` 与 `record_size` 自动算 |
| `RM_FIRST_RECORD_PAGE = 1` | `rm_defs.h` | 数据从第 1 页开始 |

---

## 十、傻瓜式修改指南

### 10.1 允许更长的记录（例如 1KB）

改 `record/rm_defs.h`：
```cpp
constexpr int RM_MAX_RECORD_SIZE = 1024;
```
建表行总长 ≤ 1024 即可。⚠️ 超过 `PAGE_SIZE` 的 1/2 时每页只能放 1~2 条，性能会差。

### 10.2 想让"删除"不释放槽位（墓碑式删除，比赛调优）

`delete_record` 现在会清 bitmap 并可能挂回空闲链。想保留槽位（避免页重组）可以：
- 只把 bitmap 置 0 但**不调 `release_page_handle`**（让该页不再出现在空闲链，新插入走新页）；
- 代价：空间利用率下降。一般不建议，除非题目明确要求。

### 10.3 增加"统计记录数"的快速接口

可以在 `RmFileHandle` 加一个 `int count_records()`：遍历 `num_pages`，累加每个页 `page_hdr->num_records`（注意 fetch 后 unpin）。

---

## 十一、常见问题排查

| 现象 | 排查路径 |
| --- | --- |
| 建表报 `Invalid record size` | 行总长 > `RM_MAX_RECORD_SIZE`，见 10.1 |
| 大数据量下 server 崩溃（buffer pool exhausted） | 检查 `get_record`/`fetch_page_handle` 等所有路径是否都正确 unpin（代码已修复，别改坏） |
| 删除后记录还在 | 检查 `delete_record` 的 bitmap 置位与 `release_page_handle` |
| 扫描漏记录/多记录 | 检查 `Bitmap::next_bit` 的区间与 `RmScan::next` 的页推进逻辑 |
| 文件头没更新 | `close_file` 会写回文件头；中间崩溃则文件头可能旧，靠 `flush_file_hdr` 及时写 |
