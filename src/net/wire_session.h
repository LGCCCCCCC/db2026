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
// 连接级会话状态：PREPARE_SET 安装的语句字典。
//
// 每个连接独立维护 statement_id -> PreparedStatement 的映射；statement id 不是
// 跨连接全局对象。PREPARE_SET 验证全部模板后原子替换字典。
// ============================================================================

#include <cstdint>
#include <string>
#include <vector>
#include <unordered_map>
#include "wire_protocol.h"
#include "defs.h"

namespace wire {

// 单条已准备语句
struct PreparedStatement {
    uint16_t statement_id = 0;
    ResultKind result_kind = ResultKind::COMMAND;
    // 参数类型（按 ordinal 1..=parameter_count 排列）
    std::vector<SqlType> param_types;
    // SQL 模板文本，含 $1、$2 参数标记
    std::string sql_template;
    // query 的结果 schema 列类型（用于 BATCH_RESULT 编码；PREPARE_OK 里已发送给客户端）
    std::vector<ColType> query_col_types;
    std::vector<std::string> query_col_names;
    bool schema_ready = false;   // query schema 是否已解析完成
};

// 连接级语句字典
class PreparedDict {
public:
    // 原子替换：仅在全部验证成功后调用
    void install(std::unordered_map<uint16_t, PreparedStatement> &&dict,
                 std::vector<uint16_t> &&order) {
        stmts_ = std::move(dict);
        order_ = std::move(order);
    }

    void clear() {
        stmts_.clear();
        order_.clear();
    }

    bool has(uint16_t id) const { return stmts_.count(id) != 0; }

    PreparedStatement *find(uint16_t id) {
        auto it = stmts_.find(id);
        return it == stmts_.end() ? nullptr : &it->second;
    }

    // 按请求顺序返回 statement id 列表（PREPARE_OK 需按请求顺序回送）
    const std::vector<uint16_t> &order() const { return order_; }
    size_t size() const { return stmts_.size(); }

private:
    std::unordered_map<uint16_t, PreparedStatement> stmts_;
    std::vector<uint16_t> order_;
};

}  // namespace wire
