#pragma once

#include <bit>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

namespace quoinstone::document::format_io {

inline constexpr std::size_t limit = 16 * 1024 * 1024;
inline constexpr std::string_view magic = "Quoinstone-fmt-4\n";
inline constexpr std::string_view legacy_magic = "Quoinstone-fmt-1\n";

[[noreturn]] inline void invalid() { throw std::runtime_error("invalid Quoinstone format"); }

class Writer {
public:
    std::string bytes;

    void raw(std::string_view data) {
        if (data.size() > limit - bytes.size()) throw std::length_error("format size limit exceeded");
        bytes.append(data);
    }
    void number(std::uint32_t value) {
        char data[4];
        for (unsigned i = 0; i < 4; ++i) data[i] = static_cast<char>(value >> (8 * i));
        raw({data, 4});
    }
    void integer(std::int64_t value) {
        auto bits = std::bit_cast<std::uint64_t>(value);
        number(static_cast<std::uint32_t>(bits));
        number(static_cast<std::uint32_t>(bits >> 32));
    }
    void text(std::string_view value) {
        if (value.size() > limit) throw std::length_error("format string limit exceeded");
        number(static_cast<std::uint32_t>(value.size()));
        raw(value);
    }
};

class Reader {
public:
    explicit Reader(std::string_view bytes) : bytes_(bytes) {
        if (bytes.size() > limit) invalid();
        const auto header = take(magic.size());
        if(header == legacy_magic) version_=1;
        else if(header == "Quoinstone-fmt-2\n") version_=2;
        else if(header == "Quoinstone-fmt-3\n") version_=3;
        else if(header != magic) invalid();
    }
    std::uint32_t number(std::uint32_t max = UINT32_MAX) {
        const auto data = take(4);
        std::uint32_t value = 0;
        for (unsigned i = 0; i < 4; ++i)
            value |= std::uint32_t(static_cast<unsigned char>(data[i])) << (8 * i);
        if (value > max) invalid();
        return value;
    }
    std::int64_t integer() {
        const std::uint64_t low = number();
        const std::uint64_t high = number();
        return std::bit_cast<std::int64_t>(low | (high << 32));
    }
    std::string text() { return std::string(take(number(limit))); }
    bool done() const { return bytes_.empty(); }
    unsigned version() const noexcept { return version_; }
private:
    std::string_view take(std::size_t size) {
        if (size > bytes_.size()) invalid();
        auto data = bytes_.substr(0, size);
        bytes_.remove_prefix(size);
        return data;
    }
    std::string_view bytes_;
    unsigned version_=4;
};

}
