#pragma once

#include <dynamo/vm_program.hpp>

#include <json/json.h>

#include <charconv>
#include <cstddef>
#include <cstdint>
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

// Depth-first scan of the raw bytes. It runs before JsonCpp sees the document so
// a too-deep input is refused with a stable code rather than depending on the
// reader's own limit. Braces and brackets inside strings are ignored.
inline std::size_t json_container_depth(std::string_view text) {
    std::size_t depth = 0, deepest = 0;
    bool in_string = false, escaped = false;
    for (const char c : text) {
        if (in_string) {
            if (escaped) escaped = false;
            else if (c == '\\') escaped = true;
            else if (c == '"') in_string = false;
            continue;
        }
        if (c == '"') in_string = true;
        else if (c == '{' || c == '[') {
            ++depth;
            if (depth > deepest) deepest = depth;
        } else if (c == '}' || c == ']') {
            if (depth > 0) --depth;
        }
    }
    return deepest;
}

// Byte-level gates shared by every JSON entry point: nonempty, no raw NUL, at
// most `input_limit::bytes` and no deeper than `input_limit::nesting`.
inline void check_json_bytes(std::string_view text, std::string_view what) {
    if (text.empty() || text.find('\0') != std::string_view::npos)
        reject_input(input_code::malformed_json,
                     std::string(what) + " must be nonempty JSON without raw NUL");
    if (text.size() > input_limit::bytes)
        reject_input(input_code::too_large,
                     std::string(what) + " exceeds " + describe_limit(input_limit::bytes) +
                         " bytes");
    if (json_container_depth(text) > input_limit::nesting)
        reject_input(input_code::too_deep,
                     std::string(what) + " nests deeper than " +
                         describe_limit(input_limit::nesting) + " containers");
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

// Parse one closed JSON object document under every structural bound. Duplicate
// object keys, trailing bytes after the value and non-container roots are
// refused here; nothing further in the library can see such a document.
inline Json::Value json_document(std::string_view text, std::string_view what) {
    check_json_bytes(text, what);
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
    if (!root.isObject())
        reject_input(input_code::invalid_root, std::string(what) + " must be a JSON object");
    return root;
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
    if (digits.starts_with('-'))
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
