#pragma once

/*
 * zbase64.hpp - Tiny header-only Base64 encoder/decoder
 *
 * Features:
 * - C++17 compatible
 * - Header-only
 * - std::string API
 * - Optional URL-safe mode
 * - Decodes padded or unpadded input, ignoring ASCII space, tab, CR and LF
 * - No external dependencies
 *
 * Usage:
 *
 *   #include "zbase64.hpp"
 *
 *   std::string encoded = zbase64::encode("hello world");
 *   std::string decoded = zbase64::decode(encoded);
 *
 *   auto url = zbase64::encode("data", true);
 */

#include <array>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

namespace zbase64 {

namespace detail {

inline constexpr char kStandardAlphabet[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
    "abcdefghijklmnopqrstuvwxyz"
    "0123456789+/";

inline constexpr char kUrlAlphabet[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
    "abcdefghijklmnopqrstuvwxyz"
    "0123456789-_";

inline constexpr std::array<std::int8_t, 256> make_decode_table(bool urlsafe) {
    std::array<std::int8_t, 256> table{};

    for (auto& v : table)
        v = -1;

    const char* alphabet =
        urlsafe ? kUrlAlphabet : kStandardAlphabet;

    for (int i = 0; i < 64; ++i)
        table[static_cast<unsigned char>(alphabet[i])] =
            static_cast<std::int8_t>(i);

    return table;
}

inline constexpr auto kDecodeTable =
    make_decode_table(false);

inline constexpr auto kDecodeTableUrl =
    make_decode_table(true);

} // namespace detail

inline std::string encode(std::string_view input,
                          bool urlsafe = false,
                          bool pad = true) {
    const char* alphabet =
        urlsafe
            ? detail::kUrlAlphabet
            : detail::kStandardAlphabet;

    std::string out;
    const std::size_t groups = input.size() / 3;
    const std::size_t remain = input.size() % 3;
    const std::size_t tail_size = remain == 0 ? 0 : (pad ? 4 : remain + 1);
    if (groups > (out.max_size() - tail_size) / 4) {
        throw std::length_error("Base64 output too large");
    }
    out.reserve(groups * 4 + tail_size);

    std::size_t i = 0;

    while (input.size() - i >= 3) {
        std::uint32_t n =
            (static_cast<std::uint8_t>(input[i]) << 16) |
            (static_cast<std::uint8_t>(input[i + 1]) << 8) |
            (static_cast<std::uint8_t>(input[i + 2]));

        out.push_back(alphabet[(n >> 18) & 0x3F]);
        out.push_back(alphabet[(n >> 12) & 0x3F]);
        out.push_back(alphabet[(n >> 6) & 0x3F]);
        out.push_back(alphabet[n & 0x3F]);

        i += 3;
    }

    if (remain == 1) {
        std::uint32_t n =
            static_cast<std::uint8_t>(input[i]) << 16;

        out.push_back(alphabet[(n >> 18) & 0x3F]);
        out.push_back(alphabet[(n >> 12) & 0x3F]);

        if (pad) {
            out.push_back('=');
            out.push_back('=');
        }
    } else if (remain == 2) {
        std::uint32_t n =
            (static_cast<std::uint8_t>(input[i]) << 16) |
            (static_cast<std::uint8_t>(input[i + 1]) << 8);

        out.push_back(alphabet[(n >> 18) & 0x3F]);
        out.push_back(alphabet[(n >> 12) & 0x3F]);
        out.push_back(alphabet[(n >> 6) & 0x3F]);

        if (pad)
            out.push_back('=');
    }

    return out;
}

inline std::string decode(std::string_view input,
                          bool urlsafe = false) {
    const auto& table =
        urlsafe
            ? detail::kDecodeTableUrl
            : detail::kDecodeTable;

    std::string out;
    out.reserve((input.size() / 4) * 3 + (input.size() % 4) * 3 / 4);

    std::uint32_t buffer = 0;
    int bits = 0;
    std::size_t padding = 0;

    for (char c : input) {
        if (c == '\n' || c == '\r' || c == ' ' || c == '\t')
            continue;

        if (c == '=') {
            ++padding;
            continue;
        }

        const auto val = table[static_cast<unsigned char>(c)];

        if (val < 0) {
            throw std::runtime_error(
                "Invalid Base64 character");
        }
        if (padding != 0) {
            throw std::runtime_error("Unexpected data after Base64 padding");
        }

        buffer = (buffer << 6) | static_cast<std::uint32_t>(val);
        bits += 6;

        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<char>((buffer >> bits) & 0xFF));
        }
    }

    // Two or three final sextets leave four or two unused bits, respectively.
    if (bits == 6 || (padding != 0 && padding != static_cast<std::size_t>(bits / 2))) {
        throw std::runtime_error("Invalid Base64 length or padding");
    }

    return out;
}

} // namespace zbase64
