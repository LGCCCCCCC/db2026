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
// 文件作用：RmScan 全表扫描迭代器实现。构造函数把 rid 初始化到第一个记录页
//   （RM_FIRST_RECORD_PAGE）的槽位 -1，随后 next() 逐槽查找有效位。
// ============================================================================

#include "rm_scan.h"
#include "rm_file_handle.h"

/**
 * @brief 初始化file_handle和rid
 * @param file_handle
 */
RmScan::RmScan(const RmFileHandle *file_handle) : file_handle_(file_handle) {
    // Todo:
    // 初始化file_handle和rid（指向第一个存放了记录的位置）
    rid_.page_no = RM_FIRST_RECORD_PAGE;
    rid_.slot_no = -1;
    
    // 找到第一个存放了记录的位置
    next();
}

/**
 * @brief 找到文件中下一个存放了记录的位置
 */
void RmScan::next() {
    // C1：bitmap 由写路径（insert/delete/update，持 RmFileHandle::latch_）修改，
    // 此处无锁读会与写路径竞争（读到半更新 bitmap 导致跳行/重复行）。
    // 逐页在 latch_ 内读 bitmap 与 num_pages，消除该数据竞争。
    while (rid_.page_no < file_handle_->file_hdr_.num_pages) {
        RmPageHandle page_handle = file_handle_->fetch_page_handle(rid_.page_no);
        {
            // latch_ 已改为写者优先共享锁：扫描是只读路径，持共享锁即可
            // （与 get_record/is_record 一致），写者仍排他进入。
            std::shared_lock<WriterPreferredSharedMutex> guard(file_handle_->latch_);
            // 锁内重读 num_pages：并发新建页时避免用越界 page_no 构造位图句柄
            if (rid_.page_no >= file_handle_->file_hdr_.num_pages) {
                file_handle_->buffer_pool_manager_->unpin_page(
                    PageId{file_handle_->fd_, rid_.page_no}, false);
                return;
            }
            // 在当前页面中查找下一个有效记录
            rid_.slot_no = Bitmap::next_bit(true, page_handle.bitmap,
                                            file_handle_->file_hdr_.num_records_per_page, rid_.slot_no);
        }

        file_handle_->buffer_pool_manager_->unpin_page(PageId{file_handle_->fd_, rid_.page_no}, false);

        if (rid_.slot_no < file_handle_->file_hdr_.num_records_per_page) {
            // 找到了有效记录
            return;
        }

        // 当前页面没有更多记录，移动到下一页
        rid_.page_no++;
        rid_.slot_no = -1;
    }
}

/**
 * @brief ​ 判断是否到达文件末尾
 */
bool RmScan::is_end() const {
    // Todo: 修改返回值
    return rid_.page_no >= file_handle_->file_hdr_.num_pages;
}

/**
 * @brief RmScan内部存放的rid
 */
Rid RmScan::rid() const {
    return rid_;
}