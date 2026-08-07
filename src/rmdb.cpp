/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#include <netinet/in.h>
#include <netinet/tcp.h>
#include <setjmp.h>
#include <signal.h>
#include <unistd.h>
#include <algorithm>
#include <atomic>
#include <charconv>
#include <cerrno>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <limits>
#include <malloc.h>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "errors.h"
#include "execution/execution_defs.h"
#include "optimizer/optimizer.h"
#include "recovery/log_recovery.h"
#include "optimizer/plan.h"
#include "optimizer/planner.h"
#include "portal.h"
#include "analyze/analyze.h"
#include "prepared_statement.h"
#include "wire_protocol.h"

#define SOCK_PORT 8765
#define MAX_CONN_LIMIT 128

static bool should_exit = false;

// 构建全局所需的管理器对象
auto disk_manager = std::make_unique<DiskManager>();
auto buffer_pool_manager = std::make_unique<BufferPoolManager>(BUFFER_POOL_SIZE, disk_manager.get());
auto rm_manager = std::make_unique<RmManager>(disk_manager.get(), buffer_pool_manager.get());
auto ix_manager = std::make_unique<IxManager>(disk_manager.get(), buffer_pool_manager.get());
auto sm_manager = std::make_unique<SmManager>(disk_manager.get(), buffer_pool_manager.get(), rm_manager.get(), ix_manager.get());
auto lock_manager = std::make_unique<LockManager>();
auto txn_manager = std::make_unique<TransactionManager>(lock_manager.get(), sm_manager.get());
auto planner = std::make_unique<Planner>(sm_manager.get());
auto optimizer = std::make_unique<Optimizer>(sm_manager.get(), planner.get());
auto ql_manager = std::make_unique<QlManager>(sm_manager.get(), txn_manager.get(), nullptr);
auto log_manager = std::make_unique<LogManager>(disk_manager.get());
auto recovery = std::make_unique<RecoveryManager>(disk_manager.get(), buffer_pool_manager.get(), sm_manager.get());
auto portal = std::make_unique<Portal>(sm_manager.get());
auto analyze = std::make_unique<Analyze>(sm_manager.get());
pthread_mutex_t *buffer_mutex;
pthread_mutex_t *sockfd_mutex;

void SetTransactionCached(Transaction **current_txn, txn_id_t *txn_id, Context *context,
                          IsolationLevel session_isolation);

namespace {

void invalidate_equality_rid_caches(const std::string &tab_name);

std::atomic<int> log_min_duration_statement_ms{-1};
std::mutex slow_query_log_latch;
std::string slow_query_log_file = "rmdb-slow.log";

std::string trim_sql(const std::string &sql) {
    size_t begin = 0;
    while (begin < sql.size() && std::isspace(static_cast<unsigned char>(sql[begin]))) {
        begin++;
    }
    size_t end = sql.size();
    while (end > begin && (std::isspace(static_cast<unsigned char>(sql[end - 1])) || sql[end - 1] == '\0')) {
        end--;
    }
    return sql.substr(begin, end - begin);
}

std::string lower_sql(const std::string &sql) {
    std::string lower;
    lower.reserve(sql.size());
    for (char ch : sql) {
        lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return lower;
}

std::mutex checkpoint_latch;

class QuiescentCheckpointGuard {
public:
    explicit QuiescentCheckpointGuard(TransactionManager *manager) : manager_(manager) {
        manager_->begin_quiescent_checkpoint();
    }

    ~QuiescentCheckpointGuard() { manager_->end_quiescent_checkpoint(); }

    QuiescentCheckpointGuard(const QuiescentCheckpointGuard &) = delete;
    QuiescentCheckpointGuard &operator=(const QuiescentCheckpointGuard &) = delete;

private:
    TransactionManager *manager_;
};

bool has_active_session_transaction(Transaction *txn) {
    return txn != nullptr && txn->get_state() != TransactionState::ABORTED &&
           txn->get_state() != TransactionState::COMMITTED;
}

bool is_static_checkpoint_statement(const std::string &sql) {
    std::string lower = lower_sql(trim_sql(sql));

    if (!lower.empty() && lower.back() == ';') {
        lower.pop_back();
    }

    lower = trim_sql(lower);

    return lower == "create static_checkpoint";
}

void handle_static_checkpoint() {
    std::lock_guard<std::mutex> guard(checkpoint_latch);
    QuiescentCheckpointGuard transaction_guard(txn_manager.get());

    log_manager->flush_log_to_disk();

    std::int64_t checkpoint_offset = disk_manager->get_file_size(LOG_FILE_NAME);
    if (checkpoint_offset < 0) {
        checkpoint_offset = 0;
    }
    // int checkpoint_offset = 0;

    CheckpointLogRecord checkpoint_log;
    log_manager->add_log_to_buffer(&checkpoint_log);
    log_manager->flush_log_to_disk();

    for (auto &kv : sm_manager->fhs_) {
        buffer_pool_manager->flush_all_pages(kv.second->GetFd());
        kv.second->flush_file_hdr();
        disk_manager->sync_file(kv.second->GetFd());
    }

    for (auto &kv : sm_manager->ihs_) {
        buffer_pool_manager->flush_all_pages(kv.second->GetFd());
        kv.second->flush_file_hdr();
        disk_manager->sync_file(kv.second->GetFd());
    }

    sm_manager->flush_meta();
    disk_manager->write_file_atomic(RESTART_FILE_NAME,
                                    std::to_string(checkpoint_offset) + "\n");
}

std::string strip_optional_quotes(std::string text) {
    text = trim_sql(text);
    if (text.size() >= 2 &&
        ((text.front() == '\'' && text.back() == '\'') || (text.front() == '"' && text.back() == '"'))) {
        text = text.substr(1, text.size() - 2);
    }
    return text;
}

bool parse_load_statement(const std::string &sql, std::string *file_name, std::string *tab_name) {
    std::string trimmed = trim_sql(sql);
    if (!trimmed.empty() && trimmed.back() == ';') {
        trimmed.pop_back();
    }
    trimmed = trim_sql(trimmed);
    if (trimmed.empty()) {
        return false;
    }

    std::istringstream iss(trimmed);
    std::string load_key;
    std::string file_text;
    std::string into_key;
    std::string table_text;
    iss >> load_key;
    if (lower_sql(load_key) != "load") {
        return false;
    }
    if (!(iss >> file_text >> into_key >> table_text) || lower_sql(into_key) != "into") {
        throw InternalError("Invalid load statement");
    }
    std::string extra;
    if (iss >> extra) {
        throw InternalError("Invalid load statement");
    }

    *file_name = strip_optional_quotes(file_text);
    *tab_name = strip_optional_quotes(table_text);
    if (file_name->empty() || tab_name->empty()) {
        throw InternalError("Invalid load statement");
    }
    return true;
}

void split_csv_line(std::string *line, std::vector<std::string_view> *fields) {
    if (!line->empty() && line->back() == '\r') {
        line->pop_back();
    }

    fields->clear();
    bool in_quotes = false;
    size_t read_pos = 0;
    size_t write_pos = 0;
    size_t field_start = 0;
    while (read_pos < line->size()) {
        char ch = (*line)[read_pos++];
        if (ch == '"') {
            if (in_quotes && read_pos < line->size() && (*line)[read_pos] == '"') {
                (*line)[write_pos++] = '"';
                ++read_pos;
            } else {
                in_quotes = !in_quotes;
            }
        } else if (ch == ',' && !in_quotes) {
            fields->emplace_back(line->data() + field_start, write_pos - field_start);
            field_start = write_pos;
        } else {
            (*line)[write_pos++] = ch;
        }
    }
    fields->emplace_back(line->data() + field_start, write_pos - field_start);
}

std::string_view trim_csv_field(std::string_view field) {
    while (!field.empty() && std::isspace(static_cast<unsigned char>(field.front()))) {
        field.remove_prefix(1);
    }
    while (!field.empty() && std::isspace(static_cast<unsigned char>(field.back()))) {
        field.remove_suffix(1);
    }
    return field;
}

void remove_utf8_bom(std::string_view *field) {
    static constexpr std::string_view bom = "\xEF\xBB\xBF";
    if (field != nullptr && field->substr(0, bom.size()) == bom) {
        field->remove_prefix(bom.size());
    }
}

bool csv_name_equal(std::string_view value, const std::string &name) {
    value = trim_csv_field(value);
    if (value.size() != name.size()) {
        return false;
    }
    for (size_t i = 0; i < value.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(value[i])) !=
            std::tolower(static_cast<unsigned char>(name[i]))) {
            return false;
        }
    }
    return true;
}

bool row_is_header(const std::vector<std::string_view> &fields, const TabMeta &tab) {
    if (fields.size() != tab.cols.size()) {
        return false;
    }
    for (size_t i = 0; i < fields.size(); ++i) {
        if (!csv_name_equal(fields[i], tab.cols[i].name)) {
            return false;
        }
    }
    return true;
}

int parse_csv_int(std::string_view field) {
    field = trim_csv_field(field);
    int parsed = 0;
    auto result = std::from_chars(field.data(), field.data() + field.size(), parsed);
    if (field.empty() || result.ec != std::errc() || result.ptr != field.data() + field.size()) {
        throw IncompatibleTypeError("INT", "STRING");
    }
    return parsed;
}

float parse_csv_float(std::string_view field) {
    field = trim_csv_field(field);
    if (field.empty() || field.size() >= 128) {
        throw IncompatibleTypeError("FLOAT", "STRING");
    }
    char text[128];
    memcpy(text, field.data(), field.size());
    text[field.size()] = '\0';
    char *end = nullptr;
    errno = 0;
    float parsed = std::strtof(text, &end);
    if (end == text || (end != nullptr && *end != '\0') || errno == ERANGE) {
        throw IncompatibleTypeError("FLOAT", "STRING");
    }
    return parsed;
}

void write_record_field(const ColMeta &col, std::string_view field, RmRecord *rec) {
    char *dest = rec->data + col.offset;
    if (col.type == TYPE_INT) {
        int value = parse_csv_int(field);
        memcpy(dest, &value, sizeof(value));
    } else if (col.type == TYPE_FLOAT) {
        float value = parse_csv_float(field);
        memcpy(dest, &value, sizeof(value));
    } else if (col.type == TYPE_STRING) {
        if (static_cast<int>(field.size()) > col.len) {
            throw StringOverflowError();
        }
        memset(dest, 0, col.len);
        memcpy(dest, field.data(), field.size());
    } else {
        throw InternalError("Unexpected data type");
    }
}

void flush_loaded_table(const std::string &tab_name, const TabMeta &tab, RmFileHandle *fh) {
    fh->flush_file_hdr();
    buffer_pool_manager->flush_all_pages(fh->GetFd());
    disk_manager->sync_file(fh->GetFd());

    for (const auto &index : tab.indexes) {
        std::string ix_name = sm_manager->get_ix_manager()->get_index_name(tab_name, index.cols);
        auto ih = sm_manager->ihs_.at(ix_name).get();
        ih->flush_file_hdr();
        buffer_pool_manager->flush_all_pages(ih->GetFd());
        disk_manager->sync_file(ih->GetFd());
    }

    sm_manager->flush_meta();
}

void load_table_from_file(const std::string &file_name, const std::string &tab_name) {
    invalidate_equality_rid_caches(tab_name);
    TabMeta tab = sm_manager->db_.get_table(tab_name);
    RmFileHandle *fh = sm_manager->fhs_.at(tab_name).get();

    std::ifstream input(file_name);
    if (!input.is_open()) {
        throw FileNotFoundError(file_name);
    }

    std::string line;
    std::vector<std::string_view> fields;
    fields.reserve(tab.cols.size());
    RmRecord rec(fh->get_file_hdr().record_size);
    bool first_row = true;
    while (std::getline(input, line)) {
        if (line.empty() || (line.size() == 1 && line[0] == '\r')) {
            continue;
        }

        split_csv_line(&line, &fields);
        if (first_row && !fields.empty()) {
            remove_utf8_bom(&fields[0]);
        }
        if (first_row && row_is_header(fields, tab)) {
            first_row = false;
            continue;
        }
        first_row = false;

        if (fields.size() != tab.cols.size()) {
            throw InvalidValueCountError();
        }

        memset(rec.data, 0, rec.size);
        for (size_t i = 0; i < tab.cols.size(); ++i) {
            write_record_field(tab.cols[i], fields[i], &rec);
        }

        std::vector<std::vector<char>> index_keys;
        index_keys.reserve(tab.indexes.size());
        for (const auto &index : tab.indexes) {
            std::string ix_name = sm_manager->get_ix_manager()->get_index_name(tab_name, index.cols);
            auto ih = sm_manager->ihs_.at(ix_name).get();
            auto key = make_index_key(index, &rec);
            Rid existing;
            if (ih->get_unique_value(key.data(), &existing, nullptr)) {
                throw UniqueConstraintError();
            }
            index_keys.push_back(std::move(key));
        }

        Rid rid = fh->insert_record(rec.data, nullptr);
        for (size_t i = 0; i < tab.indexes.size(); ++i) {
            const auto &index = tab.indexes[i];
            std::string ix_name = sm_manager->get_ix_manager()->get_index_name(tab_name, index.cols);
            auto ih = sm_manager->ihs_.at(ix_name).get();
            ih->insert_entry(index_keys[i].data(), rid, nullptr);
        }
    }

    flush_loaded_table(tab_name, tab, fh);
    malloc_trim(0);
}

bool try_handle_load_statement(const std::string &sql, char *data_send, int *offset) {
    std::string file_name;
    std::string tab_name;
    try {
        if (!parse_load_statement(sql, &file_name, &tab_name)) {
            return false;
        }
        load_table_from_file(file_name, tab_name);
        *offset = 0;
        data_send[0] = '\0';
    } catch (RMDBError &e) {
        memcpy(data_send, e.what(), e.get_msg_len());
        data_send[e.get_msg_len()] = '\n';
        data_send[e.get_msg_len() + 1] = '\0';
        *offset = e.get_msg_len() + 1;
        if (enable_output_file.load()) {
            std::fstream outfile;
            outfile.open("output.txt", std::ios::out | std::ios::app);
            outfile << "failure\n";
            outfile.close();
        }
    }
    return true;
}

bool try_handle_output_file_statement(const std::string &sql, char *data_send, int *offset) {
    std::string lower = lower_sql(trim_sql(sql));
    if (!lower.empty() && lower.back() == ';') {
        lower.pop_back();
    }
    lower = trim_sql(lower);

    if (lower == "set output_file off") {
        enable_output_file.store(false);
    } else if (lower == "set output_file on") {
        enable_output_file.store(true);
    } else {
        return false;
    }

    *offset = 0;
    data_send[0] = '\0';
    return true;
}

std::string compact_sql_for_log(const std::string &sql) {
    std::string compact;
    compact.reserve(sql.size());
    bool in_space = false;
    for (char ch : sql) {
        if (std::isspace(static_cast<unsigned char>(ch))) {
            if (!in_space) {
                compact.push_back(' ');
                in_space = true;
            }
        } else if (ch != '\0') {
            compact.push_back(ch);
            in_space = false;
        }
    }
    return trim_sql(compact);
}

bool parse_int_value(const std::string &text, int *value) {
    char *end = nullptr;
    long parsed = std::strtol(text.c_str(), &end, 10);
    while (end != nullptr && std::isspace(static_cast<unsigned char>(*end))) {
        end++;
    }
    if (end != nullptr && *end == ';') {
        end++;
    }
    while (end != nullptr && std::isspace(static_cast<unsigned char>(*end))) {
        end++;
    }
    if (end == text.c_str() || (end != nullptr && *end != '\0')) {
        return false;
    }
    *value = static_cast<int>(parsed);
    return true;
}

void init_slow_query_log_config() {
    const char *duration_env = std::getenv("RMDB_LOG_MIN_DURATION_STATEMENT");
    if (duration_env != nullptr) {
        int value = -1;
        if (parse_int_value(duration_env, &value)) {
            log_min_duration_statement_ms.store(value);
        }
    }
    const char *file_env = std::getenv("RMDB_SLOW_QUERY_LOG_FILE");
    if (file_env != nullptr && file_env[0] != '\0') {
        slow_query_log_file = file_env;
    }
}

void write_slow_query_log(const std::string &sql, double duration_ms, int sockfd, txn_id_t txn_id) {
    int threshold = log_min_duration_statement_ms.load(std::memory_order_relaxed);
    if (threshold < 0 || duration_ms + 0.0005 < threshold) {
        return;
    }

    auto now = std::chrono::system_clock::now();
    auto now_time = std::chrono::system_clock::to_time_t(now);
    auto millis = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000;

    std::tm tm_buf {};
    localtime_r(&now_time, &tm_buf);

    std::lock_guard<std::mutex> guard(slow_query_log_latch);
    std::ofstream log_file(slow_query_log_file, std::ios::out | std::ios::app);
    if (!log_file.is_open()) {
        return;
    }

    log_file << std::put_time(&tm_buf, "%Y-%m-%d %H:%M:%S")
             << "." << std::setw(3) << std::setfill('0') << millis
             << " [sockfd=" << sockfd << " txn=" << txn_id << "] "
             << "LOG: duration: " << std::fixed << std::setprecision(3) << duration_ms
             << " ms  statement: " << compact_sql_for_log(sql) << "\n";
}

bool slow_query_logging_enabled() {
    return log_min_duration_statement_ms.load(std::memory_order_relaxed) >= 0;
}

std::chrono::steady_clock::time_point start_slow_query_timer_if_needed() {
    if (!slow_query_logging_enabled()) {
        return {};
    }
    return std::chrono::steady_clock::now();
}

void finish_slow_query_log(const std::string &sql, std::chrono::steady_clock::time_point statement_start, int fd,
                           txn_id_t txn_id) {
    if (statement_start == std::chrono::steady_clock::time_point{}) {
        return;
    }
    auto statement_end = std::chrono::steady_clock::now();
    double duration_ms =
        std::chrono::duration_cast<std::chrono::microseconds>(statement_end - statement_start).count() / 1000.0;
    write_slow_query_log(sql, duration_ms, fd, txn_id);
}

bool try_handle_slow_query_log_statement(const std::string &sql, char *data_send, int *offset) {
    std::string trimmed = trim_sql(sql);
    std::string lower = lower_sql(trimmed);
    if (!lower.empty() && lower.back() == ';') {
        lower.pop_back();
    }

    const std::string show_key = "show log_min_duration_statement";
    if (lower == show_key) {
        std::string value = std::to_string(log_min_duration_statement_ms.load()) + "\n";
        memcpy(data_send, value.c_str(), value.size());
        data_send[value.size()] = '\0';
        *offset = static_cast<int>(value.size());
        return true;
    }

    const std::string set_key = "set log_min_duration_statement";
    if (lower.rfind(set_key, 0) != 0) {
        return false;
    }

    std::string value_text;
    size_t eq_pos = lower.find('=');
    size_t to_pos = lower.find(" to ", set_key.size());
    if (eq_pos != std::string::npos) {
        value_text = trimmed.substr(eq_pos + 1);
    } else if (to_pos != std::string::npos) {
        value_text = trimmed.substr(to_pos + 4);
    } else {
        return false;
    }

    int value = -1;
    if (!parse_int_value(value_text, &value)) {
        std::string error = "Invalid value for log_min_duration_statement\n";
        memcpy(data_send, error.c_str(), error.size());
        data_send[error.size()] = '\0';
        *offset = static_cast<int>(error.size());
        return true;
    }

    log_min_duration_statement_ms.store(value);
    std::string ok = "SET\n";
    memcpy(data_send, ok.c_str(), ok.size());
    data_send[ok.size()] = '\0';
    *offset = static_cast<int>(ok.size());
    return true;
}

Transaction *current_or_new_transaction(Transaction **current_txn, txn_id_t *txn_id,
                                        IsolationLevel session_isolation) {
    Transaction *txn = current_txn == nullptr ? nullptr : *current_txn;
    if (txn == nullptr && *txn_id != INVALID_TXN_ID) {
        txn = txn_manager->get_transaction(*txn_id);
    }
    if (txn != nullptr && (txn->get_state() == TransactionState::COMMITTED ||
                           txn->get_state() == TransactionState::ABORTED)) {
        txn_manager->destroy_transaction(txn);
        txn = nullptr;
        *txn_id = INVALID_TXN_ID;
    }
    if (txn == nullptr) {
        txn = txn_manager->begin(nullptr, log_manager.get(), session_isolation);
        if (txn != nullptr) {
            *txn_id = txn->get_transaction_id();
            txn->set_txn_mode(false);
        }
    }
    if (current_txn != nullptr) {
        *current_txn = txn;
    }
    return txn;
}

bool finish_fast_utility_response(int fd, const std::string &query_string, char *data_send, int *offset,
                                  txn_id_t txn_id, std::chrono::steady_clock::time_point statement_start) {
    *offset = 0;
    data_send[0] = '\0';
    bool write_failed = write(fd, data_send, 1) == -1;
    finish_slow_query_log(query_string, statement_start, fd, txn_id);
    return write_failed;
}

static constexpr size_t kFastPrintColWidth = 16;
static constexpr size_t kFastPrintCellWidth = kFastPrintColWidth + 3;
static constexpr size_t kFastRecordCountReserve = 40;

bool fast_append_bytes(Context *context, const char *data, size_t len) {
    if (!context->ellipsis_ &&
        static_cast<size_t>(*context->offset_) + kFastRecordCountReserve + len < BUFFER_LENGTH) {
        memcpy(context->data_send_ + *(context->offset_), data, len);
        *(context->offset_) += static_cast<int>(len);
        return true;
    }
    context->ellipsis_ = true;
    return false;
}

void fast_append_separator(Context *context, size_t num_cols) {
    char cell[kFastPrintCellWidth];
    cell[0] = '+';
    memset(cell + 1, '-', kFastPrintColWidth + 2);
    for (size_t i = 0; i < num_cols; ++i) {
        fast_append_bytes(context, cell, sizeof(cell));
    }
    fast_append_bytes(context, "+\n", 2);
}

void fast_append_cell(Context *context, const char *src, size_t src_len) {
    char cell[kFastPrintCellWidth];
    cell[0] = '|';
    cell[1] = ' ';
    cell[kFastPrintCellWidth - 1] = ' ';

    char display[kFastPrintColWidth];
    size_t display_len = src_len;
    if (display_len > kFastPrintColWidth) {
        display_len = kFastPrintColWidth;
        memcpy(display, src, kFastPrintColWidth - 3);
        memcpy(display + kFastPrintColWidth - 3, "...", 3);
    } else if (display_len > 0) {
        memcpy(display, src, display_len);
    }

    size_t pad = kFastPrintColWidth - display_len;
    memset(cell + 2, ' ', pad);
    if (display_len > 0) {
        memcpy(cell + 2 + pad, display, display_len);
    }
    fast_append_bytes(context, cell, sizeof(cell));
}

void fast_append_record_end(Context *context) {
    fast_append_bytes(context, "|\n", 2);
}

size_t fixed_string_len(const char *data, size_t max_len) {
    size_t len = 0;
    while (len < max_len && data[len] != '\0') {
        len++;
    }
    return len;
}

void fast_format_value(const ColMeta &col, const char *data, char *buf, size_t buf_size,
                       const char **out, size_t *out_len) {
    if (col.type == TYPE_INT) {
        int n = std::snprintf(buf, buf_size, "%d", *reinterpret_cast<const int *>(data));
        *out = buf;
        *out_len = n > 0 ? static_cast<size_t>(n) : 0;
        return;
    }
    if (col.type == TYPE_FLOAT) {
        int n = std::snprintf(buf, buf_size, "%f", *reinterpret_cast<const float *>(data));
        *out = buf;
        *out_len = n > 0 ? static_cast<size_t>(n) : 0;
        return;
    }
    *out = data;
    *out_len = fixed_string_len(data, col.len);
}

void fast_append_value_cell(Context *context, const ColMeta &col, const char *data) {
    char buf[64];
    const char *text = nullptr;
    size_t text_len = 0;
    fast_format_value(col, data, buf, sizeof(buf), &text, &text_len);
    fast_append_cell(context, text, text_len);
}

void fast_append_record_count(size_t num_rec, Context *context) {
    if (context->ellipsis_) {
        static const char ellipsis[] = "... ...\n";
        memcpy(context->data_send_ + *(context->offset_), ellipsis, sizeof(ellipsis) - 1);
        *(context->offset_) += static_cast<int>(sizeof(ellipsis) - 1);
    }
    char buf[64];
    int len = std::snprintf(buf, sizeof(buf), "Total record(s): %zu\n", num_rec);
    if (len > 0) {
        memcpy(context->data_send_ + *(context->offset_), buf, static_cast<size_t>(len));
        *(context->offset_) += len;
    }
}

void fast_write_file_value(std::ostream &out, const ColMeta &col, const char *data) {
    char buf[64];
    const char *text = nullptr;
    size_t text_len = 0;
    fast_format_value(col, data, buf, sizeof(buf), &text, &text_len);
    out.write(text, static_cast<std::streamsize>(text_len));
}

void fast_emit_result_header(const std::vector<TabCol> &sel_cols, Context *context, std::fstream *outfile) {
    const size_t num_cols = sel_cols.size();
    fast_append_separator(context, num_cols);
    for (const auto &sel_col : sel_cols) {
        fast_append_cell(context, sel_col.col_name.data(), sel_col.col_name.size());
    }
    fast_append_record_end(context);
    fast_append_separator(context, num_cols);

    if (enable_output_file.load() && outfile != nullptr) {
        outfile->open("output.txt", std::ios::out | std::ios::app);
        *outfile << "|";
        for (const auto &sel_col : sel_cols) {
            *outfile << " " << sel_col.col_name << " |";
        }
        *outfile << "\n";
    }
}

void fast_emit_result_row(const std::vector<ColMeta> &cols, const RmRecord *tuple, Context *context,
                          std::fstream *outfile) {
    for (const auto &col : cols) {
        fast_append_value_cell(context, col, tuple->data + col.offset);
    }
    fast_append_record_end(context);
    if (outfile != nullptr && outfile->is_open()) {
        *outfile << "|";
        for (const auto &col : cols) {
            *outfile << " ";
            fast_write_file_value(*outfile, col, tuple->data + col.offset);
            *outfile << " |";
        }
        *outfile << "\n";
    }
}

void fast_emit_result_footer(size_t num_cols, size_t num_rec, Context *context, std::fstream *outfile) {
    if (outfile != nullptr && outfile->is_open()) {
        outfile->close();
    }
    fast_append_separator(context, num_cols);
    fast_append_record_count(num_rec, context);
    if (*(context->offset_) >= 0 && *(context->offset_) < BUFFER_LENGTH) {
        context->data_send_[*(context->offset_)] = '\0';
    }
}

void fast_select_from(std::unique_ptr<AbstractExecutor> executorTreeRoot, const std::vector<TabCol> &sel_cols,
                      Context *context) {
    std::fstream outfile;
    fast_emit_result_header(sel_cols, context, &outfile);

    size_t num_rec = 0;
    for (executorTreeRoot->beginTuple(); !executorTreeRoot->is_end(); executorTreeRoot->nextTuple()) {
        auto tuple = executorTreeRoot->Next();
        fast_emit_result_row(executorTreeRoot->cols(), tuple.get(), context, &outfile);
        num_rec++;
    }
    fast_emit_result_footer(sel_cols.size(), num_rec, context, &outfile);
}

struct FastAggRuntime {
    ast::AggType type = ast::AGG_NONE;
    bool is_star = false;
    ColMeta src_col;
    ColMeta out_col;
    int count = 0;
    double sum = 0;
    std::vector<char> min_val;
    std::vector<char> max_val;
    bool initialized = false;
};

bool build_fast_agg_runtime(AbstractExecutor *scan, const std::vector<std::shared_ptr<ast::SelectItem>> &items,
                            const std::vector<TabCol> &output_cols, std::vector<FastAggRuntime> *aggs,
                            std::vector<ColMeta> *out_cols, size_t *tuple_len) {
    aggs->clear();
    out_cols->clear();
    int offset = 0;
    for (size_t i = 0; i < items.size(); ++i) {
        auto agg = std::dynamic_pointer_cast<ast::AggExpr>(items[i]->expr);
        if (!agg) {
            return false;
        }
        FastAggRuntime runtime;
        runtime.type = agg->agg_type;
        runtime.is_star = agg->is_star;
        runtime.out_col.tab_name = "";
        runtime.out_col.name = output_cols[i].col_name;
        runtime.out_col.offset = offset;
        if (agg->agg_type == ast::AGG_COUNT) {
            runtime.out_col.type = TYPE_INT;
            runtime.out_col.len = sizeof(int);
        } else {
            if (agg->is_star || agg->col == nullptr) {
                return false;
            }
            runtime.src_col = scan->get_col_offset({agg->col->tab_name, agg->col->col_name});
            if (agg->agg_type == ast::AGG_SUM) {
                if (runtime.src_col.type == TYPE_STRING) {
                    return false;
                }
                runtime.out_col.type = runtime.src_col.type;
                runtime.out_col.len = runtime.src_col.len;
            } else if (agg->agg_type == ast::AGG_AVG) {
                if (runtime.src_col.type == TYPE_STRING) {
                    return false;
                }
                runtime.out_col.type = TYPE_FLOAT;
                runtime.out_col.len = sizeof(float);
            } else if (agg->agg_type == ast::AGG_MIN || agg->agg_type == ast::AGG_MAX) {
                runtime.out_col.type = runtime.src_col.type;
                runtime.out_col.len = runtime.src_col.len;
            } else {
                return false;
            }
        }
        offset += runtime.out_col.len;
        out_cols->push_back(runtime.out_col);
        aggs->push_back(std::move(runtime));
    }
    *tuple_len = static_cast<size_t>(offset);
    return true;
}

bool fast_emit_simple_aggregate(std::unique_ptr<AbstractExecutor> scan,
                                const std::vector<std::shared_ptr<ast::SelectItem>> &items,
                                const std::vector<TabCol> &output_cols, int limit, Context *context) {
    if (items.empty() || output_cols.size() != items.size()) {
        return false;
    }

    std::vector<FastAggRuntime> aggs;
    std::vector<ColMeta> out_cols;
    size_t tuple_len = 0;
    if (!build_fast_agg_runtime(scan.get(), items, output_cols, &aggs, &out_cols, &tuple_len)) {
        return false;
    }

    bool has_count = false;
    bool saw_row = false;
    for (const auto &agg : aggs) {
        has_count = has_count || agg.type == ast::AGG_COUNT;
    }

    bool old_record_select = context == nullptr ? true : context->record_select_;
    bool can_skip_record_select =
        context == nullptr || context->txn_ == nullptr ||
        context->txn_->get_isolation_level() == IsolationLevel::SNAPSHOT_ISOLATION;
    if (limit != 0 && can_skip_record_select && context != nullptr) {
        context->record_select_ = false;
    }

    if (limit != 0 && aggs.size() == 1 && aggs.front().type == ast::AGG_COUNT) {
        size_t fast_count = 0;
        bool counted = scan->try_fast_count(&fast_count) &&
                       fast_count <= static_cast<size_t>(std::numeric_limits<int>::max());
        if (counted) {
            if (context != nullptr) {
                context->record_select_ = old_record_select;
            }
            std::fstream outfile;
            fast_emit_result_header(output_cols, context, &outfile);
            RmRecord out(static_cast<int>(tuple_len));
            memset(out.data, 0, tuple_len);
            int int_count = static_cast<int>(fast_count);
            memcpy(out.data + out_cols.front().offset, &int_count, sizeof(int));
            fast_emit_result_row(out_cols, &out, context, &outfile);
            fast_emit_result_footer(output_cols.size(), 1, context, &outfile);
            return true;
        }
    }

    if (limit != 0) {
        for (scan->beginTuple(); !scan->is_end(); scan->nextTuple()) {
            auto rec = scan->Next();
            saw_row = true;
            for (auto &agg : aggs) {
                if (agg.type == ast::AGG_COUNT) {
                    agg.count++;
                    continue;
                }
                const char *value = rec->data + agg.src_col.offset;
                if (agg.type == ast::AGG_SUM || agg.type == ast::AGG_AVG) {
                    agg.count++;
                    if (agg.src_col.type == TYPE_INT) {
                        agg.sum += *reinterpret_cast<const int *>(value);
                    } else {
                        agg.sum += *reinterpret_cast<const float *>(value);
                    }
                    continue;
                }
                if (!agg.initialized) {
                    agg.min_val.assign(value, value + agg.src_col.len);
                    agg.max_val = agg.min_val;
                    agg.initialized = true;
                    continue;
                }
                if (compare_raw_value(value, agg.min_val.data(), agg.src_col.type, agg.src_col.len) < 0) {
                    agg.min_val.assign(value, value + agg.src_col.len);
                }
                if (compare_raw_value(value, agg.max_val.data(), agg.src_col.type, agg.src_col.len) > 0) {
                    agg.max_val.assign(value, value + agg.src_col.len);
                }
            }
        }
    }
    if (context != nullptr) {
        context->record_select_ = old_record_select;
    }

    std::fstream outfile;
    fast_emit_result_header(output_cols, context, &outfile);
    size_t num_rec = 0;
    if (limit != 0 && (saw_row || has_count)) {
        RmRecord out(static_cast<int>(tuple_len));
        memset(out.data, 0, tuple_len);
        for (auto &agg : aggs) {
            char *dst = out.data + agg.out_col.offset;
            if (agg.type == ast::AGG_COUNT) {
                memcpy(dst, &agg.count, sizeof(int));
            } else if (agg.type == ast::AGG_SUM) {
                if (agg.out_col.type == TYPE_INT) {
                    int int_sum = static_cast<int>(agg.sum);
                    memcpy(dst, &int_sum, sizeof(int));
                } else {
                    float float_sum = static_cast<float>(agg.sum);
                    memcpy(dst, &float_sum, sizeof(float));
                }
            } else if (agg.type == ast::AGG_AVG) {
                float avg = agg.count == 0 ? 0 : static_cast<float>(agg.sum / agg.count);
                memcpy(dst, &avg, sizeof(float));
            } else if (agg.type == ast::AGG_MIN || agg.type == ast::AGG_MAX) {
                const auto &raw = agg.type == ast::AGG_MIN ? agg.min_val : agg.max_val;
                if (!raw.empty()) {
                    memcpy(dst, raw.data(), agg.out_col.len);
                }
            }
        }
        fast_emit_result_row(out_cols, &out, context, &outfile);
        num_rec = 1;
    }
    fast_emit_result_footer(output_cols.size(), num_rec, context, &outfile);
    return true;
}

enum class FastSqlKind {
    Unknown,
    Select,
    Insert,
    Update,
    Delete,
    Transaction
};

bool keyword_starts_with(const char *sql, size_t pos, const char *keyword) {
    size_t len = std::strlen(keyword);
    for (size_t i = 0; i < len; ++i) {
        if (sql[pos + i] == '\0') {
            return false;
        }
        if (std::tolower(static_cast<unsigned char>(sql[pos + i])) != keyword[i]) {
            return false;
        }
    }
    char next = sql[pos + len];
    return next == '\0' || next == ';' || std::isspace(static_cast<unsigned char>(next));
}

FastSqlKind fast_sql_kind(const char *sql) {
    size_t pos = 0;
    while (sql[pos] != '\0' && std::isspace(static_cast<unsigned char>(sql[pos]))) {
        pos++;
    }
    if (keyword_starts_with(sql, pos, "select")) {
        return FastSqlKind::Select;
    }
    if (keyword_starts_with(sql, pos, "insert")) {
        return FastSqlKind::Insert;
    }
    if (keyword_starts_with(sql, pos, "update")) {
        return FastSqlKind::Update;
    }
    if (keyword_starts_with(sql, pos, "delete")) {
        return FastSqlKind::Delete;
    }
    if (keyword_starts_with(sql, pos, "begin") || keyword_starts_with(sql, pos, "commit") ||
        keyword_starts_with(sql, pos, "rollback") || keyword_starts_with(sql, pos, "abort") ||
        keyword_starts_with(sql, pos, "set")) {
        return FastSqlKind::Transaction;
    }
    return FastSqlKind::Unknown;
}

bool try_handle_fast_transaction_statement(const std::string &sql, int fd, char *data_send, int *offset,
                                           Transaction **current_txn, txn_id_t *txn_id,
                                           IsolationLevel *session_isolation, bool *write_failed,
                                           std::chrono::steady_clock::time_point statement_start) {
    std::string lower = lower_sql(trim_sql(sql));
    if (!lower.empty() && lower.back() == ';') {
        lower.pop_back();
    }
    lower = trim_sql(lower);

    try {
        if (lower == "begin") {
            Transaction *txn = current_or_new_transaction(current_txn, txn_id, *session_isolation);
            if (txn != nullptr) {
                txn->set_txn_mode(true);
            }
            *write_failed = finish_fast_utility_response(fd, sql, data_send, offset, *txn_id, statement_start);
            return true;
        }

        if (lower == "commit") {
            Transaction *txn = current_txn == nullptr ? nullptr : *current_txn;
            if (txn == nullptr && *txn_id != INVALID_TXN_ID) {
                txn = txn_manager->get_transaction(*txn_id);
            }
            if (txn != nullptr && txn->get_state() != TransactionState::COMMITTED &&
                txn->get_state() != TransactionState::ABORTED) {
                txn_manager->commit(txn, log_manager.get());
            }
            *write_failed = finish_fast_utility_response(fd, sql, data_send, offset, *txn_id, statement_start);
            return true;
        }

        if (lower == "rollback" || lower == "abort") {
            Transaction *txn = current_txn == nullptr ? nullptr : *current_txn;
            if (txn == nullptr && *txn_id != INVALID_TXN_ID) {
                txn = txn_manager->get_transaction(*txn_id);
            }
            if (txn != nullptr && txn->get_state() != TransactionState::COMMITTED &&
                txn->get_state() != TransactionState::ABORTED) {
                txn_manager->abort(txn, log_manager.get());
            }
            *write_failed = finish_fast_utility_response(fd, sql, data_send, offset, *txn_id, statement_start);
            return true;
        }

        const std::string prefix = "set transaction isolation level ";
        if (lower.rfind(prefix, 0) == 0) {
            std::string level = trim_sql(lower.substr(prefix.size()));
            if (level == "snapshot isolation") {
                *session_isolation = IsolationLevel::SNAPSHOT_ISOLATION;
            } else if (level == "serializable") {
                *session_isolation = IsolationLevel::SERIALIZABLE;
            } else {
                return false;
            }
            *write_failed = finish_fast_utility_response(fd, sql, data_send, offset, *txn_id, statement_start);
            return true;
        }
    } catch (RMDBError &e) {
        memcpy(data_send, e.what(), e.get_msg_len());
        data_send[e.get_msg_len()] = '\n';
        data_send[e.get_msg_len() + 1] = '\0';
        *offset = e.get_msg_len() + 1;
        *write_failed = write(fd, data_send, *offset + 1) == -1;
        return true;
    }

    return false;
}

bool is_ident_char(char ch) {
    return std::isalnum(static_cast<unsigned char>(ch)) || ch == '_';
}

bool match_keyword_at(const std::string &sql, size_t *pos, const char *keyword) {
    size_t cursor = *pos;
    while (cursor < sql.size() && std::isspace(static_cast<unsigned char>(sql[cursor]))) {
        cursor++;
    }
    size_t key_len = std::strlen(keyword);
    if (cursor + key_len > sql.size()) {
        return false;
    }
    for (size_t i = 0; i < key_len; ++i) {
        if (std::tolower(static_cast<unsigned char>(sql[cursor + i])) != keyword[i]) {
            return false;
        }
    }
    size_t after = cursor + key_len;
    if (after < sql.size() && is_ident_char(sql[after])) {
        return false;
    }
    *pos = after;
    return true;
}

bool parse_identifier_at(const std::string &sql, size_t *pos, std::string *ident) {
    size_t cursor = *pos;
    while (cursor < sql.size() && std::isspace(static_cast<unsigned char>(sql[cursor]))) {
        cursor++;
    }
    if (cursor >= sql.size() || !(std::isalpha(static_cast<unsigned char>(sql[cursor])) || sql[cursor] == '_')) {
        return false;
    }
    size_t begin = cursor++;
    while (cursor < sql.size() && is_ident_char(sql[cursor])) {
        cursor++;
    }
    *ident = sql.substr(begin, cursor - begin);
    *pos = cursor;
    return true;
}

bool parse_insert_values_text(const std::string &sql, size_t *pos, std::vector<std::string> *tokens) {
    size_t cursor = *pos;
    while (cursor < sql.size() && std::isspace(static_cast<unsigned char>(sql[cursor]))) {
        cursor++;
    }
    if (cursor >= sql.size() || sql[cursor] != '(') {
        return false;
    }
    cursor++;

    std::string token;
    bool in_quote = false;
    bool saw_closing = false;
    for (; cursor < sql.size(); ++cursor) {
        char ch = sql[cursor];
        if (in_quote) {
            token.push_back(ch);
            if (ch == '\'') {
                if (cursor + 1 < sql.size() && sql[cursor + 1] == '\'') {
                    token.push_back(sql[++cursor]);
                } else {
                    in_quote = false;
                }
            }
            continue;
        }

        if (ch == '\'') {
            in_quote = true;
            token.push_back(ch);
            continue;
        }
        if (ch == ',') {
            tokens->push_back(trim_sql(token));
            token.clear();
            continue;
        }
        if (ch == ')') {
            tokens->push_back(trim_sql(token));
            token.clear();
            cursor++;
            saw_closing = true;
            break;
        }
        token.push_back(ch);
    }

    if (!saw_closing || in_quote) {
        return false;
    }

    while (cursor < sql.size() && std::isspace(static_cast<unsigned char>(sql[cursor]))) {
        cursor++;
    }
    if (cursor < sql.size() && sql[cursor] == ';') {
        cursor++;
        while (cursor < sql.size() && std::isspace(static_cast<unsigned char>(sql[cursor]))) {
            cursor++;
        }
    }
    *pos = cursor;
    return cursor == sql.size();
}

std::string strip_outer_parentheses(const std::string &text) {
    std::string token = trim_sql(text);
    bool stripped = true;
    while (stripped && token.size() >= 2 && token.front() == '(' && token.back() == ')') {
        stripped = false;
        int depth = 0;
        bool encloses_all = true;
        for (size_t i = 0; i < token.size(); ++i) {
            if (token[i] == '(') {
                depth++;
            } else if (token[i] == ')') {
                depth--;
                if (depth == 0 && i + 1 < token.size()) {
                    encloses_all = false;
                    break;
                }
                if (depth < 0) {
                    return token;
                }
            }
        }
        if (encloses_all && depth == 0) {
            token = trim_sql(token.substr(1, token.size() - 2));
            stripped = true;
        }
    }
    return token;
}

size_t find_top_level_numeric_op(const std::string &token) {
    int depth = 0;
    for (size_t i = 0; i < token.size(); ++i) {
        char ch = token[i];
        if (ch == '(') {
            depth++;
            continue;
        }
        if (ch == ')') {
            depth--;
            continue;
        }
        if (depth != 0 || (ch != '+' && ch != '-') || i == 0) {
            continue;
        }
        char prev = token[i - 1];
        if (prev == 'e' || prev == 'E') {
            continue;
        }
        return i;
    }
    return std::string::npos;
}

bool parse_literal_token(const std::string &token_text, Value *value) {
    std::string token = strip_outer_parentheses(token_text);
    if (token.empty()) {
        return false;
    }
    if (token.size() >= 2 && token.front() == '\'' && token.back() == '\'') {
        std::string unquoted;
        unquoted.reserve(token.size() - 2);
        for (size_t i = 1; i + 1 < token.size(); ++i) {
            if (token[i] == '\'' && i + 1 < token.size() - 1 && token[i + 1] == '\'') {
                unquoted.push_back('\'');
                ++i;
            } else {
                unquoted.push_back(token[i]);
            }
        }
        value->set_str(std::move(unquoted));
        return true;
    }

    size_t op_pos = find_top_level_numeric_op(token);
    if (op_pos != std::string::npos) {
        Value lhs;
        Value rhs;
        if (!parse_literal_token(token.substr(0, op_pos), &lhs) ||
            !parse_literal_token(token.substr(op_pos + 1), &rhs) ||
            lhs.type == TYPE_STRING || rhs.type == TYPE_STRING) {
            return false;
        }
        if (lhs.type == TYPE_FLOAT || rhs.type == TYPE_FLOAT) {
            float left = lhs.type == TYPE_FLOAT ? lhs.float_val : static_cast<float>(lhs.int_val);
            float right = rhs.type == TYPE_FLOAT ? rhs.float_val : static_cast<float>(rhs.int_val);
            value->set_float(token[op_pos] == '-' ? left - right : left + right);
            return true;
        }
        long result = token[op_pos] == '-' ? static_cast<long>(lhs.int_val) - rhs.int_val
                                           : static_cast<long>(lhs.int_val) + rhs.int_val;
        if (result < std::numeric_limits<int>::min() || result > std::numeric_limits<int>::max()) {
            return false;
        }
        value->set_int(static_cast<int>(result));
        return true;
    }

    char *end = nullptr;
    errno = 0;
    if (token.find_first_of(".eE") != std::string::npos) {
        float parsed = std::strtof(token.c_str(), &end);
        if (end == token.c_str() || (end != nullptr && *end != '\0') || errno == ERANGE) {
            return false;
        }
        value->set_float(parsed);
        return true;
    }

    long parsed = std::strtol(token.c_str(), &end, 10);
    if (end == token.c_str() || (end != nullptr && *end != '\0') || errno == ERANGE ||
        parsed < std::numeric_limits<int>::min() || parsed > std::numeric_limits<int>::max()) {
        return false;
    }
    value->set_int(static_cast<int>(parsed));
    return true;
}

bool parse_fast_insert_statement(const std::string &sql, std::string *tab_name, std::vector<Value> *values) {
    size_t pos = 0;
    if (!match_keyword_at(sql, &pos, "insert") || !match_keyword_at(sql, &pos, "into") ||
        !parse_identifier_at(sql, &pos, tab_name) || !match_keyword_at(sql, &pos, "values")) {
        return false;
    }

    std::vector<std::string> tokens;
    if (!parse_insert_values_text(sql, &pos, &tokens)) {
        return false;
    }
    if (!sm_manager->db_.is_table(*tab_name)) {
        return false;
    }
    const auto &tab = sm_manager->db_.get_table(*tab_name);
    if (tokens.size() != tab.cols.size()) {
        throw InvalidValueCountError();
    }

    values->clear();
    values->reserve(tokens.size());
    for (const auto &token_text : tokens) {
        Value value;
        if (!parse_literal_token(token_text, &value)) {
            return false;
        }
        values->push_back(std::move(value));
    }
    return true;
}

std::vector<std::string> split_char_outside_quotes(const std::string &text, char delimiter) {
    std::vector<std::string> parts;
    std::string part;
    bool in_quote = false;
    for (size_t i = 0; i < text.size(); ++i) {
        char ch = text[i];
        if (ch == '\'') {
            part.push_back(ch);
            if (in_quote && i + 1 < text.size() && text[i + 1] == '\'') {
                part.push_back(text[++i]);
            } else {
                in_quote = !in_quote;
            }
            continue;
        }
        if (!in_quote && ch == delimiter) {
            parts.push_back(trim_sql(part));
            part.clear();
            continue;
        }
        part.push_back(ch);
    }
    parts.push_back(trim_sql(part));
    return parts;
}

bool keyword_boundary(const std::string &text, size_t pos, size_t len) {
    bool left_ok = pos == 0 || !is_ident_char(text[pos - 1]);
    bool right_ok = pos + len >= text.size() || !is_ident_char(text[pos + len]);
    return left_ok && right_ok;
}

size_t find_keyword_outside_quotes(const std::string &text, const std::string &keyword, size_t start = 0) {
    bool in_quote = false;
    for (size_t i = start; i + keyword.size() <= text.size(); ++i) {
        char ch = text[i];
        if (ch == '\'') {
            if (in_quote && i + 1 < text.size() && text[i + 1] == '\'') {
                ++i;
            } else {
                in_quote = !in_quote;
            }
            continue;
        }
        if (in_quote || !keyword_boundary(text, i, keyword.size())) {
            continue;
        }
        bool matched = true;
        for (size_t j = 0; j < keyword.size(); ++j) {
            if (std::tolower(static_cast<unsigned char>(text[i + j])) != keyword[j]) {
                matched = false;
                break;
            }
        }
        if (matched) {
            return i;
        }
    }
    return std::string::npos;
}

std::vector<std::string> split_keyword_outside_quotes(const std::string &text, const std::string &keyword) {
    std::vector<std::string> parts;
    size_t start = 0;
    for (;;) {
        size_t pos = find_keyword_outside_quotes(text, keyword, start);
        if (pos == std::string::npos) {
            parts.push_back(trim_sql(text.substr(start)));
            return parts;
        }
        parts.push_back(trim_sql(text.substr(start, pos - start)));
        start = pos + keyword.size();
    }
}

bool parse_nonnegative_int_token(const std::string &token_text, int *value) {
    std::string token = trim_sql(token_text);
    if (token.empty()) {
        return false;
    }
    char *end = nullptr;
    errno = 0;
    long parsed = std::strtol(token.c_str(), &end, 10);
    if (end == token.c_str() || (end != nullptr && *end != '\0') || errno == ERANGE || parsed < 0 ||
        parsed > std::numeric_limits<int>::max()) {
        return false;
    }
    *value = static_cast<int>(parsed);
    return true;
}

size_t find_operator_outside_quotes(const std::string &text, char op) {
    bool in_quote = false;
    for (size_t i = 0; i < text.size(); ++i) {
        char ch = text[i];
        if (ch == '\'') {
            if (in_quote && i + 1 < text.size() && text[i + 1] == '\'') {
                ++i;
            } else {
                in_quote = !in_quote;
            }
            continue;
        }
        if (!in_quote && ch == op) {
            return i;
        }
    }
    return std::string::npos;
}

struct FastSelectShape {
    std::string tab_name;
    std::vector<TabCol> sel_cols;
    std::vector<Condition> conds;
    std::vector<OrderByPlan> order_bys;
    std::vector<std::shared_ptr<ast::SelectItem>> agg_items;
    std::vector<TabCol> output_cols;
    int limit = -1;
    bool is_aggregate = false;
};

void fast_fill_min_key_part(char *dest, const ColMeta &col) {
    if (col.type == TYPE_INT) {
        *reinterpret_cast<int *>(dest) = std::numeric_limits<int>::min();
    } else if (col.type == TYPE_FLOAT) {
        *reinterpret_cast<float *>(dest) = -std::numeric_limits<float>::max();
    } else {
        memset(dest, 0, col.len);
    }
}

void fast_fill_max_key_part(char *dest, const ColMeta &col) {
    if (col.type == TYPE_INT) {
        *reinterpret_cast<int *>(dest) = std::numeric_limits<int>::max();
    } else if (col.type == TYPE_FLOAT) {
        *reinterpret_cast<float *>(dest) = std::numeric_limits<float>::max();
    } else {
        memset(dest, 0xff, col.len);
    }
}

const Condition *fast_find_index_cond(const std::vector<Condition> &conds, const std::string &tab_name,
                                      const std::string &col_name, CompOp op) {
    auto pos = std::find_if(conds.begin(), conds.end(), [&](const Condition &cond) {
        return cond.is_rhs_val && cond.op == op && cond.lhs_col.tab_name == tab_name &&
               cond.lhs_col.col_name == col_name && cond.rhs_val.raw != nullptr;
    });
    return pos == conds.end() ? nullptr : &(*pos);
}

const Condition *fast_best_lower_bound(const std::vector<Condition> &conds, const std::string &tab_name,
                                       const ColMeta &col) {
    const Condition *gt = fast_find_index_cond(conds, tab_name, col.name, OP_GT);
    const Condition *ge = fast_find_index_cond(conds, tab_name, col.name, OP_GE);
    const Condition *eq = fast_find_index_cond(conds, tab_name, col.name, OP_EQ);
    const Condition *best = eq != nullptr ? eq : gt;
    if (ge != nullptr &&
        (best == nullptr ||
         compare_raw_value(ge->rhs_val.raw->data, best->rhs_val.raw->data, col.type, col.len) > 0)) {
        best = ge;
    }
    return best;
}

const Condition *fast_best_upper_bound(const std::vector<Condition> &conds, const std::string &tab_name,
                                       const ColMeta &col) {
    const Condition *lt = fast_find_index_cond(conds, tab_name, col.name, OP_LT);
    const Condition *le = fast_find_index_cond(conds, tab_name, col.name, OP_LE);
    const Condition *eq = fast_find_index_cond(conds, tab_name, col.name, OP_EQ);
    const Condition *best = eq != nullptr ? eq : lt;
    if (le != nullptr &&
        (best == nullptr ||
         compare_raw_value(le->rhs_val.raw->data, best->rhs_val.raw->data, col.type, col.len) < 0)) {
        best = le;
    }
    return best;
}

bool fast_index_can_bound_aggregate(const FastSelectShape &shape, const IndexMeta &index, const ColMeta &agg_col,
                                    size_t *agg_pos, int *agg_key_offset) {
    int key_offset = 0;
    for (size_t i = 0; i < index.cols.size(); ++i) {
        const auto &index_col = index.cols[i];
        if (index_col.name == agg_col.name) {
            *agg_pos = i;
            *agg_key_offset = key_offset;
            return true;
        }
        const Condition *eq = fast_find_index_cond(shape.conds, shape.tab_name, index_col.name, OP_EQ);
        if (eq == nullptr) {
            return false;
        }
        key_offset += index_col.len;
    }
    return false;
}

std::vector<std::string> fast_index_col_names(const IndexMeta &index) {
    std::vector<std::string> names;
    names.reserve(index.cols.size());
    for (const auto &col : index.cols) {
        names.push_back(col.name);
    }
    return names;
}

bool fast_emit_index_edge_aggregate(const FastSelectShape &shape, Context *context) {
    if (!shape.is_aggregate || shape.agg_items.size() != 1 || shape.output_cols.size() != 1) {
        return false;
    }
    auto agg = std::dynamic_pointer_cast<ast::AggExpr>(shape.agg_items.front()->expr);
    if (!agg || agg->is_star || agg->col == nullptr ||
        (agg->agg_type != ast::AGG_MIN && agg->agg_type != ast::AGG_MAX) ||
        agg->col->tab_name != shape.tab_name) {
        return false;
    }

    auto &tab = sm_manager->db_.get_table(shape.tab_name);
    auto agg_col_it = tab.get_col(agg->col->col_name);
    ColMeta agg_col = *agg_col_it;
    RmFileHandle *fh = sm_manager->fhs_.at(shape.tab_name).get();

    bool emitted = false;
    std::unique_ptr<RmRecord> result_rec;
    Rid result_rid;
    for (const auto &index : tab.indexes) {
        size_t agg_pos = 0;
        int agg_key_offset = 0;
        if (!fast_index_can_bound_aggregate(shape, index, agg_col, &agg_pos, &agg_key_offset)) {
            continue;
        }

        std::vector<std::string> index_col_names = fast_index_col_names(index);
        std::string ix_name = sm_manager->get_ix_manager()->get_index_name(shape.tab_name, index_col_names);
        auto ih_pos = sm_manager->ihs_.find(ix_name);
        if (ih_pos == sm_manager->ihs_.end()) {
            continue;
        }
        auto ih = ih_pos->second.get();

        std::vector<char> lower_key(index.col_tot_len);
        std::vector<char> upper_key(index.col_tot_len);
        int key_offset = 0;
        for (const auto &index_col : index.cols) {
            fast_fill_min_key_part(lower_key.data() + key_offset, index_col);
            fast_fill_max_key_part(upper_key.data() + key_offset, index_col);
            key_offset += index_col.len;
        }

        key_offset = 0;
        for (size_t i = 0; i < agg_pos; ++i) {
            const auto &index_col = index.cols[i];
            const Condition *eq = fast_find_index_cond(shape.conds, shape.tab_name, index_col.name, OP_EQ);
            memcpy(lower_key.data() + key_offset, eq->rhs_val.raw->data, index_col.len);
            memcpy(upper_key.data() + key_offset, eq->rhs_val.raw->data, index_col.len);
            key_offset += index_col.len;
        }

        CompOp lower_op = OP_GE;
        CompOp upper_op = OP_LE;
        const Condition *eq = fast_find_index_cond(shape.conds, shape.tab_name, agg_col.name, OP_EQ);
        if (eq != nullptr) {
            memcpy(lower_key.data() + agg_key_offset, eq->rhs_val.raw->data, agg_col.len);
            memcpy(upper_key.data() + agg_key_offset, eq->rhs_val.raw->data, agg_col.len);
        } else {
            const Condition *lower = fast_best_lower_bound(shape.conds, shape.tab_name, agg_col);
            const Condition *upper = fast_best_upper_bound(shape.conds, shape.tab_name, agg_col);
            if (lower != nullptr) {
                memcpy(lower_key.data() + agg_key_offset, lower->rhs_val.raw->data, agg_col.len);
                lower_op = lower->op;
                if (lower_op == OP_GT) {
                    int suffix_offset = agg_key_offset + agg_col.len;
                    for (size_t i = agg_pos + 1; i < index.cols.size(); ++i) {
                        fast_fill_max_key_part(lower_key.data() + suffix_offset, index.cols[i]);
                        suffix_offset += index.cols[i].len;
                    }
                }
            }
            if (upper != nullptr) {
                memcpy(upper_key.data() + agg_key_offset, upper->rhs_val.raw->data, agg_col.len);
                upper_op = upper->op;
                if (upper_op == OP_LT) {
                    int suffix_offset = agg_key_offset + agg_col.len;
                    for (size_t i = agg_pos + 1; i < index.cols.size(); ++i) {
                        fast_fill_min_key_part(upper_key.data() + suffix_offset, index.cols[i]);
                        suffix_offset += index.cols[i].len;
                    }
                }
            }
        }

        if (context != nullptr && context->txn_mgr_ != nullptr && context->record_select_) {
            context->txn_mgr_->reserve_read_range(context->txn_, shape.tab_name, index_col_names, shape.conds);
        }

        // The edge cursor remains valid only while structural writers are excluded.
        auto index_read_guard = ih->acquire_read_guard();
        Iid lower = lower_op == OP_GT ? ih->upper_bound(lower_key.data()) : ih->lower_bound(lower_key.data());
        Iid upper = upper_op == OP_LT ? ih->lower_bound(upper_key.data()) : ih->upper_bound(upper_key.data());
        if (ih->range_is_empty(lower_key.data(), upper_key.data(), lower, upper)) {
            emitted = true;
            break;
        }

        std::vector<Rid> edge_candidates;
        if (agg->agg_type == ast::AGG_MAX) {
            for (IxReverseScan scan(ih, lower, upper, sm_manager->get_bpm()); !scan.is_end(); scan.next()) {
                edge_candidates.push_back(scan.rid());
            }
        } else {
            for (IxScan scan(ih, lower, upper, sm_manager->get_bpm()); !scan.is_end(); scan.next()) {
                edge_candidates.push_back(scan.rid());
            }
        }
        // B+ tree positions have been copied; do not hold the structural read
        // lock while reading heap pages or reconstructing MVCC versions.
        index_read_guard.unlock();

        auto visit_candidate = [&](const Rid &candidate) {
            std::unique_ptr<RmRecord> rec;
            if (context != nullptr && context->txn_mgr_ != nullptr) {
                rec = context->txn_mgr_->visible_record(context->txn_, shape.tab_name, fh, candidate);
            } else {
                try {
                    rec = fh->get_record(candidate, context);
                } catch (RecordNotFoundError &) {
                    rec = nullptr;
                }
            }
            if (rec != nullptr && eval_conds(tab.cols, shape.conds, rec.get())) {
                result_rid = candidate;
                result_rec = std::move(rec);
                return true;
            }
            return false;
        };

        for (const auto &candidate : edge_candidates) {
            if (visit_candidate(candidate)) {
                break;
            }
        }

        emitted = true;
        break;
    }

    if (!emitted) {
        return false;
    }

    ColMeta out_col = agg_col;
    out_col.tab_name = "";
    out_col.name = shape.output_cols.front().col_name;
    out_col.offset = 0;
    std::vector<ColMeta> out_cols{out_col};

    std::fstream outfile;
    fast_emit_result_header(shape.output_cols, context, &outfile);
    size_t num_rec = 0;
    if (shape.limit != 0 && result_rec != nullptr) {
        std::vector<std::pair<Rid, std::unique_ptr<RmRecord>>> rows;
        if (context != nullptr && context->txn_mgr_ != nullptr && context->record_select_) {
            rows.emplace_back(result_rid, std::make_unique<RmRecord>(*result_rec));
            context->txn_mgr_->record_select(context->txn_, shape.tab_name, shape.conds, rows);
        }
        RmRecord out(out_col.len);
        memcpy(out.data, result_rec->data + agg_col.offset, agg_col.len);
        fast_emit_result_row(out_cols, &out, context, &outfile);
        num_rec = 1;
    }
    fast_emit_result_footer(shape.output_cols.size(), num_rec, context, &outfile);
    return true;
}

struct FastJoinSelectShape {
    std::vector<std::string> tab_names;
    std::vector<TabCol> sel_cols;
    std::vector<TabCol> output_cols;
    std::vector<Condition> left_conds;
    std::vector<Condition> right_conds;
    std::vector<Condition> join_conds;
};

struct EqualityRidCache {
    std::string signature;
    std::string tab_name;
    std::vector<std::string> col_names;
    std::vector<ColMeta> cols;
    std::unordered_map<std::string, std::vector<Rid>> buckets;
    size_t estimated_bytes = 0;
};

std::shared_mutex equality_rid_cache_latch;
std::vector<EqualityRidCache> equality_rid_caches;
std::unordered_set<std::string> rejected_equality_rid_caches;
size_t equality_rid_cache_bytes = 0;
static constexpr size_t kMaxEqualityRidCaches = 8;
static constexpr size_t kMaxRejectedEqualityRidCaches = 64;
static constexpr size_t kMaxEqualityCacheBytes = 64ULL * 1024 * 1024;
static constexpr size_t kMaxSingleEqualityCacheBytes = 32ULL * 1024 * 1024;
static constexpr size_t kMaxEqualityLookupBytes = 8ULL * 1024 * 1024;

void invalidate_equality_rid_caches(const std::string &tab_name) {
    std::unique_lock<std::shared_mutex> guard(equality_rid_cache_latch);
    for (auto cache = equality_rid_caches.begin(); cache != equality_rid_caches.end();) {
        if (cache->tab_name == tab_name) {
            equality_rid_cache_bytes -= cache->estimated_bytes;
            cache = equality_rid_caches.erase(cache);
        } else {
            ++cache;
        }
    }
    const std::string prefix = tab_name + "#";
    for (auto rejected = rejected_equality_rid_caches.begin();
         rejected != rejected_equality_rid_caches.end();) {
        if (rejected->compare(0, prefix.size(), prefix) == 0) {
            rejected = rejected_equality_rid_caches.erase(rejected);
        } else {
            ++rejected;
        }
    }
}

std::string equality_cache_signature(const std::string &tab_name, const std::vector<std::string> &col_names) {
    std::string key = tab_name;
    key.reserve(tab_name.size() + 1 + col_names.size() * 12);
    key.push_back('#');
    for (const auto &col : col_names) {
        key.append(col);
        key.push_back(',');
    }
    return key;
}

std::string equality_key_from_record(const RmRecord *rec, const std::vector<ColMeta> &cols) {
    std::string key;
    size_t len = 0;
    for (const auto &col : cols) {
        len += sizeof(col.type) + sizeof(col.len) + col.len;
    }
    key.reserve(len);
    for (const auto &col : cols) {
        key.append(reinterpret_cast<const char *>(&col.type), sizeof(col.type));
        key.append(reinterpret_cast<const char *>(&col.len), sizeof(col.len));
        key.append(rec->data + col.offset, col.len);
    }
    return key;
}

bool equality_cols_from_conds(const std::string &tab_name, const std::vector<Condition> &conds,
                              std::vector<std::string> *col_names) {
    col_names->clear();
    auto &tab = sm_manager->db_.get_table(tab_name);
    for (const auto &col : tab.cols) {
        auto cond = std::find_if(conds.begin(), conds.end(), [&](const Condition &item) {
            return item.is_rhs_val && item.op == OP_EQ && item.lhs_col.tab_name == tab_name &&
                   item.lhs_col.col_name == col.name;
        });
        if (cond != conds.end()) {
            col_names->push_back(col.name);
        }
    }
    if (col_names->empty()) {
        return false;
    }
    int total_len = 0;
    for (const auto &name : *col_names) {
        total_len += tab.get_col(name)->len;
    }
    return total_len <= 96;
}

std::string equality_key_from_conds(const std::string &tab_name, const std::vector<std::string> &col_names,
                                    const std::vector<Condition> &conds) {
    std::string key;
    auto &tab = sm_manager->db_.get_table(tab_name);
    size_t len = 0;
    for (const auto &name : col_names) {
        len += sizeof(ColType) + sizeof(int) + tab.get_col(name)->len;
    }
    key.reserve(len);
    for (const auto &name : col_names) {
        auto col = tab.get_col(name);
        auto cond = std::find_if(conds.begin(), conds.end(), [&](const Condition &item) {
            return item.is_rhs_val && item.op == OP_EQ && item.lhs_col.tab_name == tab_name &&
                   item.lhs_col.col_name == name;
        });
        if (cond == conds.end()) {
            return std::string();
        }
        key.append(reinterpret_cast<const char *>(&col->type), sizeof(col->type));
        key.append(reinterpret_cast<const char *>(&col->len), sizeof(col->len));
        key.append(cond->rhs_val.raw->data, col->len);
    }
    return key;
}

bool build_equality_rid_cache_locked(const std::string &tab_name, const std::vector<std::string> &col_names) {
    EqualityRidCache cache;
    cache.signature = equality_cache_signature(tab_name, col_names);
    cache.tab_name = tab_name;
    cache.col_names = col_names;
    cache.estimated_bytes = sizeof(EqualityRidCache) + cache.signature.capacity() + cache.tab_name.capacity();
    auto &tab = sm_manager->db_.get_table(tab_name);
    for (const auto &name : col_names) {
        cache.cols.push_back(*tab.get_col(name));
        cache.estimated_bytes += name.capacity() + sizeof(ColMeta);
    }

    RmFileHandle *fh = sm_manager->fhs_.at(tab_name).get();
    const auto file_hdr = fh->get_file_hdr();
    const size_t allocated_rows =
        file_hdr.num_pages <= RM_FIRST_RECORD_PAGE
            ? 0
            : static_cast<size_t>(file_hdr.num_pages - RM_FIRST_RECORD_PAGE) *
                  static_cast<size_t>(file_hdr.num_records_per_page);
    if (allocated_rows > kMaxSingleEqualityCacheBytes / sizeof(Rid)) {
        return false;
    }

    for (RmScan scan(fh); !scan.is_end(); scan.next()) {
        try {
            auto rec = fh->get_record(scan.rid(), nullptr);
            std::string key = equality_key_from_record(rec.get(), cache.cols);
            const size_t old_bucket_count = cache.buckets.bucket_count();
            auto [bucket, inserted] = cache.buckets.try_emplace(std::move(key));
            if (inserted) {
                cache.estimated_bytes += sizeof(*bucket) + bucket->first.capacity() + 32;
                if (cache.buckets.bucket_count() > old_bucket_count) {
                    cache.estimated_bytes +=
                        (cache.buckets.bucket_count() - old_bucket_count) * sizeof(void *);
                }
            }
            const size_t old_capacity = bucket->second.capacity();
            bucket->second.push_back(scan.rid());
            cache.estimated_bytes += (bucket->second.capacity() - old_capacity) * sizeof(Rid);
            if (cache.estimated_bytes > kMaxSingleEqualityCacheBytes) {
                return false;
            }
        } catch (RecordNotFoundError &) {
        }
    }

    while (!equality_rid_caches.empty() &&
           (equality_rid_caches.size() >= kMaxEqualityRidCaches ||
            equality_rid_cache_bytes + cache.estimated_bytes > kMaxEqualityCacheBytes)) {
        equality_rid_cache_bytes -= equality_rid_caches.front().estimated_bytes;
        equality_rid_caches.erase(equality_rid_caches.begin());
    }
    if (cache.estimated_bytes > kMaxEqualityCacheBytes) {
        return false;
    }
    equality_rid_cache_bytes += cache.estimated_bytes;
    equality_rid_caches.push_back(std::move(cache));
    return true;
}

bool lookup_equality_rid_cache(const std::string &tab_name, const std::vector<Condition> &conds,
                               std::vector<Rid> *rids) {
    std::vector<std::string> col_names;
    if (!equality_cols_from_conds(tab_name, conds, &col_names)) {
        return false;
    }
    std::string signature = equality_cache_signature(tab_name, col_names);
    std::string value_key = equality_key_from_conds(tab_name, col_names, conds);
    if (value_key.empty() && !col_names.empty()) {
        return false;
    }

    {
        std::shared_lock<std::shared_mutex> guard(equality_rid_cache_latch);
        auto cache = std::find_if(equality_rid_caches.begin(), equality_rid_caches.end(),
                                  [&](const EqualityRidCache &item) { return item.signature == signature; });
        if (cache != equality_rid_caches.end()) {
            auto bucket = cache->buckets.find(value_key);
            if (bucket == cache->buckets.end()) {
                rids->clear();
            } else if (bucket->second.size() <= kMaxEqualityLookupBytes / sizeof(Rid)) {
                *rids = bucket->second;
            } else {
                return false;
            }
            return true;
        }
    }

    std::unique_lock<std::shared_mutex> guard(equality_rid_cache_latch);
    auto cache = std::find_if(equality_rid_caches.begin(), equality_rid_caches.end(),
                              [&](const EqualityRidCache &item) { return item.signature == signature; });
    if (cache == equality_rid_caches.end()) {
        if (rejected_equality_rid_caches.count(signature) != 0) {
            return false;
        }
        if (!build_equality_rid_cache_locked(tab_name, col_names)) {
            if (rejected_equality_rid_caches.size() >= kMaxRejectedEqualityRidCaches) {
                rejected_equality_rid_caches.erase(rejected_equality_rid_caches.begin());
            }
            rejected_equality_rid_caches.insert(std::move(signature));
            return false;
        }
        cache = std::prev(equality_rid_caches.end());
    }
    auto bucket = cache->buckets.find(value_key);
    if (bucket == cache->buckets.end()) {
        rids->clear();
    } else if (bucket->second.size() <= kMaxEqualityLookupBytes / sizeof(Rid)) {
        *rids = bucket->second;
    } else {
        return false;
    }
    return true;
}

bool same_rid(const Rid &lhs, const Rid &rhs) {
    return lhs.page_no == rhs.page_no && lhs.slot_no == rhs.slot_no;
}

bool append_rid_once(std::vector<Rid> *bucket, const Rid &rid) {
    if (std::find_if(bucket->begin(), bucket->end(), [&](const Rid &item) { return same_rid(item, rid); }) ==
        bucket->end()) {
        bucket->push_back(rid);
        return true;
    }
    return false;
}

bool equality_cache_touches_columns(const EqualityRidCache &cache, const std::vector<std::string> *touched_cols) {
    if (touched_cols == nullptr) {
        return true;
    }
    for (const auto &cache_col : cache.cols) {
        if (std::find(touched_cols->begin(), touched_cols->end(), cache_col.name) != touched_cols->end()) {
            return true;
        }
    }
    return false;
}

bool equality_cache_needs_record(const std::string &tab_name, const std::vector<std::string> *touched_cols) {
    std::shared_lock<std::shared_mutex> guard(equality_rid_cache_latch);
    return std::any_of(equality_rid_caches.begin(), equality_rid_caches.end(), [&](const EqualityRidCache &cache) {
        return cache.tab_name == tab_name && equality_cache_touches_columns(cache, touched_cols);
    });
}

void append_record_to_equality_caches(const std::string &tab_name, const RmRecord *rec, const Rid &rid,
                                      const std::vector<std::string> *touched_cols = nullptr) {
    if (rec == nullptr) {
        return;
    }
    std::unique_lock<std::shared_mutex> guard(equality_rid_cache_latch);
    for (auto cache = equality_rid_caches.begin(); cache != equality_rid_caches.end();) {
        if (cache->tab_name != tab_name || !equality_cache_touches_columns(*cache, touched_cols)) {
            ++cache;
            continue;
        }
        auto key = equality_key_from_record(rec, cache->cols);
        const size_t old_bucket_count = cache->buckets.bucket_count();
        auto [bucket, inserted] = cache->buckets.try_emplace(std::move(key));
        size_t added_bytes = 0;
        if (inserted) {
            added_bytes += sizeof(*bucket) + bucket->first.capacity() + 32;
            if (cache->buckets.bucket_count() > old_bucket_count) {
                added_bytes += (cache->buckets.bucket_count() - old_bucket_count) * sizeof(void *);
            }
        }
        const size_t old_capacity = bucket->second.capacity();
        if (append_rid_once(&bucket->second, rid)) {
            added_bytes += (bucket->second.capacity() - old_capacity) * sizeof(Rid);
        }
        cache->estimated_bytes += added_bytes;
        equality_rid_cache_bytes += added_bytes;
        if (cache->estimated_bytes > kMaxSingleEqualityCacheBytes ||
            equality_rid_cache_bytes > kMaxEqualityCacheBytes) {
            equality_rid_cache_bytes -= cache->estimated_bytes;
            cache = equality_rid_caches.erase(cache);
        } else {
            ++cache;
        }
    }
}

void append_current_record_to_equality_caches(const std::string &tab_name, const Rid &rid, Context *context,
                                             const std::vector<std::string> *touched_cols = nullptr) {
    if (!equality_cache_needs_record(tab_name, touched_cols)) {
        return;
    }
    RmFileHandle *fh = sm_manager->fhs_.at(tab_name).get();
    try {
        auto rec = fh->get_record(rid, context);
        append_record_to_equality_caches(tab_name, rec.get(), rid, touched_cols);
    } catch (RecordNotFoundError &) {
    }
}

class CachedRidScanExecutor : public AbstractExecutor {
   private:
    std::string tab_name_;
    std::vector<Condition> conds_;
    RmFileHandle *fh_;
    std::vector<ColMeta> cols_;
    size_t len_;
    std::vector<Rid> candidate_rids_;
    std::unique_ptr<RmRecord> current_;
    std::unique_ptr<RmRecord> first_match_;
    Rid rid_{INVALID_PAGE_ID, -1};
    Rid first_match_rid_{INVALID_PAGE_ID, -1};
    size_t cursor_ = 0;
    size_t matched_count_ = 0;
    size_t predicate_index_ = std::numeric_limits<size_t>::max();
    bool end_ = true;
    bool select_finished_ = false;

    void finish_select() {
        if (select_finished_) {
            return;
        }
        select_finished_ = true;
        if (context_ != nullptr && context_->txn_mgr_ != nullptr && context_->record_select_) {
            context_->txn_mgr_->finish_stream_select(
                context_->txn_, tab_name_, matched_count_, first_match_rid_, first_match_.get());
        }
    }

    void advance_to_next_match() {
        current_.reset();
        while (cursor_ < candidate_rids_.size()) {
            const Rid candidate = candidate_rids_[cursor_++];
            std::unique_ptr<RmRecord> rec;
            if (context_ != nullptr && context_->txn_mgr_ != nullptr) {
                rec = context_->txn_mgr_->visible_record(context_->txn_, tab_name_, fh_, candidate);
            } else {
                try {
                    rec = fh_->get_record(candidate, context_);
                } catch (RecordNotFoundError &) {
                    rec = nullptr;
                }
            }
            if (rec == nullptr || !eval_conds(cols_, conds_, rec.get())) {
                continue;
            }
            rid_ = candidate;
            current_ = std::move(rec);
            end_ = false;
            ++matched_count_;
            if (matched_count_ == 1) {
                first_match_rid_ = candidate;
                first_match_ = std::make_unique<RmRecord>(*current_);
            } else {
                first_match_.reset();
            }
            if (context_ != nullptr && context_->txn_mgr_ != nullptr && context_->record_select_) {
                context_->txn_mgr_->record_stream_select_row(context_->txn_, predicate_index_, candidate);
            }
            return;
        }
        end_ = true;
        finish_select();
    }

   public:
    CachedRidScanExecutor(std::string tab_name, std::vector<Condition> conds, std::vector<Rid> candidate_rids,
                          Context *context) {
        tab_name_ = std::move(tab_name);
        conds_ = std::move(conds);
        candidate_rids_ = std::move(candidate_rids);
        auto &tab = sm_manager->db_.get_table(tab_name_);
        fh_ = sm_manager->fhs_.at(tab_name_).get();
        cols_ = tab.cols;
        len_ = cols_.back().offset + cols_.back().len;
        context_ = context;
    }

    void beginTuple() override {
        cursor_ = 0;
        matched_count_ = 0;
        current_.reset();
        first_match_.reset();
        first_match_rid_ = {INVALID_PAGE_ID, -1};
        predicate_index_ = std::numeric_limits<size_t>::max();
        end_ = false;
        select_finished_ = false;
        if (context_ != nullptr && context_->txn_mgr_ != nullptr && context_->record_select_ &&
            candidate_rids_.size() == 1) {
            context_->txn_mgr_->reserve_read_owner(context_->txn_, tab_name_, candidate_rids_.front());
        }
        if (context_ != nullptr && context_->txn_mgr_ != nullptr && context_->record_select_) {
            predicate_index_ = context_->txn_mgr_->begin_stream_select(context_->txn_, tab_name_, conds_);
        }
        advance_to_next_match();
    }

    void nextTuple() override { advance_to_next_match(); }

    std::unique_ptr<RmRecord> Next() override {
        if (is_end()) {
            return nullptr;
        }
        return std::move(current_);
    }

    bool try_fast_count(size_t *count) override {
        if (context_ != nullptr && context_->txn_mgr_ != nullptr && context_->record_select_) {
            return false;
        }
        size_t matched = 0;
        for (beginTuple(); !is_end(); nextTuple()) {
            ++matched;
        }
        *count = matched;
        return true;
    }

    bool is_end() const override { return end_; }

    size_t tupleLen() const override { return len_; }

    const std::vector<ColMeta> &cols() const override { return cols_; }

    ColMeta get_col_offset(const TabCol &target) override { return *get_col(cols_, target); }

    Rid &rid() override { return rid_; }
};

bool parse_column_token(const std::string &text, const std::string &tab_name, TabCol *col) {
    std::string token = trim_sql(text);
    if (token.empty()) {
        return false;
    }
    size_t dot = token.find('.');
    if (dot != std::string::npos) {
        std::string prefix = token.substr(0, dot);
        std::string name = token.substr(dot + 1);
        if (prefix != tab_name || name.empty()) {
            return false;
        }
        *col = {prefix, name};
    } else {
        *col = {tab_name, token};
    }
    auto &tab = sm_manager->db_.get_table(tab_name);
    tab.get_col(col->col_name);
    return true;
}

bool same_tab_col(const TabCol &lhs, const TabCol &rhs) {
    return lhs.tab_name == rhs.tab_name && lhs.col_name == rhs.col_name;
}

bool parse_column_token_multi(const std::string &text, const std::vector<std::string> &tab_names, TabCol *col) {
    std::string token = trim_sql(text);
    if (token.empty()) {
        return false;
    }
    size_t dot = token.find('.');
    if (dot != std::string::npos) {
        std::string prefix = token.substr(0, dot);
        std::string name = token.substr(dot + 1);
        if (name.empty() || std::find(tab_names.begin(), tab_names.end(), prefix) == tab_names.end() ||
            !sm_manager->db_.is_table(prefix)) {
            return false;
        }
        sm_manager->db_.get_table(prefix).get_col(name);
        *col = {prefix, name};
        return true;
    }

    int matches = 0;
    TabCol found;
    for (const auto &tab_name : tab_names) {
        auto &tab = sm_manager->db_.get_table(tab_name);
        auto pos = std::find_if(tab.cols.begin(), tab.cols.end(), [&](const ColMeta &meta) {
            return meta.name == token;
        });
        if (pos != tab.cols.end()) {
            found = {tab_name, token};
            matches++;
        }
    }
    if (matches != 1) {
        return false;
    }
    *col = std::move(found);
    return true;
}

bool coerce_value_for_col(Value *value, const ColMeta &col) {
    if (col.type == TYPE_FLOAT && value->type == TYPE_INT) {
        value->set_float(static_cast<float>(value->int_val));
    }
    if (col.type != value->type) {
        return false;
    }
    value->init_raw(col.len);
    return true;
}

bool parse_update_set_clause(const std::string &part, const std::string &tab_name, SetClause *set_clause) {
    size_t eq = find_operator_outside_quotes(part, '=');
    if (eq == std::string::npos) {
        return false;
    }

    TabCol lhs;
    if (!parse_column_token(part.substr(0, eq), tab_name, &lhs)) {
        return false;
    }
    auto &tab = sm_manager->db_.get_table(tab_name);
    auto lhs_col = tab.get_col(lhs.col_name);
    std::string rhs = trim_sql(part.substr(eq + 1));

    size_t plus = find_operator_outside_quotes(rhs, '+');
    size_t minus = find_operator_outside_quotes(rhs, '-');
    size_t op_pos = plus != std::string::npos ? plus : minus;
    char op = plus != std::string::npos ? '+' : '-';

    set_clause->lhs = lhs;
    if (op_pos != std::string::npos && op_pos > 0) {
        std::string left = trim_sql(rhs.substr(0, op_pos));
        std::string right = trim_sql(rhs.substr(op_pos + 1));
        TabCol rhs_col;
        Value delta;
        if (parse_column_token(left, tab_name, &rhs_col) && parse_literal_token(right, &delta)) {
            auto src_col = tab.get_col(rhs_col.col_name);
            if ((lhs_col->type != TYPE_INT && lhs_col->type != TYPE_FLOAT) || lhs_col->type != src_col->type ||
                !coerce_value_for_col(&delta, *lhs_col)) {
                throw IncompatibleTypeError(coltype2str(lhs_col->type), coltype2str(delta.type));
            }
            set_clause->rhs_is_arith = true;
            set_clause->rhs_col = rhs_col;
            set_clause->rhs_terms.push_back({op, std::move(delta)});
            return true;
        }
        if (op == '+' && parse_literal_token(left, &delta) && parse_column_token(right, tab_name, &rhs_col)) {
            auto src_col = tab.get_col(rhs_col.col_name);
            if ((lhs_col->type != TYPE_INT && lhs_col->type != TYPE_FLOAT) || lhs_col->type != src_col->type ||
                !coerce_value_for_col(&delta, *lhs_col)) {
                throw IncompatibleTypeError(coltype2str(lhs_col->type), coltype2str(delta.type));
            }
            set_clause->rhs_is_arith = true;
            set_clause->rhs_col = rhs_col;
            set_clause->rhs_terms.push_back({op, std::move(delta)});
            return true;
        }
        return false;
    }

    Value value;
    if (!parse_literal_token(rhs, &value)) {
        return false;
    }
    if (!coerce_value_for_col(&value, *lhs_col)) {
        throw IncompatibleTypeError(coltype2str(lhs_col->type), coltype2str(value.type));
    }
    set_clause->rhs = std::move(value);
    return true;
}

bool parse_condition_clause(const std::string &part, const std::string &tab_name, Condition *cond) {
    static const std::vector<std::pair<std::string, CompOp>> ops = {
        {"<=", OP_LE}, {">=", OP_GE}, {"<>", OP_NE}, {"=", OP_EQ}, {"<", OP_LT}, {">", OP_GT},
    };
    for (const auto &entry : ops) {
        size_t pos = part.find(entry.first);
        if (pos == std::string::npos) {
            continue;
        }
        TabCol lhs;
        if (!parse_column_token(part.substr(0, pos), tab_name, &lhs)) {
            return false;
        }
        auto &tab = sm_manager->db_.get_table(tab_name);
        auto lhs_col = tab.get_col(lhs.col_name);
        Value value;
        if (!parse_literal_token(trim_sql(part.substr(pos + entry.first.size())), &value)) {
            return false;
        }
        if (!coerce_value_for_col(&value, *lhs_col)) {
            throw IncompatibleTypeError(coltype2str(lhs_col->type), coltype2str(value.type));
        }
        cond->lhs_col = lhs;
        cond->op = entry.second;
        cond->is_rhs_val = true;
        cond->rhs_val = std::move(value);
        return true;
    }
    return false;
}

bool parse_condition_clause_multi(const std::string &part, const std::vector<std::string> &tab_names,
                                  Condition *cond) {
    static const std::vector<std::pair<std::string, CompOp>> ops = {
        {"<=", OP_LE}, {">=", OP_GE}, {"<>", OP_NE}, {"=", OP_EQ}, {"<", OP_LT}, {">", OP_GT},
    };
    for (const auto &entry : ops) {
        size_t pos = part.find(entry.first);
        if (pos == std::string::npos) {
            continue;
        }
        TabCol lhs;
        if (!parse_column_token_multi(part.substr(0, pos), tab_names, &lhs)) {
            return false;
        }
        auto &lhs_tab = sm_manager->db_.get_table(lhs.tab_name);
        auto lhs_col = lhs_tab.get_col(lhs.col_name);
        std::string rhs_text = trim_sql(part.substr(pos + entry.first.size()));

        Value value;
        if (parse_literal_token(rhs_text, &value)) {
            if (!coerce_value_for_col(&value, *lhs_col)) {
                throw IncompatibleTypeError(coltype2str(lhs_col->type), coltype2str(value.type));
            }
            cond->lhs_col = lhs;
            cond->op = entry.second;
            cond->is_rhs_val = true;
            cond->rhs_val = std::move(value);
            return true;
        }

        TabCol rhs;
        if (!parse_column_token_multi(rhs_text, tab_names, &rhs)) {
            return false;
        }
        auto &rhs_tab = sm_manager->db_.get_table(rhs.tab_name);
        auto rhs_col = rhs_tab.get_col(rhs.col_name);
        if (lhs_col->type != rhs_col->type || lhs_col->len != rhs_col->len) {
            return false;
        }
        cond->lhs_col = lhs;
        cond->op = entry.second;
        cond->is_rhs_val = false;
        cond->rhs_col = rhs;
        return true;
    }
    return false;
}

bool choose_index_cols_for_conds(const std::string &tab_name, const std::vector<Condition> &conds,
                                 std::vector<std::string> *index_col_names) {
    index_col_names->clear();
    auto &tab = sm_manager->db_.get_table(tab_name);
    for (const auto &index : tab.indexes) {
        bool matched = true;
        for (const auto &col : index.cols) {
            auto cond = std::find_if(conds.begin(), conds.end(), [&](const Condition &item) {
                return item.is_rhs_val && item.op == OP_EQ && item.lhs_col.tab_name == tab_name &&
                       item.lhs_col.col_name == col.name;
            });
            if (cond == conds.end()) {
                matched = false;
                break;
            }
        }
        if (matched) {
            for (const auto &col : index.cols) {
                index_col_names->push_back(col.name);
            }
            return true;
        }
    }
    for (const auto &index : tab.indexes) {
        bool matched = false;
        for (const auto &col : index.cols) {
            auto eq_cond = std::find_if(conds.begin(), conds.end(), [&](const Condition &item) {
                return item.is_rhs_val && item.op == OP_EQ && item.lhs_col.tab_name == tab_name &&
                       item.lhs_col.col_name == col.name;
            });
            if (eq_cond != conds.end()) {
                matched = true;
                continue;
            }
            auto range_cond = std::find_if(conds.begin(), conds.end(), [&](const Condition &item) {
                return item.is_rhs_val && item.op != OP_NE && item.lhs_col.tab_name == tab_name &&
                       item.lhs_col.col_name == col.name;
            });
            if (range_cond != conds.end()) {
                matched = true;
            }
            break;
        }
        if (matched) {
            for (const auto &col : index.cols) {
                index_col_names->push_back(col.name);
            }
            return true;
        }
    }
    return false;
}

const Condition *find_equal_value_cond(const std::vector<Condition> &conds, const TabCol &col) {
    auto pos = std::find_if(conds.begin(), conds.end(), [&](const Condition &cond) {
        return cond.is_rhs_val && cond.op == OP_EQ && same_tab_col(cond.lhs_col, col);
    });
    return pos == conds.end() ? nullptr : &(*pos);
}

bool has_equal_value_cond(const std::vector<Condition> &conds, const TabCol &col, const Value &value) {
    auto &tab = sm_manager->db_.get_table(col.tab_name);
    auto col_meta = tab.get_col(col.col_name);
    return std::any_of(conds.begin(), conds.end(), [&](const Condition &cond) {
        return cond.is_rhs_val && cond.op == OP_EQ && same_tab_col(cond.lhs_col, col) &&
               cond.rhs_val.raw != nullptr && value.raw != nullptr &&
               memcmp(cond.rhs_val.raw->data, value.raw->data, col_meta->len) == 0;
    });
}

bool add_inferred_equal_value_cond(std::vector<Condition> *conds, const TabCol &col, const Value &src_value) {
    auto &tab = sm_manager->db_.get_table(col.tab_name);
    auto col_meta = tab.get_col(col.col_name);
    Value value = src_value;
    value.raw = nullptr;
    if (!coerce_value_for_col(&value, *col_meta)) {
        return false;
    }
    if (has_equal_value_cond(*conds, col, value)) {
        return false;
    }

    Condition inferred;
    inferred.lhs_col = col;
    inferred.op = OP_EQ;
    inferred.is_rhs_val = true;
    inferred.rhs_val = std::move(value);
    conds->push_back(std::move(inferred));
    return true;
}

void infer_equal_value_conds(std::vector<Condition> *conds) {
    bool changed = true;
    while (changed) {
        changed = false;
        size_t current_size = conds->size();
        for (size_t i = 0; i < current_size; ++i) {
            const auto &cond = (*conds)[i];
            if (cond.is_rhs_val || cond.op != OP_EQ) {
                continue;
            }
            const Condition *lhs_value = find_equal_value_cond(*conds, cond.lhs_col);
            const Condition *rhs_value = find_equal_value_cond(*conds, cond.rhs_col);
            if (lhs_value != nullptr) {
                changed |= add_inferred_equal_value_cond(conds, cond.rhs_col, lhs_value->rhs_val);
            }
            if (rhs_value != nullptr) {
                changed |= add_inferred_equal_value_cond(conds, cond.lhs_col, rhs_value->rhs_val);
            }
        }
    }
}

bool parse_fast_update_statement(const std::string &sql, std::string *tab_name,
                                 std::vector<SetClause> *set_clauses, std::vector<Condition> *conds) {
    size_t pos = 0;
    if (!match_keyword_at(sql, &pos, "update") || !parse_identifier_at(sql, &pos, tab_name) ||
        !match_keyword_at(sql, &pos, "set")) {
        return false;
    }
    if (!sm_manager->db_.is_table(*tab_name)) {
        return false;
    }

    size_t where_pos = find_keyword_outside_quotes(sql, "where", pos);
    if (where_pos == std::string::npos) {
        return false;
    }

    std::string set_text = trim_sql(sql.substr(pos, where_pos - pos));
    std::string where_text = trim_sql(sql.substr(where_pos + 5));
    if (!where_text.empty() && where_text.back() == ';') {
        where_text.pop_back();
        where_text = trim_sql(where_text);
    }
    if (set_text.empty() || where_text.empty()) {
        return false;
    }

    set_clauses->clear();
    for (const auto &part : split_char_outside_quotes(set_text, ',')) {
        if (part.empty()) {
            return false;
        }
        SetClause set_clause;
        if (!parse_update_set_clause(part, *tab_name, &set_clause)) {
            return false;
        }
        set_clauses->push_back(std::move(set_clause));
    }

    conds->clear();
    for (const auto &part : split_keyword_outside_quotes(where_text, "and")) {
        if (part.empty()) {
            return false;
        }
        Condition cond;
        if (!parse_condition_clause(part, *tab_name, &cond)) {
            return false;
        }
        conds->push_back(std::move(cond));
    }
    return true;
}

bool parse_fast_delete_statement(const std::string &sql, std::string *tab_name, std::vector<Condition> *conds) {
    size_t pos = 0;
    if (!match_keyword_at(sql, &pos, "delete") || !match_keyword_at(sql, &pos, "from") ||
        !parse_identifier_at(sql, &pos, tab_name)) {
        return false;
    }
    if (!sm_manager->db_.is_table(*tab_name)) {
        return false;
    }
    if (!match_keyword_at(sql, &pos, "where")) {
        return false;
    }
    std::string where_text = trim_sql(sql.substr(pos));
    if (!where_text.empty() && where_text.back() == ';') {
        where_text.pop_back();
        where_text = trim_sql(where_text);
    }
    if (where_text.empty()) {
        return false;
    }

    conds->clear();
    for (const auto &part : split_keyword_outside_quotes(where_text, "and")) {
        if (part.empty()) {
            return false;
        }
        Condition cond;
        if (!parse_condition_clause(part, *tab_name, &cond)) {
            return false;
        }
        conds->push_back(std::move(cond));
    }
    return true;
}

std::string default_agg_name(ast::AggType type) {
    switch (type) {
        case ast::AGG_COUNT:
            return "count";
        case ast::AGG_MAX:
            return "max";
        case ast::AGG_MIN:
            return "min";
        case ast::AGG_SUM:
            return "sum";
        case ast::AGG_AVG:
            return "avg";
        default:
            return "agg";
    }
}

bool parse_optional_alias(const std::string &text, std::string *alias) {
    std::string rest = trim_sql(text);
    alias->clear();
    if (rest.empty()) {
        return true;
    }
    size_t pos = 0;
    if (match_keyword_at(rest, &pos, "as")) {
        std::string parsed;
        if (!parse_identifier_at(rest, &pos, &parsed)) {
            return false;
        }
        while (pos < rest.size() && std::isspace(static_cast<unsigned char>(rest[pos]))) {
            pos++;
        }
        if (pos != rest.size()) {
            return false;
        }
        *alias = std::move(parsed);
        return true;
    }
    std::string parsed;
    if (!parse_identifier_at(rest, &pos, &parsed)) {
        return false;
    }
    while (pos < rest.size() && std::isspace(static_cast<unsigned char>(rest[pos]))) {
        pos++;
    }
    if (pos != rest.size()) {
        return false;
    }
    *alias = std::move(parsed);
    return true;
}

bool parse_aggregate_select_item(const std::string &text, const std::string &tab_name,
                                 std::shared_ptr<ast::SelectItem> *item, TabCol *output_col) {
    std::string part = trim_sql(text);
    size_t open = find_operator_outside_quotes(part, '(');
    if (open == std::string::npos || part.empty() || part.back() == '(') {
        return false;
    }
    size_t close = std::string::npos;
    int depth = 0;
    bool in_quote = false;
    for (size_t i = open; i < part.size(); ++i) {
        char ch = part[i];
        if (ch == '\'') {
            if (in_quote && i + 1 < part.size() && part[i + 1] == '\'') {
                ++i;
            } else {
                in_quote = !in_quote;
            }
            continue;
        }
        if (in_quote) {
            continue;
        }
        if (ch == '(') {
            depth++;
        } else if (ch == ')') {
            depth--;
            if (depth == 0) {
                close = i;
                break;
            }
        }
    }
    if (close == std::string::npos) {
        return false;
    }

    std::string func = lower_sql(trim_sql(part.substr(0, open)));
    ast::AggType agg_type = ast::AGG_NONE;
    if (func == "count") {
        agg_type = ast::AGG_COUNT;
    } else if (func == "max") {
        agg_type = ast::AGG_MAX;
    } else if (func == "min") {
        agg_type = ast::AGG_MIN;
    } else if (func == "sum") {
        agg_type = ast::AGG_SUM;
    } else if (func == "avg") {
        agg_type = ast::AGG_AVG;
    } else {
        return false;
    }

    std::string arg = trim_sql(part.substr(open + 1, close - open - 1));
    bool is_star = arg == "*";
    std::shared_ptr<ast::Col> col;
    if (is_star) {
        if (agg_type != ast::AGG_COUNT) {
            return false;
        }
    } else {
        TabCol tab_col;
        if (!parse_column_token(arg, tab_name, &tab_col)) {
            return false;
        }
        col = std::make_shared<ast::Col>(tab_col.tab_name, tab_col.col_name);
    }

    std::string alias;
    if (!parse_optional_alias(part.substr(close + 1), &alias)) {
        return false;
    }
    std::string name = alias.empty() ? default_agg_name(agg_type) : alias;
    *item = std::make_shared<ast::SelectItem>(std::make_shared<ast::AggExpr>(agg_type, std::move(col), is_star),
                                             alias);
    *output_col = {"", name};
    return true;
}

bool parse_order_by_clause(const std::string &text, const std::string &tab_name,
                           std::vector<OrderByPlan> *order_bys) {
    order_bys->clear();
    for (const auto &part : split_char_outside_quotes(text, ',')) {
        if (part.empty()) {
            return false;
        }
        std::istringstream iss(part);
        std::string col_text;
        if (!(iss >> col_text)) {
            return false;
        }
        TabCol col;
        if (!parse_column_token(col_text, tab_name, &col)) {
            return false;
        }
        bool is_desc = false;
        std::string dir;
        if (iss >> dir) {
            dir = lower_sql(dir);
            if (dir == "desc") {
                is_desc = true;
            } else if (dir == "asc") {
                is_desc = false;
            } else {
                return false;
            }
        }
        std::string extra;
        if (iss >> extra) {
            return false;
        }
        order_bys->push_back({col, is_desc});
    }
    return true;
}

bool index_order_satisfies(const std::string &tab_name, const std::vector<std::string> &index_col_names,
                           const std::vector<Condition> &conds, const std::vector<OrderByPlan> &order_bys) {
    if (order_bys.size() != 1) {
        return false;
    }
    const auto &order_col = order_bys.front().col;
    if (order_col.tab_name != tab_name) {
        return false;
    }
    auto order_pos = std::find(index_col_names.begin(), index_col_names.end(), order_col.col_name);
    if (order_pos == index_col_names.end()) {
        return false;
    }
    for (auto it = index_col_names.begin(); it != order_pos; ++it) {
        bool has_eq = std::any_of(conds.begin(), conds.end(), [&](const Condition &cond) {
            return cond.is_rhs_val && cond.op == OP_EQ && cond.lhs_col.tab_name == tab_name &&
                   cond.lhs_col.col_name == *it;
        });
        if (!has_eq) {
            return false;
        }
    }
    return true;
}

bool index_all_equal_satisfies(const std::string &tab_name, const std::vector<std::string> &index_col_names,
                               const std::vector<Condition> &conds) {
    if (index_col_names.empty()) {
        return false;
    }
    return std::all_of(index_col_names.begin(), index_col_names.end(), [&](const std::string &col_name) {
        return std::any_of(conds.begin(), conds.end(), [&](const Condition &cond) {
            return cond.is_rhs_val && cond.op == OP_EQ && cond.lhs_col.tab_name == tab_name &&
                   cond.lhs_col.col_name == col_name;
        });
    });
}

bool parse_fast_select_statement(const std::string &sql, FastSelectShape *shape) {
    size_t pos = 0;
    if (!match_keyword_at(sql, &pos, "select")) {
        return false;
    }
    size_t from_pos = find_keyword_outside_quotes(sql, "from", pos);
    if (from_pos == std::string::npos) {
        return false;
    }
    std::string select_text = trim_sql(sql.substr(pos, from_pos - pos));
    if (select_text.empty()) {
        return false;
    }

    pos = from_pos + 4;
    if (!parse_identifier_at(sql, &pos, &shape->tab_name) || !sm_manager->db_.is_table(shape->tab_name)) {
        return false;
    }

    std::string tail = trim_sql(sql.substr(pos));
    if (!tail.empty() && tail.back() == ';') {
        tail.pop_back();
        tail = trim_sql(tail);
    }

    std::string where_text;
    std::string order_text;
    if (!tail.empty()) {
        if (find_keyword_outside_quotes(tail, "group") != std::string::npos ||
            find_keyword_outside_quotes(tail, "having") != std::string::npos) {
            return false;
        }
        size_t where_pos = find_keyword_outside_quotes(tail, "where");
        size_t order_pos = find_keyword_outside_quotes(tail, "order");
        size_t limit_pos = find_keyword_outside_quotes(tail, "limit");
        size_t first_clause = std::min({where_pos == std::string::npos ? tail.size() : where_pos,
                                        order_pos == std::string::npos ? tail.size() : order_pos,
                                        limit_pos == std::string::npos ? tail.size() : limit_pos});
        if (!trim_sql(tail.substr(0, first_clause)).empty()) {
            return false;
        }
        if (where_pos != std::string::npos) {
            size_t where_after = where_pos;
            if (!match_keyword_at(tail, &where_after, "where")) {
                return false;
            }
            size_t where_end = std::min(order_pos == std::string::npos ? tail.size() : order_pos,
                                        limit_pos == std::string::npos ? tail.size() : limit_pos);
            if (where_end < where_after) {
                return false;
            }
            where_text = trim_sql(tail.substr(where_after, where_end - where_after));
        }
        if (order_pos != std::string::npos) {
            size_t order_after = order_pos;
            if (!match_keyword_at(tail, &order_after, "order") || !match_keyword_at(tail, &order_after, "by")) {
                return false;
            }
            size_t order_end = limit_pos == std::string::npos ? tail.size() : limit_pos;
            if (order_end < order_after) {
                return false;
            }
            order_text = trim_sql(tail.substr(order_after, order_end - order_after));
        }
        if (limit_pos != std::string::npos) {
            size_t limit_after = limit_pos;
            if (!match_keyword_at(tail, &limit_after, "limit") ||
                !parse_nonnegative_int_token(tail.substr(limit_after), &shape->limit)) {
                return false;
            }
        }
    }

    auto &tab = sm_manager->db_.get_table(shape->tab_name);
    shape->sel_cols.clear();
    shape->agg_items.clear();
    shape->output_cols.clear();
    shape->order_bys.clear();
    shape->conds.clear();
    shape->is_aggregate = false;
    if (select_text == "*") {
        shape->sel_cols.reserve(tab.cols.size());
        for (const auto &col : tab.cols) {
            shape->sel_cols.push_back({shape->tab_name, col.name});
        }
    } else {
        bool saw_agg = false;
        bool saw_plain_col = false;
        for (const auto &part : split_char_outside_quotes(select_text, ',')) {
            if (part.empty()) {
                return false;
            }
            if (part.find('(') != std::string::npos || part.find(')') != std::string::npos) {
                std::shared_ptr<ast::SelectItem> item;
                TabCol output_col;
                if (!parse_aggregate_select_item(part, shape->tab_name, &item, &output_col)) {
                    return false;
                }
                saw_agg = true;
                shape->agg_items.push_back(std::move(item));
                shape->output_cols.push_back(std::move(output_col));
            } else {
                TabCol col;
                if (!parse_column_token(part, shape->tab_name, &col)) {
                    return false;
                }
                saw_plain_col = true;
                shape->sel_cols.push_back(col);
            }
        }
        if (saw_agg && saw_plain_col) {
            return false;
        }
        shape->is_aggregate = saw_agg;
    }

    if (!order_text.empty()) {
        if (shape->is_aggregate) {
            return false;
        }
        if (!parse_order_by_clause(order_text, shape->tab_name, &shape->order_bys)) {
            return false;
        }
    }

    if (!where_text.empty()) {
        for (const auto &part : split_keyword_outside_quotes(where_text, "and")) {
            if (part.empty()) {
                return false;
            }
            Condition cond;
            if (!parse_condition_clause(part, shape->tab_name, &cond)) {
                return false;
            }
            shape->conds.push_back(std::move(cond));
        }
    }
    if (!shape->is_aggregate) {
        shape->output_cols = shape->sel_cols;
    }
    return true;
}

bool parse_fast_join_select_statement(const std::string &sql, FastJoinSelectShape *shape) {
    size_t pos = 0;
    if (!match_keyword_at(sql, &pos, "select")) {
        return false;
    }
    size_t from_pos = find_keyword_outside_quotes(sql, "from", pos);
    if (from_pos == std::string::npos) {
        return false;
    }
    std::string select_text = trim_sql(sql.substr(pos, from_pos - pos));
    if (select_text.empty() || select_text.find('(') != std::string::npos || select_text.find(')') != std::string::npos) {
        return false;
    }

    pos = from_pos + 4;
    std::string from_tail = trim_sql(sql.substr(pos));
    if (!from_tail.empty() && from_tail.back() == ';') {
        from_tail.pop_back();
        from_tail = trim_sql(from_tail);
    }
    if (find_keyword_outside_quotes(from_tail, "group") != std::string::npos ||
        find_keyword_outside_quotes(from_tail, "having") != std::string::npos ||
        find_keyword_outside_quotes(from_tail, "order") != std::string::npos ||
        find_keyword_outside_quotes(from_tail, "limit") != std::string::npos) {
        return false;
    }

    size_t where_pos = find_keyword_outside_quotes(from_tail, "where");
    if (where_pos == std::string::npos) {
        return false;
    }
    std::string table_text = trim_sql(from_tail.substr(0, where_pos));
    std::string where_text = trim_sql(from_tail.substr(where_pos + 5));
    if (table_text.empty() || where_text.empty()) {
        return false;
    }

    shape->tab_names.clear();
    for (const auto &part : split_char_outside_quotes(table_text, ',')) {
        if (part.empty()) {
            return false;
        }
        size_t tab_pos = 0;
        std::string tab_name;
        if (!parse_identifier_at(part, &tab_pos, &tab_name) || !sm_manager->db_.is_table(tab_name)) {
            return false;
        }
        while (tab_pos < part.size() && std::isspace(static_cast<unsigned char>(part[tab_pos]))) {
            tab_pos++;
        }
        if (tab_pos != part.size()) {
            return false;
        }
        shape->tab_names.push_back(std::move(tab_name));
    }
    if (shape->tab_names.size() != 2 || shape->tab_names[0] == shape->tab_names[1]) {
        return false;
    }

    shape->sel_cols.clear();
    if (select_text == "*") {
        for (const auto &tab_name : shape->tab_names) {
            auto &tab = sm_manager->db_.get_table(tab_name);
            for (const auto &col : tab.cols) {
                shape->sel_cols.push_back({tab_name, col.name});
            }
        }
    } else {
        for (const auto &part : split_char_outside_quotes(select_text, ',')) {
            if (part.empty()) {
                return false;
            }
            TabCol col;
            if (!parse_column_token_multi(part, shape->tab_names, &col)) {
                return false;
            }
            shape->sel_cols.push_back(std::move(col));
        }
    }

    std::vector<Condition> all_conds;
    for (const auto &part : split_keyword_outside_quotes(where_text, "and")) {
        if (part.empty()) {
            return false;
        }
        Condition cond;
        if (!parse_condition_clause_multi(part, shape->tab_names, &cond)) {
            return false;
        }
        all_conds.push_back(std::move(cond));
    }
    infer_equal_value_conds(&all_conds);

    shape->left_conds.clear();
    shape->right_conds.clear();
    shape->join_conds.clear();
    for (auto &cond : all_conds) {
        if (cond.is_rhs_val || cond.lhs_col.tab_name == cond.rhs_col.tab_name) {
            if (cond.lhs_col.tab_name == shape->tab_names[0]) {
                shape->left_conds.push_back(std::move(cond));
            } else if (cond.lhs_col.tab_name == shape->tab_names[1]) {
                shape->right_conds.push_back(std::move(cond));
            } else {
                return false;
            }
            continue;
        }
        shape->join_conds.push_back(std::move(cond));
    }

    if (shape->join_conds.empty()) {
        return false;
    }
    shape->output_cols = shape->sel_cols;
    return true;
}

std::unique_ptr<AbstractExecutor> build_fast_scan_executor(const std::string &tab_name,
                                                           const std::vector<Condition> &conds,
                                                           const std::vector<OrderByPlan> &order_bys, int limit,
                                                           Context *context, bool *scan_satisfies_order) {
    std::vector<std::string> index_col_names;
    bool index_exist = choose_index_cols_for_conds(tab_name, conds, &index_col_names);
    *scan_satisfies_order = false;
    if (index_exist) {
        bool ordered_index = index_order_satisfies(tab_name, index_col_names, conds, order_bys);
        if (ordered_index) {
            *scan_satisfies_order = true;
            return std::make_unique<IndexScanExecutor>(sm_manager.get(), tab_name, conds, index_col_names, order_bys,
                                                       limit, context);
        }
        if (index_all_equal_satisfies(tab_name, index_col_names, conds)) {
            return std::make_unique<IndexScanExecutor>(sm_manager.get(), tab_name, conds, index_col_names, context);
        }
    }

    std::vector<Rid> cached_rids;
    if (lookup_equality_rid_cache(tab_name, conds, &cached_rids)) {
        return std::make_unique<CachedRidScanExecutor>(tab_name, conds, std::move(cached_rids), context);
    }
    if (index_exist) {
        return std::make_unique<IndexScanExecutor>(sm_manager.get(), tab_name, conds, index_col_names, context);
    }
    return std::make_unique<SeqScanExecutor>(sm_manager.get(), tab_name, conds, context);
}

bool try_handle_fast_insert_statement(const std::string &sql, int fd, char *data_send, int *offset,
                                      Transaction **current_txn, txn_id_t *txn_id,
                                      IsolationLevel session_isolation, bool *write_failed,
                                      std::chrono::steady_clock::time_point statement_start) {
    std::string tab_name;
    std::vector<Value> values;
    try {
        if (!parse_fast_insert_statement(sql, &tab_name, &values)) {
            return false;
        }

        Context context_obj(lock_manager.get(), log_manager.get(), nullptr, data_send, offset, txn_manager.get(),
                            nullptr);
        Context *context = &context_obj;
        SetTransactionCached(current_txn, txn_id, context, session_isolation);

        try {
            InsertExecutor executor(sm_manager.get(), tab_name, std::move(values), context);
            executor.Next();
            append_current_record_to_equality_caches(tab_name, executor.rid(), context);
            *offset = 0;
            data_send[0] = '\0';
            *write_failed = write(fd, data_send, 1) == -1;
            if (context->txn_ != nullptr && context->txn_->get_txn_mode() == false &&
                context->txn_->get_state() != TransactionState::ABORTED) {
                txn_manager->commit(context->txn_, context->log_mgr_);
            }
        } catch (TransactionAbortException &e) {
            std::string str = "abort\n";
            memcpy(data_send, str.c_str(), str.length());
            data_send[str.length()] = '\0';
            *offset = str.length();
            txn_manager->abort(context->txn_, log_manager.get());
            if (enable_output_file.load()) {
                std::fstream outfile("output.txt", std::ios::out | std::ios::app);
                outfile << str;
            }
            *write_failed = write(fd, data_send, *offset + 1) == -1;
        } catch (RMDBError &e) {
            bool abort_explicit_txn =
                context->txn_ != nullptr && context->txn_->get_txn_mode() &&
                context->txn_->get_state() != TransactionState::ABORTED &&
                context->txn_->get_state() != TransactionState::COMMITTED;
            if (abort_explicit_txn) {
                txn_manager->abort(context->txn_, log_manager.get());
            }
            if (abort_explicit_txn) {
                std::string str = "abort\n";
                memcpy(data_send, str.c_str(), str.length());
                data_send[str.length()] = '\0';
                *offset = str.length();
            } else {
                memcpy(data_send, e.what(), e.get_msg_len());
                data_send[e.get_msg_len()] = '\n';
                data_send[e.get_msg_len() + 1] = '\0';
                *offset = e.get_msg_len() + 1;
            }
            if (enable_output_file.load()) {
                std::fstream outfile("output.txt", std::ios::out | std::ios::app);
                outfile << (abort_explicit_txn ? "abort\n" : "failure\n");
            }
            *write_failed = write(fd, data_send, *offset + 1) == -1;
        }

        finish_slow_query_log(sql, statement_start, fd, *txn_id);
        return true;
    } catch (RMDBError &e) {
        memcpy(data_send, e.what(), e.get_msg_len());
        data_send[e.get_msg_len()] = '\n';
        data_send[e.get_msg_len() + 1] = '\0';
        *offset = e.get_msg_len() + 1;
        *write_failed = write(fd, data_send, *offset + 1) == -1;
        return true;
    }
}

bool try_handle_fast_select_statement(const std::string &sql, int fd, char *data_send, int *offset,
                                      Transaction **current_txn, txn_id_t *txn_id,
                                      IsolationLevel session_isolation, bool *write_failed,
                                      std::chrono::steady_clock::time_point statement_start) {
    FastSelectShape shape;
    try {
        if (!parse_fast_select_statement(sql, &shape)) {
            return false;
        }

        Context context_obj(lock_manager.get(), log_manager.get(), nullptr, data_send, offset, txn_manager.get(),
                            nullptr);
        Context *context = &context_obj;
        SetTransactionCached(current_txn, txn_id, context, session_isolation);

        try {
            bool scan_satisfies_order = false;
            std::unique_ptr<AbstractExecutor> root;
            if (shape.is_aggregate) {
                if (!fast_emit_index_edge_aggregate(shape, context)) {
                    std::unique_ptr<AbstractExecutor> scan = build_fast_scan_executor(
                        shape.tab_name, shape.conds, shape.order_bys, shape.limit, context, &scan_satisfies_order);
                    if (!fast_emit_simple_aggregate(std::move(scan), shape.agg_items, shape.output_cols, shape.limit,
                                                    context)) {
                        scan = build_fast_scan_executor(shape.tab_name, shape.conds, shape.order_bys, shape.limit,
                                                        context, &scan_satisfies_order);
                        root = std::make_unique<AggregateExecutor>(
                            std::move(scan), shape.agg_items, std::vector<TabCol>(),
                            std::vector<std::shared_ptr<ast::BinaryExpr>>(), std::vector<OrderByPlan>(),
                            shape.output_cols, shape.limit);
                        fast_select_from(std::move(root), shape.output_cols, context);
                    }
                }
            } else {
                std::unique_ptr<AbstractExecutor> scan = build_fast_scan_executor(
                    shape.tab_name, shape.conds, shape.order_bys, shape.limit, context, &scan_satisfies_order);
                if ((!shape.order_bys.empty() && !scan_satisfies_order) || (shape.limit >= 0 && !scan_satisfies_order)) {
                    auto sorted = std::make_unique<SortExecutor>(std::move(scan), shape.order_bys, shape.limit);
                    root = std::make_unique<ProjectionExecutor>(std::move(sorted), shape.sel_cols);
                } else {
                    root = std::make_unique<ProjectionExecutor>(std::move(scan), shape.sel_cols);
                }
                fast_select_from(std::move(root), shape.output_cols, context);
            }

            *write_failed = write(fd, data_send, *offset + 1) == -1;
            if (context->txn_ != nullptr && context->txn_->get_txn_mode() == false &&
                context->txn_->get_state() != TransactionState::ABORTED) {
                txn_manager->commit(context->txn_, context->log_mgr_);
            }
        } catch (TransactionAbortException &e) {
            std::string str = "abort\n";
            memcpy(data_send, str.c_str(), str.length());
            data_send[str.length()] = '\0';
            *offset = str.length();
            txn_manager->abort(context->txn_, log_manager.get());
            if (enable_output_file.load()) {
                std::fstream outfile("output.txt", std::ios::out | std::ios::app);
                outfile << str;
            }
            *write_failed = write(fd, data_send, *offset + 1) == -1;
        } catch (RMDBError &e) {
            bool abort_explicit_txn =
                context->txn_ != nullptr && context->txn_->get_txn_mode() &&
                context->txn_->get_state() != TransactionState::ABORTED &&
                context->txn_->get_state() != TransactionState::COMMITTED;
            if (abort_explicit_txn) {
                txn_manager->abort(context->txn_, log_manager.get());
            }
            if (abort_explicit_txn) {
                std::string str = "abort\n";
                memcpy(data_send, str.c_str(), str.length());
                data_send[str.length()] = '\0';
                *offset = str.length();
            } else {
                memcpy(data_send, e.what(), e.get_msg_len());
                data_send[e.get_msg_len()] = '\n';
                data_send[e.get_msg_len() + 1] = '\0';
                *offset = e.get_msg_len() + 1;
            }
            if (enable_output_file.load()) {
                std::fstream outfile("output.txt", std::ios::out | std::ios::app);
                outfile << (abort_explicit_txn ? "abort\n" : "failure\n");
            }
            *write_failed = write(fd, data_send, *offset + 1) == -1;
        }

        finish_slow_query_log(sql, statement_start, fd, *txn_id);
        return true;
    } catch (RMDBError &e) {
        memcpy(data_send, e.what(), e.get_msg_len());
        data_send[e.get_msg_len()] = '\n';
        data_send[e.get_msg_len() + 1] = '\0';
        *offset = e.get_msg_len() + 1;
        *write_failed = write(fd, data_send, *offset + 1) == -1;
        return true;
    }
}

bool try_handle_fast_join_select_statement(const std::string &sql, int fd, char *data_send, int *offset,
                                           Transaction **current_txn, txn_id_t *txn_id,
                                           IsolationLevel session_isolation, bool *write_failed,
                                           std::chrono::steady_clock::time_point statement_start) {
    FastJoinSelectShape shape;
    try {
        if (!parse_fast_join_select_statement(sql, &shape)) {
            return false;
        }

        Context context_obj(lock_manager.get(), log_manager.get(), nullptr, data_send, offset, txn_manager.get(),
                            nullptr);
        Context *context = &context_obj;
        SetTransactionCached(current_txn, txn_id, context, session_isolation);

        try {
            bool left_ordered = false;
            bool right_ordered = false;
            auto left = build_fast_scan_executor(shape.tab_names[0], shape.left_conds, std::vector<OrderByPlan>(), -1,
                                                 context, &left_ordered);
            auto right = build_fast_scan_executor(shape.tab_names[1], shape.right_conds, std::vector<OrderByPlan>(), -1,
                                                  context, &right_ordered);
            auto join = std::make_unique<NestedLoopJoinExecutor>(std::move(left), std::move(right), shape.join_conds);
            auto root = std::make_unique<ProjectionExecutor>(std::move(join), shape.sel_cols);
            fast_select_from(std::move(root), shape.output_cols, context);

            *write_failed = write(fd, data_send, *offset + 1) == -1;
            if (context->txn_ != nullptr && context->txn_->get_txn_mode() == false &&
                context->txn_->get_state() != TransactionState::ABORTED) {
                txn_manager->commit(context->txn_, context->log_mgr_);
            }
        } catch (TransactionAbortException &e) {
            std::string str = "abort\n";
            memcpy(data_send, str.c_str(), str.length());
            data_send[str.length()] = '\0';
            *offset = str.length();
            txn_manager->abort(context->txn_, log_manager.get());
            if (enable_output_file.load()) {
                std::fstream outfile("output.txt", std::ios::out | std::ios::app);
                outfile << str;
            }
            *write_failed = write(fd, data_send, *offset + 1) == -1;
        } catch (RMDBError &e) {
            bool abort_explicit_txn =
                context->txn_ != nullptr && context->txn_->get_txn_mode() &&
                context->txn_->get_state() != TransactionState::ABORTED &&
                context->txn_->get_state() != TransactionState::COMMITTED;
            if (abort_explicit_txn) {
                txn_manager->abort(context->txn_, log_manager.get());
            }
            if (abort_explicit_txn) {
                std::string str = "abort\n";
                memcpy(data_send, str.c_str(), str.length());
                data_send[str.length()] = '\0';
                *offset = str.length();
            } else {
                memcpy(data_send, e.what(), e.get_msg_len());
                data_send[e.get_msg_len()] = '\n';
                data_send[e.get_msg_len() + 1] = '\0';
                *offset = e.get_msg_len() + 1;
            }
            if (enable_output_file.load()) {
                std::fstream outfile("output.txt", std::ios::out | std::ios::app);
                outfile << (abort_explicit_txn ? "abort\n" : "failure\n");
            }
            *write_failed = write(fd, data_send, *offset + 1) == -1;
        }

        finish_slow_query_log(sql, statement_start, fd, *txn_id);
        return true;
    } catch (RMDBError &e) {
        memcpy(data_send, e.what(), e.get_msg_len());
        data_send[e.get_msg_len()] = '\n';
        data_send[e.get_msg_len() + 1] = '\0';
        *offset = e.get_msg_len() + 1;
        *write_failed = write(fd, data_send, *offset + 1) == -1;
        return true;
    }
}

bool try_handle_fast_delete_statement(const std::string &sql, int fd, char *data_send, int *offset,
                                      Transaction **current_txn, txn_id_t *txn_id,
                                      IsolationLevel session_isolation, bool *write_failed,
                                      std::chrono::steady_clock::time_point statement_start) {
    std::string tab_name;
    std::vector<Condition> conds;
    try {
        if (!parse_fast_delete_statement(sql, &tab_name, &conds)) {
            return false;
        }

        Context context_obj(lock_manager.get(), log_manager.get(), nullptr, data_send, offset, txn_manager.get(),
                            nullptr);
        Context *context = &context_obj;
        SetTransactionCached(current_txn, txn_id, context, session_isolation);

        try {
            bool scan_satisfies_order = false;
            std::unique_ptr<AbstractExecutor> scan = build_fast_scan_executor(
                tab_name, conds, std::vector<OrderByPlan>(), -1, context, &scan_satisfies_order);

            std::vector<Rid> rids;
            bool old_record_select = context->record_select_;
            context->record_select_ = false;
            for (scan->beginTuple(); !scan->is_end(); scan->nextTuple()) {
                rids.push_back(scan->rid());
            }
            context->record_select_ = old_record_select;

            DeleteExecutor executor(sm_manager.get(), tab_name, conds, std::move(rids), context);
            executor.Next();

            *offset = 0;
            data_send[0] = '\0';
            *write_failed = write(fd, data_send, 1) == -1;
            if (context->txn_ != nullptr && context->txn_->get_txn_mode() == false &&
                context->txn_->get_state() != TransactionState::ABORTED) {
                txn_manager->commit(context->txn_, context->log_mgr_);
            }
        } catch (TransactionAbortException &e) {
            std::string str = "abort\n";
            memcpy(data_send, str.c_str(), str.length());
            data_send[str.length()] = '\0';
            *offset = str.length();
            txn_manager->abort(context->txn_, log_manager.get());
            if (enable_output_file.load()) {
                std::fstream outfile("output.txt", std::ios::out | std::ios::app);
                outfile << str;
            }
            *write_failed = write(fd, data_send, *offset + 1) == -1;
        } catch (RMDBError &e) {
            bool abort_explicit_txn =
                context->txn_ != nullptr && context->txn_->get_txn_mode() &&
                context->txn_->get_state() != TransactionState::ABORTED &&
                context->txn_->get_state() != TransactionState::COMMITTED;
            if (abort_explicit_txn) {
                txn_manager->abort(context->txn_, log_manager.get());
            }
            if (abort_explicit_txn) {
                std::string str = "abort\n";
                memcpy(data_send, str.c_str(), str.length());
                data_send[str.length()] = '\0';
                *offset = str.length();
            } else {
                memcpy(data_send, e.what(), e.get_msg_len());
                data_send[e.get_msg_len()] = '\n';
                data_send[e.get_msg_len() + 1] = '\0';
                *offset = e.get_msg_len() + 1;
            }
            if (enable_output_file.load()) {
                std::fstream outfile("output.txt", std::ios::out | std::ios::app);
                outfile << (abort_explicit_txn ? "abort\n" : "failure\n");
            }
            *write_failed = write(fd, data_send, *offset + 1) == -1;
        }

        finish_slow_query_log(sql, statement_start, fd, *txn_id);
        return true;
    } catch (RMDBError &e) {
        memcpy(data_send, e.what(), e.get_msg_len());
        data_send[e.get_msg_len()] = '\n';
        data_send[e.get_msg_len() + 1] = '\0';
        *offset = e.get_msg_len() + 1;
        *write_failed = write(fd, data_send, *offset + 1) == -1;
        return true;
    }
}

bool try_handle_fast_update_statement(const std::string &sql, int fd, char *data_send, int *offset,
                                      Transaction **current_txn, txn_id_t *txn_id,
                                      IsolationLevel session_isolation, bool *write_failed,
                                      std::chrono::steady_clock::time_point statement_start) {
    std::string tab_name;
    std::vector<SetClause> set_clauses;
    std::vector<Condition> conds;
    try {
        if (!parse_fast_update_statement(sql, &tab_name, &set_clauses, &conds)) {
            return false;
        }

        Context context_obj(lock_manager.get(), log_manager.get(), nullptr, data_send, offset, txn_manager.get(),
                            nullptr);
        Context *context = &context_obj;
        SetTransactionCached(current_txn, txn_id, context, session_isolation);

        try {
            bool scan_satisfies_order = false;
            std::unique_ptr<AbstractExecutor> scan = build_fast_scan_executor(
                tab_name, conds, std::vector<OrderByPlan>(), -1, context, &scan_satisfies_order);

            std::vector<Rid> rids;
            bool old_record_select = context->record_select_;
            context->record_select_ = false;
            for (scan->beginTuple(); !scan->is_end(); scan->nextTuple()) {
                rids.push_back(scan->rid());
            }
            context->record_select_ = old_record_select;

            auto rids_for_cache = rids;
            std::vector<std::string> touched_cols;
            touched_cols.reserve(set_clauses.size());
            for (const auto &set_clause : set_clauses) {
                if (std::find(touched_cols.begin(), touched_cols.end(), set_clause.lhs.col_name) ==
                    touched_cols.end()) {
                    touched_cols.push_back(set_clause.lhs.col_name);
                }
            }
            UpdateExecutor executor(sm_manager.get(), tab_name, std::move(set_clauses), conds, std::move(rids),
                                    context);
            executor.Next();
            for (const auto &rid : rids_for_cache) {
                append_current_record_to_equality_caches(tab_name, rid, context, &touched_cols);
            }

            *offset = 0;
            data_send[0] = '\0';
            *write_failed = write(fd, data_send, 1) == -1;
            if (context->txn_ != nullptr && context->txn_->get_txn_mode() == false &&
                context->txn_->get_state() != TransactionState::ABORTED) {
                txn_manager->commit(context->txn_, context->log_mgr_);
            }
        } catch (TransactionAbortException &e) {
            std::string str = "abort\n";
            memcpy(data_send, str.c_str(), str.length());
            data_send[str.length()] = '\0';
            *offset = str.length();
            txn_manager->abort(context->txn_, log_manager.get());
            if (enable_output_file.load()) {
                std::fstream outfile("output.txt", std::ios::out | std::ios::app);
                outfile << str;
            }
            *write_failed = write(fd, data_send, *offset + 1) == -1;
        } catch (RMDBError &e) {
            bool abort_explicit_txn =
                context->txn_ != nullptr && context->txn_->get_txn_mode() &&
                context->txn_->get_state() != TransactionState::ABORTED &&
                context->txn_->get_state() != TransactionState::COMMITTED;
            if (abort_explicit_txn) {
                txn_manager->abort(context->txn_, log_manager.get());
            }
            if (abort_explicit_txn) {
                std::string str = "abort\n";
                memcpy(data_send, str.c_str(), str.length());
                data_send[str.length()] = '\0';
                *offset = str.length();
            } else {
                memcpy(data_send, e.what(), e.get_msg_len());
                data_send[e.get_msg_len()] = '\n';
                data_send[e.get_msg_len() + 1] = '\0';
                *offset = e.get_msg_len() + 1;
            }
            if (enable_output_file.load()) {
                std::fstream outfile("output.txt", std::ios::out | std::ios::app);
                outfile << (abort_explicit_txn ? "abort\n" : "failure\n");
            }
            *write_failed = write(fd, data_send, *offset + 1) == -1;
        }

        finish_slow_query_log(sql, statement_start, fd, *txn_id);
        return true;
    } catch (RMDBError &e) {
        memcpy(data_send, e.what(), e.get_msg_len());
        data_send[e.get_msg_len()] = '\n';
        data_send[e.get_msg_len() + 1] = '\0';
        *offset = e.get_msg_len() + 1;
        *write_failed = write(fd, data_send, *offset + 1) == -1;
        return true;
    }
}

}  // namespace

static jmp_buf jmpbuf;
void sigint_handler(int signo) {
    should_exit = true;
    log_manager->flush_log_to_disk();
    std::cout << "The Server receive Crtl+C, will been closed\n";
    longjmp(jmpbuf, 1);
}

// 判断当前正在执行的是显式事务还是单条SQL语句的事务，并更新事务ID
void SetTransaction(txn_id_t *txn_id, Context *context, IsolationLevel session_isolation) {
    context->txn_ = txn_manager->get_transaction(*txn_id);
    if (context->txn_ != nullptr && (context->txn_->get_state() == TransactionState::COMMITTED ||
                                     context->txn_->get_state() == TransactionState::ABORTED)) {
        txn_manager->destroy_transaction(context->txn_);
        context->txn_ = nullptr;
        *txn_id = INVALID_TXN_ID;
    }
    if (context->txn_ == nullptr) {
        context->txn_ = txn_manager->begin(nullptr, context->log_mgr_, session_isolation);
        if (context->txn_ != nullptr) {
            *txn_id = context->txn_->get_transaction_id();
            context->txn_->set_txn_mode(false);
        }
    }
}

void SetTransactionCached(Transaction **current_txn, txn_id_t *txn_id, Context *context,
                          IsolationLevel session_isolation) {
    Transaction *txn = current_txn == nullptr ? nullptr : *current_txn;
    if (txn == nullptr && *txn_id != INVALID_TXN_ID) {
        txn = txn_manager->get_transaction(*txn_id);
    }
    if (txn != nullptr && (txn->get_state() == TransactionState::COMMITTED ||
                           txn->get_state() == TransactionState::ABORTED)) {
        txn_manager->destroy_transaction(txn);
        txn = nullptr;
        *txn_id = INVALID_TXN_ID;
    }
    if (txn == nullptr) {
        txn = txn_manager->begin(nullptr, context->log_mgr_, session_isolation);
        if (txn != nullptr) {
            *txn_id = txn->get_transaction_id();
            txn->set_txn_mode(false);
        }
    }
    if (current_txn != nullptr) {
        *current_txn = txn;
    }
    context->txn_ = txn;
}

namespace {

struct WireSession {
    txn_id_t txn_id = INVALID_TXN_ID;
    Transaction *current_txn = nullptr;
    IsolationLevel isolation = IsolationLevel::SNAPSHOT_ISOLATION;
    std::unordered_map<std::uint16_t, PreparedStatement> prepared;
    std::vector<std::uint16_t> prepared_order;
};

struct WireExecution {
    bool is_query = false;
    bool streamed = false;
    TypedQueryResult result;
};

struct BatchOperation {
    std::uint16_t statement_id = 0;
    std::vector<Value> parameters;
};

struct BatchQueryResult {
    std::uint16_t operation_index = 0;
    std::uint16_t statement_id = 0;
    TypedQueryResult result;
};

[[noreturn]] void wire_request_error(const std::string &message) {
    throw RMDBError(message);
}

ColType wire_col_type(rmdb::wire::SqlType type) {
    switch (type) {
        case rmdb::wire::SqlType::Int32: return TYPE_INT;
        case rmdb::wire::SqlType::Float32: return TYPE_FLOAT;
        case rmdb::wire::SqlType::Char: return TYPE_STRING;
    }
    wire_request_error("unknown SQL type");
}

rmdb::wire::SqlType wire_sql_type(ColType type) {
    switch (type) {
        case TYPE_INT: return rmdb::wire::SqlType::Int32;
        case TYPE_FLOAT: return rmdb::wire::SqlType::Float32;
        case TYPE_STRING: return rmdb::wire::SqlType::Char;
    }
    wire_request_error("unsupported result SQL type");
}

Value wire_dummy_value(ColType type) {
    Value value;
    if (type == TYPE_INT) {
        value.set_int(0);
    } else if (type == TYPE_FLOAT) {
        value.set_float(0.0F);
    } else if (type == TYPE_STRING) {
        value.set_str("");
    } else {
        wire_request_error("unsupported prepared parameter type");
    }
    return value;
}

bool wire_validate_parameter_markers(const std::string &sql, std::size_t parameter_count) {
    std::vector<bool> seen(parameter_count, false);
    bool in_string = false;
    for (std::size_t i = 0; i < sql.size(); ++i) {
        if (sql[i] == '\'') {
            if (in_string && i + 1 < sql.size() && sql[i + 1] == '\'') {
                ++i;
                continue;
            }
            in_string = !in_string;
            continue;
        }
        if (in_string || sql[i] != '$') {
            continue;
        }
        if (i + 1 >= sql.size() || sql[i + 1] < '1' || sql[i + 1] > '9') {
            return false;
        }
        std::uint64_t ordinal = 0;
        std::size_t end = i + 1;
        while (end < sql.size() && std::isdigit(static_cast<unsigned char>(sql[end]))) {
            ordinal = ordinal * 10U + static_cast<unsigned>(sql[end] - '0');
            if (ordinal > 65535U) {
                return false;
            }
            ++end;
        }
        if (ordinal == 0 || ordinal > parameter_count) {
            return false;
        }
        seen[static_cast<std::size_t>(ordinal - 1)] = true;
        i = end - 1;
    }
    return !in_string && std::all_of(seen.begin(), seen.end(), [](bool value) { return value; });
}

std::shared_ptr<Plan> wire_parse_plan(const std::string &sql, Context *context,
                                      const std::vector<Value> *prepared_parameters = nullptr) {
    pthread_mutex_lock(buffer_mutex);
    YY_BUFFER_STATE buffer = nullptr;
    try {
        ast::parse_tree = nullptr;
        buffer = yy_scan_string(sql.c_str());
        const int parse_result = yyparse();
        if (parse_result != 0 || ast::parse_tree == nullptr) {
            wire_request_error("SQL parse error");
        }
        auto query = analyze->do_analyze(ast::parse_tree, prepared_parameters);
        yy_delete_buffer(buffer);
        buffer = nullptr;
        pthread_mutex_unlock(buffer_mutex);
        return optimizer->plan_query(query, context);
    } catch (...) {
        if (buffer != nullptr) {
            yy_delete_buffer(buffer);
        }
        pthread_mutex_unlock(buffer_mutex);
        throw;
    }
}

bool wire_transaction_active(Transaction *txn) {
    return txn != nullptr && txn->get_state() != TransactionState::ABORTED &&
           txn->get_state() != TransactionState::COMMITTED;
}

void wire_abort_session(WireSession *session) {
    if (wire_transaction_active(session->current_txn)) {
        txn_manager->abort(session->current_txn, log_manager.get());
    }
}

WireExecution wire_execute_plan(const std::shared_ptr<Plan> &plan, WireSession *session,
                                TypedQuerySink *typed_sink = nullptr) {
    char text_buffer[BUFFER_LENGTH] = {};
    int text_offset = 0;
    TypedQueryResult typed_result;
    Context context(lock_manager.get(), log_manager.get(), nullptr, text_buffer, &text_offset,
                    txn_manager.get(), &session->isolation,
                    typed_sink == nullptr ? &typed_result : nullptr, typed_sink);
    SetTransactionCached(&session->current_txn, &session->txn_id, &context, session->isolation);

    auto portal_stmt = portal->start(plan, &context);
    const bool is_query = portal_stmt->tag == PORTAL_ONE_SELECT;
    portal->run(portal_stmt, ql_manager.get(), &session->txn_id, &context);
    portal->drop();

    if (context.txn_ != nullptr && !context.txn_->get_txn_mode() &&
        context.txn_->get_state() != TransactionState::ABORTED &&
        context.txn_->get_state() != TransactionState::COMMITTED) {
        txn_manager->commit(context.txn_, context.log_mgr_);
    }
    session->current_txn = context.txn_;
    WireExecution execution;
    execution.is_query = is_query;
    execution.streamed = is_query && typed_sink != nullptr;
    execution.result = std::move(typed_result);
    return execution;
}

WireExecution wire_execute_stream_sql(const std::string &sql, WireSession *session,
                                      TypedQuerySink *typed_sink) {
    if (sql.empty() || !rmdb::wire::valid_utf8(sql)) {
        wire_request_error("EXEC_STREAM SQL must be non-empty UTF-8");
    }
    std::string load_file;
    std::string load_table;
    if (parse_load_statement(sql, &load_file, &load_table)) {
        load_table_from_file(load_file, load_table);
        return {};
    }
    if (is_static_checkpoint_statement(sql)) {
        if (has_active_session_transaction(session->current_txn)) {
            wire_request_error("STATIC_CHECKPOINT cannot run inside an active transaction");
        }
        handle_static_checkpoint();
        return {};
    }

    char text_buffer[BUFFER_LENGTH] = {};
    int text_offset = 0;
    Context plan_context(lock_manager.get(), log_manager.get(), session->current_txn, text_buffer, &text_offset,
                         txn_manager.get(), &session->isolation);
    auto plan = wire_parse_plan(sql, &plan_context);
    return wire_execute_plan(plan, session, typed_sink);
}

void wire_put_column(rmdb::wire::Encoder *encoder, const ColMeta &column) {
    std::string name = column.name.empty() ? "column" : column.name;
    if (name.size() > std::numeric_limits<std::uint16_t>::max()) {
        wire_request_error("result column name is too long");
    }
    encoder->put_u16(static_cast<std::uint16_t>(name.size()));
    encoder->put_string(name);
    encoder->put_u8(static_cast<std::uint8_t>(wire_sql_type(column.type)));
}

void wire_put_cell(rmdb::wire::Encoder *encoder, const ColMeta &column, const std::vector<char> &row) {
    if (column.offset < 0 || column.len < 0 ||
        static_cast<std::size_t>(column.offset + column.len) > row.size()) {
        wire_request_error("result row does not match its schema");
    }
    const char *data = row.data() + column.offset;
    encoder->put_u8(1);
    if (column.type == TYPE_INT) {
        std::int32_t value = 0;
        std::memcpy(&value, data, sizeof(value));
        encoder->put_u32(static_cast<std::uint32_t>(value));
    } else if (column.type == TYPE_FLOAT) {
        std::uint32_t bits = 0;
        std::memcpy(&bits, data, sizeof(bits));
        encoder->put_u32(bits);
    } else if (column.type == TYPE_STRING) {
        const std::size_t length = strnlen(data, static_cast<std::size_t>(column.len));
        encoder->put_u32(static_cast<std::uint32_t>(length));
        encoder->put_bytes(data, length);
    } else {
        wire_request_error("unsupported result cell type");
    }
}

class WireStreamSink : public TypedQuerySink {
   public:
    explicit WireStreamSink(int fd) : fd_(fd) {}

    void begin(const std::vector<ColMeta> &columns) override {
        if (columns.empty() || columns.size() > std::numeric_limits<std::uint16_t>::max()) {
            wire_request_error("query returned an invalid schema");
        }
        rmdb::wire::Encoder meta;
        meta.put_u16(static_cast<std::uint16_t>(columns.size()));
        for (const auto &column : columns) {
            wire_put_column(&meta, column);
        }
        if (!rmdb::wire::write_frame(fd_, rmdb::wire::Tag::Meta, meta.data())) {
            throw std::runtime_error("client connection closed while sending META");
        }
    }

    void row(const std::vector<ColMeta> &columns, const RmRecord &record) override {
        std::vector<char> row_data(record.data, record.data + record.size);
        rmdb::wire::Encoder row;
        for (const auto &column : columns) {
            wire_put_cell(&row, column, row_data);
        }
        if (!rmdb::wire::write_frame(fd_, rmdb::wire::Tag::Row, row.data())) {
            throw std::runtime_error("client connection closed while sending ROW");
        }
    }

    void end(std::uint64_t row_count) override {
        rmdb::wire::Encoder end;
        end.put_u64(row_count);
        if (!rmdb::wire::write_frame(fd_, rmdb::wire::Tag::ResultEnd, end.data())) {
            throw std::runtime_error("client connection closed while sending RESULT_END");
        }
    }

   private:
    int fd_;
};

bool wire_send_error_frame(int fd, rmdb::wire::Tag tag, const std::string &message) {
    rmdb::wire::Encoder encoder;
    encoder.put_string(rmdb::wire::diagnostic(message));
    return rmdb::wire::write_frame(fd, tag, encoder.data());
}

bool wire_send_stream_result(int fd, const WireExecution &execution) {
    if (execution.streamed) {
        return true;
    }
    if (!execution.is_query) {
        return rmdb::wire::write_frame(fd, rmdb::wire::Tag::CommandOk);
    }
    if (execution.result.columns.empty() ||
        execution.result.columns.size() > std::numeric_limits<std::uint16_t>::max()) {
        return wire_send_error_frame(fd, rmdb::wire::Tag::Error, "query returned an invalid schema");
    }
    rmdb::wire::Encoder meta;
    meta.put_u16(static_cast<std::uint16_t>(execution.result.columns.size()));
    for (const auto &column : execution.result.columns) {
        wire_put_column(&meta, column);
    }
    if (!rmdb::wire::write_frame(fd, rmdb::wire::Tag::Meta, meta.data())) {
        return false;
    }
    for (const auto &row : execution.result.rows) {
        rmdb::wire::Encoder encoded_row;
        for (const auto &column : execution.result.columns) {
            wire_put_cell(&encoded_row, column, row);
        }
        if (!rmdb::wire::write_frame(fd, rmdb::wire::Tag::Row, encoded_row.data())) {
            return false;
        }
    }
    rmdb::wire::Encoder end;
    end.put_u64(execution.result.rows.size());
    return rmdb::wire::write_frame(fd, rmdb::wire::Tag::ResultEnd, end.data());
}

std::vector<ColMeta> wire_prepared_schema(const std::shared_ptr<Plan> &plan, Context *context) {
    auto portal_stmt = portal->start(plan, context);
    if (portal_stmt->tag != PORTAL_ONE_SELECT || portal_stmt->root == nullptr) {
        wire_request_error("prepared query did not produce a query plan");
    }
    std::vector<ColMeta> columns = portal_stmt->root->cols();
    if (portal_stmt->sel_cols.size() == columns.size()) {
        for (std::size_t i = 0; i < columns.size(); ++i) {
            columns[i].name = portal_stmt->sel_cols[i].col_name;
        }
    }
    if (columns.empty()) {
        wire_request_error("prepared query schema must contain at least one column");
    }
    return columns;
}

void wire_install_prepared_set(const rmdb::wire::Frame &frame, WireSession *session,
                               std::vector<PreparedStatement> *ordered_statements) {
    rmdb::wire::Decoder decoder(frame.payload);
    std::uint16_t statement_count = 0;
    if (!decoder.read_u16(&statement_count) || statement_count == 0 || statement_count > 256) {
        wire_request_error("PREPARE_SET statement_count must be in 1..256");
    }

    std::unordered_map<std::uint16_t, PreparedStatement> pending;
    std::vector<std::uint16_t> pending_order;
    ordered_statements->clear();
    ordered_statements->reserve(statement_count);
    for (std::uint16_t statement_no = 0; statement_no < statement_count; ++statement_no) {
        PreparedStatement statement;
        std::uint8_t result_kind = 0;
        std::uint16_t parameter_count = 0;
        if (!decoder.read_u16(&statement.id) || statement.id == 0 ||
            !decoder.read_u8(&result_kind) || result_kind > 1 ||
            !decoder.read_u16(&parameter_count)) {
            wire_request_error("invalid PREPARE_SET statement header");
        }
        if (pending.find(statement.id) != pending.end()) {
            wire_request_error("PREPARE_SET statement ids must be unique");
        }
        statement.result_kind = result_kind;
        std::vector<Value> dummy_parameters;
        statement.parameter_types.reserve(parameter_count);
        dummy_parameters.reserve(parameter_count);
        for (std::uint16_t i = 0; i < parameter_count; ++i) {
            std::uint8_t type_tag = 0;
            if (!decoder.read_u8(&type_tag) || type_tag < 1 || type_tag > 3) {
                wire_request_error("invalid prepared parameter SQL type");
            }
            ColType type = wire_col_type(static_cast<rmdb::wire::SqlType>(type_tag));
            statement.parameter_types.push_back(type);
            dummy_parameters.push_back(wire_dummy_value(type));
        }
        std::uint32_t sql_bytes = 0;
        std::string sql;
        if (!decoder.read_u32(&sql_bytes) || sql_bytes == 0 ||
            !decoder.read_string(sql_bytes, &sql) || !rmdb::wire::valid_utf8(sql)) {
            wire_request_error("prepared SQL must be non-empty UTF-8");
        }
        if (!wire_validate_parameter_markers(sql, parameter_count)) {
            wire_request_error("prepared SQL parameters must form the dense set $1..$n");
        }
        statement.sql = sql;

        char text_buffer[BUFFER_LENGTH] = {};
        int text_offset = 0;
        Context context(lock_manager.get(), log_manager.get(), nullptr, text_buffer, &text_offset,
                        txn_manager.get(), &session->isolation);
        statement.plan = wire_parse_plan(sql, &context, &dummy_parameters);
        validate_prepared_plan(statement.plan, sm_manager.get());
        const bool is_query = prepared_plan_is_query(statement.plan);
        if (is_query != (statement.result_kind == 1)) {
            wire_request_error("prepared result_kind does not match the SQL statement");
        }
        if (is_query) {
            statement.result_columns = wire_prepared_schema(statement.plan, &context);
        }
        pending_order.push_back(statement.id);
        ordered_statements->push_back(statement);
        pending.emplace(statement.id, std::move(statement));
    }
    if (!decoder.done()) {
        wire_request_error("PREPARE_SET payload has trailing bytes");
    }
    std::size_t response_size = 2;
    for (const auto &statement : *ordered_statements) {
        response_size += 4;
        for (const auto &column : statement.result_columns) {
            const std::size_t name_size = column.name.empty() ? 6 : column.name.size();
            if (name_size > std::numeric_limits<std::uint16_t>::max()) {
                wire_request_error("result column name is too long");
            }
            response_size += 3 + name_size;
        }
    }
    if (response_size > rmdb::wire::kMaxPayloadBytes) {
        wire_request_error("PREPARE_OK exceeds 1 MiB");
    }
    session->prepared = std::move(pending);
    session->prepared_order = std::move(pending_order);
}

bool wire_send_prepare_ok(int fd, const std::vector<PreparedStatement> &statements) {
    rmdb::wire::Encoder response;
    response.put_u16(static_cast<std::uint16_t>(statements.size()));
    for (const auto &statement : statements) {
        response.put_u16(statement.id);
        response.put_u16(static_cast<std::uint16_t>(statement.result_columns.size()));
        for (const auto &column : statement.result_columns) {
            wire_put_column(&response, column);
        }
    }
    return rmdb::wire::write_frame(fd, rmdb::wire::Tag::PrepareOk, response.data());
}

Value wire_read_parameter(rmdb::wire::Decoder *decoder, ColType type) {
    std::uint8_t present = 0;
    if (!decoder->read_u8(&present) || present > 1) {
        wire_request_error("typed parameter present flag must be 0 or 1");
    }
    if (present == 0) {
        wire_request_error("SQL NULL parameters are not supported");
    }
    Value value;
    if (type == TYPE_INT) {
        std::uint32_t bits = 0;
        std::int32_t int_value = 0;
        if (!decoder->read_u32(&bits)) {
            wire_request_error("truncated INT32 parameter");
        }
        std::memcpy(&int_value, &bits, sizeof(int_value));
        value.set_int(int_value);
    } else if (type == TYPE_FLOAT) {
        std::uint32_t bits = 0;
        float float_value = 0;
        if (!decoder->read_u32(&bits)) {
            wire_request_error("truncated FLOAT32 parameter");
        }
        std::memcpy(&float_value, &bits, sizeof(float_value));
        value.set_float(float_value);
    } else if (type == TYPE_STRING) {
        std::uint32_t byte_count = 0;
        std::string string_value;
        if (!decoder->read_u32(&byte_count) || !decoder->read_string(byte_count, &string_value)) {
            wire_request_error("truncated CHAR parameter");
        }
        value.set_str(std::move(string_value));
    } else {
        wire_request_error("unknown prepared parameter type");
    }
    return value;
}

std::vector<BatchOperation> wire_decode_batch(const rmdb::wire::Frame &frame, const WireSession &session) {
    rmdb::wire::Decoder decoder(frame.payload);
    std::uint16_t operation_count = 0;
    if (!decoder.read_u16(&operation_count) || operation_count == 0 || operation_count > 256) {
        wire_request_error("EXEC_BATCH operation_count must be in 1..256");
    }
    std::vector<BatchOperation> operations;
    operations.reserve(operation_count);
    for (std::uint16_t i = 0; i < operation_count; ++i) {
        BatchOperation operation;
        if (!decoder.read_u16(&operation.statement_id)) {
            wire_request_error("truncated EXEC_BATCH statement id");
        }
        auto prepared = session.prepared.find(operation.statement_id);
        if (prepared == session.prepared.end()) {
            wire_request_error("EXEC_BATCH references an unknown statement id");
        }
        operation.parameters.reserve(prepared->second.parameter_types.size());
        for (ColType type : prepared->second.parameter_types) {
            operation.parameters.push_back(wire_read_parameter(&decoder, type));
        }
        operations.push_back(std::move(operation));
    }
    if (!decoder.done()) {
        wire_request_error("EXEC_BATCH payload has trailing bytes");
    }
    return operations;
}

void wire_put_batch_query(rmdb::wire::Encoder *encoder, const BatchQueryResult &query,
                          const PreparedStatement &statement) {
    const auto &expected_columns = statement.result_columns;
    const auto &actual_columns = query.result.columns;
    if (actual_columns.size() != expected_columns.size()) {
        wire_request_error("prepared query runtime column count does not match PREPARE_OK schema");
    }
    for (std::size_t i = 0; i < actual_columns.size(); ++i) {
        if (actual_columns[i].type != expected_columns[i].type) {
            wire_request_error("prepared query runtime type does not match PREPARE_OK schema");
        }
        if (actual_columns[i].type == TYPE_STRING &&
            actual_columns[i].len != expected_columns[i].len) {
            wire_request_error("prepared query runtime CHAR width does not match PREPARE_OK schema");
        }
    }

    encoder->put_u16(query.operation_index);
    encoder->put_u32(static_cast<std::uint32_t>(query.result.rows.size()));
    for (const auto &row : query.result.rows) {
        for (const auto &column : actual_columns) {
            wire_put_cell(encoder, column, row);
        }
    }
}

bool wire_send_batch_success(int fd, std::size_t operation_count,
                             const std::vector<BatchQueryResult> &query_results,
                             const WireSession &session) {
    rmdb::wire::Encoder response;
    response.put_u16(static_cast<std::uint16_t>(operation_count));
    response.put_u8(0);
    response.put_u16(0xffff);
    response.put_u32(0);
    response.put_u16(static_cast<std::uint16_t>(query_results.size()));
    for (const auto &query : query_results) {
        wire_put_batch_query(&response, query, session.prepared.at(query.statement_id));
        if (response.data().size() > rmdb::wire::kMaxPayloadBytes) {
            wire_request_error("BATCH_RESULT exceeds 1 MiB");
        }
    }
    return rmdb::wire::write_frame(fd, rmdb::wire::Tag::BatchResult, response.data());
}

bool wire_send_batch_failure(int fd, std::uint16_t failed_operation, std::uint8_t status,
                             const std::string &message) {
    const std::string text = rmdb::wire::diagnostic(message);
    rmdb::wire::Encoder response;
    response.put_u16(failed_operation);
    response.put_u8(status);
    response.put_u16(failed_operation);
    response.put_u32(static_cast<std::uint32_t>(text.size()));
    response.put_string(text);
    response.put_u16(0);
    return rmdb::wire::write_frame(fd, rmdb::wire::Tag::BatchResult, response.data());
}

bool wire_handle_batch(int fd, const rmdb::wire::Frame &frame, WireSession *session) {
    std::vector<BatchOperation> operations;
    try {
        operations = wire_decode_batch(frame, *session);
    } catch (RMDBError &error) {
        wire_abort_session(session);
        return wire_send_error_frame(fd, rmdb::wire::Tag::Error, error.what());
    }

    std::vector<BatchQueryResult> query_results;
    for (std::size_t i = 0; i < operations.size(); ++i) {
        auto prepared = session->prepared.find(operations[i].statement_id);
        try {
            bind_prepared_plan(prepared->second.plan, operations[i].parameters);
            auto execution = wire_execute_plan(prepared->second.plan, session);
            if (execution.is_query) {
                query_results.push_back({static_cast<std::uint16_t>(i), operations[i].statement_id,
                                         std::move(execution.result)});
                std::size_t estimated_size = 16;
                for (const auto &query : query_results) {
                    estimated_size += 6;
                    const auto &schema = query.result.columns;
                    for (std::size_t row_index = 0; row_index < query.result.rows.size(); ++row_index) {
                        for (const auto &column : schema) {
                            estimated_size += 1 + (column.type == TYPE_STRING ? 4 + column.len : 4);
                        }
                    }
                }
                if (estimated_size > rmdb::wire::kMaxPayloadBytes) {
                    wire_request_error("BATCH_RESULT exceeds 1 MiB");
                }
            }
        } catch (TransactionAbortException &error) {
            wire_abort_session(session);
            return wire_send_batch_failure(fd, static_cast<std::uint16_t>(i), 1, error.what());
        } catch (RMDBError &error) {
            std::fprintf(stderr, "[BATCH-ERROR] txn=%ld op=%zu stmt=%u sql=%s error=%s\n",
                         static_cast<long>(session->current_txn == nullptr
                                               ? INVALID_TXN_ID
                                               : session->current_txn->get_transaction_id()), i,
                         prepared->second.id, prepared->second.sql.c_str(), error.what());
            wire_abort_session(session);
            return wire_send_batch_failure(fd, static_cast<std::uint16_t>(i), 2, error.what());
        } catch (std::exception &error) {
            std::fprintf(stderr, "[BATCH-ERROR] txn=%ld op=%zu stmt=%u sql=%s error=%s\n",
                         static_cast<long>(session->current_txn == nullptr
                                               ? INVALID_TXN_ID
                                               : session->current_txn->get_transaction_id()), i,
                         prepared->second.id, prepared->second.sql.c_str(), error.what());
            wire_abort_session(session);
            return wire_send_batch_failure(fd, static_cast<std::uint16_t>(i), 2, error.what());
        }
    }
    try {
        return wire_send_batch_success(fd, operations.size(), query_results, *session);
    } catch (RMDBError &error) {
        wire_abort_session(session);
        return wire_send_error_frame(fd, rmdb::wire::Tag::Error, error.what());
    }
}

void *wire_client_handler(void *sock_fd) {
    const int fd = *static_cast<int *>(sock_fd);
    pthread_mutex_unlock(sockfd_mutex);
    WireSession session;

    if (!rmdb::wire::perform_server_handshake(fd)) {
        close(fd);
        return nullptr;
    }

    bool connected = true;
    while (connected) {
        rmdb::wire::Frame frame;
        std::string frame_error;
        const auto read_status = rmdb::wire::read_frame(fd, &frame, &frame_error);
        if (read_status == rmdb::wire::ReadStatus::Eof || read_status == rmdb::wire::ReadStatus::Error) {
            break;
        }
        if (read_status == rmdb::wire::ReadStatus::Invalid) {
            wire_send_error_frame(fd, rmdb::wire::Tag::Error, frame_error);
            break;
        }

        if (frame.tag == rmdb::wire::Tag::ExecStream) {
            if (frame.flags != 0) {
                connected = wire_send_error_frame(fd, rmdb::wire::Tag::Error,
                                                  "EXEC_STREAM flags must be zero");
                continue;
            }
            std::string sql(reinterpret_cast<const char *>(frame.payload.data()),
                            frame.payload.size());
            try {
                WireStreamSink sink(fd);
                auto result = wire_execute_stream_sql(sql, &session, &sink);
                connected = wire_send_stream_result(fd, result);
            } catch (TransactionAbortException &error) {
                wire_abort_session(&session);
                connected = wire_send_error_frame(fd, rmdb::wire::Tag::TransactionAbort, error.what());
            } catch (RMDBError &error) {
                if (session.current_txn != nullptr && session.current_txn->get_txn_mode() &&
                    wire_transaction_active(session.current_txn)) {
                    wire_abort_session(&session);
                    connected = wire_send_error_frame(fd, rmdb::wire::Tag::TransactionAbort, error.what());
                } else {
                    const int diagnostic_length =
                        static_cast<int>(std::min<std::size_t>(sql.size(), 512));
                    std::fprintf(stderr, "[STREAM-ERROR] sql=%.*s error=%s\n",
                                 diagnostic_length, sql.data(), error.what());
                    connected = wire_send_error_frame(fd, rmdb::wire::Tag::Error, error.what());
                }
            } catch (std::exception &error) {
                const int diagnostic_length =
                    static_cast<int>(std::min<std::size_t>(sql.size(), 512));
                std::fprintf(stderr, "[STREAM-ERROR] sql=%.*s error=%s\n",
                             diagnostic_length, sql.data(), error.what());
                connected = wire_send_error_frame(fd, rmdb::wire::Tag::Error, error.what());
            }
        } else if (frame.tag == rmdb::wire::Tag::PrepareSet) {
            if (frame.flags != 0) {
                connected = wire_send_error_frame(fd, rmdb::wire::Tag::Error,
                                                  "PREPARE_SET flags must be zero");
                continue;
            }
            try {
                std::vector<PreparedStatement> statements;
                wire_install_prepared_set(frame, &session, &statements);
                connected = wire_send_prepare_ok(fd, statements);
            } catch (RMDBError &error) {
                connected = wire_send_error_frame(fd, rmdb::wire::Tag::Error, error.what());
            } catch (std::exception &error) {
                connected = wire_send_error_frame(fd, rmdb::wire::Tag::Error, error.what());
            }
        } else if (frame.tag == rmdb::wire::Tag::ExecBatch) {
            if (frame.flags != 0x01) {
                wire_abort_session(&session);
                connected = wire_send_error_frame(fd, rmdb::wire::Tag::Error,
                                                  "EXEC_BATCH flags must equal AUTO_ABORT");
                continue;
            }
            connected = wire_handle_batch(fd, frame, &session);
        } else {
            connected = wire_send_error_frame(fd, rmdb::wire::Tag::Error, "unknown request frame tag");
        }
    }

    try {
        wire_abort_session(&session);
    } catch (...) {
    }
    txn_manager->destroy_transaction(session.current_txn);
    session.current_txn = nullptr;
    session.txn_id = INVALID_TXN_ID;
    close(fd);
    return nullptr;
}

}  // namespace

void *client_handler(void *sock_fd) {
    int fd = *((int *)sock_fd);
    pthread_mutex_unlock(sockfd_mutex);

    int i_recvBytes;
    // 接收客户端发送的请求
    char data_recv[BUFFER_LENGTH];
    // 需要返回给客户端的结果
    char *data_send = new char[BUFFER_LENGTH];
    // 需要返回给客户端的结果的长度
    int offset = 0;
    // 记录客户端当前正在执行的事务ID
    txn_id_t txn_id = INVALID_TXN_ID;
    Transaction *current_txn = nullptr;
    IsolationLevel session_isolation = IsolationLevel::SNAPSHOT_ISOLATION;

    while (true) {
        // std::cout << "Waiting for request..." << std::endl;
        i_recvBytes = read(fd, data_recv, BUFFER_LENGTH - 1);

        if (i_recvBytes == 0) {
            break;
        }
        if (i_recvBytes == -1) {
            break;
        }
        data_recv[i_recvBytes] = '\0';

        // printf("i_recvBytes: %d \n ", i_recvBytes);

        if (strcmp(data_recv, "exit") == 0) {
            break;
        }
        if (strcmp(data_recv, "crash") == 0) {
            log_manager->flush_log_to_disk();
            exit(1);
        }

        // std::cout << "Read from client " << fd << ": " << data_recv << std::endl;

        offset = 0;
        data_send[0] = '\0';
        std::string query_string = data_recv;
        auto statement_start = start_slow_query_timer_if_needed();

        if (try_handle_slow_query_log_statement(query_string, data_send, &offset)) {
            bool write_failed = write(fd, data_send, offset + 1) == -1;
            finish_slow_query_log(query_string, statement_start, fd, txn_id);
            if (write_failed) {
                break;
            }
            continue;
        }

        if (try_handle_output_file_statement(query_string, data_send, &offset)) {
            bool write_failed = write(fd, data_send, offset + 1) == -1;
            finish_slow_query_log(query_string, statement_start, fd, txn_id);
            if (write_failed) {
                break;
            }
            continue;
        }

        if (is_static_checkpoint_statement(query_string)) {
            if (has_active_session_transaction(current_txn)) {
                std::string error = "checkpoint requires no active transaction\n";
                memcpy(data_send, error.data(), error.size());
                data_send[error.size()] = '\0';
                if (write(fd, data_send, error.size() + 1) == -1) {
                    break;
                }
                continue;
            }
            handle_static_checkpoint();

            // checkpoint 语句不需要返回多余信息
            offset = 0;
            data_send[0] = '\0';

            bool write_failed = write(fd, data_send, offset + 1) == -1;
            if (write_failed) {
                break;
            }
            continue;
        }

        if (try_handle_load_statement(query_string, data_send, &offset)) {
            bool write_failed = write(fd, data_send, offset + 1) == -1;
            finish_slow_query_log(query_string, statement_start, fd, txn_id);
            if (write_failed) {
                break;
            }
            continue;
        }

        bool fast_write_failed = false;
        bool fast_handled = false;
        switch (fast_sql_kind(data_recv)) {
            case FastSqlKind::Transaction:
                fast_handled = try_handle_fast_transaction_statement(query_string, fd, data_send, &offset,
                                                                     &current_txn, &txn_id, &session_isolation,
                                                                     &fast_write_failed, statement_start);
                break;
            case FastSqlKind::Select:
                fast_handled = try_handle_fast_join_select_statement(query_string, fd, data_send, &offset,
                                                                     &current_txn, &txn_id, session_isolation,
                                                                     &fast_write_failed, statement_start);
                if (!fast_handled) {
                    fast_handled = try_handle_fast_select_statement(query_string, fd, data_send, &offset,
                                                                    &current_txn, &txn_id, session_isolation,
                                                                    &fast_write_failed, statement_start);
                }
                break;
            case FastSqlKind::Insert:
                fast_handled = try_handle_fast_insert_statement(query_string, fd, data_send, &offset, &current_txn,
                                                                &txn_id, session_isolation, &fast_write_failed,
                                                                statement_start);
                break;
            case FastSqlKind::Update:
                fast_handled = try_handle_fast_update_statement(query_string, fd, data_send, &offset, &current_txn,
                                                                &txn_id, session_isolation, &fast_write_failed,
                                                                statement_start);
                break;
            case FastSqlKind::Delete:
                fast_handled = try_handle_fast_delete_statement(query_string, fd, data_send, &offset, &current_txn,
                                                                &txn_id, session_isolation, &fast_write_failed,
                                                                statement_start);
                break;
            case FastSqlKind::Unknown:
                break;
        }
        if (fast_handled) {
            if (fast_write_failed) {
                break;
            }
            continue;
        }
        // std::unique_lock<std::mutex> sql_guard(checkpoint_latch);
        // 开启事务，初始化系统所需的上下文信息（包括事务对象指针、锁管理器指针、日志管理器指针、存放结果的buffer、记录结果长度的变量）
        Context *context = new Context(lock_manager.get(), log_manager.get(), nullptr, data_send, &offset,
                                       txn_manager.get(), &session_isolation);
        SetTransactionCached(&current_txn, &txn_id, context, session_isolation);

        // 用于判断是否已经调用了yy_delete_buffer来删除buf
        bool finish_analyze = false;
        pthread_mutex_lock(buffer_mutex);
        YY_BUFFER_STATE buf = yy_scan_string(data_recv);
        if (yyparse() == 0) {
            if (ast::parse_tree != nullptr) {
                try {
                    // analyze and rewrite
                    std::shared_ptr<Query> query = analyze->do_analyze(ast::parse_tree);
                    yy_delete_buffer(buf);
                    finish_analyze = true;
                    pthread_mutex_unlock(buffer_mutex);
                    // 优化器
                    std::shared_ptr<Plan> plan = optimizer->plan_query(query, context);
                    // portal
                    std::shared_ptr<PortalStmt> portalStmt = portal->start(plan, context);
                    portal->run(portalStmt, ql_manager.get(), &txn_id, context);
                    portal->drop();
                } catch (TransactionAbortException &e) {
                    // 事务需要回滚，需要把abort信息返回给客户端并写入output.txt文件中
                    std::string str = "abort\n";
                    memcpy(data_send, str.c_str(), str.length());
                    data_send[str.length()] = '\0';
                    offset = str.length();

                    // 回滚事务
                    txn_manager->abort(context->txn_, log_manager.get());

                    if (enable_output_file.load()) {
                        std::fstream outfile;
                        outfile.open("output.txt", std::ios::out | std::ios::app);
                        outfile << str;
                        outfile.close();
                    }
                } catch (RMDBError &e) {
                    bool abort_explicit_txn =
                        context->txn_ != nullptr && context->txn_->get_txn_mode() &&
                        context->txn_->get_state() != TransactionState::ABORTED &&
                        context->txn_->get_state() != TransactionState::COMMITTED;
                    if (abort_explicit_txn) {
                        txn_manager->abort(context->txn_, log_manager.get());
                    }

                    // 遇到异常，需要打印failure到output.txt文件中，并发异常信息返回给客户端
                    std::cerr << e.what() << std::endl;

                    if (abort_explicit_txn) {
                        std::string str = "abort\n";
                        memcpy(data_send, str.c_str(), str.length());
                        data_send[str.length()] = '\0';
                        offset = str.length();
                    } else {
                        memcpy(data_send, e.what(), e.get_msg_len());
                        data_send[e.get_msg_len()] = '\n';
                        data_send[e.get_msg_len() + 1] = '\0';
                        offset = e.get_msg_len() + 1;
                    }

                    // 将报错信息写入output.txt
                    if (enable_output_file.load()) {
                        std::fstream outfile;
                        outfile.open("output.txt",std::ios::out | std::ios::app);
                        outfile << (abort_explicit_txn ? "abort\n" : "failure\n");
                        outfile.close();
                    }
                }
            }
        }
        if(finish_analyze == false) {
            yy_delete_buffer(buf);
            pthread_mutex_unlock(buffer_mutex);
        }
        // future TODO: 格式化 sql_handler.result, 传给客户端
        // send result with fixed format, use protobuf in the future
        if (offset >= 0 && offset < BUFFER_LENGTH) {
            data_send[offset] = '\0';
        }
        bool write_failed = write(fd, data_send, offset + 1) == -1;
        // 如果是单挑语句，需要按照一个完整的事务来执行，所以执行完当前语句后，自动提交事务
        if(context->txn_ != nullptr && context->txn_->get_txn_mode() == false &&
           context->txn_->get_state() != TransactionState::ABORTED)
        {
            txn_manager->commit(context->txn_, context->log_mgr_);
        }
        finish_slow_query_log(query_string, statement_start, fd, txn_id);
        delete context;
        if (write_failed) {
            break;
        }
    }

    if (current_txn != nullptr) {
        if (current_txn->get_state() != TransactionState::COMMITTED &&
            current_txn->get_state() != TransactionState::ABORTED) {
            try {
                txn_manager->abort(current_txn, log_manager.get());
            } catch (...) {
            }
        }
        txn_manager->destroy_transaction(current_txn);
        current_txn = nullptr;
        txn_id = INVALID_TXN_ID;
    }

    // Clear
    delete[] data_send;
    close(fd);           // close a file descriptor.
    pthread_exit(NULL);  // terminate calling thread!
}

void start_server() {
    // init mutex
    buffer_mutex = (pthread_mutex_t *)malloc(sizeof(pthread_mutex_t));
    sockfd_mutex = (pthread_mutex_t *)malloc(sizeof(pthread_mutex_t));
    pthread_mutex_init(buffer_mutex, nullptr);
    pthread_mutex_init(sockfd_mutex, nullptr);

    int sockfd_server;
    int fd_temp;
    struct sockaddr_in s_addr_in {};

    // 初始化连接
    sockfd_server = socket(AF_INET, SOCK_STREAM, 0);  // ipv4,TCP
    if (sockfd_server == -1) {
        throw UnixError();
    }
    int val = 1;
    if (setsockopt(sockfd_server, SOL_SOCKET, SO_REUSEADDR, &val, sizeof(val)) == -1) {
        const int saved_errno = errno;
        close(sockfd_server);
        errno = saved_errno;
        throw UnixError();
    }

    // before bind(), set the attr of structure sockaddr.
    memset(&s_addr_in, 0, sizeof(s_addr_in));
    s_addr_in.sin_family = AF_INET;
    s_addr_in.sin_addr.s_addr = htonl(INADDR_ANY);
    s_addr_in.sin_port = htons(SOCK_PORT);
    fd_temp = bind(sockfd_server, (struct sockaddr *)(&s_addr_in), sizeof(s_addr_in));
    if (fd_temp == -1) {
        const int saved_errno = errno;
        close(sockfd_server);
        errno = saved_errno;
        throw UnixError();
    }

    fd_temp = listen(sockfd_server, MAX_CONN_LIMIT);
    if (fd_temp == -1) {
        const int saved_errno = errno;
        close(sockfd_server);
        errno = saved_errno;
        throw UnixError();
    }

    while (!should_exit) {
        pthread_t thread_id;
        struct sockaddr_in s_addr_client {};
        int client_length = sizeof(s_addr_client);

        if (setjmp(jmpbuf)) {
            std::cout << "Break from Server Listen Loop\n";
            break;
        }

        // Block here. Until server accepts a new connection.
        pthread_mutex_lock(sockfd_mutex);
        int sockfd = accept(sockfd_server, (struct sockaddr *)(&s_addr_client), (socklen_t *)(&client_length));
        if (sockfd == -1) {
            std::cout << "Accept error!" << std::endl;
            continue;  // ignore current socket ,continue while loop.
        }
        int tcp_no_delay = 1;
        setsockopt(sockfd, IPPROTO_TCP, TCP_NODELAY, &tcp_no_delay, sizeof(tcp_no_delay));

        // 和客户端建立连接，并开启一个线程负责处理客户端请求
        if (pthread_create(&thread_id, nullptr, &wire_client_handler, (void *)(&sockfd)) != 0) {
            std::cout << "Create thread fail!" << std::endl;
            break;  // break while loop
        }
        pthread_detach(thread_id);

    }

    // Clear
    std::cout << " Try to close all client-connection.\n";
    int ret = shutdown(sockfd_server, SHUT_WR);  // shut down the all or part of a full-duplex connection.
    if(ret == -1) { printf("%s\n", strerror(errno)); }
//    assert(ret != -1);
    sm_manager->close_db();
    std::cout << " DB has been closed.\n";
    std::cout << "Server shuts down." << std::endl;
}

int main(int argc, char **argv) {
    mallopt(M_ARENA_MAX, 4);
    if (argc != 2) {
        // 需要指定数据库名称
        std::cerr << "Usage: " << argv[0] << " <database>" << std::endl;
        exit(1);
    }

    signal(SIGINT, sigint_handler);
    const char *startup_phase = "initialization";
    int startup_exit_code = 10;
    try {
        buffer_pool_manager->set_log_manager(log_manager.get());
        std::cout << "\n"
                     "  _____  __  __ _____  ____  \n"
                     " |  __ \\|  \\/  |  __ \\|  _ \\ \n"
                     " | |__) | \\  / | |  | | |_) |\n"
                     " |  _  /| |\\/| | |  | |  _ < \n"
                     " | | \\ \\| |  | | |__| | |_) |\n"
                     " |_|  \\_\\_|  |_|_____/|____/ \n"
                     "\n"
                     "Welcome to RMDB!\n"
                     "Type 'help;' for help.\n"
                     "\n";
        // Database name is passed by args
        std::string db_name = argv[1];
        init_slow_query_log_config();
        startup_phase = "database.create";
        startup_exit_code = 21;
        if (!sm_manager->is_dir(db_name)) {
            // Database not found, create a new one
            sm_manager->create_db(db_name);
        }
        // Open database
        startup_phase = "database.open";
        startup_exit_code = 31;
        sm_manager->open_db(db_name);

        // recovery database
        startup_phase = "recovery.analyze";
        startup_exit_code = 41;
        recovery->analyze();
        startup_phase = "recovery.initialize";
        startup_exit_code = 42;
        log_manager->initialize_after_recovery(recovery->max_lsn());
        txn_manager->initialize_after_recovery(recovery->max_txn_id());
        startup_phase = "recovery.redo";
        startup_exit_code = 51;
        recovery->redo();
        startup_phase = "recovery.undo";
        startup_exit_code = 61;
        recovery->undo();

        // 开启服务端，开始接受客户端连接
        startup_phase = "server.bind_listen";
        startup_exit_code = 71;
        start_server();
    } catch (RMDBError &e) {
        std::cerr << "[STARTUP-ERROR] phase=" << startup_phase
                  << " errno=" << errno << " errno_text=" << std::strerror(errno)
                  << " exception=" << e.what() << std::endl;
        return startup_exit_code;
    } catch (const std::exception &e) {
        std::cerr << "[STARTUP-ERROR] phase=" << startup_phase
                  << " errno=" << errno << " errno_text=" << std::strerror(errno)
                  << " exception=" << e.what() << std::endl;
        return 2;
    } catch (...) {
        std::cerr << "[STARTUP-ERROR] phase=" << startup_phase
                  << " unknown exception" << std::endl;
        return 3;
    }
    return 0;
}
