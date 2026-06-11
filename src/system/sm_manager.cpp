/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#include "sm_manager.h"

#include <sys/stat.h>
#include <unistd.h>

#include <fstream>

#include "index/ix.h"
#include "record/rm.h"
#include "record_printer.h"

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
    
    // 打开数据库中所有表的数据文件
    for (auto &entry : db_.tabs_) {
        auto &tab = entry.second;
        fhs_.emplace(tab.name, rm_manager_->open_file(tab.name));
        
        // 打开表上的所有索引文件
        for (auto &index : tab.indexes) {
            auto index_name = ix_manager_->get_index_name(tab.name, index.cols);
            ihs_.emplace(index_name, ix_manager_->open_index(tab.name, index.cols));
        }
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
    // 刷新数据库元数据到磁盘
    flush_meta();
    
    // 关闭所有索引文件
    ihs_.clear();
    
    // 关闭所有表的数据文件
    fhs_.clear();
    
    // 回到上级目录
    if (chdir("..") < 0) {
        throw UnixError();
    }
}

/**
 * @description: 显示所有的表,通过测试需要将其结果写入到output.txt,详情看题目文档
 * @param {Context*} context 
 */
void SmManager::show_tables(Context* context) {
    std::fstream outfile;
    outfile.open("output.txt", std::ios::out | std::ios::app);
    outfile << "| Tables |\n";
    RecordPrinter printer(1);
    printer.print_separator(context);
    printer.print_record({"Tables"}, context);
    printer.print_separator(context);
    for (auto &entry : db_.tabs_) {
        auto &tab = entry.second;
        printer.print_record({tab.name}, context);
        outfile << "| " << tab.name << " |\n";
    }
    printer.print_separator(context);
    outfile.close();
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
    
    std::cerr << "DEBUG create_table: Creating table " << tab_name << std::endl;
    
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
    
    std::cerr << "DEBUG create_table: New table has " << tab.indexes.size() << " indexes (should be 0)" << std::endl;
    
    // Create & open record file
    int record_size = curr_offset;  // record_size就是col meta所占的大小（表的元数据也是以记录的形式进行存储的）
    rm_manager_->create_file(tab_name, record_size);
    db_.tabs_[tab_name] = tab;
    // fhs_[tab_name] = rm_manager_->open_file(tab_name);
    fhs_.emplace(tab_name, rm_manager_->open_file(tab_name));

    flush_meta();
    
    std::cerr << "DEBUG create_table: After flush, table " << tab_name 
              << " has " << db_.tabs_[tab_name].indexes.size() << " indexes" << std::endl;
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
    
    std::cerr << "DEBUG drop_table: Dropping table " << tab_name 
              << " with " << tab.indexes.size() << " indexes" << std::endl;
    
    // 删除表上的所有索引
    for (auto &index : tab.indexes) {
        auto index_name = ix_manager_->get_index_name(tab_name, index.cols);
        
        std::cerr << "DEBUG drop_table: Deleting index " << index_name << std::endl;
        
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
    
    std::cerr << "DEBUG drop_table: After erase, is_table(" << tab_name << ")=" 
              << db_.is_table(tab_name) << std::endl;
    
    // 刷新元数据到磁盘
    flush_meta();
    
    std::cerr << "DEBUG drop_table: Completed" << std::endl;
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
    
    // 调试：输出当前表的索引数量
    std::cerr << "DEBUG create_index: table=" << tab_name 
              << ", existing indexes=" << table_meta.indexes.size() << std::endl;
    for (size_t i = 0; i < table_meta.indexes.size(); ++i) {
        std::cerr << "  Index " << i << ": col_num=" << table_meta.indexes[i].col_num;
        for (const auto& col : table_meta.indexes[i].cols) {
            std::cerr << " " << col.name;
        }
        std::cerr << std::endl;
    }
    
    // 检查索引是否已存在（优先检查元数据）
    if (table_meta.is_index(col_names)) {
        std::cerr << "DEBUG: Index found in metadata!" << std::endl;
        throw IndexExistsError(tab_name, col_names);
    }
    
    // 如果磁盘上有残留文件但元数据中没有，先删除残留文件
    auto&& ix_name = ix_manager_->get_index_name(tab_name, col_names);
    std::cerr << "DEBUG: Checking disk file: " << ix_name << std::endl;
    if (disk_manager_->is_file(ix_name)) {
        std::cerr << "DEBUG: Found residual index file, deleting: " << ix_name << std::endl;
        // 构建 col_metas 用于删除
        std::vector<ColMeta> temp_cols;
        for (auto& col_name : col_names) {
            temp_cols.emplace_back(*table_meta.get_col(col_name));
        }
        try {
            ix_manager_->destroy_index(tab_name, temp_cols);
            std::cerr << "DEBUG: destroy_index() called successfully" << std::endl;
            
            // 验证文件是否真的被删除
            if (disk_manager_->is_file(ix_name)) {
                std::cerr << "ERROR: File still exists after destroy_index()!" << std::endl;
                throw InternalError("Failed to delete residual index file: " + ix_name);
            }
            std::cerr << "DEBUG: Residual file deleted and verified" << std::endl;
        } catch (const std::exception& e) {
            std::cerr << "ERROR: destroy_index() failed: " << e.what() << std::endl;
            throw;
        }
    } else {
        std::cerr << "DEBUG: No residual file found, proceeding with creation" << std::endl;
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
    std::cerr << "DEBUG: Actual index filename will be: " << actual_ix_name << std::endl;
    if (disk_manager_->is_file(actual_ix_name)) {
        std::cerr << "WARNING: Deleting existing index file before create: " << actual_ix_name << std::endl;
        disk_manager_->destroy_file(actual_ix_name);
        std::cerr << "DEBUG: Old file deleted" << std::endl;
    }
    
    // 创建索引文件
    std::cerr << "DEBUG: Calling ix_manager_->create_index()" << std::endl;
    ix_manager_->create_index(tab_name, col_metas);
    std::cerr << "DEBUG: Calling ix_manager_->open_index()" << std::endl;
    auto&& ih = ix_manager_->open_index(tab_name, col_metas);
    
    auto&& fh = fhs_[tab_name];
    
    std::cerr << "DEBUG: Starting to scan table and insert into index" << std::endl;
    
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
        
        // 打印要插入的键值
        if (col_metas[0].type == TYPE_INT) {
            std::cerr << "DEBUG: Inserting key #" << record_count << ": " << *(int*)key << std::endl;
        }
        
        // 插入B+树，检查唯一性
        page_id_t result = ih->insert_entry(key, rid, context->txn_);
        if (result == IX_NO_PAGE) {
            std::cerr << "ERROR: Duplicate key detected at record #" << record_count << std::endl;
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
    
    std::cerr << "DEBUG: Successfully inserted " << record_count << " records into index" << std::endl;
    
    // 更新表元索引数据
    IndexMeta index_meta;
    index_meta.tab_name = tab_name;
    index_meta.col_tot_len = total_len;
    index_meta.col_num = static_cast<int>(col_names.size());
    index_meta.cols = col_metas;
    table_meta.indexes.push_back(index_meta);
    
    std::cerr << "DEBUG: Added index metadata, now table has " << table_meta.indexes.size() << " indexes" << std::endl;
    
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
    outfile.open("output.txt", std::ios::out | std::ios::app);
    
    for (const auto &index : tab.indexes) {
        // 输出格式: | table_name | unique | (col1,col2,...) |
        outfile << "| " << tab_name << " | unique | (";
        for (size_t i = 0; i < index.cols.size(); ++i) {
            if (i > 0) outfile << ",";
            outfile << index.cols[i].name;
        }
        outfile << ") |\n";
        
        // 同时输出到客户端
        std::string output = "| " + tab_name + " | unique | (";
        for (size_t i = 0; i < index.cols.size(); ++i) {
            if (i > 0) output += ",";
            output += index.cols[i].name;
        }
        output += ") |\n";
        
        memcpy(context->data_send_ + *(context->offset_), output.c_str(), output.length());
        *(context->offset_) += output.length();
    }
    
    outfile.close();
}
