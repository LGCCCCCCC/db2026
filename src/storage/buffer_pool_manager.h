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
// ============================================================================
// 文件头注释（2026 备赛注释工程：仅增加注释，未改动任何代码）
// ----------------------------------------------------------------------------
// 文件作用：缓冲池管理器（BufferPoolManager）。内存页缓存核心：
//   fetch_page —— 按 PageId 取页（命中/缺页加载，加载即 pin）
//   unpin_page —— 减 pin 计数并标记 dirty
//   new_page / delete_page —— 分配/回收页
//   驱逐策略接入 LRUReplacer；WAL 先行（脏页落盘前通知 LogManager）。
//   本文件内含"B2-1 去整池锁"的分片页表 + per-frame 锁设计说明（见下）。
// 实现见 buffer_pool_manager.cpp。
// ============================================================================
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

class LogManager;  // 仅指针引用，用于驱逐前强制 WAL 先行

/**
 * B2-1：缓冲池去整池锁。
 *
 * 用 64 个 PageTableShard（每片独立 mutex + unordered_map）替换单页表 +
 * 整池 latch_；帧元数据（pin_count_/is_dirty_/id_）由 per-frame 锁
 * frame_latches_[pool_size] 保护；未命中页加载由 per-shard load 锁串行化
 * （double-check，防止同一页被并发加载到两个帧）。
 *
 * 锁序（与一致）：
 *   - 查表/解pin/刷页：page_table_shard.latch → frame_latch
 *   - 驱逐换页：old shard.latch → frame_latch → 验证 → 摘除旧映射 →
 *               frame_latch → 刷脏/读盘 → new shard.latch 发布映射
 *   - free_list 由 free_list_latch_ 保护；new_page/delete_page 走 slow_path_latch_
 *
 * 关键不变量：fetch 即 pin；pin_count_ == 0 的已映射帧必然已入 replacer
 * （replacer_->pin 从 replacer 摘除、replacer_->unpin 加入，LRUReplacer 自带去重）。
 */
class BufferPoolManager {
   private:
    size_t pool_size_;      // buffer_pool中可容纳页面的个数，即帧的个数
    Page *pages_;           // buffer_pool中的Page对象数组，在构造空间中申请内存空间，在析构函数中释放，大小为BUFFER_POOL_SIZE
    // 分片页表：hash(PageId) % 64 路由。每片独立互斥，消除整池锁热点。
    struct alignas(64) PageTableShard {
        std::mutex latch;
        std::unordered_map<PageId, frame_id_t, PageIdHash> table;
    };
    std::unique_ptr<PageTableShard[]> page_table_shards_;
    size_t page_table_shard_count_{1};
    std::list<frame_id_t> free_list_;   // 空闲帧编号的链表
    DiskManager *disk_manager_;
    Replacer *replacer_;
    std::mutex free_list_latch_;        // 保护 free_list_（空闲帧链表）
    std::mutex slow_path_latch_;        // new_page/delete_page 串行化（含 allocate_page 状态变更）
    struct alignas(64) PageLoadShard {  // 每片一个加载互斥，串行化同片页面的磁盘加载
        std::mutex latch;
    };
    std::unique_ptr<PageLoadShard[]> page_load_shards_;
    std::unique_ptr<std::mutex[]> frame_latches_;   // per-frame 锁：保护 pin_count_/is_dirty_/id_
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
        // B2-1：池小于 64 帧时退化为单片（等价于全局页表锁），否则 64 片
        page_table_shard_count_ = pool_size_ < 64 ? 1 : 64;
        page_table_shards_ = std::make_unique<PageTableShard[]>(page_table_shard_count_);
        page_load_shards_ = std::make_unique<PageLoadShard[]>(page_table_shard_count_);
        frame_latches_ = std::make_unique<std::mutex[]>(pool_size_);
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
    /** @brief 按 PageId 取页：命中即 pin；未命中则驱逐 victim 帧并从磁盘加载 */
    Page* fetch_page(PageId page_id);

    /** @brief 取消固定：pin_count 减一，归零时加入 replacer 并可标记脏 */
    bool unpin_page(PageId page_id, bool is_dirty);

    /** @brief 将目标页立即写回磁盘（WAL 先行：先刷该页对应日志段） */
    bool flush_page(PageId page_id);

    /**
     * @description: 设置目标页的 redo LSN（页首 8 字节）。写路径在生成 WAL 日志后
     * 立即调用，使驱逐该脏页时可按页 LSN 精确刷 WAL（flush_log_to_disk_until）。
     * @param {PageId} page_id 目标页
     * @param {lsn_t} page_lsn 该页最近一次修改对应的 WAL LSN
     * @return {bool} 页在缓冲池中且成功设置则返回 true，否则返回 false
     */
    bool set_page_lsn(PageId page_id, lsn_t page_lsn);

    /** @brief 分配一个新页：slow_path 串行化下取 victim 帧并分配新页号 */
    Page* new_page(PageId* page_id);

    /** @brief 删除目标页：pin 归零则摘除映射并回收入空闲链表 */
    bool delete_page(PageId page_id);

    /** @brief 将指定 fd 的所有脏页写回磁盘（逐分片收集候选，WAL 先行） */
    void flush_all_pages(int fd);

   private:
    // B2-1 分片路由辅助
    /** @brief 计算 PageId 对应的分片下标（hash % 分片数） */
    size_t page_table_shard_for(const PageId &page_id) const;

    /** @brief 获取 PageId 所在分片的页表引用 */
    std::unordered_map<PageId, frame_id_t, PageIdHash> &page_table_for(const PageId &page_id);

    /** @brief 获取 PageId 所在分片的页表锁 */
    std::mutex &page_table_latch_for(const PageId &page_id);

    /** @brief 获取 PageId 所在分片的加载锁（串行化同片 miss 页面加载） */
    std::mutex &page_load_latch_for(const PageId &page_id);

    /** @brief 从 free_list 或 replacer 取一个可淘汰帧（B2-1） */
    bool find_victim_page(frame_id_t* frame_id);
};