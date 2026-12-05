#pragma once

// Also used by the standalone validator, outside the host CMake target.
#include "../include/dynamo/vm_program.hpp"

#include <json/json.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <istream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace dynamo::detail {

// Stable machine-readable rejection classes. Every raw-input entry point raises
// dynamo::InputRejected with exactly one of these codes, so a caller can branch
// on the class without matching human text.
namespace input_code {
inline constexpr std::string_view duplicate_field = "duplicate-field";
inline constexpr std::string_view trailing_input = "trailing-input";
inline constexpr std::string_view lossy_round_trip = "lossy-round-trip";
inline constexpr std::string_view invalid_integer = "invalid-integer";
inline constexpr std::string_view invalid_width = "invalid-width";
inline constexpr std::string_view unknown_op = "unknown-op";
inline constexpr std::string_view malformed_arity = "malformed-arity";
inline constexpr std::string_view unknown_field = "unknown-field";
inline constexpr std::string_view missing_field = "missing-field";
inline constexpr std::string_view invalid_name = "invalid-name";
inline constexpr std::string_view invalid_protocol = "invalid-protocol";
inline constexpr std::string_view out_of_range = "out-of-range";
inline constexpr std::string_view too_large = "too-large";
inline constexpr std::string_view too_deep = "too-deep";
inline constexpr std::string_view malformed_json = "malformed-json";
inline constexpr std::string_view invalid_root = "invalid-root";
inline constexpr std::string_view bad_magic = "bad-magic";
inline constexpr std::string_view bad_version = "bad-version";
inline constexpr std::string_view truncated = "truncated";
inline constexpr std::string_view reserved_field = "reserved-field";
} // namespace input_code

// One shared set of bounds for every parser in this library. They are checked
// before recursion and before any allocation proportional to the input, so a
// hostile document cannot choose the parser's stack depth or heap size.
namespace input_limit {
inline constexpr std::size_t bytes = 1u << 20;      // Raw JSON text, 1 MiB.
inline constexpr std::size_t nesting = 64;          // Container depth.
inline constexpr std::size_t slots = 65536;          // JSON containers plus commas.
inline constexpr std::size_t variables = 4096;      // SSA values or VM registers.
inline constexpr std::size_t nodes = 4096;          // Blocks, instructions or cells.
inline constexpr std::size_t blocks = 256;          // SSA blocks.
inline constexpr std::size_t integer_digits = 20;   // Canonical signed 64-bit.
inline constexpr std::size_t name_bytes = 256;      // Identifiers and IR names.
inline constexpr std::size_t arity = 8;             // Operands per operation.
} // namespace input_limit

[[noreturn]] inline void reject_input(std::string_view code, std::string message) {
    throw InputRejected(std::string(code), std::move(message));
}

inline std::string describe_limit(std::size_t value) { return std::to_string(value); }

// JsonCpp preserves raw string bytes without checking UTF-8. Require Unicode
// scalar values before those bytes can enter identifiers or serialized output.
inline bool json_utf8(std::string_view text) {
    for (std::size_t i = 0; i < text.size();) {
        const auto lead = static_cast<unsigned char>(text[i++]);
        if (lead < 0x80) continue;
        if (lead < 0xc2 || lead > 0xf4) return false;
        const std::size_t continuation = lead < 0xe0 ? 1 : (lead < 0xf0 ? 2 : 3);
        if (text.size() - i < continuation) return false;
        const auto first = static_cast<unsigned char>(text[i]);
        if ((lead == 0xe0 && first < 0xa0) || (lead == 0xed && first > 0x9f) ||
            (lead == 0xf0 && first < 0x90) || (lead == 0xf4 && first > 0x8f))
            return false;
        for (std::size_t j = 0; j < continuation; ++j)
            if ((static_cast<unsigned char>(text[i++]) & 0xc0) != 0x80) return false;
    }
    return true;
}

inline bool json_digit(char c) { return c >= '0' && c <= '9'; }

// JsonCpp accepts spellings such as 01, 1. and even a bare minus. The JSON
// grammar requires digits on each side of the decimal point and in exponents.
inline std::string_view json_number_error(std::string_view text) {
    std::size_t i = text.front() == '-' ? 1 : 0;
    if (i == text.size() || !json_digit(text[i])) return input_code::malformed_json;
    if (text[i++] == '0' && i < text.size() && json_digit(text[i]))
        return input_code::lossy_round_trip;
    while (i < text.size() && json_digit(text[i])) ++i;
    if (i < text.size() && text[i] == '.') {
        ++i;
        if (i == text.size() || !json_digit(text[i])) return input_code::malformed_json;
        while (i < text.size() && json_digit(text[i])) ++i;
    }
    if (i < text.size() && (text[i] == 'e' || text[i] == 'E')) {
        ++i;
        if (i < text.size() && (text[i] == '-' || text[i] == '+')) ++i;
        if (i == text.size() || !json_digit(text[i])) return input_code::malformed_json;
        while (i < text.size() && json_digit(text[i])) ++i;
    }
    if (i != text.size()) return input_code::malformed_json;
    return {};
}

inline unsigned json_hex_quad(std::string_view text) {
    if (text.size() < 4) return 0;
    unsigned value = 0;
    const auto end = text.data() + 4;
    const auto result = std::from_chars(text.data(), end, value, 16);
    return result.ec == std::errc{} && result.ptr == end ? value : 0;
}

// Linear preflight before JsonCpp; it also closes the reader's lossy parsing
// of lone UTF-16 surrogate escapes and mismatched surrogate pairs. JsonCpp
// still diagnoses ordinary syntax errors, including malformed hex escapes.
inline void check_json_structure(std::string_view text, std::string_view what,
                                 std::size_t max_depth = input_limit::nesting) {
    std::size_t depth = 0, slots = 0;
    bool in_string = false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (in_string) {
            if (c == '\\') {
                ++i;
                if (i == text.size() || text[i] != 'u') continue;
                const auto quad = json_hex_quad(text.substr(i + 1));
                if (quad < 0xd800 || quad > 0xdfff) continue;
                const auto tail = text.substr(i + 5);
                const auto low = tail.substr(0, 2) == "\\u" ? json_hex_quad(tail.substr(2)) : 0;
                if (quad >= 0xdc00 || low < 0xdc00 || low > 0xdfff)
                    reject_input(input_code::malformed_json,
                                 std::string(what) + " contains an unpaired Unicode surrogate");
                i += 10;
            } else if (c == '"') {
                in_string = false;
            }
            continue;
        }
        // Each nonempty container accounts for its first value; commas
        // account for the rest. Count empty containers as well.
        if ((c == '{' || c == '[' || c == ',') && ++slots > input_limit::slots)
            reject_input(input_code::too_large,
                         std::string(what) + " exceeds the JSON record budget of " +
                             describe_limit(input_limit::slots));
        if (c == '"') in_string = true;
        else if (c == '{' || c == '[') {
            if (++depth > max_depth)
                reject_input(input_code::too_deep,
                             std::string(what) + " nests deeper than " +
                                  describe_limit(max_depth) + " containers");
        } else if (c == '}' || c == ']') {
            if (depth > 0) --depth;
        } else if (c == '-' || json_digit(c)) {
            const auto start = i;
            while (i + 1 < text.size() && std::string_view(" \t\r\n,]}").find(text[i + 1]) ==
                                               std::string_view::npos)
                ++i;
            if (const auto code = json_number_error(text.substr(start, i - start + 1)); !code.empty())
                reject_input(code, std::string(what) + " contains an invalid JSON number");
        }
    }
}

// Shared lexical and resource gates before JsonCpp allocates a document tree.
inline void check_json_bytes(std::string_view text, std::string_view what,
                             std::size_t max_bytes = input_limit::bytes) {
    if (text.size() > max_bytes)
        reject_input(input_code::too_large,
                     std::string(what) + " exceeds " + describe_limit(max_bytes) + " bytes");
    if (text.empty() || text.find('\0') != std::string_view::npos)
        reject_input(input_code::malformed_json,
                     std::string(what) + " must be nonempty JSON without raw NUL");
    if (!json_utf8(text))
        reject_input(input_code::malformed_json, std::string(what) + " contains invalid UTF-8");
    check_json_structure(text, what);
}

inline std::string_view classify_json_error(std::string_view error) {
    if (error.find("Duplicate key") != std::string_view::npos)
        return input_code::duplicate_field;
    if (error.find("Extra non-whitespace") != std::string_view::npos)
        return input_code::trailing_input;
    if (error.find("stackLimit") != std::string_view::npos ||
        error.find("depth") != std::string_view::npos)
        return input_code::too_deep;
    if (error.find("must be either an array or an object") != std::string_view::npos)
        return input_code::invalid_root;
    return input_code::malformed_json;
}

// Parse one object or array under every structural bound. Duplicate keys,
// trailing bytes and scalar roots are refused before schema inspection.
inline Json::Value json_container(std::string_view text, std::string_view what,
                                  std::size_t max_bytes = input_limit::bytes) {
    check_json_bytes(text, what, max_bytes);
    Json::CharReaderBuilder builder;
    Json::CharReaderBuilder::strictMode(&builder.settings_);
    builder["collectComments"] = false;
    builder["skipBom"] = false;
    builder["rejectDupKeys"] = true;
    builder["failIfExtra"] = true;
    builder["strictRoot"] = true;
    builder["stackLimit"] = static_cast<int>(input_limit::nesting) + 1;
    Json::Value root;
    std::string error;
    try {
        const std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
        if (!reader->parse(text.data(), text.data() + text.size(), &root, &error))
            reject_input(classify_json_error(error), "invalid JSON: " + error);
    } catch (const Json::Exception &exception) {
        reject_input(classify_json_error(exception.what()), "invalid JSON: " + std::string(exception.what()));
    }
    return root;
}

inline Json::Value json_document(std::string_view text, std::string_view what,
                                 std::size_t max_bytes = input_limit::bytes) {
    auto root = json_container(text, what, max_bytes);
    if (!root.isObject())
        reject_input(input_code::invalid_root, std::string(what) + " must be a JSON object");
    return root;
}

// Read at most one byte past the limit. In particular this works on pipes,
// where seeking, sizing the file, and waiting for EOF on excess data are unsafe.
inline std::string read_input(std::istream &input, std::string_view what,
                              std::size_t max_bytes) {
    std::array<char, 8192> chunk;
    std::string text;
    do {
        const auto count = std::min(chunk.size(), max_bytes - text.size() + 1);
        input.read(chunk.data(), static_cast<std::streamsize>(count));
        const auto read = static_cast<std::size_t>(input.gcount());
        if (read > max_bytes - text.size())
            reject_input(input_code::too_large,
                         std::string(what) + " exceeds " + describe_limit(max_bytes) + " bytes");
        text.append(chunk.data(), read);
    } while (input);
    if (input.bad() || !input.eof())
        throw std::runtime_error("could not read " + std::string(what));
    return text;
}

enum class IntegerStatus { ok, not_integer, out_of_range, not_canonical };

struct IntegerResult {
    IntegerStatus status = IntegerStatus::not_integer;
    std::int64_t value = 0;
};

// JsonCpp accepts integral doubles in isInt64() and can parse leading-zero
// integers. Validate the original spelling as well as the represented type, and
// report why a value was refused so the caller can distinguish a non-integer
// from a spelling that would not survive a canonical round trip.
inline IntegerResult parse_json_integer(const Json::Value &value, std::string_view source) {
    if (value.type() != Json::intValue && value.type() != Json::uintValue)
        return {IntegerStatus::not_integer, 0};
    const auto start = static_cast<std::size_t>(value.getOffsetStart());
    const auto limit = static_cast<std::size_t>(value.getOffsetLimit());
    if (limit < start || limit > source.size())
        return {IntegerStatus::not_integer, 0};
    const auto token = source.substr(start, limit - start);
    auto digits = token;
    if (!digits.empty() && digits.front() == '-')
        digits.remove_prefix(1);
    if (digits.empty())
        return {IntegerStatus::not_integer, 0};
    if (digits.size() > input_limit::integer_digits)
        return {IntegerStatus::out_of_range, 0};
    if (digits.size() > 1 && digits.front() == '0')
        return {IntegerStatus::not_canonical, 0};
    std::int64_t integer = 0;
    const auto end = token.data() + token.size();
    const auto parsed = std::from_chars(token.data(), end, integer);
    if (parsed.ec == std::errc::result_out_of_range)
        return {IntegerStatus::out_of_range, 0};
    if (parsed.ec != std::errc{} || parsed.ptr != end)
        return {IntegerStatus::not_canonical, 0};
    return {IntegerStatus::ok, integer};
}

inline std::optional<std::int64_t> json_integer(const Json::Value &value, std::string_view source) {
    const auto result = parse_json_integer(value, source);
    if (result.status != IntegerStatus::ok)
        return std::nullopt;
    return result.value;
}

// Read a required signed 64-bit JSON integer with a class-specific refusal.
inline std::int64_t require_json_integer(const Json::Value &value, std::string_view source,
                                         const std::string &where,
                                         std::string_view not_integer_message =
                                             "expected a signed 64-bit JSON integer") {
    const auto result = parse_json_integer(value, source);
    switch (result.status) {
    case IntegerStatus::ok: return result.value;
    case IntegerStatus::not_integer:
        reject_input(input_code::invalid_integer, where + ": " + std::string(not_integer_message));
    case IntegerStatus::out_of_range:
        reject_input(input_code::invalid_width,
                     where + ": " + std::string(not_integer_message) +
                         "; literal is outside the signed 64-bit range");
    case IntegerStatus::not_canonical:
        reject_input(input_code::lossy_round_trip,
                     where + ": " + std::string(not_integer_message) +
                         "; literal is not a canonical decimal spelling");
    }
    reject_input(input_code::invalid_integer, where + ": " + std::string(not_integer_message));
}

} // namespace dynamo::detail
