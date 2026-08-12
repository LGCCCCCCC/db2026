# analyze/ 语义分析层

> 2026 备赛注释工程：本目录所有文件均已补充函数级注释（仅增加，未改动任何代码）。

## 模块职责

将 parser 输出的 AST（ast::TreeNode）转换为执行器可用的 Query 中间表示，并完成语义校验：
- **Query 类**：分析器输出载体（投影列/别名/聚合/表名/条件/连接信息），连接规划器与执行器的中间接口
- **Analyze 类**：AST → Query 的转换器，负责表/列存在性检查、别名→真实表名解析、条件转换、类型兼容性校验

## 文件清单与作用

| 文件 | 行数 | 作用 |
|---|---|---|
| analyze.h | 113 | `Query` 类（投影列 cols/别名 col_aliases/聚合 agg_types/tables/alias_map/conds 等）+ `Analyze` 类声明（do_analyze 总入口 + 6 个私有转换/校验工具） |
| analyze.cpp | 481 | 语义分析实现：do_analyze 语句分发（SELECT/UPDATE/DELETE/INSERT/UNION/SET/CHECKPOINT/LOAD/EXPLAIN）+ 列校验 + 条件转换 |

## 核心类/函数索引

### analyze.h
- `Query`：默认构造；字段含 conds（WHERE）、cols/col_aliases/agg_types（投影）、group_by_cols/having_conds、tables/alias_map/table_to_alias（表与别名）、set_clauses（UPDATE）、values（INSERT）、is_select_star
- `Analyze`：
  - 构造函数（绑定 SmManager）/ 析构
  - `do_analyze(root)`：语义分析总入口（AST → Query）
  - `check_column(all_cols, target)`：校验列存在性并回填真实表名（未限定表名按唯一推断，歧义抛 AmbiguousColumnError）
  - `get_all_cols(tab_names, all_cols)`：按 FROM 顺序收集全部列元数据
  - `get_clause(sv_conds, conds)`：AST 条件树 → Condition 列表
  - `check_clause(tab_names, conds)`：条件列存在性 + 类型兼容性校验（INT/FLOAT 互比），并为字面量右值初始化 raw 缓冲
  - `convert_sv_value(sv_val)`：AST 字面量 → Value（int/float/string 分派）
  - `convert_sv_comp_op(op)`：AST 比较运算符 → CompOp

### analyze.cpp
- `do_analyze`：总入口。EXPLAIN 递归分析内层 SELECT；SELECT 处理表名/别名映射/投影列（含 COUNT(*) 特判、DISTINCT 校验、GROUP BY 合法性、HAVING、WHERE、JOIN...ON 合并）；UPDATE 处理自引用赋值（ref_col op val 链）；DELETE/INSERT 校验表存在并转换条件/值；UNION/SET/CHECKPOINT/LOAD 直接传递
- 六个私有工具函数实现（详见上节）

## 关键设计说明

- **别名解析**：JOIN 右表别名、FROM 别名、真实表名三来源统一并入 alias_to_table 映射，条件列与投影列在 check_clause 前统一替换为真实表名，供执行器直接按真实表名寻址。
- **COUNT(*) 特判**：col_name 为空时跳过 check_column；聚合别名必须写进 TabCol.alias 本身（ProjectionPlan 只携带 query->cols，平行数组会丢别名）。
- **DISTINCT 校验**：仅 COUNT 支持 DISTINCT，且不允许 COUNT(DISTINCT *)。
