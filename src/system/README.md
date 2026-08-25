# system 模块 README（系统管理 / 元数据与 DDL）—— 傻瓜式详解版

> 本模块是 **SmManager（System Manager）**：负责数据库/表/索引的**元数据**管理，以及所有 **DDL 语句**
> （CREATE/DROP TABLE、CREATE/DROP INDEX、SHOW/DESC）的执行。
> 元数据以文本形式存在 `db.meta` 文件里（用 C++ 流操作符 `<<` / `>>` 序列化）。

---

## 一、本模块在系统中的位置

```
SQL 命令 → execution/QlManager::run_mutli_query / run_cmd_utility
      ↓
system 模块（SmManager）
  ├── create_db / drop_db / open_db / close_db / flush_meta
  ├── create_table / drop_table / show_tables / desc_table
  └── create_index / drop_index / show_index
      ↓ 依赖
record（RmManager 建表文件）+ index（IxManager 建索引）+ storage（DiskManager）
```

---

## 二、文件清单

| 文件 | 作用 |
| --- | --- |
| `sm_defs.h` | 基本头（引入 defs.h）。 |
| `sm_meta.h` | **元数据结构**：`ColMeta`（列）、`IndexMeta`（索引）、`TabMeta`（表）、`DbMeta`（数据库）+ 序列化操作符。 |
| `sm_manager.h` | `SmManager` 声明：DDL 接口 + 全局句柄表 `fhs_`（表文件）、`ihs_`（索引文件）。 |
| `sm_manager.cpp` | `SmManager` 全部实现。 |
| `sm.h` | 汇总头文件。 |
| `CMakeLists.txt` | 编译成静态库 `system`（链接 index、record）。 |

---

## 三、元数据结构（sm_meta.h）—— 看懂 db.meta 的关键

### 3.1 ColMeta —— 列元数据（最核心）

```cpp
struct ColMeta {
    std::string tab_name;   // 所属表名
    std::string name;       // 列名
    ColType type;           // INT / FLOAT / STRING
    int len;                // 列长度（INT=4, FLOAT=4, CHAR(n)=n）
    int offset;             // ⭐ 列在记录中的字节偏移（建表时按顺序累加）
    bool index;             // 预留（unused）
};
// 重载了 << 和 >>：db.meta 里一行 = "表名 列名 类型 长度 偏移 index"
```

> 📌 **`offset` 是全系统的"地图"**：执行器读写记录、索引提取键、UPDATE 改列，全凭 offset 定位。

### 3.2 IndexMeta

```cpp
struct IndexMeta {
    std::string tab_name;          // 表名
    int col_tot_len;               // 索引列总长（键长度）
    int col_num;                   // 索引列数
    std::vector<ColMeta> cols;     // 索引包含的列
};
```

### 3.3 TabMeta

```cpp
struct TabMeta {
    std::string name;
    std::vector<ColMeta> cols;     // 表的列
    std::vector<IndexMeta> indexes;// 表上的索引
    bool is_col(col_name);                         // 判断列是否存在
    bool is_index(col_names);                      // 判断索引是否存在
    std::vector<IndexMeta>::iterator get_index_meta(col_names);  // 拿索引元数据
    std::vector<ColMeta>::iterator get_col(col_name);            // 拿列元数据
};
```

### 3.4 DbMeta

```cpp
class DbMeta {
    std::string name_;
    std::map<std::string, TabMeta> tabs_;   // 表名 → 表元数据
    bool is_table(tab_name);                // 判断表是否存在
    TabMeta& get_table(tab_name);           // 拿表元数据（不存在抛 TableNotFoundError）
    void SetTabMeta(tab_name, meta);
};
```

---

## 四、SmManager（sm_manager.cpp）—— 每个方法详解

### 4.1 数据库操作

```cpp
// 建库：建同名目录 → 写空 db.meta → 建 db.log
void SmManager::create_db(const std::string& db_name) {
    if (is_dir(db_name)) throw DatabaseExistsError(db_name);
    std::string cmd = "mkdir " + db_name;   // 用 system() 建目录
    if (system(cmd.c_str()) < 0) throw UnixError();
    if (chdir(db_name.c_str()) < 0) throw UnixError();
    DbMeta *new_db = new DbMeta(); new_db->name_ = db_name;
    std::ofstream ofs(DB_META_NAME);       // 写空元数据
    ofs << *new_db;
    delete new_db;
    disk_manager_->create_file(LOG_FILE_NAME);   // 建日志文件
    if (chdir("..") < 0) throw UnixError();
}

// 删库：rm -r 整个目录
void SmManager::drop_db(const std::string& db_name) {
    if (!is_dir(db_name)) throw DatabaseNotFoundError(db_name);
    std::string cmd = "rm -r " + db_name;
    if (system(cmd.c_str()) < 0) throw UnixError();
}

// 开库：进入目录 → 读 db.meta → 打开所有表文件与索引文件 → 打开日志
void SmManager::open_db(const std::string& db_name) {
    if (!is_dir(db_name)) throw DatabaseNotFoundError(db_name);
    if (chdir(db_name.c_str()) < 0) throw UnixError();
    std::ifstream ifs(DB_META_NAME);
    if (!ifs.is_open()) throw UnixError();
    ifs >> db_;                              // 用 >> 恢复整个 DbMeta
    for (auto &entry : db_.tabs_) {          // 打开每张表的数据文件
        auto &tab = entry.second;
        fhs_.emplace(tab.name, rm_manager_->open_file(tab.name));
        for (auto &index : tab.indexes) {    // 打开每个索引文件
            auto index_name = ix_manager_->get_index_name(tab.name, index.cols);
            ihs_.emplace(index_name, ix_manager_->open_index(tab.name, index.cols));
        }
    }
    int log_fd = disk_manager_->open_file(LOG_FILE_NAME);
    disk_manager_->SetLogFd(log_fd);         // 挂上日志 fd（供恢复）
}

// 关库：刷元数据 → 清空句柄表 → 返回上级目录
void SmManager::close_db() {
    flush_meta();
    ihs_.clear();
    fhs_.clear();
    if (chdir("..") < 0) throw UnixError();
}

// 刷元数据：把 db_ 整体写回 db.meta
void SmManager::flush_meta() {
    std::ofstream ofs(DB_META_NAME);
    ofs << db_;
}
```

### 4.2 表操作

```cpp
// 建表
void SmManager::create_table(const std::string& tab_name,
                             const std::vector<ColDef>& col_defs, Context* context) {
    if (db_.is_table(tab_name)) throw TableExistsError(tab_name);
    int curr_offset = 0;
    TabMeta tab; tab.name = tab_name;
    for (auto &col_def : col_defs) {
        ColMeta col = {.tab_name = tab_name, .name = col_def.name,
                       .type = col_def.type, .len = col_def.len,
                       .offset = curr_offset, .index = false};
        curr_offset += col_def.len;          // ⭐ 累加 offset
        tab.cols.push_back(col);
    }
    int record_size = curr_offset;           // 记录大小 = 所有列长之和
    rm_manager_->create_file(tab_name, record_size);   // 建数据文件（超 512 会报错）
    db_.tabs_[tab_name] = tab;
    fhs_.emplace(tab_name, rm_manager_->open_file(tab_name));
    flush_meta();
}

// 删表：先删所有索引 → 关闭并删除表文件 → 从元数据移除 → 刷盘
void SmManager::drop_table(const std::string& tab_name, Context* context) {
    if (!db_.is_table(tab_name)) throw TableNotFoundError(tab_name);
    TabMeta &tab = db_.get_table(tab_name);
    for (auto &index : tab.indexes) {       // 1. 删索引
        auto index_name = ix_manager_->get_index_name(tab_name, index.cols);
        if (ihs_.count(index_name) > 0) { ix_manager_->close_index(ihs_[index_name].get()); ihs_.erase(index_name); }
        ix_manager_->destroy_index(tab_name, index.cols);
    }
    auto fh_iter = fhs_.find(tab_name);     // 2. 关表文件
    if (fh_iter != fhs_.end()) { rm_manager_->close_file(fh_iter->second.get()); fhs_.erase(fh_iter); }
    rm_manager_->destroy_file(tab_name);    // 3. 删物理文件
    db_.tabs_.erase(tab_name);              // 4. 删元数据
    flush_meta();
}

// show tables / desc table：用 RecordPrinter 输出（同时写 output.txt，受 output_file_on_ 控制）
void SmManager::show_tables(Context* context) { /* "| Tables |" 表头 + 每个表名一行 */ }
void SmManager::desc_table(const std::string& tab_name, Context* context) {
    // 输出列：Field | Type | Index（col.index ? "YES" : "NO"）
}
```

### 4.3 索引操作

```cpp
// 建索引（重点）
void SmManager::create_index(const std::string& tab_name,
                             const std::vector<std::string>& col_names, Context* context) {
    auto& table_meta = db_.get_table(tab_name);
    if (table_meta.is_index(col_names)) throw IndexExistsError(tab_name, col_names);

    // 1. 如果磁盘有残留索引文件但元数据没有 → 先删掉（避免 create_file 用旧文件）
    auto&& ix_name = ix_manager_->get_index_name(tab_name, col_names);
    if (disk_manager_->is_file(ix_name)) { /* 构建 col_metas 后 destroy_index */ }

    // 2. 构建索引列元数据 + 总长
    std::vector<ColMeta> col_metas; int total_len = 0;
    for (auto& col_name : col_names) { col_metas.emplace_back(*table_meta.get_col(col_name)); total_len += col_metas.back().len; }

    // 3. 再次清理残留 + 建索引文件 + 打开
    std::string actual_ix_name = ix_manager_->get_index_name(tab_name, col_metas);
    if (disk_manager_->is_file(actual_ix_name)) disk_manager_->destroy_file(actual_ix_name);
    ix_manager_->create_index(tab_name, col_metas);
    auto&& ih = ix_manager_->open_index(tab_name, col_metas);

    // 4. ⭐ 全表扫描回填索引（逐条记录提取键插入 B+ 树；重复键 → 回滚并抛 Duplicate key）
    auto&& fh = fhs_[tab_name];
    char* key = new char[total_len];
    for (auto&& scan = std::make_unique<RmScan>(fh.get()); !scan->is_end(); scan->next()) {
        auto&& rid = scan->rid();
        auto&& record = fh->get_record(rid, context);
        int offset = 0;
        for (auto& col_meta : col_metas) {
            memcpy(key + offset, record->data + col_meta.offset, col_meta.len);
            offset += col_meta.len;
        }
        page_id_t result = ih->insert_entry(key, rid, context->txn_);
        if (result == IX_NO_PAGE) {         // 唯一性冲突
            delete[] key;
            ix_manager_->close_index(ih.get());
            ix_manager_->destroy_index(tab_name, col_metas);
            throw InternalError("Duplicate key in unique index");
        }
    }
    delete[] key;

    // 5. 更新元数据 + 句柄 + 刷盘
    IndexMeta index_meta;
    index_meta.tab_name = tab_name; index_meta.col_tot_len = total_len;
    index_meta.col_num = (int)col_names.size(); index_meta.cols = col_metas;
    table_meta.indexes.push_back(index_meta);
    ihs_[ix_name] = std::move(ih);
    flush_meta();
}

// 删索引：关句柄 → 删文件 → 从元数据移除 → 刷盘
void SmManager::drop_index(const std::string& tab_name, const std::vector<std::string>& col_names, Context* context) { ... }
void SmManager::drop_index(const std::string& tab_name, const std::vector<ColMeta>& cols, Context* context) {
    // 重载：把 ColMeta 列表转成列名列表后调上面的版本
}

// show index：输出 "| table | unique | (col1,col2,...) |" 到 output.txt 与客户端
void SmManager::show_index(const std::string& tab_name, Context* context) { ... }

// 刷所有表/索引脏页 + 元数据（静态检查点用）
void SmManager::flush_all_pages() {
    for (auto& [tab_name, fh] : fhs_) { fh->flush_file_hdr(); buffer_pool_manager_->flush_all_pages(fh->GetFd()); }
    for (auto& [ix_name, ih] : ihs_)   { buffer_pool_manager_->flush_all_pages(ih->GetFd()); }
    flush_meta();
}
```

---

## 五、参数设置

| 参数 | 位置 | 说明 |
| --- | --- | --- |
| `DB_META_NAME = "db.meta"` | `common/config.h` | 元数据文件名 |
| `output.txt` 开关 | `Context::output_file_on_` | 是否把 DDL 结果写入 output.txt |

---

## 六、傻瓜式修改指南

### 6.1 建表允许更长记录

`create_table` 里 `record_size = 所有列长之和`，超 `RM_MAX_RECORD_SIZE`(512) 会报错 → 改 `record/rm_defs.h` 的 `RM_MAX_RECORD_SIZE`。

### 6.2 CREATE INDEX 提速（大数据表）

回填是"逐条插入 B+ 树"，慢在随机插入。可选：
- 先 `LOAD` 数据再建索引（比先建索引再插快）；
- 或实现"批量构建 B+ 树"（把键排序后自底向上建树）——改动大，慎做。

### 6.3 修改 show/desc 输出格式

`show_tables / desc_table / show_index` 里的输出行格式（RecordPrinter 列 + output.txt 行）就是判题要的格式，改前先看题目要求。

---

## 七、常见问题排查

| 现象 | 排查路径 |
| --- | --- |
| 建表报 Duplicate table | 表已存在（db.meta 里有），先 drop 或换名 |
| 建索引报 Duplicate key | 表中已有重复键（唯一索引要求全表唯一）；查回填循环 |
| DROP TABLE 后同名新表数据错乱 | execution 的 T_DropTable 会清 MVCC/SSI 记录，若绕过它直接调 drop_table 需自己清理 |
| db.meta 损坏 | 直接看文本文件，按 ColMeta/IndexMeta/TabMeta 的格式人工修复 |
| 开库报 File not found | db 目录里缺表文件或 db.log；数据库不完整 |
