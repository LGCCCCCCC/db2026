/* SSI (Serializable Snapshot Isolation) 管理器
 * 负责跟踪读写集、谓词读、rw反依赖和危险结构检测
 */

#pragma once

#include <map>
#include <set>
#include <vector>
#include <mutex>
#include <string>
#include <algorithm>
#include <cstring>

#include "common/config.h"
#include "common/common.h"
#include "record/rm_defs.h"
#include "defs.h"

// 谓词读记录
struct PredicateRead {
    std::string tab_name;
    std::vector<Condition> conditions;  // 查询条件（空=全表扫描）
};

// Rid 比较器
struct SsiRidCompare {
    bool operator()(const Rid& a, const Rid& b) const {
        if (a.page_no != b.page_no) return a.page_no < b.page_no;
        return a.slot_no < b.slot_no;
    }
};

class SsiManager {
public:
    SsiManager() = default;
    
    // ========== 读集合管理 ==========
    
    // 记录事务读了某条记录
    void add_read_record(txn_id_t txn_id, const std::string& tab_name, const Rid& rid) {
        std::lock_guard<std::mutex> lock(latch_);
        read_sets_[txn_id].insert({tab_name, rid});
        // 反向索引：记录被哪些事务读过
        record_readers_[{tab_name, rid}].insert(txn_id);
    }
    
    // 记录谓词读
    void add_predicate_read(txn_id_t txn_id, const std::string& tab_name, 
                           const std::vector<Condition>& conditions) {
        std::lock_guard<std::mutex> lock(latch_);
        PredicateRead pr;
        pr.tab_name = tab_name;
        pr.conditions = conditions;
        predicate_reads_[txn_id].push_back(pr);
    }
    
    // ========== 写集合管理 ==========
    
    void add_write_record(txn_id_t txn_id, const std::string& tab_name, const Rid& rid) {
        std::lock_guard<std::mutex> lock(latch_);
        write_sets_[txn_id].insert({tab_name, rid});
    }
    
    // ========== rw 反依赖管理 ==========
    
    /**
     * 写操作时检查：其他事务是否读过被影响的记录
     * 如果是，建立 reader ->rw current_writer 的反依赖
     * 
     * @param writer_txn_id 当前执行写操作的事务
     * @param tab_name 表名
     * @param rid 被写记录
     * @return 如果形成SSI危险结构，返回true（需要abort当前事务）
     */
    bool check_write_creates_dependency(txn_id_t writer_txn_id, 
                                        const std::string& tab_name,
                                        const Rid& rid) {
        std::lock_guard<std::mutex> lock(latch_);
        
        // 检查1: 其他事务是否直接读过这条记录
        auto rec_key = std::make_pair(tab_name, rid);
        if (record_readers_.count(rec_key)) {
            for (txn_id_t reader_id : record_readers_[rec_key]) {
                if (reader_id == writer_txn_id) continue;
                if (aborted_txns_.count(reader_id)) continue;
                
                // 建立 reader ->rw writer
                add_rw_dependency(reader_id, writer_txn_id);
                
                // 检查危险结构
                if (check_dangerous_structure(writer_txn_id)) {
                    return true;
                }
            }
        }
        
        // 检查2: 其他事务的谓词读是否涵盖这条记录
        // 简化实现：如果其他事务对同一表有谓词读，保守地认为匹配
        for (auto& [txn_id, predicates] : predicate_reads_) {
            if (txn_id == writer_txn_id) continue;
            if (aborted_txns_.count(txn_id)) continue;
            
            for (auto& pr : predicates) {
                if (pr.tab_name != tab_name) continue;
                
                // 建立 reader(txn_id) ->rw writer(writer_txn_id)
                add_rw_dependency(txn_id, writer_txn_id);
                
                if (check_dangerous_structure(writer_txn_id)) {
                    return true;
                }
                break;  // 同一事务只需建立一次
            }
        }
        
        return false;
    }
    
    /**
     * 读操作时检查：是否有其他事务已写入但当前快照不可见的记录
     * 如果是，建立 current_reader ->rw writer 的反依赖
     * 
     * @param reader_txn_id 当前执行读操作的事务
     * @param tab_name 表名
     * @param start_ts 读事务的开始时间戳
     * @return 如果形成SSI危险结构，返回true
     */
    bool check_read_creates_dependency(txn_id_t reader_txn_id,
                                       const std::string& tab_name,
                                       timestamp_t start_ts) {
        std::lock_guard<std::mutex> lock(latch_);
        
        // 检查其他事务的写集合中是否有对该表的写入
        for (auto& [writer_id, write_set] : write_sets_) {
            if (writer_id == reader_txn_id) continue;
            if (aborted_txns_.count(writer_id)) continue;
            
            for (auto& [ws_tab, ws_rid] : write_set) {
                if (ws_tab == tab_name) {
                    // 该写入对当前读事务不可见 → 建立 reader ->rw writer
                    add_rw_dependency(reader_txn_id, writer_id);
                    
                    if (check_dangerous_structure(reader_txn_id)) {
                        return true;
                    }
                    break;  // 同一个 writer 只需建立一次依赖
                }
            }
        }
        
        return false;
    }
    
    // ========== 事务清理 ==========
    
    void cleanup_txn(txn_id_t txn_id) {
        std::lock_guard<std::mutex> lock(latch_);
        
        aborted_txns_.insert(txn_id);
        
        // 清理读集合
        if (read_sets_.count(txn_id)) {
            for (auto& rec_key : read_sets_[txn_id]) {
                if (record_readers_.count(rec_key)) {
                    record_readers_[rec_key].erase(txn_id);
                }
            }
            read_sets_.erase(txn_id);
        }
        
        // 清理写集合
        write_sets_.erase(txn_id);
        
        // 清理谓词读
        predicate_reads_.erase(txn_id);
        
        // 清理 rw 依赖图中涉及此事务的边
        rw_in_edges_.erase(txn_id);
        rw_out_edges_.erase(txn_id);
        for (auto& [id, edges] : rw_in_edges_) {
            edges.erase(txn_id);
        }
        for (auto& [id, edges] : rw_out_edges_) {
            edges.erase(txn_id);
        }
    }
    
    // 事务提交时的清理（保留必要信息用于依赖检测）
    void commit_txn(txn_id_t txn_id) {
        // 提交后保留写集合和依赖信息（其他活跃事务可能需要）
        // 只清理读集合的反向索引
        std::lock_guard<std::mutex> lock(latch_);
        committed_txns_.insert(txn_id);
    }

private:
    // ========== rw 反依赖图 ==========
    
    // 添加一条 rw 反依赖: reader ->rw writer
    void add_rw_dependency(txn_id_t reader, txn_id_t writer) {
        rw_out_edges_[reader].insert(writer);  // reader 的出边
        rw_in_edges_[writer].insert(reader);   // writer 的入边
    }
    
    /**
     * 检查 SSI 危险结构
     * 危险结构: Tin ->rw Tpivot ->rw Tout
     * 条件: Tin = Tout，或 Tout 提交早于 Tin
     * 
     * @param current_txn 当前执行语句的事务（如果形成危险结构，这个事务会被abort）
     * @return true 如果形成危险结构
     */
    bool check_dangerous_structure(txn_id_t current_txn) {
        // 当前事务作为 Tpivot：检查是否有 Tin ->rw current_txn ->rw Tout
        // 其中 current_txn 有入边(in_edges)和出边(out_edges)
        if (rw_in_edges_.count(current_txn) && rw_out_edges_.count(current_txn)) {
            auto& in_edges = rw_in_edges_[current_txn];
            auto& out_edges = rw_out_edges_[current_txn];
            
            for (txn_id_t tin : in_edges) {
                if (aborted_txns_.count(tin)) continue;
                for (txn_id_t tout : out_edges) {
                    if (aborted_txns_.count(tout)) continue;
                    // 检查 Tin = Tout 或 Tout 提交早于 Tin
                    if (tin == tout) {
                        return true;  // 形成环
                    }
                    // Tout 已提交而 Tin 未提交 → Tout 提交早于 Tin
                    if (committed_txns_.count(tout) && !committed_txns_.count(tin)) {
                        return true;
                    }
                }
            }
        }
        
        // 当前事务作为 Tout: 检查是否有 Tin ->rw Tpivot ->rw current_txn
        if (rw_in_edges_.count(current_txn)) {
            for (txn_id_t pivot : rw_in_edges_[current_txn]) {
                if (aborted_txns_.count(pivot)) continue;
                if (rw_in_edges_.count(pivot)) {
                    for (txn_id_t tin : rw_in_edges_[pivot]) {
                        if (aborted_txns_.count(tin)) continue;
                        if (tin == current_txn) return true;
                        if (committed_txns_.count(current_txn) && !committed_txns_.count(tin)) {
                            return true;
                        }
                    }
                }
            }
        }
        
        // 当前事务作为 Tin: 检查是否有 current_txn ->rw Tpivot ->rw Tout
        if (rw_out_edges_.count(current_txn)) {
            for (txn_id_t pivot : rw_out_edges_[current_txn]) {
                if (aborted_txns_.count(pivot)) continue;
                if (rw_out_edges_.count(pivot)) {
                    for (txn_id_t tout : rw_out_edges_[pivot]) {
                        if (aborted_txns_.count(tout)) continue;
                        if (tout == current_txn) return true;
                        if (committed_txns_.count(tout) && !committed_txns_.count(current_txn)) {
                            return true;
                        }
                    }
                }
            }
        }
        
        return false;
    }
    
private:
    std::mutex latch_;
    
    // 读集合: txn_id → set<(tab_name, rid)>
    std::map<txn_id_t, std::set<std::pair<std::string, Rid>>> read_sets_;
    
    // 反向索引: (tab_name, rid) → set<reader_txn_id>
    std::map<std::pair<std::string, Rid>, std::set<txn_id_t>> record_readers_;
    
    // 写集合: txn_id → set<(tab_name, rid)>
    std::map<txn_id_t, std::set<std::pair<std::string, Rid>>> write_sets_;
    
    // 谓词读: txn_id → vector<PredicateRead>
    std::map<txn_id_t, std::vector<PredicateRead>> predicate_reads_;
    
    // rw 反依赖图
    // rw_out_edges_[A] = {B, C} 表示 A ->rw B, A ->rw C (A是reader)
    std::map<txn_id_t, std::set<txn_id_t>> rw_out_edges_;
    // rw_in_edges_[B] = {A} 表示 A ->rw B (B是writer)
    std::map<txn_id_t, std::set<txn_id_t>> rw_in_edges_;
    
    // 已提交和已回滚事务
    std::set<txn_id_t> committed_txns_;
    std::set<txn_id_t> aborted_txns_;
};
