/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

// ============================================================================
// 文件头注释（2026 备赛注释工程：仅增加注释，未改动任何代码）
// ----------------------------------------------------------------------------
// 文件作用：BufferPoolManager 实现。含分片页表（64 shard）、per-frame 锁、
//   free_list / slow_path 锁等并发结构；fetch/unpin/new/delete/evict 全流程。
// 声明与锁序说明见 buffer_pool_manager.h（B2-1 段）。
// ============================================================================

#include "buffer_pool_manager.h"
#include "recovery/log_manager.h"

// ============================================================
// B2-1 分片路由辅助
// ============================================================

// B2-1 分片路由：hash(PageId) % 分片数（池 < 64 帧时退化为单片）
size_t BufferPoolManager::page_table_shard_for(const PageId &page_id) const {
    return std::hash<PageId>()(page_id) % page_table_shard_count_;
}

// 取 PageId 所在分片的页表引用（调用方须持 page_table_latch_for 对应的锁）
std::unordered_map<PageId, frame_id_t, PageIdHash> &BufferPoolManager::page_table_for(const PageId &page_id) {
    return page_table_shards_[page_table_shard_for(page_id)].table;
}

// 取 PageId 所在分片的页表锁（保护分片内映射的一致性）
std::mutex &BufferPoolManager::page_table_latch_for(const PageId &page_id) {
    return page_table_shards_[page_table_shard_for(page_id)].latch;
}

// 取 PageId 所在分片的加载锁（串行化同片 miss 页面的磁盘加载，防止同一页被加载进两个帧）
std::mutex &BufferPoolManager::page_load_latch_for(const PageId &page_id) {
    return page_load_shards_[page_table_shard_for(page_id)].latch;
}

/**
 * @description: 从free_list或replacer中得到可淘汰帧页的 *frame_id
 * @return {bool} true: 可替换帧查找成功 , false: 可替换帧查找失败
 * @param {frame_id_t*} frame_id 帧页id指针,返回成功找到的可替换帧id
 */
bool BufferPoolManager::find_victim_page(frame_id_t* frame_id) {
    {
        // free_list_ 由独立互斥保护，与分片页表解耦
        std::scoped_lock lock{free_list_latch_};
        if (!free_list_.empty()) {
            *frame_id = free_list_.front();
            free_list_.pop_front();
            return true;
        }
    }
    // 空闲帧耗尽：从 replacer 取 unpinned 帧（replacer 内部自带互斥）
    return replacer_->victim(frame_id);
}

/**
 * @description: 从buffer pool获取需要的页。
 *              如果页表中存在page_id（说明该page在缓冲池中），并且pin_count++。
 *              如果页表不存在page_id（说明该page在磁盘中），则找缓冲池victim page，将其替换为磁盘中读取的page，pin_count置1。
 * @return {Page*} 若获得了需要的页则将其返回，否则返回nullptr
 * @param {PageId} page_id 需要获取的页的PageId
 */
Page* BufferPoolManager::fetch_page(PageId page_id) {
    // 1. 快路径：shard 锁查表命中，frame 锁内 pin（fetch 即 pin）
    {
        std::scoped_lock shard_lock{page_table_latch_for(page_id)};
        auto &table = page_table_for(page_id);
        auto it = table.find(page_id);
        if (it != table.end()) {
            frame_id_t frame_id = it->second;
            std::scoped_lock frame_lock{frame_latches_[frame_id]};
            Page *page = &pages_[frame_id];
            if (page->pin_count_ == 0) {
                // 帧在 replacer 中（unpinned），先摘除
                replacer_->pin(frame_id);
            }
            page->pin_count_++;
            return page;
        }
    }

    // 2. 未命中：per-shard load 锁串行化本片磁盘加载（double-check），
    //    防止同一页被并发加载进两个帧；load 锁一直持有到映射发布完成。
    std::scoped_lock load_lock{page_load_latch_for(page_id)};
    {
        std::scoped_lock shard_lock{page_table_latch_for(page_id)};
        auto &table = page_table_for(page_id);
        auto it = table.find(page_id);
        if (it != table.end()) {
            frame_id_t frame_id = it->second;
            std::scoped_lock frame_lock{frame_latches_[frame_id]};
            Page *page = &pages_[frame_id];
            if (page->pin_count_ == 0) {
                replacer_->pin(frame_id);
            }
            page->pin_count_++;
            return page;
        }
    }

    // 3. 真正 miss：找 victim 帧，驱逐旧页、读入目标页并发布映射。
    //    victim 帧（无论来自 free_list 还是 replacer）被我们独占：
    //    不在页表（或已摘除）、不在 replacer，因此 id_ 在验证期间稳定。
    frame_id_t frame_id;
    while (find_victim_page(&frame_id)) {
        Page *page = &pages_[frame_id];
        PageId old_page_id = page->get_page_id();

        // 3.1 空闲帧：无旧映射，直接初始化 + 读盘 + 发布。
        // 锁序必须与全局一致（shard → frame）：原先此处 frame → shard 与
        // unpin/flush/set_page_lsn/delete_page 的 shard → frame 构成反向锁序，
        // TSan 已报 lock-order-inversion（潜在死锁），并发下可致整机挂起。
        if (old_page_id.page_no == INVALID_PAGE_ID) {
            std::scoped_lock shard_lock{page_table_latch_for(page_id)};
            std::scoped_lock frame_lock{frame_latches_[frame_id]};
            page->reset_memory();
            page->id_ = page_id;
            page->is_dirty_ = false;
            page->pin_count_ = 1;
            disk_manager_->read_page(page_id.fd, page_id.page_no, page->get_data(), PAGE_SIZE);
            page_table_for(page_id)[page_id] = frame_id;
            return page;
        }

        // 3.2 被占用帧：old shard 锁 + frame 锁下验证映射仍然有效（未被重新 pin/换页）
        bool need_flush = false;
        {
            std::scoped_lock shard_lock{page_table_latch_for(old_page_id)};
            auto &old_table = page_table_for(old_page_id);
            auto it = old_table.find(old_page_id);
            if (it == old_table.end() || it->second != frame_id || page->pin_count_ != 0) {
                // 验证失败：若帧仍为 unpinned，归还给 replacer（自带去重）
                if (page->pin_count_ == 0) {
                    replacer_->unpin(frame_id);
                }
                continue;
            }
            need_flush = page->is_dirty_;
            // 防御性从 replacer 摘除（victim 后若被重新 unpin 可能已回队）
            if (page->pin_count_ == 0) {
                replacer_->pin(frame_id);
            }
            // 从旧映射摘除（fetch 该旧页的并发线程将转 miss 并从磁盘重新加载）
            old_table.erase(old_page_id);
        }

        // 3.3 刷脏（WAL 先行：只刷该页对应的日志段）→ 重置帧 → 读入目标页 → 新 shard 锁发布映射
        {
            std::scoped_lock frame_lock{frame_latches_[frame_id]};
            if (need_flush) {
                if (log_manager_ != nullptr) {
                    log_manager_->flush_log_to_disk_until(page->get_page_lsn());
                }
                disk_manager_->write_page(old_page_id.fd, old_page_id.page_no, page->get_data(), PAGE_SIZE);
                page->is_dirty_ = false;
            }
            page->reset_memory();
            page->id_ = page_id;
            page->is_dirty_ = false;
            page->pin_count_ = 1;
            disk_manager_->read_page(page_id.fd, page_id.page_no, page->get_data(), PAGE_SIZE);
            std::scoped_lock shard_lock{page_table_latch_for(page_id)};
            page_table_for(page_id)[page_id] = frame_id;
        }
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
    // shard 锁定位帧 → frame 锁内自减 pin_count 并设置脏标记
    std::scoped_lock shard_lock{page_table_latch_for(page_id)};
    auto &table = page_table_for(page_id);
    auto it = table.find(page_id);
    if (it == table.end()) {
        return false;
    }

    frame_id_t frame_id = it->second;
    std::scoped_lock frame_lock{frame_latches_[frame_id]};
    Page *page = &pages_[frame_id];

    if (page->pin_count_ <= 0) {
        return false;
    }

    page->pin_count_--;
    if (page->pin_count_ == 0) {
        // 归零：加入 replacer（自带去重）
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
    std::scoped_lock shard_lock{page_table_latch_for(page_id)};
    auto &table = page_table_for(page_id);
    auto it = table.find(page_id);
    if (it == table.end()) {
        return false;
    }

    frame_id_t frame_id = it->second;
    std::scoped_lock frame_lock{frame_latches_[frame_id]};
    Page *page = &pages_[frame_id];

    // WAL 先行：只刷该页对应的日志段（按页 LSN 判定，消除整缓冲 flush 热点）
    if (log_manager_ != nullptr) {
        log_manager_->flush_log_to_disk_until(page->get_page_lsn());
    }
    disk_manager_->write_page(page_id.fd, page_id.page_no, page->get_data(), PAGE_SIZE);

    page->is_dirty_ = false;

    return true;
}

/**
 * @description: 设置目标页的 redo LSN（B2-2）。写路径生成 WAL 日志后立即调用，
 * 使驱逐该脏页时按页 LSN 精确刷 WAL。页不在缓冲池时返回 false（该页已落盘，
 * 其内容由后续事务自身的 WAL 保证，无需设置）。
 * @return {bool} 成功设置返回 true，否则返回 false
 */
bool BufferPoolManager::set_page_lsn(PageId page_id, lsn_t page_lsn) {
    std::scoped_lock shard_lock{page_table_latch_for(page_id)};
    auto &table = page_table_for(page_id);
    auto it = table.find(page_id);
    if (it == table.end()) {
        return false;
    }

    frame_id_t frame_id = it->second;
    std::scoped_lock frame_lock{frame_latches_[frame_id]};
    Page *page = &pages_[frame_id];
    page->set_page_lsn(page_lsn);
    return true;
}

/**
 * @description: 创建一个新的page，即从磁盘中移动一个新建的空page到缓冲池某个位置。
 * @return {Page*} 返回新创建的page，若创建失败则返回nullptr
 * @param {PageId*} page_id 当成功创建一个新的page时存储其page_id
 */
Page* BufferPoolManager::new_page(PageId* page_id) {
    // 慢路径串行化：分配页号（fd2pageno_ 自增）与帧状态切换需原子可见
    std::scoped_lock slow_lock{slow_path_latch_};

    frame_id_t frame_id;
    while (find_victim_page(&frame_id)) {
        Page *page = &pages_[frame_id];
        PageId old_page_id = page->get_page_id();
        bool need_flush = false;

        if (old_page_id.page_no == INVALID_PAGE_ID) {
            // 空闲帧：独占，无需摘除旧映射
        } else {
            // 占用帧：old shard 锁 + frame 锁验证后摘除旧映射
            std::scoped_lock shard_lock{page_table_latch_for(old_page_id)};
            std::scoped_lock frame_lock{frame_latches_[frame_id]};
            auto &old_table = page_table_for(old_page_id);
            auto it = old_table.find(old_page_id);
            if (it == old_table.end() || it->second != frame_id || page->pin_count_ != 0) {
                if (page->pin_count_ == 0) {
                    replacer_->unpin(frame_id);
                }
                continue;
            }
            need_flush = page->is_dirty_;
            if (page->pin_count_ == 0) {
                replacer_->pin(frame_id);
            }
            old_table.erase(old_page_id);
        }

        // 分配新页号（帧已独占，此期间无并发访问）
        page_id->page_no = disk_manager_->allocate_page(page_id->fd);

        {
            // 锁序统一为 shard → frame（与 unpin/flush/set_page_lsn/delete_page
            // 一致）。原先此处 frame → shard 构成与全局相反的顺序，TSan 报
            // lock-order-inversion：new_page 持 frame 等 shard、unpin 持 shard
            // 等 frame 可形成死锁环，表现为批次 60s 超时（官方 StockLevel FAIL）。
            std::scoped_lock shard_lock{page_table_latch_for(*page_id)};
            std::scoped_lock frame_lock{frame_latches_[frame_id]};
            if (need_flush) {
                if (log_manager_ != nullptr) {
                    log_manager_->flush_log_to_disk_until(page->get_page_lsn());
                }
                disk_manager_->write_page(old_page_id.fd, old_page_id.page_no, page->get_data(), PAGE_SIZE);
                page->is_dirty_ = false;
            }
            page->reset_memory();
            page->id_ = *page_id;
            page->is_dirty_ = false;
            page->pin_count_ = 1;
            page_table_for(*page_id)[*page_id] = frame_id;
        }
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
    // 慢路径串行化：防止与 new_page 并发分配页号时状态错乱
    std::scoped_lock slow_lock{slow_path_latch_};

    frame_id_t frame_id = INVALID_FRAME_ID;
    Page *page = nullptr;
    bool need_flush = false;
    {
        std::scoped_lock shard_lock{page_table_latch_for(page_id)};
        auto &table = page_table_for(page_id);
        auto it = table.find(page_id);
        if (it == table.end()) {
            disk_manager_->deallocate_page(page_id.page_no);
            return true;
        }

        frame_id = it->second;
        std::scoped_lock frame_lock{frame_latches_[frame_id]};
        page = &pages_[frame_id];
        if (page->pin_count_ != 0) {
            return false;
        }

        need_flush = page->is_dirty_;
        if (page->pin_count_ == 0) {
            replacer_->pin(frame_id);  // 从 replacer 摘除
        }
        table.erase(page_id);
    }
    {
        std::scoped_lock frame_lock{frame_latches_[frame_id]};
        if (need_flush) {
            if (log_manager_ != nullptr) {
                // WAL 先行：只刷该页对应的日志段（按页 LSN 判定，与 fetch 驱逐/flush_page 一致）
                log_manager_->flush_log_to_disk_until(page->get_page_lsn());
            }
            disk_manager_->write_page(page_id.fd, page_id.page_no, page->get_data(), PAGE_SIZE);
        }
        page->reset_memory();
        page->id_ = PageId{.fd = -1, .page_no = INVALID_PAGE_ID};
        page->is_dirty_ = false;
        page->pin_count_ = 0;
    }
    {
        std::scoped_lock free_lock{free_list_latch_};
        free_list_.push_back(frame_id);
    }
    disk_manager_->deallocate_page(page_id.page_no);

    return true;
}

/**
 * @description: 将buffer_pool中的所有页写回到磁盘
 * @param {int} fd 文件句柄
 */
void BufferPoolManager::flush_all_pages(int fd) {
    // 逐 shard 收集候选脏页（shard 锁 → frame 锁，锁序一致），同时统计
    // 脏页的最大 redo LSN——批量刷盘只刷到该 LSN 对应的日志段（WAL 先行）。
    // 索引页/文件头页未设置页 LSN（data_[0..7] 是 header 内容），其"垃圾 LSN"
    // 若恰大于 persist_lsn_ 只会多刷一次日志缓冲，绝不导致少刷（单缓冲全量写盘）。
    std::vector<std::pair<PageId, frame_id_t>> candidates;
    lsn_t max_page_lsn = INVALID_LSN;
    for (size_t shard_idx = 0; shard_idx < page_table_shard_count_; ++shard_idx) {
        std::scoped_lock shard_lock{page_table_shards_[shard_idx].latch};
        for (auto &entry : page_table_shards_[shard_idx].table) {
            if (fd >= 0 && entry.first.fd != fd) {
                continue;
            }
            frame_id_t frame_id = entry.second;
            std::scoped_lock frame_lock{frame_latches_[frame_id]};
            Page *page = &pages_[frame_id];
            if (page->get_page_id() == entry.first && page->is_dirty()) {
                candidates.emplace_back(entry.first, frame_id);
                lsn_t plsn = page->get_page_lsn();
                if (plsn > max_page_lsn) {
                    max_page_lsn = plsn;
                }
            }
        }
    }

    // WAL 先行：无脏页则无需刷日志；否则只刷到最大页 LSN 对应日志段
    if (log_manager_ != nullptr && max_page_lsn != INVALID_LSN) {
        log_manager_->flush_log_to_disk_until(max_page_lsn);
    }

    // 逐帧刷盘：仅刷脏页（干净页与磁盘内容一致，无需重写），跳过中途被换页的候选
    for (auto &[page_id, frame_id] : candidates) {
        std::scoped_lock frame_lock{frame_latches_[frame_id]};
        Page *page = &pages_[frame_id];
        if (page->get_page_id() == page_id && page->is_dirty()) {
            disk_manager_->write_page(page_id.fd, page_id.page_no, page->get_data(), PAGE_SIZE);
            page->is_dirty_ = false;
        }
    }
}
