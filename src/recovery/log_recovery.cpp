/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#include "log_recovery.h"
#include <algorithm>
#include <fstream>
#include <cstring>
#include <vector>
#include "index/ix.h"

// 检查点元数据文件名统一由 config.h 定义（落入 db.log.* WAL 命名契约）
static const std::string &CHECKPOINT_FILE = CHECKPOINT_META_NAME;

// ============================================================
// 辅助函数：检查 rid 对应的 slot 是否有记录（正确处理 unpin）
// is_record() 原版不 unpin，批量调用会耗尽 buffer pool pin slot
// ============================================================
static bool is_record_safe(BufferPoolManager* bpm, RmFileHandle* fh, const Rid& rid) {
    if (rid.page_no < RM_FIRST_RECORD_PAGE || rid.page_no >= fh->get_file_hdr().num_pages) {
        return false;
    }
    int fd = fh->GetFd();
    Page* page = bpm->fetch_page(PageId{fd, rid.page_no});
    if (page == nullptr) return false;

    // bitmap 起始位置与 RmPageHandle 中相同
    char* bitmap = page->get_data() + sizeof(RmPageHdr) + Page::OFFSET_PAGE_HDR;
    bool has_record = Bitmap::is_set(bitmap, rid.slot_no);
    bpm->unpin_page(PageId{fd, rid.page_no}, false);
    return has_record;
}

// ============================================================
// 辅助函数：向索引插入 key（恢复期间无事务，幂等安全）
//
// 恢复期间在 redo/undo 中同步维护索引，避免恢复后再做 O(表行数 × 索引数) 的
// 全量重建——决赛数据规模（千万级行）下全量重建无法在 90 秒重启预算内完成。
// insert_entry 在 key 重复时返回失败，天然幂等，可安全重放。
// ============================================================
static void insert_into_indexes(SmManager* sm_manager,
                                const std::string& tab_name,
                                const Rid& rid,
                                const char* rec_data) {
    if (!sm_manager->db_.is_table(tab_name)) return;
    TabMeta& tab = sm_manager->db_.get_table(tab_name);
    for (auto& index : tab.indexes) {
        std::string ix_name = sm_manager->get_ix_manager()->get_index_name(tab_name, index.cols);
        auto it = sm_manager->ihs_.find(ix_name);
        if (it == sm_manager->ihs_.end()) continue;
        auto* ih = it->second.get();
        std::vector<char> key(index.col_tot_len);
        int offset = 0;
        for (int i = 0; i < index.col_num; ++i) {
            memcpy(key.data() + offset, rec_data + index.cols[i].offset, index.cols[i].len);
            offset += index.cols[i].len;
        }
        try {
            ih->insert_entry(key.data(), rid, nullptr);
        } catch (...) {
            // 重复 key 或其它插入失败：幂等跳过
        }
    }
}

// ============================================================
// 辅助函数：从索引删除 key（幂等安全，key 不存在时忽略）
// ============================================================
static void delete_from_indexes(SmManager* sm_manager,
                                const std::string& tab_name,
                                const char* rec_data) {
    if (!sm_manager->db_.is_table(tab_name)) return;
    TabMeta& tab = sm_manager->db_.get_table(tab_name);
    for (auto& index : tab.indexes) {
        std::string ix_name = sm_manager->get_ix_manager()->get_index_name(tab_name, index.cols);
        auto it = sm_manager->ihs_.find(ix_name);
        if (it == sm_manager->ihs_.end()) continue;
        auto* ih = it->second.get();
        std::vector<char> key(index.col_tot_len);
        int offset = 0;
        for (int i = 0; i < index.col_num; ++i) {
            memcpy(key.data() + offset, rec_data + index.cols[i].offset, index.cols[i].len);
            offset += index.cols[i].len;
        }
        try {
            ih->delete_entry(key.data(), nullptr);
        } catch (...) {
            // key 不存在：幂等跳过
        }
    }
}

// ============================================================
// RecoveryManager::ensure_page_exists
// 确保 target_page_no 对应的页面已存在，正确处理 pin/unpin
// ============================================================
void RecoveryManager::ensure_page_exists(RmFileHandle* fh, int target_page_no) {
    while (target_page_no >= fh->get_file_hdr().num_pages) {
        // create_new_page_handle 内部调用 new_page，pin_count=1，
        // 必须手动 unpin，否则 buffer pool 耗尽后 new_page 返回 nullptr 崩溃
        RmPageHandle ph = fh->create_new_page_handle();
        int new_page_no = ph.page->get_page_id().page_no;
        int fd = fh->GetFd();
        buffer_pool_manager_->unpin_page(PageId{fd, new_page_no}, true);
    }
    fh->flush_file_hdr();
}

// ============================================================
// 日志整体读入内存
// 一次大块读取代替"每条日志一次 lseek+read"，是 90 秒重启预算下的关键优化。
// ============================================================
void RecoveryManager::load_log_into_memory(int start_offset) {
    log_image_.clear();
    image_base_ = start_offset;

    int file_size = disk_manager_->get_log_file_size();
    if (file_size <= start_offset) {
        return;
    }
    int total = file_size - start_offset;
    log_image_.resize(static_cast<size_t>(total));

    // 分块读取，单块 4 MiB，避免一次性巨额 read 失败
    constexpr int CHUNK = 4 * 1024 * 1024;
    int done = 0;
    while (done < total) {
        int want = std::min(CHUNK, total - done);
        int got = disk_manager_->read_log(log_image_.data() + done, want, start_offset + done);
        if (got <= 0) break;
        done += got;
    }
    if (done < total) {
        log_image_.resize(static_cast<size_t>(done));
    }
}

const char* RecoveryManager::log_at(int offset, int need_bytes) const {
    if (offset < image_base_) return nullptr;
    size_t rel = static_cast<size_t>(offset - image_base_);
    if (rel + static_cast<size_t>(need_bytes) > log_image_.size()) return nullptr;
    return log_image_.data() + rel;
}

// ============================================================
// analyze 阶段
// ============================================================

void RecoveryManager::analyze() {
    redo_list_.clear();
    undo_list_.clear();
    log_entries_.clear();

    if (disk_manager_->GetLogFd() == -1) {
        return;
    }

    int start_offset = 0;
    {
        std::ifstream ckpt_in(CHECKPOINT_FILE);
        if (ckpt_in.is_open()) {
            ckpt_in >> start_offset;
            ckpt_in.close();
            std::cerr << "[Recovery] analyze: checkpoint start_offset=" << start_offset << std::endl;
        } else {
            std::cerr << "[Recovery] analyze: no checkpoint, scan from 0" << std::endl;
        }
    }

    // 把日志一次性读入内存，后续 analyze/redo/undo 都直接在内存上定位
    load_log_into_memory(start_offset);

    int offset = start_offset;

    while (true) {
        const char* header_buf = log_at(offset, LOG_HEADER_SIZE);
        if (header_buf == nullptr) break;

        LogRecord header;
        header.deserialize(header_buf);

        if (header.log_tot_len_ < LOG_HEADER_SIZE ||
            header.log_tot_len_ > LOG_BUFFER_SIZE) {
            std::cerr << "[Recovery] analyze: bad log at offset=" << offset
                      << " tot_len=" << header.log_tot_len_ << std::endl;
            break;
        }

        switch (header.log_type_) {
            case LogType::begin:
                undo_list_.insert(header.log_tid_);
                break;
            case LogType::commit:
                undo_list_.erase(header.log_tid_);
                redo_list_.insert(header.log_tid_);
                break;
            case LogType::ABORT:
                undo_list_.erase(header.log_tid_);
                break;
            case LogType::CHECKPOINT:
                break;
            default: {
                LogEntry entry;
                entry.offset      = offset;
                entry.log_type    = header.log_type_;
                entry.txn_id      = header.log_tid_;
                entry.log_tot_len = header.log_tot_len_;
                log_entries_.push_back(entry);
                break;
            }
        }
        offset += header.log_tot_len_;
    }

    std::cerr << "[Recovery] analyze done: redo=" << redo_list_.size()
              << " undo=" << undo_list_.size()
              << " entries=" << log_entries_.size() << std::endl;
}

// ============================================================
// redo 阶段
// ============================================================

void RecoveryManager::redo() {
    for (auto& entry : log_entries_) {
        if (redo_list_.find(entry.txn_id) == redo_list_.end()) continue;

        // 直接指向内存中的日志镜像，避免每条日志一次 read + 一次堆分配
        const char* log_buf = log_at(entry.offset, static_cast<int>(entry.log_tot_len));
        if (log_buf == nullptr) continue;

        try {
            switch (entry.log_type) {
                case LogType::INSERT: {
                    InsertLogRecord log_rec;
                    log_rec.deserialize(log_buf);
                    std::string tab_name(log_rec.table_name_, log_rec.table_name_size_);
                    if (!sm_manager_->db_.is_table(tab_name)) break;

                    auto* fh = sm_manager_->fhs_.at(tab_name).get();
                    ensure_page_exists(fh, log_rec.rid_.page_no);

                    if (!is_record_safe(buffer_pool_manager_, fh, log_rec.rid_)) {
                        // slot 空闲：执行数据插入
                        fh->insert_record(log_rec.rid_, log_rec.insert_value_.data);
                    }
                    // 无论 slot 是否有记录，都尝试维护索引
                    // （索引 insert_entry 在 key 重复时幂等安全，处理数据已持久化但索引丢失的情况）
                    insert_into_indexes(sm_manager_, tab_name,
                                        log_rec.rid_, log_rec.insert_value_.data);
                    break;
                }
                case LogType::DELETE: {
                    DeleteLogRecord log_rec;
                    log_rec.deserialize(log_buf);
                    std::string tab_name(log_rec.table_name_, log_rec.table_name_size_);
                    if (!sm_manager_->db_.is_table(tab_name)) break;

                    auto* fh = sm_manager_->fhs_.at(tab_name).get();
                    // 无论 slot 是否已为空，都尝试从索引删除该 key（幂等安全）
                    delete_from_indexes(sm_manager_, tab_name, log_rec.delete_value_.data);
                    if (is_record_safe(buffer_pool_manager_, fh, log_rec.rid_)) {
                        // slot 仍有记录，说明物理删除未持久化，执行删除
                        fh->delete_record(log_rec.rid_, nullptr);
                    }
                    break;
                }
                case LogType::UPDATE: {
                    UpdateLogRecord log_rec;
                    log_rec.deserialize(log_buf);
                    std::string tab_name(log_rec.table_name_, log_rec.table_name_size_);
                    if (!sm_manager_->db_.is_table(tab_name)) break;

                    auto* fh = sm_manager_->fhs_.at(tab_name).get();
                    if (is_record_safe(buffer_pool_manager_, fh, log_rec.rid_)) {
                        // 先读当前物理记录，判断其已是 new_value（上次重放已写入）还是
                        // 仍是 old_value（本次才需写入），据此决定索引维护路径。
                        // 关键：绝不能无条件 delete_from_indexes(new_value)——
                        // 若物理记录仍是 old_value 且 new_value 的索引键恰好属于其他记录
                        // （非唯一索引，如 customer(c_w_id,c_d_id,c_last)），会误删其他
                        // 记录的索引项，导致恢复后索引缺失/树结构错乱（find_child 断言、
                        // 恢复结果校验失败的直接根因）。
                        std::unique_ptr<RmRecord> cur;
                        try { cur = fh->get_record(log_rec.rid_, nullptr); } catch (...) { break; }
                        if (cur == nullptr) break;
                        int rec_size = cur->size;
                        bool is_new = (memcmp(cur->data, log_rec.new_value_.data, rec_size) == 0);
                        if (is_new) {
                            // 数据已是 new_value：只需确保索引为 new_value（删旧插新，幂等）
                            delete_from_indexes(sm_manager_, tab_name, log_rec.old_value_.data);
                            insert_into_indexes(sm_manager_, tab_name,
                                                log_rec.rid_, log_rec.new_value_.data);
                        } else {
                            // 数据仍是 old_value（或未知）：执行真实更新，只维护 old/new 各自的索引
                            delete_from_indexes(sm_manager_, tab_name, log_rec.old_value_.data);
                            fh->update_record(log_rec.rid_, log_rec.new_value_.data, nullptr);
                            insert_into_indexes(sm_manager_, tab_name,
                                                log_rec.rid_, log_rec.new_value_.data);
                        }
                    }
                    break;
                }
                default:
                    break;
            }
        } catch (std::exception& e) {
            std::cerr << "[Recovery] redo exception: " << e.what() << std::endl;
        }
        // log_buf 指向内存镜像，无需释放
    }
    std::cerr << "[Recovery] redo done." << std::endl;
}

// ============================================================
// undo 阶段
// ============================================================

void RecoveryManager::undo() {
    for (int i = static_cast<int>(log_entries_.size()) - 1; i >= 0; --i) {
        auto& entry = log_entries_[i];
        if (undo_list_.find(entry.txn_id) == undo_list_.end()) continue;

        // 直接指向内存中的日志镜像
        const char* log_buf = log_at(entry.offset, static_cast<int>(entry.log_tot_len));
        if (log_buf == nullptr) continue;

        try {
            switch (entry.log_type) {
                case LogType::INSERT: {
                    // undo INSERT = 删除该记录
                    InsertLogRecord log_rec;
                    log_rec.deserialize(log_buf);
                    std::string tab_name(log_rec.table_name_, log_rec.table_name_size_);
                    if (!sm_manager_->db_.is_table(tab_name)) break;

                    auto* fh = sm_manager_->fhs_.at(tab_name).get();
                    // 无论 slot 是否存在，都清理索引（幂等安全）
                    delete_from_indexes(sm_manager_, tab_name, log_rec.insert_value_.data);
                    if (is_record_safe(buffer_pool_manager_, fh, log_rec.rid_)) {
                        fh->delete_record(log_rec.rid_, nullptr);
                    }
                    break;
                }
                case LogType::DELETE: {
                    // undo DELETE = 重新插入记录
                    DeleteLogRecord log_rec;
                    log_rec.deserialize(log_buf);
                    std::string tab_name(log_rec.table_name_, log_rec.table_name_size_);
                    if (!sm_manager_->db_.is_table(tab_name)) break;

                    auto* fh = sm_manager_->fhs_.at(tab_name).get();
                    ensure_page_exists(fh, log_rec.rid_.page_no);
                    if (!is_record_safe(buffer_pool_manager_, fh, log_rec.rid_)) {
                        fh->insert_record(log_rec.rid_, log_rec.delete_value_.data);
                        insert_into_indexes(sm_manager_, tab_name,
                                            log_rec.rid_, log_rec.delete_value_.data);
                    }
                    break;
                }
                case LogType::UPDATE: {
                    // undo UPDATE = 恢复旧值
                    UpdateLogRecord log_rec;
                    log_rec.deserialize(log_buf);
                    std::string tab_name(log_rec.table_name_, log_rec.table_name_size_);
                    if (!sm_manager_->db_.is_table(tab_name)) break;

                    auto* fh = sm_manager_->fhs_.at(tab_name).get();
                    if (is_record_safe(buffer_pool_manager_, fh, log_rec.rid_)) {
                        delete_from_indexes(sm_manager_, tab_name, log_rec.new_value_.data);
                        fh->update_record(log_rec.rid_, log_rec.old_value_.data, nullptr);
                        insert_into_indexes(sm_manager_, tab_name,
                                            log_rec.rid_, log_rec.old_value_.data);
                    }
                    break;
                }
                default:
                    break;
            }
        } catch (std::exception& e) {
            std::cerr << "[Recovery] undo exception: " << e.what() << std::endl;
        }
        // log_buf 指向内存镜像，无需释放
    }

    log_entries_.clear();
    redo_list_.clear();
    undo_list_.clear();
    // 释放日志内存镜像（恢复结束后不再需要，避免长期占用数百 MB）
    log_image_.clear();
    log_image_.shrink_to_fit();
    std::cerr << "[Recovery] undo done." << std::endl;
}
