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
// 文件: executor_Intersect.h（Intersect 执行器）
// 模块: execution（查询执行，题目六"Intersect"）
// 职责: 实现 SQL 的 Intersect / Intersect ALL 语义：
//       - 将多个子执行器（各分支 SELECT）的结果合并为一个输出；
//       - 各分支按输出列逐列做类型统一转换（INT->FLOAT、CHAR(n)->CHAR(max(n,m))）；
//       - Intersect ALL（is_all_=true）保留全部行含重复；Intersect（is_all_=false）排序去重。
// 依赖: execution_defs.h / execution_manager.h / executor_abstract.h（AbstractExecutor 基类）
//       index/ix.h / system/sm.h
// ============================================================================
#pragma once

#include "execution_defs.h"
#include "execution_manager.h"
#include "executor_abstract.h"
#include "index/ix.h"
#include "system/sm.h"
#include <vector>
#include <set>
#include <string>
#include <cstring>
#include <algorithm>
#include <iostream>

// ============================================================================
// 【类名】IntersectExecutor
// 【职责】合并多个子执行器的结果并按要求去重：
//        - 先在各子执行器 beginTuple() 后全量收集所有元组；
//        - 按输出列元信息 output_cols_ 逐列做类型统一转换，得到统一的输出记录；
//        - is_all_ = false（Intersect）时基于排序去重，is_all_ = true（Intersect ALL）不去重；
//        - 最后通过迭代器模式逐条输出 results_ 中的记录。
// 【核心成员】
//   children_     : 子执行器列表（每个子执行器代表 Intersect 的一个分支 SELECT）；
//   output_cols_  : 输出列元信息（类型/长度已统一后的列集合）；
//   output_len_   : 输出记录长度（字节数，类型统一后由上层算好传入）；
//   results_      : 收集并（可选）去重后的结果集，内存中全量物化；
//   current_idx_  : 当前输出位置（results_ 的下标游标）；
//   is_end_       : 迭代结束标志；
//   is_all_       : true = Intersect ALL（不去重），false = Intersect（排序去重）。
// 【关键设计】
//   - 阻塞式执行：beginTuple() 一次性完成"收集 → 类型转换 → 排序去重"全部工作，
//     之后 nextTuple()/Next() 只是数组下标游标移动，代价很小；
//   - 类型转换只做了 INT->FLOAT 与反向两种数值提升（FLOAT->INT 理论上不应出现），
//     字符串仅按两者长度的较小值拷贝（长度不同时按输出列长度对齐）；
//   - 去重依赖 compare_records() 按所有输出列逐列比较（INT/FLOAT 数值比较、STRING
//     按字节 memcmp），排序后相邻重复行用 std::unique 剔除；
//   - 需要包含 <algorithm> 以使用 std::sort/std::unique（已由上层 include 提供）。
// 【使用方式】构造时传入子执行器列表、统一后的输出列与输出长度及 is_all 标志；
//             beginTuple() 完成全量计算，随后交替 nextTuple()/Next() 读取结果。
// 【修改注意】若新增类型（如 DATE），需在 beginTuple() 的类型转换处与 compare_records()
//             的 switch 中同步补充；is_all_ = true 时跳过排序可避免不必要的开销。
// ============================================================================
/**
 * IntersectExecutor: 先去重再取交集    # 合并多个子执行器的结果并去重
 * 
 * 实现策略：
 * 1. 在 beginTuple() 中从所有子执行器收集元组
 * 2. 进行类型转换（INT->FLOAT, CHAR(n)->CHAR(max(n,m))）
 * 3. 基于排序去重
 * 4. 通过迭代器模式输出去重后的结果
 */
class IntersectExecutor : public AbstractExecutor {
   private:
    std::vector<std::unique_ptr<AbstractExecutor>> children_;  // 子执行器列表
    std::vector<ColMeta> output_cols_;                         // 输出列元信息（统一类型后）
    size_t output_len_;                                        // 输出记录长度
    
    std::vector<std::unique_ptr<RmRecord>> results_;           // 去重后的结果集
    size_t current_idx_;                                       // 当前遍历位置
    bool is_end_;                                              // 是否结束
    bool is_all_;                                              // Intersect ALL（不去重）

   public:
    // 【功能】构造函数：接收子执行器列表、统一后的输出列与输出长度、是否 ALL 标志。
    // 【参数】children：各分支子执行器（unique_ptr 接管所有权）；output_cols：统一类型后的
    //         输出列；output_len：输出记录长度（字节数）；is_all：true 表示 Intersect ALL。
    // 【流程】依次保存成员；初始将 is_end_ 置为 true（尚未 beginTuple()，无输出），
    //         current_idx_ 置 0，待 beginTuple() 完成收集后置为有效状态。
    IntersectExecutor(std::vector<std::unique_ptr<AbstractExecutor>> children,
                  std::vector<ColMeta> output_cols,
                  size_t output_len,
                  bool is_all = false)
        : children_(std::move(children)),
          output_cols_(std::move(output_cols)),
          output_len_(output_len),
          current_idx_(0),
          is_end_(true),
          is_all_(is_all) {}

    // 【功能】初始化迭代：全量收集所有子执行器的元组并（可选）去重，为输出做好准备。
    // 【流程】1) 清空 results_ 并把游标归零；
    //         2) 依次对每个子执行器 beginTuple() 后全量遍历：取出一条记录，按 output_cols_
    //            逐列做类型转换拷入统一输出格式（同类型直接拷贝、INT->FLOAT / FLOAT->INT
    //            数值转换），转换后的记录加入 results_；
    //         3) 若为 Intersect（!is_all_）且结果非空：先按 compare_records() 排序，
    //            再用 std::unique 剔除相邻重复记录；
    //         4) 最后把游标复位，并根据 results_ 是否为空设置 is_end_。
    void beginTuple() override {
        results_.clear();
        current_idx_ = 0;

        std::cerr << "[IntersectExecutor] beginTuple(): children=" << children_.size()
                  << ", output_len=" << output_len_ << ", is_all=" << is_all_ << std::endl;

        // 第 1 步：全量收集每个分支的记录，转换为统一输出格式，并做分支内去重
        std::vector<std::vector<std::unique_ptr<RmRecord>>> branch_sets;
        for (size_t child_idx = 0; child_idx < children_.size(); child_idx++) {
            auto& child = children_[child_idx];
            const auto& child_cols = child->cols();

            std::vector<std::unique_ptr<RmRecord>> one_set;
            child->beginTuple();
            while (!child->is_end()) {
                auto rec = child->Next();
                if (rec == nullptr) break;

                // 将记录转换为统一的输出格式
                auto unified_rec = std::make_unique<RmRecord>(output_len_);
                memset(unified_rec->data, 0, output_len_);

                for (size_t col_idx = 0; col_idx < output_cols_.size(); col_idx++) {
                    const auto& out_col = output_cols_[col_idx];
                    const auto& src_col = child_cols[col_idx];

                    // 进行类型转换
                    if (src_col.type == out_col.type) {
                        // 类型相同，直接拷贝
                        int copy_len = std::min(src_col.len, out_col.len);
                        memcpy(unified_rec->data + out_col.offset,
                               rec->data + src_col.offset, copy_len);
                    } else if (src_col.type == TYPE_INT && out_col.type == TYPE_FLOAT) {
                        // INT -> FLOAT 转换
                        int int_val = *(int*)(rec->data + src_col.offset);
                        float float_val = static_cast<float>(int_val);
                        memcpy(unified_rec->data + out_col.offset, &float_val, sizeof(float));
                    } else if (src_col.type == TYPE_FLOAT && out_col.type == TYPE_INT) {
                        // FLOAT -> INT (不应该出现，因为提升方向是 INT->FLOAT)
                        float float_val = *(float*)(rec->data + src_col.offset);
                        int int_val = static_cast<int>(float_val);
                        memcpy(unified_rec->data + out_col.offset, &int_val, sizeof(int));
                    }
                }

                one_set.push_back(std::move(unified_rec));
                child->nextTuple();
            }
            std::cerr << "[IntersectExecutor]   分支 " << child_idx
                      << " 原始行数 = " << one_set.size() << std::endl;

            // 分支内去重：先排序，再用 unique + erase 真正剔除重复
            std::sort(one_set.begin(), one_set.end(),
                [&](const std::unique_ptr<RmRecord>& a, const std::unique_ptr<RmRecord>& b) {
                    return compare_records(a.get(), b.get()) < 0;
                });
            auto dedup_end = std::unique(one_set.begin(), one_set.end(),
                [&](const std::unique_ptr<RmRecord>& a, const std::unique_ptr<RmRecord>& b) {
                    return compare_records(a.get(), b.get()) == 0;
                });
            one_set.erase(dedup_end, one_set.end());
            std::cerr << "[IntersectExecutor]   分支 " << child_idx
                      << " 去重后行数 = " << one_set.size() << std::endl;

            branch_sets.push_back(std::move(one_set));
        }

        // 第 2 步：集合间求交。以第一个分支为基准，与其余分支做双指针求交
        // （前提：两边都已按 compare_records 升序排序）。
        // 注意：Intersect ALL（is_all_=true）需要按出现次数取各分支最小值，本实现暂未支持。
        if (branch_sets.empty()) {
            std::cerr << "[IntersectExecutor] 无子执行器，结果为空" << std::endl;
            is_end_ = true;
            return;
        }

        results_ = std::move(branch_sets[0]);
        for (size_t k = 1; k < branch_sets.size() && !results_.empty(); k++) {
            std::vector<std::unique_ptr<RmRecord>> inter;
            size_t i = 0, j = 0;
            while (i < results_.size() && j < branch_sets[k].size()) {
                int cmp = compare_records(results_[i].get(), branch_sets[k][j].get());
                if (cmp < 0) {
                    i++;
                } else if (cmp > 0) {
                    j++;
                } else {
                    inter.push_back(std::move(results_[i]));
                    i++;
                    j++;
                }
            }
            std::cerr << "[IntersectExecutor]   与分支 " << k
                      << " 求交后行数 = " << inter.size() << std::endl;
            results_ = std::move(inter);
        }

        current_idx_ = 0;
        is_end_ = results_.empty();
        std::cerr << "[IntersectExecutor] 最终结果行数 = " << results_.size() << std::endl;
        for (size_t i = 0; i < results_.size() && i < 20; i++) {
            std::cerr << "[IntersectExecutor]   result[" << i << "] = ";
            debug_print_record(results_[i].get());
            std::cerr << std::endl;
        }
    }

    // 【功能】推进迭代：输出游标后移一位，越过末尾则置 is_end_。
    // 【说明】由于结果已全量物化在 results_ 中，这里只是数组下标 +1 的轻量操作。
    void nextTuple() override {
        current_idx_++;
        if (current_idx_ >= results_.size()) {
            is_end_ = true;
        }
    }

    // 【功能】取出当前位置的输出记录（深拷贝一份返回）。
    // 【说明】已结束或游标越界时返回 nullptr；返回的是拷贝，调用方持有独立所有权。
    std::unique_ptr<RmRecord> Next() override {
        if (is_end_ || current_idx_ >= results_.size()) {
            return nullptr;
        }
        return std::make_unique<RmRecord>(*results_[current_idx_]);
    }

    // 【功能】返回当前记录的行标识（基类提供的占位 rid，本执行器未维护物理位置）。
    Rid& rid() override { return _abstract_rid; }

    // 【功能】判断迭代是否已结束（无更多输出记录）。
    bool is_end() const override { return is_end_; }

    // 【功能】返回输出列元信息（统一类型后的列集合）。
    const std::vector<ColMeta>& cols() const override { return output_cols_; }

    // 【功能】返回输出记录长度（字节数）。
    size_t tupleLen() const override { return output_len_; }

    // 【功能】返回执行器类型名。
    std::string getType() { return "IntersectExecutor"; }

   private:
    // 【功能】调试用：把一条统一格式记录的各列值打印到 stderr。
    // 【参数】rec：待打印的记录（按 output_cols_ 逐列读取）。
    // 【说明】STRING 列会去掉末尾的 '\0' 与空格，便于阅读。
    void debug_print_record(const RmRecord* rec) {
        std::cerr << "{";
        for (size_t i = 0; i < output_cols_.size(); i++) {
            const auto& col = output_cols_[i];
            if (i > 0) std::cerr << ", ";
            switch (col.type) {
                case TYPE_INT:
                    std::cerr << *(int*)(rec->data + col.offset);
                    break;
                case TYPE_FLOAT:
                    std::cerr << *(float*)(rec->data + col.offset);
                    break;
                case TYPE_STRING: {
                    std::string s(rec->data + col.offset, col.len);
                    while (!s.empty() && (s.back() == '\0' || s.back() == ' ')) s.pop_back();
                    std::cerr << s;
                    break;
                }
                default:
                    std::cerr << "?";
            }
        }
        std::cerr << "}";
    }

    // 【功能】比较两条记录的大小，作为排序/去重的比较函数（按所有输出列逐列比较）。
    // 【参数】a/b：待比较的两条统一格式记录。
    // 【流程】遍历 output_cols_：INT/FLOAT 按数值比较，STRING 按字节 memcmp；
    //         遇到第一列不等即返回其比较结果（-1/0/1）；全部相等返回 0。
    /**
     * 比较两条记录（按所有列逐列比较）
     * 返回值 < 0: a < b, == 0: a == b, > 0: a > b
     */
    int compare_records(const RmRecord* a, const RmRecord* b) {
        for (const auto& col : output_cols_) {
            int cmp = 0;
            switch (col.type) {
                case TYPE_INT: {
                    int va = *(int*)(a->data + col.offset);
                    int vb = *(int*)(b->data + col.offset);
                    cmp = (va < vb) ? -1 : ((va > vb) ? 1 : 0);
                    break;
                }
                case TYPE_FLOAT: {
                    float va = *(float*)(a->data + col.offset);
                    float vb = *(float*)(b->data + col.offset);
                    cmp = (va < vb) ? -1 : ((va > vb) ? 1 : 0);
                    break;
                }
                case TYPE_STRING: {
                    cmp = memcmp(a->data + col.offset, b->data + col.offset, col.len);
                    break;
                }
            }
            if (cmp != 0) return cmp;
        }
        return 0;
    }
};
