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
// 文件头注释（2026 线下功能题备赛专用，仅增加注释，未改动任何代码）
// ----------------------------------------------------------------------------
// 文件作用：火山模型执行器抽象基类。定义所有执行器的统一迭代协议与元数据接口：
//   beginTuple() / nextTuple() / Next() / is_end() —— 迭代协议
//   cols() / tupleLen() / rid() / getType() —— 输出元数据
//   null_flags() —— SQL NULL 旁路通道（默认返回 nullptr，见第 0.3 节 NULL 透传工程）
//   get_col() —— 按 TabCol 在列元数据中查找列（tab_name 可空，只按列名匹配）
//
// 涉及章节（《2026年线下功能题完整修改方案.md》）：
//   第 0.3 节 NULL 透传 —— null_flags() 接口定义处（L96）
//   第 4 章 LIKE / 第 5 章 IS NULL —— 条件求值相关
// ============================================================================

#include "execution_defs.h"
#include "common/common.h"
#include "index/ix.h"
#include "system/sm.h"

/**
 * 判断一条记录是否满足给定条件集合（用于 SSI 谓词读的精确匹配）。
 * conds 为空表示全表扫描谓词，恒匹配。
 * 对无法精确判断的条件（列-列比较、找不到列、类型不兼容、rhs 未初始化）保守地认为匹配，
 * 避免漏掉应当建立的 rw 依赖。
 */
inline bool eval_conds_on_record(const char* data, const std::vector<ColMeta>& cols,
                                 const std::vector<Condition>& conds) {
    for (const auto& cond : conds) {
        if (!cond.is_rhs_val) return true;  // 列-列比较，保守匹配
        if (cond.rhs_val.raw == nullptr) return true;  // rhs 未初始化，保守匹配
        auto it = std::find_if(cols.begin(), cols.end(), [&](const ColMeta& c) {
            return c.name == cond.lhs_col.col_name &&
                   (cond.lhs_col.tab_name.empty() || c.tab_name == cond.lhs_col.tab_name);
        });
        if (it == cols.end()) return true;  // 找不到列，保守匹配
        const ColMeta& col = *it;
        const char* lhs = data + col.offset;
        const char* rhs = cond.rhs_val.raw->data;
        ColType lt = col.type, rt = cond.rhs_val.type;
        int cmp;
        if (lt == rt) {
            cmp = ix_compare(lhs, rhs, lt, col.len);
        } else if ((lt == TYPE_INT || lt == TYPE_FLOAT) && (rt == TYPE_INT || rt == TYPE_FLOAT)) {
            float lv = (lt == TYPE_INT) ? static_cast<float>(*(const int*)lhs) : *(const float*)lhs;
            float rv = (rt == TYPE_INT) ? static_cast<float>(*(const int*)rhs) : *(const float*)rhs;
            cmp = (lv < rv) ? -1 : ((lv > rv) ? 1 : 0);
        } else {
            return true;  // 类型不兼容，保守匹配
        }
        bool ok;
        switch (cond.op) {
            case OP_EQ: ok = (cmp == 0); break;
            case OP_NE: ok = (cmp != 0); break;
            case OP_LT: ok = (cmp < 0); break;
            case OP_GT: ok = (cmp > 0); break;
            case OP_LE: ok = (cmp <= 0); break;
            case OP_GE: ok = (cmp >= 0); break;
            default: ok = true; break;
        }
        if (!ok) return false;
    }
    return true;
}

class AbstractExecutor {
   public:
    Rid _abstract_rid;

    Context *context_;

    // 析构（虚）：各执行器释放持有的子执行器/句柄
    virtual ~AbstractExecutor() = default;

    // 返回输出元组长度（字节数）
    virtual size_t tupleLen() const { return 0; };

    // 返回输出列元数据（列名/类型/偏移）
    virtual const std::vector<ColMeta> &cols() const {
        std::vector<ColMeta> *_cols = nullptr;
        return *_cols;
    };

    // 返回执行器类型名（EXPLAIN/调试用）
    virtual std::string getType() { return "AbstractExecutor"; };

    // 迭代协议起点：初始化并定位到第一条可输出元组
    virtual void beginTuple(){};

    // 迭代协议推进：移动到下一条元组
    virtual void nextTuple(){};

    // 迭代是否结束（无可输出元组）
    virtual bool is_end() const { return true; };

    // 返回当前元组的物理 RID（索引/删除等执行器需要）
    virtual Rid &rid() = 0;

    // 取出当前元组（new 一份 RmRecord 由调用方持有）
    virtual std::unique_ptr<RmRecord> Next() = 0;

    /**
     * 返回刚由 Next() 产出的那一行的 SQL NULL 标记（按输出列顺序，true = 该列为 NULL）。
     * 返回 nullptr 表示本行没有任何 NULL 列（绝大多数执行器都是如此）。
     * RmRecord 是扁平定长字节，无法表达 NULL，因此用这条旁路把 NULL 传给线协议层。
     * 典型用途：空输入上的 MIN/MAX 必须返回 NULL，而不能伪造一个 0。
     */
    virtual const std::vector<bool> *null_flags() const { return nullptr; }

    // 按 TabCol 在列元数据中定位列并返回其 ColMeta（执行器输出列解析入口）
    virtual ColMeta get_col_offset(const TabCol &target) { return ColMeta();};

    // 在 rec_cols 中按 TabCol 查找列迭代器；tab_name 为空时只按列名匹配，
    // 未找到抛出 ColumnNotFoundError
    std::vector<ColMeta>::const_iterator get_col(const std::vector<ColMeta> &rec_cols, const TabCol &target) {
        auto pos = std::find_if(rec_cols.begin(), rec_cols.end(), [&](const ColMeta &col) {
            // 如果 target.tab_name 为空，只按列名匹配；否则两者都要匹配
            return col.name == target.col_name &&
                   (target.tab_name.empty() || col.tab_name == target.tab_name);
        });
        if (pos == rec_cols.end()) {
            throw ColumnNotFoundError(target.tab_name + '.' + target.col_name);
        }
        return pos;
    }
};