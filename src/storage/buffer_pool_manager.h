/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#pragma once
#include <fcntl.h>
#include <unistd.h>

#include <cassert>
#include <list>
#include <unordered_map>
#include <vector>

#include "disk_manager.h"
#include "errors.h"
#include "page.h"
#include "replacer/lru_replacer.h"
#include "replacer/replacer.h"

class BufferPoolManager {
   private:
    // 分片数量，必须是 2 的幂（用位与做取模）。
    // 将缓冲池拆成 NUM_SHARDS 个互相独立的分片，每个分片有自己的
    // page_table_ / free_list_ / replacer_ / latch_。页面按 PageIdHash 路由到固定分片，
    // 不同分片的操作（含磁盘 I/O）可完全并发，从而消除单一全局 latch_ 的串行瓶颈。
    // 由于已改用 pread/pwrite（线程安全的定位读写），不同分片同时做 I/O 是安全的。
    static constexpr size_t NUM_SHARDS = 16;

    // 单个分片：持有一部分帧的元数据与并发控制。
    struct Shard {
        std::unordered_map<PageId, frame_id_t, PageIdHash> page_table_;  // 该分片内 PageId -> 帧号
        std::list<frame_id_t> free_list_;                                // 该分片的空闲帧链表
        Replacer *replacer_ = nullptr;                                   // 该分片独立的置换器
        std::mutex latch_;                                               // 该分片的并发控制
    };

    size_t pool_size_;      // buffer_pool中可容纳页面的个数，即帧的个数
    Page *pages_;           // buffer_pool中的Page对象数组，在构造空间中申请内存空间，在析构函数中释放，大小为BUFFER_POOL_SIZE
    DiskManager *disk_manager_;
    Shard shards_[NUM_SHARDS];  // 分片数组

    // 根据 PageId 计算其所属分片下标。
    static inline size_t shard_index(const PageId &page_id) {
        return PageIdHash{}(page_id) & (NUM_SHARDS - 1);
    }

   public:
    BufferPoolManager(size_t pool_size, DiskManager *disk_manager)
        : pool_size_(pool_size), disk_manager_(disk_manager) {
        // 为buffer pool分配一块连续的内存空间
        pages_ = new Page[pool_size_];
        // 每个分片一个独立的置换器；帧号 i 归属分片 (i % NUM_SHARDS)。
        // 该归属关系是固定的：某帧被分配后，其承载页面的 PageId 也会路由到同一分片，
        // 因此帧永远只在其所属分片内流转，元数据不会跨分片。
        for (size_t s = 0; s < NUM_SHARDS; ++s) {
            shards_[s].replacer_ = new LRUReplacer(pool_size_);
        }
        // 初始化时，所有的page都在各自分片的free_list_中
        for (size_t i = 0; i < pool_size_; ++i) {
            shards_[i % NUM_SHARDS].free_list_.emplace_back(static_cast<frame_id_t>(i));
        }
    }

    ~BufferPoolManager() {
        delete[] pages_;
        for (size_t s = 0; s < NUM_SHARDS; ++s) {
            delete shards_[s].replacer_;
        }
    }

    /**
     * @description: 将目标页面标记为脏页
     * @param {Page*} page 脏页
     */
    static void mark_dirty(Page* page) { page->is_dirty_ = true; }

   public: 
    Page* fetch_page(PageId page_id);

    bool unpin_page(PageId page_id, bool is_dirty);

    bool flush_page(PageId page_id);

    Page* new_page(PageId* page_id);

    bool delete_page(PageId page_id);

    void flush_all_pages(int fd);

   private:
    bool find_victim_page(Shard& shard, frame_id_t* frame_id);

    void update_page(Shard& shard, Page* page, PageId new_page_id, frame_id_t new_frame_id);
};