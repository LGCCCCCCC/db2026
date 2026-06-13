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
#include <fstream>
#include <cstring>
#include "index/ix.h"
#include "record/rm_scan.h"

static const std::string CHECKPOINT_FILE = "checkpoint.meta";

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
// ============================================================
static void insert_into_indexes(SmManager* sm_manager,
                                const std::string& tab_name,
                                const Rid& rid,
                                const char* rec_data) {
    if (!sm_manager->db_.is_table(tab_name)) return;
    TabMeta& tab = sm_manager->db_.get_table(tab_name);
    for (auto& index : tab.indexes) {
        std::string ix_name = sm_manager->get_ix_manager()->get_index_name(tab_name, index.cols);
        auto ih_it = sm_manager->ihs_.find(ix_name);
        if (ih_it == sm_manager->ihs_.end()) continue;
        char* key = new char[index.col_tot_len];
        int key_off = 0;
        for (int i = 0; i < index.col_num; ++i) {
            memcpy(key + key_off, rec_data + index.cols[i].offset, index.cols[i].len);
            key_off += index.cols[i].len;
        }
        ih_it->second->insert_entry(key, rid, nullptr);  // 重复 key 时返回 IX_NO_PAGE 不抛异常
        delete[] key;
    }
}

// ============================================================
// 辅助函数：从索引删除 key（幂等安全，key 不存在返回 false）
// ============================================================
static void delete_from_indexes(SmManager* sm_manager,
                                const std::string& tab_name,
                                const char* rec_data) {
    if (!sm_manager->db_.is_table(tab_name)) return;
    TabMeta& tab = sm_manager->db_.get_table(tab_name);
    for (auto& index : tab.indexes) {
        std::string ix_name = sm_manager->get_ix_manager()->get_index_name(tab_name, index.cols);
        auto ih_it = sm_manager->ihs_.find(ix_name);
        if (ih_it == sm_manager->ihs_.end()) continue;
        char* key = new char[index.col_tot_len];
        int key_off = 0;
        for (int i = 0; i < index.col_num; ++i) {
            memcpy(key + key_off, rec_data + index.cols[i].offset, index.cols[i].len);
            key_off += index.cols[i].len;
        }
        ih_it->second->delete_entry(key, nullptr);  // key 不存在时返回 false 不抛异常
        delete[] key;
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

    int offset = start_offset;
    char header_buf[LOG_HEADER_SIZE];

    while (true) {
        int bytes_read = disk_manager_->read_log(header_buf, LOG_HEADER_SIZE, offset);
        if (bytes_read < LOG_HEADER_SIZE) break;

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

        char* log_buf = new char[entry.log_tot_len];
        disk_manager_->read_log(log_buf, entry.log_tot_len, entry.offset);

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
                    std::cerr << "[Recovery] redo INSERT txn=" << entry.txn_id << std::endl;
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
                    std::cerr << "[Recovery] redo DELETE txn=" << entry.txn_id << std::endl;
                    break;
                }
                case LogType::UPDATE: {
                    UpdateLogRecord log_rec;
                    log_rec.deserialize(log_buf);
                    std::string tab_name(log_rec.table_name_, log_rec.table_name_size_);
                    if (!sm_manager_->db_.is_table(tab_name)) break;

                    auto* fh = sm_manager_->fhs_.at(tab_name).get();
                    if (is_record_safe(buffer_pool_manager_, fh, log_rec.rid_)) {
                        // 读出当前物理记录（可能是 old_value 也可能已经是 new_value）
                        // 用当前值删旧索引（幂等：key 不存在时 delete_entry 返回 false）
                        // 先尝试删除 old_value 对应的索引 key
                        delete_from_indexes(sm_manager_, tab_name, log_rec.old_value_.data);
                        // 再尝试删除当前物理值对应的索引 key（处理数据已是 new_value 但索引未更新的情况）
                        delete_from_indexes(sm_manager_, tab_name, log_rec.new_value_.data);
                        // 写入 new_value
                        fh->update_record(log_rec.rid_, log_rec.new_value_.data, nullptr);
                        // 插入 new_value 对应的索引 key（幂等：key 重复时 insert_entry 返回 IX_NO_PAGE）
                        insert_into_indexes(sm_manager_, tab_name,
                                            log_rec.rid_, log_rec.new_value_.data);
                    }
                    std::cerr << "[Recovery] redo UPDATE txn=" << entry.txn_id << std::endl;
                    break;
                }
                default:
                    break;
            }
        } catch (std::exception& e) {
            std::cerr << "[Recovery] redo exception: " << e.what() << std::endl;
        }

        delete[] log_buf;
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

        char* log_buf = new char[entry.log_tot_len];
        disk_manager_->read_log(log_buf, entry.log_tot_len, entry.offset);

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
                    std::cerr << "[Recovery] undo INSERT txn=" << entry.txn_id << std::endl;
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
                    std::cerr << "[Recovery] undo DELETE txn=" << entry.txn_id << std::endl;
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
                    std::cerr << "[Recovery] undo UPDATE txn=" << entry.txn_id << std::endl;
                    break;
                }
                default:
                    break;
            }
        } catch (std::exception& e) {
            std::cerr << "[Recovery] undo exception: " << e.what() << std::endl;
        }

        delete[] log_buf;
    }

    log_entries_.clear();
    redo_list_.clear();
    undo_list_.clear();
    std::cerr << "[Recovery] undo done." << std::endl;
}

// ============================================================
// 恢复完成后重建所有索引
// crash 时 B+树索引页可能部分落盘导致损坏，redo/undo 维护的索引也可能不完整。
// 基于已恢复的数据文件重建索引，保证索引与数据完全一致。
// ============================================================
void RecoveryManager::rebuild_indexes() {
    auto* ix_manager = sm_manager_->get_ix_manager();

    // 通过 fhs_（public）遍历所有表名，再用 get_table（public）取元数据
    for (auto& [tab_name, fh_ptr] : sm_manager_->fhs_) {
        TabMeta& tab_meta = sm_manager_->db_.get_table(tab_name);
        if (tab_meta.indexes.empty()) continue;

        RmFileHandle* fh = fh_ptr.get();

        for (auto& index : tab_meta.indexes) {
            std::string ix_name = ix_manager->get_index_name(tab_name, index.cols);

            // 关闭并销毁旧索引文件
            auto ih_it = sm_manager_->ihs_.find(ix_name);
            if (ih_it != sm_manager_->ihs_.end()) {
                ix_manager->close_index(ih_it->second.get());
                sm_manager_->ihs_.erase(ih_it);
            }
            try {
                ix_manager->destroy_index(tab_name, index.cols);
            } catch (...) {
                // 文件可能不存在，忽略
            }

            // 重新创建空索引并打开
            ix_manager->create_index(tab_name, index.cols);
            auto ih = ix_manager->open_index(tab_name, index.cols);

            // 全表扫描，重新插入所有记录的索引项
            for (RmScan scan(fh); !scan.is_end(); scan.next()) {
                Rid rid = scan.rid();
                std::unique_ptr<RmRecord> rec;
                try {
                    rec = fh->get_record(rid, nullptr);
                } catch (...) {
                    continue;
                }
                if (rec == nullptr) continue;

                char* key = new char[index.col_tot_len];
                int offset = 0;
                for (int i = 0; i < index.col_num; ++i) {
                    memcpy(key + offset, rec->data + index.cols[i].offset, index.cols[i].len);
                    offset += index.cols[i].len;
                }
                ih->insert_entry(key, rid, nullptr);
                delete[] key;
            }

            sm_manager_->ihs_[ix_name] = std::move(ih);
        }
    }
    std::cerr << "[Recovery] rebuild_indexes done." << std::endl;
}
