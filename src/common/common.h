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
// 文件作用：公共定义。含 CompOp（比较运算符）、ColType、Condition、TabCol
//   等核心结构，以及比较/打印辅助函数。
//
// 涉及章节（《2026年线下功能题完整修改方案.md》）：
//   第 4 章 LIKE     —— CompOp 扩展 OP_LIKE + 通配符匹配函数（● 必改）
//   第 5 章 IS NULL  —— CompOp 扩展 OP_IS_NULL / OP_IS_NOT_NULL（● 必改）
// ============================================================================

#include <cassert>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
#include "defs.h"
#include "record/rm_defs.h"
#include "parser/ast.h"  // 包含AggType的完整定义


// 表列引用：表名 + 列名（+ 可选别名）。用于 WHERE/HAVING 等条件中的列定位
struct TabCol {
    std::string tab_name;
    std::string col_name;
    std::string alias;  // 别名（用于 AS 语句）

    /** @brief 字典序比较（先表名后列名）—— 供 map/set 以列为 key 使用 */
    friend bool operator<(const TabCol &x, const TabCol &y) {
        return std::make_pair(x.tab_name, x.col_name) < std::make_pair(y.tab_name, y.col_name);
    }
};

struct Value {
    ColType type;  // type of value
    union {
        int int_val;      // int value
        float float_val;  // float value
    };
    std::string str_val;  // string value

    std::shared_ptr<RmRecord> raw;  // raw record buffer

    // 默认构造：类型未初始化（随后用 set_* / 拷贝构造填充）
    Value() = default;

    // 拷贝构造
    Value(const Value& other) noexcept : type(other.type), raw(other.raw) {
        if (type == TYPE_INT) {
            int_val = other.int_val;
        } else if (type == TYPE_FLOAT) {
            float_val = other.float_val;
        } else if (type == TYPE_STRING) {
            str_val = other.str_val;
        }
    }

    // 移动构造
    Value(Value&& other) noexcept : type(other.type), raw(std::move(other.raw)) {
        if (type == TYPE_INT) {
            int_val = other.int_val;
            other.int_val = 0;
        } else if (type == TYPE_FLOAT) {
            float_val = other.float_val;
            other.float_val = 0.0f;
        } else if (type == TYPE_STRING) {
            str_val = std::move(other.str_val);
        }
    }

    // 拷贝赋值构造
    Value& operator=(const Value& other) noexcept {
        if (this != &other) {
            type = other.type;
            if (type == TYPE_INT) {
                int_val = other.int_val;
            } else if (type == TYPE_FLOAT) {
                float_val = other.float_val;
            } else if (type == TYPE_STRING) {
                str_val = other.str_val;
            }
            raw = other.raw;
        }
        return *this;
    }

    // 移动赋值构造
    Value& operator=(Value&& other) noexcept {
        if (this != &other) {
            type = other.type;
            if (type == TYPE_INT) {
                int_val = other.int_val;
                other.int_val = 0;
            } else if (type == TYPE_FLOAT) {
                float_val = other.float_val;
                other.float_val = 0.0f;
            } else if (type == TYPE_STRING) {
                str_val = std::move(other.str_val);
            }
            raw = std::move(other.raw);
        }
        return *this;
    }

    ~Value() = default;  // 默认析构（raw 为 shared_ptr 自动释放）

    /** @brief 设置整型值（类型标记为 TYPE_INT） */
    void set_int(int int_val_) {
        type = TYPE_INT;
        int_val = int_val_;
    }

    /** @brief 设置浮点值（类型标记为 TYPE_FLOAT） */
    void set_float(float float_val_) {
        type = TYPE_FLOAT;
        float_val = float_val_;
    }

    /** @brief 设置字符串值（类型标记为 TYPE_STRING） */
    void set_str(std::string str_val_) {
        type = TYPE_STRING;
        str_val = std::move(str_val_);
    }

    /** @brief 把当前值序列化为 RmRecord（len 字节原始缓冲）：供索引键/堆记录字节比较使用 */
    void init_raw(int len) {
        assert(raw == nullptr);
        raw = std::make_shared<RmRecord>(len);
        if (type == TYPE_INT) {
            assert(len == sizeof(int));
            *(int *)(raw->data) = int_val;
        } else if (type == TYPE_FLOAT) {
            assert(len == sizeof(float));
            *(float *)(raw->data) = float_val;
        } else if (type == TYPE_STRING) {
            if (len < (int)str_val.size()) {
                throw StringOverflowError();
            }
            memset(raw->data, 0, len);
            memcpy(raw->data, str_val.c_str(), str_val.size());
        }
    }

    /** @brief 按类型比较值是否相等（int/float 比数值，string 比内容） */
    bool operator==(const Value& other) const {
        if (type != other.type) return false;
        switch (type) {
            case TYPE_INT:
                return int_val == other.int_val;
            case TYPE_FLOAT:
                return float_val == other.float_val;
            case TYPE_STRING:
                return str_val == other.str_val;
            default:
                return false;
        }
    }
};

// 比较运算符（WHERE 条件）：相等/不等/小于/大于/小于等于/大于等于
enum CompOp { OP_EQ, OP_NE, OP_LT, OP_GT, OP_LE, OP_GE };

// 算术操作符（用于 UPDATE SET 子句中的自引用表达式）
enum ArithOp { ARITH_NONE, ARITH_ADD, ARITH_SUB, ARITH_MUL };

// 条件表达式（WHERE/HAVING/ON 子句）：聚合类型 + 左列 + 比较符 + 右值/右列
struct Condition {
    AggType agg_type;    // 聚合类型
    TabCol lhs_col;      // left-hand side column
    CompOp op;           // comparison operator
    bool is_distinct = false;  // 聚合是否 DISTINCT（HAVING 中 COUNT(DISTINCT ...) 时使用）
    bool is_rhs_val;     // true if right-hand side is a value (not a column)
    TabCol rhs_col;      // right-hand side column
    Value rhs_val;       // right-hand side value
};

// 算术项：一个运算符 + 一个操作数（用于链式算术 col = col - v1 + v2）
struct ArithStep {
    ArithOp op = ARITH_NONE;
    Value val;
};

// UPDATE SET 子句：目标列 = 右值（支持 col = ref_col [op val]... 自引用表达式）
struct SetClause {
    TabCol lhs;
    Value rhs;
    // 自引用表达式支持: lhs = ref_col [arith_op rhs]...
    bool is_self_ref = false;   // 是否为自引用表达式
    TabCol ref_col;             // 引用的列
    ArithOp arith_op = ARITH_NONE;  // 首个算术操作符（兼容单运算符路径）
    std::vector<ArithStep> arith_steps;  // 完整算术项链；为空表示纯列拷贝
};