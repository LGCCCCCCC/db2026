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
// 文件作用：存储层页面定义：
//   PageId —— 页标识（文件描述符 fd + 页号）
//   Page   —— 缓冲池页帧（data 区 + 读写锁 + pin 计数 + dirty 标记，
//              由 BufferPoolManager 管理生命周期）
// ============================================================================

#include <shared_mutex>

#include "common/config.h"

/**
 * @description: 存储层每个Page的id的声明
 */
struct PageId {
    int fd;  //  Page所在的磁盘文件开启后的文件描述符, 来定位打开的文件在内存中的位置
    page_id_t page_no = INVALID_PAGE_ID;

    /** @brief 判等：fd 与页号均相同 */
    friend bool operator==(const PageId &x, const PageId &y) { return x.fd == y.fd && x.page_no == y.page_no; }

    /** @brief 排序：先比 fd，再比页号（供 std::map/set 使用） */
    bool operator<(const PageId& x) const {
        if(fd < x.fd) return true;
        return page_no < x.page_no;
    }

    /** @brief 生成调试用字符串 "{fd: x page_no: y}" */
    std::string toString() {
        return "{fd: " + std::to_string(fd) + " page_no: " + std::to_string(page_no) + "}"; 
    }

    /** @brief 编码为 64 位整型（fd 高 16 位 | 页号低 16 位）：哈希/定位用 */
    inline int64_t Get() const {
        return (static_cast<int64_t>(fd << 16) | page_no);
    }
};

// PageId的自定义哈希算法, 用于构建unordered_map<PageId, frame_id_t, PageIdHash>
struct PageIdHash {
    size_t operator()(const PageId &x) const { return (x.fd << 16) | x.page_no; }
};

template <>
struct std::hash<PageId> {
    size_t operator()(const PageId &obj) const { return std::hash<int64_t>()(obj.Get()); }
};

/**
 * @description: Page类声明, Page是RMDB数据块的单位、是负责数据操作Record模块的操作对象，
 * Page对象在磁盘上有文件存储, 若在Buffer中则有帧偏移, 并非特指Buffer或Disk上的数据
 */
class Page {
    friend class BufferPoolManager;

   public:
    
    // 构造函数：将 data_ 清零（PAGE_SIZE 字节），id_/dirty/pin 取默认值
    Page() { reset_memory(); }

    // 析构：默认（data_ 随对象内存释放）
    ~Page() = default;

    /** @return 该页对应的 PageId（fd + 页号） */
    PageId get_page_id() const { return id_; }

    /** @return 页数据区指针（读写 data_ 前应持有 r_latch/w_latch） */
    inline char *get_data() { return data_; }

    /** @return 页是否被标记为脏（需写回磁盘） */
    bool is_dirty() const { return is_dirty_; }

    static constexpr size_t OFFSET_PAGE_START = 0;
    static constexpr size_t OFFSET_LSN = 0;
    // B2-2：页首 8 字节存该页最近一次修改对应的 WAL LSN（get_page_lsn/set_page_lsn）。
    // 页头区域必须让出 LSN 的 8 字节——记录页 RmPageHdr 从 data_+OFFSET_PAGE_HDR 起映射，
    // 驱逐脏页时按 flush_log_to_disk_until(page_lsn) 只刷该页对应的日志段（ page.h）。
    static constexpr size_t OFFSET_PAGE_HDR = sizeof(lsn_t);

    /** @brief 读取页首 8 字节的 redo LSN（本页最近一次修改对应的 WAL LSN） */
    inline lsn_t get_page_lsn() { return *reinterpret_cast<lsn_t *>(get_data() + OFFSET_LSN) ; }

    /** @brief 写入页首 8 字节的 redo LSN（写路径生成 WAL 后立即调用） */
    inline void set_page_lsn(lsn_t page_lsn) { memcpy(get_data() + OFFSET_LSN, &page_lsn, sizeof(lsn_t)); }

    // B1b 页级 latch：读路径持共享锁（读读并行），写路径持排他锁（读写互斥）。
    // 锁顺序保证：任何"锁 → 解锁 → unpin"，锁持有期 ⊂ pin 持有期。
    /** @brief 取共享锁（读路径：读读并行） */
    void r_latch() { page_latch_.lock_shared(); }

    /** @brief 放共享锁 */
    void r_unlatch() { page_latch_.unlock_shared(); }

    /** @brief 取排他锁（写路径：读写互斥） */
    void w_latch() { page_latch_.lock(); }

    /** @brief 放排他锁 */
    void w_unlatch() { page_latch_.unlock(); }

   private:
    void reset_memory() { memset(data_, OFFSET_PAGE_START, PAGE_SIZE); }  // 将data_的PAGE_SIZE个字节填充为0

    /** page的唯一标识符 */
    PageId id_;

    /** The actual data that is stored within a page.
     *  该页面在bufferPool中的偏移地址
     */
    char data_[PAGE_SIZE] = {};

    /** 脏页判断 */
    bool is_dirty_ = false;

    /** The pin count of this page. */
    int pin_count_ = 0;

    /** B1b 页级读写锁：保护页面 data_ 的内容互斥（帧稳定性由缓冲池 pin 计数保证） */
    mutable std::shared_mutex page_latch_;
};