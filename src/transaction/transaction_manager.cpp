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
// 文件作用：TransactionManager 实现。
//   CheckpointBarrierGuard —— checkpoint 活跃事务 gate 的移动语义与 reset
//     （解锁 + 释放 checkpoint 请求，见 transaction_manager.h 类上注释）
//   begin/commit/abort —— 事务生命周期；MVCC 时间戳分配、活跃集合与水位维护
//   write set / index write set —— 写集合登记与回滚时索引条目同步恢复
// ============================================================================

#include "transaction_manager.h"
#include "record/rm_file_handle.h"
#include "system/sm_manager.h"

#include <memory>
#include <vector>

std::unordered_map<txn_id_t, Transaction *> TransactionManager::txn_map = {};

// ===== checkpoint 活跃事务 gate（对齐 ）=====
// 移动构造：接管独占锁与 manager 指针，原对象置空（避免重复释放）
TransactionManager::CheckpointBarrierGuard::CheckpointBarrierGuard(
    CheckpointBarrierGuard &&other) noexcept
    : manager_(other.manager_), gate_(std::move(other.gate_)) {
    other.manager_ = nullptr;
}

// 移动赋值：先释放自身持有的锁（reset），再接管 other 的资源
TransactionManager::CheckpointBarrierGuard &
TransactionManager::CheckpointBarrierGuard::operator=(
    CheckpointBarrierGuard &&other) noexcept {
    if (this == &other) {
        return *this;
    }
    reset();
    manager_ = other.manager_;
    gate_ = std::move(other.gate_);
    other.manager_ = nullptr;
    return *this;
}

// 析构：委托 reset() 释放独占锁并复位 checkpoint 请求
TransactionManager::CheckpointBarrierGuard::~CheckpointBarrierGuard() {
    reset();
}

// reset：解锁 checkpoint gate 独占锁 → 复位 checkpoint 请求 → 置空 manager 指针。
// 幂等（manager_ 为空时直接返回），保证 move 后源对象析构不产生副作用。
void TransactionManager::CheckpointBarrierGuard::reset() noexcept {
    if (manager_ == nullptr) {
        return;
    }
    if (gate_.owns_lock()) {
        gate_.unlock();
    }
    manager_->release_checkpoint_request();
    manager_ = nullptr;
}

// 请求 checkpoint gate：先置位 checkpoint_requested_ 冻结新事务入场
// （begin 的 acquire_checkpoint_shared_guard 会在此等待复位），再获取
// checkpoint_gate_ 独占锁 —— 此时存量事务已全部排空，返回的 guard 析构
// 时自动解锁 + 复位请求。取锁失败（异常）时回滚请求标志。
TransactionManager::CheckpointBarrierGuard
TransactionManager::request_checkpoint_gate() {
    {
        std::unique_lock<std::mutex> request_lock(checkpoint_request_latch_);
        checkpoint_request_cv_.wait(
            request_lock, [this] { return !checkpoint_requested_; });
        checkpoint_requested_ = true;
    }

    try {
        return CheckpointBarrierGuard(
            this, std::unique_lock<std::shared_mutex>(checkpoint_gate_));
    } catch (...) {
        release_checkpoint_request();
        throw;
    }
}

// 复位 checkpoint 请求标志并唤醒所有等待入场/等待复位的线程
void TransactionManager::release_checkpoint_request() noexcept {
    {
        std::lock_guard<std::mutex> request_lock(checkpoint_request_latch_);
        checkpoint_requested_ = false;
    }
    checkpoint_request_cv_.notify_all();
}

// 事务 begin 入场：等待 checkpoint_requested_ 复位（未处于冻结期）后
// 获取 checkpoint_gate_ 共享锁；checkpoint 请求置位时在此阻塞，保证
// "存量事务排空 → checkpoint 取独占锁"期间无新事务挤入。
std::shared_lock<std::shared_mutex>
TransactionManager::acquire_checkpoint_shared_guard() {
    std::unique_lock<std::mutex> request_lock(checkpoint_request_latch_);
    checkpoint_request_cv_.wait(
        request_lock, [this] { return !checkpoint_requested_; });
    return std::shared_lock<std::shared_mutex>(checkpoint_gate_);
}

TransactionManager::~TransactionManager() {
    // P3：后台维护线程收尾。置 stop 后 notify + join；线程只触碰 mvcc_manager_/
    // running_txns_（本类成员，析构体执行期间仍存活），join 返回后成员才被析构。
    {
        std::lock_guard<std::mutex> lock(maintenance_mutex_);
        maintenance_stop_ = true;
    }
    maintenance_cv_.notify_all();
    if (maintenance_thread_.joinable()) {
        maintenance_thread_.join();
    }
}

// P3：提交路径的轻量维护唤醒。commit 只做水位登记（FinishTxn 已推进 watermark）
// + 本信号；GC/sweep 的实际执行在 maintenance_loop，提交线程不阻塞。
void TransactionManager::notify_maintenance() {
    {
        std::lock_guard<std::mutex> lock(maintenance_mutex_);
        maintenance_kick_ = true;
    }
    maintenance_cv_.notify_one();
}

// P3：后台维护线程主循环（GC + 未稳定登记集合收敛）。
// 与 5ms 周期 tick 合流（commit 唤醒 + 定时自醒），保证重试风暴期间（事务不
// 提交）也有维护者。每 tick 最多接力 4 轮预算，直到本轮收敛（预算未耗尽）——
// 批量出队/收敛有界，不独占 CPU。GC 与 sweep 各自带防重入原子标志，与任意
// 提交线程并发触发安全。
void TransactionManager::maintenance_loop() {
    std::unique_lock<std::mutex> lock(maintenance_mutex_);
    while (true) {
        maintenance_kick_ = false;
        maintenance_cv_.wait_for(lock, std::chrono::milliseconds(5), [this]() {
            return maintenance_stop_ || maintenance_kick_;
        });
        if (maintenance_stop_) break;
        lock.unlock();
        for (int pass = 0; pass < 4; ++pass) {
            mvcc_manager_.gc_retired_versions();
            // force=true：绕过"watermark 未前进"门控——abort 清理过的失效登记
            // （链上未提交标记已移除 → chain_all_settled 判据成立）即使水位冻结
            // 也可安全剔除；settle 判据保守，不引入错误剔除。
            if (mvcc_manager_.sweep_unsettled_sets(
                    running_txns_.GetWatermark(),
                    MvccManager::kSweepBudgetPerCall,
                    /*force=*/true)) {
                break;   // 预算未耗尽：本 tick 已完整收敛
            }
        }
        lock.lock();
    }
}

/**
 * @description: 事务的开始方法
 * @return {Transaction*} 开始事务的指针
 * @param {Transaction*} txn 事务指针，空指针代表需要创建新事务，否则开始已有事务
 * @param {LogManager*} log_manager 日志管理器指针
 */
Transaction * TransactionManager::begin(Transaction* txn, LogManager* log_manager) {
    if (txn == nullptr) {
        txn_id_t txn_id = next_txn_id_++;
        txn = new Transaction(txn_id);
        txn->set_state(TransactionState::DEFAULT);
        
        std::unique_lock<std::mutex> lock(latch_);
        txn_map[txn_id] = txn;
    } else {
        txn->set_state(TransactionState::DEFAULT);
        
        std::unique_lock<std::mutex> lock(latch_);
        txn_map[txn->get_transaction_id()] = txn;
    }

    // 对齐：checkpoint 请求标志检查与 gate 共享锁获取是同一原子入场操作。
    // 一旦 checkpoint 请求屏障，本事务在 checkpoint_request_latch_ 临界区内等待
    // checkpoint_requested_ 复位，期间新事务无法挤入，存量事务排空后 checkpoint
    // 才取得独占 gate（无活跃事务窗口）。
    {
        std::unique_lock<std::mutex> request_lock(checkpoint_request_latch_);
        checkpoint_request_cv_.wait(
            request_lock, [this] { return !checkpoint_requested_; });
        txn->acquire_checkpoint_guard(checkpoint_gate_);
    }
    
    // MVCC: 设置事务开始时间戳和活跃事务快照
    // 注意：必须无条件执行，因为事务的隔离级别在 begin() 之后才由调用方设置
    // C1：与 commit() 的"取号→发布→移出活跃集"共用 stmt_cc_latch_ 作为最外层锁，
    // 使"取快照"与"提交发布"互斥——读者不可能观察到"已设 create_ts 但仍在活跃集"
    // 的提交中间态（否则会把已提交事务误判为活跃而漏读，见 commit() 的对应说明）。
    std::lock_guard<std::mutex> cc(stmt_cc_latch_);
    // 快照 = 最后已发布提交时间戳（对齐 read_ts = last_commit_ts）。
    // 与 commit() 在同一临界区内推进 last_commit_ts，读者永远只看到"提交前缀"；
    // 可见性为含边界（create_ts <= start_ts 可见），杜绝 start_ts 恰好落在并发
    // 提交 commit_ts 上导致的边界洞（该版本不可见而其旧版本已被 GC 回收 → 点查 0 行）。
    txn->set_start_ts(last_commit_ts_.load());
    txn->set_active_at_begin(mvcc_manager_.get_active_txns_snapshot());
    // B3-2：先登记 Watermark（current_reads_），再登记 MvccManager 活跃集合。
    // 顺序保证 current_reads_ 恒为 MvccManager 活跃 start_ts 的超集，
    // 使 get_min_active_start_ts() 返回保守下界（任何已 begin 未结束的事务都在集合内）。
    running_txns_.AddTxn(txn->get_start_ts());
    mvcc_manager_.add_active_txn_with_ts(txn->get_transaction_id(), txn->get_start_ts());
    
    // SSI: 注册事务开始时间戳，用于 on_write 中判断 rw 依赖的可见性
    ssi_manager_.register_txn_start(txn->get_transaction_id(), txn->get_start_ts());
    
    // WAL: 写BEGIN日志
    if (log_manager != nullptr) {
        BeginLogRecord log_rec(txn->get_transaction_id());
        log_rec.prev_lsn_ = txn->get_prev_lsn();
        lsn_t lsn = log_manager->add_log_to_buffer(&log_rec);
        txn->set_prev_lsn(lsn);
    }
    
    return txn;
}

/**
 * @description: 事务的提交方法
 * @param {Transaction*} txn 需要提交的事务
 * @param {LogManager*} log_manager 日志管理器指针
 */
void TransactionManager::commit(Transaction* txn, LogManager* log_manager) {
    if (txn == nullptr) {
        return;
    }
    
    // WAL: 写 COMMIT 日志，并在发布版本之前完成稳定化（fdatasync）。
    //
    // 持久化审计契约（决赛强制）：COMMIT 成功应答前，对应 WAL commit record 必须
    // 已落盘。更进一步，**版本发布（MVCC commit_versions + last_commit_ts 推进，
    // 即"对 live 查询可见"的临界点）必须发生在落盘之后**：
    // 若版本先发布而日志未落盘，崩溃落在"版本已发布 → fdatasync 完成"窗口内的
    // 事务会出现"崩溃前 live 查询可见其效果、崩溃后恢复全部丢失"（post-crash
    // 检查失败：Stock order_cnt expected=6/actual=0、SUM 系统性偏低）。并行档位
    // 下该窗口被组提交等待窗 + 慢盘 fdatasync 拉长到毫秒级，而 live 查询可自由
    // 插入，因此只在并行下暴露；串行档位窗口≈0 所以无错。
    //  src-68c3 的 coordinate_durable_commit 保证同样的"先落盘后发布"。
    //
    // 组提交由 flush_and_sync() 内部实现：多个并发事务的 commit record 可能被同一次
    // write + fdatasync 覆盖，但每个事务在自己 ACK 之前都已确认同步完成。
    //
    // 【性能】只读事务不写 COMMIT 日志也不同步刷盘（对齐  的
    // has_writes 判断，见其 commit L284-304）：只读事务没有可恢复的写效果，WAL
    // 无需记录其提交。Payment/NewOrder 热点下 32 连接高提交率，若每条 commit 都
    // fdatasync，云端慢盘上 WAL I/O 会成为批次响应延迟的瓶颈（warmup 60s 超时）；
    // 只读批次跳过刷盘后，fsync 频率与真实写事务数成正比而非与总事务数成正比。
    const bool has_writes = txn->get_write_set() != nullptr && !txn->get_write_set()->empty();
    if (log_manager != nullptr && has_writes) {
        CommitLogRecord log_rec(txn->get_transaction_id());
        log_rec.prev_lsn_ = txn->get_prev_lsn();
        lsn_t lsn = log_manager->add_log_to_buffer(&log_rec);
        txn->set_prev_lsn(lsn);
        // 关键：先落盘，再发布版本。flush_and_sync() 走组提交（writer_loop 等待窗
        // 合并多事务的 fsync），阻塞等待本事务 commit record 及其之前全部数据记录
        // 落盘后才返回。落盘先于版本发布保证：任何被 live 查询（last_commit_ts）
        // 观察到的事务，其 WAL 日志必然已持久化，崩溃恢复后 redo 必然重放，
        // 不会出现"live 可见但恢复丢失"。
        log_manager->flush_and_sync();
    }
    
    // MVCC: 分配提交时间戳并提交所有版本
    // 重要：必须先 commit_versions（设置 create_ts/delete_ts）再 remove_active_txn。
    // 否则有竞态：在 remove 后、commit 前，并发事务的 mark_delete 会看到
    // "create_ts == INVALID_TS 且 created_by 不活跃"的版本，误判为已 abort 版本而跳过，
    // 导致写写冲突漏检（Lost Update）。
    // C1：取号→发布→移出活跃集→推进水位 用 stmt_cc_latch_ 包成原子段（最外层锁，
    // 内部只取 mvcc 各分片锁/latch_，不会死锁）。与 begin() 的快照段互斥后：
    //   1) 提交严格按 commit_ts 顺序发布，读者看到的永远是提交前缀（不会"读到较新提交
    //      却缺较老提交"）；
    //   2) 读者 begin 不可能插入"已发布但仍在活跃集"的中间态。
    timestamp_t commit_ts;
    {
        std::lock_guard<std::mutex> cc(stmt_cc_latch_);
        commit_ts = mvcc_manager_.alloc_commit_ts();
        mvcc_manager_.commit_versions(txn->get_transaction_id(), commit_ts);
        mvcc_manager_.remove_active_txn(txn->get_transaction_id());
        // B3-2：单临界区内"推进提交前沿 + 移除结束事务"（FinishTxn），
        // 避免先移除导致水位回退再推进的中间态。放在 remove_active_txn 之后，
        // 使 current_reads_ 仍为活跃集合的超集（水位保守下界不变）。
        running_txns_.FinishTxn(txn->get_start_ts(), commit_ts);
        // SSI: 标记事务已提交（传入提交时间戳供危险结构检测）
        ssi_manager_.commit_txn(txn->get_transaction_id(), commit_ts);
        // 对齐：版本发布完成后推进"最后已发布提交时间戳"。
        // 必须在 commit_versions（已把 create_ts/delete_ts 落库）之后，
        // 使任何新 begin 的快照都能看到 <= 该 ts 的全部已提交版本。
        last_commit_ts_.store(commit_ts, std::memory_order_release);
    }

    // P3：sweep/GC 已移出 commit 路径（commit 只做水位登记 + 轻量唤醒后台维护线程）。
    // 旧实现在此同步执行 gc_retired_versions + sweep_unsettled_sets，有两个问题：
    //   1) 重试风暴期间事务不提交 → 无人跑 sweep → abort 残留的失效登记无限堆积；
    //   2) 每次 commit 都做 O(预算) 的集合收敛，在 32 连接高提交率下叠加为明显开销。
    // 后台线程（maintenance_loop）每 tick 用 force=true 按当前水位强制收敛，
    // 消除"无提交 → 无人 sweep"的停摆窗口；settle 判据保守（只在链完全稳定时
    // 剔除），force 不引入错误剔除。commit 侧只唤醒线程，不阻塞。
    notify_maintenance();
    
    // 释放所有锁
    auto lock_set = txn->get_lock_set();
    for (auto &lock_id : *lock_set) {
        lock_manager_->unlock(txn, lock_id);
    }
    
    // 清空锁集和写集
    lock_set->clear();
    // delete 所有 WriteRecord，防止内存泄漏（abort 路径已在回滚循环中 delete）
    {
        auto write_set = txn->get_write_set();
        for (auto* wr : *write_set) {
            delete wr;
        }
        write_set->clear();
    }
    
    // 更新事务状态（commit record 的 fdatasync 已在版本发布之前完成，见 commit 头部）。
    txn->set_state(TransactionState::COMMITTED);

    // 对齐：事务结束时释放 checkpoint gate 共享锁，
    // 使等待排空的 checkpoint 能拿到独占锁继续推进。
    txn->release_checkpoint_guard();
}

/**
 * @description: 事务的终止（回滚）方法
 * @param {Transaction *} txn 需要回滚的事务
 * @param {LogManager} *log_manager 日志管理器指针
 */
void TransactionManager::abort(Transaction * txn, LogManager *log_manager) {
    if (txn == nullptr) {
        return;
    }
    
    // MVCC: 立即标记事务为 aborting，使并发事务在写写冲突检测中不再视其为活跃冲突方。
    // 这防止"死锁"：若 T1 已因冲突即将 abort，T2 不应再因 T1 的标记而冲突。
    mvcc_manager_.mark_aborting(txn->get_transaction_id());
    
    // WAL: 写ABORT日志
    if (log_manager != nullptr) {
        AbortLogRecord log_rec(txn->get_transaction_id());
        log_rec.prev_lsn_ = txn->get_prev_lsn();
        lsn_t lsn = log_manager->add_log_to_buffer(&log_rec);
        txn->set_prev_lsn(lsn);
    }
    
    // 1. 回滚所有写操作（从后往前）
    auto write_set = txn->get_write_set();
    while (!write_set->empty()) {
        WriteRecord *write_rec = write_set->back();
        write_set->pop_back();
        
        if (write_rec == nullptr) continue;
        
        std::string tab_name = write_rec->GetTableName();
        RmFileHandle *fh = sm_manager_->fhs_[tab_name].get();
        TabMeta &tab = sm_manager_->db_.get_table(tab_name);
        
        switch (write_rec->GetWriteType()) {
            case WType::INSERT_TUPLE: {
                // 回滚插入：先从索引删除，再删除记录
                Rid rid = write_rec->GetRid();
                auto rec = fh->get_record(rid, nullptr);
                
                // 从索引中删除
                for (auto &index : tab.indexes) {
                    auto ih = sm_manager_->ihs_.at(
                        sm_manager_->get_ix_manager()->get_index_name(tab_name, index.cols)).get();
                    char* key = new char[index.col_tot_len];
                    int offset = 0;
                    for (size_t i = 0; i < (size_t)index.col_num; ++i) {
                        memcpy(key + offset, rec->data + index.cols[i].offset, index.cols[i].len);
                        offset += index.cols[i].len;
                    }
                    ih->delete_entry(key, rid, nullptr);
                    delete[] key;
                }
                
                // 删除记录
                fh->delete_record(rid, nullptr);
                break;
            }
            case WType::DELETE_TUPLE: {
                // 回滚删除：重新插入记录和索引
                Rid rid = write_rec->GetRid();
                RmRecord &old_rec = write_rec->GetRecord();
                
                // 重新插入记录到原位置
                fh->insert_record(rid, old_rec.data);
                
                // 重新插入索引
                for (auto &index : tab.indexes) {
                    auto ih = sm_manager_->ihs_.at(
                        sm_manager_->get_ix_manager()->get_index_name(tab_name, index.cols)).get();
                    char* key = new char[index.col_tot_len];
                    int offset = 0;
                    for (size_t i = 0; i < (size_t)index.col_num; ++i) {
                        memcpy(key + offset, old_rec.data + index.cols[i].offset, index.cols[i].len);
                        offset += index.cols[i].len;
                    }
                    ih->insert_entry(key, rid, nullptr);
                    delete[] key;
                }
                break;
            }
            case WType::UPDATE_TUPLE: {
                // 回滚更新：恢复原始记录
                Rid rid = write_rec->GetRid();
                RmRecord &old_rec = write_rec->GetRecord();
                
                // 获取当前记录（更新后的），从索引中删除
                auto cur_rec = fh->get_record(rid, nullptr);

                // ---- 调试日志：district 回滚覆盖前的 pre-image 与当前物理值（RMDB_MVCC_DEBUG=1 启用）----
                if (mvcc_debug_on() && tab_name == "district") {
                    int pre = -1, curv = -1;
                    memcpy(&pre, old_rec.data + 97, 4);
                    if (cur_rec != nullptr) memcpy(&curv, cur_rec->data + 97, 4);
                    std::cerr << "[ABORT-UPD] txn=" << txn->get_transaction_id()
                              << " district rid=(" << rid.page_no << "," << rid.slot_no << ")"
                              << " pre=" << pre << " cur=" << curv << std::endl;
                }

                // first-committer-wins 判定：仅当当前物理记录仍等于本事务写入的 post-image
                // （即本事务是最后写入者）时才执行物理回滚；否则说明其他事务已提交覆盖，
                // 无条件回滚会把已提交值覆盖掉（Lost Update）。本事务持行锁期间无人能物理
                // 改写，故正常路径恒等，此判定是防御性安全网（覆盖异常/中间态路径）。
                if (cur_rec == nullptr) break;
                if (write_rec->HasPostRecord()) {
                    RmRecord &post_rec = write_rec->GetPostRecord();
                    if (memcmp(cur_rec->data, post_rec.data, fh->get_file_hdr().record_size) != 0) {
                        break;  // 本事务不是最后写入者：跳过回滚，让已提交者胜出
                    }
                }

                // 仅对键变化的索引做删/插维护：与 UpdateExecutor 的索引维护策略一致。
                // 键未变的索引（district/stock 更新非索引列）条目从未被删除，无需触碰，
                // 避免 abort 路径重新引入“删除→插入”的索引条目短暂消失窗口。
                std::vector<int> idx_changed(tab.indexes.size(), 0);
                for (size_t ki = 0; ki < tab.indexes.size(); ++ki) {
                    auto &index = tab.indexes[ki];
                    int offset = 0;
                    char* cur_key = new char[index.col_tot_len];
                    char* old_key = new char[index.col_tot_len];
                    for (size_t i = 0; i < (size_t)index.col_num; ++i) {
                        memcpy(cur_key + offset, cur_rec->data + index.cols[i].offset, index.cols[i].len);
                        memcpy(old_key + offset, old_rec.data + index.cols[i].offset, index.cols[i].len);
                        offset += index.cols[i].len;
                    }
                    idx_changed[ki] = (memcmp(cur_key, old_key, index.col_tot_len) != 0);
                    if (idx_changed[ki]) {
                        auto ih = sm_manager_->ihs_.at(
                            sm_manager_->get_ix_manager()->get_index_name(tab_name, index.cols)).get();
                        ih->delete_entry(cur_key, rid, nullptr);
                    }
                    delete[] cur_key;
                    delete[] old_key;
                }
                
                // 恢复原始记录
                fh->update_record(rid, old_rec.data, nullptr);
                
                // 将原始记录插回索引（仅键变化的索引）
                for (size_t ki = 0; ki < tab.indexes.size(); ++ki) {
                    if (!idx_changed[ki]) continue;
                    auto &index = tab.indexes[ki];
                    auto ih = sm_manager_->ihs_.at(
                        sm_manager_->get_ix_manager()->get_index_name(tab_name, index.cols)).get();
                    char* old_key = new char[index.col_tot_len];
                    int offset = 0;
                    for (size_t i = 0; i < (size_t)index.col_num; ++i) {
                        memcpy(old_key + offset, old_rec.data + index.cols[i].offset, index.cols[i].len);
                        offset += index.cols[i].len;
                    }
                    ih->insert_entry(old_key, rid, nullptr);
                    delete[] old_key;
                }
                break;
            }
            default:
                break;
        }
        delete write_rec;
    }
    
    // 2. 释放所有锁
    auto lock_set = txn->get_lock_set();
    for (auto &lock_id : *lock_set) {
        lock_manager_->unlock(txn, lock_id);
    }
    
    // 3. 清空事务相关资源
    lock_set->clear();
    write_set->clear();
    
    // 4. 【性能】ABORT 记录不立即同步刷盘（对齐 ，其 abort
    //    只在有写时才 add_log_to_buffer，从不立刻 fdatasync）：
    //    ABORT 记录进入日志缓冲即可，由后续 commit 的组提交 flush 或缓冲满时顺带落盘。
    //    正确性论证：恢复 analyze 阶段把"有 begin 但无 commit"的事务一律加入
    //    undo_list_（ABORT 记录不会将其移出，见 log_recovery.cpp analyze 的 ABORT
    //    分支），且本事务的物理回滚只发生在内存页上，磁盘上残留的写效果由恢复
    //    undo 幂等撤销 → ABORT 记录是否即时落盘不影响崩溃一致性。
    //    性能论证：Payment 热点（32 连接打同一 warehouse/district 行）下写冲突
    //    abort 率极高（>90%），每次 abort 一次 fdatasync 会把云端磁盘 I/O 打满，
    //    批次响应排队 → warmup 60s 超时（本轮云端失败签名）。去掉后 abort 风暴
    //    的成本只剩内存操作，WAL fsync 频率由"提交率"决定而非"abort 率"。
    
    // 5. MVCC: 撤销所有版本修改
    // C1：与 begin/commit 共用 stmt_cc_latch_ 作为最外层锁。abort 的版本清理
    // （abort_versions）与活跃事务移除（remove_active_txn）放进同一临界区，使
    // "活跃集合读取"（mark_delete 的活跃性判定快照 / commit_versions 的
    // no_concurrent_txns 裁剪判定）与"abort 清理版本链"互斥——对齐
    //  的 abort 在 mvcc_latch_ 下完成整段 MVCC 清理的语义，消除
    // "abort 清除删除标记/移除版本 与 并发 commit 内联裁剪判定"之间的竞态窗口
    // （该窗口可能让提交者误判 no_concurrent_txns 而裁剪掉读者仍可见的层，
    // 引发点查 0 行 → abort 风暴）。锁序：本锁恒为最外层，内部只取各分片锁/
    // latch_，与 commit 路径同序，不会死锁。
    {
        std::lock_guard<std::mutex> cc(stmt_cc_latch_);
        mvcc_manager_.abort_versions(txn->get_transaction_id());
        mvcc_manager_.remove_active_txn(txn->get_transaction_id());
        // B3-2：从 Watermark 中移除已结束事务（放 remove_active_txn 之后，
        // 保持 current_reads_ 为活跃集合超集，水位保守下界不变）。
        running_txns_.RemoveTxn(txn->get_start_ts());
    }
    
    // 6. SSI: 清理事务的读写集和依赖关系
    ssi_manager_.cleanup_txn(txn->get_transaction_id());
    
    // 7. 更新事务状态
    txn->set_state(TransactionState::ABORTED);

    // 对齐：事务结束时释放 checkpoint gate 共享锁，
    // 使等待排空的 checkpoint 能拿到独占锁继续推进。
    txn->release_checkpoint_guard();
}