#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace rmdb::wire {

constexpr std::size_t kHandshakeSize = 8;
constexpr std::uint16_t kProtocolMajor = 3;
constexpr std::uint16_t kProtocolMinor = 0;
constexpr std::uint32_t kMaxPayloadBytes = 1024 * 1024;
constexpr std::uint32_t kMaxDiagnosticBytes = 64 * 1024;

enum class Tag : std::uint8_t {
    Meta = 0x01,
    Row = 0x02,
    CommandOk = 0x10,
    ResultEnd = 0x11,
    TransactionAbort = 0x12,
    Error = 0x13,
    PrepareOk = 0x14,
    BatchResult = 0x15,
    ExecStream = 0x20,
    PrepareSet = 0x21,
    ExecBatch = 0x22,
};

enum class SqlType : std::uint8_t {
    Int32 = 0x01,
    Float32 = 0x02,
    Char = 0x03,
};

enum class ReadStatus {
    Ok,
    Eof,
    Error,
    Invalid,
};

struct Frame {
    Tag tag = Tag::Error;
    std::uint8_t flags = 0;
    std::vector<std::uint8_t> payload;
};

class Decoder {
   public:
    explicit Decoder(const std::vector<std::uint8_t> &data) : data_(data) {}

    bool read_u8(std::uint8_t *value);
    bool read_u16(std::uint16_t *value);
    bool read_u32(std::uint32_t *value);
    bool read_u64(std::uint64_t *value);
    bool read_bytes(std::size_t count, std::vector<std::uint8_t> *value);
    bool read_string(std::size_t count, std::string *value);
    bool done() const { return pos_ == data_.size(); }
    std::size_t remaining() const { return data_.size() - pos_; }

   private:
    const std::vector<std::uint8_t> &data_;
    std::size_t pos_ = 0;
};

class Encoder {
   public:
    void put_u8(std::uint8_t value);
    void put_u16(std::uint16_t value);
    void put_u32(std::uint32_t value);
    void put_u64(std::uint64_t value);
    void put_bytes(const void *data, std::size_t count);
    void put_string(const std::string &value);
    const std::vector<std::uint8_t> &data() const { return data_; }
    std::vector<std::uint8_t> take() { return std::move(data_); }

   private:
    std::vector<std::uint8_t> data_;
};

bool read_exact(int fd, void *buffer, std::size_t count, bool *clean_eof = nullptr);
bool write_all(int fd, const void *buffer, std::size_t count);
bool perform_server_handshake(int fd);
ReadStatus read_frame(int fd, Frame *frame, std::string *error);
bool write_frame(int fd, Tag tag, const std::vector<std::uint8_t> &payload, std::uint8_t flags = 0);
bool write_frame(int fd, Tag tag, std::uint8_t flags = 0);
bool valid_utf8(const std::string &text);
std::string diagnostic(std::string text);

}  // namespace rmdb::wire
