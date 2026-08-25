# replacer 模块 README（缓冲池替换策略）—— 傻瓜式详解版

> 本模块决定"缓冲池满了之后，先淘汰哪一页"。当前实现是 **LRU（Least Recently Used，最近最少使用）**。
> 比赛里如果出现"大表扫描把热点页全挤出去导致反复读盘变慢"，问题就出在这里。

---

## 一、本模块在系统中的位置

```
storage/buffer_pool_manager.cpp
  ├── find_victim_page()：没有空闲帧时，调 replacer_->victim(&frame_id) 选淘汰帧
  ├── fetch_page() / new_page()：页面被访问时调 replacer_->pin(frame_id)
  └── unpin_page()：pin_count 减到 0 时调 replacer_->unpin(frame_id)
        ↓
本模块（Replacer 抽象 + LRUReplacer 实现）
```

---

## 二、文件清单

| 文件 | 作用 |
| --- | --- |
| `replacer.h` | `Replacer` 抽象基类：定义替换器的 4 个接口。 |
| `lru_replacer.h` | `LRUReplacer` 类声明：`list + unordered_map` 实现 O(1) LRU。 |
| `lru_replacer.cpp` | `LRUReplacer` 四个接口的实现。 |
| `CMakeLists.txt` | 编译成静态库 `lru_replacer`（被 storage 链接）。 |

---

## 三、Replacer 抽象接口（replacer.h）

```cpp
class Replacer {
   public:
    Replacer() = default;
    virtual ~Replacer() = default;

    virtual bool victim(frame_id_t *frame_id) = 0;   // 选一个可淘汰帧，写进出参；没有返回 false
    virtual void pin(frame_id_t frame_id) = 0;       // 固定某帧（不可淘汰），对应 fetch_page
    virtual void unpin(frame_id_t frame_id) = 0;     // 取消固定（可被淘汰），对应 unpin_page 减到 0
    virtual size_t Size() = 0;                       // 当前可被淘汰的帧数
};
```

> 📌 **要自己实现新策略（CLOCK / LFU / 2Q）**：继承 `Replacer` 实现这 4 个方法，
> 再在 `storage/buffer_pool_manager.h` 的构造函数里按 `REPLACER_TYPE`（common/config.h）选择即可。

---

## 四、LRUReplacer 实现（lru_replacer.cpp）

### 4.1 数据结构

```cpp
class LRUReplacer : public Replacer {
    std::mutex latch_;                                    // 互斥锁（多线程安全）
    std::list<frame_id_t> LRUlist_;                       // 帧链表：头部=最近使用，尾部=最久未使用
    std::unordered_map<frame_id_t, std::list<frame_id_t>::iterator> LRUhash_;  // 帧号→链表迭代器（O(1) 定位）
    size_t max_size_;                                     // 容量（= 缓冲池帧数）
};
```

> 用 list + hash 是为了 `pin/unpin` 都是 O(1)：hash 直接找到链表里的位置，不用遍历。

### 4.2 四个方法（带代码）

```cpp
// 选淘汰帧：取链表【尾部】（最久未使用）
bool LRUReplacer::victim(frame_id_t* frame_id) {
    std::scoped_lock lock{latch_};
    if (LRUlist_.empty()) return false;      // 没有可淘汰的帧
    *frame_id = LRUlist_.back();
    LRUhash_.erase(*frame_id);
    LRUlist_.pop_back();
    return true;
}

// 固定帧：把它从可淘汰列表里移除（访问了就不能被淘汰）
void LRUReplacer::pin(frame_id_t frame_id) {
    std::scoped_lock lock{latch_};
    if (LRUhash_.count(frame_id) != 0) {
        LRUlist_.erase(LRUhash_[frame_id]);
        LRUhash_.erase(frame_id);
    }
}

// 取消固定：把它插到链表【头部】（刚被使用过 = 最近使用）
void LRUReplacer::unpin(frame_id_t frame_id) {
    std::scoped_lock lock{latch_};
    if (LRUhash_.count(frame_id) != 0) return;   // 已在列表里，不重复添加
    LRUlist_.push_front(frame_id);
    LRUhash_[frame_id] = LRUlist_.begin();
}

size_t LRUReplacer::Size() { return LRUlist_.size(); }
```

---

## 五、参数设置

| 参数 | 位置 | 说明 |
| --- | --- | --- |
| `REPLACER_TYPE = "LRU"` | `common/config.h` | 替换策略名。当前 `BufferPoolManager` 构造函数里实际恒走 LRU 分支；实现新策略后改这里并同步构造函数。 |
| `max_size_` | 构造参数 `num_pages` | 由缓冲池大小传入，等于 `BUFFER_POOL_SIZE`。 |

---

## 六、傻瓜式修改指南

### 6.1 实现 CLOCK 策略（示例步骤）

1. 新建 `clock_replacer.h/.cpp`，继承 `Replacer`；
2. 维护一个 `frame_id 数组 + 引用位 use_bit + 时钟指针 clock_hand`；
3. `victim`：从 clock_hand 开始循环，把 use_bit=1 的置 0 并前进；use_bit=0 的淘汰并前进；
4. `pin/unpin`：分别清/置 use_bit；
5. 在 `storage/buffer_pool_manager.h` 构造函数加分支：
   ```cpp
   if (REPLACER_TYPE.compare("CLOCK") == 0) replacer_ = new ClockReplacer(pool_size_);
   ```
6. `common/config.h` 把 `REPLACER_TYPE` 改成 `"CLOCK"`。

### 6.2 防顺序扫描"污染"（比赛性能优化）

顺序扫描会把整表页都 unpin 进 LRU，把真正的热点页挤掉。常见优化：
- 扫描页 pin 计数加 2（临时不可淘汰），扫描完再释放——需要改 `BufferPoolManager` 调用方式，改动较大；
- 或者用 CLOCK 策略（引用位天然抗扫描）。

---

## 七、常见问题排查

| 现象 | 排查路径 |
| --- | --- |
| 大量换页、性能差 | 缓冲池太小（调大 `BUFFER_POOL_SIZE`）；或 LRU 被扫描污染（换 CLOCK） |
| victim 返回 false 导致 fetch_page 返回 nullptr | 所有页都被 pin 住（调用方泄漏了 unpin），检查各模块是否成对 pin/unpin |
| Size 一直变大 | 某些页反复 unpin 但没被淘汰，检查 `unpin` 里"已在列表直接 return"的逻辑是否被改坏 |
