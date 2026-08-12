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
// 文件作用：事务管理器（TransactionManager）。事务 begin/commit/abort 全流程、
//   写集合登记、索引写入登记与回滚恢复；MVCC 时间戳分配（alloc_commit_ts）、
//   活跃事务集合与 Watermark 水位维护；checkpoint 活跃事务 gate
//   （CheckpointBarrierGuard：冻结新事务、等待存量事务排空，保证 WAL 前缀
//   与页面集合严格对齐）。组合 2PL / 基本时间戳 / MVCC 三种并发控制模式。
// ============================================================================

#include <atomic>
#include <unordered_map>
#include <optional>
#include <functional>
#include <shared_mutex>
#include <thread>
#include <condition_variable>
#include <chrono>

#include "transaction.h"
#include "watermark.h"
#include "mvcc_manager.h"
#include "ssi_manager.h"
#include "recovery/log_manager.h"
#include "concurrency/lock_manager.h"
#include "system/sm_manager.h"
#include "common/exception.h"

/* 系统采用的并发控制算法，当前题目中要求两阶段封锁并发控制算法 */
enum class ConcurrencyMode { TWO_PHASE_LOCKING = 0, BASIC_TO, MVCC };

/// 版本链中的第一个撤销链接，将表堆元组链接到撤销日志。
struct VersionUndoLink {
    /** 版本链中的下一个版本。 */
    UndoLink prev_;
    bool in_progress_{false};

    friend auto operator==(const VersionUndoLink &a, const VersionUndoLink &b) {
        return a.prev_ == b.prev_ && a.in_progress_ == b.in_progress_;
    }

    friend auto operator!=(const VersionUndoLink &a, const VersionUndoLink &b) { return !(a == b); }

    /** @brief 把可选的撤销链接包装为版本链头（无链接时返回 nullopt） */
    inline static std::optional<VersionUndoLink> FromOptionalUndoLink(std::optional<UndoLink> undo_link) {
        if (undo_link.has_value()) {
            return VersionUndoLink{*undo_link};
        }
        return std::nullopt;
    }
};

class TransactionManager{
public:
    // 对齐 ：checkpoint 活跃事务 gate。
    // 事务在 begin 时持有 checkpoint_gate_ 的共享锁（全生命周期），checkpoint 通过
    // request_checkpoint_gate() 冻结新事务（checkpoint_requested_）并等待存量事务
    // 排空后取得独占锁。保证 [写 CHECKPOINT 日志 → 刷全部脏页 → 发布恢复起点]
    // 期间不存在任何在途事务，WAL 前缀对应的页面集合与偏移严格一致。
    class CheckpointBarrierGuard {
    public:
        CheckpointBarrierGuard() = default;
        CheckpointBarrierGuard(const CheckpointBarrierGuard &) = delete;
        CheckpointBarrierGuard &operator=(const CheckpointBarrierGuard &) = delete;
        // 移动语义：接管独占锁与 manager 指针，原对象置空（仅 checkpointer 使用）
        CheckpointBarrierGuard(CheckpointBarrierGuard &&other) noexcept;
        CheckpointBarrierGuard &operator=(CheckpointBarrierGuard &&other) noexcept;
        // 析构：reset() 释放独占锁并复位 checkpoint 请求（等价于"排空窗口结束"）
        ~CheckpointBarrierGuard();

        /** @brief 当前是否持有 checkpoint gate 的独占锁 */
        bool owns_lock() const noexcept { return gate_.owns_lock(); }

    private:
        friend class TransactionManager;
        CheckpointBarrierGuard(TransactionManager *manager,
                               std::unique_lock<std::shared_mutex> gate)
            : manager_(manager), gate_(std::move(gate)) {}
        void reset() noexcept;

        TransactionManager *manager_ = nullptr;
        std::unique_lock<std::shared_mutex> gate_;
    };

    explicit TransactionManager(LockManager *lock_manager, SmManager *sm_manager,
                             ConcurrencyMode concurrency_mode = ConcurrencyMode::TWO_PHASE_LOCKING) {
        sm_manager_ = sm_manager;
        lock_manager_ = lock_manager;
        concurrency_mode_ = concurrency_mode;
        // B3-2：让 MvccManager 的 GC 水位查询走 Watermark（O(1) 无锁）。
        // 无活跃事务时 GetWatermark() 返回 INVALID_TS，与旧遍历语义一致。
        mvcc_manager_.set_min_active_ts_provider(
            [this]() { return running_txns_.GetWatermark(); });
        // P3：启动后台维护线程（GC + 未稳定登记集合收敛）。重试风暴期间事务不
        // 提交、watermark 被长事务钉死时，commit 路径不再有触发点——旧实现
        // "无提交 → 无人 sweep"会让 abort 残留的失效登记无限堆积；后台线程每
        // tick 用 force=true 按当前水位强制收敛（settle 判据保守，只剔除已稳定
        // 登记），消除停摆窗口。线程只触碰 mvcc_manager_/running_txns_（本类
        // 成员），析构时 stop+join 后才析构成员，生命周期安全。
        maintenance_stop_ = false;
        // 实验开关：RMDB_NO_MAINTENANCE=1 时不起后台维护线程（A/B 对比用，
        // 默认开启维护线程）。关线程后 GC/sweep 退化为仅依赖 commit 路径水位
        // 推进的惰性剪枝，无 force 收敛 —— 仅用于量化后台线程的 CPU/锁开销。
        const char *no_maint = std::getenv("RMDB_NO_MAINTENANCE");
        if (no_maint != nullptr && no_maint[0] == '1') {
            maintenance_disabled_ = true;
        } else {
            maintenance_thread_ = std::thread(&TransactionManager::maintenance_loop, this);
        }
    }
    
    ~TransactionManager();

    Transaction* begin(Transaction* txn, LogManager* log_manager);

    void commit(Transaction* txn, LogManager* log_manager);

    void abort(Transaction* txn, LogManager* log_manager);

    // 对齐：checkpoint 活跃事务 gate 三接口
    /** @brief 请求 checkpoint gate 独占锁：冻结新事务并等待存量事务排空后返回 */
    CheckpointBarrierGuard request_checkpoint_gate();
    /** @brief 释放 checkpoint 请求：复位冻结标志并唤醒等待进入的 begin 事务 */
    void release_checkpoint_request() noexcept;
    /** @brief 等待冻结解除后获取 checkpoint gate 共享锁（供事务 begin 入场） */
    std::shared_lock<std::shared_mutex> acquire_checkpoint_shared_guard();

    /** @return 当前并发控制模式（2PL / 基本时间戳 / MVCC） */
    ConcurrencyMode get_concurrency_mode() { return concurrency_mode_; }

    /** @brief 切换并发控制模式（启动/评测注入时使用） */
    void set_concurrency_mode(ConcurrencyMode concurrency_mode) { concurrency_mode_ = concurrency_mode; }

    // 设置下一个事务 ID 起点。恢复完成后由启动流程调用，把计数器推进到
    // 日志中最大 ID 之后，避免跨进程重启复用旧 ID（复用会导致恢复误 undo
    // 旧进程已提交的日志，如 LOAD 批次被整批撤销）。
    void set_next_txn_id(txn_id_t v) { next_txn_id_.store(v); }

    /** @return 锁管理器（2PL 模式下加锁/解锁） */
    LockManager* get_lock_manager() { return lock_manager_; }

    // P3：提交路径的轻量"维护唤醒"（commit 只做水位登记 + 唤醒后台线程，
    // GC/sweep 的实际执行全部在 maintenance_loop 中，不阻塞提交线程）。
    void notify_maintenance();

    // 语句级并发控制串行锁（仅 MVCC：SI/SER 使用）。
    // 用于把一条语句内“MVCC 写写冲突检测 + 版本创建 + SSI rw 依赖/危险结构检测 + 提交/回滚”
    // 这一整段并发控制临界区原子化，避免跨 MvccManager::version_latch_ 与 SsiManager::latch_
    // 两把独立锁产生的交错。该锁严格为最外层锁（内部再获取 version_latch_/latch_），不会死锁。
    // 串行评测下不改变任何行为。
    std::mutex& get_stmt_cc_latch() { return stmt_cc_latch_; }

    /** @return MVCC 版本管理器（版本链/可见性/写写冲突检测） */
    MvccManager* get_mvcc_manager() { return &mvcc_manager_; }

    /** @return SSI 依赖管理器（SER 隔离的读写依赖与危险结构检测） */
    SsiManager* get_ssi_manager() { return &ssi_manager_; }

    /**
     * @description: 获取事务ID为txn_id的事务对象
     * @return {Transaction*} 事务对象的指针
     * @param {txn_id_t} txn_id 事务ID
     */    
    Transaction* get_transaction(txn_id_t txn_id) {
        if(txn_id == INVALID_TXN_ID) return nullptr;
        
        std::unique_lock<std::mutex> lock(latch_);
        auto it = TransactionManager::txn_map.find(txn_id);
        if (it == TransactionManager::txn_map.end()) return nullptr;
        auto *res = it->second;
        lock.unlock();
        if (res == nullptr) return nullptr;

        return res;
    }

    // 清理并删除已完成的事务对象（commit/abort 之后调用）
    void cleanup_txn(txn_id_t txn_id) {
        std::unique_lock<std::mutex> lock(latch_);
        auto it = txn_map.find(txn_id);
        if (it != txn_map.end()) {
            delete it->second;
            txn_map.erase(it);
        }
    }

    static std::unordered_map<txn_id_t, Transaction *> txn_map;     // 全局事务表，存放事务ID与事务对象的映射关系
    std::shared_mutex txn_map_mutex_;
    /** ------------------------以下函数仅可能在MVCC当中使用------------------------------------------*/

    /**
    * @brief 更新一个撤销链接，该链接将表堆元组与第一个撤销日志连接起来。
    * 在更新之前，将调用 `check` 函数以确保有效性。
    */
    bool UpdateUndoLink(Rid rid, std::optional<UndoLink> prev_link,
                        std::function<bool(std::optional<UndoLink>)> &&check = nullptr);

    /**
     * @brief 更新一个撤销链接，该链接将表堆元组与第一个撤销日志连接起来。
     * 在更新之前，将调用 `check` 函数以确保有效性。
     */
    bool UpdateVersionLink(Rid rid, std::optional<VersionUndoLink> prev_version,
                           std::function<bool(std::optional<VersionUndoLink>)> &&check = nullptr);

    /** @brief 获取表堆元组的第一个撤销日志。 */
    std::optional<UndoLink> GetUndoLink(Rid rid);

    /** @brief 获取表堆元组的第一个撤销日志。*/
    std::optional<VersionUndoLink> GetVersionLink(Rid rid);

    /** @brief 访问事务撤销日志缓冲区并获取撤销日志。如果事务不存在，返回 nullopt。
     * 如果索引超出范围仍然会抛出异常。 */
    std::optional<UndoLog> GetUndoLogOptional(UndoLink link);

    /** @brief 访问事务撤销日志缓冲区并获取撤销日志。除非访问当前事务缓冲区，
     * 否则应该始终调用此函数以获取撤销日志，而不是手动检索事务 shared_ptr 并访问缓冲区。 */
    UndoLog GetUndoLog(UndoLink link);

    /** @brief 获取系统中的最低读时间戳。 */
    timestamp_t GetWatermark();

    /** @brief 垃圾回收。仅在所有事务都未访问时调用。 */
    void GarbageCollection();

    struct PageVersionInfo {
        std::shared_mutex mutex_;
        /** 存储所有槽的先前版本信息。注意：不要使用 `[x]` 来访问它，因为
         * 即使不存在也会创建新元素。请使用 `find` 来代替。
         */
        std::unordered_map<slot_offset_t, VersionUndoLink> prev_version_;
    };

    /** 保护版本信息 */
    std::shared_mutex version_info_mutex_;
    /** 存储表堆中每个元组的先前版本。 */
    std::unordered_map<page_id_t, std::shared_ptr<PageVersionInfo>> version_info_;


private:
    ConcurrencyMode concurrency_mode_;      // 事务使用的并发控制算法，目前只需要考虑2PL
    std::atomic<txn_id_t> next_txn_id_{0};  // 用于分发事务ID
    std::atomic<timestamp_t> next_timestamp_{0};    // 用于分发事务时间戳
    std::mutex latch_;  // 用于txn_map的并发
    // ---- checkpoint 活跃事务 gate（对齐）----
    std::shared_mutex checkpoint_gate_;             // 事务持共享 / checkpoint 持独占
    std::mutex checkpoint_request_latch_;           // 保护 checkpoint_requested_
    std::condition_variable checkpoint_request_cv_;
    bool checkpoint_requested_ = false;             // 已请求 checkpoint，冻结新事务
    SmManager *sm_manager_;
    LockManager *lock_manager_;
    MvccManager mvcc_manager_;              // MVCC 版本管理器
    SsiManager ssi_manager_;                // SSI 依赖管理器

    std::atomic<timestamp_t> last_commit_ts_{0};    // 最后提交的时间戳,仅用于MVCC
    Watermark running_txns_{0};             // 存储所有正在运行事务的读取时间戳，以便于垃圾回收，仅用于MVCC
    std::mutex stmt_cc_latch_;              // 语句级并发控制串行锁（仅 SI/SER 使用，见 get_stmt_cc_latch）

    // ---- P3：后台维护线程（GC + 未稳定登记集合收敛）----
    void maintenance_loop();                // 后台线程主循环
    std::thread maintenance_thread_;
    std::mutex maintenance_mutex_;          // 保护 maintenance_kick_ / maintenance_stop_
    std::condition_variable maintenance_cv_;
    bool maintenance_stop_{false};          // 析构时置位，通知线程退出
    bool maintenance_kick_{false};          // commit 路径的非阻塞唤醒信号（与 5ms tick 合流）
    bool maintenance_disabled_{false};      // RMDB_NO_MAINTENANCE=1 时置位（A/B 对比）
};