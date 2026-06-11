/* MVCC 版本管理器
 * 管理记录的多版本，支持快照读、写写冲突检测
 */

#pragma once

#include <map>
#include <vector>
#include <set>
#include <mutex>
#include <atomic>
#include <memory>
#include <string>
#include <algorithm>

#include "common/config.h"
#include "record/rm_defs.h"
#include "defs.h"

// 记录版本
struct RecordVersion {
    RmRecord data;              // 记录数据
    timestamp_t create_ts;      // 创建时间戳 (提交后设置, 未提交时=INVALID_TS)
    timestamp_t delete_ts;      // 删除时间戳 (INVALID_TS=未删除)
    txn_id_t created_by;        // 创建此版本的事务ID
    txn_id_t deleted_by;        // 标记删除此版本的事务ID (INVALID_TXN_ID=未删除)
    
    RecordVersion() : create_ts(INVALID_TS), delete_ts(INVALID_TS), 
                      created_by(INVALID_TXN_ID), deleted_by(INVALID_TXN_ID) {}
    
    RecordVersion(const RmRecord& rec, txn_id_t creator)
        : data(rec), create_ts(INVALID_TS), delete_ts(INVALID_TS),
          created_by(creator), deleted_by(INVALID_TXN_ID) {}
};

// Rid 比较器 (用于 map 的 key)
struct RidCompare {
    bool operator()(const Rid& a, const Rid& b) const {
        if (a.page_no != b.page_no) return a.page_no < b.page_no;
        return a.slot_no < b.slot_no;
    }
};

class MvccManager {
public:
    MvccManager() : next_ts_(1) {}
    
    // ========== 时间戳管理 ==========
    
    // 获取当前时间戳（用于事务 begin 时的快照）
    timestamp_t get_current_ts() {
        return next_ts_.load();
    }
    
    // 分配新的提交时间戳
    timestamp_t alloc_commit_ts() {
        return next_ts_.fetch_add(1);
    }
    
    // ========== 活跃事务管理 ==========
    
    void add_active_txn(txn_id_t txn_id) {
        std::lock_guard<std::mutex> lock(latch_);
        active_txns_.insert(txn_id);
    }
    
    void remove_active_txn(txn_id_t txn_id) {
        std::lock_guard<std::mutex> lock(latch_);
        active_txns_.erase(txn_id);
    }
    
    bool is_txn_active(txn_id_t txn_id) {
        std::lock_guard<std::mutex> lock(latch_);
        return active_txns_.count(txn_id) > 0;
    }
    
    // 不加锁版本（在已持有 version_latch_ 时使用）
    bool is_txn_active_nolock(txn_id_t txn_id) {
        std::lock_guard<std::mutex> lock(latch_);
        return active_txns_.count(txn_id) > 0;
    }
    
    // 获取当前活跃事务集合的快照
    std::set<txn_id_t> get_active_txns_snapshot() {
        std::lock_guard<std::mutex> lock(latch_);
        return active_txns_;
    }
    
    // ========== 版本链管理 ==========
    
    // INSERT: 创建新版本
    void create_version(const std::string& tab_name, const Rid& rid, 
                       const RmRecord& data, txn_id_t txn_id) {
        std::lock_guard<std::mutex> lock(version_latch_);
        RecordVersion ver(data, txn_id);
        version_store_[tab_name][rid].push_back(ver);
    }
    
    // DELETE: 标记版本为删除
    // 返回 true 表示成功，false 表示写写冲突
    bool mark_delete(const std::string& tab_name, const Rid& rid, 
                    txn_id_t txn_id, timestamp_t start_ts,
                    const std::set<txn_id_t>& active_at_begin) {
        std::lock_guard<std::mutex> lock(version_latch_);
        auto& versions = version_store_[tab_name][rid];
        
        if (versions.empty()) {
            // 没有版本链信息（旧数据），创建一个占位版本并标记删除
            RecordVersion placeholder;
            placeholder.create_ts = 0;  // 表示在所有事务之前已存在
            placeholder.created_by = INVALID_TXN_ID;
            placeholder.deleted_by = txn_id;
            versions.push_back(placeholder);
            return true;
        }
        
        // 找到最新版本（最后一个未被删除的）
        for (int i = versions.size() - 1; i >= 0; i--) {
            auto& ver = versions[i];
            
            // 跳过已被其他事务删除且已提交的版本
            if (ver.deleted_by != INVALID_TXN_ID && ver.deleted_by != txn_id) {
                if (is_txn_active_nolock(ver.deleted_by)) {
                    // 其他活跃事务正在删除/修改 → 写写冲突
                    return false;
                }
                // 已提交的删除，检查下一个版本
                continue;
            }
            
            // 找到当前有效版本
            if (ver.created_by == txn_id) {
                // 自己创建的版本，直接标记删除
                ver.deleted_by = txn_id;
                return true;
            }
            
            // 其他事务创建的版本
            if (ver.created_by != INVALID_TXN_ID && is_txn_active_nolock(ver.created_by)) {
                // 由其他活跃事务创建但未提交 → 写写冲突
                return false;
            }
            
            // 已提交的版本，检查是否在当前事务开始之后提交
            if (ver.create_ts != INVALID_TS && ver.create_ts > start_ts) {
                // 在当前事务开始之后由其他事务提交 → 写写冲突（基于旧快照写）
                return false;
            }
            
            // 可以修改
            ver.deleted_by = txn_id;
            return true;
        }
        
        return true;
    }
    
    // UPDATE 的写写冲突检测（等同于 DELETE 的检测）
    bool check_write_conflict(const std::string& tab_name, const Rid& rid,
                             txn_id_t txn_id, timestamp_t start_ts,
                             const std::set<txn_id_t>& active_at_begin) {
        std::lock_guard<std::mutex> lock(version_latch_);
        auto it = version_store_.find(tab_name);
        if (it == version_store_.end()) return true;
        
        auto rid_it = it->second.find(rid);
        if (rid_it == it->second.end()) return true;
        
        auto& versions = rid_it->second;
        if (versions.empty()) return true;
        
        // 检查最新版本
        for (int i = versions.size() - 1; i >= 0; i--) {
            auto& ver = versions[i];
            
            if (ver.deleted_by != INVALID_TXN_ID && ver.deleted_by != txn_id) {
                if (is_txn_active(ver.deleted_by)) {
                    return false;  // 写写冲突
                }
                continue;
            }
            
            if (ver.created_by == txn_id) {
                return true;  // 自己的版本
            }
            
            if (ver.created_by != INVALID_TXN_ID && is_txn_active(ver.created_by)) {
                return false;  // 其他活跃事务未提交的写入
            }
            
            if (ver.create_ts != INVALID_TS && ver.create_ts > start_ts) {
                return false;  // 在当前事务开始之后的提交
            }
            
            return true;
        }
        return true;
    }
    
    // COMMIT: 将事务的所有版本设置提交时间戳
    void commit_versions(txn_id_t txn_id, timestamp_t commit_ts) {
        std::lock_guard<std::mutex> lock(version_latch_);
        for (auto& [tab_name, rid_map] : version_store_) {
            for (auto& [rid, versions] : rid_map) {
                for (auto& ver : versions) {
                    if (ver.created_by == txn_id && ver.create_ts == INVALID_TS) {
                        ver.create_ts = commit_ts;
                    }
                    if (ver.deleted_by == txn_id && ver.delete_ts == INVALID_TS) {
                        ver.delete_ts = commit_ts;
                    }
                }
            }
        }
    }
    
    // ABORT: 撤销事务的所有版本修改
    void abort_versions(txn_id_t txn_id) {
        std::lock_guard<std::mutex> lock(version_latch_);
        for (auto& [tab_name, rid_map] : version_store_) {
            for (auto& [rid, versions] : rid_map) {
                // 移除该事务创建的版本
                versions.erase(
                    std::remove_if(versions.begin(), versions.end(),
                        [txn_id](const RecordVersion& v) { return v.created_by == txn_id; }),
                    versions.end());
                
                // 清除该事务的删除标记
                for (auto& ver : versions) {
                    if (ver.deleted_by == txn_id) {
                        ver.deleted_by = INVALID_TXN_ID;
                        ver.delete_ts = INVALID_TS;
                    }
                }
            }
        }
    }
    
    // ========== 可见性判断 ==========
    
    /**
     * 获取对事务T可见的记录版本
     * result: 0=无版本链信息(从物理文件读), 1=可见(数据在out_record中), -1=不可见
     */
    int get_visible_version(const std::string& tab_name, const Rid& rid,
                           txn_id_t txn_id, timestamp_t start_ts,
                           const std::set<txn_id_t>& active_at_begin,
                           std::unique_ptr<RmRecord>& out_record) {
        std::lock_guard<std::mutex> lock(version_latch_);
        auto it = version_store_.find(tab_name);
        if (it == version_store_.end()) {
            return 0;  // 无版本链信息，从物理文件读
        }
        
        auto rid_it = it->second.find(rid);
        if (rid_it == it->second.end()) {
            return 0;  // 无版本链信息
        }
        
        auto& versions = rid_it->second;
        if (versions.empty()) return 0;
        
        // 从最新版本向旧版本遍历，找到第一个对当前事务可见的版本
        for (int i = versions.size() - 1; i >= 0; i--) {
            auto& ver = versions[i];
            
            std::cerr << "  MVCC ver[" << i << "]: created_by=" << ver.created_by 
                      << " create_ts=" << ver.create_ts
                      << " deleted_by=" << ver.deleted_by
                      << " delete_ts=" << ver.delete_ts
                      << " data_size=" << ver.data.size << std::endl;
            
            // 规则1: 自己创建的版本
            if (ver.created_by == txn_id) {
                if (ver.deleted_by == INVALID_TXN_ID) {
                    out_record = std::make_unique<RmRecord>(ver.data);
                    return 1;
                }
                if (ver.deleted_by == txn_id) {
                    continue;
                }
                out_record = std::make_unique<RmRecord>(ver.data);
                return 1;
            }
            
            // 规则2: 其他事务创建的版本
            if (ver.create_ts == INVALID_TS) {
                continue;
            }
            
            if (ver.create_ts >= start_ts) continue;
            
            if (ver.created_by != INVALID_TXN_ID && active_at_begin.count(ver.created_by)) continue;
            
            // 检查是否被删除
            if (ver.deleted_by == INVALID_TXN_ID) {
                out_record = std::make_unique<RmRecord>(ver.data);
                return 1;
            }
            if (ver.deleted_by == txn_id) {
                return -1;
            }
            if (ver.delete_ts == INVALID_TS) {
                out_record = std::make_unique<RmRecord>(ver.data);
                return 1;
            }
            if (ver.delete_ts >= start_ts) {
                out_record = std::make_unique<RmRecord>(ver.data);
                return 1;
            }
            if (active_at_begin.count(ver.deleted_by)) {
                out_record = std::make_unique<RmRecord>(ver.data);
                return 1;
            }
            return -1;
        }
        
        return -1;
    }
    
    // 简化版可见性判断
    bool is_visible(const std::string& tab_name, const Rid& rid,
                   txn_id_t txn_id, timestamp_t start_ts,
                   const std::set<txn_id_t>& active_at_begin) {
        std::unique_ptr<RmRecord> dummy;
        int result = get_visible_version(tab_name, rid, txn_id, start_ts, active_at_begin, dummy);
        return result >= 0;
    }

private:
    std::atomic<timestamp_t> next_ts_;   // 下一个可用的时间戳
    std::set<txn_id_t> active_txns_;     // 活跃事务集合
    std::mutex latch_;                   // 保护 active_txns_
    
    // 版本存储: table_name → (rid → version_chain)
    std::map<std::string, std::map<Rid, std::vector<RecordVersion>, RidCompare>> version_store_;
    std::mutex version_latch_;           // 保护 version_store_
};
