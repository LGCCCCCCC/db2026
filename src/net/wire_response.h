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
// 文件作用：网络协议响应构造（EXEC_STREAM / EXEC_BATCH）。
//   add_row / send_row 按执行器 null_flags() 输出 present 位。
//
// 涉及章节（《2026年线下功能题完整修改方案.md》）：
//   第 10 章 窗口函数 —— null_flags 下标保护（i < null_flags->size() 时取标记，
//       越界自动视为 present=1，与"窗口列恒非 NULL"语义一致；L98/L184）
//   第 0.3 节 NULL 透传 —— 输出端消费 executorTreeRoot->null_flags()
// ============================================================================

// ============================================================================
// EXEC_STREAM 响应构造器：把执行器输出编码为 META -> ROW* -> RESULT_END，
// 或 COMMAND_OK / ERROR / TRANSACTION_ABORT。
//
// 该类被挂到 Context 上（wire_sink_），当存在时 select_from / run_dml 等改为
// 输出类型化 frame，而不是旧的文本表格。
// ============================================================================

#include <cstring>
#include <memory>
#include <string>
#include <vector>
#include "wire_protocol.h"
#include "wire_io.h"
#include "defs.h"
#include "system/sm_meta.h"

namespace wire {

// 单个 cell 的类型化编码：
//   u8 present  (0 = NULL; 1 = 后接非 NULL 值)
//   INT32:   i32
//   FLOAT32: u32 (IEEE-754 binary32 原始位模式)
//   CHAR:    u32 byte_count + bytes（逻辑字符串，去掉定长 padding，不追加 NUL）
inline void encode_cell(std::string &buf, ColType type, const char *data, int len,
                        bool is_null = false) {
    if (is_null) {
        buf.push_back(0);  // present = 0，后面不跟值
        return;
    }
    buf.push_back(1);
    if (type == TYPE_INT) {
        int v;
        std::memcpy(&v, data, sizeof(int));
        put_i32(buf, v);
    } else if (type == TYPE_FLOAT) {
        // 直接传输 binary32 位模式
        uint32_t bits;
        std::memcpy(&bits, data, sizeof(uint32_t));
        put_u32(buf, bits);
    } else if (type == TYPE_STRING) {
        // 去掉尾部 padding（定长 CHAR 内以 0 填充），发送真实字节
        size_t real = strnlen(data, static_cast<size_t>(len));
        put_u32(buf, static_cast<uint32_t>(real));
        put_bytes(buf, data, real);
    } else {
        throw std::runtime_error("wire: unsupported cell type");
    }
}

// 列定义编码：
//   u16 name_bytes (>0)
//   bytes name
//   u8 sql_type
inline void encode_column_def(std::string &buf, const std::string &name, ColType type) {
    std::string n = name.empty() ? std::string(" ") : name;  // name_bytes 必须 > 0
    put_u16(buf, static_cast<uint16_t>(n.size()));
    put_bytes(buf, n.data(), n.size());
    buf.push_back(static_cast<char>(coltype_to_wire(type)));
}

// EXEC_STREAM 流式响应发送器。对单条 SQL 请求只发送一个终结 frame。
class StreamResponse {
public:
    // 构造：绑定输出 socket；ok_ 记录写入是否仍可用（写失败后置 false）
    explicit StreamResponse(int fd) : fd_(fd), ok_(true) {}

    // 写入通道是否仍然健康
    bool ok() const { return ok_; }

    // 发送 META frame（查询列定义）。column_count 必须 > 0。
    void send_meta(const std::vector<ColMeta> &cols) {
        std::string payload;
        put_u16(payload, static_cast<uint16_t>(cols.size()));
        for (const auto &c : cols) {
            encode_column_def(payload, c.name, c.type);
        }
        send_frame(static_cast<uint8_t>(RespTag::META), payload);
    }

    // 发送一行 ROW frame。data 为整条记录缓冲，按 cols 顺序串联 cell。
    // null_flags 非空时按列指示哪些 cell 为 SQL NULL（present=0）。
    void send_row(const std::vector<ColMeta> &cols, const char *data,
                  const std::vector<bool> *null_flags = nullptr) {
        std::string payload;
        for (size_t i = 0; i < cols.size(); ++i) {
            const auto &c = cols[i];
            bool is_null = (null_flags != nullptr && i < null_flags->size() && (*null_flags)[i]);
            encode_cell(payload, c.type, data + c.offset, c.len, is_null);
        }
        send_frame(static_cast<uint8_t>(RespTag::ROW), payload);
    }

    // 发送 RESULT_END（查询成功终结，携带 row_count）。
    void send_result_end(uint64_t row_count) {
        std::string payload;
        put_u64(payload, row_count);
        send_frame(static_cast<uint8_t>(RespTag::RESULT_END), payload);
    }

    // 发送 COMMAND_OK（非查询成功，payload 为空）。
    void send_command_ok() {
        std::string empty;
        send_frame(static_cast<uint8_t>(RespTag::COMMAND_OK), empty);
    }

    // 发送 ERROR（携带 UTF-8 诊断信息）。
    void send_error(const std::string &msg) {
        std::string payload = msg;
        if (payload.size() > 60000) payload.resize(60000);
        send_frame(static_cast<uint8_t>(RespTag::ERROR), payload);
    }

    // 发送 TRANSACTION_ABORT（事务已回滚，可重试，payload 可携带诊断）。
    void send_txn_abort(const std::string &msg = "") {
        std::string payload = msg;
        if (payload.size() > 60000) payload.resize(60000);
        send_frame(static_cast<uint8_t>(RespTag::TRANSACTION_ABORT), payload);
    }

private:
    // 发送一个带 header 的 frame；写失败后 ok_ 置 false 并停止后续发送
    void send_frame(uint8_t tag, const std::string &payload) {
        if (!ok_) return;
        std::string frame;
        encode_frame_header(frame, tag, static_cast<uint32_t>(payload.size()), 0);
        frame.append(payload);
        if (!write_all(fd_, frame)) {
            ok_ = false;
        }
    }

    int fd_;
    bool ok_;
};

// EXEC_BATCH 的 query 结果收集器：把一个 query operation 的结果集编码为
//   operation_index(u16) + row_count(u32) + rows(typed cells)
// 追加到 body。row 编码不含独立长度，command 不出现在结果列表中。
class BatchResultCollector {
public:
    // 构造：行计数清零、未绑定声明类型
    BatchResultCollector() : row_count_(0), declared_types_(nullptr) {}

    // 绑定 PREPARE 声明的列类型（EXEC_BATCH 对账，对齐 BeginResult）：
    // 执行期输出 schema 必须与 PREPARE 声明一致，否则客户端按声明解码 cell 流
    // 会错位，把"恰好 1 行"误读成 0 行/多行。不一致时 add_row 抛异常 → 事务失败，
    // 显式暴露内部不一致，而不是静默发出错位数据。
    void set_declared_types(const std::vector<ColType> *declared) {
        declared_types_ = declared;
    }

    // 开始一个 query operation（记录 operation_index，预留 row_count 位置）
    void begin_query(uint16_t operation_index) {
        buf_.clear();
        row_count_ = 0;
        put_u16(buf_, operation_index);
        rowcount_pos_ = buf_.size();
        put_u32(buf_, 0);  // row_count 占位，结束时回填
    }

    // 追加一行结果：先做 schema 对账（列数/类型须与 PREPARE 声明一致），
    // 再按 cols 顺序串联 cell（null_flags 标记 SQL NULL），行计数加一
    void add_row(const std::vector<ColMeta> &cols, const char *data,
                 const std::vector<bool> *null_flags = nullptr) {
        if (declared_types_ != nullptr) {
            if (cols.size() != declared_types_->size()) {
                throw std::runtime_error("batch query schema column count mismatch");
            }
            for (size_t i = 0; i < cols.size(); ++i) {
                if (cols[i].type != (*declared_types_)[i]) {
                    throw std::runtime_error("batch query schema type mismatch");
                }
            }
        }
        for (size_t i = 0; i < cols.size(); ++i) {
            const auto &c = cols[i];
            bool is_null = (null_flags != nullptr && i < null_flags->size() && (*null_flags)[i]);
            encode_cell(buf_, c.type, data + c.offset, c.len, is_null);
        }
        row_count_++;
    }

    // 结束：回填 row_count，返回本 operation 的编码结果
    std::string finish() {
        // 回填 row_count（大端）
        buf_[rowcount_pos_ + 0] = static_cast<char>((row_count_ >> 24) & 0xff);
        buf_[rowcount_pos_ + 1] = static_cast<char>((row_count_ >> 16) & 0xff);
        buf_[rowcount_pos_ + 2] = static_cast<char>((row_count_ >> 8) & 0xff);
        buf_[rowcount_pos_ + 3] = static_cast<char>(row_count_ & 0xff);
        return buf_;
    }

    // 返回已收集的行数
    uint32_t row_count() const { return row_count_; }

private:
    std::string buf_;
    size_t rowcount_pos_ = 0;
    uint32_t row_count_;
    const std::vector<ColType> *declared_types_;
};

}  // namespace wire
