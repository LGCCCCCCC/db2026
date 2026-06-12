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

    std::unique_ptr<RmRecord> Next() override {
        if (current_proj_rec_ == nullptr) {
            return nullptr;
        }
        // 返回拷贝，保留缓存以便 NLJ 等多次访问同一行时不出错
        // （NLJ 每次调用 Next() 后立即使用数据，不需要持久保留，但 move 语义会清空缓存）
        return std::make_unique<RmRecord>(*current_proj_rec_);
    }
    
    bool is_end() const override {
        return prev_->is_end();
    }
    
    size_t tupleLen() const override {
        return len_;
    }
    
    const std::vector<ColMeta> &cols() const override {
        return cols_;
    }

    Rid &rid() override { return _abstract_rid; }

   private:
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