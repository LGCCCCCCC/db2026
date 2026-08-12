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
// 文件作用：结果集打印器（RecordPrinter）。按定宽列输出表头/分隔线/行数据到
//   Context 的输出缓冲（data_send_ + offset_，支持 Wire Protocol 文本发送与
//   ellipsis 截断），供 DML / 查询执行器展示结果。
// ============================================================================

#include <cassert>
#include <iostream>
#include <iomanip>
#include <string>
#include <sstream>
#include "common/context.h"
#include "common/config.h"

#define RECORD_COUNT_LENGTH 40

class RecordPrinter {
    static constexpr size_t COL_WIDTH = 16;
    size_t num_cols;
public:
    // 构造：绑定输出列数（每行断言实际列数一致）
    RecordPrinter(size_t num_cols_) : num_cols(num_cols_) {
        assert(num_cols_ > 0);
    }

    // 打印分隔线：逐列输出 "+----...+" 段到 Context 输出缓冲（缓冲区满置 ellipsis_）
    void print_separator(Context *context) const {
        if (!context->text_buffer_writable()) return;   // Wire Protocol 路径无文本缓冲
        for (size_t i = 0; i < num_cols; i++) {
            // std::cout << '+' << std::string(COL_WIDTH + 2, '-');
            std::string str = "+" + std::string(COL_WIDTH + 2, '-');
            if(context->ellipsis_ == false && *context->offset_ + RECORD_COUNT_LENGTH + str.length() < BUFFER_LENGTH) {
                memcpy(context->data_send_ + *(context->offset_), str.c_str(), str.length());
                *(context->offset_) = *(context->offset_) + str.length();
            }
            else {
                context->ellipsis_ = true;
            }
        }
        std::string str = "+\n";
        if(context->ellipsis_ == false && *context->offset_ + RECORD_COUNT_LENGTH + str.length() < BUFFER_LENGTH) {
            memcpy(context->data_send_ + *(context->offset_), str.c_str(), str.length());
            *(context->offset_) = *(context->offset_) + str.length();
        }
        else {
            context->ellipsis_ = true;
        }
    }

    // 打印一行记录：整行原子写入（列超宽截断为 "..."），放不下则置 ellipsis_ 整行不发
    void print_record(const std::vector<std::string> &rec_str, Context *context) const {
        assert(rec_str.size() == num_cols);
        if (!context->text_buffer_writable()) return;   // Wire Protocol 路径无文本缓冲
        if (context->ellipsis_) {
            return;
        }
        // 关键：整行原子写入。先把整行拼好，再判断是否放得下。
        // 若逐列判断，缓冲区在一行中途写满时会只发出该行的前若干列（例如 18 列只发 12 列），
        // 客户端/测试器解析该行时会报 "行列数不匹配"。整行一次性判断可保证每行要么完整、要么不发。
        std::stringstream row;
        for (auto col: rec_str) {
            if (col.size() > COL_WIDTH) {
                col = col.substr(0, COL_WIDTH - 3) + "...";
            }
            row << "| " << std::setw(COL_WIDTH) << col << " ";
        }
        row << "|\n";
        std::string str = row.str();
        if (*context->offset_ + RECORD_COUNT_LENGTH + str.length() < BUFFER_LENGTH) {
            memcpy(context->data_send_ + *(context->offset_), str.c_str(), str.length());
            *(context->offset_) = *(context->offset_) + str.length();
        } else {
            context->ellipsis_ = true;
        }
    }

    // 打印行数统计行（"Total record(s): N"，ellipsis_ 时以 "... ..." 占位）
    static void print_record_count(size_t num_rec, Context *context) {
        // std::cout << "Total record(s): " << num_rec << '\n';
        if (!context->text_buffer_writable()) return;   // Wire Protocol 路径无文本缓冲
        std::string str = "";
        if(context->ellipsis_ == true) {
            str = "... ...\n";
        }
        str += "Total record(s): " + std::to_string(num_rec) + '\n';
        // 仍需边界检查：本函数原先无任何上界保护
        if (*context->offset_ + str.length() >= BUFFER_LENGTH) return;
        memcpy(context->data_send_ + *(context->offset_), str.c_str(), str.length());
        *(context->offset_) = *(context->offset_) + str.length();
    }
};
