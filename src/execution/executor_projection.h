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
// 文件头注释（2026 线下功能题备赛专用，仅增加注释，未改动任何代码）
// ----------------------------------------------------------------------------
// 文件作用：投影执行器（Projection）。按 sel_idxs_ 从输入行抽取列组成输出行，
//   并处理 AS 别名（输出列名）。
//
// 涉及章节（《2026年线下功能题完整修改方案.md》）：
//   第 0.3.1 节 —— 新增 null_flags() 重映射：输出列 i ← 输入列 sel_idxs_[i]
//                 的 NULL 标记透传（外连接/空集聚合输出的必经链路）
// ============================================================================
#include "execution_defs.h"
#include "execution_manager.h"
#include "executor_abstract.h"
#include "index/ix.h"
#include "system/sm.h"

class ProjectionExecutor : public AbstractExecutor {
   private:
    std::unique_ptr<AbstractExecutor> prev_;        // 投影节点的儿子节点
    std::vector<ColMeta> cols_;                     // 需要投影的字段
    size_t len_;                                    // 字段总长度
    std::vector<size_t> sel_idxs_;
    std::unique_ptr<RmRecord> current_proj_rec_;    // 缓存当前投影后的记录

   public:
    // 构造：绑定子执行器与投影列；在子执行器输出列中定位各列，
    // 按投影顺序重排列元数据并计算输出元组长
    ProjectionExecutor(std::unique_ptr<AbstractExecutor> prev, const std::vector<TabCol> &sel_cols) {
        prev_ = std::move(prev);

        size_t curr_offset = 0;
        auto &prev_cols = prev_->cols();
        for (auto &sel_col : sel_cols) {
            auto pos = get_col(prev_cols, sel_col);
            sel_idxs_.push_back(pos - prev_cols.begin());
            auto col = *pos;
            col.offset = curr_offset;
            curr_offset += col.len;
            cols_.push_back(col);
        }
        len_ = curr_offset;
    }

    // 开始迭代：子执行器取首行并投影缓存
    void beginTuple() override {
        prev_->beginTuple();
        current_proj_rec_ = nullptr;
        if (!prev_->is_end()) {
            auto prev_rec = prev_->Next();
            if (prev_rec != nullptr) {
                current_proj_rec_ = make_proj_record(prev_rec.get());
            }
        }
    }

    // 推进：子执行器取下一条并投影缓存
    void nextTuple() override {
        prev_->nextTuple();
        current_proj_rec_ = nullptr;
        if (!prev_->is_end()) {
            auto prev_rec = prev_->Next();
            if (prev_rec != nullptr) {
                current_proj_rec_ = make_proj_record(prev_rec.get());
            }
        }
    }

    // 返回当前投影记录（拷贝返回，保留缓存供多次访问）
    std::unique_ptr<RmRecord> Next() override {
        if (current_proj_rec_ == nullptr) {
            return nullptr;
        }
        // 返回拷贝，保留缓存以便 NLJ 等多次访问同一行时不出错
        // （NLJ 每次调用 Next() 后立即使用数据，不需要持久保留，但 move 语义会清空缓存）
        return std::make_unique<RmRecord>(*current_proj_rec_);
    }
    
    // 迭代结束 = 子执行器迭代结束
    bool is_end() const override {
        return prev_->is_end();
    }
    
    // 输出元组长度
    size_t tupleLen() const override {
        return len_;
    }
    
    // 输出列 = 投影重排后的列（含新 offset）
    const std::vector<ColMeta> &cols() const override {
        return cols_;
    }

    // 当前行 RID（投影不持有物理 RID，返回抽象占位）
    Rid &rid() override { return _abstract_rid; }

   private:
    // 构造投影记录：按 sel_idxs_ 从输入行逐列 memcpy 到投影行新 offset
    std::unique_ptr<RmRecord> make_proj_record(const RmRecord* prev_rec) {
        auto &prev_cols = prev_->cols();
        auto proj_rec = std::make_unique<RmRecord>(len_);
        for (size_t i = 0; i < sel_idxs_.size(); i++) {
            size_t prev_idx = sel_idxs_[i];
            auto &prev_col = prev_cols[prev_idx];
            auto &proj_col = cols_[i];
            memcpy(proj_rec->data + proj_col.offset, prev_rec->data + prev_col.offset, proj_col.len);
        }
        return proj_rec;
    }
};