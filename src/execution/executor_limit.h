/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2. */

#pragma once
#include <string>
#include "execution_defs.h"
#include "execution_manager.h"
#include "executor_abstract.h"
#include "index/ix.h"
#include "system/sm.h"

/**
 * LimitExecutor: 支持 LIMIT n，只输出前 n 条记录
 */
class LimitExecutor : public AbstractExecutor {
   private:
    std::unique_ptr<AbstractExecutor> prev_;
    size_t limit_;        // 最多输出行数
    size_t count_;        // 当前已输出行数

   public:
    LimitExecutor(std::unique_ptr<AbstractExecutor> prev, size_t limit)
        : prev_(std::move(prev)), limit_(limit), count_(0) {}

    void beginTuple() override {
        count_ = 0;
        prev_->beginTuple();
    }

    void nextTuple() override {
        ++count_;
        prev_->nextTuple();
    }

    std::unique_ptr<RmRecord> Next() override {
        return prev_->Next();
    }

    Rid& rid() override { return prev_->rid(); }

    bool is_end() const override {
        return count_ >= limit_ || prev_->is_end();
    }

    const std::vector<ColMeta>& cols() const override {
        return prev_->cols();
    }

    size_t tupleLen() const override {
        return prev_->tupleLen();
    }

    std::string getType() { return "LimitExecutor"; }
};
