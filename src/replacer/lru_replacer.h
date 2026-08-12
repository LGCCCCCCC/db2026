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
// 文件作用：LRU 页面替换器（LRUReplacer）。LRUlist_ 按最近访问顺序存放
//   unpinned 帧（首部最近使用）+ LRUhash_（帧号 → 链表迭代器，O(1) 移动/删除）。
//   victim 淘汰链表尾部（最久未使用）；pin/unpin 维护链表与哈希（自带去重）。
// 实现见 lru_replacer.cpp。
// ============================================================================

#include <list>
#include <mutex>  
#include <vector>

#include "common/config.h"
#include "replacer/replacer.h"
#include "unordered_map"

/*
LRUReplacer实现了LRU替换策略
*/
class LRUReplacer : public Replacer {
   public:
    /**
     * @description: 创建一个新的LRUReplacer
     * @param {size_t} num_pages LRUReplacer最多需要存储的page数量
     */
    explicit LRUReplacer(size_t num_pages);

    ~LRUReplacer();  // 析构：默认释放链表/哈希

    /** @brief 按 LRU 策略淘汰一个帧（链表尾部最久未用），无可用帧返回 false */
    bool victim(frame_id_t *frame_id);

    /** @brief 固定帧：从 LRU 链表移除（不可被淘汰） */
    void pin(frame_id_t frame_id);

    /** @brief 取消固定帧：加入 LRU 链表首部（最近访问，可被淘汰） */
    void unpin(frame_id_t frame_id);

    /** @return 当前可被淘汰的帧数量 */
    size_t Size();

   private:
    std::mutex latch_;                  // 互斥锁
    std::list<frame_id_t> LRUlist_;     // 按加入的时间顺序存放unpinned pages的frame id，首部表示最近被访问
    std::unordered_map<frame_id_t, std::list<frame_id_t>::iterator> LRUhash_;   // frame_id_t -> unpinned pages的frame id
    size_t max_size_;   // 最大容量（与缓冲池的容量相同）
};
