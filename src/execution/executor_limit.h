/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2. */

#pragma once
// ============================================================================
// 文件头注释（2026 线下功能题备赛专用，仅增加注释，未改动任何代码）
// ----------------------------------------------------------------------------
// 文件作用：LIMIT 执行器。只输出子执行器的前 n 行（LIMIT 行数在构造时给定）。
//
// 涉及章节（《2026年线下功能题完整修改方案.md》）：
//   第 0.3.4 节 —— 新增 null_flags() 直接转发（return prev_->null_flags()）
// ============================================================================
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
    // 构造：绑定子执行器与行数上限，计数器清零
    LimitExecutor(std::unique_ptr<AbstractExecutor> prev, size_t limit)
        : prev_(std::move(prev)), limit_(limit), count_(0) {}

    // 开始迭代：重置计数器并初始化子执行器
    void beginTuple() override {
        count_ = 0;
        prev_->beginTuple();
    }

    // 推进：计数器加一并透传子执行器
    void nextTuple() override {
        ++count_;
        prev_->nextTuple();
    }

    // 返回当前行（透传子执行器）
    std::unique_ptr<RmRecord> Next() override {
        return prev_->Next();
    }

    // 当前行 RID（透传子执行器）
    Rid& rid() override { return prev_->rid(); }

    // 迭代结束：达到上限或子执行器结束
    bool is_end() const override {
        return count_ >= limit_ || prev_->is_end();
    }

    // 输出列 = 子执行器输出列
    const std::vector<ColMeta>& cols() const override {
        return prev_->cols();
    }

    // 输出元组长度 = 子执行器元组长度
    size_t tupleLen() const override {
        return prev_->tupleLen();
    }

    // 执行器类型名
    std::string getType() { return "LimitExecutor"; }
};
