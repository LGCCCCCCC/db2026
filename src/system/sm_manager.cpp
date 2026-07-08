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

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>

#include "index/ix.h"
#include "record/rm.h"
#include "record_printer.h"
#include "transaction/transaction_manager.h"

namespace {

void make_index_key(const IndexMeta &index, const RmRecord *rec, char *key) {
    int offset = 0;
    for (auto &col : index.cols) {
        memcpy(key + offset, rec->data + col.offset, col.len);
        offset += col.len;
    }
}

bool output_file_enabled(Context *context) {
    return context == nullptr || context->output_file_enabled();
}

void refresh_col_index(TabMeta &tab) {
    for (auto &col : tab.cols) {
        col.index = false;
    }
    for (auto &index : tab.indexes) {
        for (auto &index_col : index.cols) {
            auto col = tab.get_col(index_col.name);
            col->index = true;
        }
    }
}

void parse_csv_line(const std::string &line, std::vector<std::string> &fields) {
    fields.clear();
    size_t start = 0;
    for (size_t i = 0; i <= line.size(); ++i) {
        if (i == line.size() || line[i] == ',') {
            size_t len = i - start;
            if (len > 0 && line[start + len - 1] == '\r') {
                len--;
            }
            fields.emplace_back(line.data() + start, len);
            start = i + 1;
        }
    }
}

struct LoadIndexEntry {
    const IndexMeta *index;
    IxIndexHandle *ih;
    std::vector<char> key;
};

bool is_csv_header(const std::vector<std::string> &fields, const TabMeta &tab) {
    if (fields.size() != tab.cols.size()) {
        return false;
    }
    for (size_t i = 0; i < fields.size(); ++i) {
        if (fields[i] != tab.cols[i].name) {
            return false;
        }
    }
    return true;
}

void write_csv_field(const std::string &field, const ColMeta &col, RmRecord &rec) {
    char *dest = rec.data + col.offset;
    if (col.type == TYPE_INT) {
        char *end = nullptr;
        errno = 0;
        long value = std::strtol(field.c_str(), &end, 10);
        if (end == field.c_str() || *end != '\0' || errno != 0) {
            throw IncompatibleTypeError(coltype2str(col.type), "STRING");
        }
        int int_value = static_cast<int>(value);
        memcpy(dest, &int_value, sizeof(int));
    } else if (col.type == TYPE_FLOAT) {
        char *end = nullptr;
        errno = 0;
        float value = std::strtof(field.c_str(), &end);
        if (end == field.c_str() || *end != '\0' || errno != 0) {
            throw IncompatibleTypeError(coltype2str(col.type), "STRING");
        }
        memcpy(dest, &value, sizeof(float));
    } else {
        if ((int)field.size() > col.len) {
            throw StringOverflowError();
        }
        memset(dest, 0, col.len);
        memcpy(dest, field.data(), field.size());
    }
}

}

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
    if(!is_dir(db_name))
        throw DatabaseNotFoundError(db_name);

    // 进入数据库目录
    if(chdir(db_name.c_str())<0)
        throw UnixError();

    // 读取元数据
    std::ifstream ifs(DB_META_NAME);
    if(!ifs.is_open())
        throw FileNotFoundError(DB_META_NAME);

    ifs>>db_;
    ifs.close();

    // 打开表文件并装载数据
    fhs_.clear();
    ihs_.clear();
    for(auto &tab:db_.tabs_) {
        refresh_col_index(tab.second);
        fhs_.emplace(tab.first, rm_manager_->open_file(tab.first));
        for (auto &index : tab.second.indexes) {
            auto ix_name = ix_manager_->get_index_name(tab.first, index.cols);
            ihs_.emplace(ix_name, ix_manager_->open_index(tab.first, index.cols));
        }
    }
}

/**
 * @description: 把数据库相关的元数据刷入磁盘中
 */
void SmManager::flush_meta() {
    // 默认清空文件
    std::ofstream ofs(DB_META_NAME);
    ofs << db_;
}

void SmManager::flush_db() {
    flush_meta();
    for (auto &tab : fhs_) {
        auto file_hdr = tab.second->get_file_hdr();
        disk_manager_->write_page(tab.second->GetFd(), RM_FILE_HDR_PAGE, (char *)&file_hdr, sizeof(file_hdr));
        buffer_pool_manager_->flush_all_pages(tab.second->GetFd());
    }
    for (auto &index : ihs_) {
        ix_manager_->flush_index(index.second.get());
    }
}

void SmManager::flush_table_pages(const std::string &tab_name, const std::set<int> &page_nos) {
    auto fh_it = fhs_.find(tab_name);
    if (fh_it == fhs_.end()) {
        return;
    }
    auto fh = fh_it->second.get();
    auto file_hdr = fh->get_file_hdr();
    disk_manager_->write_page(fh->GetFd(), RM_FILE_HDR_PAGE, (char *)&file_hdr, sizeof(file_hdr));
    for (int page_no : page_nos) {
        buffer_pool_manager_->flush_page({fh->GetFd(), page_no});
    }
}

void SmManager::rebuild_indexes() {
    for (auto &entry : db_.tabs_) {
        TabMeta &tab = entry.second;
        auto indexes = tab.indexes;
        for (auto &index : indexes) {
            auto ix_name = ix_manager_->get_index_name(tab.name, index.cols);
            auto ih = ihs_.find(ix_name);
            if (ih != ihs_.end()) {
                ix_manager_->close_index(ih->second.get());
                ihs_.erase(ih);
            }
            if (ix_manager_->exists(tab.name, index.cols)) {
                ix_manager_->destroy_index(tab.name, index.cols);
            }
            ix_manager_->create_index(tab.name, index.cols);
            std::unique_ptr<IxIndexHandle> new_ih = ix_manager_->open_index(tab.name, index.cols);
            RmFileHandle *fh = fhs_.at(tab.name).get();
            for (RmScan scan(fh); !scan.is_end(); scan.next()) {
                Rid rid = scan.rid();
                auto rec = fh->get_record(rid, nullptr);
                std::vector<char> key(index.col_tot_len);
                make_index_key(index, rec.get(), key.data());
                new_ih->insert_entry(key.data(), rid, nullptr);
            }
            ihs_.emplace(ix_name, std::move(new_ih));
        }
        refresh_col_index(tab);
    }
}

void SmManager::create_static_checkpoint(LogManager *log_manager, bool save_restart) {
    if (log_manager != nullptr) {
        log_manager->flush_log_to_disk();
    }
    int checkpoint_offset = disk_manager_->get_file_size(LOG_FILE_NAME);
    if (checkpoint_offset < 0) {
        checkpoint_offset = 0;
    }
    if (log_manager != nullptr) {
        CheckpointLogRecord checkpoint_log;
        log_manager->add_log_to_buffer(&checkpoint_log);
        log_manager->flush_log_to_disk();
    }
    flush_db();
    std::ofstream ofs(RESTART_FILE_NAME);
    ofs << (save_restart ? checkpoint_offset : 0);
}

void SmManager::load_csv(const std::string &file_name, const std::string &tab_name, Context *context) {
    if (!db_.is_table(tab_name)) {
        throw TableNotFoundError(tab_name);
    }
    std::ifstream ifs(file_name);
    if (!ifs.is_open()) {
        throw FileNotFoundError(file_name);
    }

    TabMeta &tab = db_.get_table(tab_name);
    RmFileHandle *fh = fhs_.at(tab_name).get();
    std::vector<LoadIndexEntry> load_indexes;
    load_indexes.reserve(tab.indexes.size());
    for (auto &index : tab.indexes) {
        auto ih = ihs_.at(ix_manager_->get_index_name(tab_name, index.cols)).get();
        load_indexes.push_back({&index, ih, std::vector<char>(index.col_tot_len)});
    }
    std::string line;
    std::vector<std::string> fields;
    fields.reserve(tab.cols.size());
    bool first_line = true;
    bool changed = false;
    try {
        while (std::getline(ifs, line)) {
            if (line.empty() || line == "\r") {
                continue;
            }
            parse_csv_line(line, fields);
            if (first_line) {
                first_line = false;
                if (is_csv_header(fields, tab)) {
                    continue;
                }
            }
            if (fields.size() != tab.cols.size()) {
                throw InvalidValueCountError();
            }

            RmRecord rec(fh->get_file_hdr().record_size);
            for (size_t i = 0; i < fields.size(); ++i) {
                write_csv_field(fields[i], tab.cols[i], rec);
            }

            Transaction *txn = context == nullptr ? nullptr : context->txn_;
            TransactionManager::check_insert_conflict(txn, tab_name, rec, tab);

            for (auto &load_index : load_indexes) {
                make_index_key(*load_index.index, &rec, load_index.key.data());
                std::vector<Rid> result;
                if (load_index.ih->get_value(load_index.key.data(), &result, txn)) {
                    throw IndexEntryExistsError();
                }
            }

            Rid temp_rid{-1, -1};
            TransactionManager::check_serializable_write(txn, tab_name, temp_rid, nullptr, &rec, tab.cols);

            // 注意：WAL日志在insert_record内部完成写入（先于unpin），保证日志先于脏页落盘
            Rid rid = fh->insert_record(rec.data, context, tab_name);

            for (size_t i = 0; i < load_indexes.size(); ++i) {
                auto &load_index = load_indexes[i];
                if (load_index.ih->insert_entry(load_index.key.data(), rid, txn) == IX_NO_PAGE) {
                    for (size_t j = 0; j < i; ++j) {
                        load_indexes[j].ih->delete_entry(load_indexes[j].key.data(), txn);
                    }
                    fh->delete_record(rid, context);
                    throw IndexEntryExistsError();
                }
            }

            if (txn != nullptr) {
                txn->append_write_record(new WriteRecord(WType::INSERT_TUPLE, tab_name, rid));
                if (TransactionManager::should_track_write(txn, tab_name)) {
                    TransactionManager::record_write(txn, tab_name, rid, rec, false);
                }
            }
            changed = true;
        }
    } catch (RMDBError &e) {
        if (changed) {
            throw std::runtime_error(e.what());
        }
        throw;
    }
}

/**
 * @description: 关闭数据库并把数据落盘
 */
void SmManager::close_db() {

    // 刷新元数据到磁盘
    flush_meta();
    for(auto &index : ihs_)
        ix_manager_->close_index(index.second.get());
    ihs_.clear();
    // 关闭所有的表文件
    for(auto &tab : fhs_)
        rm_manager_->close_file(tab.second.get());
    fhs_.clear();

    // 回到根目录
    if(chdir("..") < 0)
        throw UnixError();
}

/**
 * @description: 显示所有的表,通过测试需要将其结果写入到output.txt,详情看题目文档
 * @param {Context*} context 
 */
void SmManager::show_tables(Context* context) {
    std::fstream outfile;
    if (output_file_enabled(context)) {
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
        if (outfile.is_open()) {
            outfile << "| " << tab.name << " |\n";
        }
    }
    printer.print_separator(context);
    if (outfile.is_open()) {
        outfile.close();
    }
}

void SmManager::show_index(const std::string& tab_name, Context* context) {
    TabMeta &tab = db_.get_table(tab_name);
    std::fstream outfile;
    if (output_file_enabled(context)) {
        outfile.open("output.txt", std::ios::out | std::ios::app);
    }
    for (auto &index : tab.indexes) {
        std::string cols = "(";
        for (int i = 0; i < index.col_num; ++i) {
            if (i > 0) {
                cols += ",";
            }
            cols += index.cols[i].name;
        }
        cols += ")";
        std::string line = "| " + tab_name + " | unique | " + cols + " |\n";
        if (outfile.is_open()) {
            outfile << line;
        }
        if (context != nullptr && context->data_send_ != nullptr && context->offset_ != nullptr) {
            memcpy(context->data_send_ + *(context->offset_), line.c_str(), line.size());
            *(context->offset_) += line.size();
        }
    }
    if (outfile.is_open()) {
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
    if (db_.is_table(tab_name)) 
        throw TableExistsError(tab_name);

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

    if(!db_.is_table(tab_name))
        throw TableNotFoundError(tab_name);

    auto &tab = db_.get_table(tab_name);
    for (auto &index : tab.indexes) {
        auto ix_name = ix_manager_->get_index_name(tab_name, index.cols);
        auto ih = ihs_.find(ix_name);
        if (ih != ihs_.end()) {
            ix_manager_->close_index(ih->second.get());
            ihs_.erase(ih);
        }
        ix_manager_->destroy_index(tab_name, index.cols);
    }

    // 删除记录文件
    if(fhs_.find(tab_name)!=fhs_.end())
    {
        auto rmhandle = fhs_[tab_name].get();
        for(int i=0; i<rmhandle->get_file_hdr().num_pages;i++)
            buffer_pool_manager_->delete_page(PageId{rmhandle->GetFd(),i});
        rm_manager_->close_file(fhs_[tab_name].get());
        rm_manager_->destroy_file(tab_name);
        fhs_.erase(tab_name);
    }

    // 删除元数据
    db_.tabs_[tab_name].indexes.clear();
    db_.tabs_[tab_name].cols.clear();
    db_.tabs_.erase(tab_name);

    flush_meta();
}

/**
 * @description: 创建索引
 * @param {string&} tab_name 表的名称
 * @param {vector<string>&} col_names 索引包含的字段名称
 * @param {Context*} context
 */
void SmManager::create_index(const std::string& tab_name, const std::vector<std::string>& col_names, Context* context) {
    if (!db_.is_table(tab_name))
        throw TableNotFoundError(tab_name);
    TabMeta &tab = db_.get_table(tab_name);
    if (tab.is_index(col_names))
        throw IndexExistsError(tab_name, col_names);

    std::set<std::string> seen_cols;
    IndexMeta index_meta;
    index_meta.tab_name = tab_name;
    index_meta.col_tot_len = 0;
    index_meta.col_num = col_names.size();
    for (auto &col_name : col_names) {
        if (seen_cols.count(col_name) != 0) {
            throw RMDBError("Duplicate column in index: " + col_name);
        }
        seen_cols.insert(col_name);
        auto col = tab.get_col(col_name);
        index_meta.cols.push_back(*col);
        index_meta.col_tot_len += col->len;
    }

    ix_manager_->create_index(tab_name, index_meta.cols);
    std::unique_ptr<IxIndexHandle> ih = ix_manager_->open_index(tab_name, index_meta.cols);
    RmFileHandle *fh = fhs_.at(tab_name).get();
    try {
        for (RmScan scan(fh); !scan.is_end(); scan.next()) {
            Rid rid = scan.rid();
            auto rec = fh->get_record(rid, context);
            std::vector<char> key(index_meta.col_tot_len);
            make_index_key(index_meta, rec.get(), key.data());
            std::vector<Rid> result;
            if (ih->get_value(key.data(), &result, context == nullptr ? nullptr : context->txn_)) {
                throw IndexEntryExistsError();
            }
            ih->insert_entry(key.data(), rid, context == nullptr ? nullptr : context->txn_);
        }
    } catch (...) {
        ix_manager_->close_index(ih.get());
        ih.reset();
        ix_manager_->destroy_index(tab_name, index_meta.cols);
        throw;
    }

    auto ix_name = ix_manager_->get_index_name(tab_name, index_meta.cols);
    ihs_.emplace(ix_name, std::move(ih));
    tab.indexes.push_back(index_meta);
    refresh_col_index(tab);
    flush_meta();
}

/**
 * @description: 删除索引
 * @param {string&} tab_name 表名称
 * @param {vector<string>&} col_names 索引包含的字段名称
 * @param {Context*} context
 */
void SmManager::drop_index(const std::string& tab_name, const std::vector<std::string>& col_names, Context* context) {
    (void)context;
    if (!db_.is_table(tab_name))
        throw TableNotFoundError(tab_name);
    TabMeta &tab = db_.get_table(tab_name);
    auto index = tab.get_index_meta(col_names);
    auto ix_name = ix_manager_->get_index_name(tab_name, index->cols);
    auto ih = ihs_.find(ix_name);
    if (ih != ihs_.end()) {
        ix_manager_->close_index(ih->second.get());
        ihs_.erase(ih);
    }
    ix_manager_->destroy_index(tab_name, index->cols);
    tab.indexes.erase(index);
    refresh_col_index(tab);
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
    for (auto &col : cols) {
        col_names.push_back(col.name);
    }
    drop_index(tab_name, col_names, context);
}
