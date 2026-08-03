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
 */
bool BufferPoolManager::find_victim_page(frame_id_t* frame_id) {
    // 1 使用BufferPoolManager::free_list_判断缓冲池是否已满需要淘汰页面
    // 1.1 未满获得frame
    // 1.2 已满使用lru_replacer中的方法选择淘汰页面
    if (!free_list_.empty()) {
        *frame_id = free_list_.front();
        free_list_.pop_front();
        return true;
    }
    // 缺页风暴缓解：优先淘汰"干净页"（无需写盘、无需刷日志，O(1) 成本），
    // 把脏页推迟回 LRU 队首（最近访问端），让其在内存中多停留、等提交刷盘后再廉价淘汰。
    // 最多扫描 kMaxCandidates 个候选；若候选全是脏页，退回最近一个脏页（写盘前由
    // ensure_wal_before_page_flush 完成 WAL 屏障）。
    constexpr size_t kMaxCandidates = 64;
    frame_id_t deferred = INVALID_FRAME_ID;
    for (size_t i = 0; i < kMaxCandidates; ++i) {
        frame_id_t cand;
        if (!replacer_->victim(&cand)) {
            // replacer 已空：若已持有脏页兜底，用之；否则无页可换
            if (deferred != INVALID_FRAME_ID) break;
            return false;
        }
        Page* page = &pages_[cand];
        if (!page->is_dirty()) {
            // 命中干净页：把先前摘除的脏页放回 LRU 队首（否则该帧永久漏出 replacer）
            if (deferred != INVALID_FRAME_ID) {
                replacer_->unpin(deferred);
            }
            *frame_id = cand;
            return true;
        }
        // 脏页：保留最近一个作为兜底，更早的脏页放回 LRU 队首
        if (deferred != INVALID_FRAME_ID) {
            replacer_->unpin(deferred);
        }
        deferred = cand;
    }
    if (deferred != INVALID_FRAME_ID) {
        *frame_id = deferred;
        return true;
    }
    return replacer_->victim(frame_id);
}

// WAL 写前屏障：任意脏页写盘前，必须先把覆盖该页改动的日志刷入 WAL 文件。
// 否则崩溃（SIGKILL）时数据页上可能残留"日志缓冲里还没有"的改动，
// 恢复时既无法 redo 也无法 undo，导致幽灵行/丢行的永久性数据损坏。
// 页 LSN 条件跳过：数据页写路径已把 page_lsn 标记为最后一次改动的日志 lsn；
// 若该 lsn 已持久化（persist_lsn_ >= page_lsn），说明此页的 WAL 屏障早已满足，
// 无需重复刷日志缓冲 —— 缺页风暴下避免"每个脏页淘汰都刷一次日志"的累积开销。
// page_lsn==0（索引页等未标记页）或 page==nullptr 时保守刷全部待刷日志，语义不变。
// 注意：本函数在调用方持有 latch_ 的情况下执行；LogManager 的 latch_ 仅被
// 日志相关路径获取，不存在 log-latch -> bpm-latch 的逆序，因此无死锁风险。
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
    auto it = page_table_.find(page_id);
    if (it == page_table_.end()) return false;
    Page* page = &pages_[it->second];
    page->set_page_lsn(page_lsn);
    return true;
}

/**
 * @description: 更新页面数据, 如果为脏页则需写入磁盘，再更新为新页面，更新page元数据(data, is_dirty, page_id)和page table
 * @param {Page*} page 写回页指针
 * @param {PageId} new_page_id 新的page_id
 * @param {frame_id_t} new_frame_id 新的帧frame_id
 */
void BufferPoolManager::update_page(Page *page, PageId new_page_id, frame_id_t new_frame_id) {
    // Todo:
    // 1 如果是脏页，写回磁盘，并且把dirty置为false
    // 2 更新page table
    // 3 重置page的data，更新page id
    PageId old_page_id = page->get_page_id();
    // 如果是脏页，写回磁盘（WAL 写前屏障：先刷日志缓冲再落盘）
    if (page->is_dirty()) {
        ensure_wal_before_page_flush(page);
        disk_manager_->write_page(old_page_id.fd, old_page_id.page_no, page->get_data(), PAGE_SIZE);
        page->is_dirty_ = false;
    }
    // 更新page table
    if (old_page_id.page_no != INVALID_PAGE_ID) {
        page_table_.erase(old_page_id);
    }
    if (new_page_id.page_no != INVALID_PAGE_ID) {
        page_table_[new_page_id] = new_frame_id;
    }
    // 重置page的data，更新page id
    page->id_ = new_page_id;
    page->reset_memory();
}

/**
 * @description: 从buffer pool获取需要的页。
 *              如果页表中存在page_id（说明该page在缓冲池中），并且pin_count++。
 *              如果页表不存在page_id（说明该page在磁盘中），则找缓冲池victim page，将其替换为磁盘中读取的page，pin_count置1。
 * @return {Page*} 若获得了需要的页则将其返回，否则返回nullptr
 * @param {PageId} page_id 需要获取的页的PageId
 */
Page* BufferPoolManager::fetch_page(PageId page_id) {
    //Todo:
    // 1.     从page_table_中搜寻目标页
    // 1.1    若目标页有被page_table_记录，则将其所在frame固定(pin)，并返回目标页。
    // 1.2    否则，尝试调用find_victim_page获得一个可用的frame，若失败则返回nullptr
    // 2.     若获得的可用frame存储的为dirty page，则须调用updata_page将page写回到磁盘
    // 3.     调用disk_manager_的read_page读取目标页到frame
    // 4.     固定目标页，更新pin_count_
    // 5.     返回目标页
    std::scoped_lock lock{latch_};
    
    // 1. 从page_table_中搜寻目标页
    auto it = page_table_.find(page_id);
    if (it != page_table_.end()) {
        // 1.1 目标页在缓冲池中
        frame_id_t frame_id = it->second;
        Page* page = &pages_[frame_id];
        page->pin_count_++;
        replacer_->pin(frame_id);
        return page;
    }
    
    // 1.2 目标页不在缓冲池中，需要从磁盘读取
    frame_id_t frame_id;
    if (!find_victim_page(&frame_id)) {
        return nullptr;
    }
    
    // 2. 若获得的frame存储的为dirty page，写回磁盘
    Page* page = &pages_[frame_id];
    update_page(page, page_id, frame_id);
    
    // 3. 从磁盘读取目标页到frame
    disk_manager_->read_page(page_id.fd, page_id.page_no, page->get_data(), PAGE_SIZE);
    
    // 4. 固定目标页，更新pin_count_
    page->pin_count_ = 1;
    page->id_ = page_id;
    replacer_->pin(frame_id);
    
    // 5. 返回目标页
    return page;
}

/**
 * @description: 取消固定pin_count>0的在缓冲池中的page
 * @return {bool} 如果目标页的pin_count<=0则返回false，否则返回true
 * @param {PageId} page_id 目标page的page_id
 * @param {bool} is_dirty 若目标page应该被标记为dirty则为true，否则为false
 */
bool BufferPoolManager::unpin_page(PageId page_id, bool is_dirty) {
    // Todo:
    // 0. lock latch
    // 1. 尝试在page_table_中搜寻page_id对应的页P
    // 1.1 P在页表中不存在 return false
    // 1.2 P在页表中存在，获取其pin_count_
    // 2.1 若pin_count_已经等于0，则返回false
    // 2.2 若pin_count_大于0，则pin_count_自减一
    // 2.2.1 若自减后等于0，则调用replacer_的Unpin
    // 3 根据参数is_dirty，更改P的is_dirty_
    std::scoped_lock lock{latch_};
    
    // 1. 尝试在page_table_中搜寻page_id对应的页P
    auto it = page_table_.find(page_id);
    if (it == page_table_.end()) {
        // 1.1 P在页表中不存在
        return false;
    }
    
    // 1.2 P在页表中存在，获取其pin_count_
    frame_id_t frame_id = it->second;
    Page* page = &pages_[frame_id];
    
    // 2.1 若pin_count_已经等于0，则返回false
    if (page->pin_count_ <= 0) {
        return false;
    }
    
    // 2.2 若pin_count_大于0，则pin_count_自减一
    page->pin_count_--;
    
    // 2.2.1 若自减后等于0，则调用replacer_的Unpin
    if (page->pin_count_ == 0) {
        replacer_->unpin(frame_id);
    }
    
    // 3 根据参数is_dirty，更改P的is_dirty_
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
    // Todo:
    // 0. lock latch
    // 1. 查找页表,尝试获取目标页P
    // 1.1 目标页P没有被page_table_记录 ，返回false
    // 2. 无论P是否为脏都将其写回磁盘。
    // 3. 更新P的is_dirty_
    std::scoped_lock lock{latch_};
    
    // 1. 查找页表,尝试获取目标页P
    auto it = page_table_.find(page_id);
    if (it == page_table_.end()) {
        // 1.1 目标页P没有被page_table_记录
        return false;
    }
    
    // 2. 无论P是否为脏都将其写回磁盘（脏页需先刷 WAL）
    frame_id_t frame_id = it->second;
    Page* page = &pages_[frame_id];
    if (page->is_dirty()) {
        ensure_wal_before_page_flush(page);
    }
    disk_manager_->write_page(page_id.fd, page_id.page_no, page->get_data(), PAGE_SIZE);
    
    // 3. 更新P的is_dirty_
    page->is_dirty_ = false;
    
    return true;
}

/**
 * @description: 创建一个新的page，即从磁盘中移动一个新建的空page到缓冲池某个位置。
 * @return {Page*} 返回新创建的page，若创建失败则返回nullptr
 * @param {PageId*} page_id 当成功创建一个新的page时存储其page_id
 */
Page* BufferPoolManager::new_page(PageId* page_id) {
    // 1.   获得一个可用的frame，若无法获得则返回nullptr
    // 2.   在fd对应的文件分配一个新的page_id
    // 3.   将frame的数据写回磁盘
    // 4.   固定frame，更新pin_count_
    // 5.   返回获得的page
    std::scoped_lock lock{latch_};
    
    // 1. 获得一个可用的frame
    frame_id_t frame_id;
    if (!find_victim_page(&frame_id)) {
        return nullptr;
    }
    
    // 2. 在fd对应的文件分配一个新的page_id
    Page* page = &pages_[frame_id];
    page_id->page_no = disk_manager_->allocate_page(page_id->fd);
    
    // 3. 将frame的数据写回磁盘（通过update_page）
    update_page(page, *page_id, frame_id);
    
    // 4. 固定frame，更新pin_count_
    page->pin_count_ = 1;
    page->id_ = *page_id;
    replacer_->pin(frame_id);
    
    // 5. 返回获得的page
    return page;
}

/**
 * @description: 从buffer_pool删除目标页
 * @return {bool} 如果目标页不存在于buffer_pool或者成功被删除则返回true，若其存在于buffer_pool但无法删除则返回false
 * @param {PageId} page_id 目标页
 */
bool BufferPoolManager::delete_page(PageId page_id) {
    // 1.   在page_table_中查找目标页，若不存在返回true
    // 2.   若目标页的pin_count不为0，则返回false
    // 3.   将目标页数据写回磁盘，从页表中删除目标页，重置其元数据，将其加入free_list_，返回true
    std::scoped_lock lock{latch_};
    
    // 1. 在page_table_中查找目标页
    auto it = page_table_.find(page_id);
    if (it == page_table_.end()) {
        return true;
    }
    
    // 2. 若目标页的pin_count不为0，则返回false
    frame_id_t frame_id = it->second;
    Page* page = &pages_[frame_id];
    if (page->pin_count_ != 0) {
        return false;
    }
    
    // 3. 将目标页数据写回磁盘（脏页需先刷 WAL），从页表中删除目标页，重置其元数据，将其加入free_list_
    if (page->is_dirty()) {
        ensure_wal_before_page_flush(page);
        disk_manager_->write_page(page_id.fd, page_id.page_no, page->get_data(), PAGE_SIZE);
    }
    page_table_.erase(page_id);
    page->id_ = PageId{.fd = -1, .page_no = INVALID_PAGE_ID};
    page->is_dirty_ = false;
    page->reset_memory();
    free_list_.push_back(frame_id);
    
    return true;
}

/**
 * @description: 将buffer_pool中的所有页写回到磁盘
 * @param {int} fd 文件句柄
 */
void BufferPoolManager::flush_all_pages(int fd) {
    std::scoped_lock lock{latch_};
    
    // WAL 写前屏障：批量刷脏页前先一次性把日志缓冲刷入 WAL，
    // 避免大量脏页落盘时反复冲刷日志（一次足够覆盖全部待刷脏页）。
    ensure_wal_before_page_flush(nullptr);
    
    for (size_t i = 0; i < pool_size_; i++) {
        Page* page = &pages_[i];
        if (page->get_page_id().fd == fd && page->get_page_id().page_no != INVALID_PAGE_ID
            && page->is_dirty()) {
            // 只刷脏页：干净页与磁盘内容一致，无需重写。
            // 静态检查点每次都重写全部页会造成几百 MB 的冗余 I/O（每次 ~十几秒停顿），
            // 只刷脏页可把单次检查点开销降一个数量级。
            disk_manager_->write_page(page->get_page_id().fd, page->get_page_id().page_no, 
                                     page->get_data(), PAGE_SIZE);
            page->is_dirty_ = false;
        }
    }
}