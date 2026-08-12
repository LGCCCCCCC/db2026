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

#include <cassert>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
#include "defs.h"
#include "record/rm_defs.h"
#include "parser/ast.h"  // 包含AggType的完整定义

class Query;  // 子查询支持：Condition 持有子查询 Query（完整定义在 analyze/analyze.h）
class Plan;   // 子查询支持：子查询计划（完整定义在 optimizer/plan.h）


struct TabCol {
    std::string tab_name;
    std::string col_name;
    std::string alias;  // 别名（用于 AS 语句）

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

    ~Value() = default;

    void set_int(int int_val_) {
        type = TYPE_INT;
        int_val = int_val_;
    }

    void set_float(float float_val_) {
        type = TYPE_FLOAT;
        float_val = float_val_;
    }

    void set_str(std::string str_val_) {
        type = TYPE_STRING;
        str_val = std::move(str_val_);
    }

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

enum CompOp { OP_EQ, OP_NE, OP_LT, OP_GT, OP_LE, OP_GE };

// 算术操作符（用于 UPDATE SET 子句中的自引用表达式）
enum ArithOp { ARITH_NONE, ARITH_ADD, ARITH_SUB, ARITH_MUL };

struct Condition {
    AggType agg_type = AGG_COL;  // 聚合类型
    TabCol lhs_col;      // left-hand side column
    CompOp op = OP_EQ;   // comparison operator
    bool is_rhs_val = false;  // true if right-hand side is a value (not a column)
    TabCol rhs_col;      // right-hand side column
    Value rhs_val;       // right-hand side value

    // ===== OR / NOT 逻辑支持 =====
    bool is_or_ = false;                // OR 节点：children 任一为真即真
    bool is_not_ = false;               // NOT 节点：取反
    std::vector<Condition> children;    // 子条件（叶子时为空）

    // ===== 扩展谓词支持 =====
    bool is_like_ = false;              // LIKE 前缀匹配
    std::string like_pattern_;          // LIKE 模式串
    bool is_null_ = false;              // IS NULL
    bool is_not_null_ = false;          // IS NOT NULL

    // ===== WHERE 子查询（IN / EXISTS）支持 =====
    bool is_subquery_ = false;      // 是否为子查询条件
    bool sub_is_exists_ = false;    // EXISTS 模式
    bool sub_is_in_ = false;        // IN 模式
    bool sub_is_not_ = false;       // NOT IN / NOT EXISTS（取反）
    std::shared_ptr<Query> sub_query_;  // 子查询 Query（analyze 阶段递归生成）
    std::shared_ptr<Plan> sub_plan_;    // 子查询计划（planner 阶段生成，SemiJoin 右子树）
};

struct SetClause {
    TabCol lhs;
    Value rhs;
    // 自引用表达式支持: lhs = ref_col arith_op rhs
    bool is_self_ref = false;   // 是否为自引用表达式
    TabCol ref_col;             // 引用的列
    ArithOp arith_op = ARITH_NONE;  // 算术操作符
};