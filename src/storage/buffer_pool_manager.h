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

class LogManager;  // 仅指针引用，用于驱逐前强制 WAL 先行

class BufferPoolManager {
   private:
    size_t pool_size_;      // buffer_pool中可容纳页面的个数，即帧的个数
    Page *pages_;           // buffer_pool中的Page对象数组，在构造空间中申请内存空间，在析构函数中释放，大小为BUFFER_POOL_SIZE
    std::unordered_map<PageId, frame_id_t, PageIdHash> page_table_; // 帧号和页面号的映射哈希表，用于根据页面的PageId定位该页面的帧编号
    std::list<frame_id_t> free_list_;   // 空闲帧编号的链表
    DiskManager *disk_manager_;
    Replacer *replacer_;    // buffer_pool的置换策略，当前赛题中为LRU置换策略
    std::mutex latch_;      // 用于共享数据结构的并发控制
    LogManager *log_manager_ = nullptr;  // 驱逐/刷盘脏页前先刷 WAL（WAL 先行规则）

   public:
    BufferPoolManager(size_t pool_size, DiskManager *disk_manager)
        : pool_size_(pool_size), disk_manager_(disk_manager) {
        // 为buffer pool分配一块连续的内存空间
        pages_ = new Page[pool_size_];
        // 可以被Replacer改变
        if (REPLACER_TYPE.compare("LRU"))
            replacer_ = new LRUReplacer(pool_size_);
        else if (REPLACER_TYPE.compare("CLOCK"))
            replacer_ = new LRUReplacer(pool_size_);
        else {
            replacer_ = new LRUReplacer(pool_size_);
        }
        // 初始化时，所有的page都在free_list_中
        for (size_t i = 0; i < pool_size_; ++i) {
            free_list_.emplace_back(static_cast<frame_id_t>(i));  // static_cast转换数据类型
        }
    }

    ~BufferPoolManager() {
        delete[] pages_;
        delete replacer_;
    }

    /**
     * @description: 注入日志管理器。任何脏页写盘（驱逐/显式刷盘）前必须先调用
     * log_manager_->flush_log_to_disk()，把内存日志缓冲写入 OS 文件缓存，
     * 保证"日志先于数据页落盘"（WAL 先行规则）：
     * 否则 SIGKILL 后数据页已在磁盘而对应 WAL 日志随进程内存丢失，
     * 恢复时无法 undo/redo，导致未提交修改生效（少行/残留）。
     */
    void set_log_manager(LogManager *log_manager) { log_manager_ = log_manager; }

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

    /**
     * @description: 从buffer_pool中删除指定fd的全部缓存页（关闭/删除文件前调用）。
     * 文件关闭后其 fd 可能被 OS 复用给新文件，若旧页仍残留在缓存中，按 {fd, page_no}
     * 查找会命中残留页（例如 drop 后重建同名表/索引时读到旧 B+ 树页，插入报
     * "Duplicate key violates unique index constraint"）。因此在关闭表/索引文件句柄时
     * 必须把该 fd 的所有缓存页一并驱逐，保证 fd 复用后读到的是磁盘上的新文件内容。
     * 仍被固定（pin_count>0）的页跳过不驱逐（正常关闭路径不应存在）。
     */
    void delete_all_pages(int fd);

   private:
    bool find_victim_page(frame_id_t* frame_id);

    void update_page(Page* page, PageId new_page_id, frame_id_t new_frame_id);
};