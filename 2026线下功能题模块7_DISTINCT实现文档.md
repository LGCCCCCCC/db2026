# 2026 线下功能题 · 模块 7（DISTINCT 去重）实现文档

> 承接《2026线下功能题模块2-8修改计划.md》§6（模块 7：DISTINCT 去重）。
> 本文档记录**实际已完成的代码变更**（与计划文档中的初版代码不同，实际实现修复了 3 处关键 bug），
> 均对照当前 `rmdb/src` 源码逐行核对（标注真实文件与行号）。
> 原则：不影响题目一~十既有功能；普通 SELECT / 内连接行为零变化。

---

## 1. 功能概述

| 功能 | 说明 |
|---|---|
| `SELECT DISTINCT col ...` | 对投影/聚合结果按**全列**去重（排序去重：物化 → 全列排序 → 相邻去重） |
| `SELECT DISTINCT a, b ...` | 多列去重（比较全部输出列） |
| `COUNT(DISTINCT col)` | 每分组对 col 去重后计数（新增聚合类型 `AGG_COUNT_DISTINCT`） |
| 与 ORDER BY / LIMIT 组合 | 计划顺序：`Projection → Distinct → Sort → Limit`，DISTINCT 不破坏排序，LIMIT 作用于去重结果 |

### 最终计划树结构

```
Limit(rows=N)
   └── MultiSort(ORDER BY ...)
        └── Distinct()
             └── Project(columns=[...])
                  └── Scan/Filter/Join/Aggregate
```

> EXPLAIN ANALYZE 实测：`Distinct() rows=4 / Project(columns=[dt.a], rows=8) / Scan(table=dt, type=SeqScan, rows=8)`

---

## 2. 语法设计

### 2.1 SELECT DISTINCT

所有普通 SELECT 走 `dml` 产生式（不是 `selectStmt`），因此 **`opt_distinct` 必须加在 dml 的全部 8 条 SELECT 产生式上**（仅加在 `selectStmt` 会报 `unexpected DISTINCT`）：

- [yacc.y](file:///c:/Users/GC414/Desktop/数据库管理系统设计/db2026-main/rmdb/src/parser/yacc.y#L59) `%type <sv_bool> opt_distinct`
- [yacc.y](file:///c:/Users/GC414/Desktop/数据库管理系统设计/db2026-main/rmdb/src/parser/yacc.y#L1000-L1003) `opt_distinct` 产生式

```yacc
opt_distinct:
        /* epsilon */ { $$ = false; }
    |   DISTINCT { $$ = true; }
    ;
```

8 条 dml SELECT 产生式（`selectStmt` 前的 `SELECT` 之后均插入 `opt_distinct`，行号见 [yacc.y](file:///c:/Users/GC414/Desktop/数据库管理系统设计/db2026-main/rmdb/src/parser/yacc.y#L213-L358)）：
L213（tableRefSimple join）、L244（tableRefsSimple）、L264（EXPLAIN SELECT ... join）、L290（EXPLAIN SELECT ... 多表）、L309（EXPLAIN ANALYZE ... join）、L335（EXPLAIN ANALYZE ... 多表）、L354（`FROM '(' union_list ')' AS`）、L358（`FROM '(' union_list ')'`）。

产生式动作里统一设置标志（以 L213 为例）：

```yacc
    |   SELECT opt_distinct select_list FROM tableRefSimple joinClauses optWhereClause group_by_clause having_clauses opt_order_clause_list opt_limit_clause
    {
        auto stmt = std::make_shared<ast::SelectStmt>();
        ...
        stmt->distinct = $2;   /* opt_distinct 的 sv_bool */
        $$ = stmt;
    }
```

### 2.2 COUNT(DISTINCT col)

聚合产生式（[yacc.y](file:///c:/Users/GC414/Desktop/数据库管理系统设计/db2026-main/rmdb/src/parser/yacc.y#L712-L717)）：

```yacc
    |   COUNT '(' DISTINCT col ')' asClause
    {
        auto b = std::make_shared<BoundExpr>(std::move($4), AGG_COUNT_DISTINCT, std::move($6));
        b->distinct = true;
        $$ = b;
    }
```

---

## 3. 分文件实际变更

### 3.1 `parser/lex.l`

[lex.l](file:///c:/Users/GC414/Desktop/数据库管理系统设计/db2026-main/rmdb/src/parser/lex.l#L71) 关键字区追加：

```flex
"DISTINCT" { return DISTINCT; }
```

### 3.2 `parser/ast.h`

- [ast.h](file:///c:/Users/GC414/Desktop/数据库管理系统设计/db2026-main/rmdb/src/parser/ast.h#L28) `AggType` 增加 `AGG_COUNT_DISTINCT`
- [ast.h](file:///c:/Users/GC414/Desktop/数据库管理系统设计/db2026-main/rmdb/src/parser/ast.h#L274) `BoundExpr` 增加 `bool distinct = false;`（COUNT(DISTINCT col)）
- [ast.h](file:///c:/Users/GC414/Desktop/数据库管理系统设计/db2026-main/rmdb/src/parser/ast.h#L352) `SelectStmt` 增加 `bool distinct = false;`（SELECT DISTINCT）

### 3.3 `optimizer/plan.h`

- [plan.h](file:///c:/Users/GC414/Desktop/数据库管理系统设计/db2026-main/rmdb/src/optimizer/plan.h#L50) `PlanTag` 增加 `T_Distinct`
- [plan.h](file:///c:/Users/GC414/Desktop/数据库管理系统设计/db2026-main/rmdb/src/optimizer/plan.h#L230-L238) 新增 `DistinctPlan`

```cpp
class DistinctPlan : public Plan
{
    public:
        DistinctPlan(std::shared_ptr<Plan> subplan) {
            Plan::tag = T_Distinct;
            subplan_ = std::move(subplan);
        }
        ~DistinctPlan(){}
        std::shared_ptr<Plan> subplan_;
};
```

### 3.4 `optimizer/planner.cpp` —— `generate_select_plan` 重构

[planner.cpp](file:///c:/Users/GC414/Desktop/数据库管理系统设计/db2026-main/rmdb/src/optimizer/planner.cpp#L587-L636) 现按 **Projection → Distinct → Sort → Limit** 顺序构建：

```cpp
std::shared_ptr<Plan> Planner::generate_select_plan(std::shared_ptr<Query> query, Context *context) {
    //逻辑优化
    query = logical_optimization(std::move(query), context);

    //物理优化
    auto sel_cols = query->cols;
    bool is_select_star = query->is_select_star;
    std::shared_ptr<Plan> plannerRoot = physical_optimization(query, context);

    // 是否 SELECT DISTINCT
    auto sel_stmt = std::dynamic_pointer_cast<ast::SelectStmt>(query->parse);
    bool distinct_flag = sel_stmt && sel_stmt->distinct;

    // 是否 LIMIT
    long limit_val = (sel_stmt && sel_stmt->limit > 0) ? sel_stmt->limit : 0;

    // 检查计划树顶层是否已经包含聚合节点（物理优化现在只返回 Scan/Join 或 Aggregate）
    bool has_aggregate_at_top = std::dynamic_pointer_cast<AggregatePlan>(plannerRoot) != nullptr;

    if (!has_aggregate_at_top) {
        if (!is_select_star) {
            plannerRoot = apply_projection_pushdown(plannerRoot, sel_cols);
        }
        auto proj = std::make_shared<ProjectionPlan>(T_Projection, std::move(plannerRoot), std::move(sel_cols));
        proj->show_star_ = is_select_star;
        plannerRoot = std::move(proj);
    }

    // DISTINCT：作用于投影/聚合结果之上（先投影，再去重）
    if (distinct_flag) {
        plannerRoot = std::make_shared<DistinctPlan>(std::move(plannerRoot));
    }

    // ORDER BY：排序在 DISTINCT 之后（保证 DISTINCT 不破坏排序）
    plannerRoot = generate_sort_plan(query, std::move(plannerRoot));

    // LIMIT：最后应用
    if (limit_val > 0) {
        plannerRoot = std::make_shared<LimitPlan>(std::move(plannerRoot), limit_val);
    }

    return plannerRoot;
}
```

> 配套改动：`physical_optimization` 现在只返回 Scan/Join 或 Aggregate（原先生成 sort/distinct/limit 的逻辑已移除），避免重复包裹。

### 3.5 `execution/executor_distinct.h`（新建，核心）

[executor_distinct.h](file:///c:/Users/GC414/Desktop/数据库管理系统设计/db2026-main/rmdb/src/execution/executor_distinct.h) 完整实现：

```cpp
#pragma once
#include "execution_defs.h"
#include "execution_manager.h"
#include "executor_abstract.h"
#include "index/ix.h"
#include "system/sm.h"
#include <algorithm>

/**
 * DistinctExecutor: DISTINCT 去重（排序去重）
 * 物化全部输入 → 按全列排序 → 相邻相同只保留一条
 */
class DistinctExecutor : public AbstractExecutor {
   private:
    std::unique_ptr<AbstractExecutor> prev_;
    std::vector<ColMeta> cols_;
    size_t len_;
    std::vector<std::unique_ptr<RmRecord>> records_;
    size_t idx_;
    bool is_end_;

    // 全列比较
    static int cmp_records(const RmRecord& a, const RmRecord& b, const std::vector<ColMeta>& cols) {
        for (const auto& c : cols) {
            int cmp = ix_compare(a.data + c.offset, b.data + c.offset, c.type, c.len);
            if (cmp != 0) return cmp;
        }
        return 0;
    }

   public:
    DistinctExecutor(std::unique_ptr<AbstractExecutor> prev)
        : prev_(std::move(prev)), idx_(0), is_end_(false) {
        cols_ = prev_->cols();
        len_ = prev_->tupleLen();
    }

    void beginTuple() override {
        records_.clear();
        prev_->beginTuple();
        while (!prev_->is_end()) {
            auto rec = prev_->Next();
            if (rec) records_.push_back(std::move(rec));
            prev_->nextTuple();
        }
        // 全列排序
        std::sort(records_.begin(), records_.end(),
            [&](const std::unique_ptr<RmRecord>& a, const std::unique_ptr<RmRecord>& b) {
                return cmp_records(*a, *b, cols_) < 0;
            });
        // 原地去重（相邻相同只保留一条）
        // 注意1：比较必须用已保留序列的"最后一个"（write-1），而非下一个待写槽位（write）。
        // 注意2：必须用"拷贝"而非 move。若用 move，被移出的源槽位变为 nullptr，
        //        当 write 追上该槽位时解引用空指针导致 SIGSEGV。
        auto write = records_.begin() + 1;
        for (auto read = records_.begin() + 1; read != records_.end(); ++read) {
            if (cmp_records(**(write - 1), **read, cols_) != 0) {
                if (write != read) *write = std::make_unique<RmRecord>(**read);
                ++write;
            }
        }
        records_.erase(write, records_.end());
        idx_ = 0;
        is_end_ = records_.empty();
    }

    void nextTuple() override {
        ++idx_;
        if (idx_ >= records_.size()) is_end_ = true;
    }

    std::unique_ptr<RmRecord> Next() override {
        return std::make_unique<RmRecord>(*records_[idx_]);
    }

    bool is_end() const override { return is_end_; }
    size_t tupleLen() const override { return len_; }
    const std::vector<ColMeta>& cols() const override { return cols_; }
    Rid& rid() override { return _abstract_rid; }
    std::string getType() override { return "DistinctExecutor"; }
};
```

### 3.6 `execution/executor_aggregate.h` —— COUNT(DISTINCT)

- [executor_aggregate.h](file:///c:/Users/GC414/Desktop/数据库管理系统设计/db2026-main/rmdb/src/execution/executor_aggregate.h#L325) 新增成员：`distinct_sets_`（每组每聚合列的 `std::set<std::string>`）
- [executor_aggregate.h](file:///c:/Users/GC414/Desktop/数据库管理系统设计/db2026-main/rmdb/src/execution/executor_aggregate.h#L72) `generateInitialAggregateValue`：`AGG_COUNT_DISTINCT` 与 `AGG_COUNT` 共用初始化（初值 1，仅占位，不累加）
- [executor_aggregate.h](file:///c:/Users/GC414/Desktop/数据库管理系统设计/db2026-main/rmdb/src/execution/executor_aggregate.h#L138-L140) `combineAggregateValues`：`AGG_COUNT_DISTINCT` 不做累加（去重由 `distinct_sets_` 维护）
- [executor_aggregate.h](file:///c:/Users/GC414/Desktop/数据库管理系统设计/db2026-main/rmdb/src/execution/executor_aggregate.h#L299-L318) `insertCombine`：首次插入初始化 set 向量；每行把值序列化后 `insert` 进 `distinct_sets_[key][i]`
- [executor_aggregate.h](file:///c:/Users/GC414/Desktop/数据库管理系统设计/db2026-main/rmdb/src/execution/executor_aggregate.h#L331-L341) `serialize_value`：INT/FLOAT/STRING 加前缀序列化（`"i:"`/`"f:"`/`"s:"`），保证去重正确
- [executor_aggregate.h](file:///c:/Users/GC414/Desktop/数据库管理系统设计/db2026-main/rmdb/src/execution/executor_aggregate.h#L758-L760) 输出：`distinct_cnt = distinct_sets_[current_key][i].size()` 写入结果

关键代码：

```cpp
// insertCombine：每行都收集去重集合
for (size_t i = 0; i < agg_types_.size(); ++i) {
    if (agg_types_[i] == AGG_COUNT_DISTINCT) {
        distinct_sets_[agg_key][i].insert(serialize_value(agg_val.values[i]));
    }
}

// Next() 输出
} else if (agg_types_[i] == AGG_COUNT_DISTINCT) {
    int distinct_cnt = (int)ht_.distinct_sets_[current_key][i].size();
    memcpy(record->data + offset, &distinct_cnt, sizeof(int));
}
```

STRING 处理：输入取值时用 `strnlen` 截断 NULL 填充（[executor_aggregate.h](file:///c:/Users/GC414/Desktop/数据库管理系统设计/db2026-main/rmdb/src/execution/executor_aggregate.h#L562-L566)）：

```cpp
case AGG_COUNT_DISTINCT:
    ...
    std::string s(rm_record->data + col.offset, strnlen(rm_record->data + col.offset, col.len));
    v.set_str(s);
    v.init_raw(col.len);
    memcpy(v.raw->data, s.c_str(), col.len);
```

### 3.7 `portal.h`

- [portal.h](file:///c:/Users/GC414/Desktop/数据库管理系统设计/db2026-main/rmdb/src/portal.h#L118-L120) `extract_sel_cols`：Distinct 透传到子计划取输出列
- [portal.h](file:///c:/Users/GC414/Desktop/数据库管理系统设计/db2026-main/rmdb/src/portal.h#L325-L326) `convert_plan_executor` 分派：

```cpp
} else if(auto x = std::dynamic_pointer_cast<DistinctPlan>(plan)) {
    return std::make_unique<DistinctExecutor>(convert_plan_executor(x->subplan_, context));
}
```

### 3.8 EXPLAIN 输出

- [plan_printer.h](file:///c:/Users/GC414/Desktop/数据库管理系统设计/db2026-main/rmdb/src/optimizer/plan_printer.h#L98-L105) `print_plan_recursive` 增加 Distinct 分支：

```cpp
else if (auto distinct_plan = std::dynamic_pointer_cast<DistinctPlan>(plan)) {
    ss << indent << "Distinct()";
    if (with_stats) {
        ss << ", rows=" << plan->rows_;
    }
    ss << "\n";
    print_plan_recursive(distinct_plan->subplan_, depth + 1, ss, with_stats);
}
```

> 注意：这里打印 `Distinct()` 后直接 `"\n"`（不加 `")"`），与 Join 分支格式对齐。

- `execution_manager.cpp`：`collect_stats_helper` 增加 `DistinctPlan` 分支（统计行数透传）。

### 3.9 解析器重新生成

修改 `lex.l` / `yacc.y` 后必须重新生成解析器：

```bash
cd rmdb/src/parser
bison -d --header=yacc.tab.h -o yacc.tab.cpp yacc.y
flex --header-file=lex.yy.hpp -o lex.yy.cpp lex.l
```

---

## 4. 调试中遇到的关键问题与修复（重要）

| # | 问题现象 | 根因 | 修复 |
|---|---------|------|------|
| 1 | `SELECT DISTINCT` 报 `unexpected DISTINCT` | `opt_distinct` 只加在 `selectStmt` 产生式，但普通 SELECT 走 `dml` 产生式 | dml 全部 8 条 SELECT 产生式加 `opt_distinct` 并调整 `$N` 下标 |
| 2 | `SELECT DISTINCT` SIGSEGV 崩溃 | 去重循环 `*write = std::move(*read)` 把源槽位移成 `nullptr`，`write` 追上后解引用空指针 | 改为拷贝 `*write = std::make_unique<RmRecord>(**read);` |
| 3 | 去重结果错误（如 `distinct a` 返回 1,2,3,3,3,4） | ①去重比较用 `write`（下一个待写槽位）而非已保留序列的最后一个 `write-1`；②计划位置错误（Distinct 在 Projection 之下、Sort 之下，按全列去重且破坏排序） | ①比较改 `cmp_records(**(write-1), **read)`；②`generate_select_plan` 按 `Projection → Distinct → Sort → Limit` 构建 |

**修复 2/3 的最终去重循环（要点）**：

```cpp
auto write = records_.begin() + 1;
for (auto read = records_.begin() + 1; read != records_.end(); ++read) {
    if (cmp_records(**(write - 1), **read, cols_) != 0) {  // 与"已保留的最后一个"比较
        if (write != read) *write = std::make_unique<RmRecord>(**read);  // 拷贝，不是 move
        ++write;
    }
}
records_.erase(write, records_.end());
```

> 计划文档 §6 中的初版代码存在上述 bug（比较 `**write` 且用 `move`），实际实现已修复，以本文档为准。

### 顺带修复（模块 6/7 联调中发现，与 DISTINCT 无直接关系但影响回归）

| 文件 | 修复 |
|---|---|
| [common.h](file:///c:/Users/GC414/Desktop/数据库管理系统设计/db2026-main/rmdb/src/common/common.h) | `Condition::is_rhs_val = false` 等布尔字段加默认初始化（未初始化时 `pop_conds` 出现未定义行为，LIKE/IS NULL 条件丢失） |
| [execution_condition.h](file:///c:/Users/GC414/Desktop/数据库管理系统设计/db2026-main/rmdb/src/execution/execution_condition.h#L17-L35) | `like_match` 完整支持 `%`（任意长度）/ `_`（单字符）通配（原实现仅前缀匹配，`'%b'` 无效） |
| [planner.cpp](file:///c:/Users/GC414/Desktop/数据库管理系统设计/db2026-main/rmdb/src/optimizer/planner.cpp) `logical_optimization` | `is_single_table` 判断包含 `is_like_`/`is_null_`/`is_not_null_`（否则扩展谓词被误判为连接条件而丢弃） |
| [planner.cpp](file:///c:/Users/GC414/Desktop/数据库管理系统设计/db2026-main/rmdb/src/optimizer/planner.cpp) `pop_conds` | 扩展谓词（右侧既非列也非常量值）按 `lhs_col.tab_name` 归属表，不再误归/丢失 |

---

## 5. 测试与验证结果

### 5.1 验证环境

- Docker 容器 `rmdb-gcc13-test`，源码挂载于 `/workspace`，构建目录 `/workspace/build`
- 客户端：`/workspace/rmdb_client/build/rmdb_client`
- 测试表（含重复值）：

```sql
create table dt (a int, b int);
-- 8 行：a 有重复（1,1,2,2,3,3,3,4），b 有重复（10,20,10,10,30,30,40,40）
create table ds (c char(8));
-- 6 行：ab,ab,cd,ef,cd,ab
```

### 5.2 模块 7 验收（`test_m7_verify.sql` / `test_m7_verify2.sql`，0 错误）

```sql
select distinct a from dt;         -- 4 行：1,2,3,4
select distinct a, b from dt;      -- 6 行：去重后 (1,10),(1,20),(2,10),(3,30),(3,40),(4,40)
select distinct c from ds;         -- 3 行：ab,cd,ef
select count(distinct a) from dt;  -- 4
select count(distinct b) from dt;  -- 4
select distinct a from dt order by a desc;  -- 4,3,2,1
select distinct a from dt order by a asc;   -- 1,2,3,4
explain analyze select distinct a from dt;
-- Distinct() rows=4
--         Project(columns=[dt.a], rows=8)
--                 Scan(table=dt, type=SeqScan, rows=8)
```

### 5.3 全回归（`test_m7_regress.sql` / `test_m7_regress2.sql`）

- 普通查询、聚合（count/sum/max/min/avg、group by）✅
- 模块 1 外连接（LEFT/RIGHT/FULL JOIN）✅
- 模块 4 OR/NOT ✅
- 模块 6 BETWEEN/IN/LIKE/IS NULL ✅
- 模块 7 DISTINCT 全场景（含 `distinct r1.a, r2.a` 连接去重、`distinct + limit`）✅
- 模块 3 SMJ、模块 5 Hash Join、UNION 子查询 ✅（开关：`set enable_sortmerge = true` / `set enable_hashjoin = true`）

### 5.4 unit_test

```
[==========] 5 tests from 5 test suites ran. (1175 ms total)
[  PASSED  ] 5 tests.
```

### 5.5 测试脚本注意事项（非代码问题，勿误判为 bug）

1. **set 开关名**：lex 只识别 `ENABLE_NESTLOOP` / `ENABLE_SORTMERGE` / `ENABLE_HASHJOIN`（caseless），
   无 `_join`/`nestedloop` 拼写。正确写法：
   - `set enable_sortmerge = true;`
   - `set enable_hashjoin = true;`
   - `set enable_nestloop = true;`
2. **UNION 语法**：仅支持子查询形式 `select * from (select ... union select ...) as u;`，不支持直接 `select ... union select ...`。
3. **表冲突**：多个脚本共用 `r1/r2` 表时，重启服务器后需按顺序执行建表脚本，或用 `drop table` 清理。

---

## 6. 相关测试脚本

| 文件 | 用途 |
|---|---|
| `test_m7_setup2.sql` | 建表 dt/ds 并插入含重复值数据 |
| `test_m7_verify.sql` | 模块 7 验收（distinct 单列/多列/char/count(distinct)/order by/explain） |
| `test_m7_verify2.sql` | LIKE/IS NULL + 模块 7 复验 |
| `test_m7_regress.sql` | 全功能回归（含模块 1/3/4/5/6/7、SMJ、Hash、UNION） |
| `test_m7_regress2.sql` | SMJ/Hash/UNION 子查询/LIKE 专项回归 |
