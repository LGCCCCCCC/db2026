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
// 文件作用：记录层公共定义：
//   RmRecord —— 定长记录（data 字节流 + size），全库记录的统一载体
//   Rid      —— 记录位置（页号 + 槽号）
//   TupleMeta —— MVCC 元组元数据（时间戳 + 删除标记）
//   RmFileHdr —— 数据文件头（record_size / first_free_page_no 等）
//   常量：RM_FILE_HDR_PAGE=0、RM_FIRST_RECORD_PAGE=1、RM_MAX_RECORD_SIZE=512
// ============================================================================

#include "defs.h"
#include "storage/buffer_pool_manager.h"

constexpr int RM_NO_PAGE = -1;
constexpr int RM_FILE_HDR_PAGE = 0;
constexpr int RM_FIRST_RECORD_PAGE = 1;
constexpr int RM_MAX_RECORD_SIZE = 512;

struct TupleMeta {
    timestamp_t ts_;
    bool is_deleted_;

    /** @brief 判等：时间戳与删除标记均相同 */
    friend auto operator==(const TupleMeta &a, const TupleMeta &b) {
        return a.ts_ == b.ts_ && a.is_deleted_ == b.is_deleted_;
    }

    /** @brief 判不等（== 取反） */
    friend auto operator!=(const TupleMeta &a, const TupleMeta &b) { return !(a == b); }
};

/* 文件头，记录表数据文件的元信息，写入磁盘中文件的第0号页面 */
struct RmFileHdr {
    int record_size;            // 表中每条记录的大小，由于不包含变长字段，因此当前字段初始化后保持不变
    int num_pages;              // 文件中分配的页面个数（初始化为1）
    int num_records_per_page;   // 每个页面最多能存储的元组个数
    int first_free_page_no;     // 文件中当前第一个包含空闲空间的页面号（初始化为-1）
    int bitmap_size;            // 每个页面bitmap大小
};

/* 表数据文件中每个页面的页头，记录每个页面的元信息 */
struct RmPageHdr {
    int next_free_page_no;  // 当前页面满了之后，下一个包含空闲空间的页面号（初始化为-1）
    int num_records;        // 当前页面中当前已经存储的记录个数（初始化为0）
};

/* 表中的记录 */
struct RmRecord {
    char* data;  // 记录的数据
    int size;    // 记录的大小
    bool allocated_ = false;    // 是否已经为数据分配空间

    // 默认构造：空记录（data=nullptr，size 未初始化，allocated_=false）
    RmRecord() = default;

    // 拷贝构造：深拷贝 data 缓冲（size 字节）
    RmRecord(const RmRecord& other) {
        size = other.size;
        data = new char[size];
        memcpy(data, other.data, size);
        allocated_ = true;
    };


    // 拷贝赋值：深拷贝 data 缓冲（size 字节）
    RmRecord &operator=(const RmRecord& other) {
        size = other.size;
        data = new char[size];
        memcpy(data, other.data, size);
        allocated_ = true;
        return *this;
    };

    // 移动语义：指针偷窃 O(1)，供 vector<RecordVersion> 的 erase/扩容搬移使用。
    // 原实现无移动构造/移动赋值，std::vector::erase(remove_if) 回退到深拷贝
    // （new[]+memcpy+delete[] 每元素），MVCC 版本链擦除路径（abort_versions /
    // commit_versions / gc_one_rid）在热点行长链上付出 O(链长×记录大小) 的
    // 分配拷贝代价，是版本管理热点的最大单一来源。
    RmRecord(RmRecord&& other) noexcept {
        size = other.size;
        data = other.data;
        allocated_ = other.allocated_;
        other.size = 0;
        other.data = nullptr;
        other.allocated_ = false;
    }

    RmRecord &operator=(RmRecord&& other) noexcept {
        if (this == &other) return *this;
        if (allocated_) delete[] data;
        size = other.size;
        data = other.data;
        allocated_ = other.allocated_;
        other.size = 0;
        other.data = nullptr;
        other.allocated_ = false;
        return *this;
    }

    // 按指定大小分配记录缓冲（内容未初始化）
    RmRecord(int size_) {
        size = size_;
        data = new char[size_];
        allocated_ = true;
    }

    // 按指定大小分配并拷贝 data_ 的内容
    RmRecord(int size_, char* data_) {
        size = size_;
        data = new char[size_];
        memcpy(data, data_, size_);
        allocated_ = true;
    }

    /** @brief 用 data_ 覆盖记录内容（size 字节，不改变大小） */
    void SetData(char* data_) {
        memcpy(data, data_, size);
    }

    /** @brief 反序列化：首 4 字节为 size，随后为记录数据 */
    void Deserialize(const char* data_) {
        size = *reinterpret_cast<const int*>(data_);
        if(allocated_) {
            delete[] data;
        }
        data = new char[size];
        memcpy(data, data_ + sizeof(int), size);
    }

    // 析构：释放 data 缓冲（仅当 allocated_ 标记为已分配时）
    ~RmRecord() {
        if(allocated_) {
            delete[] data;
        }
        allocated_ = false;
        data = nullptr;
    }
};
