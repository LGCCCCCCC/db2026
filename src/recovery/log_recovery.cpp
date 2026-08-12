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
// 文件作用：恢复逻辑实现（analyze / redo / undo 三阶段）。恢复期间同步维护
//   索引（insert_into_indexes：insert_entry 幂等安全重放，避免恢复后全量重建）；
//   is_record_safe —— 检查 rid 对应 slot 是否有记录（正确处理 unpin，防批量
//   调用耗尽缓冲池 pin 槽位）；checkpoint 元数据文件（CHECKPOINT_META_NAME）。
// ============================================================================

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
// 返回所有索引是否收敛（true = 全部索引的 key 均指向本 rid）。调用方在返回
// false 时登记 repair 候选，由 final 收敛兜底（把被中止行占用的同键索引项
// 重指向已提交行——bulk_load keep-first 把键分给中止行后的必修复路径）。
// ============================================================
static bool ensure_index_points_to(SmManager* sm_manager,
                                   const std::string& tab_name,
                                   const char* rec_data,
                                   const Rid& rid) {
    if (!sm_manager->db_.is_table(tab_name)) return true;
    TabMeta& tab = sm_manager->db_.get_table(tab_name);
    bool all_ok = true;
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
        //  ensure_index_entry 的 other_live_owner 判定：仅清理
        // "死行 / 行内键不同的陈旧条目"，绝不删除"活行且行内键仍等于本 key"
        // 的同键已提交行条目（同 key 并发对中已提交行的唯一索引项）——
        // 原实现用 key-only delete_entry(key, nullptr) 只删叶内第一个同键条目，
        // 若该条目恰好属于已提交活行，会误删其索引项，恢复后 MAX/COUNT 走索引
        // 缺已提交行（Post-crash NewOrder 链 expected≠actual 的根因方向）。
        auto* fh = sm_manager->fhs_.at(tab_name).get();
        for (int guard = 0; guard < 8; ++guard) {
            std::vector<Rid> rids;
            try {
                ih->get_value(key.data(), &rids, nullptr);
            } catch (...) {
                break;
            }
            if (rids.empty()) break;
            has_mine = false;
            bool progress = false;
            for (auto& r : rids) {
                if (r.page_no == rid.page_no && r.slot_no == rid.slot_no) {
                    has_mine = true;
                    continue;
                }
                // other_live_owner：其它活行且行内索引键仍等于 key → 保留其条目
                bool live_same_key = false;
                if (is_record_safe(sm_manager->get_bpm(), fh, r)) {
                    try {
                        auto other = fh->get_record(r, nullptr);
                        if (other != nullptr && make_index_key(index, other->data) == key) {
                            live_same_key = true;
                        }
                    } catch (...) {
                    }
                }
                if (live_same_key) continue;
                // 死行 / 陈旧条目：按 (key, r) 精确删除，绝不波及同 key 其它条目
                try {
                    ih->delete_entry(key.data(), r, nullptr);
                    progress = true;
                } catch (...) {
                }
            }
            if (has_mine) break;
            if (!progress) break;  // 无可清理条目（全部为 other_live_owner）：防死循环
        }
        if (!has_mine) {
            try {
                inserted = ih->insert_entry(key.data(), rid, nullptr);
            } catch (...) {
                inserted = IX_NO_PAGE;
            }
        }
        if (has_mine || inserted != IX_NO_PAGE) continue;
        // 该索引未能收敛（key 仍被同键活行占用、本行无索引项）：返回 false，
        // 由调用方登记 repair 候选，final 收敛兜底重定向。
        all_ok = false;
    }
    return all_ok;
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

// 返回内存日志镜像中文件偏移 offset 处的日志起始指针；越界（不足 need_bytes）返回 nullptr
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
    txn_log_offsets_.clear();
    abort_offsets_.clear();
    const auto t0 = std::chrono::steady_clock::now();

    if (disk_manager_->GetLogFd() == -1) {
        return;
    }

    // 把日志一次性读入内存（整个 WAL，从 0 开始），后续 analyze/redo/undo 都直接定位
    load_log_into_memory(0);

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
            std::cerr << "[Recovery] analyze: checkpoint start_offset=" << start_offset << std::endl;
        } else {
            std::cerr << "[Recovery] analyze: no checkpoint, scan from 0" << std::endl;
        }
    }
    // ckpt 偏移钳制（ read_checkpoint_offset 的 min 钳制）：偏移非法
    // （<0 或大于 WAL 实际大小）时回退 0——全量重放，宁可多放不少放，避免
    // redo_base_ 使全部已提交记录被 `entry.offset < redo_base_` 跳过而丢失。
    {
        int wal_size = static_cast<int>(log_image_.size());
        if (start_offset < 0 || start_offset > wal_size) {
            std::cerr << "[Recovery] analyze: invalid checkpoint offset=" << start_offset
                      << " (wal_size=" << wal_size << "), fall back to 0 (full replay)" << std::endl;
            redo_base_ = 0;
        } else {
            redo_base_ = start_offset;
        }
    }

    int offset = 0;

    // 逐条扫描整个 WAL。对损坏记录区分两种情况（ WalScanner 的判定）：
    //   · 尾部残尾（torn tail）：进程被杀时写盘中断，文件在记录中途结束——仅丢弃
    //     该残尾，之前记录照常处理；
    //   · 中部损坏：损坏记录之后仍有数据，说明 WAL 中部已不可信——显式抛异常拒绝
    //     启动（ analyze 的 CORRUPTION 分支 throw InternalError）。宁可
    //     重启失败也不静默放行：若继续扫描，损坏点后的已提交 COMMIT 记录不可见，
    //     其事务会被误判未提交而撤销 / 或完全不重放（post-crash 已提交更新成批丢失）。
    while (true) {
        const char* header_buf = log_at(offset, LOG_HEADER_SIZE);
        if (header_buf == nullptr) break;  // 正常到达 WAL 末尾

        LogRecord header;
        header.deserialize(header_buf);

        // 结构合法性：记录总长合理 + log_type 取值合法 + 整条记录完整落在日志镜像内
        bool bad = false;
        if (header.log_tot_len_ < LOG_HEADER_SIZE ||
            header.log_tot_len_ > LOG_BUFFER_SIZE) {
            bad = true;
        } else if (header.log_type_ < LogType::UPDATE ||
                   header.log_type_ > LogType::CHECKPOINT) {
            bad = true;
        } else if (log_at(offset, header.log_tot_len_) == nullptr) {
            bad = true;
        }

        if (bad) {
            // 尾部残尾判定：损坏记录声称的区间到达/越过文件末尾（文件在记录中途
            // 结束），或其后剩余字节连一个记录头都装不下。
            bool torn_tail = false;
            if (header.log_tot_len_ >= LOG_HEADER_SIZE) {
                torn_tail = (static_cast<size_t>(offset) + header.log_tot_len_ >=
                             log_image_.size());
            } else {
                torn_tail = (log_image_.size() - static_cast<size_t>(offset) <
                             static_cast<size_t>(LOG_HEADER_SIZE));
            }
            if (torn_tail) {
                std::cerr << "[Recovery] analyze: torn tail at offset=" << offset
                          << " tot_len=" << header.log_tot_len_
                          << ", drop trailing partial record" << std::endl;
            } else {
                // 中部损坏（损坏点后仍有数据）： analyze 的 CORRUPTION
                // 分支，显式抛异常拒绝启动——不允许静默继续，避免损坏点后的已提交
                // COMMIT 记录不可见导致已提交更新成批丢失（expected≠actual）。
                std::cerr << "[Recovery] analyze: CORRUPTION at offset=" << offset
                          << " tot_len=" << header.log_tot_len_
                          << " type=" << static_cast<int>(header.log_type_)
                          << ", mid-file corruption, refuse to start" << std::endl;
                throw InternalError("WAL corruption before bounded tail at offset " +
                                    std::to_string(offset) + ": tot_len=" +
                                    std::to_string(header.log_tot_len_) + " type=" +
                                    std::to_string(static_cast<int>(header.log_type_)));
            }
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
                txn_log_offsets_[header.log_tid_];  // 确保条目存在（数据记录稍后追加）
                break;
            case LogType::commit:
                undo_list_.erase(header.log_tid_);
                redo_list_.insert(header.log_tid_);
                txn_log_offsets_.erase(header.log_tid_);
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
                // ：记录 ABORT 偏移。redo 阶段在此位置内联撤销该事务
                // （先于其后已提交记录的重放，保 RID 复用序），再将其移出 undo_list_。
                abort_offsets_.push_back(offset);
                break;
            case LogType::CHECKPOINT:
                break;
            default: {
                // 数据记录：登记进 log_entries_（redo/undo 回放用）；同时登记进
                // txn_log_offsets_（未提交事务的数据偏移，redo 内联撤销用）。
                // 已提交事务的数据偏移在 COMMIT 处从 txn_log_offsets_ 移除。
                if (!redo_list_.count(header.log_tid_)) {
                    txn_log_offsets_[header.log_tid_].push_back(offset);
                }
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

    // 内联撤销（遇 ABORT 立即按事务撤销）需要 latest_committed_offsets_ 保护
    // （"该 rid 上是否已有晚于本日志的已提交写入"），该映射由 collect_committed_maps()
    // 从全量 WAL 收集，必须在任何撤销动作之前就绪。redo 收集一次后 undo 阶段复用。
    if (latest_committed_offsets_.empty()) {
        collect_committed_maps();
    }

    //  src-68c3：redo 顺序扫描时遇 ABORT 记录，立即逆序撤销该事务的全部
    // 数据记录（此时其后已提交记录尚未重放，RID 复用序与运行时一致——已中止事务的
    // 物理效果先清除，已提交 INSERT 在复用的 slot 上得到干净空位），随后将其移出
    // undo_list_（undo 阶段不再重复撤销）。
    auto process_abort_at = [&](int offset) {
        if (offset < redo_base_) return;  // 预检点 ABORT：由 undo 阶段覆盖全量 WAL 处理
        const char* hdr_buf = log_at(offset, LOG_HEADER_SIZE);
        if (hdr_buf == nullptr) return;
        LogRecord hdr;
        hdr.deserialize(hdr_buf);
        auto it = txn_log_offsets_.find(hdr.log_tid_);
        if (it == txn_log_offsets_.end()) return;
        for (auto off_it = it->second.rbegin(); off_it != it->second.rend(); ++off_it) {
            try {
                undo_log_record(*off_it);
            } catch (std::exception& e) {
                std::cerr << "[Recovery] redo-inline-undo exception offset=" << *off_it
                          << " txn=" << hdr.log_tid_ << ": " << e.what() << std::endl;
                ++error_count;
            }
        }
        undo_list_.erase(hdr.log_tid_);
        txn_log_offsets_.erase(it);
    };

    size_t abort_idx = 0;
    for (auto& entry : log_entries_) {
        // 按 WAL 顺序处理位于本数据记录之前的 ABORT（log_entries_ 只含数据记录）
        while (abort_idx < abort_offsets_.size() && abort_offsets_[abort_idx] < entry.offset) {
            process_abort_at(abort_offsets_[abort_idx]);
            ++abort_idx;
        }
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
                            // 精确删除"本 rid 自己的旧条目"（cur 在 log_rec.rid_ 上）：
                            // 绝不能用 key-only 删除——旧行可能是已中止事务的悬挂行，
                            // 其 key 可能恰好被另一个"同 key 并发对中的已提交行"占有，
                            // key-only 删除会误删已提交行的唯一索引项（Post-crash
                            // NewOrder 链 expected=3268/actual=3010 的成批丢失根因）。
                            // 被覆盖的悬挂行由 undo 阶段登记 repair 候选（protected-skip
                            // 或 slot 复用分支），final 收敛把其索引键交还给同键已提交行，
                            // 此处不再登记（避免 redo 阶段候选爆炸拖慢 final 收敛）。
                            delete_index_points_to(sm_manager_, tab_name,
                                                   cur->data, log_rec.rid_);
                            fh->update_record(log_rec.rid_, log_rec.insert_value_.data, nullptr);
                        }
                    }
                    // 关键修复：确保索引项指向已提交行的 rid。磁盘上可能残留
                    // 已中止事务遗留的同 key 悬挂条目（指向旧 slot），直接
                    // insert_into_indexes 会因 key 重复而静默失败，已提交行将
                    // 在恢复后的索引扫描（MAX/COUNT）中丢失——云端 0 行根因之一。
                    // ensure_index_points_to 先清掉不指向本行的旧条目再插入。
                    // 若 key 仍被同键活行（已中止行）占用、本行无索引项，该键的
                    // 修复由 undo 阶段已中止行的候选 + final 收敛重定向完成，
                    // 不在此登记（保持 final 收敛候选集 = undo 触碰行，性能可控）。
                    ensure_index_points_to(sm_manager_, tab_name,
                                           log_rec.insert_value_.data, log_rec.rid_);
                    // slot 归属保护映射（latest_committed_offsets_）已由 undo 开始前
                    // 的 collect_committed_maps() 从全量 WAL 收集（含 checkpoint 前），
                    // redo 阶段不再逐条维护。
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
                    // slot 归属保护映射由 collect_committed_maps() 全量收集。
                    break;
                }
                case LogType::UPDATE: {
                    UpdateLogRecord log_rec;
                    log_rec.deserialize(log_buf);
                    std::string tab_name(log_rec.table_name_, log_rec.table_name_size_);
                    if (!sm_manager_->db_.is_table(tab_name)) break;

                    auto* fh = sm_manager_->fhs_.at(tab_name).get();
                    //  restore_record：目标行所在页可能因文件头 num_pages 未
                    // 落盘而"不存在"，先 ensure_page_exists（与 redo INSERT / undo
                    // INSERT/DELETE 分支一致）。否则 is_record_safe 会把该页误判为无
                    // 记录，整条已提交 UPDATE 被静默跳过——已提交的 c_payment_cnt +1
                    // 在恢复后丢失（post-crash SUM 差 1 的直接根因）。
                    ensure_page_exists(fh, log_rec.rid_.page_no);
                    if (!is_record_safe(buffer_pool_manager_, fh, log_rec.rid_)) {
                        // 行不存在（物理插入/更新未落盘、slot 空闲）：直接按新值插入。
                        //  restore_record 的 current==nullptr 分支
                        // （ensure_page_exists + insert_record(desired)）。
                        // 索引维护：先清理可能指向本 rid 的旧键悬挂项，再确保新键
                        // 指向本 rid（与 redo INSERT 分支一致）。
                        delete_index_points_to(sm_manager_, tab_name,
                                               log_rec.old_value_.data, log_rec.rid_);
                        delete_index_points_to(sm_manager_, tab_name,
                                               log_rec.new_value_.data, log_rec.rid_);
                        fh->insert_record(log_rec.rid_, log_rec.new_value_.data);
                        // 仅 key 变化 UPDATE 可能 ensure 失败（新键被同键活行占用）：
                        // 登记无镜像候选，final 收敛确保本活行的当前键入索引。
                        if (!ensure_index_points_to(sm_manager_, tab_name,
                                                    log_rec.new_value_.data, log_rec.rid_)) {
                            add_index_repair_candidate(tab_name, log_rec.rid_, nullptr);
                        }
                        break;
                    }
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
                    if (!ensure_index_points_to(sm_manager_, tab_name,
                                                log_rec.new_value_.data, log_rec.rid_)) {
                        add_index_repair_candidate(tab_name, log_rec.rid_, nullptr);
                    }
                    // slot 归属保护映射由 collect_committed_maps() 全量收集。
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
    // 处理日志末尾（最后一条数据记录之后）的 ABORT 记录
    while (abort_idx < abort_offsets_.size()) {
        process_abort_at(abort_offsets_[abort_idx]);
        ++abort_idx;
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

// 从全量 WAL 收集已提交事务的 (rid → 最后一条已提交操作偏移/值镜像) 与
// 已提交 INSERT 的索引键 → rid 映射（供 undo 三分支的 slot 归属保护与 final 收敛）
void RecoveryManager::collect_committed_maps() {
    // slot 归属保护映射 latest_committed_offsets_ 必须覆盖【整个 WAL】（含 checkpoint
    // 前），而不能只覆盖 redo 重放范围（checkpoint 后）。
    // 背景：undo 阶段会撤销全量 WAL 中 undo_list_ 事务的日志，其中包含 checkpoint 前
    // 已中止的事务——checkpoint 的 flush_all_pages 会把它们内存回滚前的物理状态一并刷盘，
    // 因此这些日志必须被撤销。纯 key 表（new_orders / stock.s_order_cnt 等 int 列）
    // 字节完全相同，撤销时 memcmp 无法区分记录归属：若该 rid 上存在"晚于本日志"的已提交
    // 写入（无论 checkpoint 前还是后），当前物理值必属已提交事务，撤销会误回滚已提交数据
    // （SUM(stock.s_order_cnt) 大幅偏低 / COUNT 偏差的根因）。故从全量 WAL 收集已提交
    // INSERT/DELETE/UPDATE 的 rid → 偏移（覆盖写入天然保留最后一条），对齐
    // latest_committed_offsets_ 语义并扩展到全量日志。
    // 本函数同时收集方案3 需要的数据——全量 WAL 中"已提交 INSERT 的索引键 → rid"映射，
    // 供 undo 后 final 收敛把被中止行占用的索引键重指向同键的已提交行（同 key 并发对）。
    committed_insert_key_rids_.clear();
    latest_committed_offsets_.clear();
    latest_committed_values_.clear();  // 与 latest_committed_offsets_ 同步重建（同值双胞胎保护镜像）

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

    // 第二遍：收集已提交事务的（INSERT/DELETE/UPDATE）rid → 偏移（覆盖写入，天然
    // 保留该 rid 上最后一条已提交操作），以及已提交 INSERT 的索引键 → rid。
    offset = 0;
    while (offset + LOG_HEADER_SIZE <= size) {
        LogRecord header;
        header.deserialize(log_image_.data() + offset);
        if (header.log_tot_len_ < LOG_HEADER_SIZE ||
            static_cast<int64_t>(offset) + header.log_tot_len_ > size) {
            break;
        }
        if (!committed.count(header.log_tid_)) {
            offset += header.log_tot_len_;
            continue;
        }
        std::string tab_name;
        Rid rid;
        const char* insert_data = nullptr;
        const char* written_value = nullptr;  // 该已提交记录写入堆的值镜像（同值双胞胎保护）
        switch (header.log_type_) {
            case LogType::INSERT: {
                InsertLogRecord log_rec;
                log_rec.deserialize(log_image_.data() + offset);
                tab_name.assign(log_rec.table_name_, log_rec.table_name_size_);
                rid = log_rec.rid_;
                insert_data = log_rec.insert_value_.data;
                written_value = log_rec.insert_value_.data;
                break;
            }
            case LogType::DELETE: {
                DeleteLogRecord log_rec;
                log_rec.deserialize(log_image_.data() + offset);
                tab_name.assign(log_rec.table_name_, log_rec.table_name_size_);
                rid = log_rec.rid_;
                written_value = log_rec.delete_value_.data;
                break;
            }
            case LogType::UPDATE: {
                UpdateLogRecord log_rec;
                log_rec.deserialize(log_image_.data() + offset);
                tab_name.assign(log_rec.table_name_, log_rec.table_name_size_);
                rid = log_rec.rid_;
                written_value = log_rec.new_value_.data;
                break;
            }
            default:
                break;
        }
        if (!tab_name.empty() && sm_manager_->db_.is_table(tab_name)) {
            auto* fh = sm_manager_->fhs_.at(tab_name).get();
            auto row_key = std::tuple<int, int, int>{fh->GetFd(), rid.page_no, rid.slot_no};
            latest_committed_offsets_[row_key] = offset;
            // 同步保存最后一条已提交写入的值镜像（同值双胞胎保护）：并发下 aborted
            // 事务的写入值与已提交写入字节相同时，撤销时 memcmp 无法区分当前物理值
            // 归属，必须据此跳过物理撤销，否则误回滚已提交写入（SUM(stock.s_order_cnt)
            // 系统性减半的根因）。
            if (written_value != nullptr) {
                latest_committed_values_[row_key].assign(
                    written_value, written_value + fh->get_file_hdr().record_size);
            }
            if (header.log_type_ == LogType::INSERT) {
                TabMeta& tab = sm_manager_->db_.get_table(tab_name);
                for (auto& index : tab.indexes) {
                    std::string ix_name =
                        sm_manager_->get_ix_manager()->get_index_name(tab_name, index.cols);
                    auto ikey = make_index_key(index, insert_data);
                    committed_insert_key_rids_[ix_name + "\x1f" +
                        std::string(ikey.begin(), ikey.end())] = rid;
                }
            }
        }
        offset += header.log_tot_len_;
    }
}

// ============================================================
// undo 阶段
// ============================================================

// 撤销单条数据日志记录（redo 内联撤销 ABORT 事务与 undo 阶段逆序回放共用）：
// 按日志时间序 + 值镜像判定 slot 归属，保护已提交写入不被误回滚
void RecoveryManager::undo_log_record(int offset) {
    // 撤销单条数据记录（redo 内联撤销 ABORT 事务与 undo 阶段逆序回放共用）。
    // 使用 latest_committed_offsets_（redo() 开头从全量 WAL 收集，覆盖 checkpoint 前）
    // 判定"本日志之后是否已有已提交写入"，避免撤销误回滚已提交数据。
    const char* hdr_buf = log_at(offset, LOG_HEADER_SIZE);
    if (hdr_buf == nullptr) return;
    LogRecord hdr;
    hdr.deserialize(hdr_buf);
    // LogType 枚举：UPDATE=0, INSERT=1, DELETE=2, begin, commit, ABORT, CHECKPOINT
    if (hdr.log_type_ < LogType::UPDATE || hdr.log_type_ > LogType::DELETE) return;
    const char* log_buf = log_at(offset, static_cast<int>(hdr.log_tot_len_));
    if (log_buf == nullptr) return;
    switch (hdr.log_type_) {
                case LogType::INSERT: {
                    // undo INSERT = 删除该记录
                    InsertLogRecord log_rec;
                    log_rec.deserialize(log_buf);
                    std::string tab_name(log_rec.table_name_, log_rec.table_name_size_);
                    if (!sm_manager_->db_.is_table(tab_name)) break;

                    auto* fh = sm_manager_->fhs_.at(tab_name).get();
                    // 升级版第 3 步：按日志时间序判定 slot 归属——若该 rid 上存在
                    // "晚于本 INSERT 日志"的已提交操作（INSERT/DELETE/UPDATE 任一，
                    // 对齐 latest_committed_offsets_ 的"最后一条已提交操作"
                    // 语义），说明本事务插入的行已被更晚的已提交写入接管/覆盖，当前
                    // 记录必属已提交事务，跳过删除（仅做索引收敛）。
                    // 不能按"最终占用"判定：场景 T2(commit) INSERT @S → T3(未提交)
                    // DELETE @S → T1(未提交) INSERT @S 中，T1 是 S 上最后写入者，
                    // 其未提交行必须删除；若因 T2 曾占用 S 而误保护，T1 行残留
                    // （恢复后 COUNT 多行，云端 post-crash new_orders 签名）。
                    auto pit = latest_committed_offsets_.find(
                        {fh->GetFd(), log_rec.rid_.page_no, log_rec.rid_.slot_no});
                    // 保护判定：跳过物理撤销当且仅当
                    //   (a) 该 rid 上存在晚于本日志的已提交写入（slot 已被接管）；或
                    //   (b) 早于本日志的已提交写入与本次撤销目标字节相同（同值双胞胎：
                    //       并发下 aborted 事务基于旧快照写入的 insert_value 与已提交
                    //       行字节完全相同，memcmp 无法区分归属，撤销会误删已提交行）。
                    bool insert_protected = false;
                    if (pit != latest_committed_offsets_.end()) {
                        insert_protected = pit->second > offset;
                        if (!insert_protected) {
                            auto vit = latest_committed_values_.find(
                                {fh->GetFd(), log_rec.rid_.page_no, log_rec.rid_.slot_no});
                            if (vit != latest_committed_values_.end() &&
                                vit->second.size() == fh->get_file_hdr().record_size &&
                                std::memcmp(vit->second.data(), log_rec.insert_value_.data,
                                            fh->get_file_hdr().record_size) == 0) {
                                insert_protected = true;
                            }
                        }
                    }
                    if (insert_protected) {
                        // slot 已被更晚的已提交写入接管，或与已提交写入同值：跳过物理
                        // 撤销。仍登记候选——本（已中止）行可能残留索引项（bulk_load
                        // keep-first 把同键分给了本行），或同键已提交行因 keep-first 被
                        // 挤出索引，final 收敛负责清理/重定向（Post-crash NewOrder 链
                        // expected≠actual 根因）。
                        add_index_repair_candidate(tab_name, log_rec.rid_,
                                                   &log_rec.insert_value_);
                        break;
                    }
                    // 仅当 slot 中当前记录正是本事务插入的记录时才撤销（删除）：
                    // 若 slot 已被其它（已提交）事务复用，删除会误伤已提交行，
                    // 这正是云端"关键点查询返回 0 行"（SQL result shape mismatch）的根因。
                    // 先确保页面存在：崩溃时文件头 num_pages 可能落后于实际分配
                    // （页头未落盘），is_record_safe 会把本 rid 所在页误判为"无记录"，
                    // 导致未提交行漏删残留（恢复后 COUNT 多行）。与 redo INSERT 对齐。
                    ensure_page_exists(fh, log_rec.rid_.page_no);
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
                        // 负责清理悬挂项并把同键索引项交还给已提交行（对齐
                        // remove_record_if_matches 的 heap-missing 分支）。
                        add_index_repair_candidate(tab_name, log_rec.rid_,
                                                   &log_rec.insert_value_);
                    }
                    break;
                }
                case LogType::DELETE: {
                    // undo DELETE = 重新插入记录。对齐的 restore_record_if_matches：
                    //   缺失（slot 空闲）→ 原位置恢复；已是 desired → 幂等跳过；
                    //   被其他记录占用 → 只做索引收敛，绝不向新 slot 插入堆行。
                    DeleteLogRecord log_rec;
                    log_rec.deserialize(log_buf);
                    std::string tab_name(log_rec.table_name_, log_rec.table_name_size_);
                    if (!sm_manager_->db_.is_table(tab_name)) break;

                    auto* fh = sm_manager_->fhs_.at(tab_name).get();
                    ensure_page_exists(fh, log_rec.rid_.page_no);
                    // 升级版第 3 步：已提交的后来者优先。若该 rid 上存在晚于本 DELETE
                    // 日志的已提交操作，当前物理状态由已提交事务决定（行可能已被更晚的
                    // 已提交 DELETE 删除、或被更晚的已提交 INSERT/UPDATE 接管），撤销本
                    // DELETE 恢复原行会误伤已提交写入。此时只登记索引候选做收敛，不动堆
                    // （对齐 undo_record 的 has_later_committed_change 语义）。
                    auto del_key = std::tuple<int, int, int>{
                        fh->GetFd(), log_rec.rid_.page_no, log_rec.rid_.slot_no};
                    auto del_pit = latest_committed_offsets_.find(del_key);
                    // 保护判定：晚于本日志的已提交写入，或早于本日志但字节相同的已提交
                    // 写入（同值双胞胎：本 DELETE 的目标行字节与已提交 DELETE 相同，
                    // 撤销恢复原行会复活已提交删除效果/幽灵行），均跳过物理撤销。
                    bool delete_protected = false;
                    if (del_pit != latest_committed_offsets_.end()) {
                        delete_protected = del_pit->second > offset;
                        if (!delete_protected) {
                            auto vit = latest_committed_values_.find(del_key);
                            if (vit != latest_committed_values_.end() &&
                                vit->second.size() == fh->get_file_hdr().record_size &&
                                std::memcmp(vit->second.data(), log_rec.delete_value_.data,
                                            fh->get_file_hdr().record_size) == 0) {
                                delete_protected = true;
                            }
                        }
                    }
                    if (delete_protected) {
                        add_index_repair_candidate(tab_name, log_rec.rid_,
                                                   &log_rec.delete_value_);
                        break;
                    }
                    if (!is_record_safe(buffer_pool_manager_, fh, log_rec.rid_)) {
                        // 原 slot 仍空闲（被删记录的物理删除已落盘）：恢复原位置
                        fh->insert_record(log_rec.rid_, log_rec.delete_value_.data);
                        // 方案3：记录候选，final 收敛兜底索引
                        add_index_repair_candidate(tab_name, log_rec.rid_,
                                                   &log_rec.delete_value_);
                        if (!ensure_index_points_to(sm_manager_, tab_name,
                                                    log_rec.delete_value_.data, log_rec.rid_)) {
                            add_index_repair_candidate(tab_name, log_rec.rid_,
                                                       &log_rec.delete_value_);
                        }
                    } else {
                        // 原 slot 被占用：仅当占用者正是被删值本身（物理删除未落盘）时
                        // 幂等补齐索引。若被其他记录占用，说明该 slot 已被后来的事务复用，
                        // 只登记候选并做索引收敛，绝不向新 slot 插入堆行（对齐
                        // restore_record_if_matches：current 与 desired/after_image 均不
                        // 匹配时仅 reconcile 索引）。原方案"被删行由已提交事务插入 →
                        // 恢复到新空闲 slot"依赖 rid_insert_history_ 的日志序归属判定，
                        // 一旦失准会凭空复活一行幽灵记录（恢复后 COUNT 多行，云端
                        // post-crash new_orders 多 2 行的最可疑根因），故整体移除。
                        auto cur = fh->get_record(log_rec.rid_, nullptr);
                        size_t rec_size = fh->get_file_hdr().record_size;
                        if (cur != nullptr &&
                            std::memcmp(cur->data, log_rec.delete_value_.data, rec_size) == 0) {
                            // 记录已在原位置，补齐可能缺失的索引项（确保指向本行 rid）
                            if (!ensure_index_points_to(sm_manager_, tab_name,
                                                        log_rec.delete_value_.data, log_rec.rid_)) {
                                add_index_repair_candidate(tab_name, log_rec.rid_,
                                                           &log_rec.delete_value_);
                            }
                        } else {
                            // 原 slot 已被其他记录占用：登记候选，final 收敛负责清理
                            // 指向本 rid 的悬挂索引项（若本行确为已提交行，其堆行由
                            // 原 slot 的字节匹配分支或后续 ensure 保证存在，此处不再
                            // 创建新堆行，避免幽灵记录导致恢复后 COUNT 多行）。
                            add_index_repair_candidate(tab_name, log_rec.rid_,
                                                       &log_rec.delete_value_);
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
                    // 升级版第 3 步：与 undo INSERT/DELETE 统一判定"该 rid 上是否
                    // 存在晚于本 UPDATE 日志的已提交操作"（含 INSERT/DELETE，不再仅
                    // 看已提交 UPDATE），对齐 latest_committed_offsets_ 语义。
                    auto update_key = std::tuple<int, int, int>{
                        fh->GetFd(), log_rec.rid_.page_no, log_rec.rid_.slot_no};
                    auto up_it = latest_committed_offsets_.find(update_key);
                    // 保护判定：晚于本日志的已提交写入，或早于本日志但写入字节相同的
                    // 已提交写入（同值双胞胎：aborted 事务基于旧快照写入的 new_value
                    // 与已提交写入字节完全相同，memcmp 无法区分当前物理值归属，撤销
                    // 恢复 old_value 会误回滚已提交的自增——SUM(stock.s_order_cnt)
                    // 系统性减半的根因），均跳过物理撤销。
                    bool update_protected = false;
                    if (up_it != latest_committed_offsets_.end()) {
                        update_protected = up_it->second > offset;
                        if (!update_protected) {
                            auto vit = latest_committed_values_.find(update_key);
                            if (vit != latest_committed_values_.end() &&
                                vit->second.size() == fh->get_file_hdr().record_size &&
                                std::memcmp(vit->second.data(), log_rec.new_value_.data,
                                            fh->get_file_hdr().record_size) == 0) {
                                update_protected = true;
                            }
                        }
                    }
                    if (update_protected) {
                        // slot 已被更晚的已提交写入接管，或与已提交写入同值：跳过物理
                        // 撤销，仍登记候选，final 收敛兜底索引（同上）。
                        add_index_repair_candidate(tab_name, log_rec.rid_,
                                                   &log_rec.old_value_);
                        add_index_repair_candidate(tab_name, log_rec.rid_,
                                                   &log_rec.new_value_);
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
                                if (!ensure_index_points_to(sm_manager_, tab_name,
                                                            log_rec.old_value_.data, log_rec.rid_)) {
                                    add_index_repair_candidate(tab_name, log_rec.rid_,
                                                               &log_rec.old_value_);
                                }
                            }
                        }
                    }
                    break;
                }
                default:
                    break;
            }
}

void RecoveryManager::undo() {
    size_t error_count = 0;
    const auto t0 = std::chrono::steady_clock::now();
    // 注意：不在此清空 index_repair_candidates_——redo 阶段内联撤销 ABORT 事务时
    // 已登记候选，此处清空会丢失这些候选。

    // latest_committed_offsets_ 已在 redo() 开头从全量 WAL 收集（含 checkpoint 前）；
    // 仅在 redo 未执行（如日志为空）时兜底收集。
    if (latest_committed_offsets_.empty()) {
        collect_committed_maps();
    }

    for (int i = static_cast<int>(log_entries_.size()) - 1; i >= 0; --i) {
        auto& entry = log_entries_[i];
        // undo_list_ 现在只含崩溃中断（无 ABORT 标记）的事务：
        // 已 abort 事务由 redo 阶段内联撤销并从 undo_list_ 移除。
        if (undo_list_.find(entry.txn_id) == undo_list_.end()) continue;
        // 注：WAL 中部损坏在 analyze 已抛异常拒绝启动（），
        // 故此处不存在"损坏点前未决事务需跳过物理撤销"的保护分支。
        try {
            undo_log_record(entry.offset);
        } catch (std::exception& e) {
            std::cerr << "[Recovery] undo exception offset=" << entry.offset
                      << " type=" << static_cast<int>(entry.log_type)
                      << " txn=" << entry.txn_id << ": " << e.what() << std::endl;
            ++error_count;
        }
    }

    // 方案3：final 堆派生收敛兜底 —— undo 删除行/索引项后，把同 key 并发对中被
    // 中止行占用的索引键重指向同键的已提交行，并对撤销触碰过的行做一次索引收敛。
    repair_index_candidates();
    // 兜底：对全量 WAL 中每个已提交 INSERT 的索引键，确保其索引项指向已提交行
    // （修复 bulk_load keep-first 把键分给中止行、undo 候选/重定向未覆盖的成批丢失）。
    size_t committed_failures = repair_committed_insert_keys();
    if (committed_failures != 0) {
        repair_index_candidates();  // ensure 失败已重新入队，多跑一轮收敛
    }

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

// 单候选行索引收敛：活行 → 确保其索引项；死行 → 清理悬挂项并把同键索引项
// 交还给同 key 的已提交行（失败可重新入队候选，由 repair_index_candidates 多轮重试）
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
                // 不逐条打印：万级重定向时 std::cerr 是 final 收敛的主要耗时
            }
        }
    }
}

// ============================================================
// 方案3 兜底：全量 WAL 已提交 INSERT 键 → 已提交行的索引项收敛
//
// bulk_load keep-first 重建索引时，同 key 并发对（两个事务并发读到同一 d_next_o_id，
// 插入相同 o_id，一个中止一个提交）的索引键可能被分给已中止事务的行；若该中止行的
// undo 未登记候选、或候选的 final 重定向因某种竞态未收敛，已提交行将彻底失去索引项，
// 恢复后 MAX/COUNT 走索引缺行（Post-crash NewOrder 链 expected=3268/actual=3010 的
// 成批丢失）。本函数直接遍历全量 WAL 中每个已提交 INSERT 的索引键，确保索引项指向
// 该已提交行（若行仍在堆中且行内键未变）——直接保证"每个已提交 INSERT 都有索引项"。
// ============================================================
size_t RecoveryManager::repair_committed_insert_keys() {
    size_t failures = 0;
    size_t repaired = 0;

    // 索引名 → (表名, 文件句柄, 索引元数据) 的查找表（一次构建）
    struct TabIx {
        const std::string* tab_name;
        RmFileHandle* fh;
        const IndexMeta* meta;
    };
    std::unordered_map<std::string, TabIx> ix_tab;
    for (auto& [tn, fh] : sm_manager_->fhs_) {
        if (!sm_manager_->db_.is_table(tn)) continue;
        auto& tab = sm_manager_->db_.get_table(tn);
        for (auto& index : tab.indexes) {
            ix_tab.emplace(sm_manager_->get_ix_manager()->get_index_name(tn, index.cols),
                           TabIx{&tn, fh.get(), &index});
        }
    }

    for (auto& [map_key, rid] : committed_insert_key_rids_) {
        auto sep = map_key.find('\x1f');
        if (sep == std::string::npos || sep + 1 >= map_key.size()) continue;
        std::string ix_name = map_key.substr(0, sep);
        std::vector<char> key(map_key.begin() + static_cast<std::ptrdiff_t>(sep) + 1,
                              map_key.end());
        auto tit = ix_tab.find(ix_name);
        if (tit == ix_tab.end()) continue;
        const TabIx& tix = tit->second;
        auto* fh = tix.fh;

        // 已提交行仍在堆中且行内索引键仍等于本键 → 确保其索引项存在。
        if (!is_record_safe(buffer_pool_manager_, fh, rid)) {
            // 行已被（已提交 DELETE）删除：清理可能残留的悬挂条目（幂等）
            delete_exact_index_entry(sm_manager_, *tix.tab_name, *tix.meta, key, rid);
            continue;
        }
        std::unique_ptr<RmRecord> rec;
        try {
            rec = fh->get_record(rid, nullptr);
        } catch (...) {
            continue;
        }
        if (rec == nullptr) continue;
        if (make_index_key(*tix.meta, rec->data) != key) continue;  // 行内键已变：非本键 owner
        if (!ensure_index_entry(sm_manager_, *tix.tab_name, *tix.meta, key, rid)) {
            // ensure 失败（罕见）：登记候选，交由调用方再跑一轮收敛
            add_index_repair_candidate(*tix.tab_name, rid, nullptr);
            ++failures;
        } else {
            ++repaired;
        }
    }
    if (repaired != 0 || failures != 0) {
        std::cerr << "[Recovery] repair_committed_insert_keys done. keys="
                  << committed_insert_key_rids_.size()
                  << " repaired=" << repaired << " failures=" << failures << std::endl;
    }
    return failures;
}
