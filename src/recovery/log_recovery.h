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
// 文件作用：恢复管理器（RecoveryManager）声明。ARIES 三阶段恢复：
//   analyze —— 扫描日志，记录最大事务 ID / 最大 LSN（供恢复后推进计数器）；
//   redo   —— 重放已提交事务的修改（同步维护索引，避免全量重建）；
//   undo   —— 回滚未提交事务（按 rid 精确删除索引条目）。
//   LogEntry —— 日志条目结构（偏移 + 类型 + 事务 ID + 长度）。
// 实现见 log_recovery.cpp。
// ============================================================================

#include <map>
#include <set>
#include <tuple>
#include <vector>
#include <unordered_map>
#include <unordered_set>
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
    // 构造函数：表文件句柄置空
    RedoLogsInPage() { table_file_ = nullptr; }
    RmFileHandle* table_file_;       // 日志所属表的数据文件句柄
    std::vector<lsn_t> redo_logs_;   // 该页上需要重放的日志 LSN 列表
};

class RecoveryManager {
public:
    // 构造函数：绑定磁盘/缓冲池/系统管理器三依赖
    RecoveryManager(DiskManager* disk_manager, BufferPoolManager* buffer_pool_manager, SmManager* sm_manager) {
        disk_manager_ = disk_manager;
        buffer_pool_manager_ = buffer_pool_manager;
        sm_manager_ = sm_manager;
    }

    /** @brief 扫描全日志：确定 redo/undo 事务集合，统计最大事务 ID 与最大 LSN */
    void analyze();

    /** @brief 重放已提交事务的修改（从 checkpoint 偏移起，同步维护索引） */
    void redo();

    /** @brief 逆序回滚未提交事务（按 rid 精确撤销 + final 索引收敛） */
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

    // 全量扫描整个 WAL（含 checkpoint 前），收集两张恢复辅助映射：
    //   1) latest_committed_offsets_：已提交 INSERT/DELETE/UPDATE 的 rid → WAL 偏移
    //      （覆盖写入保留最后一条），供 undo 三分支判定"该 rid 上是否存在晚于本日志
    //      的已提交操作"——纯 key 表字节相同无法用 memcmp 区分归属，必须按日志时间序保护；
    //   2) committed_insert_key_rids_：已提交 INSERT 的索引键 → rid，供 undo 后 final
    //      收敛把被中止行占用的索引键重指向同键的已提交行。
    void collect_committed_maps();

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

    // 各未提交事务的数据记录 WAL 偏移（按 WAL 顺序）。redo 遇 ABORT 记录时按此
    // 偏移逆序撤销该事务（ src-68c3：保 RID 复用序——已中止事务的物理
    // 效果在重放其后已提交记录之前清除，已提交 INSERT 在复用的 slot 上得到干净空位，
    // 避免 redo 覆盖路径与索引重定向的竞态残留）；COMMIT 记录处清除。
    std::unordered_map<txn_id_t, std::vector<int>> txn_log_offsets_;

    // 全量 WAL 中 ABORT 记录的偏移（WAL 顺序），供 redo 阶段按序内联撤销。
    std::vector<int> abort_offsets_;

    // rid(fd,page,slot) → 该 rid 上"最后一条已提交操作"（INSERT/DELETE/UPDATE）的
    // WAL 偏移，undo 开始前由 collect_committed_maps() 从【全量 WAL】扫描收集
    // （覆盖写入保留最后一条，对齐 latest_committed_offsets_ 语义，并扩展
    // 到 checkpoint 前）。解决纯 key 表（如 new_orders / stock.s_order_cnt）的 slot
    // 归属问题：多个中止事务与已提交事务可能向同一 slot 写入字节完全相同的记录，
    // undo 的 memcmp 无法区分归属。undo INSERT/DELETE/UPDATE 统一判定"本事务日志
    // 之后是否已有已提交写入"：有 → 当前物理状态由已提交事务决定，仅做索引收敛，
    // 不动堆；无 → 本事务是 rid 上最后写入者，按字节匹配撤销。注意：必须覆盖全量
    // WAL——本恢复器会撤销 checkpoint 前已中止事务的日志，若保护映射只覆盖
    // checkpoint 之后，撤销会误回滚 checkpoint 前已提交写入（SUM(stock.s_order_cnt)
    // 大幅偏低 / COUNT 偏差的根因）。
    std::map<std::tuple<int, int, int>, int> latest_committed_offsets_;

    // rid(fd,page,slot) → 该 rid 上"最后一条已提交写入"的值镜像（与
    // latest_committed_offsets_ 同步覆盖；INSERT → insert_value_、DELETE →
    // delete_value_、UPDATE → new_value_）。同值双胞胎保护：并发下 aborted 事务
    // 基于旧快照写入的 new_value 可能与更早的已提交写入字节完全相同（如
    // stock.s_order_cnt 自增），撤销时 memcmp 无法区分当前物理值归属，若只按
    // "晚于本日志的已提交写入"判定会误回滚已提交效果（SUM(stock.s_order_cnt)
    // 系统性减半的根因）。本镜像使 undo 分支能识别"早于本日志但字节相同的已提交
    // 写入"，一并跳过物理撤销。
    std::map<std::tuple<int, int, int>, std::vector<char>> latest_committed_values_;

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
    // 撤销单条日志记录（按 WAL 偏移定位；供 redo 内联撤销 ABORT 事务与 undo 阶段
    // 逆序回放共用）。使用 latest_committed_offsets_ 判定"本日志之后是否有已提交写入"。
    void undo_log_record(int offset);
    // undo 阶段收尾：对全量 WAL 中每个已提交 INSERT 的索引键，确保其索引项指向该
    // 已提交行（若行仍在堆中且行内键未变）。直接保证"每个已提交 INSERT 都有索引项"，
    // 兜底 bulk_load keep-first 把键分给中止行、且 undo 候选/重定向未覆盖时的成批丢失
    // （Post-crash NewOrder 链不变式 expected=3268/actual=3010 的直接防护）。
    size_t repair_committed_insert_keys();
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