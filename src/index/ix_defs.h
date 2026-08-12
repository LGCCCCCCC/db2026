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
// 文件作用：B+ 树索引的基础定义：
//   常量 —— IX_NO_PAGE / 墓碑 / 空闲页标记 / 文件页布局（0 文件头、1 叶链头、
//           2 根页、IX_INIT_NUM_PAGES=3 起分配新页）/ IX_MAX_COL_LEN
//   IxFileHdr —— 索引文件头（root_page_、btree_order_、列类型/长度、
//               first_leaf_/last_leaf_，含 serialize/deserialize 持久化）
//   IxPageHdr —— 页头（parent、num_key、is_leaf、prev/next_leaf 叶链指针）
//   Iid —— 索引定位符（页号 + 槽位，扫描游标）
// ============================================================================

#include <vector>

#include "defs.h"
#include "storage/buffer_pool_manager.h"

constexpr int IX_NO_PAGE = -1;
constexpr int IX_PAGE_TOMBSTONE = -2;  // 墓碑叶：已从父节点摘除/等待回收的空叶，扫描需跳过
constexpr int IX_PAGE_DRAINING = -3;   // 排空中的叶：正在被回收（本阶段仅防御性使用）
constexpr int IX_PAGE_FREE = -4;       // 空闲页标记（写入 parent 字段），free list 使用
constexpr int IX_FILE_HDR_PAGE = 0;
constexpr int IX_LEAF_HEADER_PAGE = 1;
constexpr int IX_INIT_ROOT_PAGE = 2;
constexpr int IX_INIT_NUM_PAGES = 3;
constexpr int IX_MAX_COL_LEN = 512;

class IxFileHdr {
public: 
    page_id_t first_free_page_no_;      // 文件中第一个空闲的磁盘页面的页面号
    int num_pages_;                     // 磁盘文件中页面的数量
    page_id_t root_page_;               // B+树根节点对应的页面号
    int col_num_;                       // 索引包含的字段数量
    std::vector<ColType> col_types_;    // 字段的类型
    std::vector<int> col_lens_;         // 字段的长度
    int col_tot_len_;                   // 索引包含的字段的总长度
    int btree_order_;                   // # children per page 每个结点最多可插入的键值对数量
    int keys_size_;                     // keys_size = (btree_order + 1) * col_tot_len
    // first_leaf初始化之后没有进行修改，只不过是在测试文件中遍历叶子结点的时候用了
    page_id_t first_leaf_;              // 首叶节点对应的页号，在上层IxManager的open函数进行初始化，初始化为root page_no
    page_id_t last_leaf_;               // 尾叶节点对应的页号
    int tot_len_;                       // 记录结构体的整体长度

    /** @brief 默认构造：仅清零 tot_len_ 与 col_num_（字段由上层后续填充） */
    IxFileHdr() {
        tot_len_ = col_num_ = 0;
    }

    /**
     * @brief 带参构造：按页布局参数初始化文件头（col_types_/col_lens_ 由调用方 push 填充）
     * @param first_free_page_no 空闲页链表头
     * @param num_pages 磁盘页总数
     * @param root_page 根节点页号
     * @param col_num 索引列数
     * @param col_tot_len 复合键总长
     * @param btree_order 每节点键值对上限
     * @param keys_size keys 区字节数（=(btree_order+1)*col_tot_len）
     * @param first_leaf / last_leaf 叶链首尾页号
     */
    IxFileHdr(page_id_t first_free_page_no, int num_pages, page_id_t root_page, int col_num,
                int col_tot_len, int btree_order, int keys_size, page_id_t first_leaf, page_id_t last_leaf)
                : first_free_page_no_(first_free_page_no), num_pages_(num_pages), root_page_(root_page), col_num_(col_num),
                col_tot_len_(col_tot_len), btree_order_(btree_order), keys_size_(keys_size), first_leaf_(first_leaf), last_leaf_(last_leaf) {
                    tot_len_ = 0;
                } 

    /** @brief 按固定字段 + 每列类型/长度重新计算文件头序列化总长 tot_len_ */
    void update_tot_len() {
        tot_len_ = 0;
        tot_len_ += sizeof(page_id_t) * 4 + sizeof(int) * 6;
        tot_len_ += sizeof(ColType) * col_num_ + sizeof(int) * col_num_;
    }

    /** @brief 将文件头字段按固定布局序列化到 dest（偏移顺序与 deserialize 对称，尾部断言 offset == tot_len_） */
    void serialize(char* dest) {
        int offset = 0;
        memcpy(dest + offset, &tot_len_, sizeof(int));
        offset += sizeof(int);
        memcpy(dest + offset, &first_free_page_no_, sizeof(page_id_t));
        offset += sizeof(page_id_t);
        memcpy(dest + offset, &num_pages_, sizeof(int));
        offset += sizeof(int);
        memcpy(dest + offset, &root_page_, sizeof(page_id_t));
        offset += sizeof(page_id_t);
        memcpy(dest + offset, &col_num_, sizeof(int));
        offset += sizeof(int);
        for(int i = 0; i < col_num_; ++i) {
            memcpy(dest + offset, &col_types_[i], sizeof(ColType));
            offset += sizeof(ColType);
        }
        for(int i = 0; i < col_num_; ++i) {
            memcpy(dest + offset, &col_lens_[i], sizeof(int));
            offset += sizeof(int);
        }
        memcpy(dest + offset, &col_tot_len_, sizeof(int));
        offset += sizeof(int);
        memcpy(dest + offset, &btree_order_, sizeof(int));
        offset += sizeof(int);
        memcpy(dest + offset, &keys_size_, sizeof(int));
        offset += sizeof(int);
        memcpy(dest + offset, &first_leaf_, sizeof(page_id_t));
        offset += sizeof(page_id_t);
        memcpy(dest + offset, &last_leaf_, sizeof(page_id_t));
        offset += sizeof(page_id_t);
        assert(offset == tot_len_);
    }

    /** @brief 从 src 按固定布局反序列化填充文件头（与 serialize 偏移对称，尾部断言 offset == tot_len_） */
    void deserialize(char* src) {
        int offset = 0;
        tot_len_ = *reinterpret_cast<const int*>(src + offset);
        offset += sizeof(int);
        first_free_page_no_ = *reinterpret_cast<const page_id_t*>(src + offset);
        offset += sizeof(int);
        num_pages_ = *reinterpret_cast<const int*>(src + offset);
        offset += sizeof(int);
        root_page_ = *reinterpret_cast<const page_id_t*>(src + offset);
        offset += sizeof(page_id_t);
        col_num_ = *reinterpret_cast<const int*>(src + offset);
        offset += sizeof(int);
        for(int i = 0; i < col_num_; ++i) {
            // col_types_[i] = *reinterpret_cast<const ColType*>(src + offset);
            ColType type = *reinterpret_cast<const ColType*>(src + offset);
            offset += sizeof(ColType);
            col_types_.push_back(type);
        }
        for(int i = 0; i < col_num_; ++i) {
            // col_lens_[i] = *reinterpret_cast<const int*>(src + offset);
            int len = *reinterpret_cast<const int*>(src + offset);
            offset += sizeof(int);
            col_lens_.push_back(len);
        }
        col_tot_len_ = *reinterpret_cast<const int*>(src + offset);
        offset += sizeof(int);
        btree_order_ = *reinterpret_cast<const int*>(src + offset);
        offset += sizeof(int);
        keys_size_ = *reinterpret_cast<const int*>(src + offset);
        offset += sizeof(int);
        first_leaf_ = *reinterpret_cast<const page_id_t*>(src+ offset);
        offset += sizeof(page_id_t);
        last_leaf_ = *reinterpret_cast<const page_id_t*>(src + offset);
        offset += sizeof(page_id_t);
        assert(offset == tot_len_);
    }
};

/**
 * @brief B+ 树节点页头（位于页内 data 区开头，其后依次是 keys 区与 rids 区）
 * next_free_page_no 复用为墓碑/空闲标记（-2 墓碑、-3 排空、-4 空闲，见文件头常量）。
 */
class IxPageHdr {
public:
    page_id_t next_free_page_no;    // unused
    page_id_t parent;               // 父亲节点所在页面的叶号
    int num_key;                    // # current keys (always equals to #child - 1) 已插入的keys数量，key_idx∈[0,num_key)
    bool is_leaf;                   // 是否为叶节点
    page_id_t prev_leaf;            // previous leaf node's page_no, effective only when is_leaf is true
    page_id_t next_leaf;            // next leaf node's page_no, effective only when is_leaf is true
};

/**
 * @brief 索引定位符（页号 + 槽位）：表示"第 page_no 页第 slot_no 个键值对"，
 * 作为扫描游标（IxScan 的 iid_/end_）与 lower/upper_bound 的返回值。
 */
class Iid {
public:
    int page_no;
    int slot_no;

    /** @brief 两个 Iid 相等当且仅当页号与槽位均相等 */
    friend bool operator==(const Iid &x, const Iid &y) { return x.page_no == y.page_no && x.slot_no == y.slot_no; }

    /** @brief 不等判定（== 取反） */
    friend bool operator!=(const Iid &x, const Iid &y) { return !(x == y); }
};