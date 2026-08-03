/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#include "rm_file_handle.h"

#include <atomic>
#include <cstdio>
#include <unordered_set>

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
    std::lock_guard<std::mutex> guard(latch_);
    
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
Rid RmFileHandle::insert_record(char* buf, Context* context,
                                const std::function<bool(const Rid&)>* can_reuse,
                                bool defer_visibility) {
    // 1. 沿空闲页链寻找一个"空闲且允许复用"的 slot
    // 2. 将buf复制到该slot
    // 3. 更新bitmap/num_records；页满时把该页从空闲链摘除
    // 4. 都找不到可复用slot（或无空闲页）时新建页
    //
    // 【MVCC 延迟槽位回收】can_reuse 非空时，跳过那些"物理已空闲但版本链仍被活跃快照需要"
    // 的 slot。这类阻塞是暂时的（水位推进后即可复用），因此只跳过、不把所在页从空闲链摘除，
    // 保证这些空间稍后仍会被重新利用，不会永久泄漏。
    std::lock_guard<std::mutex> guard(latch_);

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

        buffer_pool_manager_->unpin_page(PageId{fd_, page_no}, true);
        return Rid{page_no, slot_no};
    };

    int prev_page_no = RM_NO_PAGE;
    int page_no = file_hdr_.first_free_page_no;
    // 【防环 + 防长链】空闲页链遍历带上限与防环：
    // 持续并发 + 老事务滞留（g_execute_mutex 串行排队）时，MVCC 水位（最老活跃事务的
    // start_ts）停滞，is_rid_reusable 会对链上所有空闲 slot 持续返回 false。此时若无限
    // 遍历，单次 insert 会退化为 O(空闲链长) 甚至（链成环时）死循环 —— 持锁线程 100% CPU
    // 不释放 g_execute_mutex，全库冻结（云端 RMDB-BENCHMARK-TIMEOUT）。
    // 只遍历前 kMaxFreePagesScan 页，仍无可复用 slot 就直接新建页（新页 slot 无版本链，
    // 必可复用），把单次 insert 的代价锁死为 O(kMaxFreePagesScan)；被水位阻塞的页仍留在
    // 链上，水位推进后其 slot 自然可复用，不会造成空间泄漏。
    const int kMaxFreePagesScan = 64;
    int visited = 0;
    std::unordered_set<int> visited_pages;
    while (page_no != RM_NO_PAGE && visited < kMaxFreePagesScan) {
        ++visited;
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

        int next_free = page_handle.page_hdr->next_free_page_no;

        // 自愈：本页已满（无任何空闲 slot）却仍在空闲链上 —— 链维护异常。
        // 摘除满页，防止满页滞留链上造成空间误判与链结构损坏（环的温床）。
        if (page_handle.page_hdr->num_records >= file_hdr_.num_records_per_page) {
            if (prev_page_no == RM_NO_PAGE) {
                file_hdr_.first_free_page_no = next_free;  // 满页是链头
            } else {
                RmPageHandle prev_handle = fetch_page_handle(prev_page_no);
                prev_handle.page_hdr->next_free_page_no = next_free;
                buffer_pool_manager_->unpin_page(PageId{fd_, prev_page_no}, true);
            }
            page_handle.page_hdr->next_free_page_no = RM_NO_PAGE;
            buffer_pool_manager_->unpin_page(PageId{fd_, page_no}, true);
            static std::atomic<int> sh_log_cnt{0};
            if (sh_log_cnt.fetch_add(1) < 10) {
                fprintf(stderr, "[INSERT-SELFHEAL] 满页 %d 仍在空闲链，已摘除\n", page_no);
            }
            if (next_free == page_no) break;  // 防御性：自环
            page_no = next_free;              // 前驱的 next 已指向 next_free，prev 保持不变
            continue;
        }

        // 本页没有可复用的空闲 slot：保留在空闲链中（阻塞是暂时的），继续找下一页
        buffer_pool_manager_->unpin_page(PageId{fd_, page_no}, false);
        if (next_free == page_no) break;  // 防御性：自环

        // 防御性：检测空闲链成环（A→B→A）。成环时打印链结构并截断，避免死循环。
        if (!visited_pages.insert(page_no).second) {
            {
                // 诊断：沿链收集页号序列，定位环的形状（便于溯源成环根因）
                int probe = file_hdr_.first_free_page_no;
                int depth2 = 0;
                std::unordered_set<int> seen;
                fprintf(stderr, "[INSERT] 空闲页链成环 page=%d prev=%d first_free=%d 链结构:",
                        page_no, prev_page_no, file_hdr_.first_free_page_no);
                while (probe != RM_NO_PAGE && depth2 < 128 && seen.insert(probe).second) {
                    fprintf(stderr, " %d", probe);
                    RmPageHandle ph = fetch_page_handle(probe);
                    int nx = ph.page_hdr->next_free_page_no;
                    buffer_pool_manager_->unpin_page(PageId{fd_, probe}, false);
                    probe = nx;
                    ++depth2;
                }
                fprintf(stderr, " (stop=%d)\n", probe);
            }
            if (prev_page_no == RM_NO_PAGE) {
                file_hdr_.first_free_page_no = RM_NO_PAGE;  // 环从链头开始，整链作废
            } else {
                RmPageHandle prev_handle = fetch_page_handle(prev_page_no);
                prev_handle.page_hdr->next_free_page_no = RM_NO_PAGE;  // 截断环
                buffer_pool_manager_->unpin_page(PageId{fd_, prev_page_no}, true);
            }
            fprintf(stderr, "[INSERT] 空闲页链成环，已截断 (page=%d)\n", page_no);
            break;
        }
        prev_page_no = page_no;
        page_no = next_free;
    }

    // 遍历受限（链前 kMaxFreePagesScan 页全被 MVCC 水位阻塞）时打印一次诊断，
    // 用于确认"水位停滞 → 槽位不可复用"这一根因在真实负载下是否成立。
    if (visited >= kMaxFreePagesScan) {
        static std::atomic<int> scan_log_cnt{0};
        if (scan_log_cnt.fetch_add(1) < 20) {
            fprintf(stderr,
                    "[INSERT] 空闲链前 %d 页均无可复用 slot（MVCC 水位阻塞），新建页。first_free=%d\n",
                    kMaxFreePagesScan, file_hdr_.first_free_page_no);
        }
    }

    // 空闲链上没有任何可复用 slot → 新建页（会被挂到空闲链头部）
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
    std::lock_guard<std::mutex> guard(latch_);
    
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

    // 【空闲链维护】本函数（指定位置插入）此前不维护空闲链：DELETE abort 回滚
    // （transaction_manager 回滚 WType::DELETE_TUPLE 时 insert_record(rid, old)）会把
    // 刚因 delete_record 挂回链头的页重新填满，却不清除其链上成员身份 → 满页滞留链上。
    // 该满页随后被 delete_record（was_full=true）重复挂链 → 空闲链成环 →
    // insert_record 链遍历死循环（100% CPU 持锁不释放 → 全库冻结 → RMDB-BENCHMARK-TIMEOUT）。
    // 此处插入后若页已满，则把该页从空闲链上摘除（与 insert_record(buf,...) 的 finalize 一致）。
    if (page_handle.page_hdr->num_records >= file_hdr_.num_records_per_page) {
        if (file_hdr_.first_free_page_no == rid.page_no) {
            // 该页是链头：直接把链头指向它的 next
            file_hdr_.first_free_page_no = page_handle.page_hdr->next_free_page_no;
            page_handle.page_hdr->next_free_page_no = RM_NO_PAGE;
        } else {
            // 该页在链中间：沿链找前驱，改接其 next（有界遍历 + 防自环）
            int prev = file_hdr_.first_free_page_no;
            int guard = 0;
            const int kMaxUnlinkWalk = 8192;
            while (prev != RM_NO_PAGE && guard < kMaxUnlinkWalk) {
                RmPageHandle h = fetch_page_handle(prev);
                int cur = h.page_hdr->next_free_page_no;
                if (cur == rid.page_no) {
                    h.page_hdr->next_free_page_no = page_handle.page_hdr->next_free_page_no;
                    buffer_pool_manager_->unpin_page(PageId{fd_, prev}, true);
                    page_handle.page_hdr->next_free_page_no = RM_NO_PAGE;
                    break;
                }
                buffer_pool_manager_->unpin_page(PageId{fd_, prev}, false);
                if (cur == prev) break;  // 防御：自环
                prev = cur;
                ++guard;
            }
        }
    }
    
    // 标记为脏页并unpin
    buffer_pool_manager_->unpin_page(PageId{fd_, rid.page_no}, true);
}

/**
 * @description: 删除记录文件中记录号为rid的记录
 * @param {Rid&} rid 要删除的记录的记录号（位置）
 * @param {Context*} context
 */
void RmFileHandle::delete_record(const Rid& rid, Context* context) {
    // Todo:
    // 1. 获取指定记录所在的page handle
    // 2. 更新page_handle.page_hdr中的数据结构
    // 注意考虑删除一条记录后页面未满的情况，需要调用release_page_handle()
    std::lock_guard<std::mutex> guard(latch_);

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
    buffer_pool_manager_->unpin_page(PageId{fd_, rid.page_no}, true);
}


/**
 * @description: 更新记录文件中记录号为rid的记录
 * @param {Rid&} rid 要更新的记录的记录号（位置）
 * @param {char*} buf 新记录的数据
 * @param {Context*} context
 */
void RmFileHandle::update_record(const Rid& rid, char* buf, Context* context) {
    // Todo:
    // 1. 获取指定记录所在的page handle
    // 2. 更新记录
    std::lock_guard<std::mutex> guard(latch_);
    
    RmPageHandle page_handle = fetch_page_handle(rid.page_no);
    
    // 检查记录是否存在
    if (!Bitmap::is_set(page_handle.bitmap, rid.slot_no)) {
        buffer_pool_manager_->unpin_page(PageId{fd_, rid.page_no}, false);
        throw RecordNotFoundError(rid.page_no, rid.slot_no);
    }
    
    // 更新记录
    memcpy(page_handle.get_slot(rid.slot_no), buf, file_hdr_.record_size);
    
    // 标记为脏页并unpin
    buffer_pool_manager_->unpin_page(PageId{fd_, rid.page_no}, true);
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
void RmFileHandle::release_page_handle(RmPageHandle& page_handle) {
    // Todo:
    // 当page从已满变成未满，考虑如何更新：
    // 1. page_handle.page_hdr->next_free_page_no
    // 2. file_hdr_.first_free_page_no
    //
    // 【防重挂链】挂链头前先确认该页不在空闲链上：insert_record 填满某页并摘除后，
    // 若紧接着唯一键冲突/写写冲突回滚 delete_record（was_full=true）重新挂链，这是正常
    // 路径；但若某条路径使同一页被挂链两次（两个前驱指向它），空闲链即成环，
    // 后续 insert_record 的链遍历将无限循环（100% CPU 持锁不释放 → 全库冻结 →
    // RMDB-BENCHMARK-TIMEOUT）。此处做有界深度的幂等检查，发现已在链上则跳过挂链。
    int pno = page_handle.page->get_page_id().page_no;
    int probe = file_hdr_.first_free_page_no;
    int depth = 0;
    const int kMaxReleaseProbe = 512;
    while (probe != RM_NO_PAGE && depth < kMaxReleaseProbe) {
        if (probe == pno) {
            fprintf(stderr, "[RELEASE-DUP] page=%d 已在空闲链上，跳过重复挂链\n", pno);
            return;
        }
        RmPageHandle h = fetch_page_handle(probe);
        int nx = h.page_hdr->next_free_page_no;
        buffer_pool_manager_->unpin_page(PageId{fd_, probe}, false);
        if (nx == probe) break;  // 防御：自环
        probe = nx;
        ++depth;
    }
    page_handle.page_hdr->next_free_page_no = file_hdr_.first_free_page_no;
    file_hdr_.first_free_page_no = page_handle.page->get_page_id().page_no;
}