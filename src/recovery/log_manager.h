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
#include <condition_variable>
#include <functional>
#include <atomic>
#include <vector>
#include <iostream>
#include "log_defs.h"
#include "common/config.h"
#include "record/rm_defs.h"

// 组提交期间释放全局执行锁的钩子（线程局部，由连接层 execute_core 注册）。
// 参数 acquire=false 表示释放 g_execute_mutex，acquire=true 表示重新获取。
// 目的：fdatasync 与组内等待必须发生在全局执行锁之外，否则其他连接无法并发
// 推进到自己的 commit 并加入同一次组刷盘，组提交会退化为一笔 commit 一次 fsync。
using FlushYieldHook = std::function<void(bool acquire)>;
extern thread_local FlushYieldHook g_flush_yield_hook;

// 提交时释放写意向的钩子（线程局部，由连接层 execute_core 注册）。
// TransactionManager::commit 在分配 commit_ts、提交 MVCC 版本、移出活跃集之后、
// 组提交 fdatasync 之前调用。目的：热点行写意向把整批事务（含 COMMIT 的 fdatasync）
// 串行化，使组提交退化为"每笔 commit 一次 fdatasync"（探针实测吞吐塌 3 倍、
// p99=800ms=intent 超时预算）。先在内存中完成 MVCC 提交再释放意向，可保证下一个
// 争抢同一热点 key 的事务快照（start_ts）晚于本事务 commit_ts、不触发 WW 冲突，
// 同时让多个事务并发进入 flush_and_sync 汇入同一轮组提交刷盘。
using IntentReleaseHook = std::function<void()>;
extern thread_local IntentReleaseHook g_intent_release_hook;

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
        flushed_offset_ = 0; 
        memset(buffer_, 0, sizeof(buffer_));
    }

    bool is_full(int append_size) {
        if(offset_ + append_size > LOG_BUFFER_SIZE)
            return true;
        return false;
    }

    char buffer_[LOG_BUFFER_SIZE+1];
    int offset_;         // 写入log的offset
    int flushed_offset_; // 已刷到磁盘的offset：刷盘只写 [flushed_offset_, offset_)
};

/* 日志管理器，负责把日志写入日志缓冲区，以及把日志缓冲区中的内容写入磁盘中 */
class LogManager {
public:
    LogManager(DiskManager* disk_manager) { disk_manager_ = disk_manager; persist_lsn_ = INVALID_LSN; }
    
    lsn_t add_log_to_buffer(LogRecord* log_record);
    void flush_log_to_disk();
    // 把日志缓冲区写出并对 WAL 执行 fdatasync（COMMIT 应答前必须调用）。
    // 决赛持久化审计契约：先正字节写入，再同步同一存储对象。
    //
    // 组提交：wait_lsn 是本调用方已写入缓冲区的 commit record 的 lsn。
    // 多个并发 commit 线程会合并进同一轮 write + fdatasync，各自等到
    // flushed_lsn_ >= 自己的 wait_lsn 才返回（每个事务在自己 ACK 前都确认
    // 同步完成，不破坏审计契约）。wait_lsn == INVALID_LSN 时只保证完成一轮
    // 刷盘（关库/恢复收尾用），不等待特定记录。
    void flush_and_sync(lsn_t wait_lsn = INVALID_LSN);

    LogBuffer* get_log_buffer() { return &log_buffer_; }
    
    // 返回当前日志文件已持久化的字节偏移（即下一条日志将写入的位置）
    int get_persist_offset() {
        std::unique_lock<std::mutex> lock(latch_);
        return disk_manager_->get_log_file_size() + log_buffer_.offset_;
    }

    // 返回已持久化（写入 WAL 文件，未必 fdatasync）的最大 lsn。
    // 供缓冲池页 LSN 屏障使用：page_lsn <= persist_lsn 说明该页的全部 WAL 记录已落盘，
    // 淘汰该脏页时无需再刷日志缓冲（SIGKILL 崩溃模型下 write 已足够，进程死亡不丢内核页缓存）。
    lsn_t get_persist_lsn() {
        std::unique_lock<std::mutex> lock(latch_);
        return persist_lsn_;
    }

private:
    // 组提交的核心刷盘：持 latch_ 快照缓冲区分一帧 write，再对同一 WAL 做
    // fdatasync，并把已稳定化的最新 lsn 记入 flushed_lsn_。由组内 leader 在
    // 不持有 gc_mutex_ 的情况下调用。
    void do_flush_and_sync_impl();

    std::atomic<lsn_t> global_lsn_{0};  // 全局lsn，递增，用于为每条记录分发lsn
    std::mutex latch_;                  // 用于对log_buffer_的互斥访问
    LogBuffer log_buffer_;              // 日志缓冲区
    lsn_t persist_lsn_;                 // 记录已经持久化到磁盘中的最后一条日志的日志号
    DiskManager* disk_manager_;

    // —— 组提交状态 ——
    std::mutex gc_mutex_;               // 组提交的进入/等待互斥
    std::condition_variable gc_cv_;     // 等待本轮刷盘完成
    bool active_flush_ = false;         // 当前是否已有线程在执行刷盘
    std::atomic<lsn_t> flushed_lsn_{INVALID_LSN};  // 已 fdatasync 稳定的最大 lsn

    // 刷盘执行互斥：do_flush_and_sync_impl 的 write+sync 必须互斥（write_log 是
    // lseek+write，非原子 append，并发写盘会交错损坏 WAL）。该锁只串行化磁盘
    // 写，不阻塞 add_log_to_buffer（后者只碰 latch_ 保护的 log_buffer_），
    // 因此慢磁盘不会把新事务的 BEGIN/COMMIT 卡死。
    std::mutex fsync_mutex_;
}; 
