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

// ============================================================================
// 文件头注释（2026 备赛注释工程：仅增加注释，未改动任何代码）
// ----------------------------------------------------------------------------
// 文件作用：日志管理器（LogManager）与日志记录定义。
//   LogType 枚举 + LogRecord 基类（序列化/反序列化/打印）及子类
//   （Begin/Commit/Abort/Insert/Delete/Update/CheckPoint 日志记录）；
//   LogManager 负责 LSN 分配、日志缓冲、组提交刷盘（writer 线程）、
//   WAL 先行（flush_log_to_disk* 按页 LSN 精确刷段）与持久化 LSN 维护。
// 日志格式偏移常量见 log_defs.h；实现见 log_manager.cpp。
// ============================================================================

#include <mutex>
#include <thread>
#include <vector>
#include <iostream>
#include <atomic>
#include <condition_variable>
#include <exception>
#include <shared_mutex>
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
    // 默认构造：类型=begin，LSN/事务ID/prev_lsn 均置 INVALID
    BeginLogRecord() {
        log_type_ = LogType::begin;
        lsn_ = INVALID_LSN;
        log_tot_len_ = LOG_HEADER_SIZE;
        log_tid_ = INVALID_TXN_ID;
        prev_lsn_ = INVALID_LSN;
    }
    // 指定事务的 begin 日志构造（事务开始标记）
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
    // 打印 begin 日志（调试用）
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
    // 默认构造：类型=commit，LSN/事务ID/prev_lsn 均置 INVALID
    CommitLogRecord() {
        log_type_ = LogType::commit;
        lsn_ = INVALID_LSN;
        log_tot_len_ = LOG_HEADER_SIZE;
        log_tid_ = INVALID_TXN_ID;
        prev_lsn_ = INVALID_LSN;
    }
    // 指定事务的 commit 日志构造（提交标记）
    CommitLogRecord(txn_id_t txn_id) : CommitLogRecord() {
        log_tid_ = txn_id;
    }
    // 序列化 commit 日志（仅头部字段，无数据区）
    void serialize(char* dest) const override {
        LogRecord::serialize(dest);
    }
    // 反序列化 commit 日志
    void deserialize(const char* src) override {
        LogRecord::deserialize(src);
    }
    // 打印 commit 日志（调试用）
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
    // 默认构造：类型=ABORT，LSN/事务ID/prev_lsn 均置 INVALID
    AbortLogRecord() {
        log_type_ = LogType::ABORT;
        lsn_ = INVALID_LSN;
        log_tot_len_ = LOG_HEADER_SIZE;
        log_tid_ = INVALID_TXN_ID;
        prev_lsn_ = INVALID_LSN;
    }
    // 指定事务的 abort 日志构造（回滚标记）
    AbortLogRecord(txn_id_t txn_id) : AbortLogRecord() {
        log_tid_ = txn_id;
    }
    // 序列化 abort 日志（仅头部字段，无数据区）
    void serialize(char* dest) const override {
        LogRecord::serialize(dest);
    }
    // 反序列化 abort 日志
    void deserialize(const char* src) override {
        LogRecord::deserialize(src);
    }
    // 打印 abort 日志（调试用）
    void format_print() override {
        printf("abort record\n");
        LogRecord::format_print();
    }
};

class InsertLogRecord: public LogRecord {
public:
    // 默认构造：类型=INSERT，数据字段置空（table_name_=nullptr）
    InsertLogRecord() {
        log_type_ = LogType::INSERT;
        lsn_ = INVALID_LSN;
        log_tot_len_ = LOG_HEADER_SIZE;
        log_tid_ = INVALID_TXN_ID;
        prev_lsn_ = INVALID_LSN;
        table_name_ = nullptr;
    }
    // 指定事务/记录/表名的插入日志构造：按 (记录数据 + Rid + 表名) 计算总长并拷贝表名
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
    // 打印 insert 日志（调试用）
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
    // 默认构造：类型=DELETE，数据字段置空（table_name_=nullptr）
    DeleteLogRecord() {
        log_type_ = LogType::DELETE;
        lsn_ = INVALID_LSN;
        log_tot_len_ = LOG_HEADER_SIZE;
        log_tid_ = INVALID_TXN_ID;
        prev_lsn_ = INVALID_LSN;
        table_name_ = nullptr;
    }
    // 指定事务/被删记录/位置/表名的删除日志构造：按 (记录 + Rid + 表名) 计算总长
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

    // 序列化 delete 日志（旧值记录 + Rid + 表名）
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
    
    // 反序列化 delete 日志（先旧值后 rid 后表名）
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
    
    // 打印 delete 日志（调试用）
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
    // 默认构造：类型=UPDATE，数据字段置空（table_name_=nullptr）
    UpdateLogRecord() {
        log_type_ = LogType::UPDATE;
        lsn_ = INVALID_LSN;
        log_tot_len_ = LOG_HEADER_SIZE;
        log_tid_ = INVALID_TXN_ID;
        prev_lsn_ = INVALID_LSN;
        table_name_ = nullptr;
    }
    // 指定事务/旧值/新值/位置/表名的更新日志构造：按 (新旧值 + Rid + 表名) 计算总长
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

    // 序列化 update 日志（old value + new value + Rid + 表名）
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
    
    // 反序列化 update 日志（顺序：旧值 → 新值 → rid → 表名）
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
    
    // 打印 update 日志（调试用）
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
    // 默认构造：类型=CHECKPOINT，LSN/事务ID/prev_lsn 均置 INVALID
    CheckpointLogRecord() {
        log_type_ = LogType::CHECKPOINT;
        lsn_ = INVALID_LSN;
        log_tot_len_ = LOG_HEADER_SIZE;
        log_tid_ = INVALID_TXN_ID;
        prev_lsn_ = INVALID_LSN;
    }
    // 序列化 checkpoint 日志（仅头部字段，无数据区）
    void serialize(char* dest) const override {
        LogRecord::serialize(dest);
    }
    // 反序列化 checkpoint 日志
    void deserialize(const char* src) override {
        LogRecord::deserialize(src);
    }
    // 打印 checkpoint 日志（调试用）
    void format_print() override {
        printf("checkpoint record\n");
        LogRecord::format_print();
    }
};

/* 日志缓冲区，只有一个buffer，因此需要阻塞地去把日志写入缓冲区中 */

class LogBuffer {
public:
    // 构造函数：偏移清零，缓冲区整块置零
    LogBuffer() { 
        offset_ = 0; 
        memset(buffer_, 0, sizeof(buffer_));
    }

    // 判断追加 append_size 字节后是否会超出缓冲上限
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
    // 构造函数：预分配双缓冲，启动后台 writer 线程
    explicit LogManager(DiskManager* disk_manager);
    // 析构：先刷尽未落盘日志，再停止并回收后台 writer 线程
    ~LogManager();

    /** @brief 把日志记录追加进待刷缓冲区并分发 LSN（缓冲满时先触发一次落盘） */
    lsn_t add_log_to_buffer(LogRecord* log_record);

    /** @brief 把待刷缓冲区全部落盘并 fdatasync（立即刷，非组提交） */
    void flush_log_to_disk();
    // B2-2：把日志缓冲区刷到目标 LSN 为止（驱逐脏页前调用，WAL-before-page）。
    // 组提交语义下与 flush_log_to_disk() 等价：flush 会等待 persist_lsn_ 越过
    // 调用时刻的 last_appended_lsn_（>= target_lsn，LSN 单调递增）；
    // 目标已持久化时 flush 内部按 persist_lsn_ 早退，零开销跳过。
    void flush_log_to_disk_until(lsn_t target_lsn);
    // B2-2：返回当前已持久化的最大 LSN（供 WAL-safe victim 预判等场景使用）
    lsn_t get_persist_lsn();
    // 原子完成静态检查点的日志侧工作：在持有 latch_ 期间完成
    // "刷日志缓冲 → 记录写入前偏移 → 追加 CHECKPOINT 记录"，
    // 随后解锁由后台 writer 线程对 CHECKPOINT 记录 write_log + fdatasync
    // （对齐 add_log_to_buffer + flush_log_to_disk，避免 CHECKPOINT
    // 直写盘且不 fdatasync、SIGKILL 打断留下中部损坏记录），
    // 返回 CHECKPOINT 记录之后的偏移（恢复时从此处开始扫描）。
    // 读偏移与追加 CHECKPOINT 记录必须在锁内原子完成：否则并发事务在
    // 两者之间追加日志，会使返回的偏移指向某条日志记录中间，
    // 恢复时 analyze 从错误偏移解析失败、丢日志。
    int write_checkpoint_log();
    // 把日志缓冲区写出并对 WAL 执行 fdatasync（COMMIT 应答前必须调用）。
    // 决赛持久化审计契约：先正字节写入，再同步同一存储对象。
    // 后台 writer 组提交：内部即 request_flush_and_wait(last_appended_lsn_,
    // group_commit=true)——向后台 writer 线程发出刷盘请求（含等待窗累积同批
    // committer），本线程在 flush_cv_ 上等待 persist_lsn_ 越过目标后返回。
    // 返回时本事务的 commit record（调用前刚 append）必已稳定化：多笔并发提交
    // 共享 writer 的一次 write+fdatasync（默认凑 8 人 / 100us 等待窗），fdatasync
    // 由后台线程执行，提交线程不再占用 leader 执行路径（云端慢盘上把单批
    // EXEC_BATCH 拖到 60s 的根因）。
    void flush_and_sync();
    // 后台 writer 组提交请求（核心接口）：
    //   - target_lsn 已持久化（<= persist_lsn_）则立即返回（零同步）；
    //   - 否则登记 requested_lsn_ = max(requested, target)，group_commit=true 时
    //     计入 group_waiter_count_（writer 用其判断是否凑齐目标人数），
    //     group_commit=false 时置 immediate_flush_requested_（绕过等待窗立即刷），
    //     随后在 flush_cv_ 上等待 target 持久化（flush_error_ 时抛 I/O 异常）。
    //   - 写盘 + fdatasync 一律由后台 writer 线程执行，本函数只做请求 + 等待。
    void request_flush_and_wait(lsn_t target_lsn, bool group_commit);
    // 崩溃恢复完成后对齐 LSN 计数：global_lsn_ 从 max_lsn+1 起分配，
    // last_appended_lsn_/persist_lsn_ 置为 max_lsn，使重启后的 flush 早退判断
    // 与已持久化日志一致（对齐 initialize_after_recovery）。
    void initialize_after_recovery(lsn_t max_lsn) {
        std::lock_guard<std::mutex> lock(latch_);
        const lsn_t next = max_lsn == INVALID_LSN ? 0 : max_lsn + 1;
        global_lsn_.store(next);
        last_appended_lsn_ = max_lsn;
        persist_lsn_ = max_lsn;
        requested_lsn_ = INVALID_LSN;
        immediate_flush_requested_ = false;
    }

    // 返回日志逻辑末尾的 64 位偏移（磁盘文件大小 + 待刷缓冲字节数），即下一条日志
    // 将写入的位置。供自动 checkpoint 的 WAL 增量阈值判断——长时间运行 WAL 可超过
    // 2GB，int 版本会溢出截断。
    int64_t get_persist_offset() {
        std::unique_lock<std::mutex> lock(latch_);
        return disk_manager_->get_log_file_size64() +
               static_cast<int64_t>(pending_buffer_.size());
    }

    // ===== 写路径 / 检查点 屏障（修复 WAL-before-page 竞态）=====
    // 写执行器在 [物理写 → WAL 追加 → 设页 LSN] 期间持共享锁；静态检查点在
    // [刷日志缓冲 → 刷全部脏页 → 写 db.log.ckpt] 期间持独占锁。二者互斥，
    // 杜绝"脏页先落盘而对应 WAL 记录尚未追加"的窗口——SIGKILL 后恢复看不到
    // 该日志、无法撤销未提交物理写（post-crash COUNT 多行的根因）。
    void lock_write_barrier_shared() { write_barrier_.lock_shared(); }
    void unlock_write_barrier_shared() { write_barrier_.unlock_shared(); }
    std::shared_mutex& checkpoint_barrier() { return write_barrier_; }

private:
    // 后台 writer 主循环：等待刷盘请求（含组提交等待窗），交换双缓冲后在【锁外】
    // 执行 write_log + sync_log，更新 persist_lsn_ 并唤醒所有等待者（对齐
    //  的 writer_loop + group_waiter_count）。
    void writer_loop() noexcept;
    // 在持有 latch_ 时检查后台 writer 的 I/O 错误并重新抛出（writer 出错后所有
    // 追加/等待路径都必须失败，避免丢失持久化保证）。
    void rethrow_writer_error_unlocked() const;

    std::atomic<lsn_t> global_lsn_{0};  // 全局lsn，递增，用于为每条记录分发lsn
    std::mutex latch_;                  // 保护待刷日志与组提交状态
    std::condition_variable flush_cv_;  // 等待者（提交线程）就绪信号：persist 越过 target
    // 组提交双缓冲：add_log_to_buffer 只追加 pending_buffer_（不碰磁盘）；
    // writer 把 pending 换入 flush_buffer_ 后在锁外 write+fdatasync，
    // 提交线程在 flush_cv_ 上等待共享同一次落盘。
    std::vector<char> pending_buffer_;
    std::vector<char> flush_buffer_;
    lsn_t last_appended_lsn_ = INVALID_LSN;  // 已追加但可能未落盘的最后一条 LSN
    lsn_t persist_lsn_ = INVALID_LSN;        // 已稳定化到磁盘的最后一条 LSN
    bool flush_in_progress_ = false;         // 是否有 writer 正在锁外写盘
    std::exception_ptr flush_error_;         // writer 写盘失败时通知所有等待者
    DiskManager* disk_manager_;

    // 后台 writer 组提交状态（对齐  writer_loop / group_waiter_count）
    std::thread writer_thread_;              // 专职 WAL 落盘线程
    std::atomic<bool> stop_writer_{false};   // 析构时置位，writer 排空后退出
    std::condition_variable writer_cv_;      // 唤醒 writer 处理新请求
    lsn_t requested_lsn_ = INVALID_LSN;      // 请求方要求持久化的最高 LSN（<= 则已满足）
    size_t group_waiter_count_ = 0;          // 等待本次组提交的提交线程数（凑够即刷）
    bool immediate_flush_requested_ = false; // WAL-before-page 等场景：绕过等待窗立即刷
    // 写路径 vs 检查点屏障（见上方 lock_write_barrier_shared / checkpoint_barrier）
    std::shared_mutex write_barrier_;
};

/**
 * 写路径屏障守卫（RAII）
 * 构造时若传入非空 LogManager 则获取共享屏障锁，析构时释放。写执行器用它在
 * [物理写 → WAL 追加 → 设页 LSN] 全段保持与 STATIC_CHECKPOINT 独占屏障互斥；
 * 多个写事务之间共享锁可并发，不牺牲写并发度。允许传入 nullptr（非事务 /
 * 无日志路径静默跳过）。
 */
class WriteBarrierGuard {
public:
    // 构造：非空 mgr 时获取写路径共享屏障锁（与 STATIC_CHECKPOINT 独占屏障互斥）
    explicit WriteBarrierGuard(LogManager* mgr) : mgr_(mgr) {
        if (mgr_ != nullptr) {
            mgr_->lock_write_barrier_shared();
        }
    }
    // 析构：释放写路径共享屏障锁
    ~WriteBarrierGuard() {
        if (mgr_ != nullptr) {
            mgr_->unlock_write_barrier_shared();
        }
    }
    WriteBarrierGuard(const WriteBarrierGuard&) = delete;
    WriteBarrierGuard& operator=(const WriteBarrierGuard&) = delete;

private:
    LogManager* mgr_;
}; 
