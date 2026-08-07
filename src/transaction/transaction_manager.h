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

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <optional>
#include <functional>
#include <mutex>
#include <shared_mutex>

#include "transaction.h"
#include "watermark.h"
#include "recovery/log_manager.h"
#include "concurrency/lock_manager.h"
#include "system/sm_manager.h"
#include "common/exception.h"
#include "execution/execution_defs.h"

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

    inline static std::optional<VersionUndoLink> FromOptionalUndoLink(std::optional<UndoLink> undo_link) {
        if (undo_link.has_value()) {
            return VersionUndoLink{*undo_link};
        }
        return std::nullopt;
    }
};

class TransactionManager{
public:
    using UniqueIndexKey = std::pair<size_t, std::vector<char>>;

    explicit TransactionManager(LockManager *lock_manager, SmManager *sm_manager,
                             ConcurrencyMode concurrency_mode = ConcurrencyMode::TWO_PHASE_LOCKING) {
        sm_manager_ = sm_manager;
        lock_manager_ = lock_manager;
        concurrency_mode_ = concurrency_mode;
    }

    ~TransactionManager() = default;

    Transaction* begin(Transaction* txn, LogManager* log_manager);
    Transaction* begin(Transaction* txn, LogManager* log_manager, IsolationLevel isolation_level);

    void commit(Transaction* txn, LogManager* log_manager);

    void abort(Transaction* txn, LogManager* log_manager);

    void destroy_transaction(Transaction *txn);

    void begin_quiescent_checkpoint();
    void end_quiescent_checkpoint();

    void initialize_after_recovery(txn_id_t max_txn_id) {
        next_txn_id_.store(max_txn_id == INVALID_TXN_ID ? 0 : max_txn_id + 1);
    }

    std::vector<std::unique_lock<std::mutex>> lock_unique_keys(
        const std::string &tab_name, const std::vector<UniqueIndexKey> &index_keys);

    void register_insert(Transaction *txn, const std::string &tab_name, const Rid &rid, const RmRecord &rec);
    Rid insert_record_with_mvcc(Transaction *txn, const std::string &tab_name, RmFileHandle *fh,
                                const RmRecord &rec, LogManager *log_manager = nullptr);
    void register_update(Transaction *txn, const std::string &tab_name, const Rid &rid, const RmRecord &old_rec,
                         const RmRecord &new_rec);
    void register_update_latest(Transaction *txn, const std::string &tab_name, const Rid &rid,
                                const RmRecord &old_rec, const RmRecord &new_rec);
    void register_delete(Transaction *txn, const std::string &tab_name, const Rid &rid, const RmRecord &old_rec);
    void check_write_conflict(Transaction *txn, const std::string &tab_name, const Rid &rid);
    void check_write_conflict_latest(Transaction *txn, const std::string &tab_name, const Rid &rid);
    void release_write_owner(Transaction *txn, const std::string &tab_name, const Rid &rid);
    void reserve_read_owner(Transaction *txn, const std::string &tab_name, const Rid &rid);
    void reserve_read_range(Transaction *txn, const std::string &tab_name,
                            const std::vector<std::string> &index_col_names,
                            const std::vector<Condition> &conds);
    void wait_range_readers_for_insert(Transaction *txn, const std::string &tab_name, const RmRecord &rec);
    bool insert_rid_has_active_conflict(Transaction *txn, const std::string &tab_name, const Rid &rid);
    void check_unique_conflict(Transaction *txn, const std::string &tab_name, RmFileHandle *fh, IxIndexHandle *ih,
                               const IndexMeta &index, const char *key,
                               const std::vector<Rid> &allowed_rids);
    std::unique_ptr<RmRecord> read_record_snapshot(Transaction *txn, const std::string &tab_name, const Rid &rid,
                                                   int record_size);
    std::unique_ptr<RmRecord> visible_record(Transaction *txn, const std::string &tab_name, RmFileHandle *fh,
                                             const Rid &rid);
    size_t begin_stream_select(Transaction *txn, const std::string &tab_name,
                               const std::vector<Condition> &conds);
    void record_stream_select_row(Transaction *txn, size_t predicate_index, const Rid &rid);
    void finish_stream_select(Transaction *txn, const std::string &tab_name, size_t matched_count,
                              const Rid &first_rid, const RmRecord *first_record);
    std::vector<std::pair<Rid, std::unique_ptr<RmRecord>>> visible_index_records(Transaction *txn,
        const std::string &tab_name, RmFileHandle *fh, const std::vector<ColMeta> &cols,
        const std::vector<Condition> &conds, const std::vector<Rid> &candidate_rids,
        const std::vector<std::string> &index_col_names, bool record_read = true);
    void record_select(Transaction *txn, const std::string &tab_name, const std::vector<Condition> &conds,
                       const std::vector<std::pair<Rid, std::unique_ptr<RmRecord>>> &rows);
    void clear_table(const std::string &tab_name);

    ConcurrencyMode get_concurrency_mode() { return concurrency_mode_; }

    void set_concurrency_mode(ConcurrencyMode concurrency_mode) { concurrency_mode_ = concurrency_mode; }

    LockManager* get_lock_manager() { return lock_manager_; }

    /**
     * @description: 获取事务ID为txn_id的事务对象
     * @return {Transaction*} 事务对象的指针
     * @param {txn_id_t} txn_id 事务ID
     */
    Transaction* get_transaction(txn_id_t txn_id) {
        if(txn_id == INVALID_TXN_ID) return nullptr;

        std::unique_lock<std::mutex> lock(latch_);
        assert(TransactionManager::txn_map.find(txn_id) != TransactionManager::txn_map.end());
        auto *res = TransactionManager::txn_map[txn_id];
        lock.unlock();
        assert(res != nullptr);
        assert(res->get_thread_id() == std::this_thread::get_id());

        return res;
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
    SmManager *sm_manager_;
    LockManager *lock_manager_;

    std::atomic<timestamp_t> last_commit_ts_{0};    // 最后提交的时间戳,仅用于MVCC
    Watermark running_txns_{0};             // 存储所有正在运行事务的读取时间戳，以便于垃圾回收，仅用于MVCC

    struct Version {
        std::vector<char> data;
        txn_id_t creator = INVALID_TXN_ID;
        timestamp_t begin_ts = 0;
        bool begin_committed = true;
        txn_id_t deleter = INVALID_TXN_ID;
        timestamp_t end_ts = INVALID_TS;
        bool end_committed = false;
    };
    struct ReadPredicate {
        std::string tab_name;
        std::vector<Condition> conds;
        std::unordered_set<std::uint64_t> rids;
    };
    struct TxnRuntime {
        IsolationLevel isolation = IsolationLevel::SNAPSHOT_ISOLATION;
        TransactionState state = TransactionState::DEFAULT;
        timestamp_t start_ts = 0;
        timestamp_t commit_ts = INVALID_TS;
        std::vector<ReadPredicate> reads;
        std::unordered_map<std::string, std::vector<char>> read_values;
        std::set<txn_id_t> out_conflicts;
        std::set<txn_id_t> in_conflicts;
    };
    std::unordered_map<std::string, std::vector<Version>> versions_;
    std::unordered_map<std::string, std::set<std::string>> table_version_keys_;
    std::unordered_map<std::string, std::unordered_map<std::string, std::set<std::string>>> table_changed_col_version_keys_;
    std::unordered_map<std::string, std::set<std::string>> table_deleted_version_keys_;
    std::unordered_map<txn_id_t, TxnRuntime> runtime_;
    std::unordered_map<std::string, txn_id_t> write_owner_;
    std::unordered_map<std::string, txn_id_t> read_owner_;
    std::unordered_map<txn_id_t, std::string> read_owner_key_by_txn_;
    std::unordered_map<std::string, txn_id_t> read_range_owner_;
    std::unordered_map<std::string, bool> snapshot_read_owner_needed_cache_;
    static constexpr size_t kUniqueKeyStripeCount = 4096;
    std::array<std::mutex, kUniqueKeyStripeCount> unique_key_latches_;
    struct VersionGcCandidate {
        std::string tab_name;
        Rid rid;
        std::string key;
    };
    std::deque<VersionGcCandidate> version_gc_candidates_;
    std::unordered_set<std::string> version_gc_pending_;
    std::mutex mvcc_latch_;

    std::mutex checkpoint_gate_latch_;
    std::condition_variable checkpoint_gate_cv_;
    bool checkpoint_requested_{false};
    std::unordered_set<txn_id_t> checkpoint_active_txns_;

    void leave_checkpoint_gate(txn_id_t tid);

    std::string version_key(const std::string &tab_name, const Rid &rid) const;
    std::string rid_key(const Rid &rid) const;
    std::string range_read_key_from_record(const std::string &tab_name, const IndexMeta &index,
                                           const RmRecord &rec, size_t prefix_len) const;
    std::string range_read_key_from_conds(const std::string &tab_name,
                                          const std::vector<std::string> &index_col_names,
                                          const std::vector<Condition> &conds) const;
    void release_write_owners_locked(txn_id_t tid);
    void release_read_owners_locked(txn_id_t tid);
    void erase_read_owner_locked(txn_id_t tid, const std::string &key);
    void set_read_owner_locked(txn_id_t tid, const std::string &key);
    bool snapshot_read_owner_needed_locked(const std::string &tab_name);
    void release_read_range_owners_locked(txn_id_t tid);
    bool owner_active_locked(txn_id_t owner) const;
    bool has_active_range_reader_locked(txn_id_t tid, const std::string &tab_name, const RmRecord *rec);
    void refresh_snapshot_locked(Transaction *txn);
    void remove_version_key_indexes_locked(const std::string &tab_name, const std::string &key);
    void prune_version_chain_locked(const std::string &tab_name, const Rid &rid, timestamp_t horizon);
    void enqueue_version_gc_locked(const std::string &tab_name, const Rid &rid);
    void process_version_gc_locked(timestamp_t horizon, size_t max_candidates);
    void ensure_version_locked(const std::string &tab_name, const Rid &rid, const RmRecord &rec);
    bool version_visible_locked(Transaction *txn, const Version &version) const;
    std::unique_ptr<RmRecord> visible_record_locked(Transaction *txn, const std::string &tab_name, const Rid &rid,
                                                    const RmRecord *physical, int record_size);
    bool is_serializable(Transaction *txn) const;
    bool matches(const std::vector<ColMeta> &cols, const std::vector<Condition> &conds, const RmRecord *rec) const;
    bool add_rw_conflict_locked(txn_id_t reader, txn_id_t writer);
    void check_dangerous_locked(txn_id_t current);
    void check_serializable_write_locked(Transaction *txn, const std::string &tab_name, const Rid &rid,
                                         const RmRecord *old_rec, const RmRecord *new_rec,
                                         const std::vector<ColMeta> &cols);
};
