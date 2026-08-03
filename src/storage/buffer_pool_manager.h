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
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "disk_manager.h"
#include "errors.h"
#include "page.h"
#include "replacer/lru_replacer.h"
#include "replacer/replacer.h"

class LogManager;  // 仅指针成员，避免循环包含

class BufferPoolManager {
   private:
    size_t pool_size_;      // buffer_pool中可容纳页面的个数，即帧的个数
    Page *pages_;           // buffer_pool中的Page对象数组，在构造空间中申请内存空间，在析构函数中释放，大小为BUFFER_POOL_SIZE
    std::unordered_map<PageId, frame_id_t, PageIdHash> page_table_; // 帧号和页面号的映射哈希表，用于根据页面的PageId定位该页面的帧编号
    std::list<frame_id_t> free_list_;   // 空闲帧编号的链表
    DiskManager *disk_manager_;
    Replacer *replacer_;    // buffer_pool的置换策略，当前赛题中为LRU置换策略
    LogManager *log_manager_ = nullptr;  // WAL 写前屏障：脏页落盘前先刷日志

    // ==================== 并发控制（替代单一全局 latch_）====================
    // 背景：云端 TPC-C 数据量（约 4-5GB）大于缓冲池（3GB），运行中持续缺页淘汰；
    // 旧实现把"淘汰脏页写盘 + 读盘 + WAL 刷日志"全部放在一把全局 latch_ 内，
    // 32 客户端并发缺页时在单把锁上 convoy，单个 EXEC_BATCH 累计等待超过 60s
    // 响应截止（RMDB-BENCHMARK-TIMEOUT）。参考实现用分片页表锁 + 每帧锁 +
    // 每页加载锁让不同帧的磁盘 I/O 并发执行，从而消除 convoy。
    //
    // - page_table_latch_: 保护 page_table_ 与 free_list_。快速路径查找、发布/摘除
    //   页表映射、取空闲帧都在其下完成；临界区只含内存操作，不含磁盘 I/O。
    // - frame_latches_: 每帧一把锁，保护该帧的 id_/pin_count_/is_dirty_ 以及"帧转换"
    //   （淘汰旧页 + 装载新页）期间的排他所有权。磁盘 I/O 只在帧锁下执行，因此
    //   不同帧的 I/O 可并发。
    // - load_latches_: 按 PageId 分片的"页加载锁"。仅在 miss 路径获取，防止同一页
    //   被两个线程并发加载到不同帧（后发布的映射会覆盖前者，使前者成为孤儿帧泄漏）。
    //
    // 【帧转换不变量】任何处于转换中的帧（旧映射已摘除、新映射尚未发布）必须对
    // page_table_ 不可见。这样快速路径永远查不到转换中的帧、不会去等它的帧锁，
    // 避免"持页表锁等帧锁 ↔ 持帧锁等页表锁"的锁序死锁。
    std::mutex page_table_latch_;
    std::unique_ptr<std::mutex[]> frame_latches_;   // 每帧一把锁（见上方并发设计说明）
    static constexpr size_t kLoadShards = 64;
    std::unique_ptr<std::mutex[]> load_latches_;    // 分片"页加载锁"
    std::mutex &load_latch_for(const PageId &page_id);

   public:
    BufferPoolManager(size_t pool_size, DiskManager *disk_manager)
        : pool_size_(pool_size), disk_manager_(disk_manager) {
        // 为buffer pool分配一块连续的内存空间
        pages_ = new Page[pool_size_];
        // std::mutex 不可移动/拷贝：libstdc++（GCC 13）的 std::vector 无法容纳它
        // （reserve/resize 的扩容路径会在编译期实例化元素移动，static_assert 失败），
        // 故改用 unique_ptr<mutex[]>：new[] 默认构造、无元素移动，索引访问 O(1)。
        frame_latches_.reset(new std::mutex[pool_size_]);
        load_latches_.reset(new std::mutex[kLoadShards]);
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
            pages_[i].id_ = PageId{-1, INVALID_PAGE_ID};
        }
    }

    ~BufferPoolManager() {
        delete[] pages_;
        delete replacer_;
    }

    /**
     * @description: 将目标页面标记为脏页
     * @param {Page*} page 脏页
     */
    static void mark_dirty(Page* page) { page->is_dirty_ = true; }

    // 绑定日志管理器（构造时 LogManager 尚不存在，需在 rmdb.cpp 初始化后设置）
    void set_log_manager(LogManager *lm) { log_manager_ = lm; }

   public: 
    Page* fetch_page(PageId page_id);

    bool unpin_page(PageId page_id, bool is_dirty);

    bool flush_page(PageId page_id);

    Page* new_page(PageId* page_id);

    bool delete_page(PageId page_id);

    void flush_all_pages(int fd);

    // 记录"页最后一次被修改时对应的 WAL 记录 lsn"（由写路径 executor 在写日志后调用）。
    // 页不在缓冲池时返回 false（调用方忽略即可：未标记的页在屏障中按保守路径处理）。
    bool set_page_lsn(PageId page_id, lsn_t page_lsn);

   private:
    bool find_victim_page(frame_id_t* frame_id);

    // WAL 写前屏障：若当前帧持有脏数据，先把日志缓冲刷入 WAL 文件再写数据页。
    // 页 LSN 条件跳过：page 非空且其 page_lsn 已被写路径标记（>0）且已持久化
    // （persist_lsn_ >= page_lsn）时，直接返回，不刷日志。page==nullptr（批量刷盘）
    // 或 page_lsn==0（索引页等未标记页）时保守刷全部待刷日志。
    // 调用前提：已持有目标帧的 frame_latches_[frame_id]（与对应帧的修改互斥）。
    void ensure_wal_before_page_flush(Page *page);
};