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
// RMDB Wire Protocol (决赛版本, 附件 A)
//
// 本文件定义决赛服务端与测评系统之间的公开字节级协议常量、frame 头以及
// 类型编码/解码工具。所有多字节整数均为大端序 (big-endian)。
//
// 协议保留两条互补路径：
//   - EXEC_STREAM  : 面向任意 SQL 与大结果，流式 META -> ROW* -> RESULT_END
//   - PREPARE_SET / EXEC_BATCH : 排名高频执行路径，连接级语句字典 + 批执行
//
// 握手：客户端先发送 8 字节  "RMDB" + major(2) + minor(2)，服务器原样回送。
// ============================================================================

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <stdexcept>

namespace wire {

// ---------------------------------------------------------------------------
// 握手常量
// ---------------------------------------------------------------------------
static constexpr char       HANDSHAKE_MAGIC[4] = {'R', 'M', 'D', 'B'};
static constexpr uint16_t   PROTO_MAJOR = 3;
static constexpr uint16_t   PROTO_MINOR = 0;
static constexpr size_t     HANDSHAKE_LEN = 8;   // 4 magic + 2 major + 2 minor

// ---------------------------------------------------------------------------
// frame header：8 字节
//   u32 payload_bytes  (不含本 header)
//   u8  tag
//   u8  flags
//   u16 reserved       (必须为 0)
// ---------------------------------------------------------------------------
static constexpr size_t   FRAME_HEADER_LEN = 8;
static constexpr uint32_t MAX_PAYLOAD = 1u << 20;   // 单个 payload 上限 1 MiB

// frame tag（C→S 请求）
enum class ReqTag : uint8_t {
    EXEC_STREAM = 0x20,   // 执行一条普通 SQL，结果流式返回
    PREPARE_SET = 0x21,   // 安装/替换连接级语句字典
    EXEC_BATCH  = 0x22,   // 顺序执行一组已准备 operation
};

// frame tag（S→C 响应）
enum class RespTag : uint8_t {
    META               = 0x01,  // EXEC_STREAM 查询列定义
    ROW                = 0x02,  // EXEC_STREAM 的一行类型化数据
    COMMAND_OK         = 0x10,  // EXEC_STREAM 非查询成功
    RESULT_END         = 0x11,  // EXEC_STREAM 查询成功终结
    TRANSACTION_ABORT  = 0x12,  // 事务已被服务器回滚（可重试）
    ERROR              = 0x13,  // 请求失败诊断
    PREPARE_OK         = 0x14,  // 语句字典安装成功 + query schema
    BATCH_RESULT       = 0x15,  // EXEC_BATCH 的唯一压缩响应
};

// SQL type tag
enum class SqlType : uint8_t {
    INT32   = 0x01,
    FLOAT32 = 0x02,
    CHAR    = 0x03,
};

// EXEC_BATCH flags
static constexpr uint8_t FLAG_AUTO_ABORT = 0x01;

// BATCH_RESULT / batch operation 状态码
enum class BatchStatus : uint8_t {
    OK                = 0,
    TRANSACTION_ABORT = 1,
    ERROR             = 2,
};

// PREPARE_SET result_kind
enum class ResultKind : uint8_t {
    COMMAND = 0,
    QUERY   = 1,
};

// ---------------------------------------------------------------------------
// 大端整数读写工具
// ---------------------------------------------------------------------------
// 大端写入组：把无符号/有符号整数按 big-endian 追加到输出缓冲（协议所有多字节整数均大端）
inline void put_u16(std::string &buf, uint16_t v) {
    buf.push_back(static_cast<char>((v >> 8) & 0xff));
    buf.push_back(static_cast<char>(v & 0xff));
}

inline void put_u32(std::string &buf, uint32_t v) {
    buf.push_back(static_cast<char>((v >> 24) & 0xff));
    buf.push_back(static_cast<char>((v >> 16) & 0xff));
    buf.push_back(static_cast<char>((v >> 8) & 0xff));
    buf.push_back(static_cast<char>(v & 0xff));
}

inline void put_u64(std::string &buf, uint64_t v) {
    for (int i = 7; i >= 0; --i) {
        buf.push_back(static_cast<char>((v >> (i * 8)) & 0xff));
    }
}

inline void put_i32(std::string &buf, int32_t v) {
    put_u32(buf, static_cast<uint32_t>(v));
}

inline void put_bytes(std::string &buf, const char *data, size_t len) {
    buf.append(data, len);
}

// 大端读取组：从内存指针解析 big-endian 整数（调用方需保证至少 n 字节可读）
inline uint16_t get_u16(const char *p) {
    return static_cast<uint16_t>((static_cast<uint8_t>(p[0]) << 8) |
                                  static_cast<uint8_t>(p[1]));
}

inline uint32_t get_u32(const char *p) {
    return (static_cast<uint32_t>(static_cast<uint8_t>(p[0])) << 24) |
           (static_cast<uint32_t>(static_cast<uint8_t>(p[1])) << 16) |
           (static_cast<uint32_t>(static_cast<uint8_t>(p[2])) << 8) |
           (static_cast<uint32_t>(static_cast<uint8_t>(p[3])));
}

inline uint64_t get_u64(const char *p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) {
        v = (v << 8) | static_cast<uint8_t>(p[i]);
    }
    return v;
}

inline int32_t get_i32(const char *p) {
    return static_cast<int32_t>(get_u32(p));
}

// ---------------------------------------------------------------------------
// 有界读游标：用于解析 payload，越界时抛出 protocol error
// ---------------------------------------------------------------------------
struct ReadCursor {
    const char *data;
    size_t size;
    size_t pos;

    // 构造：绑定 payload 缓冲首址与长度
    ReadCursor(const char *d, size_t s) : data(d), size(s), pos(0) {}

    // 剩余未读字节数
    size_t remaining() const { return size - pos; }
    // 是否已读到末尾
    bool eof() const { return pos >= size; }

    // 校验可读 n 字节，不足则抛协议错误
    void need(size_t n) const {
        if (pos + n > size) {
            throw std::runtime_error("wire: truncated payload");
        }
    }

    // 读取 1/2/4 字节大端无符号数与 4 字节有符号数，游标前移
    uint8_t u8() {
        need(1);
        return static_cast<uint8_t>(data[pos++]);
    }
    uint16_t u16() {
        need(2);
        uint16_t v = get_u16(data + pos);
        pos += 2;
        return v;
    }
    uint32_t u32() {
        need(4);
        uint32_t v = get_u32(data + pos);
        pos += 4;
        return v;
    }
    int32_t i32() {
        need(4);
        int32_t v = get_i32(data + pos);
        pos += 4;
        return v;
    }
    // 读取 n 字节并返回指针（零拷贝），游标前移
    const char *bytes(size_t n) {
        need(n);
        const char *p = data + pos;
        pos += n;
        return p;
    }
};

// ---------------------------------------------------------------------------
// frame 头结构
// ---------------------------------------------------------------------------
// frame 头：payload 长度 + tag + flags + reserved（内存表示，与线上大端字节序无关）
struct FrameHeader {
    uint32_t payload_bytes;
    uint8_t  tag;
    uint8_t  flags;
    uint16_t reserved;
};

// 把 header 字段编码为线上 8 字节 frame 头（大端），追加到输出缓冲
inline void encode_frame_header(std::string &buf, uint8_t tag, uint32_t payload_bytes,
                                uint8_t flags = 0) {
    put_u32(buf, payload_bytes);
    buf.push_back(static_cast<char>(tag));
    buf.push_back(static_cast<char>(flags));
    put_u16(buf, 0);   // reserved
}

// 从线上 8 字节解析 frame 头字段
inline FrameHeader decode_frame_header(const char *p) {
    FrameHeader h;
    h.payload_bytes = get_u32(p);
    h.tag = static_cast<uint8_t>(p[4]);
    h.flags = static_cast<uint8_t>(p[5]);
    h.reserved = get_u16(p + 6);
    return h;
}

// 把 SQL 列类型（内部 ColType）映射为线协议 SqlType。
// 内部 TYPE_INT=0, TYPE_FLOAT=1, TYPE_STRING=2（见 defs.h）。
inline SqlType coltype_to_wire(int col_type) {
    switch (col_type) {
        case 0: return SqlType::INT32;    // TYPE_INT
        case 1: return SqlType::FLOAT32;  // TYPE_FLOAT
        case 2: return SqlType::CHAR;     // TYPE_STRING
        default: throw std::runtime_error("wire: unsupported column type");
    }
}

}  // namespace wire
