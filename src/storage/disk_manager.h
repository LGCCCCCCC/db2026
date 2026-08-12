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
// 文件作用：磁盘管理器（DiskManager）。最底层的物理文件操作：
//   write_page / read_page —— 页级读写（lseek + read/write）
//   allocate_page / deallocate_page —— 页分配（页号游标）
//   目录操作：is_dir / create_dir / destroy_dir
//   create_file / open_file / close_file / destroy_file —— 文件生命周期
// 被 BufferPoolManager（缓冲）与 RmFileHandle / IxIndexHandle（持久化）调用。
// 实现见 disk_manager.cpp。
// ============================================================================

#include <fcntl.h>     
#include <sys/stat.h>  
#include <unistd.h>    

#include <atomic>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>
#include <unordered_map>

#include "common/config.h"
#include "errors.h"  

/**
 * @description: DiskManager的作用主要是根据上层的需要对磁盘文件进行操作
 */
class DiskManager {
   public:
    // 构造函数：页分配游标 fd2pageno_ 全部清零
    explicit DiskManager();

    // 析构：默认（打开文件由 close_db 统一关闭）
    ~DiskManager() = default;

    /** @brief 将 num_bytes 字节写入指定文件的第 page_no 页（pwrite，内核原子定位） */
    void write_page(int fd, page_id_t page_no, const char *offset, int num_bytes);

    /** @brief 从指定文件的第 page_no 页读取 num_bytes 字节（pread，缺失部分补零） */
    void read_page(int fd, page_id_t page_no, char *offset, int num_bytes);

    /** @brief 为文件分配一个新页号（游标自增，页号不复用） */
    page_id_t allocate_page(int fd);

    /** @brief 释放页号（当前实现为空操作） */
    void deallocate_page(page_id_t page_id);

    /*目录操作*/
    /** @brief 判断路径是否为目录 */
    bool is_dir(const std::string &path);

    /** @brief 创建目录（mkdir） */
    void create_dir(const std::string &path);

    /** @brief 递归删除目录（rm -r） */
    void destroy_dir(const std::string &path);

    /*文件操作*/
    /** @brief 判断路径是否为普通文件 */
    bool is_file(const std::string &path);

    /** @brief 创建文件（O_CREAT|O_EXCL，已存在抛 FileExistsError） */
    void create_file(const std::string &path);

    /** @brief 删除文件（未关闭抛 FileNotClosedError） */
    void destroy_file(const std::string &path);

    /** @brief 打开文件并登记到 fd 映射表（已打开则直接返回原 fd） */
    int open_file(const std::string &path);

    /** @brief 关闭文件并从 fd 映射表移除 */
    void close_file(int fd);

    /** @brief 获取文件大小（字节），stat 失败返回 -1 */
    int get_file_size(const std::string &file_name);

    /** @brief 由文件句柄反查文件路径 */
    std::string get_file_name(int fd);

    /** @brief 由文件路径查文件句柄（未打开则先 open_file） */
    int get_file_fd(const std::string &file_name);

    /*日志操作*/
    /** @brief 从 WAL 文件 offset 处读取 size 字节，超过文件末尾返回 -1 */
    int read_log(char *log_data, int size, int offset);

    /** @brief 追加写 WAL 文件（循环写出防短写） */
    void write_log(char *log_data, int size);

    // 对 WAL 文件执行可核验的稳定化操作（fdatasync）。
    // 决赛强制要求：COMMIT 成功应答前，对应 commit record 必须已被同一 ACK 窗口内的
    // 稳定化操作覆盖。返回 true 表示同步成功。
    bool sync_log();

    // 截断 WAL 日志文件到 0 字节（正常关闭时调用）。
    // 正常关闭（close_db）已将所有脏页落盘，WAL 不再需要；截断可避免下次启动
    // 重复重放陈旧日志，也让崩溃恢复只在真正崩溃后发生。
    void truncate_log();

    /** @brief 设置 WAL 日志文件句柄 */
    void SetLogFd(int log_fd) { log_fd_ = log_fd; }

    /** @brief 获取 WAL 日志文件句柄 */
    int GetLogFd() { return log_fd_; }
    
    // 获取日志文件当前大小（用于检查点）
    int get_log_file_size() {
        if (log_fd_ == -1) return 0;
        return lseek(log_fd_, 0, SEEK_END);
    }

    // 获取日志文件当前大小（int64 版本，自动 checkpoint 的 WAL 增量判断用——
    // 长时间运行 WAL 可超过 2GB，int 版本会溢出截断）
    int64_t get_log_file_size64() {
        if (log_fd_ == -1) return 0;
        return static_cast<int64_t>(lseek(log_fd_, 0, SEEK_END));
    }

    /**
     * @description: 设置文件已经分配的页面个数
     * @param {int} fd 文件对应的文件句柄
     * @param {int} start_page_no 已经分配的页面个数，即文件接下来从start_page_no开始分配页面编号
     */
    void set_fd2pageno(int fd, int start_page_no) { fd2pageno_[fd] = start_page_no; }

    /**
     * @description: 获得文件目前已分配的页面个数，即如果文件要分配一个新页面，需要从fd2pagenp_[fd]开始分配
     * @return {page_id_t} 已分配的页面个数 
     * @param {int} fd 文件对应的句柄
     */
    page_id_t get_fd2pageno(int fd) { return fd2pageno_[fd]; }

    static constexpr int MAX_FD = 8192;

   private:
    // 文件打开列表，用于记录文件是否被打开
    std::unordered_map<std::string, int> path2fd_;  //<Page文件磁盘路径,Page fd>哈希表
    std::unordered_map<int, std::string> fd2path_;  //<Page fd,Page文件磁盘路径>哈希表

    int log_fd_ = -1;                             // WAL日志文件的文件句柄，默认为-1，代表未打开日志文件
    std::atomic<page_id_t> fd2pageno_[MAX_FD]{};  // 文件中已经分配的页面个数，初始值为0
};