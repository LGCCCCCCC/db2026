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
#include <chrono>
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
// 辅助函数：仅当索引项指向 target_rid 时才删除该 key 的索引项
//
// 方案 1（精确删除）：不再使用 delete_entry(key, nullptr) 的 key-only 删除——
// 它只删叶内第一个同 key 条目，而同 key 并发对（排名期两个事务并发读到同一
// d_next_o_id，插入相同 o_id，一个中止一个提交）中该条目可能恰好属于已提交行，
// key-only 删除会误删已提交行的索引项，恢复后 MAX/COUNT 走索引查不到（Post-crash
// NewOrder 链不变式 expected=3231/actual=3007 的根因方向）。改为按
// (key, target_rid) 精确删除"本行自己的条目"，绝不波及同 key 邻居。
//
// 方案 2（other_live_owner 保护）：删除前 get_value 枚举该 key 的全部索引条目。
// 若存在指向其它 rid、且该 rid 在堆中为活行（is_record_safe + get_record 不抛
// 异常）、行内索引键仍等于本 key 的条目，则该条目属于另一个（已提交的）活行——
// 是 other_live_owner，必须保留、不作为删除目标。真正的保护由方案 1 的精确删除
// 保证：delete_entry(key, target_rid) 只摘本行条目，不会像 key-only 版本那样把
// 活行条目一并删掉。
// ============================================================
static void delete_index_points_to(SmManager* sm_manager,
                                   const std::string& tab_name,
                                   const char* rec_data,
                                   const Rid& target_rid) {
    if (!sm_manager->db_.is_table(tab_name)) return;
    TabMeta& tab = sm_manager->db_.get_table(tab_name);
    auto* fh = sm_manager->fhs_.at(tab_name).get();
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
        std::vector<Rid> rids;
        try {
            ih->get_value(key.data(), &rids, nullptr);
        } catch (...) {
            continue;
        }
        bool points_to_target = false;
        for (auto& r : rids) {
            if (r.page_no == target_rid.page_no && r.slot_no == target_rid.slot_no) {
                points_to_target = true;
                break;
            }
        }
        if (!points_to_target) continue;

        // 方案 2：识别 other_live_owner（同 key 的其它活行索引项）。识别出来
        // 即说明该 key 的索引项属于已提交活行，仅作保护记录（供诊断）；删除
        // 动作本身仍只针对 target_rid 条目。
        bool other_live_owner = false;
        for (auto& r : rids) {
            if (r.page_no == target_rid.page_no && r.slot_no == target_rid.slot_no) continue;
            if (!is_record_safe(sm_manager->get_bpm(), fh, r)) continue;
            try {
                auto other = fh->get_record(r, nullptr);
                if (other == nullptr) continue;
                bool same_key = true;
                for (int i = 0; i < index.col_num; ++i) {
                    if (memcmp(other->data + index.cols[i].offset,
                               rec_data + index.cols[i].offset,
                               index.cols[i].len) != 0) {
                        same_key = false;
                        break;
                    }
                }
                if (same_key) {
                    other_live_owner = true;
                    break;
                }
            } catch (...) {
                // 读记录失败（slot 已删）：不构成活行 owner
            }
        }

        // 方案 1：按 (key, target_rid) 精确删除本行条目（幂等：不存在时返回 false）
        try {
            ih->delete_entry(key.data(), target_rid, nullptr);
        } catch (...) {
            // 条目不存在：幂等跳过
        }
        if (other_live_owner) {
            std::cerr << "[Recovery] delete_index_points_to: key protected by other_live_owner"
                      << " tab=" << tab_name << " rid=(" << target_rid.page_no << ","
                      << target_rid.slot_no << ")" << std::endl;
        }
    }
}

// ============================================================
// 方案3 辅助：按索引列从表记录提取索引键字节（与索引文件键布局一致）
// ============================================================
static std::vector<char> make_index_key(const IndexMeta& index, const char* rec_data) {
    std::vector<char> key(index.col_tot_len);
    int offset = 0;
    for (int i = 0; i < index.col_num; ++i) {
        memcpy(key.data() + offset, rec_data + index.cols[i].offset, index.cols[i].len);
        offset += index.cols[i].len;
    }
    return key;
}

// ============================================================
// 方案3 辅助：确保索引项 key → rid 存在（final 堆派生收敛）
//   - 已存在指向 rid 的条目 → 完成。
//   - key 当前指向其它 rid：若该 rid 是活行且行内索引键仍等于 key
//     （other_live_owner），说明 key 属于另一个已提交活行，保留其条目；
//     否则为陈旧/悬挂条目，精确删除后插入本 rid。
//   - 无条目 → 直接插入。
// 返回是否收敛成功（失败时调用方可重新入队候选，多轮重试）。
// ============================================================
static bool ensure_index_entry(SmManager* sm_manager, const std::string& tab_name,
                               const IndexMeta& index, const std::vector<char>& key,
                               const Rid& rid) {
    std::string ix_name = sm_manager->get_ix_manager()->get_index_name(tab_name, index.cols);
    auto it = sm_manager->ihs_.find(ix_name);
    if (it == sm_manager->ihs_.end()) return true;   // 索引已不存在：视为完成
    auto* ih = it->second.get();
    auto* fh = sm_manager->fhs_.at(tab_name).get();

    std::vector<Rid> rids;
    try {
        ih->get_value(key.data(), &rids, nullptr);
    } catch (...) {
        return false;
    }
    for (auto& r : rids) {
        if (r.page_no == rid.page_no && r.slot_no == rid.slot_no) return true;
    }
    if (!rids.empty()) {
        const Rid& existing = rids[0];
        bool existing_live = is_record_safe(sm_manager->get_bpm(), fh, existing);
        bool existing_same_key = false;
        if (existing_live) {
            try {
                auto other = fh->get_record(existing, nullptr);
                if (other != nullptr) {
                    bool same = true;
                    int koff = 0;
                    for (int i = 0; i < index.col_num; ++i) {
                        if (memcmp(other->data + index.cols[i].offset,
                                   key.data() + koff, index.cols[i].len) != 0) {
                            same = false;
                            break;
                        }
                        koff += index.cols[i].len;
                    }
                    existing_same_key = same;
                }
            } catch (...) {
            }
        }
        if (existing_live && existing_same_key) {
            // other_live_owner：key 属于其它活行（如已提交行），保留其条目
            return true;
        }
        // 陈旧/悬挂条目：精确删除（只删 existing 那条，不波及同 key 其它行）
        try {
            ih->delete_entry(key.data(), existing, nullptr);
        } catch (...) {
            return false;
        }
    }
    try {
        ih->insert_entry(key.data(), rid, nullptr);
    } catch (...) {
        return false;
    }
    return true;
}

// ============================================================
// 方案3 辅助：精确删除索引项 key → rid（不存在时幂等）
// ============================================================
static bool delete_exact_index_entry(SmManager* sm_manager, const std::string& tab_name,
                                     const IndexMeta& index, const std::vector<char>& key,
                                     const Rid& rid) {
    std::string ix_name = sm_manager->get_ix_manager()->get_index_name(tab_name, index.cols);
    auto it = sm_manager->ihs_.find(ix_name);
    if (it == sm_manager->ihs_.end()) return true;
    auto* ih = it->second.get();
    std::vector<Rid> rids;
    try {
        ih->get_value(key.data(), &rids, nullptr);
    } catch (...) {
        return false;
    }
    for (auto& r : rids) {
        if (r.page_no == rid.page_no && r.slot_no == rid.slot_no) {
            try {
                ih->delete_entry(key.data(), rid, nullptr);
            } catch (...) {
                return false;
            }
            return true;
        }
    }
    return true;
}

// ============================================================
// 辅助函数：确保索引项指向 rid（redo INSERT 专用）
//
// 已提交事务的 INSERT 必须保证索引最终指向自己的行。崩溃前磁盘上可能残留
// 已中止事务遗留的同 key 悬挂条目（指向旧 slot），此时直接 insert_entry 会
// 因 key 重复而失败（被 insert_into_indexes 静默吞掉），已提交行将无索引项。
// 这里先清理所有"不指向本行"的旧条目，再插入本行条目，保证幂等收敛。
// ============================================================
static void ensure_index_points_to(SmManager* sm_manager,
                                   const std::string& tab_name,
                                   const char* rec_data,
                                   const Rid& rid) {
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
        bool has_mine = false;
        // 快速路径：直接插入。key 不存在时一次完成（绝大多数已提交日志走这里），
        // 避免每条 INSERT 都做一次 get_value 树查找 + vector 分配的开销——
        // 千万级日志量下这是 redo 阶段索引维护的关键加速。
        page_id_t inserted = IX_NO_PAGE;
        try {
            inserted = ih->insert_entry(key.data(), rid, nullptr);
        } catch (...) {
            // 插入异常：交给下方慢路径兜底
        }
        if (inserted != IX_NO_PAGE) continue;

        // 慢路径：key 已存在（被同 key 悬挂条目占用），循环清理后重插。
        // 循环清理旧条目：get_value 每次只返回一个 rid，需反复查询直至
        // 条目全部指向本行（或清空）。正常情况至多清理一个悬挂条目。
        for (int guard = 0; guard < 8; ++guard) {
            std::vector<Rid> rids;
            try {
                ih->get_value(key.data(), &rids, nullptr);
            } catch (...) {
                break;
            }
            if (rids.empty()) break;
            has_mine = false;
            for (auto& r : rids) {
                if (r.page_no == rid.page_no && r.slot_no == rid.slot_no) {
                    has_mine = true;
                    break;
                }
            }
            if (has_mine) break;
            try {
                ih->delete_entry(key.data(), nullptr);
            } catch (...) {
                break;
            }
        }
        if (!has_mine) {
            try {
                ih->insert_entry(key.data(), rid, nullptr);
            } catch (...) {
                // 仍未插入成功（极端情况）：保持现状，避免恢复中断
            }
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
    bool created = false;
    while (target_page_no >= fh->get_file_hdr().num_pages) {
        // create_new_page_handle 内部调用 new_page，pin_count=1，
        // 必须手动 unpin，否则 buffer pool 耗尽后 new_page 返回 nullptr 崩溃
        RmPageHandle ph = fh->create_new_page_handle();
        int new_page_no = ph.page->get_page_id().page_no;
        int fd = fh->GetFd();
        buffer_pool_manager_->unpin_page(PageId{fd, new_page_no}, true);
        created = true;
    }
    // 仅当实际新建了页时才刷文件头。原先每条 INSERT 日志都无条件 flush_file_hdr()，
    // 无检查点全量重放 60 万条日志时会产生 60 万次小写入（每次 lseek+write），
    // 在慢盘/virtiofs 上会拖垮 90 秒重启预算。未建页时文件头未变化，无需刷写。
    if (created) {
        fh->flush_file_hdr();
    }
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
    const auto t0 = std::chrono::steady_clock::now();

    if (disk_manager_->GetLogFd() == -1) {
        return;
    }

    // checkpoint 偏移（db.log.ckpt）只决定 redo 的重放起点；事务归属分析
    // （redo_list_/undo_list_）和 undo 必须覆盖整个 WAL——CHECKPOINT 的
    // flush_all_pages 会把在途未提交事务的脏页刷盘，其日志在 checkpoint 之前，
    // 若从 checkpoint 偏移起扫，这些事务对恢复不可见，未提交行残留（COUNT 多行）。
    int start_offset = 0;
    {
        std::ifstream ckpt_in(CHECKPOINT_FILE);
        if (ckpt_in.is_open()) {
            ckpt_in >> start_offset;
            ckpt_in.close();
            redo_base_ = start_offset;
            std::cerr << "[Recovery] analyze: checkpoint start_offset=" << start_offset << std::endl;
        } else {
            std::cerr << "[Recovery] analyze: no checkpoint, scan from 0" << std::endl;
        }
    }

    // 把日志一次性读入内存（整个 WAL，从 0 开始），后续 analyze/redo/undo 都直接定位
    load_log_into_memory(0);

    // 检查 offset 处是否是一条结构合法的日志记录头：
    // log_type 取值合法 + 记录总长合理 + 整条记录完整落在日志镜像内。
    auto is_valid_header_at = [&](int offset) -> bool {
        const char* header_buf = log_at(offset, LOG_HEADER_SIZE);
        if (header_buf == nullptr) return false;
        LogRecord header;
        header.deserialize(header_buf);
        if (header.log_tot_len_ < LOG_HEADER_SIZE ||
            header.log_tot_len_ > LOG_BUFFER_SIZE) return false;
        if (header.log_type_ < LogType::UPDATE ||
            header.log_type_ > LogType::CHECKPOINT) return false;
        if (log_at(offset, header.log_tot_len_) == nullptr) return false;
        return true;
    };

    int offset = 0;

    // 起点校验：日志文件总是从 0 开始的合法记录边界（每次启动重建）。仅当整个
    // 文件为空或头部损坏时跳过恢复。
    if (!log_image_.empty() && !is_valid_header_at(offset)) {
        std::cerr << "[Recovery] analyze: invalid first log header, skip recovery" << std::endl;
        return;
    }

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

        // 记录日志中出现过的最大事务 ID（供重启后推进事务 ID 计数器，避免 ID 复用）
        if (header.log_tid_ > max_txn_id_) {
            max_txn_id_ = header.log_tid_;
        }
        // 记录日志中出现过的最大 LSN（供重启后对齐 LogManager 的 LSN 计数）
        if (header.lsn_ > max_lsn_) {
            max_lsn_ = header.lsn_;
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
                // 关键修复：已 abort 的事务不能从 undo_list_ 中移除。
                // 事务 abort 时，物理回滚只发生在内存（buffer pool）中；若回滚后的
                // 脏页在崩溃（SIGKILL）前未被驱逐落盘，磁盘上仍保留该事务的物理效果
                // （如被 DELETE 删除的行、被 INSERT 插入的行）。ABORT 日志只证明
                // "该事务未提交"，不证明"回滚已持久化"。
                // ARIES 语义：只要没有 COMMIT 日志，undo 阶段就必须撤销该事务的
                // 全部效果。undo 各分支（INSERT/DELETE/UPDATE）均按 slot 当前状态
                // 幂等执行，重复撤销已回滚的事务是安全的。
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

    // 预扫描：已提交事务的 UPDATE 占用的 rid → 最后一条已提交 UPDATE 偏移，
    // 供 undo UPDATE 依据"已提交的后来者优先"跳过误回滚（redo_list_ 此时已收敛）。
    collect_committed_update_offsets();

    std::cerr << "[Recovery] analyze done: redo=" << redo_list_.size()
              << " undo=" << undo_list_.size()
              << " entries=" << log_entries_.size()
              << " elapsed_ms=" << std::chrono::duration_cast<std::chrono::milliseconds>(
                                       std::chrono::steady_clock::now() - t0)
                                       .count()
              << std::endl;
}

// ============================================================
// redo 阶段
// ============================================================

void RecoveryManager::redo() {
    size_t error_count = 0;
    const auto t0 = std::chrono::steady_clock::now();
    for (auto& entry : log_entries_) {
        if (redo_list_.find(entry.txn_id) == redo_list_.end()) continue;
        // checkpoint 之前的已提交数据在 CHECKPOINT 的 flush_all_pages 时已落盘，
        // 无需（也不应）重放：预检点 INSERT 重放只会浪费时间，且可能二次写入。
        if (entry.offset < redo_base_) continue;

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
                    } else {
                        // slot 已占用：若当前记录不是本日志插入的记录（说明该 slot 在
                        // 崩溃前被某未提交事务的写入占用、随后被释放又复用），
                        // 已提交的插入必须获胜——覆盖旧记录并清理其索引项，
                        // 否则已提交行会因 redo 跳过而丢失。
                        auto cur = fh->get_record(log_rec.rid_, nullptr);
                        if (cur != nullptr &&
                            std::memcmp(cur->data, log_rec.insert_value_.data,
                                        fh->get_file_hdr().record_size) != 0) {
                            delete_from_indexes(sm_manager_, tab_name, cur->data);
                            fh->update_record(log_rec.rid_, log_rec.insert_value_.data, nullptr);
                        }
                    }
                    // 关键修复：确保索引项指向已提交行的 rid。磁盘上可能残留
                    // 已中止事务遗留的同 key 悬挂条目（指向旧 slot），直接
                    // insert_into_indexes 会因 key 重复而静默失败，已提交行将
                    // 在恢复后的索引扫描（MAX/COUNT）中丢失——云端 0 行根因之一。
                    // ensure_index_points_to 先清掉不指向本行的旧条目再插入。
                    ensure_index_points_to(sm_manager_, tab_name,
                                           log_rec.insert_value_.data, log_rec.rid_);
                    // 记录该 rid 已被已提交事务的 INSERT 占用，undo 阶段据此按
                    // 日志时间序判断 slot 上的记录归属（纯 key 表字节相同无法用
                    // memcmp 区分）。覆盖写入：同一 rid 多次重放时保留最后一条。
                    committed_insert_last_offset_[{fh->GetFd(), log_rec.rid_.page_no, log_rec.rid_.slot_no}] =
                        entry.offset;
                    break;
                }
                case LogType::DELETE: {
                    DeleteLogRecord log_rec;
                    log_rec.deserialize(log_buf);
                    std::string tab_name(log_rec.table_name_, log_rec.table_name_size_);
                    if (!sm_manager_->db_.is_table(tab_name)) break;

                    auto* fh = sm_manager_->fhs_.at(tab_name).get();
                    // 按 (key, rid) 精确删除本行条目（与方案1/方案3 一致：绝不使用
                    // key-only 删除，避免误删同 key 已提交行的唯一索引条目）。
                    delete_index_points_to(sm_manager_, tab_name,
                                           log_rec.delete_value_.data, log_rec.rid_);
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
                        // 读出当前物理记录（可能是 old_value 也可能已经是 new_value）
                        std::unique_ptr<RmRecord> cur;
                        try {
                            cur = fh->get_record(log_rec.rid_, nullptr);
                        } catch (...) {
                            cur.reset();
                        }
                        // 按 (key, rid) 精确删除本行条目：先删旧键（当前记录对应的键），
                        // 若当前键与新键不同再删新键残留。避免 key-only 删除误伤
                        // 同 key 已提交行的条目。
                        if (cur != nullptr) {
                            delete_index_points_to(sm_manager_, tab_name,
                                                   cur->data, log_rec.rid_);
                            if (std::memcmp(cur->data, log_rec.new_value_.data,
                                            fh->get_file_hdr().record_size) != 0) {
                                delete_index_points_to(sm_manager_, tab_name,
                                                       log_rec.new_value_.data, log_rec.rid_);
                            }
                        } else {
                            delete_index_points_to(sm_manager_, tab_name,
                                                   log_rec.old_value_.data, log_rec.rid_);
                            delete_index_points_to(sm_manager_, tab_name,
                                                   log_rec.new_value_.data, log_rec.rid_);
                        }
                        // 写入 new_value
                        fh->update_record(log_rec.rid_, log_rec.new_value_.data, nullptr);
                        // 确保 new_value 索引项指向本 rid（幂等收敛）
                        ensure_index_points_to(sm_manager_, tab_name,
                                               log_rec.new_value_.data, log_rec.rid_);
                    }
                    break;
                }
                default:
                    break;
            }
        } catch (std::exception& e) {
            std::cerr << "[Recovery] redo exception offset=" << entry.offset
                      << " type=" << static_cast<int>(entry.log_type)
                      << " txn=" << entry.txn_id << ": " << e.what() << std::endl;
            ++error_count;
        }
        // log_buf 指向内存镜像，无需释放
    }
    std::cerr << "[Recovery] redo done." << (error_count ? " exceptions=" + std::to_string(error_count) : "")
              << " elapsed_ms=" << std::chrono::duration_cast<std::chrono::milliseconds>(
                                       std::chrono::steady_clock::now() - t0)
                                       .count()
              << std::endl;
}

// ============================================================
// undo 阶段
// ============================================================

void RecoveryManager::collect_committed_insert_rids() {
    // 保护集以整个 WAL 为唯一事实来源：先清空（丢弃 redo 阶段的局部收集），
    // 再按日志顺序用已提交事务的 INSERT 收敛出每个 rid 上"最后一条已提交
    // INSERT"的偏移。undo INSERT 据此按日志时间序判定 slot 归属：
    //   本 INSERT 日志偏移 < 最后一条已提交 INSERT 偏移 → 本事务行已被更晚的
    //   已提交 INSERT 覆盖（slot 被复用）→ 跳过删除；
    //   否则本事务是 rid 上最后写入者 → memcmp 匹配即删除。
    // 与旧"最终占用"（set）判定的关键区别：场景 T2(commit) INSERT @S →
    // T3(未提交) DELETE @S → T1(未提交) INSERT @S 中，旧判定因 T2 使 S 入
    // 保护、T3 未提交不移除而误保护 S，导致 T1 的未提交行残留（恢复后 COUNT
    // 多行）；时间序判定下 T1 的 INSERT 是 S 上最后写入（偏移更大），正确删除。
    // 已提交事务的 DELETE 无需特殊处理：被其释放的 slot 若被未提交事务复用，
    // 该未提交 INSERT 的偏移必大于更早的已提交 INSERT，不受保护，照常删除。
    committed_insert_last_offset_.clear();
    committed_insert_key_rids_.clear();

    // 直接复用 analyze 阶段载入的全量 WAL 镜像（image_base_ == 0）
    int size = static_cast<int>(log_image_.size());
    if (size <= LOG_HEADER_SIZE) return;

    // 第一遍：确定哪些事务已提交
    std::set<txn_id_t> committed;
    int offset = 0;
    while (offset + LOG_HEADER_SIZE <= size) {
        LogRecord header;
        header.deserialize(log_image_.data() + offset);
        if (header.log_tot_len_ < LOG_HEADER_SIZE ||
            static_cast<int64_t>(offset) + header.log_tot_len_ > size) {
            break;
        }
        if (header.log_type_ == LogType::commit) {
            committed.insert(header.log_tid_);
        }
        offset += header.log_tot_len_;
    }

    // 第二遍：按日志顺序维护保护映射（已提交事务的 INSERT 覆盖写入，天然保留最后一条）
    offset = 0;
    while (offset + LOG_HEADER_SIZE <= size) {
        LogRecord header;
        header.deserialize(log_image_.data() + offset);
        if (header.log_tot_len_ < LOG_HEADER_SIZE ||
            static_cast<int64_t>(offset) + header.log_tot_len_ > size) {
            break;
        }
        if (committed.count(header.log_tid_) &&
            header.log_type_ == LogType::INSERT) {
            InsertLogRecord log_rec;
            log_rec.deserialize(log_image_.data() + offset);
            std::string tab_name(log_rec.table_name_, log_rec.table_name_size_);
            if (sm_manager_->db_.is_table(tab_name)) {
                auto* fh = sm_manager_->fhs_.at(tab_name).get();
                committed_insert_last_offset_[{fh->GetFd(), log_rec.rid_.page_no, log_rec.rid_.slot_no}] =
                    offset;
                // 方案3：记录"索引键 → 已提交 rid"，供 undo 后 final 收敛把
                // 被中止行占用的索引键重指向同键的已提交行（同 key 并发对：
                // 两个事务读到同一 d_next_o_id 插入相同 o_id，一个中止一个提交）。
                TabMeta& tab = sm_manager_->db_.get_table(tab_name);
                for (auto& index : tab.indexes) {
                    std::string ix_name =
                        sm_manager_->get_ix_manager()->get_index_name(tab_name, index.cols);
                    auto ikey = make_index_key(index, log_rec.insert_value_.data);
                    committed_insert_key_rids_[ix_name + "\x1f" +
                        std::string(ikey.begin(), ikey.end())] = log_rec.rid_;
                }
            }
        }
        offset += header.log_tot_len_;
    }
}

// ============================================================
// 预扫描：收集日志窗口（log_entries_）内每个 rid 的最后一条已提交 UPDATE 偏移。
//
// undo UPDATE 依据"已提交的后来者优先"跳过恢复：若某 rid 在本（待撤销）日志之后
// 还存在已提交的 UPDATE，当前物理值必属已提交事务，恢复 old_value 会误回滚已提交
// 的写入。背景：运行时已 abort 事务会释放记录锁，后续已提交事务可写同一行且可能
// 写入字节完全相同的记录（district d_next_o_id 自增场景：abort 前写入的值被驱逐
// 落盘，rollback 只回滚内存页；后续提交事务基于回滚后的值写出相同字节）。undo 的
// memcmp 无法区分记录归属，必须按日志顺序判定"谁后写谁优先"。
// ============================================================
void RecoveryManager::collect_committed_update_offsets() {
    committed_update_last_offset_.clear();
    for (auto& entry : log_entries_) {
        if (entry.log_type != LogType::UPDATE) continue;
        if (redo_list_.find(entry.txn_id) == redo_list_.end()) continue;
        const char* log_buf = log_at(entry.offset, static_cast<int>(entry.log_tot_len));
        if (log_buf == nullptr) continue;
        UpdateLogRecord log_rec;
        log_rec.deserialize(log_buf);
        std::string tab_name(log_rec.table_name_, log_rec.table_name_size_);
        if (!sm_manager_->db_.is_table(tab_name)) continue;
        auto* fh = sm_manager_->fhs_.at(tab_name).get();
        // 按 offset 递增顺序遍历，直接覆盖写入：最终保留该 rid 的最后一条已提交 UPDATE 偏移
        committed_update_last_offset_[{fh->GetFd(), log_rec.rid_.page_no, log_rec.rid_.slot_no}] =
            entry.offset;
    }
}

// ============================================================
// 预扫描：收集每个 rid 的全部 INSERT 历史（日志序），供 undo DELETE 判定归属
//
// 场景：T0(commit) INSERT X @ slot R → T1(未提交) DELETE X → T2(commit) INSERT Y
// 复用 slot R → SIGKILL。恢复期 undo DELETE 发现 slot R 已被 Y 占用且字节不同，
// 无法用 memcmp 判定 X 是否应恢复。正确判据：插入 X 的那条 INSERT（slot R 上、
// 本 DELETE 之前最近一条）是否来自已提交事务——是则 X 是已提交行，必须恢复到
// 新空闲 slot；否则 X 属未提交事务，由该事务的 undo INSERT 收敛，不得复活幽灵。
// 纯 key 表（如 new_orders）字节完全相同，必须按日志序而非内容判定。
// ============================================================
void RecoveryManager::collect_rid_insert_history() {
    rid_insert_history_.clear();

    int size = static_cast<int>(log_image_.size());
    if (size <= LOG_HEADER_SIZE) return;

    // 第一遍：确定哪些事务已提交
    std::set<txn_id_t> committed;
    int offset = 0;
    while (offset + LOG_HEADER_SIZE <= size) {
        LogRecord header;
        header.deserialize(log_image_.data() + offset);
        if (header.log_tot_len_ < LOG_HEADER_SIZE ||
            static_cast<int64_t>(offset) + header.log_tot_len_ > size) {
            break;
        }
        if (header.log_type_ == LogType::commit) {
            committed.insert(header.log_tid_);
        }
        offset += header.log_tot_len_;
    }

    // 第二遍：按日志序追加每 rid 的 INSERT 历史（offset 递增有序）
    offset = 0;
    while (offset + LOG_HEADER_SIZE <= size) {
        LogRecord header;
        header.deserialize(log_image_.data() + offset);
        if (header.log_tot_len_ < LOG_HEADER_SIZE ||
            static_cast<int64_t>(offset) + header.log_tot_len_ > size) {
            break;
        }
        if (header.log_type_ == LogType::INSERT) {
            InsertLogRecord log_rec;
            log_rec.deserialize(log_image_.data() + offset);
            std::string tab_name(log_rec.table_name_, log_rec.table_name_size_);
            if (sm_manager_->db_.is_table(tab_name)) {
                auto* fh = sm_manager_->fhs_.at(tab_name).get();
                rid_insert_history_[{fh->GetFd(), log_rec.rid_.page_no, log_rec.rid_.slot_no}]
                    .emplace_back(offset, committed.count(header.log_tid_) > 0);
            }
        }
        offset += header.log_tot_len_;
    }
}

void RecoveryManager::undo() {
    size_t error_count = 0;
    const auto t0 = std::chrono::steady_clock::now();
    index_repair_candidates_.clear();

    // 预收集：每个 rid 上最后一条已提交 INSERT 的 WAL 偏移（覆盖整个 WAL，含
    // checkpoint 前）。已提交、已落盘的行可能与未提交事务复用同一 slot（纯 key
    // 表如 new_orders 字节完全相同，undo 的 memcmp 无法区分记录归属）。无条件
    // 全量扫描：有 checkpoint 时补上"checkpoint 前已落盘的已提交 INSERT"，无
    // checkpoint（redo_base_ == 0）时也提供保护依据（redo 阶段只能收集重放过的
    // 已提交 INSERT，且按"最后写入者"时间序判定与 redo 阶段收集一致）。
    collect_committed_insert_rids();
    // 全量 WAL 的 rid INSERT 历史：供 undo DELETE 判定"原 slot 被复用时被删行
    // 是否由已提交事务插入"。必须在整个 WAL（含 checkpoint 前）上扫描。
    collect_rid_insert_history();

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
                    // 按日志时间序判定 slot 归属：仅当该 rid 上存在"晚于本 INSERT
                    // 日志"的已提交 INSERT（即本事务插入的行已被更晚的已提交 INSERT
                    // 覆盖、slot 被复用）时，当前记录必属已提交事务，跳过删除。
                    // 不能按"最终占用"判定：场景 T2(commit) INSERT @S → T3(未提交)
                    // DELETE @S → T1(未提交) INSERT @S 中，T1 是 S 上最后写入者，
                    // 其未提交行必须删除；若因 T2 曾占用 S 而误保护，T1 行残留
                    // （恢复后 COUNT 多行，云端 post-crash new_orders 签名）。
                    auto pit = committed_insert_last_offset_.find(
                        {fh->GetFd(), log_rec.rid_.page_no, log_rec.rid_.slot_no});
                    if (pit != committed_insert_last_offset_.end() &&
                        pit->second > entry.offset) {
                        break;
                    }
                    // 仅当 slot 中当前记录正是本事务插入的记录时才撤销（删除）：
                    // 若 slot 已被其它（已提交）事务复用，删除会误伤已提交行，
                    // 这正是云端"关键点查询返回 0 行"（SQL result shape mismatch）的根因。
                    if (is_record_safe(buffer_pool_manager_, fh, log_rec.rid_)) {
                        auto cur = fh->get_record(log_rec.rid_, nullptr);
                        if (cur != nullptr &&
                            std::memcmp(cur->data, log_rec.insert_value_.data,
                                        fh->get_file_hdr().record_size) == 0) {
                            // 本事务的记录仍在原 slot：仅当索引项指向本 rid 时才删除。
                            // 同名 key 可能已被另一个已提交事务占用（并发 NewOrder
                            // 读到同一 d_next_o_id，一个中止一个提交），按 key 无条件
                            // 删除会误删已提交行的索引项——云端 0 行的根因。
                            delete_index_points_to(sm_manager_, tab_name,
                                                   log_rec.insert_value_.data, log_rec.rid_);
                            // 方案3：记录候选，final 收敛把同 key 并发对中本行
                            // 占用的索引键重指向同键的已提交行（若有）。
                            add_index_repair_candidate(tab_name, log_rec.rid_,
                                                       &log_rec.insert_value_);
                            fh->delete_record(log_rec.rid_, nullptr);
                        } else if (cur != nullptr) {
                            // slot 被复用：复用者可能就是与本日志同 key 的已提交行
                            // （并发 NewOrder 读到同一 d_next_o_id，一个中止一个提交），
                            // 该 key 的索引项属于它，必须保留。仅当复用者的索引 key
                            // 与本日志记录不同时，指向本 rid 的条目才是本事务的悬挂项，
                            // 才可删除（同样按 rid 校验）。
                            bool same_key = true;
                            TabMeta& tab = sm_manager_->db_.get_table(tab_name);
                            for (auto& index : tab.indexes) {
                                for (int i = 0; i < index.col_num; ++i) {
                                    if (memcmp(cur->data + index.cols[i].offset,
                                               log_rec.insert_value_.data + index.cols[i].offset,
                                               index.cols[i].len) != 0) {
                                        same_key = false;
                                        break;
                                    }
                                }
                                if (!same_key) break;
                            }
                            if (!same_key) {
                                delete_index_points_to(sm_manager_, tab_name,
                                                       log_rec.insert_value_.data,
                                                       log_rec.rid_);
                                // 方案3：悬挂项清理后仍记录候选，final 收敛兜底
                                add_index_repair_candidate(tab_name, log_rec.rid_,
                                                           &log_rec.insert_value_);
                            }
                        }
                    } else {
                        // 堆中本 rid 已无记录（物理删除已落盘 / slot 被复用者释放）：
                        // 仍可能残留指向本 rid 的悬挂索引条目（例如 bulk_load 把该键
                        // 分给了本行、随后本行被其它撤销删除）。登记候选，final 收敛
                        // 负责清理悬挂项并把同键索引项交还给已提交行（对齐参考实现
                        // remove_record_if_matches 的 heap-missing 分支）。
                        add_index_repair_candidate(tab_name, log_rec.rid_,
                                                   &log_rec.insert_value_);
                    }
                    break;
                }
                case LogType::DELETE: {
                    // undo DELETE = 重新插入记录。对齐参考实现的 restore_record_if_matches：
                    //   缺失（slot 空闲）→ 原位置恢复；已是 desired → 幂等跳过；
                    //   被其他记录占用 → 需判定被删行归属后决定恢复或跳过。
                    DeleteLogRecord log_rec;
                    log_rec.deserialize(log_buf);
                    std::string tab_name(log_rec.table_name_, log_rec.table_name_size_);
                    if (!sm_manager_->db_.is_table(tab_name)) break;

                    auto* fh = sm_manager_->fhs_.at(tab_name).get();
                    ensure_page_exists(fh, log_rec.rid_.page_no);
                    if (!is_record_safe(buffer_pool_manager_, fh, log_rec.rid_)) {
                        // 原 slot 仍空闲（被删记录的物理删除已落盘）：恢复原位置
                        fh->insert_record(log_rec.rid_, log_rec.delete_value_.data);
                        // 方案3：记录候选，final 收敛兜底索引
                        add_index_repair_candidate(tab_name, log_rec.rid_,
                                                   &log_rec.delete_value_);
                        ensure_index_points_to(sm_manager_, tab_name,
                                               log_rec.delete_value_.data, log_rec.rid_);
                    } else {
                        // 原 slot 被占用：仅当占用者正是被删值本身（物理删除未落盘）时
                        // 幂等补齐索引。若被其他记录占用，说明该 slot 已被后来的事务复用
                        // （典型：已提交 NewOrder 复用了"已中止 INSERT + 已中止 DELETE"
                        // 释放的 slot）。此时不能一律跳过：被删行若由已提交事务插入
                        // （T0 commit INSERT X → T1 未提交 DELETE X → T2 commit INSERT Y
                        // 复用 slot），撤销本 DELETE 必须恢复 X——但原 slot 已属已提交的 Y，
                        // 只能恢复到新空闲 slot 并重建索引，否则已提交行 X 永久丢失
                        // （恢复后 COUNT/点查少行的根因）。反之若被删行由未提交事务插入
                        // （该事务 INSERT 后又 DELETE），其最终归属由该事务的 undo INSERT
                        // 收敛，此处必须跳过，否则会"复活"一行本不存在的幽灵记录
                        // （恢复后 COUNT 多行的根因）。判定依据：slot 上、本 DELETE 日志
                        // 之前最近一条 INSERT 是否来自已提交事务（纯 key 表 memcmp 无法
                        // 区分归属，必须按日志序判定）。
                        auto cur = fh->get_record(log_rec.rid_, nullptr);
                        size_t rec_size = fh->get_file_hdr().record_size;
                        if (cur != nullptr &&
                            std::memcmp(cur->data, log_rec.delete_value_.data, rec_size) == 0) {
                            // 记录已在原位置，补齐可能缺失的索引项（确保指向本行 rid）
                            ensure_index_points_to(sm_manager_, tab_name,
                                                   log_rec.delete_value_.data, log_rec.rid_);
                        } else {
                            // 二分查找本 DELETE 之前（offset 严格小于 entry.offset）的
                            // 最后一条 INSERT，判定其事务是否已提交。
                            auto hist_key = std::tuple<int, int, int>{
                                fh->GetFd(), log_rec.rid_.page_no, log_rec.rid_.slot_no};
                            auto hist_it = rid_insert_history_.find(hist_key);
                            if (hist_it != rid_insert_history_.end()) {
                                auto& hist = hist_it->second;  // offset 递增有序
                                int lo = 0, hi = static_cast<int>(hist.size());
                                while (lo < hi) {
                                    int mid = (lo + hi) / 2;
                                    if (hist[mid].first < entry.offset) {
                                        lo = mid + 1;
                                    } else {
                                        hi = mid;
                                    }
                                }
                                if (lo > 0 && hist[lo - 1].second) {
                                    // 被删行由已提交事务插入：恢复到新空闲 slot
                                    Rid new_rid = fh->insert_record(
                                        log_rec.delete_value_.data, nullptr);
                                    // 方案3：记录候选，final 收敛兜底索引
                                    add_index_repair_candidate(tab_name, new_rid,
                                                               &log_rec.delete_value_);
                                    ensure_index_points_to(sm_manager_, tab_name,
                                                           log_rec.delete_value_.data,
                                                           new_rid);
                                }
                            }
                        }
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
                    // 已提交的后来者优先：若该 rid 在本日志（offset）之后还存在已提交的
                    // UPDATE，当前物理值必属已提交事务（可能由 redo 写入，也可能与已
                    // abort 事务落盘的字节完全相同）——恢复 old_value 会误回滚已提交的
                    // 写入（district d_next_o_id 自增在崩溃恢复后少 1 的根因）。已 abort
                    // 事务释放了记录锁，后续已提交事务可写同一行且字节完全一致，memcmp
                    // 无法区分归属，必须按日志顺序判定"谁后写谁优先"。
                    auto update_key = std::tuple<int, int, int>{
                        fh->GetFd(), log_rec.rid_.page_no, log_rec.rid_.slot_no};
                    auto up_it = committed_update_last_offset_.find(update_key);
                    if (up_it != committed_update_last_offset_.end() &&
                        up_it->second > entry.offset) {
                        break;
                    }
                    // 仅当 slot 当前记录仍是本事务写入的 new_value 时才恢复旧值；
                    // 已是 old_value → 重复撤销，幂等跳过；被其它记录占用 → slot 复用，跳过。
                    if (is_record_safe(buffer_pool_manager_, fh, log_rec.rid_)) {
                        auto cur = fh->get_record(log_rec.rid_, nullptr);
                        if (cur != nullptr) {
                            size_t rec_size = fh->get_file_hdr().record_size;
                            if (std::memcmp(cur->data, log_rec.new_value_.data, rec_size) == 0) {
                                // 仅当 new_value 的索引项指向本 rid 时才删除（避免误删
                                // 同 key 的已提交行条目）；恢复旧值后确保旧值索引项存在。
                                delete_index_points_to(sm_manager_, tab_name,
                                                       log_rec.new_value_.data, log_rec.rid_);
                                // 方案3：记录候选（旧值/新值镜像），final 收敛兜底
                                add_index_repair_candidate(tab_name, log_rec.rid_,
                                                           &log_rec.old_value_);
                                add_index_repair_candidate(tab_name, log_rec.rid_,
                                                           &log_rec.new_value_);
                                fh->update_record(log_rec.rid_, log_rec.old_value_.data, nullptr);
                                ensure_index_points_to(sm_manager_, tab_name,
                                                       log_rec.old_value_.data, log_rec.rid_);
                            }
                        }
                    }
                    break;
                }
                default:
                    break;
            }
        } catch (std::exception& e) {
            std::cerr << "[Recovery] undo exception offset=" << entry.offset
                      << " type=" << static_cast<int>(entry.log_type)
                      << " txn=" << entry.txn_id << ": " << e.what() << std::endl;
            ++error_count;
        }
        // log_buf 指向内存镜像，无需释放
    }

    // 方案3：final 堆派生收敛兜底 —— undo 删除行/索引项后，把同 key 并发对中被
    // 中止行占用的索引键重指向同键的已提交行，并对撤销触碰过的行做一次索引收敛。
    repair_index_candidates();

    std::cerr << "[Recovery] undo done." << (error_count ? " exceptions=" + std::to_string(error_count) : "")
              << " elapsed_ms=" << std::chrono::duration_cast<std::chrono::milliseconds>(
                                       std::chrono::steady_clock::now() - t0)
                                       .count()
              << std::endl;
    log_entries_.clear();
    redo_list_.clear();
    undo_list_.clear();
    // 释放日志内存镜像（恢复结束后不再需要，避免长期占用数百 MB）
    log_image_.clear();
    log_image_.shrink_to_fit();
}

// ============================================================
// 方案3：登记一个待收敛候选（undo 撤销过程中删除/恢复的行）
//
// stale_image 为该 rid 在日志中的记录镜像（如 undo INSERT 的 insert_value、
// undo UPDATE 的 old/new_value），用于派生其占用的索引键。同 rid 去重。
// ============================================================
void RecoveryManager::add_index_repair_candidate(const std::string& tab_name, const Rid& rid,
                                                 const RmRecord* stale_image) {
    if (!sm_manager_->db_.is_table(tab_name)) return;
    auto* fh = sm_manager_->fhs_.at(tab_name).get();
    auto key = std::tuple<int, int, int>{fh->GetFd(), rid.page_no, rid.slot_no};
    auto [pos, inserted] = index_repair_candidates_.try_emplace(key);
    IndexRepairCandidate& cand = pos->second;
    if (inserted) {
        cand.table_name = tab_name;
        cand.rid = rid;
    }
    if (stale_image == nullptr || stale_image->data == nullptr) return;
    if (stale_image->size != fh->get_file_hdr().record_size) return;
    std::vector<char> bytes(stale_image->data, stale_image->data + stale_image->size);
    for (auto& s : cand.stale_images) {
        if (s == bytes) return;
    }
    cand.stale_images.push_back(std::move(bytes));
}

// ============================================================
// 方案3：undo 全部完成后的 final 堆派生索引收敛
//
// 对每个候选行：活行 → 确保其索引项（key=堆行当前索引键 → rid）；
// 死行 → 删除指向本 rid 的悬挂条目，并把同键索引项交还给同 key 的已提交行
// （修复 bulk_load keep-first 把键分给中止行后、undo 删键导致已提交行无索引项
// 的问题——Post-crash NewOrder 链不变式 expected=3231/actual=3007 的根因）。
// 收敛失败的候选会重新入队，至多 4 轮。
// ============================================================
void RecoveryManager::repair_index_candidates() {
    const auto t0 = std::chrono::steady_clock::now();
    size_t total = 0;
    for (size_t round = 0; !index_repair_candidates_.empty() && round < 4; ++round) {
        std::vector<IndexRepairCandidate> pending;
        pending.reserve(index_repair_candidates_.size());
        for (auto& entry : index_repair_candidates_) {
            pending.push_back(std::move(entry.second));
        }
        index_repair_candidates_.clear();
        total += pending.size();
        for (auto& c : pending) {
            reconcile_current_indexes(c.table_name, c.rid, c.stale_images);
        }
    }
    index_repair_candidates_.clear();
    std::cerr << "[Recovery] repair_index_candidates done. candidates=" << total
              << " redirects=" << index_repair_redirects_
              << " elapsed_ms=" << std::chrono::duration_cast<std::chrono::milliseconds>(
                                       std::chrono::steady_clock::now() - t0)
                                       .count()
              << std::endl;
}

void RecoveryManager::reconcile_current_indexes(
    const std::string& tab_name, const Rid& rid,
    const std::vector<std::vector<char>>& stale_images) {
    if (!sm_manager_->db_.is_table(tab_name)) return;
    TabMeta& tab = sm_manager_->db_.get_table(tab_name);
    auto* fh = sm_manager_->fhs_.at(tab_name).get();

    // 当前堆中该 rid 是否仍有活行（undo 可能已删除/恢复该行）
    std::unique_ptr<RmRecord> current;
    if (is_record_safe(buffer_pool_manager_, fh, rid)) {
        try {
            current = fh->get_record(rid, nullptr);
        } catch (...) {
            current.reset();
        }
    }
    const size_t rec_size = fh->get_file_hdr().record_size;

    for (auto& index : tab.indexes) {
        std::string ix_name =
            sm_manager_->get_ix_manager()->get_index_name(tab_name, index.cols);
        if (sm_manager_->ihs_.find(ix_name) == sm_manager_->ihs_.end()) continue;

        std::vector<char> cur_key;
        if (current != nullptr) {
            // 活行：确保索引项指向本 rid（键 = 堆行当前的索引键）
            cur_key = make_index_key(index, current->data);
            if (!ensure_index_entry(sm_manager_, tab_name, index, cur_key, rid)) {
                add_index_repair_candidate(tab_name, rid, nullptr);
            }
        }

        for (auto& stale : stale_images) {
            if (stale.size() != rec_size) continue;
            auto stale_key = make_index_key(index, stale.data());
            if (current != nullptr && stale_key == cur_key) continue;
            if (!delete_exact_index_entry(sm_manager_, tab_name, index, stale_key, rid)) {
                add_index_repair_candidate(tab_name, rid, nullptr);
                continue;
            }
            // 重指向已提交行：被本（已删除的）行占用的索引键，若全量 WAL 中存在
            // 同键的已提交 INSERT 且其行在堆中仍为活行、行内索引键仍等于该键，
            // 则把键交还给已提交行。
            const std::string map_key =
                ix_name + "\x1f" + std::string(stale_key.begin(), stale_key.end());
            auto m_it = committed_insert_key_rids_.find(map_key);
            if (m_it == committed_insert_key_rids_.end()) continue;
            const Rid& other = m_it->second;
            if (other.page_no == rid.page_no && other.slot_no == rid.slot_no) continue;
            if (!is_record_safe(buffer_pool_manager_, fh, other)) continue;
            try {
                auto other_rec = fh->get_record(other, nullptr);
                if (other_rec == nullptr) continue;
                if (make_index_key(index, other_rec->data) != stale_key) continue;
            } catch (...) {
                continue;
            }
            if (!ensure_index_entry(sm_manager_, tab_name, index, stale_key, other)) {
                add_index_repair_candidate(tab_name, other, nullptr);
            } else {
                ++index_repair_redirects_;
                std::cerr << "[Recovery]   redirect: " << ix_name
                          << " key_size=" << stale_key.size()
                          << " ghost=(" << rid.page_no << "," << rid.slot_no << ")"
                          << " -> committed=(" << other.page_no << "," << other.slot_no << ")"
                          << std::endl;
            }
        }
    }
}
