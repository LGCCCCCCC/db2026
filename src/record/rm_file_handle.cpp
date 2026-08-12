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
// 文件作用：RmFileHandle 页级记录操作实现：
//   scan_records —— 全表扫描（每页仅 fetch/unpin 一次的高效批量回调）
//   get_record / insert_record / delete_record / update_record —— 单记录 CRUD
//   create_new_page_handle —— 分配新记录页
// 声明见 record/rm_file_handle.h。
// ============================================================================

#include "rm_file_handle.h"

#include "common/diag.h"

/**
 * @description: 全表扫描，对每个有效槽位调用 fn(slot_data, rid)。
 * 每页只 fetch/unpin 一次，槽位数据直接取自页缓冲，避免逐条 get_record 的
 * 重复 fetch_page、锁与堆分配开销。
 */
void RmFileHandle::scan_records(const std::function<void(const char *, const Rid &)> &fn) const {
    for (int page_no = RM_FIRST_RECORD_PAGE; page_no < file_hdr_.num_pages; ++page_no) {
        RmPageHandle page_handle = fetch_page_handle(page_no);
        for (int slot_no = 0; slot_no < file_hdr_.num_records_per_page; ++slot_no) {
            if (Bitmap::is_set(page_handle.bitmap, slot_no)) {
                fn(page_handle.get_slot(slot_no), Rid{page_no, slot_no});
            }
        }
        buffer_pool_manager_->unpin_page(PageId{fd_, page_no}, false);
    }
}

/**
 * @description: 获取当前表中记录号为rid的记录
 * @param {Rid&} rid 记录号，指定记录的位置
 * @param {Context*} context
 * @return {unique_ptr<RmRecord>} rid对应的记录对象指针
 */
std::unique_ptr<RmRecord> RmFileHandle::get_record(const Rid& rid, Context* context) const {
    // Todo:
    // 1. 获取指定记录所在的page handle
    // 2. 初始化一个指向RmRecord的指针（赋值其内部的data和size）
    // 共享锁：同一张表的并发点查并行执行（对齐 get_record 的 shared_lock）。
    // 只读操作（is_pending_nolock 的 empty/count、fetch+bitmap+memcpy）对并发读者安全。
    diag_stamp("RG1 get fd=%d rid=(%d,%d)", fd_, rid.page_no, rid.slot_no);
    std::shared_lock<WriterPreferredSharedMutex> guard(latch_);
    diag_stamp("RG2 get-latch fd=%d rid=(%d,%d)", fd_, rid.page_no, rid.slot_no);
    
    // 版本链尚未建立的插入：对外视作不存在，避免并发扫描脏读未提交插入
    if (is_pending_nolock(rid)) {
        throw RecordNotFoundError(rid.page_no, rid.slot_no);
    }

    RmPageHandle page_handle = fetch_page_handle(rid.page_no);
    
    // 检查记录是否存在
    if (!Bitmap::is_set(page_handle.bitmap, rid.slot_no)) {
        // 修复 pin 泄漏：抛异常前必须 unpin，否则大数据量下反复触发会耗尽缓冲池，
        // 导致后续 fetch_page/new_page 返回 nullptr 并使整个 server 崩溃。
        buffer_pool_manager_->unpin_page(PageId{fd_, rid.page_no}, false);
        throw RecordNotFoundError(rid.page_no, rid.slot_no);
    }
    
    // 创建RmRecord并返回
    auto record = std::make_unique<RmRecord>(file_hdr_.record_size, page_handle.get_slot(rid.slot_no));
    
    buffer_pool_manager_->unpin_page(PageId{fd_, rid.page_no}, false);
    
    return record;
}

/**
 * @description: 在当前表中插入一条记录，不指定插入位置
 * @param {char*} buf 要插入的记录的数据
 * @param {Context*} context
 * @return {Rid} 插入的记录的记录号（位置）
 */
// 崩溃恢复专用：以磁盘文件实际大小修正文件头 num_pages 并重置页分配游标，
// 丢弃 buffer pool 中未落盘的页分配信息，保证重建索引的全表扫描不漏页
void RmFileHandle::rebuild_file_hdr_from_disk() {
    std::lock_guard<WriterPreferredSharedMutex> guard(latch_);
    int64_t file_size = disk_manager_->get_file_size(disk_manager_->get_file_name(fd_));
    int actual_num_pages =
        file_size <= 0 ? 1 : static_cast<int>((file_size + PAGE_SIZE - 1) / PAGE_SIZE);
    if (actual_num_pages < 1) {
        actual_num_pages = 1;
    }
    file_hdr_.num_pages = actual_num_pages;
    // 让后续无指定 rid 的插入从实际文件末尾之后分配新页（磁盘 free list 可能不可信）
    disk_manager_->set_fd2pageno(fd_, actual_num_pages);
}

// 插入一条记录：沿空闲页链找"空闲且允许复用"的槽位（can_reuse 过滤版本链仍被
// 活跃快照需要的槽位），无可复用槽时新建页；defer_visibility 登记待发布，
// keep_pinned 由调用方在 WAL 日志追加 + set_page_lsn 之后显式 unpin
Rid RmFileHandle::insert_record(char* buf, Context* context,
                                const std::function<bool(const Rid&)>* can_reuse,
                                bool defer_visibility,
                                bool keep_pinned) {
    // 1. 沿空闲页链寻找一个"空闲且允许复用"的 slot
    // 2. 将buf复制到该slot
    // 3. 更新bitmap/num_records；页满时把该页从空闲链摘除
    // 4. 都找不到可复用slot（或无空闲页）时新建页
    //
    // 【MVCC 延迟槽位回收】can_reuse 非空时，跳过那些"物理已空闲但版本链仍被活跃快照需要"
    // 的 slot。这类阻塞是暂时的（水位推进后即可复用），因此只跳过、不把所在页从空闲链摘除，
    // 保证这些空间稍后仍会被重新利用，不会永久泄漏。
    diag_stamp("IR1 enter fd=%d", fd_);
    std::lock_guard<WriterPreferredSharedMutex> guard(latch_);
    diag_stamp("IR2 latch-ok fd=%d", fd_);

    // 将记录写入指定 slot，并在页满时把该页从空闲链摘除；返回 Rid
    auto finalize = [&](RmPageHandle& page_handle, int page_no, int slot_no,
                        int prev_free_page_no) -> Rid {
        // 先登记「待发布」，再让该 slot 在 bitmap 上变为已占用：
        // 二者同在 latch_ 临界区内，读侧（get_record/is_record）也持 latch_，
        // 因此不会观察到"bitmap 已置位但尚未登记"的中间态。
        if (defer_visibility) {
            pending_inserts_.insert(pending_key(Rid{page_no, slot_no}));
        }
        memcpy(page_handle.get_slot(slot_no), buf, file_hdr_.record_size);
        Bitmap::set(page_handle.bitmap, slot_no);
        page_handle.page_hdr->num_records++;

        // 页面已满（所有 slot 都被占用）→ 从空闲链中摘除该页
        if (page_handle.page_hdr->num_records == file_hdr_.num_records_per_page) {
            int next_free = page_handle.page_hdr->next_free_page_no;
            if (prev_free_page_no == RM_NO_PAGE) {
                file_hdr_.first_free_page_no = next_free;  // 该页是链头
            } else {
                // 该页在链中间：改写前驱的 next 指针
                RmPageHandle prev_handle = fetch_page_handle(prev_free_page_no);
                prev_handle.page_hdr->next_free_page_no = next_free;
                buffer_pool_manager_->unpin_page(PageId{fd_, prev_free_page_no}, true);
            }
            page_handle.page_hdr->next_free_page_no = RM_NO_PAGE;
        }

        // keep_pinned（executor 的 WAL-before-page 场景）：物理写后目标页保持
        // pin（pin_count ≥1），由调用方在 WAL 日志追加 + set_page_lsn 之后显式
        // unpin——关闭"物理写已完成但 WAL 记录仍在内存缓冲"的驱逐窗口
        // （驱逐按旧页 LSN 刷日志，新行会无日志落盘 → SIGKILL 后幽灵行残留）。
        if (!keep_pinned) {
            buffer_pool_manager_->unpin_page(PageId{fd_, page_no}, true);
        }
        diag_stamp("IR5 done fd=%d rid=(%d,%d) first_free=%d", fd_, page_no, slot_no,
                   file_hdr_.first_free_page_no);
        return Rid{page_no, slot_no};
    };

    int prev_page_no = RM_NO_PAGE;
    int page_no = file_hdr_.first_free_page_no;
    int page_visits = 0;
    // 防御：无环链中每页至多被访问一次，超过 num_pages 次访问必为环/坏链，
    // 直接放弃遍历、走新建页路径，避免死循环永久持有表 latch_。
    int max_chain_visits = file_hdr_.num_pages + 1;
    while (page_no != RM_NO_PAGE) {
        if (page_visits >= max_chain_visits) {
            diag_stamp("IR6 chain-loop-break fd=%d visits=%d", fd_, page_visits);
            break;
        }
        if (page_visits % 20 == 0 || page_visits < 3) {
            diag_stamp("IR3 page=%d visits=%d first_free=%d fd=%d", page_no, page_visits,
                       file_hdr_.first_free_page_no, fd_);
        }
        ++page_visits;
        RmPageHandle page_handle = fetch_page_handle(page_no);

        int slot_no = Bitmap::first_bit(false, page_handle.bitmap, file_hdr_.num_records_per_page);
        if (can_reuse != nullptr) {
            // 跳过版本链仍被活跃快照需要的空闲 slot
            while (slot_no < file_hdr_.num_records_per_page &&
                   !(*can_reuse)(Rid{page_no, slot_no})) {
                slot_no = Bitmap::next_bit(false, page_handle.bitmap,
                                           file_hdr_.num_records_per_page, slot_no);
            }
        }

        if (slot_no < file_hdr_.num_records_per_page) {
            return finalize(page_handle, page_no, slot_no, prev_page_no);
        }

        // 本页没有可复用的空闲 slot：保留在空闲链中（阻塞是暂时的），继续找下一页
        int next_free = page_handle.page_hdr->next_free_page_no;
        buffer_pool_manager_->unpin_page(PageId{fd_, page_no}, false);
        if (next_free == page_no) break;  // 防御性：自环
        prev_page_no = page_no;
        page_no = next_free;
    }

    // 空闲链上没有任何可复用 slot → 新建页（会被挂到空闲链头部）
    diag_stamp("IR4 new-page fd=%d visits=%d", fd_, page_visits);
    RmPageHandle new_handle = create_new_page_handle();
    int new_page_no = new_handle.page->get_page_id().page_no;
    int slot_no = Bitmap::first_bit(false, new_handle.bitmap, file_hdr_.num_records_per_page);
    // 新页的所有 Rid 从未被使用过，必然没有版本链，无需 can_reuse 检查
    return finalize(new_handle, new_page_no, slot_no, RM_NO_PAGE);
}

/**
 * @description: 在当前表中的指定位置插入一条记录
 * @param {Rid&} rid 要插入记录的位置
 * @param {char*} buf 要插入记录的数据
 */
void RmFileHandle::insert_record(const Rid& rid, char* buf) {
    std::lock_guard<WriterPreferredSharedMutex> guard(latch_);
    
    RmPageHandle page_handle = fetch_page_handle(rid.page_no);
    
    // 检查该位置是否已有记录
    if (Bitmap::is_set(page_handle.bitmap, rid.slot_no)) {
        buffer_pool_manager_->unpin_page(PageId{fd_, rid.page_no}, false);
        return;
    }
    
    // 将buf复制到指定slot位置
    memcpy(page_handle.get_slot(rid.slot_no), buf, file_hdr_.record_size);
    
    // 更新bitmap和记录数
    Bitmap::set(page_handle.bitmap, rid.slot_no);
    page_handle.page_hdr->num_records++;
    
    // 页面已满 → 从空闲链中摘除，维护"链中页必有空闲槽"的不变量。
    // 若不摘除：页满仍留链 → 后续 delete_record 因 was_full=true 调用
    // release_page_handle 把它再次头插 → 空闲链成环 → insert_record 主遍历
    // 死循环并永久持有表 latch_（32 客户端下 new_orders 全表冻结的根因）。
    if (page_handle.page_hdr->num_records == file_hdr_.num_records_per_page) {
        unlink_free_page(rid.page_no);
    }
    
    // 标记为脏页并unpin
    buffer_pool_manager_->unpin_page(PageId{fd_, rid.page_no}, true);
}

/**
 * @description: 将 page_no 从空闲页链中摘除。调用方须持 latch_。
 * 遍历链找到目标页的前驱并改写其 next 指针；目标为链头时直接更新 file_hdr_。
 * 遍历带步数上限（> num_pages 必为环/坏链），防御历史坏链导致本函数自身死循环。
 */
void RmFileHandle::unlink_free_page(int page_no) {
    if (file_hdr_.first_free_page_no == RM_NO_PAGE) return;

    if (file_hdr_.first_free_page_no == page_no) {
        RmPageHandle head = fetch_page_handle(page_no);
        file_hdr_.first_free_page_no = head.page_hdr->next_free_page_no;
        head.page_hdr->next_free_page_no = RM_NO_PAGE;
        buffer_pool_manager_->unpin_page(PageId{fd_, page_no}, true);
        return;
    }

    int max_steps = file_hdr_.num_pages + 1;
    int prev = file_hdr_.first_free_page_no;
    for (int steps = 0; steps < max_steps; ++steps) {
        RmPageHandle hp = fetch_page_handle(prev);
        int next = hp.page_hdr->next_free_page_no;
        // 链尾 / 自环 / 越界指针：目标页不在链中，放弃（防御坏链）
        if (next == RM_NO_PAGE || next == prev || next < RM_FIRST_RECORD_PAGE ||
            next >= file_hdr_.num_pages) {
            buffer_pool_manager_->unpin_page(PageId{fd_, prev}, false);
            return;
        }
        if (next == page_no) {
            RmPageHandle target = fetch_page_handle(page_no);
            hp.page_hdr->next_free_page_no = target.page_hdr->next_free_page_no;
            target.page_hdr->next_free_page_no = RM_NO_PAGE;
            buffer_pool_manager_->unpin_page(PageId{fd_, prev}, true);
            buffer_pool_manager_->unpin_page(PageId{fd_, page_no}, true);
            return;
        }
        buffer_pool_manager_->unpin_page(PageId{fd_, prev}, false);
        prev = next;
    }
}

/**
 * @description: 删除记录文件中记录号为rid的记录
 * @param {Rid&} rid 要删除的记录的记录号（位置）
 * @param {Context*} context
 */
void RmFileHandle::delete_record(const Rid& rid, Context* context, bool keep_pinned) {
    // Todo:
    // 1. 获取指定记录所在的page handle
    // 2. 更新page_handle.page_hdr中的数据结构
    // 注意考虑删除一条记录后页面未满的情况，需要调用release_page_handle()
    diag_stamp("RD1 del fd=%d rid=(%d,%d)", fd_, rid.page_no, rid.slot_no);
    std::lock_guard<WriterPreferredSharedMutex> guard(latch_);
    diag_stamp("RD2 del-latch fd=%d rid=(%d,%d)", fd_, rid.page_no, rid.slot_no);

    // 未发布的插入被回滚（唯一键冲突/写写冲突）时会走到这里：一并清除待发布登记
    pending_inserts_.erase(pending_key(rid));

    RmPageHandle page_handle = fetch_page_handle(rid.page_no);
    
    // 检查记录是否存在
    if (!Bitmap::is_set(page_handle.bitmap, rid.slot_no)) {
        buffer_pool_manager_->unpin_page(PageId{fd_, rid.page_no}, false);
        throw RecordNotFoundError(rid.page_no, rid.slot_no);
    }
    
    // 记录删除前是否已满
    bool was_full = (page_handle.page_hdr->num_records == file_hdr_.num_records_per_page);
    
    // 更新bitmap和记录数
    Bitmap::reset(page_handle.bitmap, rid.slot_no);
    page_handle.page_hdr->num_records--;
    
    // 如果删除前页面是满的，现在变未满，需要调用release_page_handle
    if (was_full) {
        release_page_handle(page_handle);
    }
    
    // 标记为脏页并unpin
    // keep_pinned：调用方在 WAL 日志追加 + set_page_lsn 之后显式 unpin，
    // 关闭"物理删除已发生、DELETE 日志仍在内存缓冲"的驱逐窗口（同 insert）。
    if (!keep_pinned) {
        buffer_pool_manager_->unpin_page(PageId{fd_, rid.page_no}, true);
    }
}


/**
 * @description: 更新记录文件中记录号为rid的记录
 * @param {Rid&} rid 要更新的记录的记录号（位置）
 * @param {char*} buf 新记录的数据
 * @param {Context*} context
 */
void RmFileHandle::update_record(const Rid& rid, char* buf, Context* context, bool keep_pinned) {
    // Todo:
    // 1. 获取指定记录所在的page handle
    // 2. 更新记录
    std::lock_guard<WriterPreferredSharedMutex> guard(latch_);
    
    RmPageHandle page_handle = fetch_page_handle(rid.page_no);
    
    // 检查记录是否存在
    if (!Bitmap::is_set(page_handle.bitmap, rid.slot_no)) {
        buffer_pool_manager_->unpin_page(PageId{fd_, rid.page_no}, false);
        throw RecordNotFoundError(rid.page_no, rid.slot_no);
    }
    
    // 更新记录
    memcpy(page_handle.get_slot(rid.slot_no), buf, file_hdr_.record_size);
    
    // 标记为脏页并unpin
    // keep_pinned：调用方在 WAL 日志追加 + set_page_lsn 之后显式 unpin，
    // 关闭"物理更新已发生、UPDATE 日志仍在内存缓冲"的驱逐窗口（同 insert）。
    if (!keep_pinned) {
        buffer_pool_manager_->unpin_page(PageId{fd_, rid.page_no}, true);
    }
}

/**
 * 以下函数为辅助函数，仅提供参考，可以选择完成如下函数，也可以删除如下函数，在单元测试中不涉及如下函数接口的直接调用
*/
/**
 * @description: 获取指定页面的页面句柄
 * @param {int} page_no 页面号
 * @return {RmPageHandle} 指定页面的句柄
 */
RmPageHandle RmFileHandle::fetch_page_handle(int page_no) const {
    // Todo:
    // 使用缓冲池获取指定页面，并生成page_handle返回给上层
    // if page_no is invalid, throw PageNotExistError exception
    if (page_no < RM_FIRST_RECORD_PAGE || page_no >= file_hdr_.num_pages) {
        throw PageNotExistError("table", page_no);
    }
    
    Page* page = buffer_pool_manager_->fetch_page(PageId{fd_, page_no});
    if (page == nullptr) {
        // 缓冲池耗尽（所有帧被 pin 住无法淘汰）。抛异常而不是返回带 nullptr 的句柄，
        // 避免上层解引用空指针导致整个 server 进程崩溃（"server stops running"）。
        throw InternalError("BufferPoolManager::fetch_page returned nullptr (buffer pool exhausted)");
    }
    
    return RmPageHandle(&file_hdr_, page);
}

/**
 * @description: 创建一个新的page handle
 * @return {RmPageHandle} 新的PageHandle
 */
RmPageHandle RmFileHandle::create_new_page_handle() {
    // Todo:
    // 1.使用缓冲池来创建一个新page
    // 2.更新page handle中的相关信息
    // 3.更新file_hdr_
    PageId page_id = {.fd = fd_, .page_no = INVALID_PAGE_ID};
    Page* page = buffer_pool_manager_->new_page(&page_id);
    if (page == nullptr) {
        // 缓冲池耗尽，无法分配新页。抛异常而非继续解引用空指针，避免 server 崩溃。
        throw InternalError("BufferPoolManager::new_page returned nullptr (buffer pool exhausted)");
    }
    
    // 更新page handle中的相关信息
    RmPageHandle page_handle(&file_hdr_, page);
    // 挂到空闲链头部而非置 RM_NO_PAGE：MVCC 延迟槽位回收下，本函数可能在空闲链非空时
    // 被调用（链上所有页的空闲 slot 都被版本链暂时阻塞），若截断链会永久丢失那些页的空间。
    page_handle.page_hdr->next_free_page_no = file_hdr_.first_free_page_no;
    page_handle.page_hdr->num_records = 0;
    Bitmap::init(page_handle.bitmap, file_hdr_.bitmap_size);
    
    // 更新file_hdr_
    file_hdr_.num_pages++;
    file_hdr_.first_free_page_no = page_id.page_no;
    
    return page_handle;
}

/**
 * @brief 创建或获取一个空闲的page handle
 *
 * @return RmPageHandle 返回生成的空闲page handle
 * @note pin the page, remember to unpin it outside!
 */
RmPageHandle RmFileHandle::create_page_handle() {
    // Todo:
    // 1. 判断file_hdr_中是否还有空闲页
    //     1.1 没有空闲页：使用缓冲池来创建一个新page；可直接调用create_new_page_handle()
    //     1.2 有空闲页：直接获取第一个空闲页
    // 2. 生成page handle并返回给上层
    if (file_hdr_.first_free_page_no == RM_NO_PAGE) {
        // 没有空闲页，创建新页
        return create_new_page_handle();
    }
    
    // 有空闲页，获取第一个空闲页
    return fetch_page_handle(file_hdr_.first_free_page_no);
}

/**
 * @description: 当一个页面从没有空闲空间的状态变为有空闲空间状态时，更新文件头和页头中空闲页面相关的元数据
 */
void RmFileHandle::release_page_handle(RmPageHandle&page_handle) {
    // Todo:
    // 当page从已满变成未满，考虑如何更新：
    // 1. page_handle.page_hdr->next_free_page_no
    // 2. file_hdr_.first_free_page_no
    page_handle.page_hdr->next_free_page_no = file_hdr_.first_free_page_no;
    file_hdr_.first_free_page_no = page_handle.page->get_page_id().page_no;
}