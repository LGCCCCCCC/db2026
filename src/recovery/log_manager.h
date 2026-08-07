/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#pragma once

#include <mutex>
#include <vector>
#include <iostream>
#include <atomic>
#include <condition_variable>
#include <exception>
#include "log_defs.h"
#include "common/config.h"
#include "record/rm_defs.h"

/* 日志记录对应操作的类型 */
enum LogType: int {
    UPDATE = 0,
    INSERT,
    DELETE,
    begin,
    commit,
    ABORT,
    CHECKPOINT
};
static std::string LogTypeStr[] = {
    "UPDATE",
    "INSERT",
    "DELETE",
    "BEGIN",
    "COMMIT",
    "ABORT",
    "CHECKPOINT"
};

class LogRecord {
public:
    LogType log_type_;         /* 日志对应操作的类型 */
    lsn_t lsn_;                /* 当前日志的lsn */
    uint32_t log_tot_len_;     /* 整个日志记录的长度 */
    txn_id_t log_tid_;         /* 创建当前日志的事务ID */
    lsn_t prev_lsn_;           /* 事务创建的前一条日志记录的lsn，用于undo */

    // 把日志记录序列化到dest中
    virtual void serialize (char* dest) const {
        memcpy(dest + OFFSET_LOG_TYPE, &log_type_, sizeof(LogType));
        memcpy(dest + OFFSET_LSN, &lsn_, sizeof(lsn_t));
        memcpy(dest + OFFSET_LOG_TOT_LEN, &log_tot_len_, sizeof(uint32_t));
        memcpy(dest + OFFSET_LOG_TID, &log_tid_, sizeof(txn_id_t));
        memcpy(dest + OFFSET_PREV_LSN, &prev_lsn_, sizeof(lsn_t));
    }
    // 从src中反序列化出一条日志记录
    virtual void deserialize(const char* src) {
        log_type_ = *reinterpret_cast<const LogType*>(src);
        lsn_ = *reinterpret_cast<const lsn_t*>(src + OFFSET_LSN);
        log_tot_len_ = *reinterpret_cast<const uint32_t*>(src + OFFSET_LOG_TOT_LEN);
        log_tid_ = *reinterpret_cast<const txn_id_t*>(src + OFFSET_LOG_TID);
        prev_lsn_ = *reinterpret_cast<const lsn_t*>(src + OFFSET_PREV_LSN);
    }
    // used for debug
    virtual void format_print() {
        std::cout << "log type in father_function: " << LogTypeStr[log_type_] << "\n";
        printf("Print Log Record:\n");
        printf("log_type_: %s\n", LogTypeStr[log_type_].c_str());
        printf("lsn: %d\n", lsn_);
        printf("log_tot_len: %d\n", log_tot_len_);
        printf("log_tid: %d\n", log_tid_);
        printf("prev_lsn: %d\n", prev_lsn_);
    }
};

class BeginLogRecord: public LogRecord {
public:
    BeginLogRecord() {
        log_type_ = LogType::begin;
        lsn_ = INVALID_LSN;
        log_tot_len_ = LOG_HEADER_SIZE;
        log_tid_ = INVALID_TXN_ID;
        prev_lsn_ = INVALID_LSN;
    }
    BeginLogRecord(txn_id_t txn_id) : BeginLogRecord() {
        log_tid_ = txn_id;
    }
    // 序列化Begin日志记录到dest中
    void serialize(char* dest) const override {
        LogRecord::serialize(dest);
    }
    // 从src中反序列化出一条Begin日志记录
    void deserialize(const char* src) override {
        LogRecord::deserialize(src);   
    }
    virtual void format_print() override {
        std::cout << "log type in son_function: " << LogTypeStr[log_type_] << "\n";
        LogRecord::format_print();
    }
};

/**
 * commit操作的日志记录
 */
class CommitLogRecord: public LogRecord {
public:
    CommitLogRecord() {
        log_type_ = LogType::commit;
        lsn_ = INVALID_LSN;
        log_tot_len_ = LOG_HEADER_SIZE;
        log_tid_ = INVALID_TXN_ID;
        prev_lsn_ = INVALID_LSN;
    }
    CommitLogRecord(txn_id_t txn_id) : CommitLogRecord() {
        log_tid_ = txn_id;
    }
    void serialize(char* dest) const override {
        LogRecord::serialize(dest);
    }
    void deserialize(const char* src) override {
        LogRecord::deserialize(src);
    }
    void format_print() override {
        printf("commit record\n");
        LogRecord::format_print();
    }
};

/**
 * abort操作的日志记录
 */
class AbortLogRecord: public LogRecord {
public:
    AbortLogRecord() {
        log_type_ = LogType::ABORT;
        lsn_ = INVALID_LSN;
        log_tot_len_ = LOG_HEADER_SIZE;
        log_tid_ = INVALID_TXN_ID;
        prev_lsn_ = INVALID_LSN;
    }
    AbortLogRecord(txn_id_t txn_id) : AbortLogRecord() {
        log_tid_ = txn_id;
    }
    void serialize(char* dest) const override {
        LogRecord::serialize(dest);
    }
    void deserialize(const char* src) override {
        LogRecord::deserialize(src);
    }
    void format_print() override {
        printf("abort record\n");
        LogRecord::format_print();
    }
};

class InsertLogRecord: public LogRecord {
public:
    InsertLogRecord() {
        log_type_ = LogType::INSERT;
        lsn_ = INVALID_LSN;
        log_tot_len_ = LOG_HEADER_SIZE;
        log_tid_ = INVALID_TXN_ID;
        prev_lsn_ = INVALID_LSN;
        table_name_ = nullptr;
    }
    InsertLogRecord(txn_id_t txn_id, RmRecord& insert_value, Rid& rid, std::string table_name) 
        : InsertLogRecord() {
        log_tid_ = txn_id;
        insert_value_ = insert_value;
        rid_ = rid;
        log_tot_len_ += sizeof(int);
        log_tot_len_ += insert_value_.size;
        log_tot_len_ += sizeof(Rid);
        table_name_size_ = table_name.length();
        table_name_ = new char[table_name_size_];
        memcpy(table_name_, table_name.c_str(), table_name_size_);
        log_tot_len_ += sizeof(size_t) + table_name_size_;
    }

    // 析构：释放 table_name_，避免每条 INSERT 日志泄漏（大数据装载时会累积成 MB 级泄漏）
    ~InsertLogRecord() {
        if (table_name_) delete[] table_name_;
    }

    // 把insert日志记录序列化到dest中
    void serialize(char* dest) const override {
        LogRecord::serialize(dest);
        int offset = OFFSET_LOG_DATA;
        memcpy(dest + offset, &insert_value_.size, sizeof(int));
        offset += sizeof(int);
        memcpy(dest + offset, insert_value_.data, insert_value_.size);
        offset += insert_value_.size;
        memcpy(dest + offset, &rid_, sizeof(Rid));
        offset += sizeof(Rid);
        memcpy(dest + offset, &table_name_size_, sizeof(size_t));
        offset += sizeof(size_t);
        memcpy(dest + offset, table_name_, table_name_size_);
    }
    // 从src中反序列化出一条Insert日志记录
    void deserialize(const char* src) override {
        LogRecord::deserialize(src);  
        insert_value_.Deserialize(src + OFFSET_LOG_DATA);
        int offset = OFFSET_LOG_DATA + insert_value_.size + sizeof(int);
        rid_ = *reinterpret_cast<const Rid*>(src + offset);
        offset += sizeof(Rid);
        table_name_size_ = *reinterpret_cast<const size_t*>(src + offset);
        offset += sizeof(size_t);
        if (table_name_) delete[] table_name_;
        table_name_ = new char[table_name_size_];
        memcpy(table_name_, src + offset, table_name_size_);
    }
    void format_print() override {
        printf("insert record\n");
        LogRecord::format_print();
        printf("insert_value: %s\n", insert_value_.data);
        printf("insert rid: %d, %d\n", rid_.page_no, rid_.slot_no);
        printf("table name: %s\n", table_name_);
    }

    RmRecord insert_value_;     // 插入的记录
    Rid rid_;                   // 记录插入的位置
    char* table_name_;          // 插入记录的表名称
    size_t table_name_size_;    // 表名称的大小
};

/**
 * delete操作的日志记录
 */
class DeleteLogRecord: public LogRecord {
public:
    DeleteLogRecord() {
        log_type_ = LogType::DELETE;
        lsn_ = INVALID_LSN;
        log_tot_len_ = LOG_HEADER_SIZE;
        log_tid_ = INVALID_TXN_ID;
        prev_lsn_ = INVALID_LSN;
        table_name_ = nullptr;
    }
    DeleteLogRecord(txn_id_t txn_id, RmRecord& delete_value, Rid& rid, std::string table_name)
        : DeleteLogRecord() {
        log_tid_ = txn_id;
        delete_value_ = delete_value;
        rid_ = rid;
        log_tot_len_ += sizeof(int);           // delete_value_.size
        log_tot_len_ += delete_value_.size;    // delete_value_.data
        log_tot_len_ += sizeof(Rid);           // rid_
        table_name_size_ = table_name.length();
        table_name_ = new char[table_name_size_];
        memcpy(table_name_, table_name.c_str(), table_name_size_);
        log_tot_len_ += sizeof(size_t) + table_name_size_;
    }
    
    ~DeleteLogRecord() {
        if (table_name_) delete[] table_name_;
    }

    void serialize(char* dest) const override {
        LogRecord::serialize(dest);
        int offset = OFFSET_LOG_DATA;
        memcpy(dest + offset, &delete_value_.size, sizeof(int));
        offset += sizeof(int);
        memcpy(dest + offset, delete_value_.data, delete_value_.size);
        offset += delete_value_.size;
        memcpy(dest + offset, &rid_, sizeof(Rid));
        offset += sizeof(Rid);
        memcpy(dest + offset, &table_name_size_, sizeof(size_t));
        offset += sizeof(size_t);
        memcpy(dest + offset, table_name_, table_name_size_);
    }
    
    void deserialize(const char* src) override {
        LogRecord::deserialize(src);
        delete_value_.Deserialize(src + OFFSET_LOG_DATA);
        int offset = OFFSET_LOG_DATA + delete_value_.size + sizeof(int);
        rid_ = *reinterpret_cast<const Rid*>(src + offset);
        offset += sizeof(Rid);
        table_name_size_ = *reinterpret_cast<const size_t*>(src + offset);
        offset += sizeof(size_t);
        if (table_name_) delete[] table_name_;
        table_name_ = new char[table_name_size_];
        memcpy(table_name_, src + offset, table_name_size_);
    }
    
    void format_print() override {
        printf("delete record\n");
        LogRecord::format_print();
        printf("delete rid: %d, %d\n", rid_.page_no, rid_.slot_no);
        printf("table name: %.*s\n", (int)table_name_size_, table_name_);
    }

    RmRecord delete_value_;     // 被删除的记录
    Rid rid_;                   // 记录被删除的位置
    char* table_name_;          // 表名称
    size_t table_name_size_;    // 表名称大小
};

/**
 * update操作的日志记录
 */
class UpdateLogRecord: public LogRecord {
public:
    UpdateLogRecord() {
        log_type_ = LogType::UPDATE;
        lsn_ = INVALID_LSN;
        log_tot_len_ = LOG_HEADER_SIZE;
        log_tid_ = INVALID_TXN_ID;
        prev_lsn_ = INVALID_LSN;
        table_name_ = nullptr;
    }
    UpdateLogRecord(txn_id_t txn_id, RmRecord& old_value, RmRecord& new_value, Rid& rid, std::string table_name)
        : UpdateLogRecord() {
        log_tid_ = txn_id;
        old_value_ = old_value;
        new_value_ = new_value;
        rid_ = rid;
        log_tot_len_ += sizeof(int);           // old_value_.size
        log_tot_len_ += old_value_.size;       // old_value_.data
        log_tot_len_ += sizeof(int);           // new_value_.size
        log_tot_len_ += new_value_.size;       // new_value_.data
        log_tot_len_ += sizeof(Rid);           // rid_
        table_name_size_ = table_name.length();
        table_name_ = new char[table_name_size_];
        memcpy(table_name_, table_name.c_str(), table_name_size_);
        log_tot_len_ += sizeof(size_t) + table_name_size_;
    }
    
    ~UpdateLogRecord() {
        if (table_name_) delete[] table_name_;
    }

    void serialize(char* dest) const override {
        LogRecord::serialize(dest);
        int offset = OFFSET_LOG_DATA;
        // old value
        memcpy(dest + offset, &old_value_.size, sizeof(int));
        offset += sizeof(int);
        memcpy(dest + offset, old_value_.data, old_value_.size);
        offset += old_value_.size;
        // new value
        memcpy(dest + offset, &new_value_.size, sizeof(int));
        offset += sizeof(int);
        memcpy(dest + offset, new_value_.data, new_value_.size);
        offset += new_value_.size;
        // rid
        memcpy(dest + offset, &rid_, sizeof(Rid));
        offset += sizeof(Rid);
        // table name
        memcpy(dest + offset, &table_name_size_, sizeof(size_t));
        offset += sizeof(size_t);
        memcpy(dest + offset, table_name_, table_name_size_);
    }
    
    void deserialize(const char* src) override {
        LogRecord::deserialize(src);
        int offset = OFFSET_LOG_DATA;
        // old value
        old_value_.Deserialize(src + offset);
        offset += sizeof(int) + old_value_.size;
        // new value
        new_value_.Deserialize(src + offset);
        offset += sizeof(int) + new_value_.size;
        // rid
        rid_ = *reinterpret_cast<const Rid*>(src + offset);
        offset += sizeof(Rid);
        // table name
        table_name_size_ = *reinterpret_cast<const size_t*>(src + offset);
        offset += sizeof(size_t);
        if (table_name_) delete[] table_name_;
        table_name_ = new char[table_name_size_];
        memcpy(table_name_, src + offset, table_name_size_);
    }
    
    void format_print() override {
        printf("update record\n");
        LogRecord::format_print();
        printf("update rid: %d, %d\n", rid_.page_no, rid_.slot_no);
        printf("table name: %.*s\n", (int)table_name_size_, table_name_);
    }

    RmRecord old_value_;        // 更新前的记录
    RmRecord new_value_;        // 更新后的记录
    Rid rid_;                   // 记录位置
    char* table_name_;          // 表名称
    size_t table_name_size_;    // 表名称大小
};

/**
 * checkpoint日志记录（静态检查点）
 */
class CheckpointLogRecord: public LogRecord {
public:
    CheckpointLogRecord() {
        log_type_ = LogType::CHECKPOINT;
        lsn_ = INVALID_LSN;
        log_tot_len_ = LOG_HEADER_SIZE;
        log_tid_ = INVALID_TXN_ID;
        prev_lsn_ = INVALID_LSN;
    }
    void serialize(char* dest) const override {
        LogRecord::serialize(dest);
    }
    void deserialize(const char* src) override {
        LogRecord::deserialize(src);
    }
    void format_print() override {
        printf("checkpoint record\n");
        LogRecord::format_print();
    }
};

/* 日志缓冲区，只有一个buffer，因此需要阻塞地去把日志写入缓冲区中 */

class LogBuffer {
public:
    LogBuffer() { 
        offset_ = 0; 
        memset(buffer_, 0, sizeof(buffer_));
    }

    bool is_full(int append_size) {
        if(offset_ + append_size > LOG_BUFFER_SIZE)
            return true;
        return false;
    }

    char buffer_[LOG_BUFFER_SIZE+1];
    int offset_;    // 写入log的offset
};

/* 日志管理器，负责把日志写入日志缓冲区，以及把日志缓冲区中的内容写入磁盘中 */
class LogManager {
public:
    explicit LogManager(DiskManager* disk_manager) : disk_manager_(disk_manager) {
        pending_buffer_.reserve(LOG_BUFFER_SIZE);
        flush_buffer_.reserve(LOG_BUFFER_SIZE);
    }

    lsn_t add_log_to_buffer(LogRecord* log_record);
    void flush_log_to_disk();
    // B2-2：把日志缓冲区刷到目标 LSN 为止（驱逐脏页前调用，WAL-before-page）。
    // 组提交语义下与 flush_log_to_disk() 等价：flush 会等待 persist_lsn_ 越过
    // 调用时刻的 last_appended_lsn_（>= target_lsn，LSN 单调递增）；
    // 目标已持久化时 flush 内部按 persist_lsn_ 早退，零开销跳过。
    void flush_log_to_disk_until(lsn_t target_lsn);
    // B2-2：返回当前已持久化的最大 LSN（供 WAL-safe victim 预判等场景使用）
    lsn_t get_persist_lsn();
    // 原子完成静态检查点的日志侧工作：在持有 latch_ 期间完成
    // "刷日志缓冲 → 记录写入前偏移 → 写入并刷盘 CHECKPOINT 记录"，
    // 返回 CHECKPOINT 记录之后的偏移（恢复时从此处开始扫描）。
    // 必须在锁内完成三步：否则并发事务在"读偏移"与"写 CHECKPOINT 记录"
    // 之间追加日志，会使返回的偏移指向某条日志记录中间，
    // 恢复时 analyze 从错误偏移解析失败、丢日志。
    int write_checkpoint_log();
    // 把日志缓冲区写出并对 WAL 执行 fdatasync（COMMIT 应答前必须调用）。
    // 决赛持久化审计契约：先正字节写入，再同步同一存储对象。
    // 组提交：内部就是 flush_log_to_disk()（persist_lsn_ 早退 + leader/follower
    // 共享同一次 fdatasync）。返回时本事务的 commit record（调用前刚 append）
    // 必已稳定化：target=last_appended_lsn_ >= 本 commit lsn，且 flush 只在
    // persist_lsn_ >= target 后返回。多笔并发提交共享 leader 的一次 write+fdatasync，
    // 消除"每笔 commit 各自 fdatasync 持全局 latch_"的串行化（云端 32 连接
    // 热点写放大下把单批 EXEC_BATCH 拖到 60s 的根因）。
    void flush_and_sync();
    // 崩溃恢复完成后对齐 LSN 计数：global_lsn_ 从 max_lsn+1 起分配，
    // last_appended_lsn_/persist_lsn_ 置为 max_lsn，使重启后的 flush 早退判断
    // 与已持久化日志一致（对齐参考实现 initialize_after_recovery）。
    void initialize_after_recovery(lsn_t max_lsn) {
        std::lock_guard<std::mutex> lock(latch_);
        const lsn_t next = max_lsn == INVALID_LSN ? 0 : max_lsn + 1;
        global_lsn_.store(next);
        last_appended_lsn_ = max_lsn;
        persist_lsn_ = max_lsn;
    }

    // 返回当前日志文件已持久化的字节偏移（即下一条日志将写入的位置）
    int get_persist_offset() {
        std::unique_lock<std::mutex> lock(latch_);
        return disk_manager_->get_log_file_size() + static_cast<int>(pending_buffer_.size());
    }

private:
    std::atomic<lsn_t> global_lsn_{0};  // 全局lsn，递增，用于为每条记录分发lsn
    std::mutex latch_;                  // 保护待刷日志与组提交状态
    std::condition_variable flush_cv_;
    // 组提交双缓冲：add_log_to_buffer 只追加 pending_buffer_（不碰磁盘）；
    // flush 时 leader 把 pending 换入 flush_buffer_ 后在锁外 write+fdatasync，
    // follower 在 flush_cv_ 上等待共享同一次落盘。
    std::vector<char> pending_buffer_;
    std::vector<char> flush_buffer_;
    lsn_t last_appended_lsn_ = INVALID_LSN;  // 已追加但可能未落盘的最后一条 LSN
    lsn_t persist_lsn_ = INVALID_LSN;        // 已稳定化到磁盘的最后一条 LSN
    bool flush_in_progress_ = false;         // 是否有 leader 正在锁外写盘
    std::exception_ptr flush_error_;         // leader 写盘失败时通知所有等待者
    DiskManager* disk_manager_;
}; 
