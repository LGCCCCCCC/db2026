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
#include <vector>
#include <set>
#include <mutex>
#include <atomic>
#include <memory>
#include <string>
#include <cstring>
#include <algorithm>
#include <unordered_map>
#include <limits>
#include <functional>
#include <utility>

#include "common/config.h"
#include "record/rm_defs.h"
#include "defs.h"

struct RecordVersion {
    RmRecord data;
    timestamp_t create_ts;
    timestamp_t delete_ts;
    txn_id_t created_by;
    txn_id_t deleted_by;

    RecordVersion() : data(0), create_ts(INVALID_TS), delete_ts(INVALID_TS),
                      created_by(INVALID_TXN_ID), deleted_by(INVALID_TXN_ID) {}

    RecordVersion(const RmRecord& rec, txn_id_t creator)
        : data(rec), create_ts(INVALID_TS), delete_ts(INVALID_TS),
          created_by(creator), deleted_by(INVALID_TXN_ID) {}
};

struct RidCompare {
    bool operator()(const Rid& a, const Rid& b) const {
        if (a.page_no != b.page_no) return a.page_no < b.page_no;
        return a.slot_no < b.slot_no;
    }
};

class MvccManager {
public:
    MvccManager() : next_ts_(1) {}

    timestamp_t get_current_ts() { return next_ts_.load(); }

    timestamp_t alloc_commit_ts() { return next_ts_.fetch_add(1); }

    void add_active_txn(txn_id_t txn_id) {
        std::lock_guard<std::mutex> lock(latch_);
        active_txns_.insert(txn_id);
    }

    void add_active_txn_with_ts(txn_id_t txn_id, timestamp_t start_ts) {
        std::lock_guard<std::mutex> lock(latch_);
        active_txns_.insert(txn_id);
        txn_start_ts_[txn_id] = start_ts;
    }

    void remove_active_txn(txn_id_t txn_id) {
        std::lock_guard<std::mutex> lock(latch_);
        active_txns_.erase(txn_id);
        txn_start_ts_.erase(txn_id);
        aborting_txns_.erase(txn_id);
    }

    void mark_aborting(txn_id_t txn_id) {
        std::lock_guard<std::mutex> lock(latch_);
        aborting_txns_.insert(txn_id);
    }

    timestamp_t get_min_active_start_ts() const {
        std::lock_guard<std::mutex> lock(latch_);
        if (txn_start_ts_.empty()) return INVALID_TS;
        timestamp_t min_ts = std::numeric_limits<timestamp_t>::max();
        for (auto& [tid, ts] : txn_start_ts_) {
            if (ts < min_ts) min_ts = ts;
        }
        return min_ts;
    }

    bool is_txn_active(txn_id_t txn_id) const {
        std::lock_guard<std::mutex> lock(latch_);
        return active_txns_.count(txn_id) > 0;
    }

    std::set<txn_id_t> get_active_txns_snapshot() {
        std::lock_guard<std::mutex> lock(latch_);
        return active_txns_;
    }

    void clear_table_versions(const std::string& tab_name) {
        std::lock_guard<std::mutex> lock(version_latch_);
        version_store_.erase(tab_name);
        deleted_rids_.erase(tab_name);
    }

    void create_version(const std::string& tab_name, const Rid& rid,
                       const RmRecord& data, txn_id_t txn_id) {
        std::lock_guard<std::mutex> lock(version_latch_);
        RecordVersion ver(data, txn_id);
        version_store_[tab_name][rid].push_back(ver);
        txn_versions_[txn_id].emplace_back(tab_name, rid);
    }

    bool ww_conflict_abort(txn_id_t txn_id) {
        std::lock_guard<std::mutex> al(latch_);
        aborting_txns_.insert(txn_id);
        return false;
    }

    bool mark_delete(const std::string& tab_name, const Rid& rid,
                    txn_id_t txn_id, timestamp_t start_ts,
                    const std::set<txn_id_t>& active_at_begin,
                    const RmRecord* old_data = nullptr) {
        std::lock_guard<std::mutex> lock(version_latch_);
        auto& versions = version_store_[tab_name][rid];

        auto is_active_realtime = [&](txn_id_t tid) -> bool {
            std::lock_guard<std::mutex> al(latch_);
            return active_txns_.count(tid) > 0 && aborting_txns_.count(tid) == 0;
        };

        if (versions.empty()) {
            if (old_data != nullptr) {
                RecordVersion placeholder(*old_data, INVALID_TXN_ID);
                placeholder.create_ts = 0;
                placeholder.deleted_by = txn_id;
                versions.push_back(placeholder);
                txn_versions_[txn_id].emplace_back(tab_name, rid);
                deleted_rids_[tab_name].insert(rid);
            }
            return true;
        }

        for (int i = (int)versions.size() - 1; i >= 0; i--) {
            auto& ver = versions[i];

            if (ver.created_by == txn_id && ver.deleted_by == txn_id) continue;

            if (ver.created_by == txn_id && ver.deleted_by == INVALID_TXN_ID) {
                ver.deleted_by = txn_id;
                deleted_rids_[tab_name].insert(rid);
                return true;
            }

            if (ver.deleted_by != INVALID_TXN_ID && ver.deleted_by != txn_id) {
                if (is_active_realtime(ver.deleted_by)) {
                    return ww_conflict_abort(txn_id);
                }
                if (ver.delete_ts == INVALID_TS) {
                    ver.deleted_by = INVALID_TXN_ID;
                } else {
                    if (ver.delete_ts >= start_ts) return ww_conflict_abort(txn_id);
                    if (active_at_begin.count(ver.deleted_by)) return ww_conflict_abort(txn_id);
                    continue;
                }
            }

            if (ver.created_by != INVALID_TXN_ID && ver.created_by != txn_id &&
                is_active_realtime(ver.created_by)) {
                return ww_conflict_abort(txn_id);
            }

            if (ver.create_ts == INVALID_TS && ver.created_by != INVALID_TXN_ID &&
                ver.created_by != txn_id && !is_active_realtime(ver.created_by)) {
                continue;
            }

            if (ver.create_ts != INVALID_TS && ver.create_ts != 0 && ver.create_ts >= start_ts) {
                return ww_conflict_abort(txn_id);
            }

            if (ver.created_by != INVALID_TXN_ID &&
                ver.create_ts != INVALID_TS &&
                active_at_begin.count(ver.created_by) &&
                !is_active_realtime(ver.created_by)) {
                return ww_conflict_abort(txn_id);
            }

            ver.deleted_by = txn_id;
            txn_versions_[txn_id].emplace_back(tab_name, rid);
            deleted_rids_[tab_name].insert(rid);
            return true;
        }
        return true;
    }

    bool check_insert_conflict(const std::string& tab_name, const Rid& rid,
                               txn_id_t txn_id, timestamp_t start_ts,
                               const std::set<txn_id_t>& active_at_begin) {
        std::lock_guard<std::mutex> lock(version_latch_);
        auto tab_it = version_store_.find(tab_name);
        if (tab_it == version_store_.end()) return true;
        auto rid_it = tab_it->second.find(rid);
        if (rid_it == tab_it->second.end()) return true;
        auto& versions = rid_it->second;
        if (versions.empty()) return true;

        for (int i = (int)versions.size() - 1; i >= 0; i--) {
            auto& ver = versions[i];
            if (ver.deleted_by != INVALID_TXN_ID && ver.deleted_by != txn_id) {
                std::lock_guard<std::mutex> al(latch_);
                if (active_txns_.count(ver.deleted_by) && aborting_txns_.count(ver.deleted_by) == 0) {
                    aborting_txns_.insert(txn_id);
                    return false;
                }
            }
            if (ver.created_by != INVALID_TXN_ID && ver.created_by != txn_id) {
                if (ver.create_ts == INVALID_TS) {
                    std::lock_guard<std::mutex> al(latch_);
                    if (active_txns_.count(ver.created_by) && aborting_txns_.count(ver.created_by) == 0) {
                        aborting_txns_.insert(txn_id);
                        return false;
                    }
                }
            }
        }
        return true;
    }

    void commit_versions(txn_id_t txn_id, timestamp_t commit_ts) {
        std::lock_guard<std::mutex> lock(version_latch_);

        bool no_concurrent_txns;
        {
            std::lock_guard<std::mutex> al(latch_);
            no_concurrent_txns = (active_txns_.size() <= 1 &&
                                  (active_txns_.empty() || active_txns_.count(txn_id) > 0));
        }

        auto txn_it = txn_versions_.find(txn_id);
        if (txn_it != txn_versions_.end()) {
            for (auto& [tab_name, rid] : txn_it->second) {
                auto tab_it = version_store_.find(tab_name);
                if (tab_it == version_store_.end()) continue;
                auto rid_it = tab_it->second.find(rid);
                if (rid_it == tab_it->second.end()) continue;

                for (auto& ver : rid_it->second) {
                    if (ver.created_by == txn_id && ver.create_ts == INVALID_TS) {
                        ver.create_ts = commit_ts;
                    }
                    if (ver.deleted_by == txn_id && ver.delete_ts == INVALID_TS) {
                        ver.delete_ts = commit_ts;
                    }
                }

                if (no_concurrent_txns) {
                    auto& versions = rid_it->second;
                    if (!versions.empty()) {
                        const auto& latest = versions.back();
                        if (latest.delete_ts != INVALID_TS) {
                            tab_it->second.erase(rid_it);
                            auto di = deleted_rids_.find(tab_name);
                            if (di != deleted_rids_.end()) {
                                di->second.erase(rid);
                                if (di->second.empty()) deleted_rids_.erase(di);
                            }
                        } else if (versions.size() > 1) {
                            RecordVersion latest_copy = versions.back();
                            versions.clear();
                            versions.push_back(std::move(latest_copy));
                        }
                    }
                }
            }
            txn_versions_.erase(txn_it);
        } else {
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
    }

    void gc_versions(timestamp_t min_active_start_ts) {
        std::lock_guard<std::mutex> lock(version_latch_);
        for (auto& [tab_name, rid_map] : version_store_) {
            for (auto& [rid, versions] : rid_map) {
                if (versions.empty()) continue;

                int keep_from = -1;
                for (int i = (int)versions.size() - 1; i >= 0; --i) {
                    const auto& ver = versions[i];
                    if (ver.create_ts == INVALID_TS) continue;
                    if (ver.create_ts < min_active_start_ts) {
                        keep_from = i;
                        break;
                    }
                }

                if (keep_from > 0) {
                    versions.erase(versions.begin(), versions.begin() + keep_from);
                }

                if (!versions.empty()) {
                    bool all_deleted_and_invisible = true;
                    for (auto& ver : versions) {
                        if (ver.create_ts == INVALID_TS) { all_deleted_and_invisible = false; break; }
                        if (ver.create_ts >= min_active_start_ts) { all_deleted_and_invisible = false; break; }
                        if (ver.delete_ts == INVALID_TS) { all_deleted_and_invisible = false; break; }
                        if (ver.delete_ts >= min_active_start_ts) { all_deleted_and_invisible = false; break; }
                    }
                    if (all_deleted_and_invisible) {
                        versions.clear();
                    }
                }
            }
            for (auto it = rid_map.begin(); it != rid_map.end(); ) {
                if (it->second.empty()) {
                    it = rid_map.erase(it);
                } else {
                    ++it;
                }
            }
        }
    }

    void abort_versions(txn_id_t txn_id) {
        std::lock_guard<std::mutex> lock(version_latch_);

        auto txn_it = txn_versions_.find(txn_id);
        if (txn_it != txn_versions_.end()) {
            for (auto& [tab_name, rid] : txn_it->second) {
                auto tab_it = version_store_.find(tab_name);
                if (tab_it == version_store_.end()) continue;
                auto rid_it = tab_it->second.find(rid);
                if (rid_it == tab_it->second.end()) continue;
                auto& versions = rid_it->second;
                versions.erase(
                    std::remove_if(versions.begin(), versions.end(),
                        [txn_id](const RecordVersion& v) { return v.created_by == txn_id; }),
                    versions.end());
                bool still_has_delete = false;
                for (auto& ver : versions) {
                    if (ver.deleted_by == txn_id) {
                        ver.deleted_by = INVALID_TXN_ID;
                        ver.delete_ts = INVALID_TS;
                    }
                    if (ver.deleted_by != INVALID_TXN_ID || ver.delete_ts != INVALID_TS) {
                        still_has_delete = true;
                    }
                }
                if (!still_has_delete) {
                    auto di = deleted_rids_.find(tab_name);
                    if (di != deleted_rids_.end()) {
                        di->second.erase(rid);
                        if (di->second.empty()) deleted_rids_.erase(di);
                    }
                }
            }
            txn_versions_.erase(txn_it);
        } else {
            for (auto& [tab_name, rid_map] : version_store_) {
                for (auto& [rid, versions] : rid_map) {
                    versions.erase(
                        std::remove_if(versions.begin(), versions.end(),
                            [txn_id](const RecordVersion& v) { return v.created_by == txn_id; }),
                        versions.end());
                    for (auto& ver : versions) {
                        if (ver.deleted_by == txn_id) {
                            ver.deleted_by = INVALID_TXN_ID;
                            ver.delete_ts = INVALID_TS;
                        }
                    }
                }
            }
        }
    }

    int get_visible_version(const std::string& tab_name, const Rid& rid,
                           txn_id_t txn_id, timestamp_t start_ts,
                           const std::set<txn_id_t>& active_at_begin,
                           std::unique_ptr<RmRecord>& out_record) {
        std::lock_guard<std::mutex> lock(version_latch_);
        auto it = version_store_.find(tab_name);
        if (it == version_store_.end()) return 0;
        auto rid_it = it->second.find(rid);
        if (rid_it == it->second.end()) return 0;
        auto& versions = rid_it->second;
        if (versions.empty()) return 0;
        return compute_visible_nolock(versions, txn_id, start_ts, active_at_begin, out_record);
    }

    std::vector<std::pair<Rid, RmRecord>> get_visible_absent_records(
            const std::string& tab_name, txn_id_t txn_id,
            timestamp_t start_ts, const std::set<txn_id_t>& active_at_begin,
            const std::function<bool(const Rid&)>& is_present) {
        std::lock_guard<std::mutex> lock(version_latch_);
        std::vector<std::pair<Rid, RmRecord>> result;
        auto di = deleted_rids_.find(tab_name);
        if (di == deleted_rids_.end()) return result;
        auto it = version_store_.find(tab_name);
        if (it == version_store_.end()) return result;
        for (const Rid& rid : di->second) {
            if (is_present(rid)) continue;
            auto rid_it = it->second.find(rid);
            if (rid_it == it->second.end()) continue;
            auto& versions = rid_it->second;
            if (versions.empty()) continue;
            std::unique_ptr<RmRecord> rec;
            int vis = compute_visible_nolock(versions, txn_id, start_ts, active_at_begin, rec);
            if (vis == 1 && rec != nullptr) {
                result.emplace_back(rid, *rec);
            }
        }
        return result;
    }

    std::vector<std::pair<Rid, RmRecord>> get_visible_updated_records(
            const std::string& tab_name, txn_id_t txn_id,
            timestamp_t start_ts, const std::set<txn_id_t>& active_at_begin,
            const std::function<bool(const Rid&)>& is_present,
            const std::function<std::unique_ptr<RmRecord>(const Rid&)>& get_physical) {
        std::vector<std::pair<Rid, RmRecord>> candidates;
        {
            std::lock_guard<std::mutex> lock(version_latch_);
            auto it = version_store_.find(tab_name);
            if (it == version_store_.end()) return {};

            for (auto& [rid, versions] : it->second) {
                if (versions.empty()) continue;
                if (!is_present(rid)) continue;
                std::unique_ptr<RmRecord> mvcc_rec;
                int vis = compute_visible_nolock(versions, txn_id, start_ts, active_at_begin, mvcc_rec);
                if (vis != 1 || mvcc_rec == nullptr) continue;
                candidates.emplace_back(rid, *mvcc_rec);
            }
        }

        std::vector<std::pair<Rid, RmRecord>> result;
        for (auto& [rid, mvcc_rec] : candidates) {
            auto phys_rec = get_physical(rid);
            if (phys_rec == nullptr) continue;
            if (mvcc_rec.size != phys_rec->size ||
                memcmp(mvcc_rec.data, phys_rec->data, mvcc_rec.size) != 0) {
                result.emplace_back(rid, std::move(mvcc_rec));
            }
        }
        return result;
    }

private:
    int compute_visible_nolock(const std::vector<RecordVersion>& versions,
                               txn_id_t txn_id, timestamp_t start_ts,
                               const std::set<txn_id_t>& active_at_begin,
                               std::unique_ptr<RmRecord>& out_record) {
        for (int i = (int)versions.size() - 1; i >= 0; i--) {
            const auto& ver = versions[i];

            if (ver.created_by == txn_id) {
                if (ver.deleted_by == txn_id) continue;
                if (ver.deleted_by == INVALID_TXN_ID) {
                    out_record = std::make_unique<RmRecord>(ver.data);
                    return 1;
                }
                out_record = std::make_unique<RmRecord>(ver.data);
                return 1;
            }

            bool create_visible = false;
            if (ver.created_by == INVALID_TXN_ID) {
                create_visible = (ver.create_ts == 0);
            } else if (ver.create_ts == INVALID_TS) {
                create_visible = false;
            } else if (ver.create_ts >= start_ts) {
                create_visible = false;
            } else if (active_at_begin.count(ver.created_by)) {
                create_visible = false;
            } else {
                create_visible = true;
            }

            if (!create_visible) continue;

            if (ver.deleted_by == INVALID_TXN_ID) {
                out_record = std::make_unique<RmRecord>(ver.data);
                return 1;
            }
            if (ver.deleted_by == txn_id) return -1;

            bool delete_visible = false;
            if (ver.delete_ts == INVALID_TS) {
                delete_visible = false;
            } else if (ver.delete_ts >= start_ts) {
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
            return -1;
        }
        return -1;
    }

public:
    bool is_visible(const std::string& tab_name, const Rid& rid,
                   txn_id_t txn_id, timestamp_t start_ts,
                   const std::set<txn_id_t>& active_at_begin) {
        std::unique_ptr<RmRecord> dummy;
        int result = get_visible_version(tab_name, rid, txn_id, start_ts, active_at_begin, dummy);
        return result == 1;
    }

    std::set<txn_id_t> get_invisible_writers(const std::string& tab_name, const Rid& rid,
                                              txn_id_t txn_id, timestamp_t start_ts,
                                              const std::set<txn_id_t>& active_at_begin) {
        std::lock_guard<std::mutex> lock(version_latch_);
        std::set<txn_id_t> writers;
        auto it = version_store_.find(tab_name);
        if (it == version_store_.end()) return writers;
        auto rid_it = it->second.find(rid);
        if (rid_it == it->second.end()) return writers;

        for (const auto& ver : rid_it->second) {
            if (ver.created_by != INVALID_TXN_ID && ver.created_by != txn_id) {
                bool invisible = false;
                if (ver.create_ts == INVALID_TS) invisible = true;
                else if (ver.create_ts >= start_ts || active_at_begin.count(ver.created_by)) invisible = true;
                if (invisible) writers.insert(ver.created_by);
            }
            if (ver.deleted_by != INVALID_TXN_ID && ver.deleted_by != txn_id) {
                bool invisible = false;
                if (ver.delete_ts == INVALID_TS) invisible = true;
                else if (ver.delete_ts >= start_ts || active_at_begin.count(ver.deleted_by)) invisible = true;
                if (invisible) writers.insert(ver.deleted_by);
            }
        }
        return writers;
    }

    std::set<txn_id_t> get_invisible_writers_for_table(
            const std::string& tab_name, txn_id_t txn_id,
            timestamp_t start_ts, const std::set<txn_id_t>& active_at_begin,
            const std::function<bool(const char*)>& rec_matcher = nullptr) {
        std::lock_guard<std::mutex> lock(version_latch_);
        std::set<txn_id_t> writers;
        auto it = version_store_.find(tab_name);
        if (it == version_store_.end()) return writers;

        for (const auto& [rid, versions] : it->second) {
            for (const auto& ver : versions) {
                bool matches = (rec_matcher == nullptr) ? true : rec_matcher(ver.data.data);
                if (!matches) continue;
                if (ver.created_by != INVALID_TXN_ID && ver.created_by != txn_id) {
                    bool invisible = false;
                    if (ver.create_ts == INVALID_TS) invisible = true;
                    else if (ver.create_ts >= start_ts || active_at_begin.count(ver.created_by)) invisible = true;
                    if (invisible) writers.insert(ver.created_by);
                }
                if (ver.deleted_by != INVALID_TXN_ID && ver.deleted_by != txn_id) {
                    bool invisible = false;
                    if (ver.delete_ts == INVALID_TS) invisible = true;
                    else if (ver.delete_ts >= start_ts || active_at_begin.count(ver.deleted_by)) invisible = true;
                    if (invisible) writers.insert(ver.deleted_by);
                }
            }
        }
        return writers;
    }

private:
    bool is_active_nolock(txn_id_t txn_id) const {
        std::lock_guard<std::mutex> lock(latch_);
        return active_txns_.count(txn_id) > 0;
    }

    mutable std::mutex latch_;
    std::atomic<timestamp_t> next_ts_;
    std::set<txn_id_t> active_txns_;
    std::set<txn_id_t> aborting_txns_;
    std::unordered_map<txn_id_t, timestamp_t> txn_start_ts_;

    std::map<std::string, std::map<Rid, std::vector<RecordVersion>, RidCompare>> version_store_;
    std::unordered_map<txn_id_t, std::vector<std::pair<std::string, Rid>>> txn_versions_;
    std::map<std::string, std::set<Rid, RidCompare>> deleted_rids_;
    mutable std::mutex version_latch_;
};
