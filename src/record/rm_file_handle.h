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
// 文件作用：数据文件页级句柄（RmFileHandle）。对单个 .rm 文件提供：
//   RmPageHandle —— 页封装（页头：位图/空闲槽/下一条记录指针 + 槽位数据区）
//   get_record / insert_record / delete_record / update_record —— 记录 CRUD
//   scan_records —— 高效全表扫描（每页 fetch 一次批量回调）
// 记录槽位用位图管理（Bitmap），页头记录 first_free_slot 加速分配。
// 实现见 rm_file_handle.cpp。
// ============================================================================

#include <assert.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <unordered_set>

#include "bitmap.h"
#include "common/context.h"
#include "common/writer_preferred_shared_mutex.h"
#include "rm_defs.h"

class RmManager;

/* 对表数据文件中的页面进行封装 */
struct RmPageHandle {
    const RmFileHdr *file_hdr;  // 当前页面所在文件的文件头指针
    Page *page;                 // 页面的实际数据，包括页面存储的数据、元信息等
    RmPageHdr *page_hdr;        // page->data的第一部分，存储页面元信息，指针指向首地址，长度为sizeof(RmPageHdr)
    char *bitmap;               // page->data的第二部分，存储页面的bitmap，指针指向首地址，长度为file_hdr->bitmap_size
    char *slots;                // page->data的第三部分，存储表的记录，指针指向首地址，每个slot的长度为file_hdr->record_size

    // 构造函数：由文件头与页指针定位页头/位图/槽位数据区三个区域
    RmPageHandle(const RmFileHdr *fhdr_, Page *page_) : file_hdr(fhdr_), page(page_) {
        page_hdr = reinterpret_cast<RmPageHdr *>(page->get_data() + page->OFFSET_PAGE_HDR);
        bitmap = page->get_data() + sizeof(RmPageHdr) + page->OFFSET_PAGE_HDR;
        slots = bitmap + file_hdr->bitmap_size;
    }

    // 返回指定slot_no的slot存储收地址
    char* get_slot(int slot_no) const {
        return slots + slot_no * file_hdr->record_size;  // slots的首地址 + slot个数 * 每个slot的大小(每个record的大小)
    }
};

/* 每个RmFileHandle对应一个表的数据文件，里面有多个page，每个page的数据封装在RmPageHandle中 */
class RmFileHandle {      
    friend class RmScan;    
    friend class RmManager;

   private:
    DiskManager *disk_manager_;
    BufferPoolManager *buffer_pool_manager_;
    int fd_;        // 打开文件后产生的文件句柄
    RmFileHdr file_hdr_;    // 文件头，维护当前表文件的元数据
    // 写者优先共享锁：读路径（get_record/is_record/get_file_hdr）持共享锁并行，
    // 写路径（insert/delete/update/publish）持排他锁。对齐
    //  的 RmFileHandle::latch_ —— 同一张表的并发点查不再互为串行。
    // 锁序（RM.latch_ → version_shard_latch → latch_）与排他时代完全一致，
    // 仅把读获取从"排他"放宽为"共享"，不改变任何嵌套/顺序关系。
    mutable WriterPreferredSharedMutex latch_;      // 保护并发 insert/delete/update 对 file_hdr_ 和页面的修改

    // 「待发布插入」集合：物理行已写入 slot、但 MVCC 版本链尚未建立的 rid。
    // 这段窗口内该行对外必须不可见，否则并发扫描会走 get_visible_version 的
    // "无版本链 → 读物理文件" 回退分支，把一条未提交的插入当作已提交数据读出来（脏读）。
    // 与 bitmap 同由 latch_ 保护，故"行存在性"判定是原子的。
    std::unordered_set<uint64_t> pending_inserts_;

    static uint64_t pending_key(const Rid &rid) {
        return (static_cast<uint64_t>(static_cast<uint32_t>(rid.page_no)) << 32) |
               static_cast<uint32_t>(rid.slot_no);
    }

    // 判断 rid 是否为「待发布插入」（调用方须持 latch_；集合为空时 O(1) 短路）
    bool is_pending_nolock(const Rid &rid) const {
        return !pending_inserts_.empty() && pending_inserts_.count(pending_key(rid)) != 0;
    }

   public:
    RmFileHandle(DiskManager *disk_manager, BufferPoolManager *buffer_pool_manager, int fd)
        : disk_manager_(disk_manager), buffer_pool_manager_(buffer_pool_manager), fd_(fd) {
        // 注意：这里从磁盘中读出文件描述符为fd的文件的file_hdr，读到内存中
        // 这里实际就是初始化file_hdr，只不过是从磁盘中读出进行初始化
        // init file_hdr_
        disk_manager_->read_page(fd, RM_FILE_HDR_PAGE, (char *)&file_hdr_, sizeof(file_hdr_));
        // disk_manager管理的fd对应的文件中，设置从file_hdr_.num_pages开始分配page_no
        disk_manager_->set_fd2pageno(fd, file_hdr_.num_pages);
    }

    RmFileHdr get_file_hdr() {
        // C1：file_hdr_ 由写路径（insert/delete/update/create_new_page_handle）在
        // latch_ 内修改，此处无锁读拷贝会与写路径竞争，改为共享锁内拷贝。
        std::shared_lock<WriterPreferredSharedMutex> guard(latch_);
        return file_hdr_;
    }
    /** @return 文件句柄（fd） */
    int GetFd() { return fd_; }
    
    // 将文件头刷写到磁盘
    void flush_file_hdr() {
        disk_manager_->write_page(fd_, RM_FILE_HDR_PAGE, (char*)&file_hdr_, sizeof(file_hdr_));
    }

    // 崩溃恢复专用：以磁盘文件实际大小为准修正内存中的文件头（num_pages），
    // 丢弃 buffer pool 中可能未落盘的页分配信息，保证全表扫描（重建索引）
    // 能覆盖所有已落盘的数据页。崩溃时新分配的页若已随脏页驱逐落盘但文件头
    // 未刷写，磁盘文件头的 num_pages 会小于实际页数，导致扫描漏页。
    void rebuild_file_hdr_from_disk();

    /* 判断指定位置上是否已经存在一条记录，通过Bitmap来判断 */
    bool is_record(const Rid &rid) const {
        std::shared_lock<WriterPreferredSharedMutex> guard(latch_);
        if (is_pending_nolock(rid)) return false;  // 版本链建立前视作不存在
        RmPageHandle page_handle = fetch_page_handle(rid.page_no);
        bool result = Bitmap::is_set(page_handle.bitmap, rid.slot_no);
        buffer_pool_manager_->unpin_page(PageId{fd_, rid.page_no}, false);
        return result;
    }

    std::unique_ptr<RmRecord> get_record(const Rid &rid, Context *context) const;

    // 崩溃恢复专用：全表扫描。每页只 fetch 一次，对每个 bitmap 置位的槽位调用
    // fn(slot_data, rid)，避免 RmScan + get_record 逐条 fetch_page / 堆分配的开销
    // （千万级行重建索引时这是收集阶段的关键加速）。
    void scan_records(const std::function<void(const char *, const Rid &)> &fn) const;

    /**
     * @param can_reuse 可选谓词：判断某个空闲 slot 是否允许被本次插入复用。
     *        MVCC 下由 InsertExecutor 传入 MvccManager::is_rid_reusable，
     *        用于避免复用"已物理删除但版本链仍被活跃快照需要"的槽位
     *        （槽位复用会让 Rid 身份漂移，导致跨事务 DELETE 写写冲突漏判）。
     *        传 nullptr 表示任意空闲 slot 均可复用（非 MVCC 路径、恢复、load data）。
     * @param defer_visibility 为 true 时，新行登记为「待发布」，在 publish_insert 之前
     *        对 is_record/get_record 表现为不存在。MVCC 下由 InsertExecutor 传 true，
     *        待版本链建立后再发布，避免未提交插入被并发扫描脏读。
     * @param keep_pinned 为 true 时，物理写完成后【不】unpin 目标页（pin_count 保持 ≥1），
     *        由调用方在"WAL 日志追加 + set_page_lsn"完成之后显式 unpin。
     *        用于关闭「物理写已落盘但 WAL 仍在内存缓冲」的页驱逐窗口：
     *        驱逐路径按页 LSN 刷日志，若页在 set_page_lsn 前被普通（非检查点）驱逐落盘，
     *        新行将无 WAL 记录可撤销 → SIGKILL 后幽灵行残留（post-crash COUNT 偏多）。
     */
    Rid insert_record(char *buf, Context *context,
                      const std::function<bool(const Rid &)> *can_reuse = nullptr,
                      bool defer_visibility = false,
                      bool keep_pinned = false);

    /* 发布一条 defer_visibility 插入的记录，使其对外可见 */
    void publish_insert(const Rid &rid) {
        std::lock_guard<WriterPreferredSharedMutex> guard(latch_);
        pending_inserts_.erase(pending_key(rid));
    }

    void insert_record(const Rid &rid, char *buf);

    // keep_pinned 语义同 insert_record：为 true 时物理写后不 unpin 目标页，
    // 由调用方在 WAL 日志追加 + set_page_lsn 完成后显式 unpin（关闭驱逐窗口）。
    void delete_record(const Rid &rid, Context *context, bool keep_pinned = false);

    void update_record(const Rid &rid, char *buf, Context *context, bool keep_pinned = false);

    RmPageHandle create_new_page_handle();

    RmPageHandle fetch_page_handle(int page_no) const;

   private:
    RmPageHandle create_page_handle();

    void release_page_handle(RmPageHandle &page_handle);

    // 将 page_no 从空闲页链中摘除（调用方须持 latch_）。页不在链中时为无害空操作。
    // 用于维护"链中页必有空闲槽"的不变量：insert_record(rid, buf) 填满最后一槽时必须摘链，
    // 否则页满仍留链 → 后续 delete_record 的 release_page_handle 会把它再次头插 → 链成环 →
    // insert_record 主遍历死循环（32 客户端 TPC-C 全表冻结根因）。
    void unlink_free_page(int page_no);
};