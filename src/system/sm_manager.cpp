/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

// ============================================================================
// 文件头注释（2026 备赛注释工程：仅增加注释，未改动任何代码）
// ----------------------------------------------------------------------------
// 文件作用：系统目录管理器实现（SmManager）。管理数据库生命周期与元数据：
//   create/drop/open/close database —— 库级操作
//   create_table / drop_table / create_index / drop_index —— 表与索引 DDL
//   get_table / get_db —— 元数据查询
//   每个数据库 = 同名文件夹（.rm 数据文件 + .ix 索引文件 + meta 目录信息）。
// 对应声明：system/sm_manager.h。
// 涉及章节：第 9 章视图（create/drop view 在此扩展视图元数据）。
// ============================================================================

#include "sm_manager.h"

#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <chrono>
#include <fstream>

#include <algorithm>

#include "index/ix.h"
#include "record/rm.h"
#include "record/rm_scan.h"
#include "record_printer.h"
#include "net/wire_response.h"

/**
 * @description: 判断是否为一个文件夹
 * @return {bool} 返回是否为一个文件夹
 * @param {string&} db_name 数据库文件名称，与文件夹同名
 */
bool SmManager::is_dir(const std::string& db_name) {
    struct stat st;
    return stat(db_name.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

/**
 * @description: 创建数据库，所有的数据库相关文件都放在数据库同名文件夹下
 * @param {string&} db_name 数据库名称
 */
void SmManager::create_db(const std::string& db_name) {
    if (is_dir(db_name)) {
        throw DatabaseExistsError(db_name);
    }
    //为数据库创建一个子目录
    std::string cmd = "mkdir " + db_name;
    if (system(cmd.c_str()) < 0) {  // 创建一个名为db_name的目录
        throw UnixError();
    }
    if (chdir(db_name.c_str()) < 0) {  // 进入名为db_name的目录
        throw UnixError();
    }
    //创建系统目录
    DbMeta *new_db = new DbMeta();
    new_db->name_ = db_name;

    // 注意，此处ofstream会在当前目录创建(如果没有此文件先创建)和打开一个名为DB_META_NAME的文件
    std::ofstream ofs(DB_META_NAME);

    // 将new_db中的信息，按照定义好的operator<<操作符，写入到ofs打开的DB_META_NAME文件中
    ofs << *new_db;  // 注意：此处重载了操作符<<

    delete new_db;

    // 创建日志文件
    disk_manager_->create_file(LOG_FILE_NAME);

    // 创建干净关闭标记：数据库刚创建，没有任何崩溃历史
    std::ofstream clean_marker(DB_CLEAN_SHUTDOWN_MARKER, std::ios::trunc);
    clean_marker.close();

    // 回到根目录
    if (chdir("..") < 0) {
        throw UnixError();
    }
}

/**
 * @description: 删除数据库，同时需要清空相关文件以及数据库同名文件夹
 * @param {string&} db_name 数据库名称，与文件夹同名
 */
void SmManager::drop_db(const std::string& db_name) {
    if (!is_dir(db_name)) {
        throw DatabaseNotFoundError(db_name);
    }
    std::string cmd = "rm -r " + db_name;
    if (system(cmd.c_str()) < 0) {
        throw UnixError();
    }
}

/**
 * @description: 打开数据库，找到数据库对应的文件夹，并加载数据库元数据和相关文件
 * @param {string&} db_name 数据库名称，与文件夹同名
 */
void SmManager::open_db(const std::string& db_name) {
    if (!is_dir(db_name)) {
        throw DatabaseNotFoundError(db_name);
    }
    
    // 进入数据库文件夹
    if (chdir(db_name.c_str()) < 0) {
        throw UnixError();
    }
    
    // 读取数据库元数据文件
    std::ifstream ifs(DB_META_NAME);
    if (!ifs.is_open()) {
        throw UnixError();
    }
    ifs >> db_;  // 使用重载的>>操作符读取数据库元数据
    
    // 崩溃检测：正常关闭（close_db）会创建 DB_CLEAN_SHUTDOWN_MARKER；
    // SIGKILL 等强制终止不会创建。marker 缺失 => 上次进程未正常关闭，
    // 磁盘上的旧索引树可能处于"父节点已刷盘、子节点未落盘"的半落盘状态，
    // 必须从数据页全量重建索引，而不是直接打开旧索引树。
    bool crashed = !disk_manager_->is_file(DB_CLEAN_SHUTDOWN_MARKER);
    if (!crashed) {
        // 正常关闭：消费 marker，避免下次启动重复判断
        std::remove(DB_CLEAN_SHUTDOWN_MARKER.c_str());
    }
    
    // 打开数据库中所有表的数据文件
    for (auto &entry : db_.tabs_) {
        auto &tab = entry.second;
        fhs_.emplace(tab.name, rm_manager_->open_file(tab.name));
        
        if (crashed) {
            // 崩溃恢复：以磁盘文件实际大小修正数据文件头，覆盖崩溃时
            // buffer pool 中已落盘但文件头未刷写的页分配信息
            fhs_.at(tab.name)->rebuild_file_hdr_from_disk();
        }
        
        // 打开表上的所有索引文件
        for (auto &index : tab.indexes) {
            auto index_name = ix_manager_->get_index_name(tab.name, index.cols);
            ihs_.emplace(index_name, ix_manager_->open_index(tab.name, index.cols));
        }
    }

    // 崩溃恢复：丢弃可能半落盘的旧索引树，从数据页全量重建索引。
    // 索引初始与数据页一致后，redo/undo 阶段的增量索引修正全部幂等安全。
    if (crashed) {
        rebuild_indexes_after_crash();
    }
    
    // 打开日志文件（用于故障恢复）
    int log_fd = disk_manager_->open_file(LOG_FILE_NAME);
    disk_manager_->SetLogFd(log_fd);
}

/**
 * @description: 把数据库相关的元数据刷入磁盘中
 */
void SmManager::flush_meta() {
    // 默认清空文件
    std::ofstream ofs(DB_META_NAME);
    ofs << db_;
}

/**
 * @description: 关闭数据库并把数据落盘
 */
void SmManager::close_db() {
    // 正常关闭：所有脏页（数据 + 索引 + 文件头）落盘
    flush_all_pages();
    
    // 关闭所有索引文件
    ihs_.clear();
    
    // 关闭所有表的数据文件
    fhs_.clear();
    
    // 刷新数据库元数据到磁盘
    flush_meta();
    
    // 正常关闭后所有脏页已落盘，WAL 不再需要：
    // 截断日志 + 删除检查点元数据，避免下次启动重复重放陈旧日志
    disk_manager_->truncate_log();
    disk_manager_->sync_log();
    if (disk_manager_->is_file(CHECKPOINT_META_NAME)) {
        std::remove(CHECKPOINT_META_NAME.c_str());
    }
    
    // 写干净关闭标记：下次 open_db 据此判断无需走崩溃恢复
    std::ofstream clean_marker(DB_CLEAN_SHUTDOWN_MARKER, std::ios::trunc);
    clean_marker.close();
    
    // 回到上级目录
    if (chdir("..") < 0) {
        throw UnixError();
    }
}

// 崩溃恢复专用：丢弃可能半落盘的旧索引树（父节点已刷盘、子节点未落盘），
// 从数据页全量重建所有索引（批量收集 (key,rid) + bulk_load 自底向上建树，O(N)）。
// 声明见 sm_manager.h。
void SmManager::rebuild_indexes_after_crash() {
    auto build_started = std::chrono::steady_clock::now();
    size_t total_entries = 0;
    for (auto &entry : db_.tabs_) {
        auto &tab = entry.second;
        auto *fh = fhs_.at(tab.name).get();
        for (auto &index : tab.indexes) {
            auto ix_name = ix_manager_->get_index_name(tab.name, index.cols);
            
            // 1. 丢弃可能半落盘的旧索引树（崩溃时父节点已刷盘、子节点未落盘，
            //    直接打开会导致恢复后的索引扫描缺行/报错），重建为空树
            auto it = ihs_.find(ix_name);
            if (it != ihs_.end()) {
                ix_manager_->close_index(it->second.get());  // 释放 fd 后再销毁文件
                ihs_.erase(it);
            }
            if (ix_manager_->exists(tab.name, index.cols)) {
                ix_manager_->destroy_index(tab.name, index.cols);
            }
            ix_manager_->create_index(tab.name, index.cols);
            auto ih = ix_manager_->open_index(tab.name, index.cols);
            
            // 2. 全表扫描数据页，收集 (key, rid) 后批量建树。
            //    数据页是 SIGKILL 后磁盘上最可靠的事实来源，索引因此与数据一致。
            //    批量构建（排序 + 自底向上建树，O(N)）取代逐条 insert_entry 的 O(N log N)；
            //    收集阶段用 scan_records 每页只 fetch 一次，避免 RmScan+get_record
            //    逐条 fetch_page/堆分配，千万级行 × 多索引场景下重建耗时可降到秒级。
            size_t entries = 0;
            {
                // 预分配：按"页数 × 每页记录数"估算行数，避免千万级 vector 反复扩容搬运
                const RmFileHdr fhdr = fh->get_file_hdr();
                std::vector<std::pair<std::string, Rid>> key_rids;
                key_rids.reserve(static_cast<size_t>(fhdr.num_pages) * fhdr.num_records_per_page);
                std::string key(index.col_tot_len, '\0');  // 复用缓冲，避免逐条分配
                auto t_collect0 = std::chrono::steady_clock::now();
                fh->scan_records([&](const char *slot, const Rid &rid) {
                    int offset = 0;
                    for (int i = 0; i < index.col_num; ++i) {
                        memcpy(key.data() + offset, slot + index.cols[i].offset, index.cols[i].len);
                        offset += index.cols[i].len;
                    }
                    key_rids.emplace_back(key, rid);
                });
                auto t_collect1 = std::chrono::steady_clock::now();
                // 重复 key：bulk_load 内部保留最先出现者（与原逐条插入的"重复即跳过"语义一致）
                ih->bulk_load(key_rids, /*enforce_unique=*/false);
                auto t_bulk1 = std::chrono::steady_clock::now();
                std::cerr << "[Recovery]   " << tab.name << "." << ix_name
                          << " entries=" << key_rids.size()
                          << " collect_ms=" << std::chrono::duration_cast<std::chrono::milliseconds>(t_collect1 - t_collect0).count()
                          << " bulk_ms=" << std::chrono::duration_cast<std::chrono::milliseconds>(t_bulk1 - t_collect1).count()
                          << std::endl;
                entries = key_rids.size();
            }
            total_entries += entries;
            
            ihs_.emplace(ix_name, std::move(ih));
        }
    }
    auto built = std::chrono::steady_clock::now();
    std::cerr << "[Recovery] index rebuild done: entries=" << total_entries
              << " ms=" << std::chrono::duration_cast<std::chrono::milliseconds>(built - build_started).count()
              << std::endl;
}

/**
 * @description: 显示所有的表,通过测试需要将其结果写入到output.txt,详情看题目文档
 * @param {Context*} context 
 */
void SmManager::show_tables(Context* context) {
    // Wire Protocol 路径：以 META -> ROW* -> RESULT_END 返回类型化结果。
    // 启动/重启测活会精确执行 "show tables"，空库返回 0 行是有效结果。
    if (context->wire_stream_ != nullptr) {
        std::vector<ColMeta> cols(1);
        cols[0].tab_name = "";
        cols[0].name = "Tables";
        cols[0].type = TYPE_STRING;
        cols[0].len = 64;
        cols[0].offset = 0;
        cols[0].index = false;
        context->wire_stream_->send_meta(cols);
        uint64_t n = 0;
        for (auto &entry : db_.tabs_) {
            char row[64];
            memset(row, 0, sizeof(row));
            const std::string &nm = entry.second.name;
            memcpy(row, nm.data(), std::min(nm.size(), sizeof(row) - 1));
            context->wire_stream_->send_row(cols, row);
            n++;
        }
        context->wire_stream_->send_result_end(n);
        return;
    }

    std::fstream outfile;
    if (context->output_file_on_) {
        outfile.open("output.txt", std::ios::out | std::ios::app);
        outfile << "| Tables |\n";
    }
    RecordPrinter printer(1);
    printer.print_separator(context);
    printer.print_record({"Tables"}, context);
    printer.print_separator(context);
    for (auto &entry : db_.tabs_) {
        auto &tab = entry.second;
        printer.print_record({tab.name}, context);
        if (context->output_file_on_) {
            outfile << "| " << tab.name << " |\n";
        }
    }
    printer.print_separator(context);
    if (context->output_file_on_) {
        outfile.close();
    }
}

/**
 * @description: 显示表的元数据
 * @param {string&} tab_name 表名称
 * @param {Context*} context 
 */
void SmManager::desc_table(const std::string& tab_name, Context* context) {
    TabMeta &tab = db_.get_table(tab_name);

    std::vector<std::string> captions = {"Field", "Type", "Index"};
    RecordPrinter printer(captions.size());
    // Print header
    printer.print_separator(context);
    printer.print_record(captions, context);
    printer.print_separator(context);
    // Print fields
    for (auto &col : tab.cols) {
        std::vector<std::string> field_info = {col.name, coltype2str(col.type), col.index ? "YES" : "NO"};
        printer.print_record(field_info, context);
    }
    // Print footer
    printer.print_separator(context);
}

/**
 * @description: 创建表
 * @param {string&} tab_name 表的名称
 * @param {vector<ColDef>&} col_defs 表的字段
 * @param {Context*} context 
 */
void SmManager::create_table(const std::string& tab_name, const std::vector<ColDef>& col_defs, Context* context) {
    if (db_.is_table(tab_name)) {
        throw TableExistsError(tab_name);
    }
    
    // Create table meta
    int curr_offset = 0;
    TabMeta tab;
    tab.name = tab_name;
    for (auto &col_def : col_defs) {
        ColMeta col = {.tab_name = tab_name,
                       .name = col_def.name,
                       .type = col_def.type,
                       .len = col_def.len,
                       .offset = curr_offset,
                       .index = false};
        curr_offset += col_def.len;
        tab.cols.push_back(col);
    }
    
    // Create & open record file
    int record_size = curr_offset;  // record_size就是col meta所占的大小（表的元数据也是以记录的形式进行存储的）
    rm_manager_->create_file(tab_name, record_size);
    db_.tabs_[tab_name] = tab;
    // fhs_[tab_name] = rm_manager_->open_file(tab_name);
    fhs_.emplace(tab_name, rm_manager_->open_file(tab_name));

    flush_meta();
}

/**
 * @description: 删除表
 * @param {string&} tab_name 表的名称
 * @param {Context*} context
 */
void SmManager::drop_table(const std::string& tab_name, Context* context) {
    if (!db_.is_table(tab_name)) {
        throw TableNotFoundError(tab_name);
    }
    
    TabMeta &tab = db_.get_table(tab_name);
    
    // 删除表上的所有索引
    for (auto &index : tab.indexes) {
        auto index_name = ix_manager_->get_index_name(tab_name, index.cols);
        
        // 先关闭索引句柄（如果打开的话）
        if (ihs_.count(index_name) > 0) {
            ix_manager_->close_index(ihs_[index_name].get());
            ihs_.erase(index_name);
        }
        
        // 删除索引文件
        ix_manager_->destroy_index(tab_name, index.cols);
    }
    
    // 关闭并删除表的数据文件
    // 1. 先获取文件句柄指针，手动关闭文件
    auto fh_iter = fhs_.find(tab_name);
    if (fh_iter != fhs_.end()) {
        // 关闭文件：调用 RmManager::close_file
        rm_manager_->close_file(fh_iter->second.get());
        // 从文件句柄映射中移除
        fhs_.erase(fh_iter);
    }
    
    // 2. 删除物理文件
    rm_manager_->destroy_file(tab_name);
    
    // 从数据库元数据中删除表信息
    db_.tabs_.erase(tab_name);
    
    // 刷新元数据到磁盘
    flush_meta();
}

/**
 * @description: 创建索引
 * @param {string&} tab_name 表的名称
 * @param {vector<string>&} col_names 索引包含的字段名称
 * @param {Context*} context
 */
void SmManager::create_index(const std::string& tab_name, const std::vector<std::string>& col_names, Context* context) {
    // 异常情况检查放前面
    auto& table_meta = db_.get_table(tab_name);
    
    // 检查索引是否已存在（优先检查元数据）
    if (table_meta.is_index(col_names)) {
        throw IndexExistsError(tab_name, col_names);
    }
    
    // 如果磁盘上有残留文件但元数据中没有，先删除残留文件
    auto&& ix_name = ix_manager_->get_index_name(tab_name, col_names);
    if (disk_manager_->is_file(ix_name)) {
        // 构建 col_metas 用于删除
        std::vector<ColMeta> temp_cols;
        for (auto& col_name : col_names) {
            temp_cols.emplace_back(*table_meta.get_col(col_name));
        }
        try {
            ix_manager_->destroy_index(tab_name, temp_cols);
            
            // 验证文件是否真的被删除
            if (disk_manager_->is_file(ix_name)) {
                throw InternalError("Failed to delete residual index file: " + ix_name);
            }
        } catch (const std::exception& e) {
            throw;
        }
    }
    
    // 构建索引列元数据
    std::vector<ColMeta> col_metas;
    col_metas.reserve(col_names.size());
    auto total_len = 0;
    for (auto& col_name : col_names) {
        col_metas.emplace_back(*table_meta.get_col(col_name));
        total_len += col_metas.back().len;
    }
    
    // CRITICAL FIX: 在创建索引前删除任何残留文件
    // create_index() 调用 create_file() 不会覆盖已存在的文件
    // 如果文件已存在，create_file() 会抛出异常或者使用旧文件
    std::string actual_ix_name = ix_manager_->get_index_name(tab_name, col_metas);
    if (disk_manager_->is_file(actual_ix_name)) {
        disk_manager_->destroy_file(actual_ix_name);
    }
    
    // 创建索引文件
    ix_manager_->create_index(tab_name, col_metas);
    auto&& ih = ix_manager_->open_index(tab_name, col_metas);
    
    auto&& fh = fhs_[tab_name];
    
    // 扫描表，构建索引
    int offset = 0;
    int record_count = 0;
    char* key = new char[total_len];
    for (auto&& scan = std::make_unique<RmScan>(fh.get()); !scan->is_end(); scan->next()) {
        auto&& rid = scan->rid();
        auto&& record = fh->get_record(rid, context);
        offset = 0;
        for (auto& col_meta : col_metas) {
            memcpy(key + offset, record->data + col_meta.offset, col_meta.len);
            offset += col_meta.len;
        }
        
        // 插入B+树，检查唯一性
        page_id_t result = ih->insert_entry(key, rid, context->txn_);
        if (result == IX_NO_PAGE) {
            // 释放内存
            delete[] key;
            // 重复了，回滚
            ix_manager_->close_index(ih.get());
            ix_manager_->destroy_index(tab_name, col_metas);
            throw InternalError("Duplicate key in unique index");
        }
        record_count++;
    }
    // 释放内存
    delete[] key;
    
    // 更新表元索引数据
    IndexMeta index_meta;
    index_meta.tab_name = tab_name;
    index_meta.col_tot_len = total_len;
    index_meta.col_num = static_cast<int>(col_names.size());
    index_meta.cols = col_metas;
    table_meta.indexes.push_back(index_meta);
    
    // 插入索引句柄
    ihs_[ix_name] = std::move(ih);
    // 持久化
    flush_meta();
}

/**
 * @description: 删除索引
 * @param {string&} tab_name 表名称
 * @param {vector<string>&} col_names 索引包含的字段名称
 * @param {Context*} context
 */
void SmManager::drop_index(const std::string& tab_name, const std::vector<std::string>& col_names, Context* context) {
    // 1. 检查表是否存在
    if (!db_.is_table(tab_name)) {
        throw TableNotFoundError(tab_name);
    }
    
    TabMeta &tab = db_.get_table(tab_name);
    
    // 2. 检查索引是否存在
    if (!tab.is_index(col_names)) {
        throw IndexNotFoundError(tab_name, col_names);
    }
    
    // 3. 获取索引元数据
    auto index_meta_iter = tab.get_index_meta(col_names);
    
    // 4. 先关闭索引句柄
    auto index_name = ix_manager_->get_index_name(tab_name, index_meta_iter->cols);
    
    // 检查索引句柄是否存在并关闭
    if (ihs_.count(index_name) > 0) {
        // 关闭索引文件
        ix_manager_->close_index(ihs_[index_name].get());
        // 从map中移除
        ihs_.erase(index_name);
    }
    
    // 5. 删除索引文件
    ix_manager_->destroy_index(tab_name, index_meta_iter->cols);
    
    // 6. 从表元数据中移除索引
    tab.indexes.erase(index_meta_iter);
    
    // 7. 刷新元数据
    flush_meta();
}

/**
 * @description: 删除索引
 * @param {string&} tab_name 表名称
 * @param {vector<ColMeta>&} 索引包含的字段元数据
 * @param {Context*} context
 */
void SmManager::drop_index(const std::string& tab_name, const std::vector<ColMeta>& cols, Context* context) {
    std::vector<std::string> col_names;
    for (const auto &col : cols) {
        col_names.push_back(col.name);
    }
    drop_index(tab_name, col_names, context);
}


/**
 * @description: 显示表的索引
 * @param {string&} tab_name 表名称
 * @param {Context*} context
 */
void SmManager::show_index(const std::string& tab_name, Context* context) {
    // 检查表是否存在
    if (!db_.is_table(tab_name)) {
        throw TableNotFoundError(tab_name);
    }
    
    TabMeta &tab = db_.get_table(tab_name);
    
    // 打印索引信息到 output.txt
    std::fstream outfile;
    if (context->output_file_on_) {
        outfile.open("output.txt", std::ios::out | std::ios::app);
    }
    
    for (const auto &index : tab.indexes) {
        // 输出格式: | table_name | unique | (col1,col2,...) |
        if (context->output_file_on_) {
            outfile << "| " << tab_name << " | unique | (";
            for (size_t i = 0; i < index.cols.size(); ++i) {
                if (i > 0) outfile << ",";
                outfile << index.cols[i].name;
            }
            outfile << ") |\n";
        }
        
        // 同时输出到客户端
        std::string output = "| " + tab_name + " | unique | (";
        for (size_t i = 0; i < index.cols.size(); ++i) {
            if (i > 0) output += ",";
            output += index.cols[i].name;
        }
        output += ") |\n";
        
        // Wire Protocol 路径没有文本缓冲区，跳过写入（否则 nullptr-1 越界写）
        if (context->text_buffer_writable() &&
            *(context->offset_) + output.length() < BUFFER_LENGTH) {
            memcpy(context->data_send_ + *(context->offset_), output.c_str(), output.length());
            *(context->offset_) += output.length();
        }
    }
    
    if (context->output_file_on_) {
        outfile.close();
    }
}
