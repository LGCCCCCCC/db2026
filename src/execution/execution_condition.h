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
#include "executor_abstract.h"
#include <algorithm>
#include <cstring>

// LIKE 通配匹配：'%' 匹配任意长度（可为空）字符序列，'_' 匹配任意单个字符
inline bool like_match(const std::string& val, const std::string& pat) {
    size_t vi = 0, pi = 0;
    size_t star_v = std::string::npos, star_p = std::string::npos;
    while (vi < val.size()) {
        if (pi < pat.size() && (pat[pi] == '_' || pat[pi] == val[vi])) {
            ++vi; ++pi;
        } else if (pi < pat.size() && pat[pi] == '%') {
            star_v = vi;
            star_p = ++pi;
        } else if (star_p != std::string::npos) {
            vi = ++star_v;
            pi = star_p;
        } else {
            return false;
        }
    }
    while (pi < pat.size() && pat[pi] == '%') ++pi;
    return pi == pat.size();
}

// 原子条件求值（列/常量、INT/FLOAT 互转、六种比较符、LIKE、IS NULL）
inline bool eval_single_cond(const std::vector<ColMeta>& rec_cols, const Condition& cond, const RmRecord* rec) {
    auto lhs_col = std::find_if(rec_cols.begin(), rec_cols.end(), [&](const ColMeta& c) {
        return c.name == cond.lhs_col.col_name &&
               (cond.lhs_col.tab_name.empty() || c.tab_name == cond.lhs_col.tab_name);
    });
    if (lhs_col == rec_cols.end()) throw ColumnNotFoundError(cond.lhs_col.tab_name + "." + cond.lhs_col.col_name);
    const char* lhs = rec->data + lhs_col->offset;

    // ---- IS NULL / IS NOT NULL：定长记录全零即视为 NULL ----
    if (cond.is_null_ || cond.is_not_null_) {
        bool is_zero = true;
        for (int i = 0; i < lhs_col->len; ++i) {
            if (lhs[i] != 0) { is_zero = false; break; }
        }
        return cond.is_null_ ? is_zero : !is_zero;
    }

    // ---- LIKE：支持 '%'（任意多字符）与 '_'（单个字符）通配 ----
    if (cond.is_like_) {
        std::string val(lhs, strnlen(lhs, lhs_col->len));
        return like_match(val, cond.like_pattern_);
    }

    const char* rhs;
    ColType rhs_type;
    if (cond.is_rhs_val) {
        rhs_type = cond.rhs_val.type;
        rhs = cond.rhs_val.raw->data;
    } else {
        auto rhs_col = std::find_if(rec_cols.begin(), rec_cols.end(), [&](const ColMeta& c) {
            return c.name == cond.rhs_col.col_name &&
                   (cond.rhs_col.tab_name.empty() || c.tab_name == cond.rhs_col.tab_name);
        });
        if (rhs_col == rec_cols.end()) throw ColumnNotFoundError(cond.rhs_col.tab_name + "." + cond.rhs_col.col_name);
        rhs_type = rhs_col->type;
        rhs = rec->data + rhs_col->offset;
    }

    int cmp;
    if (lhs_col->type == rhs_type) {
        cmp = ix_compare(lhs, rhs, rhs_type, lhs_col->len);
    } else if ((lhs_col->type == TYPE_INT || lhs_col->type == TYPE_FLOAT) &&
               (rhs_type == TYPE_INT || rhs_type == TYPE_FLOAT)) {
        float lv = (lhs_col->type == TYPE_INT) ? (float)(*(int*)lhs) : *(float*)lhs;
        float rv = (rhs_type == TYPE_INT) ? (float)(*(int*)rhs) : *(float*)rhs;
        cmp = (lv < rv) ? -1 : ((lv > rv) ? 1 : 0);
    } else {
        throw IncompatibleTypeError(coltype2str(lhs_col->type), coltype2str(rhs_type));
    }

    switch (cond.op) {
        case OP_EQ: return cmp == 0;
        case OP_NE: return cmp != 0;
        case OP_LT: return cmp < 0;
        case OP_GT: return cmp > 0;
        case OP_LE: return cmp <= 0;
        case OP_GE: return cmp >= 0;
        default: throw InternalError("Unexpected op type");
    }
}

// 递归求值条件树（叶子原子条件 / OR 节点 / AND 组 / NOT 节点）
inline bool eval_cond_recursive(const std::vector<ColMeta>& rec_cols, const Condition& cond, const RmRecord* rec) {
    if (cond.is_or_) {
        // OR：任一子条件为真即真
        for (const auto& child : cond.children) {
            if (eval_cond_recursive(rec_cols, child, rec)) return true;
        }
        return false;
    }
    if (cond.is_not_) {
        return !eval_cond_recursive(rec_cols, cond.children[0], rec);
    }
    if (!cond.children.empty()) {
        // AND 组（OR 内部的 AND 项）：子条件全真才真
        for (const auto& child : cond.children) {
            if (!eval_cond_recursive(rec_cols, child, rec)) return false;
        }
        return true;
    }
    // 叶子：原子条件
    return eval_single_cond(rec_cols, cond, rec);
}

// 条件列表递归求值（列表 = AND 链；元素可为 OR/NOT 节点）
inline bool eval_conds_recursive(const std::vector<ColMeta>& rec_cols, const std::vector<Condition>& conds, const RmRecord* rec) {
    for (const auto& cond : conds) {
        if (!eval_cond_recursive(rec_cols, cond, rec)) return false;
    }
    return true;
}
