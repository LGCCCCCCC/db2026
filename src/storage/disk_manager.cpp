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
// 文件作用：DiskManager 实现。封装 POSIX 文件 I/O：
//   页读写（write_page/read_page 含 pread/pwrite 语义）、页号分配、
//   数据库目录/文件创建删除。错误处理统一抛 errors.h 异常。
// 声明见 storage/disk_manager.h。
// ============================================================================

#include "storage/disk_manager.h"

#include <assert.h>    // for assert
#include <errno.h>     // for errno / EINTR
#include <string.h>    // for memset
#include <sys/stat.h>  // for stat
#include <unistd.h>    // for lseek / fdatasync

#include "defs.h"

// 构造函数：清零全部文件的页分配游标（fd2pageno_）
DiskManager::DiskManager() { memset(fd2pageno_, 0, MAX_FD * (sizeof(std::atomic<page_id_t>) / sizeof(char))); }

/**
 * @description: 将数据写入文件的指定磁盘页面中
 * @param {int} fd 磁盘文件的文件句柄
 * @param {page_id_t} page_no 写入目标页面的page_id
 * @param {char} *offset 要写入磁盘的数据
 * @param {int} num_bytes 要写入磁盘的数据大小
 */
void DiskManager::write_page(int fd, page_id_t page_no, const char *offset, int num_bytes) {
    // 使用 pwrite 而非 lseek+write：偏移量作为参数由内核原子定位，
    // 避免并发线程（BPM 不同帧驱逐/落盘）交错执行 lseek/write 导致
    // 数据写入错误的页偏移（页面内容静默损坏 → 点查 0 行的候选根因）。
    //   的 write_page 实现。
    off_t file_offset = static_cast<off_t>(page_no) * PAGE_SIZE;
    int written = 0;
    while (written < num_bytes) {
        ssize_t bytes_written = pwrite(fd, offset + written, num_bytes - written, file_offset + written);
        if (bytes_written > 0) {
            written += static_cast<int>(bytes_written);
            continue;
        }
        if (bytes_written < 0 && errno == EINTR) {
            continue;
        }
        throw InternalError("DiskManager::write_page Error");
    }
}

/**
 * @description: 读取文件中指定编号的页面中的部分数据到内存中
 * @param {int} fd 磁盘文件的文件句柄
 * @param {page_id_t} page_no 指定的页面编号
 * @param {char} *offset 读取的内容写入到offset中
 * @param {int} num_bytes 读取的数据量大小
 */
void DiskManager::read_page(int fd, page_id_t page_no, char *offset, int num_bytes) {
    // 使用 pread 而非 lseek+read：偏移量作为参数由内核原子定位，
    // 避免并发线程交错执行 lseek/read 读到错误的页偏移。。
    off_t file_offset = static_cast<off_t>(page_no) * PAGE_SIZE;
    int total = 0;
    while (total < num_bytes) {
        ssize_t bytes_read = pread(fd, offset + total, num_bytes - total, file_offset + total);
        if (bytes_read > 0) {
            total += static_cast<int>(bytes_read);
            continue;
        }
        if (bytes_read == 0) {
            break;
        }
        if (bytes_read < 0 && errno == EINTR) {
            continue;
        }
        throw UnixError();
    }
    if (total < num_bytes) {
        // 两种情况：
        //   1) total == 0：页面位于物理文件末尾之后（该页从未写入过数据）；
        //   2) 0 < total < num_bytes：页面"部分存在"（文件大小恰好落在该页中间，
        //      如整页写入只完成了一部分便崩溃）。
        // 二者都按稀疏文件语义把缺失部分补零返回，而不是抛异常。崩溃恢复时会遇到
        // "文件头声称页面存在、但数据未落盘"的页面（如崩溃前刚分配、尚未刷盘的新页），
        // 此时全零页是唯一合理的内容——redo 读取后按 bitmap 全空判断该 slot 空闲并
        // 重新插入记录（自愈），避免整条 INSERT 日志被外层 catch 吞掉导致已提交行永久丢失。
        memset(offset + total, 0, num_bytes - total);
    }
}

/**
 * @description: 分配一个新的页号
 * @return {page_id_t} 分配的新页号
 * @param {int} fd 指定文件的文件句柄
 */
page_id_t DiskManager::allocate_page(int fd) {
    // 简单的自增分配策略，指定文件的页面编号加1
    assert(fd >= 0 && fd < MAX_FD);
    return fd2pageno_[fd]++;
}

// 释放页号：当前为空实现（页号不复用，文件头 num_pages 只增不减）
void DiskManager::deallocate_page(__attribute__((unused)) page_id_t page_id) {}

// 判断路径是否为目录（stat + S_ISDIR）
bool DiskManager::is_dir(const std::string& path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

// 创建目录（mkdir，失败抛 UnixError）
void DiskManager::create_dir(const std::string &path) {
    // Create a subdirectory
    std::string cmd = "mkdir " + path;
    if (system(cmd.c_str()) < 0) {  // 创建一个名为path的目录
        throw UnixError();
    }
}

// 递归删除目录（rm -r，失败抛 UnixError）
void DiskManager::destroy_dir(const std::string &path) {
    std::string cmd = "rm -r " + path;
    if (system(cmd.c_str()) < 0) {
        throw UnixError();
    }
}

/**
 * @description: 判断指定路径文件是否存在
 * @return {bool} 若指定路径文件存在则返回true 
 * @param {string} &path 指定路径文件
 */
bool DiskManager::is_file(const std::string &path) {
    // 用struct stat获取文件信息
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

/**
 * @description: 用于创建指定路径文件
 * @return {*}
 * @param {string} &path
 */
void DiskManager::create_file(const std::string &path) {
    // Todo:
    // 调用open()函数，使用O_CREAT模式
    // 注意不能重复创建相同文件
    if (is_file(path)) {
        throw FileExistsError(path);
    }
    int fd = open(path.c_str(), O_CREAT | O_EXCL, S_IRUSR | S_IWUSR);
    if (fd == -1) {
        throw UnixError();
    }
    close(fd);
}

/**
 * @description: 删除指定路径的文件
 * @param {string} &path 文件所在路径
 */
void DiskManager::destroy_file(const std::string &path) {
    // Todo:
    // 调用unlink()函数
    // 注意不能删除未关闭的文件
    if (!is_file(path)) {
        throw FileNotFoundError(path);
    }
    if (path2fd_.count(path) != 0) {
        throw FileNotClosedError(path);
    }
    if (unlink(path.c_str()) != 0) {
        throw UnixError();
    }
}


/**
 * @description: 打开指定路径文件 
 * @return {int} 返回打开的文件的文件句柄
 * @param {string} &path 文件所在路径
 */
int DiskManager::open_file(const std::string &path) {
    // Todo:
    // 调用open()函数，使用O_RDWR模式
    // 注意不能重复打开相同文件，并且需要更新文件打开列表
    if (path2fd_.count(path) != 0) {
        return path2fd_[path];
    }
    int fd = open(path.c_str(), O_RDWR);
    if (fd == -1) {
        throw FileNotFoundError(path);
    }
    path2fd_[path] = fd;
    fd2path_[fd] = path;
    return fd;
}

/**
 * @description:用于关闭指定路径文件 
 * @param {int} fd 打开的文件的文件句柄
 */
void DiskManager::close_file(int fd) {
    // Todo:
    // 调用close()函数
    // 注意不能关闭未打开的文件，并且需要更新文件打开列表
    if (fd2path_.count(fd) == 0) {
        throw FileNotOpenError(fd);
    }
    std::string path = fd2path_[fd];
    fd2path_.erase(fd);
    path2fd_.erase(path);
    if (close(fd) != 0) {
        throw UnixError();
    }
}


/**
 * @description: 获得文件的大小
 * @return {int} 文件的大小
 * @param {string} &file_name 文件名
 */
int DiskManager::get_file_size(const std::string &file_name) {
    struct stat stat_buf;
    int rc = stat(file_name.c_str(), &stat_buf);
    return rc == 0 ? stat_buf.st_size : -1;
}

/**
 * @description: 根据文件句柄获得文件名
 * @return {string} 文件句柄对应文件的文件名
 * @param {int} fd 文件句柄
 */
std::string DiskManager::get_file_name(int fd) {
    if (!fd2path_.count(fd)) {
        throw FileNotOpenError(fd);
    }
    return fd2path_[fd];
}

/**
 * @description:  获得文件名对应的文件句柄
 * @return {int} 文件句柄
 * @param {string} &file_name 文件名
 */
int DiskManager::get_file_fd(const std::string &file_name) {
    if (!path2fd_.count(file_name)) {
        return open_file(file_name);
    }
    return path2fd_[file_name];
}


/**
 * @description:  读取日志文件内容
 * @return {int} 返回读取的数据量，若为-1说明读取数据的起始位置超过了文件大小
 * @param {char} *log_data 读取内容到log_data中
 * @param {int} size 读取的数据量大小
 * @param {int} offset 读取的内容在文件中的位置
 */
int DiskManager::read_log(char *log_data, int size, int offset) {
    // read log file from the previous end
    if (log_fd_ == -1) {
        log_fd_ = open_file(LOG_FILE_NAME);
    }
    int file_size = get_file_size(LOG_FILE_NAME);
    if (offset > file_size) {
        return -1;
    }

    size = std::min(size, file_size - offset);
    if(size == 0) return 0;
    lseek(log_fd_, offset, SEEK_SET);
    ssize_t bytes_read = read(log_fd_, log_data, size);
    assert(bytes_read == size);
    return bytes_read;
}


/**
 * @description: 写日志内容
 * @param {char} *log_data 要写入的日志内容
 * @param {int} size 要写入的内容大小
 */
void DiskManager::write_log(char *log_data, int size) {
    if (log_fd_ == -1) {
        log_fd_ = open_file(LOG_FILE_NAME);
    }
    if (size <= 0) {
        return;   // 零字节写入不构成有效稳定化证据，直接跳过
    }

    // write from the file_end；必须循环写出，防止短写
    lseek(log_fd_, 0, SEEK_END);
    ssize_t written = 0;
    while (written < size) {
        ssize_t w = write(log_fd_, log_data + written, size - written);
        if (w < 0) {
            if (errno == EINTR) continue;
            throw UnixError();
        }
        written += w;
    }
}

/**
 * @description: 对 WAL 文件执行 fdatasync，把此前的正字节写入稳定化到磁盘。
 * 决赛审计契约要求：同一 ACK 窗口内先在 WAL 上产生返回值 > 0 的新写入，
 * 再由作用于同一存储对象的可核验同步操作覆盖该写入。
 */
bool DiskManager::sync_log() {
    if (log_fd_ == -1) {
        return false;
    }
    while (fdatasync(log_fd_) != 0) {
        if (errno == EINTR) continue;
        return false;
    }
    return true;
}

void DiskManager::truncate_log() {
    if (log_fd_ == -1) {
        log_fd_ = open_file(LOG_FILE_NAME);
    }
    if (ftruncate(log_fd_, 0) != 0) {
        throw UnixError();
    }
    lseek(log_fd_, 0, SEEK_SET);
}