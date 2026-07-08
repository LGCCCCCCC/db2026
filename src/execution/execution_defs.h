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

#include <cstdlib>
#include <map>
#include <sstream>
#include <string>

#include "defs.h"
#include "errors.h"

struct SqlProfileState {
    bool enabled = std::getenv("RMDB_PROFILE_SQL") != nullptr;
    long rows_scanned = 0;
    long rows_returned = 0;
    bool index_used = false;
    bool mvcc_full_scan = false;
    std::map<std::string, long> table_rows_scanned;
    std::map<std::string, long> table_rows_returned;
};

inline SqlProfileState &sql_profile_state() {
    static thread_local SqlProfileState state;
    return state;
}

inline void sql_profile_reset() {
    auto &state = sql_profile_state();
    bool enabled = std::getenv("RMDB_PROFILE_SQL") != nullptr;
    state = SqlProfileState();
    state.enabled = enabled;
}

inline void sql_profile_scan(const std::string &tab_name, bool index_used, bool mvcc_full_scan = false) {
    auto &state = sql_profile_state();
    if (!state.enabled) {
        return;
    }
    state.rows_scanned++;
    state.table_rows_scanned[tab_name]++;
    state.index_used = state.index_used || index_used;
    state.mvcc_full_scan = state.mvcc_full_scan || mvcc_full_scan;
}

inline void sql_profile_return(const std::string &tab_name) {
    auto &state = sql_profile_state();
    if (!state.enabled) {
        return;
    }
    state.rows_returned++;
    state.table_rows_returned[tab_name]++;
}

inline std::string sql_profile_summary() {
    auto &state = sql_profile_state();
    std::ostringstream os;
    os << "rows_scanned=" << state.rows_scanned
       << " rows_returned=" << state.rows_returned
       << " index_used=" << (state.index_used ? 1 : 0)
       << " mvcc_full_scan=" << (state.mvcc_full_scan ? 1 : 0)
       << " table_rows_scanned=";
    bool first = true;
    for (auto &entry : state.table_rows_scanned) {
        if (!first) {
            os << ",";
        }
        first = false;
        os << entry.first << ":" << entry.second;
    }
    os << " table_rows_returned=";
    first = true;
    for (auto &entry : state.table_rows_returned) {
        if (!first) {
            os << ",";
        }
        first = false;
        os << entry.first << ":" << entry.second;
    }
    return os.str();
}
