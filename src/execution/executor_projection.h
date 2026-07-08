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
    std::unique_ptr<RmRecord> cur_record_ = nullptr;
    bool end_ = true;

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

    void fetchNextValidRecord()
    {
        end_ = prev_->is_end();
        if(end_)
        {
            cur_record_ = nullptr;
            return;
        }
        cur_record_ = prev_->Next();
        if (!cur_record_) 
            end_ = true;
    }

    void beginTuple() override {
        prev_->beginTuple();
        end_ = prev_->is_end();
        fetchNextValidRecord();
    }

    void nextTuple() override {
        if(end_)
            return;
        prev_->nextTuple();
        fetchNextValidRecord();
    }

    std::unique_ptr<RmRecord> Next() override {
        if(end_)
            return nullptr;

        auto pro_rec = std::make_unique<RmRecord>(len_);
        for (size_t i = 0; i < cols_.size(); i++)
        {
            size_t idx = sel_idxs_[i];
            auto &col = cols_[i];
            auto &prev_col = prev_->cols()[idx];

            memcpy(pro_rec->data + col.offset,
                   cur_record_->data + prev_col.offset,
                   col.len);
        }

        return pro_rec;
    }

    Rid &rid() override { return prev_->rid(); }

    bool is_end() const override { return end_; }

    size_t tupleLen() const override { return len_; }

    std::string getType() override { return "ProjectionExecutor"; }

    const std::vector<ColMeta> &cols() const override { return cols_; }
};
