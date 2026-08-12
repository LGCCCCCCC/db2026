# optimizer/ 查询优化层

> 2026 备赛注释工程：本目录所有文件均已补充函数级注释（仅增加，未改动任何代码）。

## 模块职责

将 analyze 输出的 Query 中间表示转换为物理执行计划树（Plan），供 portal/execution 层执行：
- **Optimizer**：入口分发器，简单语句直接构造 Plan，复杂语句转交 Planner
- **Planner**：核心规划器，含逻辑优化（谓词分类/等值常量传递）、物理优化（连接算法选择、索引选择、投影下推、索引聚合改写、ORDER BY/LIMIT 下推）
- **plan.h**：全部物理计划节点定义（Scan/Join/Projection/Filter/Sort/Aggregate/Union/DDL/DML 等）
- **plan_printer.h**：EXPLAIN / EXPLAIN ANALYZE 的计划树文本打印

## 文件清单与作用

| 文件 | 行数 | 作用 |
|---|---|---|
| optimizer.h | 91 | Optimizer 类：构造 + plan_query 分发入口（help/show/desc/事务/SET/LOAD/检查点直接出 Plan，其余转 planner_） |
| planner.h | 131 | Planner 类声明：连接算法开关（atomic bool）+ 规划/优化接口（do_planner、logical/physical_optimization、make_one_rel、generate_sort/select/union_plan、投影下推、索引聚合改写等） |
| planner.cpp | 1588 | Planner 实现：索引选择（最左匹配）、等值常量传递、谓词分类、连接树生成、索引聚合改写、INLJ 改写、各子计划生成 |
| plan.h | 503 | 物理计划节点全集：PlanTag 枚举 + Plan 基类 + Scan/Join/Projection/Filter/Sort/MultiSort/Aggregate/索引聚合/Limit/DML/DDL/Other/SetKnob/Isolation/OutputFile/Load/Explain/Union 各计划类 + plannerInfo |
| plan_printer.h | 158 | PlanPrinter 类：print_plan 入口 + 递归打印（Scan/Filter/Project/Join）+ 条件/值/运算符格式化工具 |
| CMakeLists.txt | — | 构建配置 |

## 核心函数索引

### optimizer.h
- `Optimizer(sm_manager, planner)`：构造函数，绑定存储管理器与规划器
- `plan_query(query, context)`：计划入口。按 AST 类型分发：Help/ShowTables/DescTable/事务控制 → OtherPlan；SetStmt/SetIsolationLevel/SetOutputFile → 对应开关计划；CreateStaticCheckpoint → OtherPlan；LoadStmt → LoadPlan；其余（DDL/DML/SELECT/UNION/EXPLAIN）→ `planner_->do_planner`

### planner.h / planner.cpp
- `do_planner(query, context)`：规划总入口。CreateTable/DropTable/CreateIndex/DropIndex → DDLPlan；Insert/Delete/Update → DMLPlan（Delete/Update 先经 get_index_cols 选索引扫描）；SelectStmt → generate_select_plan 后包 DMLPlan；UnionStmt → generate_union_plan；ExplainStmt → 内层 Select 计划包 ExplainPlan
- `logical_optimization(query, context)`：逻辑优化。等值常量传递（由 A.x=B.y 与 B.y=v 推导 A.x=v，只新增不改删）+ 单表/连接谓词分类重排
- `physical_optimization(query, context)`：物理优化。make_one_rel 建连接树 → 聚合（优先 try_minmax/try_count 索引聚合改写，否则 AggregatePlan）→ generate_sort_plan → LIMIT（未下推时包 LimitPlan）
- `make_one_rel(query)`：连接树生成。每表建扫描节点（get_index_cols 命中建 IndexScan，否则 SeqScan+Filter），按连接条件构造左深 JoinPlan；NLJ/SMJ 按开关选择，每个 Join 尝试 check_index_join（INLJ）
- `generate_sort_plan(query, plan)`：排序计划。解析 ORDER BY 列（聚合输出按别名/列名匹配）；单表 IndexScan 且排序列满足索引有序条件时下推 ORDER BY/LIMIT 到扫描节点（省略 Sort）
- `generate_select_plan(query, context)`：SELECT 计划总装。逻辑优化 + 物理优化 + 顶层 ProjectionPlan（非 SELECT * 时先 apply_projection_pushdown）
- `generate_union_plan(union_stmt, context)`：UNION 计划。各分支子计划 + 列数/类型校验（INT+FLOAT→FLOAT、CHAR 取大长度）+ 统一输出列 + ORDER BY 包裹
- `get_index_cols(tab_name, conds, index_col_names)`：最左匹配索引选择。单点（=）可续匹配、范围（<,>,<=,>=）可用但截断、!=/列-列不用索引；返回命中索引全部列名
- `check_index_join(join_plan)`：INLJ 改写。右表连接列是索引一列、其前缀列被等值常量或连接键绑定（bound_cols）时，右表改 IndexScan 并设置 INLJ 字段与 right_conds_
- `try_minmax_index_aggregate` / `try_count_index_aggregate`：索引聚合改写（MIN/MAX 前驱/首键、COUNT 条目计数），仅 MVCC 级别生效
- `apply_projection_pushdown(plan, cols)` / `apply_projection_pushdown_star(plan)`：投影下推（穿透 Sort/Limit 至 Join 子树加 Project / 全列投影）
- `collect_table_names_from_plan` / `remove_duplicate_cols` / `get_all_cols_count`：投影下推辅助工具
- 文件级辅助：`pop_conds`（按表提取单表条件）、`push_conds`（条件下推/挂载返回值 0-3）、`pop_scan`（按表名 pop 扫描计划）、`is_aggregate_plan`（聚合节点判定）、`interp_sv_type`（AST 类型→ColType）

### plan.h（各计划节点构造）
- ScanPlan：记录表名/条件/索引列并从元数据加载 cols_/len_；含 ORDER BY/LIMIT 下推字段（index_ordered_/index_order_col_/index_order_desc_/index_limit_）
- JoinPlan：左右子树 + 连接条件 + 连接类型 + INLJ 字段（use_index_join_/right_tab_name_/index_col_names_/right_conds_）
- ProjectionPlan / FilterPlan / SortPlan / MultiSortPlan / AggregatePlan（含 DISTINCT/别名/HAVING）/ LimitPlan
- MinMaxIndexAggregatePlan / CountIndexAggregatePlan：索引聚合计划（B+ 树 O(log N)）
- DMLPlan / DDLPlan / OtherPlan / SetKnobPlan / SetIsolationLevelPlan / SetOutputFilePlan / LoadPlan / ExplainPlan / UnionPlan

### plan_printer.h（PlanPrinter）
- `print_plan(plan, with_stats)`：打印入口，返回缩进文本（with_stats 附带 rows=）
- `print_plan_recursive`：按节点类型（Scan/Filter/Project/Join）递归输出概要并缩进子节点
- `collect_tables` / `print_conditions` / `comp_op_to_str` / `value_to_str`：格式化辅助

## 关键设计说明

- **连接算法开关为 atomic**：SET ENABLE_NESTLOOP/SORTMERGE 可能被并发语句修改，而规划期读取，普通 bool 会形成数据竞争。
- **索引有序 + LIMIT 下推**：单表 IndexScan 且排序列是索引一列、其前缀列全有等值条件时，索引序天然满足 ORDER BY，扫描器正/逆序直接输出并达到 index_limit_ 短路——TPC-C OrderStatus 的 `ORDER BY o_id DESC LIMIT 1` 依赖此优化。
- **INLJ 完整键约束**：连接列允许不在索引末列（前缀范围扫描），但前缀列必须被等值常量或连接键绑定；本项目 ix_compare 按全部索引列比较，仅完整键才能正确点查。
- **索引聚合改写**：单表 MIN/MAX/COUNT + 索引等值前缀时走 B+ 树 O(log N)，避免全表哈希聚合；规划期用会话隔离级别判定，执行器对非 MVCC 自动降级。
- **等值常量传递**：由等值连接与常量等值推导新条件（只新增不改删，结果零影响），让复合索引最左列获得绑定，避免整表 SeqScan。
