/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#include "buffer_pool_manager.h"

#include "recovery/log_manager.h"  // WAL 写前屏障：flush_log_to_disk

/**
 * @description: 从free_list或replacer中得到可淘汰帧页的 *frame_id
 * @return {bool} true: 可替换帧查找成功 , false: 可替换帧查找失败
 * @param {frame_id_t*} frame_id 帧页id指针,返回成功找到的可替换帧id
 *
 * 并发说明：replacer_ 自身带锁，其 victim()/unpin() 可安全并发调用。
 * 每个候选在帧锁下验证 pin_count_：victim() 弹出候选后到验证之间，该帧可能被
 * 其他线程通过快速路径 pin（pin_count_ 变 1）。此时必须丢弃该候选、绝不放回
 * replacer（否则 replacer 中会出现"已 pin 帧"，破坏"仅 unpinned 帧可被淘汰"
 * 的不变量）；被并发 fetch 占用的帧会在其 unpin 归 0 时自动回到 replacer。
 */
bool BufferPoolManager::find_victim_page(frame_id_t* frame_id) {
    // 1. 空闲帧优先（页表锁内 pop，纯内存操作）
    {
        std::scoped_lock ptl(page_table_latch_);
        if (!free_list_.empty()) {
            *frame_id = free_list_.front();
            free_list_.pop_front();
            return true;
        }
    }
    // 2. replacer 淘汰：优先"干净页"（无需写盘、无需刷日志，O(1) 成本），脏页推迟回
    //    LRU 队首（最近访问端），让其在内存中多停留、等提交刷盘后再廉价淘汰。
    constexpr size_t kMaxCandidates = 64;
    frame_id_t deferred = INVALID_FRAME_ID;
    // 把先前保留的脏候选放回 replacer 队首；若其已被并发 fetch 占用（pin>0）则丢弃
    auto requeue_if_unpinned = [&](frame_id_t f) {
        std::scoped_lock fl(frame_latches_[f]);
        if (pages_[f].pin_count_ == 0) replacer_->unpin(f);
    };
    for (size_t i = 0; i < kMaxCandidates; ++i) {
        frame_id_t cand;
        if (!replacer_->victim(&cand)) {
            if (deferred != INVALID_FRAME_ID) {
                requeue_if_unpinned(deferred);
                *frame_id = deferred;
                return true;
            }
            return false;
        }
        {
            std::scoped_lock fl(frame_latches_[cand]);
            Page* page = &pages_[cand];
            if (page->pin_count_ != 0) {
                continue;  // 刚被并发占用，丢弃候选（不放回，见函数注释）
            }
            if (!page->is_dirty()) {
                // 命中干净页：把先前保留的脏候选放回 LRU 队首
                if (deferred != INVALID_FRAME_ID) requeue_if_unpinned(deferred);
                *frame_id = cand;
                return true;
            }
            if (deferred != INVALID_FRAME_ID) requeue_if_unpinned(deferred);
            deferred = cand;  // 脏页：保留最近一个作为兜底，继续找干净页
        }
    }
    if (deferred != INVALID_FRAME_ID) {
        requeue_if_unpinned(deferred);
        *frame_id = deferred;
        return true;
    }
    return false;
}

// 按 PageId 取分片"页加载锁"（防止同一页被并发加载到两个帧）
std::mutex &BufferPoolManager::load_latch_for(const PageId &page_id) {
    return load_latches_[PageIdHash{}(page_id) % kLoadShards];
}

// WAL 写前屏障：任意脏页写盘前，必须先把覆盖该页改动的日志刷入 WAL 文件。
// 否则崩溃（SIGKILL）时数据页上可能残留"日志缓冲里还没有"的改动，
// 恢复时既无法 redo 也无法 undo，导致幽灵行/丢行的永久性数据损坏。
// 页 LSN 条件跳过：数据页写路径已把 page_lsn 标记为最后一次改动的日志 lsn；
// 若该 lsn 已持久化（persist_lsn_ >= page_lsn），说明此页的 WAL 屏障早已满足，
// 无需重复刷日志缓冲 —— 缺页风暴下避免"每个脏页淘汰都刷一次日志"的累积开销。
// page_lsn==0（索引页等未标记页）或 page==nullptr 时保守刷全部待刷日志，语义不变。
// 调用前提：已持有目标帧的帧锁（与对该帧的修改互斥）。本函数内部获取 LogManager
// 的 latch_ / fsync_mutex_；LogManager 从不反向调用缓冲池，故无死锁风险。
void BufferPoolManager::ensure_wal_before_page_flush(Page *page) {
    if (log_manager_ == nullptr) return;
    if (page != nullptr) {
        lsn_t page_lsn = page->get_page_lsn();
        if (page_lsn != 0 && log_manager_->get_persist_lsn() >= page_lsn) {
            return;
        }
    }
    log_manager_->flush_log_to_disk();
}

// 标记页的 WAL lsn（由写路径 executor 在 add_log_to_buffer 之后调用）。
bool BufferPoolManager::set_page_lsn(PageId page_id, lsn_t page_lsn) {
    // 查表（仅短暂持页表锁）
    frame_id_t frame_id;
    {
        std::scoped_lock ptl(page_table_latch_);
        auto it = page_table_.find(page_id);
        if (it == page_table_.end()) return false;
        frame_id = it->second;
    }
    std::scoped_lock fl(frame_latches_[frame_id]);
    // 取到帧锁后重查映射：该帧可能已被并发淘汰给其他页
    {
        std::scoped_lock ptl(page_table_latch_);
        auto it = page_table_.find(page_id);
        if (it == page_table_.end() || it->second != frame_id) return false;
    }
    pages_[frame_id].set_page_lsn(page_lsn);
    return true;
}

/**
 * @description: 从buffer pool获取需要的页。
 *              如果页表中存在page_id（说明该page在缓冲池中），并且pin_count++。
 *              如果页表不存在page_id（说明该page在磁盘中），则找缓冲池victim page，将其替换为磁盘中读取的page，pin_count置1。
 * @return {Page*} 若获得了需要的页则将其返回，否则返回nullptr
 * @param {PageId} page_id 需要获取的页的PageId
 *
 * 并发设计（消除 32 客户端缺页时在单把全局锁上的 convoy）：
 * - 快速路径（页已在池中）：只做内存操作，锁只短暂持有。
 * - 慢速路径（缺页）：取"页加载锁"去重后，选 victim 帧，在其【帧锁】下完成
 *   "淘汰旧页（脏写盘）+ 读盘装载新页"，磁盘 I/O 不持任何全局锁。
 * - 帧转换不变量：转换中的帧对 page_table_ 不可见（旧映射已摘除、新映射未发布），
 *   因此其他线程永远不会去等转换帧的帧锁。
 * - 锁序统一为"帧锁 → 页表锁"或单独持其一，从不持页表锁等帧锁（见 find_victim_page
 *   及 unpin/flush/delete/set_page_lsn），避免锁序死锁。
 */
Page* BufferPoolManager::fetch_page(PageId page_id) {
    // 1. 快速路径：查表（短暂持页表锁），命中则 pin 返回
    frame_id_t cached = INVALID_FRAME_ID;
    {
        std::scoped_lock ptl(page_table_latch_);
        auto it = page_table_.find(page_id);
        if (it != page_table_.end()) cached = it->second;
    }
    if (cached != INVALID_FRAME_ID) {
        std::scoped_lock fl(frame_latches_[cached]);
        {
            std::scoped_lock ptl(page_table_latch_);
            auto it = page_table_.find(page_id);
            if (it != page_table_.end() && it->second == cached) {
                Page* page = &pages_[cached];
                page->pin_count_++;
                replacer_->pin(cached);
                return page;
            }
        }
        // 映射已被并发改写（该帧刚被淘汰给其他页）：放弃该帧，走慢速路径
    }

    // 2. 慢速路径（缺页）：取"页加载锁"，防止同一页被并发加载到两个帧
    std::scoped_lock ll{load_latch_for(page_id)};

    // 3. 重查页表：等待加载锁期间，其他线程可能已完成该页的装载
    frame_id_t reload = INVALID_FRAME_ID;
    {
        std::scoped_lock ptl(page_table_latch_);
        auto it = page_table_.find(page_id);
        if (it != page_table_.end()) reload = it->second;
    }
    if (reload != INVALID_FRAME_ID) {
        std::scoped_lock fl(frame_latches_[reload]);
        {
            std::scoped_lock ptl(page_table_latch_);
            auto it = page_table_.find(page_id);
            if (it != page_table_.end() && it->second == reload) {
                Page* page = &pages_[reload];
                page->pin_count_++;
                replacer_->pin(reload);
                return page;
            }
        }
    }

    // 4. 选择一个可淘汰的帧，在其帧锁下完成"淘汰旧页 + 装载新页"的转换。
    //    要点：
    //    a) 取到帧锁后再次验证 pin_count_：find_victim_page 验证后到本处取锁之间，
    //       该帧可能被快速路径并发 pin（旧映射仍在），此时必须放弃并换帧重试。
    //    b) 【先写盘、后摘映射】：脏页写盘时旧映射仍在，但本线程持帧锁，快速路径
    //       命中者只能等锁；写盘完成后才摘除映射。此后任何对该旧页的磁盘重读必然
    //       读到写盘后的新数据——否则在"已摘映射、尚未写盘"的窗口内，另一线程
    //       从磁盘重读该旧页会读到过期数据，造成丢失更新。
    frame_id_t frame_id;
    constexpr int kMaxTransitionRetry = 128;
    for (int attempt = 0; attempt < kMaxTransitionRetry; ++attempt) {
        if (!find_victim_page(&frame_id)) return nullptr;
        Page* page = &pages_[frame_id];
        std::scoped_lock fl(frame_latches_[frame_id]);
        if (page->pin_count_ != 0) continue;  // 刚被并发 pin，换帧重试
        PageId old_id = page->id_;
        // 【先写盘】若旧页为脏页，先做 WAL 写前屏障再写盘
        if (page->is_dirty()) {
            ensure_wal_before_page_flush(page);
            disk_manager_->write_page(old_id.fd, old_id.page_no, page->get_data(), PAGE_SIZE);
            page->is_dirty_ = false;
        }
        // 【后摘映射】转换中的帧对 page_table_ 不可见
        if (old_id.page_no != INVALID_PAGE_ID) {
            std::scoped_lock ptl(page_table_latch_);
            page_table_.erase(old_id);
        }
        // 装载新页（reset_memory 清零数据区，含 LSN 字段）
        page->id_ = page_id;
        page->reset_memory();
        disk_manager_->read_page(page_id.fd, page_id.page_no, page->get_data(), PAGE_SIZE);
        page->pin_count_ = 1;
        // 发布新映射
        {
            std::scoped_lock ptl(page_table_latch_);
            page_table_[page_id] = frame_id;
        }
        replacer_->pin(frame_id);
        return page;
    }
    return nullptr;
}

/**
 * @description: 取消固定pin_count>0的在缓冲池中的page
 * @return {bool} 如果目标页的pin_count<=0则返回false，否则返回true
 * @param {PageId} page_id 目标page的page_id
 * @param {bool} is_dirty 若目标page应该被标记为dirty则为true，否则为false
 */
bool BufferPoolManager::unpin_page(PageId page_id, bool is_dirty) {
    // 查表（短暂持页表锁）
    frame_id_t frame_id;
    {
        std::scoped_lock ptl(page_table_latch_);
        auto it = page_table_.find(page_id);
        if (it == page_table_.end()) return false;
        frame_id = it->second;
    }
    std::scoped_lock fl(frame_latches_[frame_id]);
    // 重查映射：该帧可能已被并发淘汰给其他页
    {
        std::scoped_lock ptl(page_table_latch_);
        auto it = page_table_.find(page_id);
        if (it == page_table_.end() || it->second != frame_id) return false;
    }
    Page* page = &pages_[frame_id];
    if (page->pin_count_ <= 0) return false;
    page->pin_count_--;
    if (page->pin_count_ == 0) {
        replacer_->unpin(frame_id);
    }
    if (is_dirty) {
        page->is_dirty_ = true;
    }
    return true;
}

/**
 * @description: 将目标页写回磁盘，不考虑当前页面是否正在被使用
 * @return {bool} 成功则返回true，否则返回false(只有page_table_中没有目标页时)
 * @param {PageId} page_id 目标页的page_id，不能为INVALID_PAGE_ID
 */
bool BufferPoolManager::flush_page(PageId page_id) {
    // 查表（短暂持页表锁）
    frame_id_t frame_id;
    {
        std::scoped_lock ptl(page_table_latch_);
        auto it = page_table_.find(page_id);
        if (it == page_table_.end()) return false;
        frame_id = it->second;
    }
    std::scoped_lock fl(frame_latches_[frame_id]);
    // 重查映射
    {
        std::scoped_lock ptl(page_table_latch_);
        auto it = page_table_.find(page_id);
        if (it == page_table_.end() || it->second != frame_id) return false;
    }
    Page* page = &pages_[frame_id];
    if (page->is_dirty()) {
        ensure_wal_before_page_flush(page);
    }
    disk_manager_->write_page(page_id.fd, page_id.page_no, page->get_data(), PAGE_SIZE);
    page->is_dirty_ = false;
    return true;
}

/**
 * @description: 创建一个新的page，即从磁盘中移动一个新建的空page到缓冲池某个位置。
 * @return {Page*} 返回新创建的page，若创建失败则返回nullptr
 * @param {PageId*} page_id 当成功创建一个新的page时存储其page_id
 */
Page* BufferPoolManager::new_page(PageId* page_id) {
    // 与 fetch_page 步骤4 相同的转换逻辑（含并发 pin 验证重试 + 先写盘后摘映射）
    frame_id_t frame_id;
    constexpr int kMaxTransitionRetry = 128;
    for (int attempt = 0; attempt < kMaxTransitionRetry; ++attempt) {
        if (!find_victim_page(&frame_id)) return nullptr;
        Page* page = &pages_[frame_id];
        std::scoped_lock fl(frame_latches_[frame_id]);
        if (page->pin_count_ != 0) continue;  // 刚被并发 pin，换帧重试
        PageId old_id = page->id_;
        // 【先写盘】若旧页为脏页，先做 WAL 写前屏障再写盘
        if (page->is_dirty()) {
            ensure_wal_before_page_flush(page);
            disk_manager_->write_page(old_id.fd, old_id.page_no, page->get_data(), PAGE_SIZE);
            page->is_dirty_ = false;
        }
        // 【后摘映射】转换中的帧对 page_table_ 不可见
        if (old_id.page_no != INVALID_PAGE_ID) {
            std::scoped_lock ptl(page_table_latch_);
            page_table_.erase(old_id);
        }
        // 分配新页号并清零数据区
        page_id->page_no = disk_manager_->allocate_page(page_id->fd);
        page->id_ = *page_id;
        page->reset_memory();
        page->pin_count_ = 1;
        // 发布新映射
        {
            std::scoped_lock ptl(page_table_latch_);
            page_table_[*page_id] = frame_id;
        }
        replacer_->pin(frame_id);
        return page;
    }
    return nullptr;
}

/**
 * @description: 从buffer_pool删除目标页
 * @return {bool} 如果目标页不存在于buffer_pool或者成功被删除则返回true，若其存在于buffer_pool但无法删除则返回false
 * @param {PageId} page_id 目标页
 */
bool BufferPoolManager::delete_page(PageId page_id) {
    // 查表（短暂持页表锁）
    frame_id_t frame_id;
    {
        std::scoped_lock ptl(page_table_latch_);
        auto it = page_table_.find(page_id);
        if (it == page_table_.end()) return true;
        frame_id = it->second;
    }
    std::scoped_lock fl(frame_latches_[frame_id]);
    // 重查映射：已被并发淘汰视为已删除
    {
        std::scoped_lock ptl(page_table_latch_);
        auto it = page_table_.find(page_id);
        if (it == page_table_.end() || it->second != frame_id) return true;
    }
    Page* page = &pages_[frame_id];
    if (page->pin_count_ != 0) return false;
    // 脏页先做 WAL 写前屏障再写盘
    if (page->is_dirty()) {
        ensure_wal_before_page_flush(page);
        disk_manager_->write_page(page_id.fd, page_id.page_no, page->get_data(), PAGE_SIZE);
    }
    {
        std::scoped_lock ptl(page_table_latch_);
        page_table_.erase(page_id);
        free_list_.push_back(frame_id);
    }
    page->id_ = PageId{-1, INVALID_PAGE_ID};
    page->is_dirty_ = false;
    page->reset_memory();
    return true;
}

/**
 * @description: 将buffer_pool中的所有页写回到磁盘
 * @param {int} fd 文件句柄
 *
 * 逐帧取锁遍历（不持页表锁），与并发访问互不阻塞。
 */
void BufferPoolManager::flush_all_pages(int fd) {
    // WAL 写前屏障：批量刷脏页前先一次性把日志缓冲刷入 WAL（一次覆盖全部待刷脏页）
    ensure_wal_before_page_flush(nullptr);
    for (size_t i = 0; i < pool_size_; ++i) {
        std::scoped_lock fl(frame_latches_[i]);
        Page* page = &pages_[i];
        if (page->get_page_id().fd == fd && page->get_page_id().page_no != INVALID_PAGE_ID
            && page->is_dirty()) {
            disk_manager_->write_page(page->get_page_id().fd, page->get_page_id().page_no,
                                     page->get_data(), PAGE_SIZE);
            page->is_dirty_ = false;
        }
    }
}
