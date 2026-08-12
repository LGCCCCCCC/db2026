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
// Wire Protocol 的底层 socket I/O：循环读写，直到完整 header 与 payload 传输完毕。
// 不假定一次 recv/send 得到完整字段。
// ============================================================================

#include <unistd.h>
#include <cerrno>
#include <cstddef>
#include <cstring>
#include <string>
#include "wire_protocol.h"

namespace wire {

// 循环读取恰好 n 字节到 buf。成功返回 true；对端关闭或出错返回 false。
inline bool read_exact(int fd, char *buf, size_t n) {
    size_t got = 0;
    while (got < n) {
        ssize_t r = ::read(fd, buf + got, n - got);
        if (r == 0) {
            return false;  // 对端关闭
        }
        if (r < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        got += static_cast<size_t>(r);
    }
    return true;
}

// 循环写出恰好 n 字节。成功返回 true；出错返回 false。
inline bool write_all(int fd, const char *buf, size_t n) {
    size_t sent = 0;
    while (sent < n) {
        ssize_t w = ::write(fd, buf + sent, n - sent);
        if (w < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        sent += static_cast<size_t>(w);
    }
    return true;
}

// std::string 便捷重载：转发给字节循环写
inline bool write_all(int fd, const std::string &buf) {
    return write_all(fd, buf.data(), buf.size());
}

// 执行握手：读取客户端 8 字节，校验 magic 与版本，原样回送。
// 成功返回 true。校验失败或 I/O 错误返回 false（调用方应关闭连接）。
inline bool do_handshake(int fd) {
    char hs[HANDSHAKE_LEN];
    if (!read_exact(fd, hs, HANDSHAKE_LEN)) {
        return false;
    }
    if (std::memcmp(hs, HANDSHAKE_MAGIC, 4) != 0) {
        return false;
    }
    uint16_t major = get_u16(hs + 4);
    uint16_t minor = get_u16(hs + 6);
    // 只接受本协议版本（major 必须匹配）
    if (major != PROTO_MAJOR) {
        return false;
    }
    (void)minor;
    // 原样回送 8 字节
    return write_all(fd, hs, HANDSHAKE_LEN);
}

// 读取一个完整请求 frame。成功时填充 header 与 payload，返回 true。
// 对端关闭返回 false（out_closed=true）；协议错误抛出 std::runtime_error。
inline bool read_frame(int fd, FrameHeader &header, std::string &payload, bool &out_closed) {
    out_closed = false;
    char hdr[FRAME_HEADER_LEN];
    if (!read_exact(fd, hdr, FRAME_HEADER_LEN)) {
        out_closed = true;
        return false;
    }
    header = decode_frame_header(hdr);
    // 校验 reserved 必须为 0（协议错误）
    if (header.reserved != 0) {
        throw std::runtime_error("wire: non-zero reserved field");
    }
    if (header.payload_bytes > MAX_PAYLOAD) {
        throw std::runtime_error("wire: payload exceeds 1 MiB");
    }
    payload.resize(header.payload_bytes);
    if (header.payload_bytes > 0) {
        if (!read_exact(fd, &payload[0], header.payload_bytes)) {
            out_closed = true;
            return false;
        }
    }
    return true;
}

}  // namespace wire
