# storage 模块 README（磁盘与缓冲池管理）—— 傻瓜式详解版

> 这是数据库的**最底层**：`DiskManager` 直接读写磁盘文件，`BufferPoolManager` 在内存里缓存页。
> **所有模块的"读一页 / 写一页 / 分配新页"都经过这里**。改这里的代码影响全局，务必小心。

---

## 一、本模块在系统中的位置

```
record（堆表）、index（B+树）、recovery（日志）… 所有需要页的地方
      ↓ fetch_page / new_page / unpin_page / flush_page / read_page / write_page
storage 模块
  ├── DiskManager        —— 真正的磁盘 I/O（open/read/write/lseek）
  ├── BufferPoolManager  —— 内存页缓存 + LRU 换入换出
  └── Page / PageId      —— 内存页对象与页标识
      ↓ 依赖
replacer（LRU 策略）+ common/config.h（PAGE_SIZE、BUFFER_POOL_SIZE）
```

---

## 二、文件清单

| 文件 | 作用 |
| --- | --- |
| `page.h` | `PageId`（页 ID）与 `Page`（内存页：4KB 数据 + 脏标记 + pin 计数 + LSN）。 |
| `disk_manager.h` | `DiskManager` 声明：文件/目录操作、页读写、页号分配、日志读写。 |
| `disk_manager.cpp` | `DiskManager` 实现（POSIX API）。 |
| `buffer_pool_manager.h` | `BufferPoolManager` 声明：帧表、空闲帧链表、替换器、页表。 |
| `buffer_pool_manager.cpp` | 缓冲池核心：`fetch/unpin/flush/new/delete/flush_all_pages`。 |
| `CMakeLists.txt` | 编译成静态库 `storage`（含 lru_replacer.cpp）。 |

---

## 三、Page 与 PageId（page.h）

### 3.1 PageId

```cpp
struct PageId {
    int fd;                       // 文件描述符（定位是哪个文件）
    page_id_t page_no = INVALID_PAGE_ID;   // 页号
    // 支持 ==、<、toString、Get()（合并成 int64 便于做 hash key）
};
struct PageIdHash { size_t operator()(const PageId &x) const { return (x.fd << 16) | x.page_no; } };
```

### 3.2 Page

```cpp
class Page {
    PageId id_;                    // 本页标识
    char data_[PAGE_SIZE] = {};    // 页数据（4KB）
    bool is_dirty_ = false;        // 脏标记（true = 内存改过，需要写回磁盘）
    int  pin_count_ = 0;           // 固定计数（>0 = 正在被使用，不能被淘汰）

    static constexpr size_t OFFSET_LSN = 0;       // 页数据第 0~3 字节存 LSN（WAL 用）
    static constexpr size_t OFFSET_PAGE_HDR = 4;  // 页数据前 4 字节之后才开始放业务页头
    lsn_t get_page_lsn();          // 读页头 LSN
    void  set_page_lsn(lsn_t l);   // 写页头 LSN
};
```

> ⚠️ 注意 `OFFSET_PAGE_HDR = 4`：record 模块的 `RmPageHdr` 是放在 `page->get_data() + OFFSET_PAGE_HDR` 位置的（前 4 字节留给 LSN）。

---

## 四、DiskManager（disk_manager.cpp）

### 4.1 核心成员

```cpp
std::unordered_map<std::string, int> path2fd_;    // 路径 → fd（打开文件表）
std::unordered_map<int, std::string> fd2path_;    // fd → 路径
int log_fd_ = -1;                                 // 日志文件 fd（-1 = 未打开）
std::atomic<page_id_t> fd2pageno_[MAX_FD]{};      // 每个文件已分配的页数
static constexpr int MAX_FD = 8192;               // 最大打开文件数
```

### 4.2 关键方法（带代码）

```cpp
// 写一页：lseek 到 page_no*PAGE_SIZE 再 write
void DiskManager::write_page(int fd, page_id_t page_no, const char *offset, int num_bytes) {
    off_t file_offset = static_cast<off_t>(page_no) * PAGE_SIZE;
    if (lseek(fd, file_offset, SEEK_SET) == -1) throw UnixError();
    ssize_t bytes_written = write(fd, offset, num_bytes);
    if (bytes_written != num_bytes) throw InternalError("DiskManager::write_page Error");
}
// read_page 完全对称，用 read()。

// 分配新页号：简单自增
page_id_t DiskManager::allocate_page(int fd) { return fd2pageno_[fd]++; }

// 创建文件（不允许重复创建）
void DiskManager::create_file(const std::string &path) {
    if (is_file(path)) throw FileExistsError(path);
    int fd = open(path.c_str(), O_CREAT | O_EXCL, S_IRUSR | S_IWUSR);
    if (fd == -1) throw UnixError();
    close(fd);
}

// 打开文件（维护 path2fd_ / fd2path_，重复打开返回已有 fd）
int DiskManager::open_file(const std::string &path) {
    if (path2fd_.count(path) != 0) return path2fd_[path];
    int fd = open(path.c_str(), O_RDWR);
    if (fd == -1) throw FileNotFoundError(path);
    path2fd_[path] = fd; fd2path_[fd] = path;
    return fd;
}

// 删除文件（已打开的文件不能删）
void DiskManager::destroy_file(const std::string &path) {
    if (!is_file(path)) throw FileNotFoundError(path);
    if (path2fd_.count(path) != 0) throw FileNotClosedError(path);
    if (unlink(path.c_str()) != 0) throw UnixError();
}

// 日志读写（恢复用）：read_log 支持从指定 offset 读
int DiskManager::read_log(char *log_data, int size, int offset) {
    if (log_fd_ == -1) log_fd_ = open_file(LOG_FILE_NAME);
    int file_size = get_file_size(LOG_FILE_NAME);
    if (offset > file_size) return -1;
    size = std::min(size, file_size - offset);
    if (size == 0) return 0;
    lseek(log_fd_, offset, SEEK_SET);
    ssize_t bytes_read = read(log_fd_, log_data, size);
    assert(bytes_read == size);
    return bytes_read;
}
void DiskManager::write_log(char *log_data, int size) {
    if (log_fd_ == -1) log_fd_ = open_file(LOG_FILE_NAME);
    lseek(log_fd_, 0, SEEK_END);                 // 追加写
    ssize_t bytes_write = write(log_fd_, log_data, size);
    if (bytes_write != size) throw UnixError();
}
```

> 📌 `create_dir / destroy_dir / is_dir`：用 `system("mkdir ...")` / `system("rm -r ...")`，**创建/删除数据库目录**就靠它（SmManager 调用）。

---

## 五、BufferPoolManager（buffer_pool_manager.cpp）—— 本模块核心

### 5.1 成员与构造

```cpp
class BufferPoolManager {
    size_t pool_size_;                       // 帧数（= BUFFER_POOL_SIZE）
    Page *pages_;                            // Page 数组（内存里的一块连续空间）
    std::unordered_map<PageId, frame_id_t, PageIdHash> page_table_;  // PageId → 帧号
    std::list<frame_id_t> free_list_;        // 空闲帧链表
    DiskManager *disk_manager_;
    Replacer *replacer_;                     // LRU 替换器
    std::mutex latch_;                       // 全局互斥锁（所有方法都加锁）
};
// 构造：new Page[pool_size_]；创建 LRUReplacer；把 0..pool_size-1 全部放进 free_list_
```

### 5.2 fetch_page —— 取页（命中返回，未命中从磁盘载入）

```cpp
Page* BufferPoolManager::fetch_page(PageId page_id) {
    std::scoped_lock lock{latch_};

    auto it = page_table_.find(page_id);
    if (it != page_table_.end()) {                 // 1. 页在缓冲池 → pin++ 直接返回
        Page* page = &pages_[it->second];
        page->pin_count_++;
        replacer_->pin(it->second);
        return page;
    }

    frame_id_t frame_id;
    if (!find_victim_page(&frame_id)) return nullptr;   // 2. 没有可淘汰帧 → 返回 nullptr（上层必须处理！）

    Page* page = &pages_[frame_id];
    update_page(page, page_id, frame_id);          // 3. 若是脏页先写回磁盘，重置帧
    disk_manager_->read_page(page_id.fd, page_id.page_no, page->get_data(), PAGE_SIZE);  // 4. 从磁盘载入
    page->pin_count_ = 1;
    page->id_ = page_id;
    replacer_->pin(frame_id);                      // 5. 固定
    return page;
}
```

### 5.3 unpin_page —— 释放页

```cpp
bool BufferPoolManager::unpin_page(PageId page_id, bool is_dirty) {
    std::scoped_lock lock{latch_};
    auto it = page_table_.find(page_id);
    if (it == page_table_.end()) return false;     // 页不在缓冲池
    frame_id_t frame_id = it->second;
    Page* page = &pages_[frame_id];
    if (page->pin_count_ <= 0) return false;
    page->pin_count_--;
    if (page->pin_count_ == 0) replacer_->unpin(frame_id);   // 减到 0 → 交给替换器（可淘汰）
    if (is_dirty) page->is_dirty_ = true;          // 标记脏
    return true;
}
```

### 5.4 new_page —— 分配新页

```cpp
Page* BufferPoolManager::new_page(PageId* page_id) {
    std::scoped_lock lock{latch_};
    frame_id_t frame_id;
    if (!find_victim_page(&frame_id)) return nullptr;          // 没有帧可用
    Page* page = &pages_[frame_id];
    page_id->page_no = disk_manager_->allocate_page(page_id->fd);  // 分配新页号（注意用 page_id->fd）
    update_page(page, *page_id, frame_id);                     // 旧脏页写回 + 重置帧
    page->pin_count_ = 1;
    page->id_ = *page_id;
    replacer_->pin(frame_id);
    return page;
}
```

### 5.5 flush_page / flush_all_pages / delete_page

```cpp
bool flush_page(PageId page_id) {
    // 无论脏否都写回磁盘，并清脏标记（文件头/检查点用）
}
void flush_all_pages(int fd) {
    // ⭐ 性能优化：只刷"指定文件的脏页"（干净页与磁盘一致，不用重写）
    //    静态检查点不再全量重写几百 MB，单次检查点开销降一个数量级
}
bool delete_page(PageId page_id) {
    // pin_count != 0 不能删；否则写回磁盘、从页表删除、重置帧、归还 free_list_
}
```

### 5.6 find_victim_page / update_page

```cpp
bool find_victim_page(frame_id_t* frame_id) {
    if (!free_list_.empty()) { *frame_id = free_list_.front(); free_list_.pop_front(); return true; }
    return replacer_->victim(frame_id);       // 空闲帧用完 → 走 LRU 淘汰
}
void update_page(Page* page, PageId new_page_id, frame_id_t new_frame_id) {
    if (page->is_dirty()) {                   // 脏页写回磁盘
        disk_manager_->write_page(page->get_page_id().fd, page->get_page_id().page_no,
                                  page->get_data(), PAGE_SIZE);
        page->is_dirty_ = false;
    }
    if (old_page_id.page_no != INVALID_PAGE_ID) page_table_.erase(old_page_id);  // 更新页表
    if (new_page_id.page_no != INVALID_PAGE_ID) page_table_[new_page_id] = new_frame_id;
    page->id_ = new_page_id;
    page->reset_memory();                     // 清空数据
}
```

---

## 六、参数设置

| 参数 | 位置 | 说明 |
| --- | --- | --- |
| `PAGE_SIZE = 4096` | `common/config.h` | 页大小，改大 → 每页装更多记录/键，B+树阶数自动变大 |
| `BUFFER_POOL_SIZE = 65536` | `common/config.h` | 缓冲池帧数（256MB），**比赛最常调** |
| `MAX_FD = 8192` | `disk_manager.h` | 最大同时打开文件数 |
| `REPLACER_TYPE` | `common/config.h` | 替换策略名（当前恒 LRU） |

---

## 七、傻瓜式修改指南

### 7.1 想让"写一页"更安全（校验字节数）

`write_page/read_page` 里已用 `bytes_written != num_bytes` 校验，不要删掉。

### 7.2 想把缓冲池换成"部分页常驻内存"（比赛优化）

可以在 `fetch_page` 命中分支里给热点页额外 pin（不 unpin），使它们永不被淘汰；
注意要在合适时机 unpin，否则会耗尽缓冲池。

### 7.3 调大日志文件 I/O

`write_log` 用追加写；想批量刷日志可配合 `recovery` 模块的 `LogBuffer`（缓冲区满才写盘），不要在 `write_log` 里加 fsync（会慢一个数量级）。

---

## 八、常见问题排查

| 现象 | 排查路径 |
| --- | --- |
| fetch_page / new_page 返回 nullptr 导致崩溃 | 缓冲池被 pin 泄漏耗尽；检查所有模块是否成对 pin/unpin（本工程 record/index 已专门修复） |
| 数据没写盘、重启丢失 | 检查是否调了 `flush_page`/`flush_all_pages`；脏页写回路径在 `update_page` |
| 文件打不开 | `DiskManager::open_file` 抛 `FileNotFoundError`：路径不对或文件不存在 |
| 删除文件报 "File is opened" | `destroy_file` 要求文件已关闭；先 `close_file` |
| 日志读不到 | `read_log` 的 offset 超过文件大小返回 -1；检查 `log_fd_` 是否已打开 |
