#include "wire_protocol.h"

#include <cerrno>
#include <cstring>
#include <sys/socket.h>
#include <unistd.h>

namespace rmdb::wire {

namespace {

std::uint16_t decode_u16(const std::uint8_t *data) {
    return static_cast<std::uint16_t>((static_cast<std::uint16_t>(data[0]) << 8U) |
                                      static_cast<std::uint16_t>(data[1]));
}

std::uint32_t decode_u32(const std::uint8_t *data) {
    return (static_cast<std::uint32_t>(data[0]) << 24U) |
           (static_cast<std::uint32_t>(data[1]) << 16U) |
           (static_cast<std::uint32_t>(data[2]) << 8U) |
           static_cast<std::uint32_t>(data[3]);
}

}  // namespace

bool Decoder::read_u8(std::uint8_t *value) {
    if (remaining() < 1) {
        return false;
    }
    *value = data_[pos_++];
    return true;
}

bool Decoder::read_u16(std::uint16_t *value) {
    if (remaining() < 2) {
        return false;
    }
    *value = decode_u16(data_.data() + pos_);
    pos_ += 2;
    return true;
}

bool Decoder::read_u32(std::uint32_t *value) {
    if (remaining() < 4) {
        return false;
    }
    *value = decode_u32(data_.data() + pos_);
    pos_ += 4;
    return true;
}

bool Decoder::read_u64(std::uint64_t *value) {
    std::uint32_t high = 0;
    std::uint32_t low = 0;
    if (!read_u32(&high) || !read_u32(&low)) {
        return false;
    }
    *value = (static_cast<std::uint64_t>(high) << 32U) | low;
    return true;
}

bool Decoder::read_bytes(std::size_t count, std::vector<std::uint8_t> *value) {
    if (remaining() < count) {
        return false;
    }
    value->assign(data_.begin() + static_cast<std::ptrdiff_t>(pos_),
                  data_.begin() + static_cast<std::ptrdiff_t>(pos_ + count));
    pos_ += count;
    return true;
}

bool Decoder::read_string(std::size_t count, std::string *value) {
    if (remaining() < count) {
        return false;
    }
    value->assign(reinterpret_cast<const char *>(data_.data() + pos_), count);
    pos_ += count;
    return true;
}

void Encoder::put_u8(std::uint8_t value) {
    data_.push_back(value);
}

void Encoder::put_u16(std::uint16_t value) {
    data_.push_back(static_cast<std::uint8_t>(value >> 8U));
    data_.push_back(static_cast<std::uint8_t>(value));
}

void Encoder::put_u32(std::uint32_t value) {
    data_.push_back(static_cast<std::uint8_t>(value >> 24U));
    data_.push_back(static_cast<std::uint8_t>(value >> 16U));
    data_.push_back(static_cast<std::uint8_t>(value >> 8U));
    data_.push_back(static_cast<std::uint8_t>(value));
}

void Encoder::put_u64(std::uint64_t value) {
    put_u32(static_cast<std::uint32_t>(value >> 32U));
    put_u32(static_cast<std::uint32_t>(value));
}

void Encoder::put_bytes(const void *data, std::size_t count) {
    const auto *bytes = static_cast<const std::uint8_t *>(data);
    data_.insert(data_.end(), bytes, bytes + count);
}

void Encoder::put_string(const std::string &value) {
    put_bytes(value.data(), value.size());
}

bool read_exact(int fd, void *buffer, std::size_t count, bool *clean_eof) {
    if (clean_eof != nullptr) {
        *clean_eof = false;
    }
    auto *out = static_cast<std::uint8_t *>(buffer);
    std::size_t received = 0;
    while (received < count) {
        ssize_t result = ::recv(fd, out + received, count - received, 0);
        if (result == 0) {
            if (clean_eof != nullptr && received == 0) {
                *clean_eof = true;
            }
            return false;
        }
        if (result < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        received += static_cast<std::size_t>(result);
    }
    return true;
}

bool write_all(int fd, const void *buffer, std::size_t count) {
    const auto *data = static_cast<const std::uint8_t *>(buffer);
    std::size_t sent = 0;
    while (sent < count) {
        ssize_t result = ::send(fd, data + sent, count - sent, MSG_NOSIGNAL);
        if (result < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (result == 0) {
            return false;
        }
        sent += static_cast<std::size_t>(result);
    }
    return true;
}

bool perform_server_handshake(int fd) {
    std::uint8_t handshake[kHandshakeSize];
    if (!read_exact(fd, handshake, sizeof(handshake))) {
        return false;
    }
    if (std::memcmp(handshake, "RMDB", 4) != 0 ||
        decode_u16(handshake + 4) != kProtocolMajor ||
        decode_u16(handshake + 6) != kProtocolMinor) {
        return false;
    }
    return write_all(fd, handshake, sizeof(handshake));
}

ReadStatus read_frame(int fd, Frame *frame, std::string *error) {
    std::uint8_t header[8];
    bool clean_eof = false;
    if (!read_exact(fd, header, sizeof(header), &clean_eof)) {
        return clean_eof ? ReadStatus::Eof : ReadStatus::Error;
    }
    const std::uint32_t payload_size = decode_u32(header);
    const std::uint16_t reserved = decode_u16(header + 6);
    if (payload_size > kMaxPayloadBytes) {
        if (error != nullptr) {
            *error = "frame payload exceeds 1 MiB";
        }
        return ReadStatus::Invalid;
    }
    if (reserved != 0) {
        if (error != nullptr) {
            *error = "frame reserved field must be zero";
        }
        return ReadStatus::Invalid;
    }
    frame->tag = static_cast<Tag>(header[4]);
    frame->flags = header[5];
    frame->payload.resize(payload_size);
    if (payload_size != 0 && !read_exact(fd, frame->payload.data(), payload_size)) {
        return ReadStatus::Error;
    }
    return ReadStatus::Ok;
}

bool write_frame(int fd, Tag tag, const std::vector<std::uint8_t> &payload, std::uint8_t flags) {
    if (payload.size() > kMaxPayloadBytes) {
        return false;
    }
    std::uint8_t header[8] = {};
    const auto payload_size = static_cast<std::uint32_t>(payload.size());
    header[0] = static_cast<std::uint8_t>(payload_size >> 24U);
    header[1] = static_cast<std::uint8_t>(payload_size >> 16U);
    header[2] = static_cast<std::uint8_t>(payload_size >> 8U);
    header[3] = static_cast<std::uint8_t>(payload_size);
    header[4] = static_cast<std::uint8_t>(tag);
    header[5] = flags;
    return write_all(fd, header, sizeof(header)) &&
           (payload.empty() || write_all(fd, payload.data(), payload.size()));
}

bool write_frame(int fd, Tag tag, std::uint8_t flags) {
    return write_frame(fd, tag, {}, flags);
}

bool valid_utf8(const std::string &text) {
    const auto *data = reinterpret_cast<const std::uint8_t *>(text.data());
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::uint8_t first = data[pos++];
        if (first <= 0x7f) {
            if (first == 0) {
                return false;
            }
            continue;
        }
        std::size_t continuation = 0;
        std::uint32_t codepoint = 0;
        if ((first & 0xe0U) == 0xc0U) {
            continuation = 1;
            codepoint = first & 0x1fU;
        } else if ((first & 0xf0U) == 0xe0U) {
            continuation = 2;
            codepoint = first & 0x0fU;
        } else if ((first & 0xf8U) == 0xf0U) {
            continuation = 3;
            codepoint = first & 0x07U;
        } else {
            return false;
        }
        if (pos + continuation > text.size()) {
            return false;
        }
        for (std::size_t i = 0; i < continuation; ++i) {
            const std::uint8_t next = data[pos++];
            if ((next & 0xc0U) != 0x80U) {
                return false;
            }
            codepoint = (codepoint << 6U) | (next & 0x3fU);
        }
        if ((continuation == 1 && codepoint < 0x80U) ||
            (continuation == 2 && codepoint < 0x800U) ||
            (continuation == 3 && codepoint < 0x10000U) ||
            codepoint > 0x10ffffU ||
            (codepoint >= 0xd800U && codepoint <= 0xdfffU)) {
            return false;
        }
    }
    return true;
}

std::string diagnostic(std::string text) {
    if (!valid_utf8(text)) {
        return "server error";
    }
    if (text.size() > kMaxDiagnosticBytes) {
        text.resize(kMaxDiagnosticBytes);
        while (!text.empty() && !valid_utf8(text)) {
            text.pop_back();
        }
    }
    return text;
}

}  // namespace rmdb::wire
