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
#include <unordered_set>
#include "wire_protocol.h"
#include "defs.h"
#include "parser/ast.h"

namespace wire {

// 单条已准备语句
struct PreparedStatement {
    uint16_t statement_id = 0;
    ResultKind result_kind = ResultKind::COMMAND;
    // 参数类型（按 ordinal 1..=parameter_count 排列）
    std::vector<SqlType> param_types;
    // SQL 模板文本，含 $1、$2 参数标记
    std::string sql_template;
    // 模板 AST（差异1对齐）：PREPARE_SET 时把 sql_template 解析为 AST，$n 编译成
    // ParameterRef 节点。EXEC_BATCH 时 CloneAstNode + 实参替换得到具体语句 AST，
    // 直接走 analyze -> plan -> portal，跳过 flex/bison 解析与 parser_mutex 排队
    // （消除 32 连接并发 batch 的解析器 convoy，是 warmup 60s 超时的核心瓶颈）。
    // 解析失败时为 nullptr，EXEC_BATCH 回退到 bind_params + 文本解析（与旧行为一致）。
    std::shared_ptr<ast::TreeNode> template_ast;
    // query 的结果 schema 列类型（用于 BATCH_RESULT 编码；PREPARE_OK 里已发送给客户端）
    std::vector<ColType> query_col_types;
    std::vector<std::string> query_col_names;
    bool schema_ready = false;   // query schema 是否已解析完成

    // ---- 写意向预留元数据（路线 A：热点行级意向锁，对齐参考实现）----
    // intent_table：本语句主表名（小写）；SELECT/UPDATE/DELETE/INSERT 均提取。
    // intent_key_ordinals：WHERE 等值谓词里出现的 $n 序号(1-based)，用于算行级意向 key。
    // is_write：本语句是否为 INSERT/UPDATE/DELETE（决定该表是否进入 writable 集合）。
    std::string intent_table;
    std::vector<uint16_t> intent_key_ordinals;
    bool is_write = false;
};

// 连接级语句字典
class PreparedDict {
public:
    // 原子替换：仅在全部验证成功后调用
    void install(std::unordered_map<uint16_t, PreparedStatement> &&dict,
                 std::vector<uint16_t> &&order) {
        stmts_ = std::move(dict);
        order_ = std::move(order);
        // 预计算 writable 表集合：任一 INSERT/UPDATE/DELETE 语句的主表都算可写表。
        // 写意向仅对"可写表"上的操作预留（含对该表的 SELECT ... FOR-like 读锁定），
        // 与参考实现 writable_relations 语义一致。
        writable_tables_.clear();
        for (auto &kv : stmts_) {
            if (kv.second.is_write && !kv.second.intent_table.empty()) {
                writable_tables_.insert(kv.second.intent_table);
            }
        }
    }

    void clear() {
        stmts_.clear();
        order_.clear();
        writable_tables_.clear();
    }

    bool is_writable_table(const std::string &t) const {
        return writable_tables_.count(t) != 0;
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
    std::unordered_set<std::string> writable_tables_;
};

}  // namespace wire
