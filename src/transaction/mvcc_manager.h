// ============================================================================
// 文件头注释（2026 备赛注释工程：仅增加注释，未改动任何代码）
// ----------------------------------------------------------------------------
// 文件作用：MVCC 版本管理器（MvccManager）。维护每条记录的多版本链
//   （version_store_ / deleted_rids_ / dirty_rids_，按表名+页 64 分片消竞争），
//   实现快照读可见性判定、first-committer-wins 写写冲突检测（WriteWriteConflict）、
//   以及由 Watermark 支撑的活跃事务 min start_ts 版本回收水位（B3-2）。
// 可见性规则与时间戳语义、B3-1 分片锁序详见下方模块说明。
// ============================================================================

/* MVCC 版本管理
 * 管理记录的多版本，支持快照读、写写冲突检测
 *
 * 设计：每条记录维护一条版本链（按时间追加）。
 * 可见性规则（事务级快照隔离）：
 *   对事务T(start_ts=S, active_at_begin=A)，版本V可见当且仅当：
 *     V.created_by == T  （自己写的，始终可见）
 *   OR
 *     V.create_ts != INVALID_TS  AND
 *     V.create_ts <= S           AND
 *     V.created_by 不在 A 中    （快照前已提交）
 *   且 V 未被以下删除操作覆盖：
 *     V.deleted_by == T （被T自己删除）
 *     OR V.delete_ts != INVALID_TS AND V.delete_ts <= S AND V.deleted_by 不在 A 中
 *
 * 时间戳规则（对齐 last_commit_ts 快照模型）：
 *   - begin 时：start_ts = 最后已发布提交时间戳（last_commit_ts，含边界快照）
 *   - commit 时：commit_ts = alloc_commit_ts()（递增分配），发布后推进 last_commit_ts
 *   因此 "commit_ts <= start_ts" 表示"在本事务开始之前已提交"（可见）
 *
 * B3-1：version_store_ / deleted_rids_ / dirty_rids_ 按 (表名, rid.page_no) 64 分片，
 *       消除全局 version_latch_ 竞争。锁序约束 RM.latch_ → version_shard_latch → latch_
 *       保持不变（持分片锁时若再取 latch_ 只增不减，反向路径不存在）。
 * B3-2：活跃事务 min start_ts 由 Watermark 支撑（O(1)），事务 begin/commit/abort 时
 *       TransactionManager 先 AddTxn、后 add_active_txn_with_ts（结束先 remove 后
 *       Remove/Finish），故 Watermark 的 current_reads_ 恒为 MvccManager 活跃集合的
 *       超集，GetWatermark() 是保守下界，空集返回 INVALID_TS 语义不变。
 */

#pragma once

#include <map>
#include <vector>
#include <set>
#include <mutex>
#include <atomic>
#include <memory>
#include <string>
#include <cstring>
#include <algorithm>
#include <unordered_map>
#include <array>
#include <limits>
#include <functional>
#include <utility>
#include <cstdlib>
#include <iostream>

#include "common/diag.h"

#include "common/config.h"
#include "record/rm_defs.h"
#include "defs.h"

// MVCC 调试日志开关：RMDB_MVCC_DEBUG=1 时打印 mark_delete / 可见性判定的版本链输入。
// 仅用于定位并发语义缺陷（first-committer-wins 漏检 / 点查漏行），默认关闭不影响评测。
static inline bool mvcc_debug_on() {
    static const bool on = []() {
        const char *e = std::getenv("RMDB_MVCC_DEBUG");
        return e != nullptr && std::strcmp(e, "1") == 0;
    }();
    return on;
}

// 调试日志行级互斥：多连接线程并发写 std::cerr 会让单条日志行内字符交错
// （例如长链观测值被污染成 len=265647，实为两条日志拼接），锁保证每行原子输出。
// 必须用 inline 变量（C++17）：static 头文件变量是每翻译单元一份，跨 .cpp
// （如 executor 的 [UPD-DIST]）打印仍会与 [MD] 交错；inline 保证全程序唯一。
inline std::mutex g_md_log_mu;

// 记录版本
struct RecordVersion {
    RmRecord data;              // 记录数据
    timestamp_t create_ts;      // 创建时间戳(提交后设置；未提交时=INVALID_TS)
    timestamp_t delete_ts;      // 删除时间戳(INVALID_TS=未删除)
    txn_id_t created_by;        // 创建此版本的事务ID
    txn_id_t deleted_by;        // 标记删除此版本的事务ID (INVALID_TXN_ID=未删除)

    RecordVersion() : data(0), create_ts(INVALID_TS), delete_ts(INVALID_TS),
                      created_by(INVALID_TXN_ID), deleted_by(INVALID_TXN_ID) {}

    RecordVersion(const RmRecord& rec, txn_id_t creator)
        : data(rec), create_ts(INVALID_TS), delete_ts(INVALID_TS),
          created_by(creator), deleted_by(INVALID_TXN_ID) {}
};

// Rid 比较器（用于 map 的 key）
struct RidCompare {
    bool operator()(const Rid& a, const Rid& b) const {
        if (a.page_no != b.page_no) return a.page_no < b.page_no;
        return a.slot_no < b.slot_no;
    }
};

// 索引扫描的键区间过滤器：把 MVCC 补充扫描收敛到本次扫描的键字节区间，
// 消除"表级未稳定集合非空 ⇒ 每次范围扫描都迭代 O(全表未稳定行)"的正反馈
// （60s 超时的直接成因）。
// lower_key / upper_key 为【填充极值后的完整索引键字节】（与 B+ 树键格式一致，
// 即 beginTuple 中 set_remaining_all_min/max 之后的 lower_key/upper_key）；
// lower_exclusive / upper_exclusive 对应 OP_GT / OP_LT（严格边界）。
// in_range() 的字节比较语义与 IxScan[lower_, upper_) 的键范围完全一致：
//   - OP_GE：lower_key 尾列填极小值，"K >= lower_key" ⟺ 首各列前缀 >= 条件值；
//   - OP_GT：lower_key 尾列填极大值，"K > lower_key"  ⟺ 范围列严格大于；
//   - OP_LT / OP_LE 同理。等值前缀（无范围条件）时边界仍存在（min/max 填充键）。
struct KeyRangeFilter {
    bool has_lower = false;
    bool lower_exclusive = false;
    std::string lower_key;
    bool has_upper = false;
    bool upper_exclusive = false;
    std::string upper_key;

    bool bounded() const { return has_lower || has_upper; }

    // key 字节是否落在扫描区间内（语义 = IxScan 的键范围）
    bool in_range(const std::string& key) const {
        if (has_lower) {
            int c = key.compare(lower_key);
            if (lower_exclusive ? (c <= 0) : (c < 0)) return false;
        }
        if (has_upper) {
            int c = key.compare(upper_key);
            if (upper_exclusive ? (c >= 0) : (c > 0)) return false;
        }
        return true;
    }
};

class MvccManager {
public:
    static constexpr size_t kVersionShardCount = 64;   // B3-1 分片数
    // Part 1（修复 A）：每次 commit 收敛"未稳定登记集合"时最多访问的登记行数。
    // 预算制保证单次 commit 的 GC 开销有界（4096 行 × 每行 O(链长)），
    // 未完成的残留留待后续 commit 继续，稳态下脏集合收敛到 O(在途写入)。
    static constexpr size_t kSweepBudgetPerCall = 4096;

    // 每个分片持有：该分片路由到的版本链 + 删除/脏行登记，锁粒度为单分片
    struct VersionShard {
        std::mutex latch;
        std::map<std::string, std::map<Rid, std::vector<RecordVersion>, RidCompare>> store;
        std::map<std::string, std::set<Rid, RidCompare>> deleted_rids;
        std::map<std::string, std::set<Rid, RidCompare>> dirty_rids;
        // 表 -> 列名 -> 该列发生过未稳定变化的 rid 集合（按键级精确补漏的登记侧）。
        // 与 dirty_rids_（整行粒度、仅键变化时登记）互补：本结构按"列"登记，
        // 查询侧只取"本次扫描谓词引用的索引列"的变化行，使补漏复杂度从
        // O(全表脏行) 降到 O(与查询条件列相关的变化行)（
        // table_changed_col_version_keys_ 的列级精确补漏）。
        std::map<std::string, std::map<std::string, std::set<Rid, RidCompare>>> changed_col_rids;
        // ---- P1：键级精确补漏登记侧（  的
        //      table_deleted_version_keys_ / table_changed_col_version_keys_，
        //      但按【索引键字节】精确索引，而非 (表,rid) 字符串）----
        // 设计动机：all_eq 点查的补漏只为"索引流漏掉的行"服务——行在索引中的位置
        // 只由索引键决定。表级集合（deleted_rids/dirty_rids）在"千万行 churn"下会
        // 膨胀到全表近期写入行数，使每次点查的补漏退化为 O(全表脏行)（云端最重
        // CPU 来源之一）。键级集合按索引键字节登记，点查对【目标键】做 O(1) 命中
        // 探测（has_key_unsettled_entries，按键哈希路由单分片），命中才扫该键的
        // rid 集合——TPC-C 下查询引用的索引列从不被 UPDATE，各键登记恒为空，
        // 探测即短路，补漏代价压回常数。
        //   deleted_key_rids: 表 -> 索引键字节 -> 该键下发生过未稳定删除的 rid 集合
        //                     （DELETE 时按 (表, 该索引的旧键) 登记）。
        //   moved_key_rids:   表 -> 索引键字节 -> 该键下发生过未稳定"键移动"的 rid
        //                     集合（键变化 UPDATE 时按 (表, 该索引的旧键) 登记）。
        // 与 changed_col_rids_（按列登记，供范围扫描按条件列求交）互补：本结构供
        // 点查 O(1) 短路。共享同一套 lazy 剪枝 + sweep 收敛（键分片按 key 哈希路由，
        // 与版本链分片（按 rid）独立；sweep 持键分片锁 → 补取版本链分片锁，恒单向）。
        std::map<std::string, std::map<std::string, std::set<Rid, RidCompare>>> deleted_key_rids;
        std::map<std::string, std::map<std::string, std::set<Rid, RidCompare>>> moved_key_rids;
        // ---- 方案 A：事务级写所有者注册表（对齐  的
        //      write_owner_）----
        // (表, rid) -> 当前持有该 rid 写所有权的 txn_id。所有权生命周期 =
        // mark_delete / create_version 通过写冲突检查时登记 → commit 的版本发布或
        // abort 的版本清理临界区中释放。
        // 冲突判定只看"所有权是否仍被其他事务持有"，与持有者状态（活跃 / aborting /
        // 版本链标记是否已被清理）无关 —— 这是杜绝"aborting 事务的未提交写被并发
        // 写入者当作残留清掉、其物理回滚随后覆盖后者已提交自增"（Stock order_cnt
        // 少 1 / district d_next_o_id 丢自增 → 订单号重复）的根因手段：
        // mark_delete 的版本链活跃判定用 is_active_realtime（排除 aborting）来防止
        // "冲突双 abort"，但 aborting 事务在完成物理回滚 + 版本清理前仍是该 rid 的
        // 唯一写者，并发写入者必须继续被拦；该判定只能由事务级所有权提供。
        std::map<std::string, std::map<Rid, txn_id_t, RidCompare>> write_owners;
    };

    // 构造函数：时间戳计数器从 1 开始（0 保留给"先于所有事务存在"的占位版本）
    MvccManager() : next_ts_(1) {}

    /** 设置最小活跃 start_ts 的 O(1) 提供者（Watermark::GetWatermark）。 */
    void set_min_active_ts_provider(std::function<timestamp_t()> provider) {
        min_active_ts_provider_ = std::move(provider);
    }

    /**
     * 判断一个空闲物理槽位 (tab_name, rid) 是否可以被新的 INSERT 安全复用。
     *
     * 【为什么需要】整个 MVCC 层用物理 Rid 作为版本链的 key，即把 Rid 当作记录的逻辑身份。
     * 但 delete_record 会立即 Bitmap::reset 释放槽位，insert_record 又总是抓第一个空闲槽，
     * 于是"删除提交 → 槽位立刻被并发 INSERT 复用"会让 Rid 身份漂移：
     * 事务 T1 删除记录 X（释放槽 R）并提交后，并发 INSERT 用槽 R 写入新记录 Y，
     * 此时"X 曾存在于 R 且被删除"这一事实通过 Rid 不再可追溯 ——
     * 旧快照事务 T2 的 DELETE X 会因 is_present(R)==true 被 get_visible_absent_records 跳过，
     * 既读不到 X，也不会调用 mark_delete，从而漏判本应成立的跨事务写写冲突。
     * 在 TPC-C 下表现为 Delivery 重复领取同一笔已配送订单（双重配送）。
     *
     * 【安全条件】版本链不存在，或链上所有版本都在当前水位（最老活跃事务的 start_ts）
     * 之前完全稳定 —— 即该链对所有活跃事务都不可见，无人再依赖它区分身份。
     * 满足条件时顺带清理该槽位的版本链及 deleted_rids_/dirty_rids_ 登记，
     * 使复用后的新插入从一条干净的链开始。
     *
     * 【锁序】调用方（insert_record）已持有 RmFileHandle::latch_，本函数再加对应分片锁，
     * 内部 get_min_active_start_ts() 再取 watermark/latch_。
     * 即 RM.latch_ → version_shard_latch → latch_，与 mark_delete / check_insert_conflict
     * 的 version_shard_latch → latch_ 一致。
     * 为此 get_visible_absent_records / get_visible_updated_records 已改为两阶段，
     * 不再在持分片锁时回调 is_present()（那会锁 RM.latch_ 形成反向锁序死锁）。
     *
     * @return true = 可安全复用；false = 仍有活跃快照依赖该槽位的版本链，必须跳过
     */
    bool is_rid_reusable(const std::string& tab_name, const Rid& rid) {
        auto& shard = shards_[shard_for(tab_name, rid)];
        long long t0 = diag_abs_ms();
        std::lock_guard<std::mutex> lock(shard.latch);
        auto tab_it = shard.store.find(tab_name);
        if (tab_it == shard.store.end()) return true;  // 本表无版本信息，安全
        auto rid_it = tab_it->second.find(rid);
        if (rid_it == tab_it->second.end() || rid_it->second.empty()) return true;  // 无版本链，安全

        // 水位：所有活跃事务中最小的 start_ts。无活跃事务时任何已提交链都不再被需要。
        timestamp_t watermark = get_min_active_start_ts();
        if (watermark != INVALID_TS && !chain_all_settled_before(rid_it->second, watermark)) {
            // 慢调用或需要跳过的槽位才打点（避免正常流量下刷屏）
            thread_local int skip_cnt = 0;
            if (diag_abs_ms() - t0 > 5 || (skip_cnt < 200 && ++skip_cnt > 0)) {
                diag_stamp("MR-SKIP tab=%s rid=(%d,%d) chain=%zu", tab_name.c_str(), rid.page_no,
                           rid.slot_no, rid_it->second.size());
            }
            return false;  // 仍有活跃快照需要这条链来识别该 Rid 的身份，禁止复用
        }

        // 该版本链对所有活跃事务均不可见：清理后复用
        tab_it->second.erase(rid_it);
        auto di = shard.deleted_rids.find(tab_name);
        if (di != shard.deleted_rids.end()) {
            di->second.erase(rid);
            if (di->second.empty()) shard.deleted_rids.erase(di);
        }
        auto dri = shard.dirty_rids.find(tab_name);
        if (dri != shard.dirty_rids.end()) {
            dri->second.erase(rid);
            if (dri->second.empty()) shard.dirty_rids.erase(dri);
        }
        // 键级登记一并清理：该 rid 的所有列变化登记失效
        auto cci = shard.changed_col_rids.find(tab_name);
        if (cci != shard.changed_col_rids.end()) {
            for (auto cmit = cci->second.begin(); cmit != cci->second.end(); ) {
                cmit->second.erase(rid);
                if (cmit->second.empty()) cmit = cci->second.erase(cmit);
                else ++cmit;
            }
            if (cci->second.empty()) shard.changed_col_rids.erase(cci);
        }
        // 方案 A：写所有权一并清理 —— 该 rid 被安全复用，任何残留所有权必然属于
        // 已结束事务（本函数仅在链完全稳定时放行），在此移除避免陈旧所有权误拦
        // 复用后的新写入者。
        auto wo_it = shard.write_owners.find(tab_name);
        if (wo_it != shard.write_owners.end()) {
            wo_it->second.erase(rid);
            if (wo_it->second.empty()) shard.write_owners.erase(wo_it);
        }
        return true;
    }

    // ========== 时间戳管理 ==========

    // 获取当前时间戳（用于事务 begin 时的快照，不递增）
    timestamp_t get_current_ts() {
        return next_ts_.load();
    }

    // 分配新的提交时间戳（用于 commit，递增）
    timestamp_t alloc_commit_ts() {
        return next_ts_.fetch_add(1);
    }

    // ========== 活跃事务管理 ==========

    // 注册活跃事务（仅 ID；需带 start_ts 供 GC 水位计算时用 add_active_txn_with_ts）
    void add_active_txn(txn_id_t txn_id) {
        std::lock_guard<std::mutex> lock(latch_);
        if (active_txns_.insert(txn_id).second) {
            active_txn_count_.fetch_add(1, std::memory_order_acq_rel);
        }
    }

    // 注册活跃事务及其 start_ts（用于 GC 水位计算）
    void add_active_txn_with_ts(txn_id_t txn_id, timestamp_t start_ts) {
        std::lock_guard<std::mutex> lock(latch_);
        if (active_txns_.insert(txn_id).second) {
            active_txn_count_.fetch_add(1, std::memory_order_acq_rel);
        }
        txn_start_ts_[txn_id] = start_ts;
    }

    // 移除活跃事务：同时清理其 start_ts 登记与 aborting 标记（commit/abort 结束路径调用）
    void remove_active_txn(txn_id_t txn_id) {
        std::lock_guard<std::mutex> lock(latch_);
        if (active_txns_.erase(txn_id) > 0) {
            active_txn_count_.fetch_sub(1, std::memory_order_acq_rel);
        }
        txn_start_ts_.erase(txn_id);
        aborting_txns_.erase(txn_id);
    }

    // 标记事务正在 aborting（其他事务检查 is_active_realtime 时会排除 aborting 事务）
    // 这确保在 abort 过程中，其他事务不会将正在回滚的事务视为冲突者
    void mark_aborting(txn_id_t txn_id) {
        std::lock_guard<std::mutex> lock(latch_);
        aborting_txns_.insert(txn_id);
    }

    // 获取所有活跃事务中最小的 start_ts（用于 GC 安全水位）
    // 如无活跃事务返回 INVALID_TS
    timestamp_t get_min_active_start_ts() const {
        // B3-2：Watermark 支撑（O(1)）。TransactionManager 在 begin/commit/abort 中维护
        // running_txns_：begin 先 AddTxn 再 add_active_txn_with_ts，结束先 remove_active_txn
        // 再 FinishTxn/RemoveTxn，因此 current_reads_ 恒为 MvccManager 活跃 start_ts 的
        // 超集，GetWatermark() 返回的是保守下界（任何已 begin 未结束的事务都在集合内），
        // 空集返回 INVALID_TS 与旧遍历语义一致。无 provider 时回退 O(n) 遍历。
        if (min_active_ts_provider_) {
            return min_active_ts_provider_();
        }
        std::lock_guard<std::mutex> lock(latch_);
        if (txn_start_ts_.empty()) return INVALID_TS;
        timestamp_t min_ts = std::numeric_limits<timestamp_t>::max();
        for (auto& [tid, ts] : txn_start_ts_) {
            if (ts < min_ts) min_ts = ts;
        }
        return min_ts;
    }

    // 判断事务是否仍处于活跃状态（快速路径：活跃计数为 0 时直接否定，避免取锁）
    bool is_txn_active(txn_id_t txn_id) const {
        // 快速路径：无任何活跃事务时直接否定（避免取锁）
        if (active_txn_count_.load(std::memory_order_acquire) == 0) return false;
        std::lock_guard<std::mutex> lock(latch_);
        return active_txns_.count(txn_id) > 0;
    }

    // 获取当前活跃事务集合的快照
    std::set<txn_id_t> get_active_txns_snapshot() {
        std::lock_guard<std::mutex> lock(latch_);
        return active_txns_;
    }

    // 判断一条版本链是否"完全稳定"：所有版本都在给定水位(watermark)之前提交，
    // 且不存在未提交的创建/删除、也不存在 >= 水位的近期提交。
    // 稳定的版本链对【所有】当前活跃事务的可见结果完全一致（都等于物理最新已提交数据），
    // 因此无需再做补充扫描（既不会漏读被并发 UPDATE 移动索引键的记录，
    // 也不会漏读被并发 DELETE 的记录）。用于跳过海量"历史静止行"（如批量装载后从未被
    // 并发事务触碰的行），把补充扫描的代价从 O(表全量) 降到 O(近期被写入的行)。
    // watermark 应为当前所有活跃事务 start_ts 的最小值（get_min_active_start_ts）。
    static bool chain_all_settled_before(const std::vector<RecordVersion>& versions,
                                         timestamp_t watermark) {
        for (const auto& ver : versions) {
            // 未提交的创建：可能是并发事务的写入，不能跳过
            if (ver.create_ts == INVALID_TS) return false;
            // 近期提交的创建（>= 水位）：可能对部分活跃事务不可见，不能跳过
            // create_ts == 0 是"先于所有事务存在"的占位，视为最旧，安全
            if (ver.create_ts != 0 && ver.create_ts >= watermark) return false;
            // 删除标记
            if (ver.deleted_by != INVALID_TXN_ID) {
                if (ver.delete_ts == INVALID_TS) return false;      // 未提交删除
                if (ver.delete_ts >= watermark) return false;       // 近期删除
            }
        }
        return true;
    }

    // ========== 表级清理 ==========

    // 清除指定表的所有版本信息（用于 DROP TABLE）
    void clear_table_versions(const std::string& tab_name) {
        for (auto& shard : shards_) {
            std::lock_guard<std::mutex> lock(shard.latch);
            shard.store.erase(tab_name);
            shard.deleted_rids.erase(tab_name);
            shard.dirty_rids.erase(tab_name);
            shard.changed_col_rids.erase(tab_name);
            shard.deleted_key_rids.erase(tab_name);
            shard.moved_key_rids.erase(tab_name);
            shard.write_owners.erase(tab_name);  // 方案 A：随表清理全部写所有权
        }
    }

    // ========== 版本链管理 ==========

    // INSERT/UPDATE: 创建新版本，同时维护反向索引（供 commit_versions 快速定位）。
    // register_dirty=false（INSERT 场景）时不登记 dirty_rids：
    // 新插入行的索引条目已存在、可见版本即物理记录，索引流完全覆盖它，补充扫描
    // （get_visible_updated_records）对它永不产出结果 —— 登记纯属浪费，且是
    // warmup 并发写大时脏集膨胀的主体（TPC-C 每笔 NewOrder 插入 10+ 行 order_line，
    // order_line 从不改键，INSERT 登记全为无效负担，直接拖垮 OrderStatus 等只读
    // 范围查询的 O(全表脏集) 补充扫描）。UPDATE（键可能变化）必须登记。
    void create_version(const std::string& tab_name, const Rid& rid,
                       const RmRecord& data, txn_id_t txn_id,
                       bool register_dirty = true) {
        diag_stamp("MV1 create-ver tab=%s rid=(%d,%d) txn=%d", tab_name.c_str(), rid.page_no,
                   rid.slot_no, (int)txn_id);
        auto& shard = shards_[shard_for(tab_name, rid)];
        std::lock_guard<std::mutex> lock(shard.latch);
        diag_stamp("MV2 create-latch tab=%s rid=(%d,%d)", tab_name.c_str(), rid.page_no,
                   rid.slot_no);
        RecordVersion ver(data, txn_id);
        shard.store[tab_name][rid].push_back(ver);
        // 维护反向索引：txn_id -> [(tab_name, rid)]（独立锁，不与其他锁嵌套）
        {
            std::lock_guard<std::mutex> tl(txn_versions_latch_);
            txn_versions_[txn_id].emplace_back(tab_name, rid);
        }
        // 方案 A：登记本事务为该 rid 的写所有者（INSERT/UPDATE 版本创建统一入口；
        // DELETE 的所有权由 mark_delete 登记）。幂等：同事务重复写保持唯一持有。
        // 本函数调用前，INSERT 路径已过 check_insert_conflict、UPDATE 路径已过
        // mark_delete，故此处直接登记不会掩盖任何并发写冲突。
        shard.write_owners[tab_name][rid] = txn_id;
        // 登记脏行：该 rid 版本链新增了未提交版本，补充扫描需要考虑它
        if (register_dirty) {
            shard.dirty_rids[tab_name].insert(rid);
        }
    }

    // 按键级精确补漏的登记侧（ register_update 的
    // table_changed_col_version_keys_）：UPDATE 执行器应用 SET 子句后逐列比较
    // 新旧记录，对每个"实际发生变化"的列调用本函数登记该 rid。
    // 与 dirty_rids_（整行粒度、仅键变化时登记）互补：查询侧只取"本次扫描谓词
    // 引用的索引列"的变化行，使补漏复杂度从 O(全表脏行) 降到 O(与查询条件列
    // 相关的变化行)，且与键是否变化无关（键不变但非索引列变化也登记，供按该
    // 列查询的索引扫描补漏，如按 s_quantity 范围扫描时键移动的 stock 行）。
    // 调用方保证在旧索引条目被摘除（键变化 UPDATE 的 delete_entry）之前调用，
    // 使"索引缺条目"窗口内键级登记已可见，无漏读窗口。
    void register_changed_column(const std::string& tab_name, const std::string& col_name,
                                 const Rid& rid) {
        auto& shard = shards_[shard_for(tab_name, rid)];
        std::lock_guard<std::mutex> lock(shard.latch);
        shard.changed_col_rids[tab_name][col_name].insert(rid);
    }

    // ---- P1：键级补漏登记侧（供 all_eq 点查 O(1) 短路）----
    // 键字节为【该索引的完整键】（index.col_tot_len 字节，与 B+ 树中的键格式一致）。
    // 路由分片与版本链分片独立（按键哈希），因此登记只取单分片锁、绝不与版本链锁
    // 嵌套；stale 登记由 sweep（键分片锁 → 版本链分片锁，恒单向）与惰性剪枝收敛，
    // 不在此做提交/回滚时的精确清理（避免引入"版本链分片 → 键分片"的反向锁序）。
    // 调用方保证在旧索引条目被摘除之前调用（使"索引缺条目"窗口内键级登记已可见）。
    void register_deleted_key(const std::string& tab_name, const std::string& key_bytes,
                              const Rid& rid) {
        auto& shard = shards_[shard_for_key(tab_name, key_bytes)];
        std::lock_guard<std::mutex> lock(shard.latch);
        shard.deleted_key_rids[tab_name][key_bytes].insert(rid);
    }

    void register_moved_key(const std::string& tab_name, const std::string& key_bytes,
                            const Rid& rid) {
        auto& shard = shards_[shard_for_key(tab_name, key_bytes)];
        std::lock_guard<std::mutex> lock(shard.latch);
        shard.moved_key_rids[tab_name][key_bytes].insert(rid);
    }

    // O(1) 命中探测（单分片，按键哈希路由）：目标键在键级补漏集合中是否有登记。
    // 未命中 ⇒ 索引对当前快照权威（该键下无任何被并发删除/移动的行），点查可跳过
    // 全部补漏扫描——TPC-C 下查询索引列从不被 UPDATE，每次点查都在这里短路，
    // 消灭"千万行 churn 下表级全扫"（云端最重 CPU 来源之一）。
    bool has_key_unsettled_entries(const std::string& tab_name, const std::string& key_bytes) {
        auto& shard = shards_[shard_for_key(tab_name, key_bytes)];
        std::lock_guard<std::mutex> lock(shard.latch);
        auto dt = shard.deleted_key_rids.find(tab_name);
        if (dt != shard.deleted_key_rids.end() && dt->second.count(key_bytes) > 0) return true;
        auto mt = shard.moved_key_rids.find(tab_name);
        if (mt != shard.moved_key_rids.end() && mt->second.count(key_bytes) > 0) return true;
        return false;
    }

    // 点查 absent 补漏（键级单点版，语义 = get_visible_absent_records 的"单键"特化）：
    // 只对目标键命中时扫描该键的 rid 集合——物理上不存在但对当前事务快照仍可见的
    // 删除行（键级登记在 DELETE 摘除旧索引条目前按 (表, 旧键) 建立）。
    // 两阶段：持键分片锁复制候选 rid → 逐 rid 持版本链分片锁算可见性 →
    // 锁外 is_present 过滤（避免锁序反转：is_present 锁缓冲池，绝不能在持分片锁时调用）。
    std::vector<std::pair<Rid, RmRecord>> probe_deleted_key_records(
            const std::string& tab_name, const std::string& key_bytes,
            txn_id_t txn_id, timestamp_t start_ts,
            const std::set<txn_id_t>& active_at_begin,
            const std::function<bool(const Rid&)>& is_present,
            const std::function<bool(const char*)>& rec_matcher = {}) {
        std::vector<Rid> probe_rids;
        {
            auto& shard = shards_[shard_for_key(tab_name, key_bytes)];
            std::lock_guard<std::mutex> lock(shard.latch);
            auto tit = shard.deleted_key_rids.find(tab_name);
            if (tit == shard.deleted_key_rids.end()) return {};
            auto kit = tit->second.find(key_bytes);
            if (kit == tit->second.end()) return {};
            for (const Rid& rid : kit->second) probe_rids.push_back(rid);
        }
        std::vector<std::pair<Rid, RmRecord>> candidates;
        for (const Rid& rid : probe_rids) {
            std::unique_ptr<RmRecord> rec;
            int vis;
            {
                auto& vshard = shards_[shard_for(tab_name, rid)];
                std::lock_guard<std::mutex> lock(vshard.latch);
                auto tit = vshard.store.find(tab_name);
                if (tit == vshard.store.end()) continue;
                auto rit = tit->second.find(rid);
                if (rit == tit->second.end() || rit->second.empty()) continue;
                vis = compute_visible_nolock(rit->second, txn_id, start_ts, active_at_begin, rec);
            }
            if (vis != 1 || rec == nullptr) continue;
            if (rec_matcher && !rec_matcher(rec->data)) continue;
            candidates.emplace_back(rid, *rec);
        }
        std::vector<std::pair<Rid, RmRecord>> result;
        for (auto& pr : candidates) {
            if (is_present(pr.first)) continue;  // 物理存在，普通索引流已覆盖
            result.emplace_back(pr.first, std::move(pr.second));
        }
        return result;
    }

    // 点查 moved-key 补漏（键级单点版，语义 = get_visible_changed_key_records 的
    // "单键"特化）：目标键命中时扫描该键的 rid 集合——物理存在但索引键被并发 UPDATE
    // 移动的行（旧键已摘、新键已插，按旧键点查漏读）。key_differs 比较"可见版本键 vs
    // 链尾版本键"：键相同 → 行仍可经索引定位，索引流覆盖，跳过。
    // 链尾为删除标记时不做 is_present 过滤（删除窗口内行可能已物理删除但旧快照仍
    // 应看到它，交给本路径补发——该 rid 的键级删除登记在【删除时键】而非旧键，点查
    // 旧键命中不了 deleted_key_rids，只能由本路径兜底）。
    std::vector<std::pair<Rid, RmRecord>> probe_moved_key_records(
            const std::string& tab_name, const std::string& key_bytes,
            txn_id_t txn_id, timestamp_t start_ts,
            const std::set<txn_id_t>& active_at_begin,
            const std::function<bool(const Rid&)>& is_present,
            const std::function<bool(const char*)>& rec_matcher = {},
            const std::function<bool(const char*, const char*)>& key_differs = {}) {
        std::vector<Rid> probe_rids;
        {
            auto& shard = shards_[shard_for_key(tab_name, key_bytes)];
            std::lock_guard<std::mutex> lock(shard.latch);
            auto tit = shard.moved_key_rids.find(tab_name);
            if (tit == shard.moved_key_rids.end()) return {};
            auto kit = tit->second.find(key_bytes);
            if (kit == tit->second.end()) return {};
            for (const Rid& rid : kit->second) probe_rids.push_back(rid);
        }
        struct MovedCandidate {
            Rid rid;
            RmRecord rec;
            bool tail_deleted;
        };
        std::vector<MovedCandidate> candidates;
        for (const Rid& rid : probe_rids) {
            std::unique_ptr<RmRecord> rec;
            int vis;
            bool tail_deleted = false;
            {
                auto& vshard = shards_[shard_for(tab_name, rid)];
                std::lock_guard<std::mutex> lock(vshard.latch);
                auto tit = vshard.store.find(tab_name);
                if (tit == vshard.store.end()) continue;
                auto rit = tit->second.find(rid);
                if (rit == tit->second.end() || rit->second.empty()) continue;
                vis = compute_visible_nolock(rit->second, txn_id, start_ts, active_at_begin, rec);
                const auto& latest = rit->second.back();
                tail_deleted = (latest.deleted_by != INVALID_TXN_ID);
                if (vis == 1 && rec != nullptr && !tail_deleted && key_differs &&
                    !key_differs(rec->data, latest.data.data)) {
                    continue;  // 键未移动：索引流按可见键仍可定位，无需补漏
                }
            }
            if (vis != 1 || rec == nullptr) continue;
            if (rec_matcher && !rec_matcher(rec->data)) continue;
            candidates.push_back(MovedCandidate{rid, *rec, tail_deleted});
        }
        std::vector<std::pair<Rid, RmRecord>> result;
        for (auto& mc : candidates) {
            if (!mc.tail_deleted && !is_present(mc.rid)) continue;
            result.emplace_back(mc.rid, std::move(mc.rec));
        }
        return result;
    }

    // 检测到写写冲突时调用：在仍持有分片锁的临界区内立即把当前事务
    // 标记为 aborting，并返回 false。
    //
    // 作用：mark_delete / check_insert_conflict 全程持有同一把分片锁，
    // 因此同一 (表,page) 的写写冲突检测是串行执行的。交叉更新场景下（T1 改 A、T2 改 B，
    // 再各自交叉去改对方记录），若不在此处立即标记 aborting，先检测到冲突的事务在释放
    // 分片锁后、真正进入 abort() 之前，另一个事务可能把它仍当作活跃冲突方，
    // 导致两个事务同时回滚。这里在持锁期间标记 aborting，可保证后一次（被 latch 串行化的）
    // 冲突检测看到本事务即将回滚，从而只回滚"执行该冲突写语句的当前事务"，另一个事务成功。
    // 注意：调用点未持有 latch_（is_active_realtime lambda 已释放），可在此安全加锁。
    bool ww_conflict_abort(txn_id_t txn_id) {
        // [MD-WW]：写写冲突计数（ write_owner_ 冲突抛 DEADLOCK_PREVENTION 的路径）。
        if (mvcc_debug_on()) {
            std::lock_guard<std::mutex> lg(g_md_log_mu);
            std::cerr << "[MD-WW] txn=" << txn_id << std::endl;
        }
        std::lock_guard<std::mutex> al(latch_);
        aborting_txns_.insert(txn_id);
        return false;
    }

    // DELETE / UPDATE 前：标记旧版本被当前事务删除
    // old_data 用于在版本链为空时保存旧数据快照
    // is_delete=true 表示 DELETE 语句（登记 deleted_rids_，供 absent 补漏扫描）；
    // UPDATE 语句必须传 false —— 物理行仍存在，索引流 + 键级补漏（
    // register_changed_column）覆盖它，登记 deleted_rids_ 只会让每次点查对全部
    // 近期 UPDATE 行做 O(全表脏行) 的 absent 补漏扫描（云端 Payment EXEC_BATCH
    // 60s 超时的直接成因）。
    // 返回 false = 写写冲突（调用方需 abort 当前事务）
    bool mark_delete(const std::string& tab_name, const Rid& rid,
                    txn_id_t txn_id, timestamp_t start_ts,
                    const std::set<txn_id_t>& active_at_begin,
                    const RmRecord* old_data = nullptr,
                    bool is_delete = true) {
        auto& shard = shards_[shard_for(tab_name, rid)];
        std::lock_guard<std::mutex> lock(shard.latch);
        auto& versions = shard.store[tab_name][rid];

        // ---- 方案 A：阶段零 —— 事务级写所有权检查（对齐 write_owner_）----
        // 若该 rid 的写所有权仍被其他事务持有（持有者 commit/abort 前不会释放），
        // 本事务必须冲突 abort。判定与持有者是否 aborting 无关：与版本链活跃判定
        // （is_active_realtime 排除 aborting）互补 —— aborting 事务在完成物理回滚 +
        // 版本清理前仍是该 rid 的唯一写者，并发写入者不得进入，否则其写会与 abort
        // 的物理回滚交织（abort 回滚覆盖已提交自增 → Stock order_cnt 少 1）。
        {
            auto wo_tab_it = shard.write_owners.find(tab_name);
            if (wo_tab_it != shard.write_owners.end()) {
                auto wo_rid_it = wo_tab_it->second.find(rid);
                if (wo_rid_it != wo_tab_it->second.end() && wo_rid_it->second != txn_id) {
                    if (mvcc_debug_on()) {
                        std::lock_guard<std::mutex> lg(g_md_log_mu);
                        std::cerr << "[MD-WW0] txn=" << txn_id << " start=" << start_ts
                                  << " tab=" << tab_name << " rid=(" << rid.page_no << ","
                                  << rid.slot_no << ") owner=" << wo_rid_it->second << std::endl;
                    }
                    return ww_conflict_abort(txn_id);
                }
            }
        }

        // ---- 调试日志：版本链输入摘要（仅热点表，RMDB_MVCC_DEBUG=1 启用）----
        // warehouse/customer 为 Payment 热点（云端 99.6% abort 集中于此），纳入统计。
        // 打印 len（总层数）+ u（未提交层数，create_ts==INVALID，即 abort 残留/在途）
        // + d（已提交删除层数），不打印 chain 内容：长链（>4 万层）下 chain 逐层
        // 打印会生成 MB 级超长行，且多线程并发写 std::cerr 会让内容交错不可读。
        if (mvcc_debug_on() && (tab_name == "district" || tab_name == "stock" ||
                                tab_name == "warehouse" || tab_name == "customer")) {
            int u = 0, d = 0;
            for (const auto& dv : versions) {
                if (dv.create_ts == INVALID_TS) ++u;
                if (dv.delete_ts != INVALID_TS) ++d;
            }
            std::lock_guard<std::mutex> lg(g_md_log_mu);
            std::cerr << "[MD] txn=" << txn_id << " start=" << start_ts
                      << " tab=" << tab_name << " rid=(" << rid.page_no << "," << rid.slot_no << ")"
                      << " len=" << versions.size() << " u=" << u << " d=" << d
                      << " old=" << (old_data != nullptr ? "Y" : "N") << std::endl;
        }

        // 活跃性判定（局部快照，延迟到第一次需要时在 latch_ 下取一次）：
        // 链上存在"未提交创建/删除标记"时，作者活跃与否决定冲突/跳过。
        // 一次 mark_delete 内至多取一次快照（O(活跃事务数) 拷贝），循环内 O(1) 判定，
        // 把原"每层版本 × 2 次全局 latch_"降为常数次，消除热点长链下的全局锁竞争。
        // 语义等价性：版本作者在创建版本前必已注册活跃（begin 先 add_active 后执行 SQL），
        // 故快照拷贝时刻仍活跃/aborting 的作者必被快照包含；作者结束（commit 发布版本
        // 时间戳 / abort 清理版本）后才从集合移除，此时其版本已带有效时间戳或已被清理，
        // 不再走到活跃判定分支。快照只会比实时"更保守"（把已结束者视为活跃），
        // 不会漏检仍在写入的活跃作者 → 写写冲突语义不变。
        bool liveness_snapshot_taken = false;
        std::set<txn_id_t> active_snapshot;
        std::set<txn_id_t> aborting_snapshot;
        auto is_active_realtime = [&](txn_id_t tid) -> bool {
            if (!liveness_snapshot_taken) {
                std::lock_guard<std::mutex> al(latch_);
                active_snapshot = active_txns_;
                aborting_snapshot = aborting_txns_;
                liveness_snapshot_taken = true;
            }
            return active_snapshot.count(tid) > 0 && aborting_snapshot.count(tid) == 0;
        };

        // 登记本事务为该 rid 的写所有者（幂等；同事务重复写保持唯一持有）。
        // 仅在各 return true（本事务正式成为该 rid 写者）的路径调用，且该路径
        // 必已登记 txn_versions_（commit_versions / abort_versions 据此释放所有权）。
        auto grant_owner = [&]() {
            shard.write_owners[tab_name][rid] = txn_id;
        };

        if (versions.empty()) {
            // 版本链为空（纯物理数据），创建占位快照
            if (old_data != nullptr) {
                RecordVersion placeholder(*old_data, INVALID_TXN_ID);
                placeholder.create_ts = 0;  // 表示在所有事务之前已存在
                placeholder.deleted_by = txn_id;
                versions.push_back(placeholder);
                // 维护反向索引
                {
                    std::lock_guard<std::mutex> tl(txn_versions_latch_);
                    txn_versions_[txn_id].emplace_back(tab_name, rid);
                }
                if (is_delete) {
                    shard.deleted_rids[tab_name].insert(rid);
                }
                grant_owner();  // 方案 A：登记写所有权
            }
            return true;
        }

        // =====================================================================
        // O(1) 快速路径：只检查链尾（ check_write_conflict，2026-08-07）
        // ---------------------------------------------------------------------
        // （）对 UPDATE/DELETE 的写写冲突只检查版本链【链尾】+
        // write_owner_ 注册表，从不全链遍历：链尾即该行的最新写入状态，中间历史
        // 版本不参与并发冲突判定（已提交且 ≤ start_ts 的旧层对本事务快照可见，
        // 更新它们只会在链尾新增版本，不会构成 SI 写写冲突）。
        // 我们以"行锁（同 rid 物理写串行）+ 活跃快照"等价覆盖 write_owner_ 的
        // 活跃写者判定（作者提交后其层已带有效时间戳、abort 后已被清理，活跃
        // 判定即回落到链尾时间戳比较），因此正常并发路径只需判定链尾。
        // 无法 O(1) 决断的罕见状态（abort 残留层、链尾为已提交删除层、自己已
        // 标记删除的中间层）回退 scan_all()（即原全链逻辑），语义零变化。
        // 消除"每次 UPDATE 遍历 O(链长)"对热点行（warehouse/district/stock）的
        // 线性放大 —— 云端 Payment EXEC_BATCH 60s 超时（CPU ~190% 忙转）的根因方向。
        // =====================================================================
        auto& tail = versions.back();

        // 标记链尾被本事务删除。register_undo=true 时登记 txn_versions_（供 abort
        // 撤销删除标记）；仅链尾由其他事务创建/占位层需要登记（与原文语义一致：
        // 自己创建的层在 create_version 时已登记过本 (tab,rid)，无需重复登记）。
        auto mark_tail = [&](bool register_undo) {
            tail.deleted_by = txn_id;
            if (register_undo) {
                std::lock_guard<std::mutex> tl(txn_versions_latch_);
                txn_versions_[txn_id].emplace_back(tab_name, rid);
            }
            if (is_delete) {
                shard.deleted_rids[tab_name].insert(rid);
            }
            grant_owner();  // 方案 A：登记写所有权（幂等，同事务重复写不覆盖判定）
        };

        // 全链回退：原实现（从链尾向旧版本遍历），仅在快速路径无法决断时执行。
        // 与原实现的唯一差异：标记他人创建/占位层删除时登记 txn_versions_，
        // 与 O(1) 快速路径保持一致（供 abort 撤销删除标记、commit 发布删除时间戳）。
        auto scan_all = [&]() -> bool {
            for (int i = (int)versions.size() - 1; i >= 0; i--) {
                auto& ver = versions[i];

                // 跳过自己创建后又自己删除的版本（同一事务内多次 UPDATE 的中间版本）
                if (ver.created_by == txn_id && ver.deleted_by == txn_id) {
                    continue;
                }

                // 自己创建的且尚未删除的版本 —— 标记删除即可（同一事务内再次 UPDATE）
                if (ver.created_by == txn_id && ver.deleted_by == INVALID_TXN_ID) {
                    ver.deleted_by = txn_id;
                    if (is_delete) {
                        shard.deleted_rids[tab_name].insert(rid);
                    }
                    return true;
                }

                // 跳过已被其他事务提交删除的版本，但需要检测冲突
                if (ver.deleted_by != INVALID_TXN_ID && ver.deleted_by != txn_id) {
                    if (is_active_realtime(ver.deleted_by)) {
                        // 其他活跃事务正在删除该记录 → 写写冲突
                        return ww_conflict_abort(txn_id);
                    }
                    if (ver.delete_ts == INVALID_TS) {
                        // 删除者已 abort（未提交的删除，但删除者已不活跃）：等价于不存在
                        ver.deleted_by = INVALID_TXN_ID;
                    } else {
                        if (ver.delete_ts > start_ts) {
                            return ww_conflict_abort(txn_id);
                        }
                        if (active_at_begin.count(ver.deleted_by)) {
                            return ww_conflict_abort(txn_id);
                        }
                        continue;  // 已提交且在本事务快照之前的删除，跳过
                    }
                }

                // 其他事务创建的版本：检查活跃性（实时）
                if (ver.created_by != INVALID_TXN_ID && ver.created_by != txn_id &&
                    is_active_realtime(ver.created_by)) {
                    return ww_conflict_abort(txn_id);
                }

                // 未提交且创建者已不活跃（abort 残留）→ 等价于不存在，跳过
                if (ver.create_ts == INVALID_TS && ver.created_by != INVALID_TXN_ID &&
                    ver.created_by != txn_id && !is_active_realtime(ver.created_by)) {
                    continue;
                }

                // 已提交版本：检查是否在本事务开始之后提交
                if (ver.create_ts != INVALID_TS && ver.create_ts != 0 && ver.create_ts > start_ts) {
                    return ww_conflict_abort(txn_id);
                }

                // 已提交但创建者在本事务开始时仍活跃（本事务快照后提交）→ 冲突
                if (ver.created_by != INVALID_TXN_ID && ver.created_by != txn_id &&
                    active_at_begin.count(ver.created_by)) {
                    return ww_conflict_abort(txn_id);
                }

                // 该版本对本事务快照可见且无冲突 → 标记删除。
                // 与原实现一致：由本事务创建之外的层需要登记 undo（供 abort 撤销标记）。
                ver.deleted_by = txn_id;
                if (ver.created_by != txn_id) {
                    std::lock_guard<std::mutex> tl(txn_versions_latch_);
                    txn_versions_[txn_id].emplace_back(tab_name, rid);
                }
                if (is_delete) {
                    shard.deleted_rids[tab_name].insert(rid);
                }
                grant_owner();  // 方案 A：登记写所有权（标记他人版本需登记，供释放定位）
                return true;
            }
            // 链上所有版本都不可见/被跳过 → 无冲突（与快速路径兜底一致）
            return true;
        };

        // ---- 阶段一：O(1) 链尾写写冲突判定（ check_write_conflict）----
        // 对链尾的判定（tm.cpp）：
        //   latest.creator != me && (!begin_committed || begin_ts > start_ts) → 冲突；
        //   latest.deleter != INVALID && latest.deleter != me &&
        //       (!end_committed || end_ts > start_ts) → 冲突。
        // 其中 begin_committed/end_committed 对应我们的"create_ts/delete_ts 是否有效"，
        // begin_ts/end_ts 对应 create_ts/delete_ts。我们以"活跃快照 + 时间戳 + 快照活跃集"
        // 等价翻译；无法 O(1) 决断的罕见状态回退 scan_all()（上述全链原实现）。
        const txn_id_t tail_creator = tail.created_by;
        const txn_id_t tail_deleter = tail.deleted_by;

        // 1) 自己创建且未被自己删除：直接标记删除（无需登记 undo，create_version 已登记）
        if (tail_creator == txn_id && tail_deleter == INVALID_TXN_ID) {
            mark_tail(false);
            return true;
        }

        // 2) 自己创建后又自己删除（同一事务内多次改写的中间层）：回退全链
        if (tail_creator == txn_id && tail_deleter == txn_id) {
            if (mvcc_debug_on()) {
                std::lock_guard<std::mutex> lg(g_md_log_mu);
                std::cerr << "[MD-SCANALL] txn=" << txn_id << " tab=" << tab_name
                          << " rid=(" << rid.page_no << "," << rid.slot_no
                          << ") reason=self_created_self_deleted len=" << versions.size() << std::endl;
            }
            return scan_all();
        }

        // 3) 链尾由其他事务创建：
        if (tail_creator != INVALID_TXN_ID) {
            // 创建者仍活跃（未提交的并发创建）→ 写写冲突
            if (is_active_realtime(tail_creator)) {
                if (mvcc_debug_on()) {
                    std::lock_guard<std::mutex> lg(g_md_log_mu);
                    std::cerr << "[MD-WW2] reason=creator_active txn=" << txn_id << " start=" << start_ts
                              << " tab=" << tab_name << " rid=(" << rid.page_no << "," << rid.slot_no
                              << ") tail_creator=" << tail_creator << " create_ts=" << tail.create_ts
                              << " aab_has=" << (active_at_begin.count(tail_creator) ? 1 : 0) << std::endl;
                }
                return ww_conflict_abort(txn_id);
            }
            // 创建未提交但创建者已不活跃（abort 残留）→ 等价于不存在，回退全链
            if (tail.create_ts == INVALID_TS) {
                if (mvcc_debug_on()) {
                    std::lock_guard<std::mutex> lg(g_md_log_mu);
                    std::cerr << "[MD-SCANALL] txn=" << txn_id << " tab=" << tab_name
                              << " rid=(" << rid.page_no << "," << rid.slot_no
                              << ") reason=creator_abort_leftover len=" << versions.size() << std::endl;
                }
                return scan_all();
            }
            // 创建提交于本事务快照之后 → 冲突（链尾对本快照不可见，不能覆写）
            if (tail.create_ts > start_ts || active_at_begin.count(tail_creator)) {
                if (mvcc_debug_on()) {
                    std::lock_guard<std::mutex> lg(g_md_log_mu);
                    std::cerr << "[MD-WW2] reason=creator_ts_aab txn=" << txn_id << " start=" << start_ts
                              << " tab=" << tab_name << " rid=(" << rid.page_no << "," << rid.slot_no
                              << ") tail_creator=" << tail_creator << " create_ts=" << tail.create_ts
                              << " aab_has=" << (active_at_begin.count(tail_creator) ? 1 : 0) << std::endl;
                }
                return ww_conflict_abort(txn_id);
            }
        }
        // 到此：链尾创建对本快照可见（占位层 create_ts==0 或已提交 ≤ start_ts 且创建者
        // 快照前提交）——即"当前行身份"成立，再检查删除标记。

        // 4) 未被任何事务标记删除 → 直接标记删除（占位/他人创建的版本需登记 undo）
        if (tail_deleter == INVALID_TXN_ID) {
            mark_tail(tail_creator != txn_id);
            return true;
        }

        // 5) 自己已标记删除（罕见：DELETE 后同事务再写同一物理行）→ 回退全链
        if (tail_deleter == txn_id) {
            if (mvcc_debug_on()) {
                std::lock_guard<std::mutex> lg(g_md_log_mu);
                std::cerr << "[MD-SCANALL] txn=" << txn_id << " tab=" << tab_name
                          << " rid=(" << rid.page_no << "," << rid.slot_no
                          << ") reason=self_already_deleted len=" << versions.size() << std::endl;
            }
            return scan_all();
        }

        // 6) 删除者是其他事务：
        //    删除者仍活跃（未提交的并发删除）→ 写写冲突
        if (is_active_realtime(tail_deleter)) {
            return ww_conflict_abort(txn_id);
        }
        //    删除未提交但删除者已不活跃（abort 残留）→ 回退全链（scan_all 清理残留标记）
        if (tail.delete_ts == INVALID_TS) {
            if (mvcc_debug_on()) {
                std::lock_guard<std::mutex> lg(g_md_log_mu);
                std::cerr << "[MD-SCANALL] txn=" << txn_id << " tab=" << tab_name
                          << " rid=(" << rid.page_no << "," << rid.slot_no
                          << ") reason=deleter_abort_leftover len=" << versions.size() << std::endl;
            }
            return scan_all();
        }
        //    删除提交于本事务快照之后 → 冲突
        if (tail.delete_ts > start_ts || active_at_begin.count(tail_deleter)) {
            return ww_conflict_abort(txn_id);
        }
        //    已提交且在本事务快照之前 → 当前行对本快照不可见，回退全链找更旧可见层
        if (mvcc_debug_on()) {
            std::lock_guard<std::mutex> lg(g_md_log_mu);
            std::cerr << "[MD-SCANALL] txn=" << txn_id << " tab=" << tab_name
                      << " rid=(" << rid.page_no << "," << rid.slot_no
                      << ") reason=tail_deleted_before_snapshot len=" << versions.size() << std::endl;
        }
        return scan_all();
    }

    /**
     * INSERT 写写冲突检测：检查新插入的 rid 是否与其他活跃事务的 DELETE 冲突。
     * 当 INSERT 分配到一个 rid 后，若该 rid 存在版本链且有活跃事务标记了删除，
     * 则说明该 DELETE 事务尚未提交，INSERT 不应该复用这个位置 → 写写冲突。
     * 返回 false = 有冲突，需要 abort。
     */
    bool check_insert_conflict(const std::string& tab_name, const Rid& rid,
                               txn_id_t txn_id, timestamp_t start_ts,
                               const std::set<txn_id_t>& active_at_begin) {
        diag_stamp("MC1 chk-ic tab=%s rid=(%d,%d) txn=%d", tab_name.c_str(), rid.page_no,
                   rid.slot_no, (int)txn_id);
        auto& shard = shards_[shard_for(tab_name, rid)];
        std::lock_guard<std::mutex> lock(shard.latch);
        diag_stamp("MC2 chk-latch tab=%s rid=(%d,%d)", tab_name.c_str(), rid.page_no,
                   rid.slot_no);
        // 方案 A：事务级写所有权检查（置于版本链检查之前 —— 版本链可能已被 GC /
        // 槽位复用清理，未结束事务的所有权仍必须拦住并发复用者）。该 rid 的写
        // 所有权被其他事务持有（未提交的 DELETE/UPDATE 在途）→ 冲突 abort。
        {
            auto wo_tab_it = shard.write_owners.find(tab_name);
            if (wo_tab_it != shard.write_owners.end()) {
                auto wo_rid_it = wo_tab_it->second.find(rid);
                if (wo_rid_it != wo_tab_it->second.end() && wo_rid_it->second != txn_id) {
                    // 立即标记自己 aborting，避免交叉冲突双 abort
                    std::lock_guard<std::mutex> al(latch_);
                    aborting_txns_.insert(txn_id);
                    return false;
                }
            }
        }

        auto tab_it = shard.store.find(tab_name);
        if (tab_it == shard.store.end()) return true;  // 没有版本信息，无冲突
        auto rid_it = tab_it->second.find(rid);
        if (rid_it == tab_it->second.end()) return true;  // 该 rid 没有版本链，无冲突
        auto& versions = rid_it->second;
        if (versions.empty()) return true;

        // 检查版本链中是否有其他活跃事务的 DELETE 标记
        // 活跃性判定用延迟局部快照（同 mark_delete）：循环内不再每层拿全局 latch_，
        // 至多取一次快照。aborting_txns_.insert 是写操作，仍需在 latch_ 下执行。
        bool liveness_snapshot_taken = false;
        std::set<txn_id_t> active_snapshot;
        std::set<txn_id_t> aborting_snapshot;
        auto snapshot_active = [&](txn_id_t tid) -> bool {
            if (!liveness_snapshot_taken) {
                std::lock_guard<std::mutex> al(latch_);
                active_snapshot = active_txns_;
                aborting_snapshot = aborting_txns_;
                liveness_snapshot_taken = true;
            }
            return active_snapshot.count(tid) > 0 && aborting_snapshot.count(tid) == 0;
        };
        auto mark_self_aborting = [&]() {
            std::lock_guard<std::mutex> al(latch_);
            aborting_txns_.insert(txn_id);
        };

        for (int i = (int)versions.size() - 1; i >= 0; i--) {
            auto& ver = versions[i];
            if (ver.deleted_by != INVALID_TXN_ID && ver.deleted_by != txn_id) {
                // 检查删除者是否仍活跃（排除正在 aborting 的事务）
                if (snapshot_active(ver.deleted_by)) {
                    mark_self_aborting();  // 立即标记自己 aborting，避免交叉冲突双 abort
                    return false;  // 其他活跃事务正在删除此位置 → 冲突
                }
            }
            // 检查是否有其他活跃事务的未提交创建
            if (ver.created_by != INVALID_TXN_ID && ver.created_by != txn_id) {
                if (ver.create_ts == INVALID_TS) {
                    // 未提交的创建 → 检查是否活跃（排除正在 aborting 的事务）
                    if (snapshot_active(ver.created_by)) {
                        mark_self_aborting();  // 立即标记自己 aborting，避免交叉冲突双 abort
                        return false;  // 其他活跃事务在此位置有未提交写入 → 冲突
                    }
                }
            }
        }
        return true;  // 无冲突
    }

    // COMMIT: 使用反向索引快速定位当前事务创建/删除的版本，避免 O(全量) 遍历。
    // B3-1：先取出并移除反向索引（txn_versions_latch_，独立锁），再逐个 (表,rid)
    // 路由到分片锁处理——分片锁与 txn_versions_latch_ 从不嵌套，无锁序依赖。
    void commit_versions(txn_id_t txn_id, timestamp_t commit_ts) {
        // 检查是否有并发活跃事务（独立于分片锁，先取快照）
        bool no_concurrent_txns;
        {
            std::lock_guard<std::mutex> al(latch_);
            // 检查是否只剩提交者自己（或无人）在活跃事务列表中
            // 因为 commit_versions 现在在 remove_active_txn 之前调用，
            // 所以提交者自己仍在 active_txns_ 中，需要排除自己
            no_concurrent_txns = (active_txns_.size() <= 1 &&
                                  (active_txns_.empty() || active_txns_.count(txn_id) > 0));
        }

        // 通过反向索引快速定位该事务操作过的 (tab_name, rid)
        std::vector<std::pair<std::string, Rid>> my_versions;
        {
            std::lock_guard<std::mutex> tl(txn_versions_latch_);
            auto txn_it = txn_versions_.find(txn_id);
            if (txn_it != txn_versions_.end()) {
                my_versions = std::move(txn_it->second);
                txn_versions_.erase(txn_it);  // 清理反向索引
            }
        }

        if (my_versions.empty()) {
            // 无反向索引登记 ⟺ 本事务未产生任何 MVCC 写（所有写路径——create_version
            // 及 mark_delete 各分支——都无条件登记 txn_versions_）。此时无需发布任何
            // 时间戳，直接返回。【性能关键】排名期"写意向冲突"在批执行前即 abort，
            // 写集为空却会走到这里；旧实现回退到全量遍历 64 分片（O(全库版本链)），
            // 每次读提交/意向冲突 abort 都付出全库扫描代价，是 abort 热点的最大单一
            // 来源（对齐：空写集 commit/abort 不做任何版本处理）。
            return;
        }

        // 逐个 (tab_name, rid) 处理：按 (分片, 表, rid) 排序分组 → 每个分片只加锁
        // 一次，组内相邻去重（重复登记只处理一次）。TPC-C 写集高度集中（district/
        // stock 单页热点 → 同一分片），锁获取从 O(写集) 降到 O(触及分片数)。
        std::sort(my_versions.begin(), my_versions.end(),
                  [this](const std::pair<std::string, Rid>& a,
                         const std::pair<std::string, Rid>& b) {
                      const size_t sa = shard_for(a.first, a.second);
                      const size_t sb = shard_for(b.first, b.second);
                      if (sa != sb) return sa < sb;
                      return a < b;
                  });

        for (size_t i = 0; i < my_versions.size();) {
            const size_t sidx = shard_for(my_versions[i].first, my_versions[i].second);
            auto& shard = shards_[sidx];
            std::lock_guard<std::mutex> lock(shard.latch);
            std::pair<std::string, Rid>* prev = nullptr;
            do {
                auto& entry = my_versions[i];
                if (prev == nullptr || !(*prev == entry)) {
                    prev = &entry;
                    const auto& [tab_name, rid] = entry;
                    // 方案 A：释放本事务对该 rid 的写所有权。独立于版本链处理（版本链
                    // 可能已被 GC / 槽位复用清理，但所有权必须释放，否则后续写者被
                    // 永久误拦）。安全性：即使释放后并发写者立即进入，版本链检查仍会
                    // 兜底 —— 本事务版本 create_ts 已设为 commit_ts（见下），且 commit
                    // 临界区内本事务仍在活跃集合中，任何 start_ts < commit_ts 的写者
                    // 都会被"未提交/新提交版本"判定拦住。
                    {
                        auto wo_tab_it = shard.write_owners.find(tab_name);
                        if (wo_tab_it != shard.write_owners.end()) {
                            auto wo_rid_it = wo_tab_it->second.find(rid);
                            if (wo_rid_it != wo_tab_it->second.end() && wo_rid_it->second == txn_id) {
                                wo_tab_it->second.erase(wo_rid_it);
                                if (wo_tab_it->second.empty()) shard.write_owners.erase(wo_tab_it);
                            }
                        }
                    }
                    auto tab_it = shard.store.find(tab_name);
                    if (tab_it == shard.store.end()) continue;
                    auto rid_it = tab_it->second.find(rid);
                    if (rid_it == tab_it->second.end()) continue;

                    // 更新时间戳
                    for (auto& ver : rid_it->second) {
                        if (ver.created_by == txn_id && ver.create_ts == INVALID_TS) {
                            ver.create_ts = commit_ts;
                        }
                        if (ver.deleted_by == txn_id && ver.delete_ts == INVALID_TS) {
                            ver.delete_ts = commit_ts;
                        }
                    }

                    // 无并发事务时立即清理版本链，防止 version_store_ 无限增长
                    if (no_concurrent_txns) {
                        auto& versions = rid_it->second;
                        if (!versions.empty()) {
                            const auto& latest = versions.back();
                            if (latest.delete_ts != INVALID_TS) {
                                // 最新版本已提交删除，整条从 map 移除
                                tab_it->second.erase(rid_it);
                                // 同步清理删除索引
                                auto di = shard.deleted_rids.find(tab_name);
                                if (di != shard.deleted_rids.end()) {
                                    di->second.erase(rid);
                                    if (di->second.empty()) shard.deleted_rids.erase(di);
                                }
                            } else if (versions.size() > 1) {
                                // 只保留最新版本
                                RecordVersion latest_copy = versions.back();
                                versions.clear();
                                versions.push_back(std::move(latest_copy));
                            }
                        }
                    }
                }
                ++i;
            } while (i < my_versions.size() &&
                     shard_for(my_versions[i].first, my_versions[i].second) == sidx);
        }

        // 退役队列模型：把本事务写过的版本按 commit_ts 登记退役，
        // 由 gc_retired_versions() 按 watermark 门控回收（对齐）
        enqueue_retired_versions(commit_ts, my_versions);
    }

    // GC: 清理对所有当前活跃事务都不可见的旧版本
    // 在每次事务 commit 后调用，传入当前最小活跃事务的 start_ts。
    // B3-1：逐分片加锁处理，缩小临界区。
    void gc_versions(timestamp_t min_active_start_ts) {
        for (auto& shard : shards_) {
            std::lock_guard<std::mutex> lock(shard.latch);
            for (auto& [tab_name, rid_map] : shard.store) {
                for (auto& [rid, versions] : rid_map) {
                    if (versions.empty()) continue;

                    // 找到最新的、对所有活跃事务都"存活可见"的已提交版本的索引；
                    // 该版本之前的所有旧版本对任意活跃事务都不可见（被该基线版本
                    // 直接覆盖），可以安全删除。
                    // 【修复2】裁剪规则（与 gc_one_rid 一致， GarbageCollection）：
                    // 只按删除时间戳判断：历史层（已提交删除）若 delete_ts <= watermark，
                    // 则删除早于所有活跃事务快照，对任意活跃读者不可见 → 可删；
                    // 最新存活层（delete_ts == INVALID，当前行身份）、未提交层、
                    // 以及 delete_ts > watermark 的历史层（活跃读者仍可见）必须保留。
                    // 旧逻辑要求"存活版本 create_ts < watermark"作基线才裁剪，热点行
                    // 最新存活层总是比 watermark 新 → 永不满足 → 链长无界增长。
                    // 从链头向后扫描，找到第一个"不可删"的版本（其与之后所有层全部保留）。
                    // 与 gc_one_rid 一致（修复3）：逐层独立判断，不因更近层仍可见而连带
                    // 裁剪更旧层 —— 更旧层的 delete_ts 若同样 > 水位，仍有更老的活跃
                    // 读者依赖它（点查 0 行的根因）。逐版本 end_ts <= horizon 判定。
                    int keep_from = (int)versions.size();  // 删除 [0, keep_from)
                    for (int i = 0; i < (int)versions.size(); ++i) {
                        const auto& ver = versions[i];
                        if (ver.create_ts == INVALID_TS) { keep_from = i; break; }    // 未提交层：保留
                        if (ver.delete_ts == INVALID_TS) { keep_from = i; break; }    // 最新存活层：保留
                        if (ver.delete_ts > min_active_start_ts) { keep_from = i; break; } // 读者仍可见
                        // delete_ts <= watermark：对所有活跃读者不可见，可删（继续向后检查更旧层）
                    }
                    if (keep_from > 0) {
                        // 删除 keep_from 之前的所有旧版本
                        versions.erase(versions.begin(), versions.begin() + keep_from);
                    }

                    // 额外清理：如果版本链只有已提交删除的版本，且对所有活跃事务不可见，
                    // 可以将整个版本链清空（记录已物理删除且不再需要历史版本）
                    if (!versions.empty()) {
                        bool all_deleted_and_invisible = true;
                        for (auto& ver : versions) {
                            // 有未提交版本，不能清空
                            if (ver.create_ts == INVALID_TS) { all_deleted_and_invisible = false; break; }
                            // 有对活跃事务可见的版本，不能清空
                            if (ver.create_ts >= min_active_start_ts) { all_deleted_and_invisible = false; break; }
                            // 该版本未被删除，说明记录仍存在，不能清空
                            if (ver.delete_ts == INVALID_TS) { all_deleted_and_invisible = false; break; }
                            // 删除时间戳对活跃事务可见
                            if (ver.delete_ts >= min_active_start_ts) { all_deleted_and_invisible = false; break; }
                        }
                        if (all_deleted_and_invisible) {
                            versions.clear();
                        }
                    }
                }
                // 清理空的 rid 条目
                for (auto it = rid_map.begin(); it != rid_map.end(); ) {
                    if (it->second.empty()) {
                        it = rid_map.erase(it);
                    } else {
                        ++it;
                    }
                }
            }
        }
    }

    // ========== 退役队列 GC（对齐 GarbageCollection）==========

    // 提交时登记退役：把 commit_versions 取出的反向索引登记到退役队列（按 commit_ts 有序）。
    // commit_ts <= watermark 的批次可被回收；watermark 未到达的批次滞留（仅存 rid 列表，
    // 不参与版本链），待 watermark 前进后批量回收。
    void enqueue_retired_versions(timestamp_t commit_ts,
                                  const std::vector<std::pair<std::string, Rid>>& my_versions) {
        if (my_versions.empty()) return;
        std::lock_guard<std::mutex> lock(retired_latch_);
        // 【去重（ version_gc_queued_）】同一 (表,rid) 在退役队列中至多
        // 一份：热点行被连续提交反复登记时不再堆积重复条目 —— 否则单 tick 的
        // kMaxRidsPerGc 预算会被同一 rid 的重复项占满（重复扫同一条链）而饿死其它
        // rid，链长随登记 backlog 无界增长。
        auto& bucket = retired_versions_[commit_ts];
        for (const auto& entry : my_versions) {
            if (retired_seen_.insert(entry).second) {
                bucket.push_back(entry);
            }
        }
    }

    // 触发 GC（防重入，对齐参考 try_to_lock 语义）：
    // 回收退役条目，每条退役 rid 做单链截断。只处理退役条目，不再全量扫描版本链
    // → 每次 commit 的 GC 代价 O(本事务版本数)。
    //
    // 【P1】不再按"批次 commit_ts <= watermark"门控出队。批次的 commit_ts 只是登记
    // 顺序，是否可回收完全由 gc_one_rid 的逐层判定（delete_ts <= watermark）保守决定
    // —— 仅删除"删除时间早于所有活跃读者快照"的历史层，可见性零变化。这样即使
    // watermark 被长事务短暂钉死，删除时间已落定的历史层也能被持续回收，版本链长度
    // 有界（≈ 自 watermark 以来仍存活的层数，而非登记以来全部写入层数）。
    // 【P1】未删净（链上仍有 delete_ts > watermark 的已提交删除层）的条目放入
    // retry_pending_，下次 GC 优先重试（ GarbageCollection 的候选重试语义：
    // 候选保留在队列中，直至 prune_version_chain 返回"链已清理干净"才移除）。
    void gc_retired_versions() {
        bool expected = false;
        if (!gc_running_.compare_exchange_strong(expected, true)) return;
        struct GcFlagGuard {
            std::atomic<bool>* f;
            ~GcFlagGuard() { f->store(false); }
        } flag_guard{&gc_running_};

        // watermark：无活跃事务（INVALID_TS）时视为无穷大，可回收全部退役批次
        timestamp_t watermark = get_min_active_start_ts();
        if (watermark == INVALID_TS) {
            watermark = std::numeric_limits<timestamp_t>::max();
        }

        // 取出待处理的 rid（只持队列锁，不嵌套分片锁）。
        // 【单次回收上限】watermark 长期钉死时退役队列会积累数十万条目；若一次
        // 全部回收，触发本次 GC 的连接会长时间卡在链截断上 → 该连接 EXEC_BATCH
        // 60s 超时。按批限量（对齐 kRetiredTupleGcBatchLimit=4096 的节流
        // 语义），剩余条目留待后续 commit 继续回收，单次 GC 开销有限。
        constexpr size_t kMaxRidsPerGc = 2048;
        std::vector<std::pair<std::string, Rid>> ready;
        {
            std::lock_guard<std::mutex> lock(retired_latch_);
            size_t total = 0;
            // 先处理上一轮未删净的重试条目（watermark 可能已推进，现在可回收）
            while (!retry_pending_.empty() && total < kMaxRidsPerGc) {
                auto entry = std::move(retry_pending_.back());
                retry_pending_.pop_back();
                retired_seen_.erase(entry);   // 出队即退出去重集（处理失败会重新登记）
                ready.push_back(std::move(entry));
                ++total;
            }
            auto it = retired_versions_.begin();
            while (it != retired_versions_.end()) {
                auto& bucket = it->second;
                while (!bucket.empty() && total < kMaxRidsPerGc) {
                    auto entry = std::move(bucket.back());
                    bucket.pop_back();
                    retired_seen_.erase(entry);   // 出队即退出去重集（处理失败会重新登记）
                    ready.push_back(std::move(entry));
                    ++total;
                }
                if (bucket.empty()) {
                    it = retired_versions_.erase(it);
                } else {
                    ++it;  // 本批次预算耗尽，其余条目留待下次
                }
                if (total >= kMaxRidsPerGc) break;
            }
        }

        std::vector<std::pair<std::string, Rid>> retry;
        for (const auto& entry : ready) {
            if (!gc_one_rid(entry.first, entry.second, watermark)) {
                retry.push_back(entry);
            }
        }
        if (!retry.empty()) {
            std::lock_guard<std::mutex> lock(retired_latch_);
            for (const auto& entry : retry) {
                retired_seen_.insert(entry);   // 重试条目重新进入去重集，防并发入队重复
            }
            retry_pending_.insert(retry_pending_.end(), retry.begin(), retry.end());
        }
    }

    // 单 rid 版本链截断（复用 gc_versions 的 keep_from 逻辑，仅处理目标 rid）。
    // 返回 true：链已清理干净 / 剩余层无需再试（未提交层、最新存活层在被删除时
    // 会由删除事务重新登记退役）；返回 false：剩余链仍含"已提交删除但删除时间晚于
    // min_ts"的历史层，watermark 推进后仍可回收 → 调用方应重新入队重试。
    bool gc_one_rid(const std::string& tab_name, const Rid& rid, timestamp_t min_ts) {
        auto& shard = shards_[shard_for(tab_name, rid)];
        std::lock_guard<std::mutex> lock(shard.latch);
        auto tab_it = shard.store.find(tab_name);
        if (tab_it == shard.store.end()) return true;
        auto rid_it = tab_it->second.find(rid);
        if (rid_it == tab_it->second.end()) return true;
        auto& versions = rid_it->second;
        if (versions.empty()) {
            tab_it->second.erase(rid_it);
            return true;
        }

        // 【修复2+3】裁剪规则（ GarbageCollection / prune_version_chain_locked：
        // obsolete = begin_committed && end_committed && end_ts != INVALID && end_ts <= horizon，
        // 逐版本独立删除）：
        // 链上最新一层"存活"（delete_ts == INVALID，当前行身份，必须保留），
        // 其余为历史层（被后续 UPDATE/DELETE 覆盖，delete_ts 已提交）。
        // 历史层可删当且仅当 delete_ts <= min_ts：删除早于所有活跃事务快照，
        // 任意 start_ts >= min_ts 的读者都看不到它。delete_ts > min_ts 的历史层
        // 仍有活跃读者可见，必须保留。未提交层必须保留（写者可能仍在/将提交）。
        // 修复2（按删除时间戳判断）：旧逻辑要求"存活版本 create_ts < watermark"作基线，
        // 但热点行最新存活层总是比 watermark 新 → 永不满足 → 链长 = 累计写入无界增长；
        // 本规则只按删除时间戳判断，热点行历史层在删除早于水位后立即被回收，链长有界。
        // 修复3（逐层独立，不连带裁剪）：旧逻辑从链尾逆扫，遇到第一个"仍可见历史层"
        // 就 break 并把更旧层一并裁掉 —— 当更旧层的 delete_ts 同样 > 水位（存在更老的
        // 活跃读者，其快照先于该层的删除提交）时，该读者仍可见的版本被误删，沿链向下
        // 找不到任何 create_ts <= start_ts 的版本 → 点查返回 0 行（云端 warmup NewOrder
        // stock 点查"期望恰好 1 行"失败的根因）。修复为从链头向后扫描、逐层独立判断，
        // 不因更近层的可见性而误删更旧层。
        if (mvcc_debug_on() && (tab_name == "district" || tab_name == "stock")) {
            std::lock_guard<std::mutex> lg(g_md_log_mu);
            std::cerr << "[MD-GC] tab=" << tab_name << " rid=(" << rid.page_no << "," << rid.slot_no
                      << ") min_ts=" << min_ts << " in=[";
            for (size_t di = 0; di < versions.size(); ++di) {
                const auto& dv = versions[di];
                std::cerr << (di ? "," : "") << "{ct=" << dv.create_ts << ",dt=" << dv.delete_ts << "}";
            }
            std::cerr << "]" << std::endl;
        }
        int keep_from = (int)versions.size();  // 删除 [0, keep_from)
        for (int i = 0; i < (int)versions.size(); ++i) {
            const auto& ver = versions[i];
            if (ver.create_ts == INVALID_TS) { keep_from = i; break; }    // 未提交层：保留它及之后
            if (ver.delete_ts == INVALID_TS) { keep_from = i; break; }    // 最新存活层：保留它及之后
            if (ver.delete_ts > min_ts) { keep_from = i; break; }         // 活跃读者仍可见：保留它及之后
            // delete_ts <= min_ts：对所有活跃读者不可见，可删（继续向后检查更旧层）
        }
        if (keep_from > 0) {
            versions.erase(versions.begin(), versions.begin() + keep_from);
        }

        // 额外清理：整条链只有已提交删除的版本，且对所有活跃事务不可见 → 清空
        if (!versions.empty()) {
            bool all_deleted_and_invisible = true;
            for (auto& ver : versions) {
                if (ver.create_ts == INVALID_TS) { all_deleted_and_invisible = false; break; }
                if (ver.create_ts >= min_ts) { all_deleted_and_invisible = false; break; }
                if (ver.delete_ts == INVALID_TS) { all_deleted_and_invisible = false; break; }
                if (ver.delete_ts >= min_ts) { all_deleted_and_invisible = false; break; }
            }
            if (all_deleted_and_invisible) versions.clear();
        }
        if (versions.empty()) {
            tab_it->second.erase(rid_it);
            return true;
        }

        // 【整链擦除（ prune_version_chain_locked 单版本分支）】链只剩
        // 1 个"已提交、未被删除、创建时间早于水位"（对全部活跃快照可见）的存活版本：
        // 后续读写的可见性完全由物理行承担，版本链无保留价值 → 整链擦除并清理登记。
        // 旧代码缺此收尾：曾写过该行的每个 rid 都会在 version_store_ 永久残留一条
        // 单版本链，store 随写入行数线性增长；同时 mark_delete 对"空链"已有完整的
        // 占位重建路径（L577-594），擦除后与新写入行为完全一致，语义零变化。
        if (versions.size() == 1) {
            const auto& only = versions.front();
            if (only.create_ts != INVALID_TS && only.delete_ts == INVALID_TS &&
                only.deleted_by == INVALID_TXN_ID && only.create_ts <= min_ts) {
                if (mvcc_debug_on() && (tab_name == "district" || tab_name == "stock" ||
                                        tab_name == "warehouse" || tab_name == "customer")) {
                    std::lock_guard<std::mutex> lg(g_md_log_mu);
                    std::cerr << "[MD-GC-ERASE] tab=" << tab_name
                              << " rid=(" << rid.page_no << "," << rid.slot_no << ")"
                              << " min_ts=" << min_ts << " ct=" << only.create_ts << std::endl;
                }
                tab_it->second.erase(rid_it);
                // 同分片登记一并清理（键级登记由 sweep 收敛，本函数不触碰）
                auto di = shard.deleted_rids.find(tab_name);
                if (di != shard.deleted_rids.end()) {
                    di->second.erase(rid);
                    if (di->second.empty()) shard.deleted_rids.erase(di);
                }
                auto dri = shard.dirty_rids.find(tab_name);
                if (dri != shard.dirty_rids.end()) {
                    dri->second.erase(rid);
                    if (dri->second.empty()) shard.dirty_rids.erase(dri);
                }
                auto cci = shard.changed_col_rids.find(tab_name);
                if (cci != shard.changed_col_rids.end()) {
                    for (auto cmit = cci->second.begin(); cmit != cci->second.end(); ) {
                        cmit->second.erase(rid);
                        if (cmit->second.empty()) cmit = cci->second.erase(cmit);
                        else ++cmit;
                    }
                    if (cci->second.empty()) shard.changed_col_rids.erase(cci);
                }
                return true;
            }
        }

        // 剩余链若仍含"已提交删除"的历史层（create_ts/delete_ts 均已落定，但删除
        // 时间晚于 min_ts，watermark 推进后仍可回收）→ 返回 false 由调用方重试。
        // 只剩"未提交层 / 最新存活层"时无需重试：它们被删除时，删除事务的 commit
        // 会重新把该 rid 登记退役，届时自然进入 GC 处理。
        for (const auto& ver : versions) {
            if (ver.create_ts != INVALID_TS && ver.delete_ts != INVALID_TS) {
                return false;
            }
        }
        return true;
    }

    // ========== 未稳定登记集合的水位化收敛（Part 1，修复 A）==========
    // dirty_rids_/deleted_rids_ 的惰性剪枝只发生在"某次扫描恰好访问该行"时：
    // 冷行更新后若再不被任何查询访问，其登记永不收敛 → 集合膨胀到全表近期写入行数，
    // 使每次点查的补充扫描退化为 O(全表脏行)（云端 500 万行 stock 下的规模化瓶颈）。
    // 本函数在 commit 路径按 watermark 批量剔除"已稳定"（settled）的登记：
    // settle 判据与惰性剪枝逐字节一致（chain_all_settled_before），已稳定的行对
    // 任意活跃快照不可见，因此剔除不影响任何可见结果（保守正确）。
    // 预算制（kSweepBudgetPerCall）限制单次开销；watermark 单调不减，未前进时
    // 无新增可收割行，函数内部门控跳过。全部处理完才推进 last_sweep_watermark_，
    // 预算耗尽时下个 commit 继续（ceil(脏行/预算) 次内收敛）。
    // force=true（P3 后台 GC 线程）：绕过"watermark 未前进"门控。重试风暴期间
    // watermark 被长事务钉死、又无提交推进时，abort 清理过的失效登记（链上未提交
    // 标记已被移除 → chain_all_settled 判据成立）同样可安全剔除——settle 判据本身
    // 已保守（只在链完全稳定时剔除），强制只消除"无人跑 sweep"的停摆窗口，不引入
    // 错误剔除。预算制保证每次强制运行开销有界。
    // 返回 true = 本轮预算未耗尽（已完整收敛）；false = 预算耗尽，仍有残留待下轮
    // （P3 后台维护线程据此接力继续收敛）。
    bool sweep_unsettled_sets(timestamp_t watermark, size_t budget, bool force = false) {
        if (watermark == INVALID_TS) return true;   // 无活跃事务：保守跳过（与惰性剪枝一致）
        if (budget == 0) return true;
        if (!force) {
            timestamp_t last = last_sweep_watermark_.load(std::memory_order_acquire);
            if (watermark <= last) return true;     // watermark 未前进，无新增可收割行
        }
        bool expected = false;
        if (!sweep_running_.compare_exchange_strong(expected, true)) return true;  // 防重入
        struct SweepFlagGuard {
            std::atomic<bool>* f;
            ~SweepFlagGuard() { f->store(false); }
        } flag_guard{&sweep_running_};

        size_t visited = 0;
        bool budget_exhausted = false;
        for (auto& shard : shards_) {
            if (budget_exhausted) break;
            std::lock_guard<std::mutex> lock(shard.latch);

            // --- dirty_rids：剔除链为空或已稳定的行 ---
            for (auto dit = shard.dirty_rids.begin(); dit != shard.dirty_rids.end(); ) {
                auto it = shard.store.find(dit->first);
                auto& dirty_set = dit->second;
                for (auto rit = dirty_set.begin(); rit != dirty_set.end(); ) {
                    if (visited >= budget) { budget_exhausted = true; break; }
                    ++visited;  // 预算按"行"计（与惰性剪枝一致：一行一次 settle 判定）
                    const Rid& rid = *rit;
                    if (it == shard.store.end()) { rit = dirty_set.erase(rit); continue; }
                    auto rid_it = it->second.find(rid);
                    if (rid_it == it->second.end() || rid_it->second.empty()) {
                        rit = dirty_set.erase(rit);  // 版本链已被清理
                        continue;
                    }
                    if (chain_all_settled_before(rid_it->second, watermark)) {
                        rit = dirty_set.erase(rit);  // 已稳定：对所有活跃快照不可见
                        continue;
                    }
                    ++rit;
                }
                if (budget_exhausted) break;
                if (dirty_set.empty()) dit = shard.dirty_rids.erase(dit);
                else ++dit;
            }
            if (budget_exhausted) break;

            // --- deleted_rids：剔除链为空或删除已稳定（水位前提交）的行 ---
            for (auto det = shard.deleted_rids.begin(); det != shard.deleted_rids.end(); ) {
                auto it = shard.store.find(det->first);
                auto& del_set = det->second;
                for (auto rit = del_set.begin(); rit != del_set.end(); ) {
                    if (visited >= budget) { budget_exhausted = true; break; }
                    ++visited;
                    const Rid& rid = *rit;
                    if (it == shard.store.end()) { rit = del_set.erase(rit); continue; }
                    auto rid_it = it->second.find(rid);
                    if (rid_it == it->second.end() || rid_it->second.empty()) {
                        rit = del_set.erase(rit);  // 版本链已被清理
                        continue;
                    }
                    if (chain_all_settled_before(rid_it->second, watermark)) {
                        rit = del_set.erase(rit);  // 删除已在水位前提交，对所有活跃快照不可见
                        continue;
                    }
                    ++rit;
                }
                if (budget_exhausted) break;
                if (del_set.empty()) det = shard.deleted_rids.erase(det);
                else ++det;
            }
            if (budget_exhausted) break;

            // --- changed_col_rids：剔除链为空或已稳定的行（按键级登记同预算收敛）---
            for (auto ctit = shard.changed_col_rids.begin(); ctit != shard.changed_col_rids.end(); ) {
                auto it = shard.store.find(ctit->first);
                auto& col_map = ctit->second;
                for (auto cmit = col_map.begin(); cmit != col_map.end(); ) {
                    auto& rset = cmit->second;
                    for (auto rit = rset.begin(); rit != rset.end(); ) {
                        if (visited >= budget) { budget_exhausted = true; break; }
                        ++visited;
                        const Rid& rid = *rit;
                        if (it == shard.store.end()) { rit = rset.erase(rit); continue; }
                        auto rid_it = it->second.find(rid);
                        if (rid_it == it->second.end() || rid_it->second.empty()) {
                            rit = rset.erase(rit);  // 版本链已被清理
                            continue;
                        }
                        if (chain_all_settled_before(rid_it->second, watermark)) {
                            rit = rset.erase(rit);  // 已稳定：对所有活跃快照不可见
                            continue;
                        }
                        ++rit;
                    }
                    if (budget_exhausted) break;
                    if (rset.empty()) cmit = col_map.erase(cmit);
                    else ++cmit;
                }
                if (budget_exhausted) break;
                if (col_map.empty()) ctit = shard.changed_col_rids.erase(ctit);
                else ++ctit;
            }
            if (budget_exhausted) break;

            // --- deleted_key_rids：剔除链为空/已稳定的登记（键分片 → 版本链分片）---
            for (auto kit = shard.deleted_key_rids.begin(); kit != shard.deleted_key_rids.end(); ) {
                auto& key_map = kit->second;
                for (auto bit = key_map.begin(); bit != key_map.end(); ) {
                    auto& rset = bit->second;
                    for (auto rit = rset.begin(); rit != rset.end(); ) {
                        if (visited >= budget) { budget_exhausted = true; break; }
                        ++visited;
                        const Rid& rid = *rit;
                        if (key_entry_stale_locked(shard.latch, kit->first, rid, watermark)) {
                            rit = rset.erase(rit);
                            continue;
                        }
                        ++rit;
                    }
                    if (budget_exhausted) break;
                    if (rset.empty()) bit = key_map.erase(bit);
                    else ++bit;
                }
                if (budget_exhausted) break;
                if (key_map.empty()) kit = shard.deleted_key_rids.erase(kit);
                else ++kit;
            }
            if (budget_exhausted) break;

            // --- moved_key_rids：同上 ---
            for (auto kit = shard.moved_key_rids.begin(); kit != shard.moved_key_rids.end(); ) {
                auto& key_map = kit->second;
                for (auto bit = key_map.begin(); bit != key_map.end(); ) {
                    auto& rset = bit->second;
                    for (auto rit = rset.begin(); rit != rset.end(); ) {
                        if (visited >= budget) { budget_exhausted = true; break; }
                        ++visited;
                        const Rid& rid = *rit;
                        if (key_entry_stale_locked(shard.latch, kit->first, rid, watermark)) {
                            rit = rset.erase(rit);
                            continue;
                        }
                        ++rit;
                    }
                    if (budget_exhausted) break;
                    if (rset.empty()) bit = key_map.erase(bit);
                    else ++bit;
                }
                if (budget_exhausted) break;
                if (key_map.empty()) kit = shard.moved_key_rids.erase(kit);
                else ++kit;
            }
        }

        // 返回 true = 本轮预算未耗尽（已完整收敛）；false = 预算耗尽，仍有残留待下轮
        // 全部处理完（预算未耗尽）才推进水位标记；否则下轮继续收割
        if (!budget_exhausted) {
            last_sweep_watermark_.store(watermark, std::memory_order_release);
            return true;
        }
        return false;
    }

    // ========== 未稳定登记集合快速检查（Part 2，修复 A）==========
    // 仅查"空/非空"不遍历内容（O(64 分片锁)）；登记集合由 sweep_unsettled_sets 收敛。
    // 返回 false ⇒ 本表当前无任何未稳定版本链 ⇒ 不存在"被并发删除/改键但对活跃快照
    // 仍可见"的行 ⇒ 对任意活跃快照，索引条目即为该键的全部可见行 ⇒ all_eq 点查可
    // 跳过补充扫描（索引 O(log n) + 逐候选 get_mvcc_record 可见性判定）。
    bool table_has_unsettled_entries(const std::string& tab_name) {
        for (auto& shard : shards_) {
            std::lock_guard<std::mutex> lock(shard.latch);
            auto dit = shard.dirty_rids.find(tab_name);
            if (dit != shard.dirty_rids.end() && !dit->second.empty()) return true;
            auto det = shard.deleted_rids.find(tab_name);
            if (det != shard.deleted_rids.end() && !det->second.empty()) return true;
            auto cct = shard.changed_col_rids.find(tab_name);
            if (cct != shard.changed_col_rids.end()) {
                for (const auto& [col, rset] : cct->second) {
                    if (!rset.empty()) return true;
                }
            }
        }
        return false;
    }

    // 上次 sweep 完成时的 watermark（供调用方/日志观测）
    timestamp_t last_sweep_watermark() const {
        return last_sweep_watermark_.load(std::memory_order_acquire);
    }

    // ABORT: 撤销事务的所有版本修改，使用反向索引快速定位
    // B3-1：先取出反向索引（独立锁），再逐个 (表,rid) 路由分片锁处理。
    void abort_versions(txn_id_t txn_id) {
        std::vector<std::pair<std::string, Rid>> my_versions;
        {
            std::lock_guard<std::mutex> tl(txn_versions_latch_);
            auto txn_it = txn_versions_.find(txn_id);
            if (txn_it != txn_versions_.end()) {
                my_versions = std::move(txn_it->second);
                txn_versions_.erase(txn_it);
            }
        }

        if (my_versions.empty()) {
            // 无反向索引登记 ⟺ 本事务未产生任何 MVCC 写（所有写路径都无条件登记
            // txn_versions_）。此时无需清理任何版本链，直接返回。【性能关键】排名期
            // "写意向冲突"在批执行前即 abort（未创建任何版本），旧实现回退到全量
            // 遍历 64 分片（O(全库版本链) 的 remove_if），每次冲突 abort 都付出全库
            // 扫描代价 —— 这是 abort 热点（gprof 8.8s / 32% CPU）的最大单一来源。
            // 对齐：空写集 abort 不做任何版本处理。
            return;
        }

        // 按 (分片, 表, rid) 排序：分片组连续 → 每个分片只加锁一次；组内相邻去重
        // （同一 (表,rid) 可能被重复登记，如 INSERT+DELETE 同行的组合写集）。
        // TPC-C 写集高度集中（district/stock 单页热点 → 同一分片），锁获取次数从
        // O(写集) 降到 O(触及分片数)，显著缓解热点分片锁争用。
        std::sort(my_versions.begin(), my_versions.end(),
                  [this](const std::pair<std::string, Rid>& a,
                         const std::pair<std::string, Rid>& b) {
                      const size_t sa = shard_for(a.first, a.second);
                      const size_t sb = shard_for(b.first, b.second);
                      if (sa != sb) return sa < sb;
                      return a < b;
                  });

        for (size_t i = 0; i < my_versions.size();) {
            const size_t sidx = shard_for(my_versions[i].first, my_versions[i].second);
            auto& shard = shards_[sidx];
            std::lock_guard<std::mutex> lock(shard.latch);
            std::pair<std::string, Rid>* prev = nullptr;
            do {
                auto& entry = my_versions[i];
                // 去重：重复登记只处理一次（组内按完整键有序，重复项相邻）
                if (prev == nullptr || !(*prev == entry)) {
                    prev = &entry;
                    const auto& [tab_name, rid] = entry;
                    auto tab_it = shard.store.find(tab_name);
                    if (tab_it != shard.store.end()) {
                        auto rid_it = tab_it->second.find(rid);
                        if (rid_it != tab_it->second.end()) {
                            auto& versions = rid_it->second;
                            if (!versions.empty()) {
                                // 单趟：擦除本事务创建且未提交的版本 + 撤销本事务的
                                // 删除标记。对齐（a2a07）的 abort 语义：立即
                                // 撤销未提交效果、不留"幽灵层"，保证 chain_all_settled_
                                // before 不被未提交层长期阻塞（否则补漏登记永不收敛）。
                                versions.erase(
                                    std::remove_if(versions.begin(), versions.end(),
                                        [txn_id](RecordVersion& v) {
                                            if (v.created_by == txn_id) return true;
                                            if (v.deleted_by == txn_id) {
                                                v.deleted_by = INVALID_TXN_ID;
                                                v.delete_ts = INVALID_TS;
                                            }
                                            return false;
                                        }),
                                    versions.end());
                                if (versions.empty()) {
                                    tab_it->second.erase(rid_it);  // 空链从 store 移除
                                }
                            }
                        }
                    }
                    // 方案 A：释放本事务对该 rid 的写所有权。调用方保证本函数在 abort
                    // 的物理回滚（write_set 逆序 undo）完成之后执行 —— 此后并发写者
                    // 才被允许进入，不会与 abort 回滚交织。版本链可能已被清理，但
                    // 所有权必须独立释放，否则后续写者被永久误拦。
                    {
                        auto wo_tab_it = shard.write_owners.find(tab_name);
                        if (wo_tab_it != shard.write_owners.end()) {
                            auto wo_rid_it = wo_tab_it->second.find(rid);
                            if (wo_rid_it != wo_tab_it->second.end() && wo_rid_it->second == txn_id) {
                                wo_tab_it->second.erase(wo_rid_it);
                                if (wo_tab_it->second.empty()) shard.write_owners.erase(wo_tab_it);
                            }
                        }
                    }
                }
                ++i;
            } while (i < my_versions.size() &&
                     shard_for(my_versions[i].first, my_versions[i].second) == sidx);
        }
    }

    // ========== 可见性判断 ==========

    /**
     * 获取对事务T可见的记录版本
     * 返回: 0=无版本链(从物理文件读), 1=可见(数据在out_record中), -1=不可见
     */
    int get_visible_version(const std::string& tab_name, const Rid& rid,
                           txn_id_t txn_id, timestamp_t start_ts,
                           const std::set<txn_id_t>& active_at_begin,
                           std::unique_ptr<RmRecord>& out_record) {
        auto& shard = shards_[shard_for(tab_name, rid)];
        std::lock_guard<std::mutex> lock(shard.latch);
        auto it = shard.store.find(tab_name);
        if (it == shard.store.end()) {
            return 0;
        }
        auto rid_it = it->second.find(rid);
        if (rid_it == it->second.end()) {
            return 0;
        }
        auto& versions = rid_it->second;
        if (versions.empty()) {
            // ---- 调试日志：district 点查遇到空版本链（RMDB_MVCC_DEBUG=1 启用）----
            if (mvcc_debug_on() && tab_name == "district") {
                std::lock_guard<std::mutex> lg(g_md_log_mu);
                std::cerr << "[VIS-DIST] txn=" << txn_id << " start=" << start_ts
                          << " rid=(" << rid.page_no << "," << rid.slot_no << ")"
                          << " vis=0(EMPTY-CHAIN) chain_size=0" << std::endl;
            }
            return 0;
        }
        int vis = compute_visible_nolock(versions, txn_id, start_ts, active_at_begin, out_record);
        // ---- 调试日志：district/stock 点查对非空版本链判为不可见（RMDB_MVCC_DEBUG=1 启用）----
        if (mvcc_debug_on() && vis == -1 && (tab_name == "district" || tab_name == "stock")) {
            std::lock_guard<std::mutex> lg(g_md_log_mu);
            std::cerr << "[VIS-INVIS] txn=" << txn_id << " start=" << start_ts
                      << " tab=" << tab_name << " rid=(" << rid.page_no << "," << rid.slot_no << ")"
                      << " chain=[";
            for (size_t di = 0; di < versions.size(); ++di) {
                const auto& dv = versions[di];
                std::cerr << (di ? "," : "")
                          << "{cb=" << dv.created_by << ",ct=" << dv.create_ts
                          << ",db=" << dv.deleted_by << ",dt=" << dv.delete_ts << "}";
            }
            std::cerr << "]" << std::endl;
        }
        // ---- 调试日志：district 点查结果 + 可见值 d_next_o_id（RMDB_MVCC_DEBUG=1 启用）----
        if (mvcc_debug_on() && tab_name == "district") {
            std::lock_guard<std::mutex> lg(g_md_log_mu);
            int dv = -1;
            if (vis == 1 && out_record != nullptr) memcpy(&dv, out_record->data + 97, 4);
            std::cerr << "[VIS-DIST] txn=" << txn_id << " start=" << start_ts
                      << " rid=(" << rid.page_no << "," << rid.slot_no << ")"
                      << " vis=" << vis << " d_next=" << dv
                      << " chain_size=" << versions.size() << std::endl;
        }
        return vis;
    }

    // 本表当前是否存在任何版本链（未清理的写入/删除）。用于索引聚合执行器的
    // 快速路径：无版本链时所有索引条目对任意快照都等于物理最新数据，
    // 可直接按索引键计数/取极值，省去逐条目可见性判定与堆记录读取。
    bool table_has_version_chains(const std::string& tab_name) {
        for (auto& shard : shards_) {
            std::lock_guard<std::mutex> lock(shard.latch);
            auto it = shard.store.find(tab_name);
            if (it != shard.store.end() && !it->second.empty()) return true;
        }
        return false;
    }

    /**
     * 收集本表"索引/物理上已不存在但对当前事务快照仍可见"的记录。
     * 用于补充 SeqScan / IndexScan / 索引聚合执行器：当其他事务删除并提交了某记录，
     * 物理 slot 已释放（或索引条目已摘除），但当前事务（旧快照）按 MVCC 规则仍应
     * 看到该记录。
     *
     * @param is_present 回调：判断某 rid 是否已由调用方的主扫描覆盖。
     *        物理扫描（SeqScan）传入"物理存在"（fh_->is_record），因为其主扫描覆盖
     *        所有物理存在的行；索引流扫描（IndexScan / 索引聚合执行器）必须传入
     *        "索引流已访问过该 rid"的集合判据——删除执行存在 delete_entry（摘索引）
     *        到 delete_record（物理删除）之间的窗口，物理存在性无法代表索引流覆盖，
     *        按物理存在性过滤会漏读窗口内本快照可见的行，同时无法防止"索引流已见、
     *        物理后删"造成的重复计数。
     */
    std::vector<std::pair<Rid, RmRecord>> get_visible_absent_records(
            const std::string& tab_name, txn_id_t txn_id,
            timestamp_t start_ts, const std::set<txn_id_t>& active_at_begin,
            const std::function<bool(const Rid&)>& is_present,
            const std::function<bool(const char*)>& rec_matcher = {}) {
        // 水位：删除已在水位前提交的记录，对所有活跃事务都不可见（compute_visible 必返回 -1），
        // 无需再做 is_present() 缓冲池访问，直接跳过。避免 deleted_rids_ 积压时的 O(全量) 开销。
        timestamp_t watermark = get_min_active_start_ts();

        // 第一阶段：逐分片持锁只做版本链计算，收集候选 (rid, 可见旧版本)。
        // 注意：is_present 回调会锁 RmFileHandle::latch_，绝不能在持分片锁时调用——
        // 否则与 InsertExecutor 的 slot 复用检查（RM.latch_ → version_shard_latch）形成反向锁序死锁。
        std::vector<std::pair<Rid, RmRecord>> candidates;
        for (auto& shard : shards_) {
            std::lock_guard<std::mutex> lock(shard.latch);
            auto di = shard.deleted_rids.find(tab_name);
            if (di == shard.deleted_rids.end()) continue;  // 本分片无该表删除，跳过
            auto it = shard.store.find(tab_name);
            if (it == shard.store.end()) continue;
            auto& del_set = di->second;
            for (auto rit = del_set.begin(); rit != del_set.end(); ) {
                const Rid& rid = *rit;
                auto rid_it = it->second.find(rid);
                if (rid_it == it->second.end() || rid_it->second.empty()) {
                    rit = del_set.erase(rit);  // 版本链已清理，删除标记不再需要
                    continue;
                }
                auto& versions = rid_it->second;
                // 剪枝+惰性删除：删除已在水位前提交的行对所有活跃事务不可见（compute_visible 必返回 -1），
                // 未来对所有事务也不可见，可安全从 del_set 移除（省去后续 is_present I/O 及遍历）。
                if (watermark != INVALID_TS && chain_all_settled_before(versions, watermark)) {
                    rit = del_set.erase(rit);
                    continue;
                }
                ++rit;
                std::unique_ptr<RmRecord> rec;
                int vis = compute_visible_nolock(versions, txn_id, start_ts, active_at_begin, rec);
                if (vis == 1 && rec != nullptr) {
                    // 谓词过滤（做 I/O 前）：MVCC 可见版本不满足查询谓词的行，
                    // 调用方本就会丢弃，这里提前跳过，避免对整表 dirty/deleted 行做无谓 I/O。
                    if (rec_matcher && !rec_matcher(rec->data)) continue;
                    candidates.emplace_back(rid, *rec);
                }
            }
            if (del_set.empty()) shard.deleted_rids.erase(di);
        }

        // 第二阶段：锁外过滤物理已存在的 rid（普通扫描已处理它们）。
        std::vector<std::pair<Rid, RmRecord>> result;
        for (auto& pr : candidates) {
            if (is_present(pr.first)) continue;  // 物理存在，普通扫描已处理
            result.emplace_back(pr.first, std::move(pr.second));
        }
        return result;
    }

    /**
     * 收集本表中"物理存在但 MVCC 可见版本与物理数据不同"的记录（索引键被并发 UPDATE 修改）。
     * 用于补充 IndexScan：当并发事务 UPDATE 修改了索引键字段但未提交时，
     * 旧索引条目已被移除（新索引条目已插入），索引扫描无法通过旧键定位到该记录。
     * 此函数返回的是 MVCC 可见的旧版本数据，调用方需过滤谓词并归并到结果集中。
     *
     * 【快照索引历史（评估结论）】无需独立的 SnapshotIndexHistoryStore：版本链本身已保存
     * 每行的全量版本记录（含每次键值），链尾版本（提交或未提交）的键恒等于索引中该 rid
     * 的当前键（UpdateExecutor 保证 create_version 先于 delete_entry 的维护顺序）。
     * 因此调用方传入 key_differs 后，可在持分片锁时直接比较"可见版本键 vs 链尾版本键"：
     *   键相同 → 该行仍可经索引按可见键定位，索引流会覆盖它 → 无需补充（跳过）；
     *   键不同 → 行已从索引的可见键位置消失 → 必须补充（且无需再读物理记录做 memcmp）。
     * 这把补充扫描从 O(近期更新行 × 物理读) 降到 O(键真正移动的行)（TPC-C 下 district/stock
     * 更新不改键 → 补充集 ≈ 空），同时消除 phase-2 的逐行 get_physical I/O。
     * 链尾为删除标记时不做键比较（删除窗口内行可能已从索引摘除但物理未删，由 absent 路径
     * 与 is_present 配合判定），避免引入 memcmp 也覆盖不到的漏读窗口。
     *
     * @param is_present 回调：判断某 rid 是否物理存在
     * @param get_physical 回调：获取某 rid 的物理记录数据（key_differs 为空时的兼容回退，
     *                     用于比较是否与 MVCC 版本不同）
     * @param rec_matcher 谓词匹配器：仅让命中本次扫描谓词的 MVCC 可见版本进入候选
     * @param key_differs 键比较器：比较"可见版本记录"与"链尾版本记录"的索引键字节，
     *                    返回 true = 键不同（需补充）。为空时走旧的物理读 + memcmp 路径。
     */
    std::vector<std::pair<Rid, RmRecord>> get_visible_updated_records(
            const std::string& tab_name, txn_id_t txn_id,
            timestamp_t start_ts, const std::set<txn_id_t>& active_at_begin,
            const std::function<bool(const Rid&)>& is_present,
            const std::function<std::unique_ptr<RmRecord>(const Rid&)>& get_physical,
            const std::function<bool(const char*)>& rec_matcher = {},
            const std::function<bool(const char*, const char*)>& key_differs = {}) {
        // 水位：所有活跃事务中最小的 start_ts。版本链完全稳定在水位之前的行，
        // 对所有活跃事务的可见结果都等于物理最新数据，无需补充扫描。
        timestamp_t watermark = get_min_active_start_ts();

        // 第一阶段：逐分片持锁收集候选 rid 及其 MVCC 可见版本。
        // 不在锁内做 I/O，避免持锁时间过长。
        std::vector<std::pair<Rid, RmRecord>> candidates;
        for (auto& shard : shards_) {
            std::lock_guard<std::mutex> lock(shard.latch);
            auto dit = shard.dirty_rids.find(tab_name);
            if (dit == shard.dirty_rids.end()) continue;  // 本分片无该表近期写入，跳过
            auto it = shard.store.find(tab_name);
            if (it == shard.store.end()) continue;

            // 只遍历"脏行"集合（近期被写入的 rid），而非整表 version_store_。
            // 遍历中对已完全稳定的行做惰性删除，使集合规模收敛到真正活跃的行。
            auto& dirty_set = dit->second;
            for (auto rit = dirty_set.begin(); rit != dirty_set.end(); ) {
                const Rid& rid = *rit;
                auto rid_it = it->second.find(rid);
                if (rid_it == it->second.end() || rid_it->second.empty()) {
                    // 版本链已被清理（GC/abort），该行不再脏
                    rit = dirty_set.erase(rit);
                    continue;
                }
                auto& versions = rid_it->second;
                // 完全稳定的行：对所有活跃事务可见结果一致，无需补充扫描，且未来也不会再脏 → 删除
                if (watermark != INVALID_TS && chain_all_settled_before(versions, watermark)) {
                    rit = dirty_set.erase(rit);
                    continue;
                }
                ++rit;
                // is_present 会锁 RmFileHandle::latch_，不能在持分片锁时调用
                // （与 InsertExecutor slot 复用检查形成反向锁序死锁），移到第二阶段锁外做。
                std::unique_ptr<RmRecord> mvcc_rec;
                int vis = compute_visible_nolock(versions, txn_id, start_ts, active_at_begin, mvcc_rec);
                if (vis != 1 || mvcc_rec == nullptr) continue;
                // 谓词过滤（做 phase-2 I/O 前）：MVCC 可见版本不满足查询谓词的行会被调用方丢弃，
                // 这里提前跳过。对热点更新表（如 stock，索引列从不改）的点查，
                // 这把补充扫描代价从 O(全表 dirty 行) 降到 O(匹配谓词的行)≈O(1)，
                // 消除"每次点查都对全部近期更新行做 get_physical I/O"的规模化瓶颈。
                if (rec_matcher && !rec_matcher(mvcc_rec->data)) continue;
                // 快照索引历史：比较可见版本键 vs 链尾版本键（持分片锁、无 I/O）。
                // 键相同 → 该 rid 仍可经索引按可见键定位，索引流会覆盖它，无需补充。
                // 链尾为删除标记时跳过此优化（该行可能已被从索引摘除但物理未删，
                // 交给 absent 路径与 phase-2 的 is_present 判定），避免漏读窗口。
                if (key_differs && !versions.empty()) {
                    const auto& latest = versions.back();
                    if (latest.deleted_by == INVALID_TXN_ID &&
                        !key_differs(mvcc_rec->data, latest.data.data)) {
                        continue;
                    }
                }
                candidates.emplace_back(rid, *mvcc_rec);
            }
            if (dirty_set.empty()) shard.dirty_rids.erase(dit);
        }

        // 第二阶段：在释放分片锁后，过滤物理已删除的 rid（由 absent 路径负责）。
        // key_differs 提供时键比较已在 phase-1 完成，无需再读物理记录做 memcmp。
        std::vector<std::pair<Rid, RmRecord>> result;
        for (auto& [rid, mvcc_rec] : candidates) {
            if (!is_present(rid)) continue;  // 物理缺失（被删）由 absent 路径负责
            if (key_differs) {
                result.emplace_back(rid, std::move(mvcc_rec));
            } else {
                // 兼容回退：物理读 + 全记录 memcmp（与历史版本行为一致）
                auto phys_rec = get_physical(rid);
                if (phys_rec == nullptr) continue;
                if (mvcc_rec.size != phys_rec->size ||
                    memcmp(mvcc_rec.data, phys_rec->data, mvcc_rec.size) != 0) {
                    result.emplace_back(rid, std::move(mvcc_rec));
                }
            }
        }
        return result;
    }

    /**
     * 按键级精确补漏（ visible_index_records 的 fallback）：收集本表
     * "本次扫描谓词引用的索引列"发生过未稳定变化的记录中，MVCC 可见版本与
     * 链尾版本键不同（索引键被并发 UPDATE 移动）的记录。
     *
     * 【为什么按键】补漏只为"索引流漏掉的行"服务：行在索引中的位置只由索引列
     * 决定。并发 UPDATE 若改了某个索引列，行从旧键位置消失（旧键条目被摘除），
     * 按旧键扫描就漏掉它 —— 需要补。若改的是非索引列（TPC-C 的 stock/district/
     * warehouse/customer 更新只改 w_ytd/d_next_o_id/s_quantity 等非索引列），
     * 行在索引中位置不变，索引流按原键仍能定位并还原快照版本，补漏对它
     * 永不产出结果。因此只需检查"条件列"（与 index_col_names_ 求交）的变化行，
     * 复杂度 O(与查询条件列相关的变化行)，消除 O(全表脏行) 遍历
     * （云端 Payment EXEC_BATCH 60s 超时的直接成因）。
     *
     * 【与 dirty_rids_ 的关系】dirty_rids_ 是"整行粒度 + 键变化才登记"的粗粒度
     * 集合，get_visible_updated_records 遍历它（键变化行数多时仍会退化）。
     * 本函数只遍历 query_col_names 命中的 changed_col_rids_[tab][col] 集合，
     * 集合内容 = "该列发生变化的行"，比 dirty_rids_ 更小且与查询相关。
     *
     * @param query_col_names 本次扫描谓词引用的索引列名（已与 index_col_names_ 求交）
     * @param key_differs 键比较器：比较"可见版本记录"与"链尾版本记录"的索引键字节
     *                    返回 true = 键不同（需补充）。调用方必须提供。
     */
    std::vector<std::pair<Rid, RmRecord>> get_visible_changed_key_records(
            const std::string& tab_name, txn_id_t txn_id,
            timestamp_t start_ts, const std::set<txn_id_t>& active_at_begin,
            const std::vector<std::string>& query_col_names,
            const std::function<bool(const Rid&)>& is_present,
            const std::function<bool(const char*)>& rec_matcher = {},
            const std::function<bool(const char*, const char*)>& key_differs = {}) {
        timestamp_t watermark = get_min_active_start_ts();

        // 第一阶段：逐分片持锁，只遍历"查询条件列"对应的变化行集合。
        // 不持锁做 I/O（is_present 会锁 RmFileHandle::latch_，锁序安全同其余补漏路径）。
        std::vector<std::pair<Rid, RmRecord>> candidates;
        // 去重：同一 rid 可能因多个列变化被登记多次（如 UPDATE 同时改多个索引列）
        std::set<Rid, RidCompare> seen;
        for (auto& shard : shards_) {
            std::lock_guard<std::mutex> lock(shard.latch);
            auto cit = shard.changed_col_rids.find(tab_name);
            if (cit == shard.changed_col_rids.end()) continue;
            auto sit = shard.store.find(tab_name);
            if (sit == shard.store.end()) continue;
            auto& col_map = cit->second;
            for (const auto& col_name : query_col_names) {
                auto ck = col_map.find(col_name);
                if (ck == col_map.end()) continue;
                auto& rset = ck->second;
                for (auto rit = rset.begin(); rit != rset.end(); ) {
                    const Rid& rid = *rit;
                    auto rid_it = sit->second.find(rid);
                    if (rid_it == sit->second.end() || rid_it->second.empty()) {
                        rit = rset.erase(rit);  // 版本链已被清理，登记失效
                        continue;
                    }
                    auto& versions = rid_it->second;
                    // 完全稳定的行：对所有活跃事务可见结果一致，无需补漏，且未来
                    // 也不会再脏 → 惰性删除（与 dirty/deleted 集合的惰性剪枝一致）
                    if (watermark != INVALID_TS && chain_all_settled_before(versions, watermark)) {
                        rit = rset.erase(rit);
                        continue;
                    }
                    ++rit;
                    if (!seen.insert(rid).second) continue;  // 已处理过（另一列也登记了它）
                    std::unique_ptr<RmRecord> mvcc_rec;
                    int vis = compute_visible_nolock(versions, txn_id, start_ts, active_at_begin, mvcc_rec);
                    if (vis != 1 || mvcc_rec == nullptr) continue;
                    // 谓词过滤（做 I/O 前）：与 get_visible_updated_records 一致
                    if (rec_matcher && !rec_matcher(mvcc_rec->data)) continue;
                    // 快照索引历史：键相同 → 该 rid 仍可经索引按可见键定位，无需补充。
                    // 链尾为删除标记时跳过此优化（交给 absent 路径与 is_present 判定）。
                    if (key_differs && !versions.empty()) {
                        const auto& latest = versions.back();
                        if (latest.deleted_by == INVALID_TXN_ID &&
                            !key_differs(mvcc_rec->data, latest.data.data)) {
                            continue;
                        }
                    }
                    candidates.emplace_back(rid, *mvcc_rec);
                }
                if (rset.empty()) col_map.erase(ck);
            }
            if (col_map.empty()) shard.changed_col_rids.erase(cit);
        }

        // 第二阶段：锁外过滤物理已删除的 rid（由 absent 路径负责）。
        std::vector<std::pair<Rid, RmRecord>> result;
        for (auto& [rid, mvcc_rec] : candidates) {
            if (!is_present(rid)) continue;
            result.emplace_back(rid, std::move(mvcc_rec));
        }
        return result;
    }

    // ---- 键区间收敛：范围扫描的补充扫描按"扫描键字节区间"精确短路与补漏 ----
    // 动机：deleted_rids_ / dirty_rids_ 是表级集合，范围扫描在表级集合非空时每次
    // 都迭代 O(全表未稳定行)（warmup 并发写大时正反馈放大 → 60s 超时）。而键级
    // 登记（deleted_key_rids_ / moved_key_rids_）按 B+ 树完整键字节精确登记，配合
    // 扫描的键区间即可把补漏收敛到 O(扫描键区间内的未稳定行)。
    // 正确性：行在索引中的位置只由索引键决定；扫描键区间外的行本就被扫描谓词
    // 过滤，键区间过滤只裁剪"必不产出"的候选，不改变可见性结果集。

    // 扫描键区间内是否存在未稳定登记（删除/改键）。
    // 返回 false ⇒ 本次范围扫描的补充扫描必为空集（索引对当前快照权威）。
    // 迭代使用 std::map 的 lower_bound/upper_bound，复杂度 O(log N + 命中数)。
    bool has_unsettled_in_key_range(const std::string& tab_name,
                                    const KeyRangeFilter& filter) {
        for (auto& shard : shards_) {
            std::lock_guard<std::mutex> lock(shard.latch);
            auto tit = shard.deleted_key_rids.find(tab_name);
            if (tit != shard.deleted_key_rids.end()) {
                auto it = tit->second.begin();
                if (filter.has_lower) {
                    it = filter.lower_exclusive ? tit->second.upper_bound(filter.lower_key)
                                                : tit->second.lower_bound(filter.lower_key);
                }
                for (; it != tit->second.end(); ++it) {
                    if (filter.has_upper) {
                        int c = it->first.compare(filter.upper_key);
                        if (filter.upper_exclusive ? (c >= 0) : (c > 0)) break;
                    }
                    if (!it->second.empty()) return true;
                }
            }
            auto mit = shard.moved_key_rids.find(tab_name);
            if (mit != shard.moved_key_rids.end()) {
                auto it = mit->second.begin();
                if (filter.has_lower) {
                    it = filter.lower_exclusive ? mit->second.upper_bound(filter.lower_key)
                                                : mit->second.lower_bound(filter.lower_key);
                }
                for (; it != mit->second.end(); ++it) {
                    if (filter.has_upper) {
                        int c = it->first.compare(filter.upper_key);
                        if (filter.upper_exclusive ? (c >= 0) : (c > 0)) break;
                    }
                    if (!it->second.empty()) return true;
                }
            }
        }
        return false;
    }

    // 范围扫描版 absent 补漏：只扫描"键区间内"的删除登记（deleted_key_rids_），
    // 语义 = get_visible_absent_records 的键区间特化。三阶段与 probe_deleted_key_records
    // 一致：按键分片锁复制键区间内 rid → 逐 rid 持版本链分片锁算可见性 + 谓词过滤
    // （锁已释放，锁序安全）→ 锁外 is_present 过滤物理已存在的行（索引流已覆盖）。
    std::vector<std::pair<Rid, RmRecord>> get_visible_absent_records_in_range(
            const std::string& tab_name, txn_id_t txn_id,
            timestamp_t start_ts, const std::set<txn_id_t>& active_at_begin,
            const KeyRangeFilter& filter,
            const std::function<bool(const Rid&)>& is_present,
            const std::function<bool(const char*)>& rec_matcher = {}) {
        // 阶段 0：按键分片锁收集键区间内登记的全部 rid（去重；锁内不做 I/O/可见性）
        std::vector<Rid> probe_rids;
        {
            std::set<Rid, RidCompare> seen;
            for (auto& shard : shards_) {
                std::lock_guard<std::mutex> lock(shard.latch);
                auto tit = shard.deleted_key_rids.find(tab_name);
                if (tit == shard.deleted_key_rids.end()) continue;
                auto it = tit->second.begin();
                if (filter.has_lower) {
                    it = filter.lower_exclusive ? tit->second.upper_bound(filter.lower_key)
                                                : tit->second.lower_bound(filter.lower_key);
                }
                for (; it != tit->second.end(); ++it) {
                    if (filter.has_upper) {
                        int c = it->first.compare(filter.upper_key);
                        if (filter.upper_exclusive ? (c >= 0) : (c > 0)) break;
                    }
                    for (const Rid& rid : it->second) {
                        if (seen.insert(rid).second) probe_rids.push_back(rid);
                    }
                }
            }
        }
        // 阶段 1：逐 rid 持版本链分片锁算可见性（键分片锁已释放，可安全取 rid 分片锁）
        std::vector<std::pair<Rid, RmRecord>> candidates;
        for (const Rid& rid : probe_rids) {
            std::unique_ptr<RmRecord> rec;
            int vis;
            {
                auto& vshard = shards_[shard_for(tab_name, rid)];
                std::lock_guard<std::mutex> lock(vshard.latch);
                auto tit = vshard.store.find(tab_name);
                if (tit == vshard.store.end()) continue;
                auto rit = tit->second.find(rid);
                if (rit == tit->second.end() || rit->second.empty()) continue;
                vis = compute_visible_nolock(rit->second, txn_id, start_ts, active_at_begin, rec);
            }
            if (vis != 1 || rec == nullptr) continue;
            if (rec_matcher && !rec_matcher(rec->data)) continue;
            candidates.emplace_back(rid, *rec);
        }
        // 阶段 2：锁外过滤物理已存在的 rid（普通索引流已覆盖）
        std::vector<std::pair<Rid, RmRecord>> result;
        for (auto& pr : candidates) {
            if (is_present(pr.first)) continue;
            result.emplace_back(pr.first, std::move(pr.second));
        }
        return result;
    }

    // 范围扫描版 moved-key 补漏：只扫描"键区间内"的改键登记（moved_key_rids_，
    // 按旧键字节登记），语义 = probe_moved_key_records 的键区间特化。key_differs
    // 比较"可见版本键 vs 链尾版本键"：键相同 → 索引流按可见键仍可定位，跳过。
    // visible_key_in_range（修改 4，防御性）：对已算出的可见版本，若其索引键不在
    // 扫描键区间内则直接跳过 —— 行在索引中的位置只由索引键决定，区间外必不产出。
    // 场景：一行连续改键 A→B→C，moved_key_rids 按旧键登记 (A) 与 (B)；扫描覆盖 B
    // 区间时经 (B) 收集到本行，但旧快照的可见版本键为 A（区间外），应裁剪掉
    // （省去谓词求值与阶段 2 的 is_present I/O）。absent 补漏不适用本过滤：
    // deleted_key_rids 登记的键就是行删除时的当前键，可见版本键与登记键恒相同，
    // 过滤是必然不触发的死逻辑，故不引入。
    std::vector<std::pair<Rid, RmRecord>> get_visible_moved_records_in_range(
            const std::string& tab_name, txn_id_t txn_id,
            timestamp_t start_ts, const std::set<txn_id_t>& active_at_begin,
            const KeyRangeFilter& filter,
            const std::function<bool(const Rid&)>& is_present,
            const std::function<bool(const char*)>& rec_matcher = {},
            const std::function<bool(const char*, const char*)>& key_differs = {},
            const std::function<bool(const char*)>& visible_key_in_range = {}) {
        // 阶段 0：按键分片锁收集键区间内登记的全部 rid（去重）
        std::vector<Rid> probe_rids;
        {
            std::set<Rid, RidCompare> seen;
            for (auto& shard : shards_) {
                std::lock_guard<std::mutex> lock(shard.latch);
                auto tit = shard.moved_key_rids.find(tab_name);
                if (tit == shard.moved_key_rids.end()) continue;
                auto it = tit->second.begin();
                if (filter.has_lower) {
                    it = filter.lower_exclusive ? tit->second.upper_bound(filter.lower_key)
                                                : tit->second.lower_bound(filter.lower_key);
                }
                for (; it != tit->second.end(); ++it) {
                    if (filter.has_upper) {
                        int c = it->first.compare(filter.upper_key);
                        if (filter.upper_exclusive ? (c >= 0) : (c > 0)) break;
                    }
                    for (const Rid& rid : it->second) {
                        if (seen.insert(rid).second) probe_rids.push_back(rid);
                    }
                }
            }
        }
        struct MovedCandidate {
            Rid rid;
            RmRecord rec;
            bool tail_deleted;
        };
        std::vector<MovedCandidate> candidates;
        for (const Rid& rid : probe_rids) {
            std::unique_ptr<RmRecord> rec;
            int vis;
            bool tail_deleted = false;
            {
                auto& vshard = shards_[shard_for(tab_name, rid)];
                std::lock_guard<std::mutex> lock(vshard.latch);
                auto tit = vshard.store.find(tab_name);
                if (tit == vshard.store.end()) continue;
                auto rit = tit->second.find(rid);
                if (rit == tit->second.end() || rit->second.empty()) continue;
                vis = compute_visible_nolock(rit->second, txn_id, start_ts, active_at_begin, rec);
                const auto& latest = rit->second.back();
                tail_deleted = (latest.deleted_by != INVALID_TXN_ID);
                if (vis == 1 && rec != nullptr && !tail_deleted && key_differs &&
                    !key_differs(rec->data, latest.data.data)) {
                    continue;  // 键未移动：索引流按可见键仍可定位，无需补漏
                }
            }
            if (vis != 1 || rec == nullptr) continue;
            // 修改 4（防御）：可见版本的索引键不在扫描键区间内 ⇒ 必不产出，
            // 直接跳过（省去 rec_matcher 谓词求值与阶段 2 的 is_present I/O）。
            if (visible_key_in_range && !visible_key_in_range(rec->data)) continue;
            if (rec_matcher && !rec_matcher(rec->data)) continue;
            candidates.push_back(MovedCandidate{rid, *rec, tail_deleted});
        }
        std::vector<std::pair<Rid, RmRecord>> result;
        for (auto& mc : candidates) {
            if (!mc.tail_deleted && !is_present(mc.rid)) continue;
            result.emplace_back(mc.rid, std::move(mc.rec));
        }
        return result;
    }

private:
    /**
     * 在给定版本链上计算对事务T的可见性（需持有对应分片锁）
     * 返回: 1=可见(out_record), -1=不可见
     */
    int compute_visible_nolock(const std::vector<RecordVersion>& versions,
                               txn_id_t txn_id, timestamp_t start_ts,
                               const std::set<txn_id_t>& active_at_begin,
                               std::unique_ptr<RmRecord>& out_record) {
        // 从最新版本向旧版本遍历
        for (int i = (int)versions.size() - 1; i >= 0; i--) {
            const auto& ver = versions[i];

            // 规则A：自己创建的版本
            if (ver.created_by == txn_id) {
                if (ver.deleted_by == txn_id) {
                    // 自己创建后又自己删除（同一事务内多次 UPDATE 的中间版本）
                    // 需要继续向旧版本查找，不能直接返回 -1
                    continue;
                }
                if (ver.deleted_by == INVALID_TXN_ID) {
                    out_record = std::make_unique<RmRecord>(ver.data);
                    return 1;
                }
                // deleted_by 是其他事务（不应发生，但保守处理返回可见）
                out_record = std::make_unique<RmRecord>(ver.data);
                return 1;
            }

            // 规则B：其他事务创建的版本，判断是否在快照内
            bool create_visible = false;
            if (ver.created_by == INVALID_TXN_ID) {
                create_visible = (ver.create_ts == 0);
            } else if (ver.create_ts == INVALID_TS) {
                create_visible = false;
            } else if (ver.create_ts > start_ts) {
                create_visible = false;
            } else if (active_at_begin.count(ver.created_by)) {
                create_visible = false;
            } else {
                create_visible = true;
            }

            if (!create_visible) continue;

            // 版本创建可见，再检查是否被删除
            if (ver.deleted_by == INVALID_TXN_ID) {
                out_record = std::make_unique<RmRecord>(ver.data);
                return 1;
            }
            if (ver.deleted_by == txn_id) {
                // 候选2（）：本事务删除的版本对当前快照不可见，
                // 但不可立即终止整条链—— version_visible_locked 对
                // deleter == tid 返回 false 后由 visible_record_locked 继续向
                // 更旧版本遍历。同一事务内对同一行多次改写后自读时，更旧的
                // 版本（含 create_ts==0 的保护层）仍可能对本快照可见。
                continue;
            }
            // 被其他事务删除，检查删除是否可见
            bool delete_visible = false;
            if (ver.delete_ts == INVALID_TS) {
                delete_visible = false;
            } else if (ver.delete_ts > start_ts) {
                delete_visible = false;
            } else if (active_at_begin.count(ver.deleted_by)) {
                delete_visible = false;
            } else {
                delete_visible = true;
            }

            if (!delete_visible) {
                out_record = std::make_unique<RmRecord>(ver.data);
                return 1;
            }
            // 删除对快照可见：该版本对当前读者不可见。
            // （end_ts <= start_ts 时 version_visible_locked 返回 false），
            // 继续向更旧版本查找，而非立即终止整条链。
            continue;
        }
        // 版本链非空但没有可见版本。（注意：这里不能"回退物理读"——单层链
        // [v(ct=C)] 可能是快照之后提交的 INSERT 行，回退会把本不可见的行错误
        // 暴露给旧快照读者；链底保护层缺失的防御应由 GC 不误裁链底层来保证，
        // 而不是在可见性判定里做近似。）
        return -1;
    }

public:

    // 薄封装：判断 (tab_name, rid) 对事务快照是否可见（= get_visible_version == 1）
    bool is_visible(const std::string& tab_name, const Rid& rid,
                   txn_id_t txn_id, timestamp_t start_ts,
                   const std::set<txn_id_t>& active_at_begin) {
        std::unique_ptr<RmRecord> dummy;
        int result = get_visible_version(tab_name, rid, txn_id, start_ts, active_at_begin, dummy);
        return result == 1;
    }

    /**
     * 返回对 txn_id 快照不可见的写入者集合（用于 SSI 读端依赖检测）
     */
    std::set<txn_id_t> get_invisible_writers(const std::string& tab_name, const Rid& rid,
                                              txn_id_t txn_id, timestamp_t start_ts,
                                              const std::set<txn_id_t>& active_at_begin) {
        auto& shard = shards_[shard_for(tab_name, rid)];
        std::lock_guard<std::mutex> lock(shard.latch);
        std::set<txn_id_t> writers;
        auto it = shard.store.find(tab_name);
        if (it == shard.store.end()) return writers;
        auto rid_it = it->second.find(rid);
        if (rid_it == it->second.end()) return writers;

        for (const auto& ver : rid_it->second) {
            // 检查创建者
            if (ver.created_by != INVALID_TXN_ID && ver.created_by != txn_id) {
                bool invisible = false;
                if (ver.create_ts == INVALID_TS) {
                    invisible = true;
                } else if (ver.create_ts > start_ts || active_at_begin.count(ver.created_by)) {
                    invisible = true;
                }
                if (invisible) writers.insert(ver.created_by);
            }
            // 检查删除者
            if (ver.deleted_by != INVALID_TXN_ID && ver.deleted_by != txn_id) {
                bool invisible = false;
                if (ver.delete_ts == INVALID_TS) {
                    invisible = true;
                } else if (ver.delete_ts > start_ts || active_at_begin.count(ver.deleted_by)) {
                    invisible = true;
                }
                if (invisible) writers.insert(ver.deleted_by);
            }
        }
        return writers;
    }

    /**
     * 返回某张表上对 txn_id 快照不可见的写入者集合（谓词读依赖）。
     * @param rec_matcher 可选回调：判断某条版本数据是否落在当前查询谓词范围内。
     *                    只有写入的记录会改变本次查询结果时才建立依赖。传 nullptr 表示不过滤。
     */
    std::set<txn_id_t> get_invisible_writers_for_table(
            const std::string& tab_name, txn_id_t txn_id,
            timestamp_t start_ts, const std::set<txn_id_t>& active_at_begin,
            const std::function<bool(const char*)>& rec_matcher = nullptr) {
        std::set<txn_id_t> writers;
        for (auto& shard : shards_) {
            std::lock_guard<std::mutex> lock(shard.latch);
            auto it = shard.store.find(tab_name);
            if (it == shard.store.end()) continue;

            for (const auto& [rid, versions] : it->second) {
                for (const auto& ver : versions) {
                    // 该版本的数据是否落在查询谓词范围内（不匹配则该写入不影响本次查询结果）
                    bool matches = (rec_matcher == nullptr) ? true : rec_matcher(ver.data.data);
                    if (!matches) continue;
                    if (ver.created_by != INVALID_TXN_ID && ver.created_by != txn_id) {
                        bool invisible = false;
                        if (ver.create_ts == INVALID_TS) {
                            invisible = true;
                        } else if (ver.create_ts > start_ts || active_at_begin.count(ver.created_by)) {
                            invisible = true;
                        }
                        if (invisible) writers.insert(ver.created_by);
                    }
                    if (ver.deleted_by != INVALID_TXN_ID && ver.deleted_by != txn_id) {
                        bool invisible = false;
                        if (ver.delete_ts == INVALID_TS) {
                            invisible = true;
                        } else if (ver.delete_ts > start_ts || active_at_begin.count(ver.deleted_by)) {
                            invisible = true;
                        }
                        if (invisible) writers.insert(ver.deleted_by);
                    }
                }
            }
        }
        return writers;
    }

private:
    // B3-1：按 (表名, rid.page_no) 路由分片
    size_t shard_for(const std::string& tab_name, const Rid& rid) const {
        size_t h = std::hash<std::string>()(tab_name);
        h ^= static_cast<size_t>(rid.page_no) * 0x9E3779B97F4A7C15ULL + 0x9E3779B97F4A7C15ULL
             + (h << 6) + (h >> 2);
        return h % kVersionShardCount;
    }

    // P1：键级补漏集合按 (表名, 索引键字节) 哈希路由分片（与版本链分片相互独立）。
    // all_eq 点查对目标键的命中探测因此只需取【单分片】锁 —— 真正 O(1) 短路。
    size_t shard_for_key(const std::string& tab_name, const std::string& key_bytes) const {
        size_t h = std::hash<std::string>()(tab_name);
        h ^= std::hash<std::string>()(key_bytes) * 0x9E3779B97F4A7C15ULL + 0x9E3779B97F4A7C15ULL
             + (h << 6) + (h >> 2);
        return h % kVersionShardCount;
    }

    // 键级补漏登记失效判定（sweep 用）：版本链不存在/已空/已稳定 → 登记可安全剔除。
    // 调用前提：调用方已持有"键集合所在分片"的锁（held_shard_latch）；版本链分片与之
    // 不同时在此补取（锁序：键分片 → 版本链分片）。无反向路径（登记/探测只取键分片，
    // mark_delete/commit/abort 只取版本链分片，probe 两阶段各自持有后释放），恒无环。
    bool key_entry_stale_locked(std::mutex& held_shard_latch, const std::string& tab_name,
                                const Rid& rid, timestamp_t watermark) {
        auto& vshard = shards_[shard_for(tab_name, rid)];
        std::unique_lock<std::mutex> vlock(vshard.latch, std::defer_lock);
        if (&vshard.latch != &held_shard_latch) vlock.lock();
        auto tit = vshard.store.find(tab_name);
        if (tit == vshard.store.end()) return true;
        auto rit = tit->second.find(rid);
        if (rit == tit->second.end() || rit->second.empty()) return true;
        if (watermark != INVALID_TS && chain_all_settled_before(rit->second, watermark)) return true;
        return false;
    }

    std::function<timestamp_t()> min_active_ts_provider_;   // B3-2：Watermark 支撑
    mutable std::mutex latch_;
    std::atomic<timestamp_t> next_ts_;
    std::atomic<int> active_txn_count_{0};                  // B3-2：活跃事务原子计数
    std::set<txn_id_t> active_txns_;
    std::set<txn_id_t> aborting_txns_;  // 正在 aborting 的事务（冲突检测时视为不活跃）
    std::unordered_map<txn_id_t, timestamp_t> txn_start_ts_;  // 活跃事务 start_ts 映射

    // B3-1：64 分片版本存储。每个分片含版本链 + 删除/脏行登记，由该分片锁保护。
    std::array<VersionShard, kVersionShardCount> shards_;
    // 反向索引：txn_id -> [(tab_name, rid)]，供 commit_versions/abort_versions 快速定位。
    // 独立锁保护，与分片锁从不嵌套（commit/abort 先取出列表再逐 rid 加分片锁）。
    mutable std::mutex txn_versions_latch_;
    std::unordered_map<txn_id_t, std::vector<std::pair<std::string, Rid>>> txn_versions_;

    // ========== 退役队列 GC（对齐 retired-queue + watermark 模型）==========
    // commit 时把本事务写过的 (tab,rid) 按 commit_ts 登记退役；GC 只回收
    // commit_ts <= watermark（活跃事务最小 start_ts）的条目，并对每条退役 rid 做
    // 单链截断。取代"每 N 次 commit 全量扫描版本链"的旧 gc_versions —— 旧方案在
    // 版本多时每次全量扫描 O(总版本数)，且 watermark 被长时间存活事务钉死时版本链
    // 无界增长，最终导致 get_visible_version 的 O(链长) 遍历慢到超时。
    // retired_latch_ 只保护队列本身，与分片锁/反向索引锁从不嵌套。
    mutable std::mutex retired_latch_;
    std::map<timestamp_t, std::vector<std::pair<std::string, Rid>>> retired_versions_;
    // P1：上一轮 GC 未删净（delete_ts > watermark）的退役 rid，下次 GC 优先重试。
    // 受 retired_latch_ 保护；重试条目在 watermark 推进后即可回收，保证"批次出队即
    // 消失"后链上已提交删除层仍能被后续 GC 覆盖（候选重试语义）。
    std::vector<std::pair<std::string, Rid>> retry_pending_;
    // 【去重集（ version_gc_queued_）】退役队列 + 重试列表中同一 (表,rid)
    // 至多一份：入队插入、出队删除、重试重新插入，恒等于"队列中待处理条目"的集合。
    // 受 retired_latch_ 保护，与 retired_versions_/retry_pending_ 一同变更。
    struct RetiredKeyLess {
        bool operator()(const std::pair<std::string, Rid>& a,
                        const std::pair<std::string, Rid>& b) const {
            int c = a.first.compare(b.first);
            if (c != 0) return c < 0;
            return RidCompare()(a.second, b.second);
        }
    };
    std::set<std::pair<std::string, Rid>, RetiredKeyLess> retired_seen_;
    std::atomic<bool> gc_running_{false};   // GC 防重入（对齐参考 try_to_lock）

    // ========== 未稳定登记集合的水位化收敛（Part 1/2，修复 A）==========
    // sweep_running_：sweep 防重入（与 gc_running_ 同模式，多提交线程并发触发时
    // 只让一个线程执行，其余直接返回）。
    // last_sweep_watermark_：上次"完整完成一轮 sweep（预算未耗尽）"时的 watermark。
    // 单调不减；仅当 watermark 前进时才值得再扫（函数内部门控跳过，避免无谓的
    // 64 分片加锁遍历）。基准值为 0：任何 >0 的 watermark 都能触发首轮 sweep。
    std::atomic<bool> sweep_running_{false};
    std::atomic<timestamp_t> last_sweep_watermark_{0};
};
