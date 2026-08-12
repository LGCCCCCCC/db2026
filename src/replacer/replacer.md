# replacer/ 页面替换层

> 2026 备赛注释工程：本目录所有文件均已补充函数级注释（仅增加，未改动任何代码）。

## 模块职责

实现缓冲池的页面替换策略抽象与 LRU 具体实现。`Replacer` 抽象基类定义 victim/pin/unpin/Size 四接口；`LRUReplacer` 用"双向链表 + 哈希表"实现 O(1) 的 LRU 淘汰。被 storage/buffer_pool_manager 在驱逐页面时调用。

## 文件清单与作用

| 文件 | 行数 | 作用 |
|---|---|---|
| replacer.h | 52 | `Replacer` 抽象基类：victim 选淘汰帧 / pin 摘除（不可淘汰）/ unpin 加入（可淘汰）/ Size 可淘汰数量（纯虚接口，自带注释） |
| lru_replacer.h | 56 | `LRUReplacer` 声明：LRUlist_（按访问顺序的链表，首部最近）+ LRUhash_（帧号 → 迭代器，O(1) 移动/删除）+ max_size_ |
| lru_replacer.cpp | 85 | `LRUReplacer` 实现：victim 淘汰链表尾、pin 从链表摘除、unpin 加入链表首（去重）、Size 返回链表长度 |

## 核心类/函数索引

### replacer.h
- `Replacer::victim(frame_id_t*)`：按替换策略移除一个可淘汰帧（纯虚）
- `Replacer::pin(frame_id)`：固定帧，不可被淘汰（纯虚）
- `Replacer::unpin(frame_id)`：取消固定，可被淘汰（纯虚）
- `Replacer::Size()`：可淘汰帧数量（纯虚）

### lru_replacer.h / lru_replacer.cpp
- `LRUReplacer(num_pages)`：构造函数，记录最大容量
- `LRUReplacer::~LRUReplacer()`：默认析构
- `victim(frame_id_t*)`：淘汰链表尾部（最久未使用）的帧，空链表返回 false
- `pin(frame_id)`：从 LRU 链表移除该帧（固定中不可淘汰）
- `unpin(frame_id)`：加入链表首部（最近访问），已存在则不重复添加
- `Size()`：当前可淘汰帧数

## 关键设计说明

- **O(1) 复杂度**：链表保证 LRU 顺序（首部最近、尾部最久），哈希表（帧号 → 迭代器）使 pin 的删除与 unpin 的去重判断均为 O(1)。
- **线程安全**：所有操作持 `latch_` 互斥锁（`std::scoped_lock` 自动加解锁）。
- **容量语义**：`max_size_` 与缓冲池帧数一致，容量约束由调用方（BufferPoolManager）保证，replacer 本身不强制上限。
