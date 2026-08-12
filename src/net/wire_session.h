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
#include <cstddef>
#include <memory>
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include "wire_protocol.h"
#include "defs.h"

class Plan;   // 前向声明：完整定义在 optimizer/plan.h（其依赖 SmManager 等头，
              // 不宜在本头展开；PreparedStatement 仅持有 shared_ptr 与指针成员）
struct Value; // 前向声明：完整定义在 common/common.h；PlanBindSlot 仅持有指针成员

class Query;   // 前向声明：PreparedStatement 缓存分析后的 Query 模板

namespace wire {

// A3 参数绑定槽位：描述一个可绑定 Value 在模板 Query 结构中的位置。
// 收集顺序严格镜像 analyze.cpp 的遍历顺序（SET 先于 WHERE 条件；SELECT 的
// JOIN/HAVING 会破坏文本序对齐，因此这类语句不可缓存）。
struct PreparedBindTarget {
    int ordinal = 0;   // 绑定的 $n 序号（1-based）；仅收集阶段使用，>0 表示参数
    enum class Kind {
        COND_RHS,      // query->conds[i].rhs_val
        SET_RHS,       // query->set_clauses[i].rhs
        SET_ARITH,     // query->set_clauses[i].arith_steps[sub_index].val
        INSERT_VALUE,  // query->values[i]
    } kind = Kind::COND_RHS;
    size_t index = 0;       // 所在 vector 的下标
    size_t sub_index = 0;   // SET_ARITH 时为 arith_steps 下标
};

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

    // ---- 写意向预留元数据（路线 A：热点行级意向锁，对齐）----
    // intent_table：本语句主表名（小写）；SELECT/UPDATE/DELETE/INSERT 均提取。
    // intent_key_ordinals：WHERE 等值谓词里出现的 $n 序号(1-based)，用于算行级意向 key。
    // is_write：本语句是否为 INSERT/UPDATE/DELETE（决定该表是否进入 writable 集合）。
    std::string intent_table;
    std::vector<uint16_t> intent_key_ordinals;
    bool is_write = false;

    // ---- A3：prepared 计划缓存（真预编译）----
    // cached_query：PREPARE 阶段 parse+analyze 得到的 Query 模板（参数位置为 dummy 值）。
    // bind_targets：参数绑定槽位列表（仅 ordinal>0 的条目，按 $n 序号引用参数）。
    // cacheable：模板可安全复用（语句类型/槽位对齐/类型校验全部通过）。
    std::shared_ptr<Query> cached_query;
    std::vector<PreparedBindTarget> bind_targets;
    bool cacheable = false;

    // ---- P1：计划树缓存（真预编译第二步）----
    // cached_plan：PREPARE 时对模板 Query 规划一次得到的执行计划树。EXEC_BATCH 快路径
    // 只需按 plan_bind_slots 改写 plan 树内嵌 Value 后直接 portal->start(cached_plan)，
    // 跳过每次执行的 clone_query_template + plan_query（TPC-C 每事务 3-9 op，每 op
    // 省一次 parse 后的全量逻辑/物理规划，Payment/NewOrder 热点语句全部受益）。
    //
    // 绑定安全模型：executor 构建（convert_plan_executor）时浅拷贝 conds/values/set_clauses，
    // Value.raw（shared_ptr）与 plan 树共享同一缓冲；rebind_value 就地重写标量 + raw 内容
    // 且不替换 raw 指针，故绑定 plan 树槽位后 executor 读到的值自动生效。plan 树本身只读
    // （portal->start 不消费/改写 plan），同一连接内串行执行无并发写。
    //
    // 约束：仅 cacheable 语句且 plan 树收集到的槽位与 bind_targets 一一对齐时填充；
    // 数量不匹配（逻辑优化引入额外条件等）→ cacheable=false，退回旧快路径兜底。
    struct PlanBindSlot {
        Value *value = nullptr;   // plan 树内嵌可绑定 Value（conds.rhs_val / values / set_clauses.rhs / arith_steps.val）
        int ordinal = 0;          // $n 序号（1-based；0 = 字面量槽位，不绑定）
    };
    std::shared_ptr<Plan> cached_plan;
    std::vector<PlanBindSlot> plan_bind_slots;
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
        // 与 writable_relations 语义一致。
        writable_tables_.clear();
        for (auto &kv : stmts_) {
            if (kv.second.is_write && !kv.second.intent_table.empty()) {
                writable_tables_.insert(kv.second.intent_table);
            }
        }
    }

    // 清空语句字典与缓存的可写表集合
    void clear() {
        stmts_.clear();
        order_.clear();
        writable_tables_.clear();
    }

    // 判定表是否在任一写语句的主表集合中（决定该表上的操作是否预留写意向）
    bool is_writable_table(const std::string &t) const {
        return writable_tables_.count(t) != 0;
    }

    // 字典是否包含指定 statement_id
    bool has(uint16_t id) const { return stmts_.count(id) != 0; }

    // 按 statement_id 查找已准备语句；未命中返回 nullptr
    PreparedStatement *find(uint16_t id) {
        auto it = stmts_.find(id);
        return it == stmts_.end() ? nullptr : &it->second;
    }

    // 按请求顺序返回 statement id 列表（PREPARE_OK 需按请求顺序回送）
    const std::vector<uint16_t> &order() const { return order_; }

    // 字典内语句数量
    size_t size() const { return stmts_.size(); }

private:
    std::unordered_map<uint16_t, PreparedStatement> stmts_;
    std::vector<uint16_t> order_;
    std::unordered_set<std::string> writable_tables_;
};

}  // namespace wire
