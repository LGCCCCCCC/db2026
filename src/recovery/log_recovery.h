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

#include <map>
#include <set>
#include <tuple>
#include <vector>
#include <unordered_map>
#include "log_manager.h"
#include "storage/disk_manager.h"
#include "system/sm_manager.h"
#include "record/rm_file_handle.h"

// 日志条目（用于 redo/undo 阶段）
struct LogEntry {
    int offset;           // 日志在文件中的偏移
    LogType log_type;     // 操作类型
    txn_id_t txn_id;      // 事务ID
    uint32_t log_tot_len; // 日志总长度
};

class RedoLogsInPage {
public:
    RedoLogsInPage() { table_file_ = nullptr; }
    RmFileHandle* table_file_;
    std::vector<lsn_t> redo_logs_;
};

class RecoveryManager {
public:
    RecoveryManager(DiskManager* disk_manager, BufferPoolManager* buffer_pool_manager, SmManager* sm_manager) {
        disk_manager_ = disk_manager;
        buffer_pool_manager_ = buffer_pool_manager;
        sm_manager_ = sm_manager;
    }

    void analyze();
    void redo();
    void undo();

    // 日志中出现的最大事务 ID（analyze 扫描全日志后可用）。
    // 用于恢复后推进事务 ID 计数器，避免跨进程重启复用旧 ID 导致误 undo。
    txn_id_t max_txn_id() const { return max_txn_id_; }

    // 日志中出现的最大 LSN（analyze 扫描全日志后可用）。
    // 用于恢复后对齐 LogManager 的 LSN 计数（initialize_after_recovery），
    // 避免新日志复用旧 LSN、组提交的 persist_lsn_ 早退判断失效。
    lsn_t max_lsn() const { return max_lsn_; }

private:
    // 确保记录文件中 target_page_no 对应的页面存在，正确处理 pin/unpin
    void ensure_page_exists(RmFileHandle* fh, int target_page_no);

    // 一次性把日志文件从 start_offset 起读入内存，避免 analyze/redo/undo
    // 对每条日志各做一次 lseek+read 系统调用（千万级日志下是主要瓶颈）。
    void load_log_into_memory(int start_offset);
    // 返回文件偏移 offset 处的日志起始指针；越界返回 nullptr。
    const char* log_at(int offset, int need_bytes) const;

    // 全量扫描整个 WAL（含 checkpoint 前），收集所有已提交事务的 INSERT 占用的 rid。
    // log_entries_ 只覆盖 checkpoint 之后的日志，redo 阶段收集的 committed_insert_rids_
    // 因此漏掉 checkpoint 前已提交、已落盘的行；而崩溃前的 STATIC_CHECKPOINT 会把
    // 活跃事务的脏页一并刷盘，checkpoint 后未提交事务可能复用这些行的 slot（纯 key 表
    // 字节相同，undo 的 memcmp 无法区分归属），导致 undo 误删已提交行。
    void collect_committed_insert_rids();

    // 预扫描日志窗口（log_entries_），对每个 rid 记录"最后一条已提交 UPDATE"的偏移。
    // undo UPDATE 依据"已提交的后来者优先"跳过恢复：若该 rid 在本日志之后存在已提交的
    // UPDATE，当前物理值必属已提交事务，恢复 old_value 会误回滚已提交的写入。
    void collect_committed_update_offsets();

    // 全量扫描整个 WAL，对每个 rid 记录按日志序递增的 INSERT 历史（offset + 事务是否已提交）。
    // undo DELETE 在原 slot 被后来的已提交 INSERT 复用时，据此判定被删记录是否由已提交事务
    // 插入：若是则恢复到新空闲 slot（否则跳过）。纯 key 表字节相同，memcmp 无法区分归属，
    // 必须按日志序判定"插入被删记录的那条 INSERT 是否来自已提交事务"。
    void collect_rid_insert_history();

    LogBuffer buffer_;
    DiskManager* disk_manager_;
    BufferPoolManager* buffer_pool_manager_;
    SmManager* sm_manager_;

    // 内存中的日志镜像：log_image_ 对应文件区间 [image_base_, image_base_+size)
    std::vector<char> log_image_;
    int image_base_ = 0;

    // redo 阶段的起点（checkpoint 偏移，来自 db.log.ckpt；无 checkpoint 时为 0）。
    // 恢复分析/撤销必须覆盖整个 WAL：CHECKPOINT 的 flush_all_pages 会把在途未提交
    // 事务的脏页一并刷盘，这些事务的日志在 checkpoint 之前，若 analyze/undo 只从
    // checkpoint 偏移开始扫描，它们对恢复完全不可见 → 未提交行残留（COUNT 多行）。
    // redo 仍只重放 checkpoint 之后的已提交日志（checkpoint 前已提交数据已落盘）。
    int redo_base_ = 0;
    
    // 恢复过程中的状态
    std::set<txn_id_t> redo_list_;       // 已提交事务（需要redo）
    std::set<txn_id_t> undo_list_;       // 未提交事务（需要undo）
    std::vector<LogEntry> log_entries_;   // 所有操作日志条目
    txn_id_t max_txn_id_ = 0;            // 日志中出现的最大事务 ID
    lsn_t max_lsn_ = INVALID_LSN;        // 日志中出现的最大 LSN

    // redo 阶段为已提交 INSERT 占用的 rid（记录文件 fd + page + slot）。
    // 解决纯 key 表（如 new_orders：仅 3 个 int 列）的 slot 复用问题：多个中止
    // 事务与已提交事务可能向同一 slot 插入字节完全相同的记录，undo 的 memcmp
    // 无法区分记录归属，会把已提交行误判为自己的行而物理删除。若该 rid 已被
    // 已提交事务的 INSERT 占用，undo 必须跳过（当前记录必属已提交事务）。
    std::set<std::tuple<int, int, int>> committed_insert_rids_;

    // 预扫描结果：rid(fd,page,slot) → 日志窗口内最后一条已提交 UPDATE 的偏移。
    // undo UPDATE 据此跳过"本日志之后已有已提交更新"的恢复（已提交后来者优先），
    // 防止字节相同的已提交写入被已 abort 事务的撤销误回滚。
    std::map<std::tuple<int, int, int>, int> committed_update_last_offset_;

    // 全量 WAL 扫描结果：rid(fd,page,slot) → 按日志序递增的 (INSERT 日志偏移, 事务是否已提交)。
    // undo DELETE 的原 slot 复用判定依据（见 collect_rid_insert_history / undo DELETE 分支）。
    std::map<std::tuple<int, int, int>, std::vector<std::pair<int, bool>>> rid_insert_history_;

    // ==================== 方案3：final 堆派生索引收敛兜底 ====================
    // 崩溃后索引由 bulk_load keep-first 全量重建，同 key 并发对（两个事务并发读到
    // 同一 d_next_o_id，插入相同 o_id，一个中止一个提交）中索引键可能被分给已中止
    // 事务的行；undo 删除该行及其索引项后，已提交行在索引中彻底消失（Post-crash
    // NewOrder 链不变式 expected=3231/actual=3007 的根因方向）。undo 全部结束后
    // 对撤销过程中触碰过的行做一次"从堆派生索引"的收敛：活行确保其索引项存在、
    // 死行清理悬挂项并把同键索引项交还给已提交行。

    // 待收敛候选：rid(fd,page,slot) → 撤销过程中删除/恢复的行及其日志镜像。
    struct IndexRepairCandidate {
        std::string table_name;
        Rid rid;
        std::vector<std::vector<char>> stale_images;  // 该 rid 在日志中的记录镜像（用于派生其索引键）
    };
    std::map<std::tuple<int, int, int>, IndexRepairCandidate> index_repair_candidates_;

    // 全量 WAL 中"已提交 INSERT 的索引键 → rid"映射（键 = 索引名 + '\x1f' + 索引键字节）。
    // 供收敛兜底把被中止行占用的索引键重指向同键的已提交行。
    std::unordered_map<std::string, Rid> committed_insert_key_rids_;

    void add_index_repair_candidate(const std::string& tab_name, const Rid& rid,
                                    const RmRecord* stale_image);
    // undo 全部完成后执行：对每个候选行，从堆记录派生其索引键并收敛索引
    // （活行确保索引项存在、死行清理悬挂项并把同键索引项交还给已提交行）。
    void repair_index_candidates();
    // 单候选行收敛：活行 → 确保其索引项；死行 → 删除指向本 rid 的悬挂项并重指向
    // 已提交行。收敛失败时可重新入队候选（由 repair_index_candidates 多轮重试）。
    void reconcile_current_indexes(const std::string& tab_name, const Rid& rid,
                                   const std::vector<std::vector<char>>& stale_images);

    // 统计：final 收敛中"把索引键重指向已提交行"的成功次数（验证/诊断用）
    size_t index_repair_redirects_ = 0;
};