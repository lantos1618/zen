#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory_resource>
#include <optional>
#include <string_view>
#include <variant>
#include <vector>

namespace zen_example {

struct Bytes {
    const std::uint8_t* data;
    std::size_t size;
};

struct Frame {
    std::uint8_t kind;
    std::uint8_t flags;
    Bytes payload;
};

enum class DecodeError { ShortHeader, InvalidKind, LengthMismatch };

std::optional<std::uint16_t> read_u16_be(Bytes bytes, std::size_t offset);
std::variant<Frame, DecodeError> decode(Bytes wire);
std::uint8_t xor_bytes(Bytes bytes);

using Buf = std::pmr::vector<std::uint8_t>;
std::optional<Buf> copy_bytes(Bytes bytes, std::pmr::memory_resource& resource);

struct Job {
    std::uint8_t kind;
    std::uint8_t flags;
    Buf payload;
};

class StringBuilder {
public:
    explicit StringBuilder(std::pmr::memory_resource& resource);
    // The input must outlive the append and must not refer to this builder.
    void append_ascii(std::string_view ascii);
    void append_decimal(unsigned value);
    std::string_view text() const;

private:
    Buf bytes_;
};

}
