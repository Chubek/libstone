#pragma once
// Development-only helpers for the optional CLI/REPL targets. This header is
// not installed and is not part of the consumer interface.
#include <ccamr/ccamr.hpp>

#include <charconv>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <string_view>
#include <variant>

namespace ccamr_tool {

inline std::string format_value(const ccamr::Value& value) {
    const auto& storage = value.storage();
    if (std::holds_alternative<std::monostate>(storage)) return "nil";
    if (const auto* b = std::get_if<bool>(&storage)) return *b ? "true" : "false";
    if (const auto* i = std::get_if<std::int64_t>(&storage)) return std::to_string(*i);
    if (const auto* d = std::get_if<double>(&storage)) {
        char buffer[64];
        const int written = std::snprintf(buffer, sizeof buffer, "%.14g", *d);
        return written > 0 ? std::string(buffer, static_cast<std::size_t>(written)) : std::string();
    }
    if (const auto* s = std::get_if<std::string>(&storage)) return *s;
    return "<?>";
}

// Parse a non-negative decimal size without throwing or overflowing.
inline bool parse_size(std::string_view text, std::size_t& out) {
    if (text.empty()) return false;
    std::uint64_t value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) return false;
    out = static_cast<std::size_t>(value);
    return static_cast<std::uint64_t>(out) == value;
}

// Read a file but never allocate more than limits.source_bytes plus one byte.
inline bool read_source_file(const std::string& path, const ccamr::Limits& limits,
                             std::string& out, std::string& error) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        error = "cannot open " + path;
        return false;
    }
    out.clear();
    char buffer[4096];
    while (input) {
        input.read(buffer, static_cast<std::streamsize>(sizeof buffer));
        const std::streamsize got = input.gcount();
        if (got <= 0) continue;
        if (out.size() + static_cast<std::size_t>(got) > limits.source_bytes) {
            error = "source size limit exceeded";
            return false;
        }
        out.append(buffer, static_cast<std::size_t>(got));
    }
    if (input.bad()) {
        error = "read error on " + path;
        return false;
    }
    return true;
}

inline std::string describe_error(const ccamr::Error& error, const std::string& source_name) {
    std::string message = source_name.empty() ? "ccamr" : source_name;
    const ccamr::Span where = error.where();
    if (where.begin.line != 0) {
        message += ':' + std::to_string(where.begin.line) + ':' +
                   std::to_string(where.begin.column);
    }
    message += ": ";
    message += error.what();
    return message;
}

}  // namespace ccamr_tool
