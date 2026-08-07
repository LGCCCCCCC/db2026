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

#include <cassert>
#include <cstring>
#include <iostream>
#include <iomanip>
#include <string>
#include <sstream>
#include "common/context.h"
#include "common/config.h"

#define RECORD_COUNT_LENGTH 40

class RecordPrinter {
    static constexpr size_t COL_WIDTH = 16;
    static constexpr size_t CELL_WIDTH = COL_WIDTH + 3;
    size_t num_cols;

    static bool append_bytes(Context *context, const char *data, size_t len) {
        if (context->ellipsis_ == false && *context->offset_ + RECORD_COUNT_LENGTH + len < BUFFER_LENGTH) {
            memcpy(context->data_send_ + *(context->offset_), data, len);
            *(context->offset_) = *(context->offset_) + len;
            return true;
        }
        context->ellipsis_ = true;
        return false;
    }

public:
    RecordPrinter(size_t num_cols_) : num_cols(num_cols_) {
        assert(num_cols_ > 0);
    }

    void print_separator(Context *context) const {
        char cell[CELL_WIDTH];
        cell[0] = '+';
        memset(cell + 1, '-', COL_WIDTH + 2);
        for (size_t i = 0; i < num_cols; i++) {
            append_bytes(context, cell, CELL_WIDTH);
        }
        append_bytes(context, "+\n", 2);
    }

    void print_record(const std::vector<std::string> &rec_str, Context *context) const {
        assert(rec_str.size() == num_cols);
        char cell[CELL_WIDTH];
        for (const auto &col_src: rec_str) {
            cell[0] = '|';
            cell[1] = ' ';
            cell[CELL_WIDTH - 1] = ' ';
            char display[COL_WIDTH];
            size_t display_len = col_src.size();
            if (display_len > COL_WIDTH) {
                display_len = COL_WIDTH;
                memcpy(display, col_src.data(), COL_WIDTH - 3);
                memcpy(display + COL_WIDTH - 3, "...", 3);
            } else if (display_len > 0) {
                memcpy(display, col_src.data(), display_len);
            }
            size_t pad = COL_WIDTH - display_len;
            memset(cell + 2, ' ', pad);
            if (display_len > 0) {
                memcpy(cell + 2 + pad, display, display_len);
            }
            append_bytes(context, cell, CELL_WIDTH);
        }
        append_bytes(context, "|\n", 2);
    }

    static void print_record_count(size_t num_rec, Context *context) {
        // std::cout << "Total record(s): " << num_rec << '\n';
        std::string str = "";
        if(context->ellipsis_ == true) {
            str = "... ...\n";
        }
        str += "Total record(s): " + std::to_string(num_rec) + '\n';
        memcpy(context->data_send_ + *(context->offset_), str.c_str(), str.length());
        *(context->offset_) = *(context->offset_) + str.length();
    }
};
