# optimizer 模块 README（查询优化 / 执行计划生成）—— 傻瓜式详解版

> 本模块把 `analyze` 得到的 `Query` 变成**执行计划树 `Plan`**（对应 execution 模块的算子树）。
> 核心工作：**选索引（最左匹配）、选连接方式（NLJ / INLJ / SMJ）、谓词下推、投影下推、排序/聚合/UNION/LIMIT 计划生成**。
> 比赛里"为什么这条 SQL 没走索引""怎么让它走索引"的答案全在这个模块。

---

## 一、本模块在系统中的位置

```
analyze（Query）
  ↓ Optimizer::plan_query —— 命令类语句直接生成 Plan
  ↓ Planner::do_planner   —— 查询类语句走完整优化
Plan 计划树
  ↓ Portal::start + convert_plan_executor（portal.h）
执行器算子树（execution）
  ↓ QlManager 执行
```

---

## 二、文件清单

| 文件 | 作用 |
| --- | --- |
| `optimizer.h` | `Optimizer` 类：`plan_query` 按语句类型分派。 |
| `planner.h` | `Planner` 类声明：开关 + 优化方法。 |
| `planner.cpp` | `Planner` 全部实现（54KB，核心）。 |
| `plan.h` | 所有计划节点类（PlanTag + Scan/Filter/Project/Join/Sort/Aggregate/Limit/Union/DML/DDL...）。 |
| `plan_printer.h` | `PlanPrinter`：计划树文本打印（EXPLAIN 输出）。 |
| `CMakeLists.txt` | 编译成静态库 `planner`。 |

---

## 三、Optimizer::plan_query —— 语句分派（optimizer.h）

```cpp
std::shared_ptr<Plan> plan_query(std::shared_ptr<Query> query, Context *context) {
    if (auto x = std::dynamic_pointer_cast<ast::Help>(query->parse)) {
        return std::make_shared<OtherPlan>(T_Help, std::string());
    } else if (auto x = std::dynamic_pointer_cast<ast::ShowTables>(query->parse)) {
        return std::make_shared<OtherPlan>(T_ShowTable, std::string());
    } else if (auto x = std::dynamic_pointer_cast<ast::DescTable>(query->parse)) {
        return std::make_shared<OtherPlan>(T_DescTable, x->tab_name);
    } else if (auto x = std::dynamic_pointer_cast<ast::TxnBegin>(query->parse)) {
        return std::make_shared<OtherPlan>(T_Transaction_begin, std::string());
    } else if (auto x = std::dynamic_pointer_cast<ast::TxnAbort>(query->parse)) {
        return std::make_shared<OtherPlan>(T_Transaction_abort, std::string());
    } else if (auto x = std::dynamic_pointer_cast<ast::TxnCommit>(query->parse)) {
        return std::make_shared<OtherPlan>(T_Transaction_commit, std::string());
    } else if (auto x = std::dynamic_pointer_cast<ast::TxnRollback>(query->parse)) {
        return std::make_shared<OtherPlan>(T_Transaction_rollback, std::string());
    } else if (auto x = std::dynamic_pointer_cast<ast::SetStmt>(query->parse)) {
        return std::make_shared<SetKnobPlan>(x->set_knob_type_, x->bool_val_);   // set enable_nestloop 等
    } else if (auto x = std::dynamic_pointer_cast<ast::SetIsolationLevelStmt>(query->parse)) {
        return std::make_shared<SetIsolationLevelPlan>(x->isolation_level_);
    } else if (auto x = std::dynamic_pointer_cast<ast::CreateStaticCheckpoint>(query->parse)) {
        return std::make_shared<OtherPlan>(T_StaticCheckpoint, std::string());
    } else if (auto x = std::dynamic_pointer_cast<ast::LoadStmt>(query->parse)) {
        return std::make_shared<LoadPlan>(x->file_name, x->tab_name);            // LOAD 文件进表
    } else {
        return planner_->do_planner(query, context);   // SELECT/INSERT/UPDATE/DELETE/UNION/EXPLAIN
    }
}
```

---

## 四、Planner —— 成员与开关（planner.h）

```cpp
class Planner {
   private:
    SmManager *sm_manager_;
    bool enable_nestedloop_join = true;    // NLJ 开关（SET enable_nestloop 控制）
    bool enable_sortmerge_join  = false;   // SMJ 开关（预留，当前未实现执行器）
   public:
    std::shared_ptr<Plan> do_planner(std::shared_ptr<Query> query, Context *context);
    void set_enable_nestedloop_join(bool v);   // 被 set enable_nestloop=... 调用
    void set_enable_sortmerge_join(bool v);    // 被 set enable_sortmerge=... 调用
   // 私有方法见下
};
```

> 📌 这两个开关是**全局状态**（一个进程一个 Planner），比赛调试连接方式时可用
> `SET enable_nestloop=true/false` 临时切换。

---

## 五、do_planner —— 主入口（所有语句的计划生成）

```cpp
std::shared_ptr<Plan> Planner::do_planner(std::shared_ptr<Query> query, Context *context) {
    std::shared_ptr<Plan> plannerRoot;
    if (auto x = std::dynamic_pointer_cast<ast::CreateTable>(query->parse)) {
        // 把 AST 字段转成 ColDef 列表 → DDLPlan(T_CreateTable)
        std::vector<ColDef> col_defs;
        for (auto &field : x->fields)
            if (auto c = std::dynamic_pointer_cast<ast::ColDef>(field))
                col_defs.push_back({.name=c->col_name,
                                    .type=interp_sv_type(c->type_len->type),
                                    .len=c->type_len->len});
        plannerRoot = std::make_shared<DDLPlan>(T_CreateTable, x->tab_name, {}, col_defs);
    }
    else if (auto x = std::dynamic_pointer_cast<ast::DropTable>(query->parse)) {
        plannerRoot = std::make_shared<DDLPlan>(T_DropTable, x->tab_name, {}, {});
    }
    else if (auto x = std::dynamic_pointer_cast<ast::CreateIndex>(query->parse)) {
        plannerRoot = std::make_shared<DDLPlan>(T_CreateIndex, x->tab_name, x->col_names, {});
    }
    else if (auto x = std::dynamic_pointer_cast<ast::DropIndex>(query->parse)) {
        plannerRoot = std::make_shared<DDLPlan>(T_DropIndex, x->tab_name, x->col_names, {});
    }
    else if (auto x = std::dynamic_pointer_cast<ast::InsertStmt>(query->parse)) {
        plannerRoot = std::make_shared<DMLPlan>(T_Insert, nullptr, x->tab_name,
                                                query->values, {}, {});
    }
    else if (auto x = std::dynamic_pointer_cast<ast::DeleteStmt>(query->parse)) {
        // DELETE 也要选索引：get_index_cols 决定走 IndexScan 还是 SeqScan
        std::vector<std::string> index_col_names;
        bool index_exist = get_index_cols(x->tab_name, query->conds, index_col_names);
        std::shared_ptr<Plan> scan;
        if (index_exist) scan = std::make_shared<ScanPlan>(T_IndexScan, sm_manager_,
                                                           x->tab_name, query->conds, index_col_names);
        else             scan = std::make_shared<ScanPlan>(T_SeqScan, sm_manager_,
                                                           x->tab_name, query->conds, index_col_names);
        plannerRoot = std::make_shared<DMLPlan>(T_Delete, scan, x->tab_name, {}, query->conds, {});
    }
    else if (auto x = std::dynamic_pointer_cast<ast::UpdateStmt>(query->parse)) {
        // UPDATE 同理：走索引或全表扫描
        // ... 同上，DMLPlan(T_Update, scan, tab, {}, conds, query->set_clauses)
    }
    else if (auto x = std::dynamic_pointer_cast<ast::SelectStmt>(query->parse)) {
        std::shared_ptr<Plan> projection = generate_select_plan(std::move(query), context);
        plannerRoot = std::make_shared<DMLPlan>(T_select, projection, "", {}, {}, {});
    }
    else if (auto x = std::dynamic_pointer_cast<ast::UnionStmt>(query->parse)) {
        plannerRoot = generate_union_plan(x, context);
    }
    else if (auto x = std::dynamic_pointer_cast<ast::ExplainStmt>(query->parse)) {
        // 复制内层查询字段 → generate_select_plan → 包 ExplainPlan(analyze, plan, table_to_alias)
        ...
    }
    else if (auto x = std::dynamic_pointer_cast<ast::ShowIndex>(query->parse)) {
        plannerRoot = std::make_shared<OtherPlan>(T_ShowIndex, x->tab_name);
    }
    else throw InternalError("Unexpected AST root");
    return plannerRoot;
}
```

---

## 六、索引选择 get_index_cols —— 最左匹配（核心中的核心）

**问题**：`WHERE t.a = 1 AND t.b > 5`，如果表上有 `(a,b)` 复合索引，能不能用？
**规则**（经典最左匹配）：
- `=` 等值条件：可以使用，且可以继续匹配下一列；
- `< > <= >=` 范围条件：可以使用，但**后续列不能再匹配**（截断）；
- `!=` 与"列-列比较"：不能使用索引；
- 若某一列没有条件，则后续列都不能匹配（最左前缀）；
- 在所有索引中选**匹配列数最多**的那个。

```cpp
bool Planner::get_index_cols(std::string tab_name, std::vector<Condition> curr_conds,
                             std::vector<std::string>& index_col_names) {
    index_col_names.clear();
    TabMeta& tab = sm_manager_->db_.get_table(tab_name);
    if (tab.indexes.empty()) return false;   // 没索引

    // 1. 收集"针对本表、右操作数是值"的条件
    std::map<std::string, Condition> cond_map;   // 列名 -> 条件
    for (const auto& cond : curr_conds)
        if (cond.lhs_col.tab_name == tab_name) cond_map[cond.lhs_col.col_name] = cond;
    if (cond_map.empty()) return false;

    // 2. 遍历所有索引，按最左匹配数匹配度
    int best_match_len = 0;
    const IndexMeta* best_index = nullptr;
    for (const auto& index_meta : tab.indexes) {
        int match_len = 0;
        for (size_t i = 0; i < index_meta.cols.size(); ++i) {
            const std::string& col_name = index_meta.cols[i].name;
            if (cond_map.find(col_name) == cond_map.end()) break;   // 该列没条件 → 最左前缀断了
            const Condition& cond = cond_map[col_name];
            if (!cond.is_rhs_val) break;            // 列-列比较不可用
            if (cond.op == OP_EQ) { match_len++; continue; }        // = 可继续
            if (cond.op == OP_LT || cond.op == OP_GT ||
                cond.op == OP_LE || cond.op == OP_GE) { match_len++; break; }  // 范围查询截断
            break;                                   // != 不可用
        }
        if (match_len > best_match_len) { best_match_len = match_len; best_index = &index_meta; }
    }

    // 3. 有匹配 → 返回该索引的**全部列名**（不只是匹配列）
    if (best_match_len > 0 && best_index != nullptr) {
        for (const auto& col : best_index->cols) index_col_names.push_back(col.name);
        return true;
    }
    return false;
}
```

> 📌 **比赛高频问题"为什么没走索引"**，按这个顺序排查：
> 1. 表上有没有这个索引？（`tab.indexes.empty()`）
> 2. 条件左操作数是不是本表列？（`cond.lhs_col.tab_name == tab_name`）
> 3. 右操作数是不是值？（`is_rhs_val`）
> 4. 是不是 `!=` 或列-列比较？
> 5. 复合索引是否满足最左前缀？

---

## 七、逻辑优化 logical_optimization —— 谓词下推（规则优化）

```cpp
std::shared_ptr<Query> Planner::logical_optimization(std::shared_ptr<Query> query, Context *context) {
    std::vector<Condition> single_table_conds;   // 单表谓词（可下推到叶节点）
    std::vector<Condition> join_conds;           // 跨表连接谓词

    for (auto& cond : query->conds) {
        bool is_single_table = cond.is_rhs_val ||
                               (!cond.rhs_col.tab_name.empty() &&
                                cond.lhs_col.tab_name == cond.rhs_col.tab_name);
        if (is_single_table) single_table_conds.push_back(cond);
        else                 join_conds.push_back(cond);
    }

    // 单表谓词排前面，连接谓词排后面（make_one_rel 的 pop_conds 按表名提取，顺序不影响正确性）
    query->conds.clear();
    for (auto& c : single_table_conds) query->conds.push_back(c);
    for (auto& c : join_conds)         query->conds.push_back(c);
    return query;
}
```

**效果**：`SELECT * FROM t1, t2 WHERE t1.a=1 AND t1.a=t2.b`
→ 单表谓词 `t1.a=1`（下推到 t1 的 Scan 之上），连接谓词 `t1.a=t2.b`（Join 用）。

---

## 八、物理优化 physical_optimization

```cpp
std::shared_ptr<Plan> Planner::physical_optimization(std::shared_ptr<Query> query, Context *context) {
    std::shared_ptr<Plan> plan = make_one_rel(query);   // 1. 生成扫描 + 连接

    // 2. 有聚合或 GROUP BY → 包 AggregatePlan
    bool has_aggregation = false;
    for (const auto& agg_type : query->agg_types)
        if (agg_type != AGG_COL) { has_aggregation = true; break; }
    if (has_aggregation || !query->group_by_cols.empty()) {
        plan = std::make_shared<AggregatePlan>(
            T_Aggregate, std::move(plan), query->cols, query->agg_types,
            query->group_by_cols, query->having_conds, query->col_aliases);
    }

    // 3. ORDER BY → Sort/MultiSort
    plan = generate_sort_plan(query, std::move(plan));

    // 4. LIMIT → LimitPlan
    auto x_stmt = std::dynamic_pointer_cast<ast::SelectStmt>(query->parse);
    if (x_stmt && x_stmt->limit > 0)
        plan = std::make_shared<LimitPlan>(std::move(plan), x_stmt->limit);

    return plan;
}
```

---

## 九、make_one_rel —— 生成扫描 + 连接（本模块最复杂函数）

### 9.1 单表部分：为每张表生成 ScanPlan（带索引选择与 Filter 下推）

```cpp
std::shared_ptr<Plan> Planner::make_one_rel(std::shared_ptr<Query> query) {
    auto x = std::dynamic_pointer_cast<ast::SelectStmt>(query->parse);
    std::vector<std::string> tables = query->tables;

    std::vector<std::shared_ptr<Plan>> table_scan_executors(tables.size());
    for (size_t i = 0; i < tables.size(); i++) {
        auto curr_conds = pop_conds(query->conds, tables[i]);   // 提取属于该表的单表条件
        std::vector<std::string> index_col_names;
        bool index_exist = get_index_cols(tables[i], curr_conds, index_col_names);

        std::shared_ptr<Plan> scan_plan;
        if (!index_exist) {
            // 没索引：SeqScan + 条件用 FilterPlan 下推
            scan_plan = std::make_shared<ScanPlan>(T_SeqScan, sm_manager_, tables[i],
                                                   std::vector<Condition>(), index_col_names);
            if (!curr_conds.empty())
                scan_plan = std::make_shared<FilterPlan>(scan_plan, curr_conds);
        } else {
            // 有索引：IndexScan，条件直接放扫描节点（IndexScan 内部会用条件算范围）
            scan_plan = std::make_shared<ScanPlan>(T_IndexScan, sm_manager_, tables[i],
                                                   curr_conds, index_col_names);
        }
        table_scan_executors[i] = scan_plan;
    }

    if (tables.size() == 1) return table_scan_executors[0];   // 单表直接返回

    // —— 多表：用连接条件生成 JoinPlan（左深树）——
    // (1) 第一条连接条件：按 FROM 顺序确定左/右表（条件里 lhs/rhs 顺序不影响）
    //     用 pop_scan 从 table_scan_executors 里取出对应表的 ScanPlan
    //     根据 enable_nestedloop_join / enable_sortmerge_join 选 NLJ 或 SMJ 标签
    //     然后 check_index_join(jp) 判断能否转 INLJ
    // (2) 后续连接条件：每次把"新表"与"已 join 的结果"再包一层 JoinPlan（左深）
    //     ...
    // (3) 把所有剩余条件 push_conds 到 join 节点上
}
```

### 9.2 辅助函数

| 函数 | 作用 |
| --- | --- |
| `pop_conds(conds, tab)` | 从条件列表里取出"属于该表"的条件（右操作数是值，或左右同表），并从原列表删除，返回取出的列表 |
| `push_conds(cond, plan)` | 把一个连接条件挂到 JoinPlan 上 |
| `pop_scan(scantbl, table, joined, plans)` | 从已生成的表扫描计划列表里按表名取出计划（并标记已 join） |

### 9.3 check_index_join —— 判断能否用 INLJ（索引嵌套循环连接）

```cpp
void Planner::check_index_join(std::shared_ptr<JoinPlan> join_plan) {
    // 1. 剥掉右表的 Projection/Filter 包裹，拿到底层 ScanPlan
    // 2. 遍历连接条件，找"等值连接、且连接列在右表"
    // 3. 检查右表索引的【第一列】是否等于该连接列
    // 4. 命中：把右表 ScanPlan 改成 T_IndexScan，
    //         join_plan->use_index_join_ = true，
    //         记录 right_tab_name_ 与 index_col_names_
}
```

> 📌 INLJ 要求：右表连接列是索引**第一列** + **等值连接**。
> 所以 `SELECT ... FROM t1 JOIN t2 ON t1.a = t2.b` 若 `t2(b)` 有索引，就能用 INLJ，复杂度从 O(N×M) 降到 O(N log M)。

---

## 十、generate_sort_plan —— ORDER BY 计划

```cpp
std::shared_ptr<Plan> Planner::generate_sort_plan(std::shared_ptr<Query> query, std::shared_ptr<Plan> plan) {
    auto x = std::dynamic_pointer_cast<ast::SelectStmt>(query->parse);
    if (!x->has_sort) return plan;                    // 没 ORDER BY 直接返回

    bool has_aggregate = std::dynamic_pointer_cast<AggregatePlan>(plan) != nullptr;

    std::vector<TabCol> sort_tab_cols;
    std::vector<bool>   sort_is_descs;
    for (const auto& order : x->orders) {
        bool is_desc = (order->orderby_dir == ast::OrderBy_DESC);
        TabCol found_col;
        if (has_aggregate) {
            // 有聚合：排序列在聚合输出列里找（先别名后列名）
        } else {
            // 无聚合：在原始表列里找（可带表名前缀）
        }
        sort_tab_cols.push_back(found_col);
        sort_is_descs.push_back(is_desc);
    }
    if (sort_tab_cols.empty()) return plan;
    return std::make_shared<MultiSortPlan>(std::move(plan), sort_tab_cols, sort_is_descs);
    // 单列排序也统一用 MultiSortPlan（一个元素）
}
```

---

## 十一、generate_select_plan —— SELECT 计划组装（含投影下推）

```cpp
std::shared_ptr<Plan> Planner::generate_select_plan(std::shared_ptr<Query> query, Context *context) {
    query = logical_optimization(std::move(query), context);   // 逻辑优化（谓词下推分类）
    auto sel_cols = query->cols;
    bool is_select_star = query->is_select_star;
    std::shared_ptr<Plan> plannerRoot = physical_optimization(query, context);  // 物理优化

    // 判断顶层是否已有聚合节点（被 Sort/Limit 包裹也算）
    bool has_aggregate_at_top = ...;   // 检查 AggregatePlan / Sort(Aggregate) / Limit(...Aggregate)

    if (!has_aggregate_at_top) {
        if (!is_select_star)
            plannerRoot = apply_projection_pushdown(plannerRoot, sel_cols);  // 投影下推到 Join 子树
        // 保证顶层是 ProjectionPlan（SELECT * 时标记 show_star_ = true）
        auto proj = std::make_shared<ProjectionPlan>(T_Projection, std::move(plannerRoot), std::move(sel_cols));
        proj->show_star_ = is_select_star;
        plannerRoot = proj;
    }
    return plannerRoot;
}
```

### apply_projection_pushdown —— 投影下推

```cpp
std::shared_ptr<Plan> Planner::apply_projection_pushdown(std::shared_ptr<Plan> plan,
                                                         const std::vector<TabCol>& required_cols) {
    // 穿透 MultiSortPlan / SortPlan / LimitPlan，递归到内部
    // 对 JoinPlan：给左右子树分别加 ProjectionPlan，只保留连接条件涉及的列
    //   好处：连接时少拷贝列 → 性能提升
    // 对 ScanPlan：直接返回（扫描层不需要投影）
    // 去重 required_cols（remove_duplicate_cols），避免投影出重复列
}
```

---

## 十二、generate_union_plan —— UNION 计划

```cpp
std::shared_ptr<Plan> Planner::generate_union_plan(std::shared_ptr<ast::UnionStmt> union_stmt, Context *context) {
    // 1. 每个分支 SELECT 各自生成子计划（generate_select_plan）
    // 2. 校验列数一致、类型兼容
    // 3. 计算统一的输出列（类型提升：INT→FLOAT、CHAR(n)→CHAR(max(n,m))）
    // 4. 构造 UnionPlan(subplans, output_cols, output_len)
    // 5. 如果 UNION 后有 ORDER BY → 上层包 MultiSortPlan
}
```

---

## 十三、Plan 计划节点（plan.h）—— 每个节点的字段

| 节点类 | 标签 | 关键字段 |
| --- | --- | --- |
| `ScanPlan` | T_SeqScan / T_IndexScan | `tab_name_`（表名）、`conds_`（条件下推）、`index_col_names_`（索引列） |
| `FilterPlan` | T_Filter | `conds_`、`subplan_` |
| `ProjectionPlan` | T_Projection | `sel_cols_`（投影列）、`subplan_`、`show_star_`（SELECT *） |
| `JoinPlan` | T_NestLoop / T_SortMerge | `left_`、`right_`、`conds_`、`use_index_join_`、`right_tab_name_`、`index_col_names_` |
| `SortPlan` | T_Sort | `subplan_`、`sel_col`、`is_desc` |
| `MultiSortPlan` | T_Sort | `subplan_`、`sort_cols_`（多列）、`sort_is_descs_` |
| `AggregatePlan` | T_Aggregate | `subplan_`、`sel_cols_`、`agg_types_`、`group_bys_`、`havings_`、`col_aliases_` |
| `LimitPlan` | T_Sort（复用） | `subplan_`、`limit_` |
| `UnionPlan` | T_Union | `subplans_`、`output_cols_`、`output_len_` |
| `DMLPlan` | T_Insert/Update/Delete/T_select | `subplan_`、`tab_name_`、`values_`、`conds_`、`set_clauses_` |
| `DDLPlan` | T_CreateTable/DropTable/CreateIndex/DropIndex | `tab_name_`、`cols_`、`tab_col_names_` |
| `OtherPlan` | 命令类 | `tab_name_` |
| `SetKnobPlan` | T_SetKnob | `set_knob_type_`、`bool_value_` |
| `SetIsolationLevelPlan` | T_SetIsolationLevel | `isolation_level_` |
| `LoadPlan` | T_Load | `file_name_`、`tab_name_` |
| `ExplainPlan` | T_Explain | `analyze_`、`subplan_`、`table_to_alias_` |

> `Plan` 基类有个 `mutable size_t rows_`（运行时行数统计，EXPLAIN ANALYZE 用）。
> `PlanTag` 枚举在 `plan.h` 顶部，新增算子先加枚举。

---

## 十四、plan_printer.h —— 计划树打印（EXPLAIN 输出）

`PlanPrinter::print_plan(plan, with_stats)` 递归打印计划树：
- `Scan(table=xxx, type=SeqScan|IndexScan, using_index=(...))`
- `Filter(condition=[...])`
- `Project(columns=[...])`
- `Join(tables=[...], condition=[...])`

> ⚠️ **注意**：实际 EXPLAIN 输出不是用 `plan_printer.h`，而是 `execution/execution_manager.cpp` 里的
> `format_plan_recursive`（会穿透 Sort/MultiSort/Limit、显示别名、按字典序排序列与表名）。
> **想改 EXPLAIN 输出格式 → 改 execution_manager.cpp**；`plan_printer.h` 是早期版本的打印器。

---

## 十五、傻瓜式修改指南

### 15.1 强制某条 SQL 走/不走索引

**方案 A（临时调试）**：直接改 `get_index_cols` 让所有情况返回 false（全局禁用索引）：

```cpp
bool Planner::get_index_cols(...) {
    return false;   // 强制全表扫描
}
```

**方案 B（只改匹配规则）**：
- 想"范围查询后还能继续匹配下一列" → 去掉 `break;`（范围条件不截断）；
- 想"`!=` 也能用索引" → 把 `break;` 改成 `match_len++;`；
- 想"列-列比较也能用索引" → 去掉 `if (!cond.is_rhs_val) break;`（但执行器 IndexScan 不支持列-列比较，改了会崩，慎做）。

### 15.2 切换连接方式

- 全局开关在 `planner.h`：
  ```cpp
  bool enable_nestedloop_join = true;
  bool enable_sortmerge_join  = false;
  ```
- 运行时用 SQL 切换（走 `SetKnobPlan`）：
  ```
  set enable_nestloop = true;    // 或 false
  set enable_sortmerge = true;   // 预留，执行器未实现 SMJ
  ```
- **想要默认就用 INLJ** → 检查 `check_index_join`（右表连接列是索引第一列 + 等值条件）。

### 15.3 修改 JOIN 顺序（左深树顺序）

在 `make_one_rel` 里：
- 第一条连接条件按 `FROM` 顺序决定左右（代码里有 `need_swap` 逻辑）；
- 后续连接按条件出现顺序依次叠成左深树。
- 想"小表驱动大表"（代价优化）→ 需要在 `make_one_rel` 里按表估算行数排序，当前框架未实现。

### 15.4 修改 EXPLAIN 输出

改 `execution/execution_manager.cpp`：
- `format_plan_recursive`：输出格式（缩进、列名排序、别名显示）；
- `comp_op_to_str` / `value_to_str`：比较符与值的文本表示；
- `execute_and_collect_stats`：EXPLAIN ANALYZE 的行数统计逻辑（`update_scan_rows`、`multiply_row_counts` 等）。

### 15.5 新增一个计划节点（完整步骤）

1. `plan.h`：`PlanTag` 加枚举（如 `T_HashJoin`）；
2. `plan.h`：定义新计划类（如 `HashJoinPlan`，含左右子计划与条件）；
3. `planner.cpp`：在 `make_one_rel` / `physical_optimization` 里生成该节点（或加开关）；
4. `portal.h`：`convert_plan_executor` 加分支，把新计划转成执行器；
5. `execution/`：实现对应执行器；
6. `execution_manager.cpp`：`format_plan_recursive` 加打印分支（EXPLAIN 才显示）。

### 15.6 关闭谓词下推 / 投影下推

- 谓词下推：`logical_optimization` 直接 `return query;`（不重排条件）；
- 投影下推：`generate_select_plan` 里不调用 `apply_projection_pushdown`（只包顶层 Projection）。

---

## 十六、常见问题排查

| 现象 | 排查路径 |
| --- | --- |
| EXPLAIN 显示 type=SeqScan 但表上有索引 | 见 6 的五步排查（最左匹配 / is_rhs_val / 表名前缀） |
| 多表 JOIN 结果正确但很慢 | 检查是否走 INLJ：右表连接列是否索引第一列、是否等值连接 |
| EXPLAIN ANALYZE rows 统计不对 | 看 `execution_manager.cpp` 的 `execute_and_collect_stats` / `update_scan_rows` |
| 新语句没有 Plan | 检查 `Optimizer::plan_query` 与 `Planner::do_planner` 是否都加了分支 |
| 改了 optimizer 但行为没变 | 确认重新编译了 `planner` 库并重链 `rmdb`（CMake 会处理，若没生效 clean 后重编） |
