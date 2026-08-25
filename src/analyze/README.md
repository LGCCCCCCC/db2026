# analyze 模块 README（语义分析器）—— 傻瓜式详解版

> 本模块把 parser 生成的**语法树（AST）**变成优化器/执行器能直接用的**查询对象 `Query`**。
> 说白了：**它负责"检查 + 翻译"** —— 检查表/列存不存在、类型对不对，把 AST 翻译成统一的 `Condition / Value / TabCol` 结构。
 
---

## 一、本模块在系统中的位置

```
SQL 文本
  ↓ lex.l / yacc.y（parser 模块）
AST（ast::TreeNode）
  ↓ Analyze::do_analyze（本模块）
Query（语义分析结果，含条件/投影/聚合/表名）
  ↓ Optimizer::plan_query / Planner::do_planner（optimizer 模块）
执行计划 Plan
  ↓ Portal::convert_plan_executor（portal.h）
执行器算子树（execution 模块）
```

**本模块只依赖**：`parser`（AST 定义）、`system`（SmManager 查元数据）、`common`（Condition/Value）。

---

## 二、文件清单

| 文件 | 作用 |
| --- | --- |
| `analyze.h` | 定义 `Query` 类（语义分析输出）和 `Analyze` 类（分析器）。 |
| `analyze.cpp` | `Analyze::do_analyze` 及所有辅助函数实现。 |
| `CMakeLists.txt` | 把 `analyze.cpp` 编译成静态库 `analyze`（供 rmdb 链接）。 |

---

## 三、Query 类 —— 语义分析的结果（逐字段）

`Query` 在 `analyze.h` 中定义，**optimizer 全靠它生成计划**，看懂它就是看懂"一条 SQL 在内存里长什么样"。

| 字段 | 类型 | 含义 | 由谁填充 |
| --- | --- | --- | --- |
| `parse` | `shared_ptr<ast::TreeNode>` | 原始 AST 根节点（保留，optimizer 用它判断语句类型） | do_analyze 末尾 |
| `conds` | `vector<Condition>` | WHERE 条件列表 | get_clause + check_clause |
| `cols` | `vector<TabCol>` | SELECT 投影列（已解析出真实表名） | select_list 处理 |
| `col_aliases` | `vector<string>` | 投影列别名（与 cols 一一对应） | select_list 处理 |
| `agg_types` | `vector<AggType>` | 每个投影列的聚合类型（`AGG_COUNT/MAX/MIN/SUM/AVG/AGG_COL`） | select_list 处理 |
| `group_by_cols` | `vector<TabCol>` | GROUP BY 列 | group_bys 处理 |
| `having_conds` | `vector<Condition>` | HAVING 条件（cond 里用 agg_type 记录聚合类型） | havings 处理 |
| `tables` | `vector<string>` | FROM 涉及的表名列表 | 开头 |
| `alias_map` | `map<string,string>` | 别名 → 真实表名 | 开头 |
| `table_to_alias` | `map<string,string>` | 真实表名 → 别名（EXPLAIN 显示用） | 开头 |
| `set_clauses` | `vector<SetClause>` | UPDATE 的 SET 子句 | UPDATE 分支 |
| `values` | `vector<Value>` | INSERT 的 VALUES | INSERT 分支 |
| `is_select_star` | bool | 是否 `SELECT *` | select_list 为空时 |

---

## 四、Analyze 类 —— 全部方法详解

### 4.1 do_analyze —— 主入口（逐语句讲解）

```cpp
std::shared_ptr<Query> Analyze::do_analyze(std::shared_ptr<ast::TreeNode> parse) {
    std::shared_ptr<Query> query = std::make_shared<Query>();

    // (A) EXPLAIN [ANALYZE] SELECT ...
    if (auto explain_stmt = std::dynamic_pointer_cast<ast::ExplainStmt>(parse)) {
        auto inner_query = do_analyze(explain_stmt->sel_stmt);  // 递归分析内部 SELECT
        inner_query->parse = std::move(parse);                  // 但 parse 保留为 ExplainStmt
        return inner_query;
    }

    // (B) SELECT ...
    if (auto x = std::dynamic_pointer_cast<ast::SelectStmt>(parse)) {
        query->tables = std::move(x->tabs);                     // 1. 收集表名

        // 2. 构建别名映射：JOIN 右表别名 + 真实表名自映射
        std::map<std::string,std::string> alias_to_table = x->tab_aliases;
        for (auto& j : x->jointree) if (!j->right_alias.empty())
            alias_to_table[j->right_alias] = j->right;
        for (auto& t : query->tables) alias_to_table[t] = t;
        query->alias_map = alias_to_table;
        // 反向映射（别名≠表名时才记录）
        for (auto& p : alias_to_table) if (p.first != p.second)
            query->table_to_alias[p.second] = p.first;

        // 3. 检查表是否存在
        for (auto& t : query->tables)
            if (!sm_manager_->db_.is_table(t)) throw TableNotFoundError(t);

        // 4. 汇总所有表的列
        std::vector<ColMeta> all_cols;
        get_all_cols(query->tables, all_cols);

        // 5. 处理 select_list（支持聚合函数）
        bool has_aggregation = false;
        for (auto& b : x->select_list) {
            TabCol sel_col = {.tab_name = b->col->tab_name, .col_name = b->col->col_name};
            // 别名→真实表名
            if (!sel_col.tab_name.empty() && alias_to_table.count(sel_col.tab_name))
                sel_col.tab_name = alias_to_table[sel_col.tab_name];
            if (b->type != AGG_COL) has_aggregation = true;

            if (b->type == AGG_COUNT && sel_col.col_name.empty()) {
                // COUNT(*)：列名为空，不查列
                query->cols.push_back(sel_col);
                query->agg_types.push_back(b->type);
                query->col_aliases.push_back(b->alias);
            } else {
                sel_col = check_column(all_cols, sel_col);   // 校验列存在（可自动推断表名）
                query->cols.push_back(sel_col);
                query->agg_types.push_back(b->type);
                query->col_aliases.push_back(b->alias);
            }
        }

        // 6. select_list 为空 → SELECT *，展开所有列
        if (query->cols.empty()) {
            query->is_select_star = true;
            for (auto& col : all_cols) {
                query->cols.push_back({.tab_name = col.tab_name, .col_name = col.name});
                query->agg_types.push_back(AGG_COL);
                query->col_aliases.push_back("");
            }
        }

        // 7. GROUP BY 列（同样做别名解析 + 列校验）
        // 8. HAVING 条件（get_clause + check_clause）
        // 9. WHERE 条件（get_clause + check_clause）
        // 10. ORDER BY / LIMIT 留在 AST 里，planner 阶段读
    }

    // (C) INSERT INTO t VALUES (...)
    else if (auto x = std::dynamic_pointer_cast<ast::InsertStmt>(parse)) {
        if (!sm_manager_->db_.is_table(x->tab_name)) throw TableNotFoundError(x->tab_name);
        // 把 AST 字面量逐个转成 Value
        for (auto& sv_val : x->values) query->values.push_back(convert_sv_value(sv_val));
    }

    // (D) UPDATE t SET ... WHERE ...
    else if (auto x = std::dynamic_pointer_cast<ast::UpdateStmt>(parse)) {
        if (!sm_manager_->db_.is_table(x->tab_name)) throw TableNotFoundError(x->tab_name);
        // SET 子句：把 AST SetClause 转成 common.h 的 SetClause（含自引用算术）
        // WHERE 条件：get_clause + check_clause
    }

    // (E) DELETE FROM t WHERE ...
    else if (auto x = std::dynamic_pointer_cast<ast::DeleteStmt>(parse)) {
        if (!sm_manager_->db_.is_table(x->tab_name)) throw TableNotFoundError(x->tab_name);
        // WHERE 条件：get_clause + check_clause
    }

    query->parse = std::move(parse);
    return query;
}
```

> 📌 **记住**：INSERT 只查表存在；UPDATE/DELETE 查表 + 转换条件；SELECT 做全套（表、列、类型、聚合、分组）。

### 4.2 check_column —— 校验/推断列（带代码）

```cpp
TabCol Analyze::check_column(const std::vector<ColMeta> &all_cols, TabCol target) {
    if (target.tab_name.empty()) {
        // 没写表名：按列名在全部列里找；多个表都有同名列 → 二义性错误
        std::string tab_name;
        for (auto &col : all_cols) {
            if (col.name == target.col_name) {
                if (!tab_name.empty()) throw AmbiguousColumnError(target.col_name);
                tab_name = col.tab_name;
            }
        }
        if (tab_name.empty()) throw ColumnNotFoundError(target.col_name);
        target.tab_name = tab_name;   // 推断出真实表名
    } else {
        // 写了表名：必须在 (tab_name, col_name) 找到
        bool found = false;
        for (auto &col : all_cols)
            if (col.tab_name == target.tab_name && col.name == target.col_name) { found = true; break; }
        if (!found) throw ColumnNotFoundError(target.tab_name + "." + target.col_name);
    }
    return target;
}
```

### 4.3 get_all_cols —— 汇总多表列

```cpp
void Analyze::get_all_cols(const std::vector<std::string> &tab_names, std::vector<ColMeta> &all_cols) {
    for (auto &t : tab_names) {
        const auto &cols = sm_manager_->db_.get_table(t).cols;   // 注意 db_ 要传指针访问
        all_cols.insert(all_cols.end(), cols.begin(), cols.end());
    }
}
```

### 4.4 get_clause —— AST 条件 → Condition

```cpp
void Analyze::get_clause(const std::vector<std::shared_ptr<ast::BinaryExpr>> &sv_conds,
                         std::vector<Condition> &conds) {
    conds.clear();
    for (auto &expr : sv_conds) {
        Condition cond;
        cond.lhs_col = {.tab_name = expr->lhs->tab_name, .col_name = expr->lhs->col_name};
        cond.op = convert_sv_comp_op(expr->op);
        if (auto rhs_val = std::dynamic_pointer_cast<ast::Value>(expr->rhs)) {
            cond.is_rhs_val = true;                     // 右操作数是值
            cond.rhs_val = convert_sv_value(rhs_val);
        } else if (auto rhs_col = std::dynamic_pointer_cast<ast::Col>(expr->rhs)) {
            cond.is_rhs_val = false;                    // 右操作数是列
            cond.rhs_col = {.tab_name = rhs_col->tab_name, .col_name = rhs_col->col_name};
        }
        conds.push_back(cond);
    }
}
```

### 4.5 check_clause —— 条件列校验 + 类型兼容检查（带代码）

```cpp
void Analyze::check_clause(const std::vector<std::string> &tab_names, std::vector<Condition> &conds) {
    std::vector<ColMeta> all_cols;
    get_all_cols(tab_names, all_cols);

    for (auto &cond : conds) {
        cond.lhs_col = check_column(all_cols, cond.lhs_col);   // 左列校验
        if (!cond.is_rhs_val) cond.rhs_col = check_column(all_cols, cond.rhs_col);  // 右列校验

        ColType lhs_type = sm_manager_->db_.get_table(cond.lhs_col.tab_name)
                              .get_col(cond.lhs_col.col_name)->type;
        ColType rhs_type;
        if (cond.is_rhs_val) {
            cond.rhs_val.init_raw(sm_manager_->db_.get_table(cond.lhs_col.tab_name)
                                      .get_col(cond.lhs_col.col_name)->len);   // 关键：把 rhs 序列化
            rhs_type = cond.rhs_val.type;
        } else {
            rhs_type = sm_manager_->db_.get_table(cond.rhs_col.tab_name)
                           .get_col(cond.rhs_col.col_name)->type;
        }

        // 类型兼容：同类型 OK；INT 与 FLOAT 互相比较 OK；其它抛错
        bool types_compatible = (lhs_type == rhs_type) ||
            ((lhs_type == TYPE_INT || lhs_type == TYPE_FLOAT) &&
             (rhs_type == TYPE_INT || rhs_type == TYPE_FLOAT));
        if (!types_compatible)
            throw IncompatibleTypeError(coltype2str(lhs_type), coltype2str(rhs_type));
    }
}
```

> ⚠️ **注意这行**：`cond.rhs_val.init_raw(...)` —— 在语义分析阶段就把右值序列化好，
> 这样执行器比较时直接 `rhs_val.raw->data` 就能用，不用再初始化。

### 4.6 convert_sv_value / convert_sv_comp_op —— 字面量与操作符转换

```cpp
Value Analyze::convert_sv_value(const std::shared_ptr<ast::Value> &sv_val) {
    Value val;
    if (auto int_lit = std::dynamic_pointer_cast<ast::IntLit>(sv_val))      val.set_int(int_lit->val);
    else if (auto float_lit = std::dynamic_pointer_cast<ast::FloatLit>(sv_val)) val.set_float(float_lit->val);
    else if (auto str_lit = std::dynamic_pointer_cast<ast::StringLit>(sv_val)) val.set_str(str_lit->val);
    else throw InternalError("Unexpected sv value type");
    return val;
}

CompOp Analyze::convert_sv_comp_op(ast::SvCompOp op) {
    std::map<ast::SvCompOp, CompOp> m = {
        {ast::SV_OP_EQ, OP_EQ}, {ast::SV_OP_NE, OP_NE}, {ast::SV_OP_LT, OP_LT},
        {ast::SV_OP_GT, OP_GT}, {ast::SV_OP_LE, OP_LE}, {ast::SV_OP_GE, OP_GE},
    };
    return m.at(op);
}
```

---

## 五、傻瓜式修改指南（照抄即可）

### 5.1 修改"类型兼容"规则

**需求**：允许 STRING 与 STRING 之外的类型比较？或禁止 INT/FLOAT 互比？

打开 `analyze.cpp` 的 `check_clause`，找到这段：

```cpp
bool types_compatible = (lhs_type == rhs_type) ||
    ((lhs_type == TYPE_INT || lhs_type == TYPE_FLOAT) &&
     (rhs_type == TYPE_INT || rhs_type == TYPE_FLOAT));
```

**例：想完全禁止 INT/FLOAT 互比**（只允许同类型）改成：

```cpp
bool types_compatible = (lhs_type == rhs_type);
```

**例：想允许 STRING 和 STRING 之外类型比较**（一般不推荐，除非题目要求）：
需要同时改执行器里的比较逻辑（`executor_filter.h`、`executor_index_scan.h`），因为那里也只实现了 INT/FLOAT 互转。

### 5.2 新增一个聚合函数（比如 MEDIAN）—— 本模块要改的部分

完整链路（5 处）：
1. `parser/ast.h`：`enum AggType` 加 `AGG_MEDIAN`；
2. `parser/lex.l` + `parser/yacc.y`：加 `MEDIAN` 关键字和 `agg_func` 语法分支；
3. **`analyze.cpp`：基本不用改**（agg_types 是通用传递的）；
4. `execution/aggregator.h`：实现 `MedianAggregator`；
5. `execution/executor_aggregate_v2.h` 的 `createAggregator`：注册 `AGG_MEDIAN → MedianAggregator`；
6. `execution/executor_aggregate.h`（v1）的聚合合并逻辑若也要支持需同步改。

> 如果只改聚合的输出类型（比如 COUNT 输出类型），在 `executor_aggregate.h` 构造函数里：
> ```cpp
> if (agg_types_[i] == AGG_COUNT) { output_col.type = TYPE_INT; output_col.len = sizeof(int); }
> else if (agg_types_[i] == AGG_AVG) { output_col.type = TYPE_FLOAT; output_col.len = sizeof(float); }
> ```

### 5.3 修改"列推断"规则

**需求**：不写表名时，如果多表都有该列，不报错而是取第一张表的？

打开 `analyze.cpp` 的 `check_column`，把"二义性抛错"改成"取第一个"：

```cpp
// 原来：
if (!tab_name.empty()) throw AmbiguousColumnError(target.col_name);
// 改成（取第一个就停止）：
if (!tab_name.empty()) break;
```

### 5.4 新增 SQL 语法时，analyze 要同步改什么

| 新语法 | analyze 需要做的 |
| --- | --- |
| 新的 SELECT 子句（如 DISTINCT） | 主要在 parser/ast.h 加字段；analyze 的 SELECT 分支可能需要解析新字段进 Query |
| 新的 WHERE 操作符（如 LIKE） | parser 加 token/语法；analyze 的 `convert_sv_comp_op` 加映射；common.h 的 CompOp 加枚举；执行器比较逻辑加分支 |
| 新语句类型（如 TRUNCATE） | parser 加 AST 节点；analyze 加分支；optimizer 加 Plan 节点；execution 加执行逻辑 |

### 5.5 调试技巧

- 想打印语义分析结果？在 `do_analyze` 返回前临时加：
  ```cpp
  std::cerr << "tables: "; for (auto& t : query->tables) std::cerr << t << " ";
  std::cerr << "\nconds: " << query->conds.size() << " cols: " << query->cols.size() << std::endl;
  ```
- 报错信息都来自 `errors.h` 的异常类，想改提示文案直接改 `errors.h` 对应类。

---

## 六、常见问题排查

| 现象 | 排查路径 |
| --- | --- |
| 报 `Table not found: xxx` | 表确实不存在，或当前数据库没打开（`db.meta` 里没有） |
| 报 `Column not found: xxx` | 列名拼写 / 表名错了；查 `check_column` |
| 报 `Ambiguous column: xxx` | 多表同名列且没写表名前缀；见 5.3 |
| 报 `Incompatible type error` | 比较了不兼容类型；见 5.1 |
| 报 `String is too long` | 字符串超过列长度，`Value::init_raw` 抛出；检查建表时 CHAR 长度 |
| COUNT(*) 解析异常 | 检查 select_list 处理里 `AGG_COUNT && col_name.empty()` 分支 |
