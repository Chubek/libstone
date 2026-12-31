#include "service_records.hpp"
#include "../backend/native.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <set>

namespace mlvm::ilkern::detail {
namespace {

using namespace records;

enum class TypeKind { signed_integer, unsigned_integer, floating, boolean, pointer, aggregate, no_value };

struct Type {
    std::string_view spelling;
    TypeKind kind;
    size_t size;
    size_t alignment;
    std::vector<Type> members{};
    std::vector<size_t> offsets{};
    std::vector<std::string_view> names{};
};

constexpr Type primitives[] = {
    {"i8", TypeKind::signed_integer, 1, 1}, {"u8", TypeKind::unsigned_integer, 1, 1},
    {"i16", TypeKind::signed_integer, 2, 2}, {"u16", TypeKind::unsigned_integer, 2, 2},
    {"i32", TypeKind::signed_integer, 4, 4}, {"u32", TypeKind::unsigned_integer, 4, 4},
    {"i64", TypeKind::signed_integer, 8, 8}, {"u64", TypeKind::unsigned_integer, 8, 8},
    {"f32", TypeKind::floating, 4, 4}, {"f64", TypeKind::floating, 8, 8},
    {"bool", TypeKind::boolean, 1, 1}, {"ptr", TypeKind::pointer, 8, 8},
    {"void", TypeKind::no_value, 0, 1}
};

constexpr size_t byte_limit = 65536;

size_t aligned(size_t offset, size_t alignment)
{
    return (offset + alignment - 1) & ~(alignment - 1);
}

void check_layout(Node record, std::string_view field, size_t expected)
{
    if (const auto *value = get(record, field)) {
        const auto supplied = nonnegative(value, field);
        if (static_cast<unsigned long long>(supplied) != expected)
            throw std::invalid_argument("foreign type has an incompatible " + std::string(field));
    }
}

Type type_of(Node description, size_t depth = 0)
{
    if (depth >= 16)
        throw std::invalid_argument("foreign type is nested too deeply");
    const bool object_type = description && description->kind == MLVM_K_OBJECT;
    const auto spelling = name(object_type ? get(description, "kind") : description, "foreign type");
    if (spelling == "struct") {
        Type result{"struct", TypeKind::aggregate, 0, 1};
        std::set<std::string_view> fields;
        const auto members = sequence(get(description, "fields"), "struct fields", 128);
        if (members.empty())
            throw std::invalid_argument("C structs require at least one field");
        for (auto field : members) {
            const auto field_name = name(get(field, "name"), "field name");
            if (!fields.insert(field_name).second)
                throw std::invalid_argument("duplicate field name: " + std::string(field_name));
            auto type = type_of(get(field, "type"), depth + 1);
            if (type.kind == TypeKind::no_value)
                throw std::invalid_argument("a struct field cannot have void type");
            const auto offset = aligned(result.size, type.alignment);
            if (offset > byte_limit - type.size)
                throw std::invalid_argument("foreign struct exceeds the supported size");
            check_layout(field, "offset", offset);
            result.offsets.push_back(offset);
            result.size = offset + type.size;
            result.alignment = std::max(result.alignment, type.alignment);
            result.names.push_back(field_name);
            result.members.push_back(std::move(type));
        }
        result.size = aligned(result.size, result.alignment);
        check_layout(description, "size", result.size);
        check_layout(description, "alignment", result.alignment);
        return result;
    }

    for (auto primitive : primitives) {
        if (primitive.spelling != spelling)
            continue;
        if (object_type && primitive.kind == TypeKind::pointer)
            if (const auto *pointee = get(description, "to"))
                primitive.members.push_back(type_of(pointee, depth + 1));
        if (object_type) {
            check_layout(description, "size", primitive.size);
            check_layout(description, "alignment", primitive.alignment);
        }
        return primitive;
    }
    throw std::invalid_argument("unsupported C foreign type: " + std::string(spelling));
}

Value describe_type(const Type &type)
{
    auto result = wrap("kind", string(type.spelling));
    put(result.get(), "size", integer(type.size));
    put(result.get(), "alignment", integer(type.alignment));
    if (type.kind == TypeKind::pointer && !type.members.empty())
        put(result.get(), "to", describe_type(type.members.front()));
    if (type.kind == TypeKind::aggregate) {
        auto fields = array();
        for (size_t i = 0; i < type.members.size(); ++i) {
            auto field = wrap("name", string(type.names[i]));
            put(field.get(), "offset", integer(type.offsets[i]));
            put(field.get(), "type", describe_type(type.members[i]));
            push(fields.get(), std::move(field));
        }
        put(result.get(), "fields", std::move(fields));
    }
    return result;
}

bool compatible_types(const Type &left, const Type &right)
{
    // Field names do not affect C foreign layout compatibility. Pointee
    // descriptors, when present, are checked rather than dereferenced.
    if (left.spelling != right.spelling || left.members.size() != right.members.size())
        return false;
    for (size_t i = 0; i < left.members.size(); ++i)
        if (!compatible_types(left.members[i], right.members[i]))
            return false;
    return true;
}

void require_sysv(Node source)
{
    const auto *selected = get(source, "target_abi");
    if (!selected)
        selected = get(source, "abi");
    if (name(selected, "target_abi") != "amd64-sysv")
        throw Unavailable("foreign ABI operations currently support amd64-sysv");
}

std::string_view register_class(const Type &type)
{
    if (type.kind == TypeKind::aggregate)
        throw Unavailable("aggregate register classification is not available");
    if (type.kind == TypeKind::no_value)
        throw std::invalid_argument("void is only supported as a result type");
    return type.kind == TypeKind::floating ? "SSE" : "INTEGER";
}

Value assign_arguments(Node source)
{
    auto args = array();
    for (auto argument : sequence(get(source, "arguments"), "arguments")) {
        const auto type = type_of(get(argument, "type"));
        register_class(type);
        const auto abi_type = type.kind == TypeKind::unsigned_integer ? type.size == 1 ? "i8" :
            type.size == 2 ? "i16" : type.size == 4 ? "i32" : "i64" :
            type.kind == TypeKind::boolean ? "i8" : type.spelling;
        auto lowered = wrap("name", string(name(get(argument, "name"), "argument name")));
        put(lowered.get(), "type", string(abi_type));
        push(args.get(), std::move(lowered));
    }
    auto payload = wrap("arguments", std::move(args));
    put(payload.get(), "abi", string("amd64-sysv"));
    auto options = wrap("operation", string("assign_args"));
    auto response = owned(mlvm_bekern_run("bekern.codegen.calling_convention", payload.get(), options.get()));
    const auto *result = get(response.get(), "result");
    if (text(get(result, "status")) != "ok") {
        const auto diagnostics = items(get(result, "diagnostics"));
        const auto *diagnostic = diagnostics.empty() ? nullptr : diagnostics.front();
        const auto message = std::string(text(get(diagnostic, "message"), "ABI argument assignment failed"));
        if (text(get(diagnostic, "code")) == "unimplemented-operation")
            throw Unavailable(message);
        throw std::invalid_argument(message);
    }
    return clone(get(result, "value"));
}

Value abi_lowering(std::string_view operation, Node source)
{
    if (operation != "classify_arguments" && operation != "assign_registers" &&
        operation != "layout_stack" && operation != "lower_return")
        return {};
    require_sysv(source);
    if (operation == "lower_return") {
        const auto type = type_of(get(source, "return_type"));
        auto result = wrap("type", describe_type(type));
        if (type.kind != TypeKind::no_value) {
            const auto classification = register_class(type);
            put(result.get(), "class", string(classification));
            put(result.get(), "register", string(classification == "SSE" ? "xmm0" : "rax"));
        }
        return result;
    }
    if (operation == "classify_arguments") {
        auto result = array();
        std::set<std::string_view> names;
        for (auto argument : sequence(get(source, "arguments"), "arguments")) {
            const auto arg_name = name(get(argument, "name"), "argument name");
            if (!names.insert(arg_name).second)
                throw std::invalid_argument("duplicate argument name: " + std::string(arg_name));
            const auto type = type_of(get(argument, "type"));
            auto classified = wrap("name", string(arg_name));
            put(classified.get(), "type", describe_type(type));
            put(classified.get(), "class", string(register_class(type)));
            push(result.get(), std::move(classified));
        }
        return wrap("arguments", std::move(result));
    }
    auto assignment = assign_arguments(source);
    if (operation == "assign_registers")
        return assignment;
    auto stack = array();
    for (auto entry : items(get(assignment.get(), "arguments")))
        if (get(get(entry, "location"), "stack_offset"))
            push(stack.get(), clone(entry));
    auto result = wrap("stack_arguments", std::move(stack));
    const auto size = nonnegative(get(assignment.get(), "stack_size"), "stack_size");
    put(result.get(), "argument_bytes", integer(size));
    put(result.get(), "stack_alignment", integer(16));
    put(result.get(), "stack_size", integer(aligned(static_cast<size_t>(size), 16)));
    return result;
}

void write_scalar(const Type &type, Node value, std::span<unsigned char> bytes)
{
    uint64_t bits = 0;
    if (type.kind == TypeKind::floating) {
        double number;
        if (value && value->kind == MLVM_K_INTEGER)
            number = static_cast<double>(value->as.integer);
        else
            number = require(value, MLVM_K_NUMBER, "floating value")->as.number;
        if (!std::isfinite(number) ||
            (type.size == 4 && std::abs(number) > std::numeric_limits<float>::max()))
            throw std::invalid_argument("floating value is out of range");
        if constexpr (std::numeric_limits<float>::is_iec559 && std::numeric_limits<double>::is_iec559 &&
                      sizeof(float) == 4 && sizeof(double) == 8) {
            bits = type.size == 4 ? std::bit_cast<uint32_t>(static_cast<float>(number)) :
                std::bit_cast<uint64_t>(number);
        } else {
            throw Unavailable("this host cannot serialize AMD64 IEEE floating types");
        }
    } else if (type.kind == TypeKind::boolean) {
        bits = flag(value, "boolean value");
    } else if (type.kind == TypeKind::pointer) {
        require(value, MLVM_K_NULL, "null pointer");
    } else {
        const auto number = require(value, MLVM_K_INTEGER, "integer value")->as.integer;
        const auto width = type.size * 8;
        if (type.kind == TypeKind::unsigned_integer &&
            (number < 0 || (width < 64 && static_cast<uint64_t>(number) >= (uint64_t{1} << width))))
            throw std::invalid_argument("unsigned value is out of range");
        if (type.kind == TypeKind::signed_integer && width < 64) {
            const auto limit = int64_t{1} << (width - 1);
            if (number < -limit || number >= limit)
                throw std::invalid_argument("signed value is out of range");
        }
        bits = static_cast<uint64_t>(number);
    }
    for (size_t offset = 0; offset < bytes.size(); ++offset)
        bytes[offset] = static_cast<unsigned char>(bits >> (8 * offset));
}

Value read_scalar(const Type &type, std::span<const unsigned char> bytes)
{
    uint64_t bits = 0;
    for (size_t offset = 0; offset < bytes.size(); ++offset)
        bits |= uint64_t{bytes[offset]} << (8 * offset);
    if (type.kind == TypeKind::boolean) {
        if (bits > 1)
            throw std::invalid_argument("invalid bool object representation");
        return boolean(bits != 0);
    }
    if (type.kind == TypeKind::pointer) {
        if (bits)
            throw std::invalid_argument("non-null pointers cannot cross the record interface");
        return clone(nullptr);
    }
    if (type.kind == TypeKind::floating) {
        if constexpr (std::numeric_limits<float>::is_iec559 && std::numeric_limits<double>::is_iec559 &&
                      sizeof(float) == 4 && sizeof(double) == 8) {
            const double value = type.size == 4 ? std::bit_cast<float>(static_cast<uint32_t>(bits)) :
                std::bit_cast<double>(bits);
            if (!std::isfinite(value))
                throw std::invalid_argument("nonfinite foreign floating value");
            return owned(mlvm_k_number(value));
        } else {
            throw Unavailable("this host cannot deserialize AMD64 IEEE floating types");
        }
    }
    if (type.kind == TypeKind::unsigned_integer && bits > static_cast<uint64_t>(INT64_MAX))
        throw std::invalid_argument("unsigned foreign result does not fit the MLVM integer range");
    if (type.kind == TypeKind::signed_integer && type.size < 8) {
        const auto sign_bit = uint64_t{1} << (type.size * 8 - 1);
        if (bits & sign_bit)
            bits |= ~(sign_bit * 2 - 1);
    }
    return integer(std::bit_cast<int64_t>(bits));
}

void write_value(const Type &type, Node value, std::span<unsigned char> bytes)
{
    if (type.kind == TypeKind::no_value)
        require(value, MLVM_K_NULL, "void value");
    else if (type.kind != TypeKind::aggregate)
        write_scalar(type, value, bytes);
    else {
        require(value, MLVM_K_OBJECT, "foreign struct value");
        if (value->as.object.len != type.names.size())
            throw std::invalid_argument("foreign struct contains missing or unexpected fields");
        for (size_t i = 0; i < type.members.size(); ++i)
            write_value(type.members[i], get(value, type.names[i]), bytes.subspan(type.offsets[i], type.members[i].size));
    }
}

Value read_value(const Type &type, std::span<const unsigned char> bytes)
{
    if (type.kind == TypeKind::no_value)
        return clone(nullptr);
    if (type.kind != TypeKind::aggregate)
        return read_scalar(type, bytes);
    auto result = object();
    for (size_t i = 0; i < type.members.size(); ++i)
        put(result.get(), type.names[i], read_value(type.members[i], bytes.subspan(type.offsets[i], type.members[i].size)));
    return result;
}

Value packed_bytes(std::span<const unsigned char> bytes)
{
    auto result = array();
    for (const auto byte : bytes)
        push(result.get(), integer(byte));
    return result;
}

Value marshalling(std::string_view operation, Node source)
{
    if (operation != "pack_arguments" && operation != "unpack_results" &&
        operation != "convert_scalars" && operation != "convert_aggregate")
        return {};
    require_sysv(source);
    if (operation == "pack_arguments") {
        auto result = array();
        size_t used = 0;
        for (auto argument : sequence(get(source, "arguments"), "arguments")) {
            const auto type = type_of(get(argument, "type"));
            if (type.kind == TypeKind::no_value)
                throw std::invalid_argument("void is only supported as a result type");
            if (used > byte_limit - type.size)
                throw std::invalid_argument("foreign argument bytes exceed the supported count");
            used += type.size;
            std::vector<unsigned char> bytes(type.size);
            write_value(type, get(argument, "value"), bytes);
            auto record = wrap("type", describe_type(type));
            put(record.get(), "bytes", packed_bytes(bytes));
            push(result.get(), std::move(record));
        }
        return wrap("arguments", std::move(result));
    }
    const auto type = type_of(get(source, "type"));
    std::vector<unsigned char> bytes(type.size);
    if (operation == "unpack_results") {
        const auto input = sequence(get(source, "bytes"), "bytes", byte_limit);
        if (input.size() != bytes.size())
            throw std::invalid_argument("foreign result buffer has the wrong size");
        for (size_t i = 0; i < input.size(); ++i) {
            const auto byte = nonnegative(input[i], "byte");
            if (byte > 255)
                throw std::invalid_argument("byte must be between 0 and 255");
            bytes[i] = static_cast<unsigned char>(byte);
        }
        return wrap("value", read_value(type, bytes));
    }
    if ((operation == "convert_aggregate") != (type.kind == TypeKind::aggregate) ||
        type.kind == TypeKind::no_value)
        throw std::invalid_argument("foreign type does not match the conversion operation");
    write_value(type, get(source, "value"), bytes);
    auto result = wrap("value", read_value(type, bytes));
    put(result.get(), "bytes", packed_bytes(bytes));
    return result;
}

Value type_mapping(std::string_view operation, Node source)
{
    if (operation != "map_primitive" && operation != "map_pointer" &&
        operation != "map_struct" && operation != "validate_compatibility")
        return {};
    require_sysv(source);
    const auto type = type_of(get(source, "type"));
    if (operation == "validate_compatibility") {
        const auto other = type_of(get(source, "foreign_type"));
        return wrap("compatible", boolean(compatible_types(type, other)));
    }
    if ((operation == "map_pointer" && type.kind != TypeKind::pointer) ||
        (operation == "map_struct" && type.kind != TypeKind::aggregate) ||
        (operation == "map_primitive" && (type.kind == TypeKind::pointer || type.kind == TypeKind::aggregate)))
        throw std::invalid_argument("foreign type does not match the mapping operation");
    return wrap("ffi_type", describe_type(type));
}

std::vector<std::string_view> printf_types(std::string_view format)
{
    if (format.size() > 16384)
        throw std::invalid_argument("format string exceeds the supported length");
    const auto digit = [](char ch) { return ch >= '0' && ch <= '9'; };
    std::vector<std::string_view> types;
    for (size_t position = 0; position < format.size(); ++position) {
        if (format[position] != '%')
            continue;
        if (++position == format.size())
            throw std::invalid_argument("incomplete printf conversion");
        if (format[position] == '%')
            continue;
        const auto start_flags = position;
        while (position < format.size() && std::string_view("-+ #0").find(format[position]) != std::string_view::npos)
            ++position;
        const auto flags = format.substr(start_flags, position - start_flags);
        if (position < format.size() && format[position] == '*') {
            types.push_back("i32");
            ++position;
        } else {
            while (position < format.size() && digit(format[position]))
                ++position;
        }
        const bool precision = position < format.size() && format[position] == '.';
        if (precision) {
            ++position;
            if (position < format.size() && format[position] == '*') {
                types.push_back("i32");
                ++position;
            } else {
                while (position < format.size() && digit(format[position]))
                    ++position;
            }
        }
        std::string_view length;
        if (position < format.size() && std::string_view("hljztL").find(format[position]) != std::string_view::npos) {
            const auto start = position++;
            if (position < format.size() && (format[start] == 'h' || format[start] == 'l') &&
                format[position] == format[start])
                ++position;
            length = format.substr(start, position - start);
        }
        if (position == format.size())
            throw std::invalid_argument("incomplete printf conversion");
        const auto conversion = format[position];
        const bool floating = std::string_view("aAeEfFgG").find(conversion) != std::string_view::npos;
        const bool signed_integer = conversion == 'd' || conversion == 'i';
        const bool unsigned_integer = std::string_view("ouxX").find(conversion) != std::string_view::npos;
        if ((!floating && !signed_integer && flags.find_first_of("+ ") != std::string_view::npos) ||
            (!floating && conversion != 'o' && conversion != 'x' && conversion != 'X' &&
             flags.find('#') != std::string_view::npos) ||
            (!floating && !signed_integer && !unsigned_integer && flags.find('0') != std::string_view::npos) ||
            (!floating && !signed_integer && !unsigned_integer && conversion != 's' && precision))
            throw std::invalid_argument("invalid printf flags or precision for conversion");
        if (signed_integer || unsigned_integer) {
            if (length == "h" || length == "hh")
                types.push_back("i32");
            else if (length == "L")
                throw std::invalid_argument("invalid printf integer length modifier");
            else if (length.empty())
                types.push_back(signed_integer ? "i32" : "u32");
            else
                types.push_back(signed_integer ? "i64" : "u64");
        } else if (floating) {
            if (!length.empty() && length != "l")
                throw Unavailable("unsupported printf floating length modifier");
            types.push_back("f64");
        } else if ((conversion == 'c' || conversion == 's' || conversion == 'p') && length.empty()) {
            types.push_back(conversion == 'c' ? "i32" : "ptr");
        } else {
            throw Unavailable("unsupported printf conversion or length modifier");
        }
    }
    return types;
}

Value validate_format(Node source)
{
    const auto format = text(require(get(source, "format"), MLVM_K_STRING, "printf format"));
    const auto expected = printf_types(format);
    const auto supplied = sequence(get(source, "argument_types"), "promoted argument types");
    auto expected_types = array();
    auto mismatches = array();
    for (size_t i = 0; i < expected.size(); ++i) {
        push(expected_types.get(), string(expected[i]));
        if (i >= supplied.size() || type_of(supplied[i]).spelling != expected[i])
            push(mismatches.get(), integer(i));
    }
    for (size_t i = expected.size(); i < supplied.size(); ++i)
        push(mismatches.get(), integer(i));
    auto result = wrap("valid", boolean(mismatches->as.array.len == 0));
    put(result.get(), "expected_types", std::move(expected_types));
    put(result.get(), "mismatched_arguments", std::move(mismatches));
    return result;
}

Value promote_arguments(Node source)
{
    const auto arguments = sequence(get(source, "arguments"), "arguments");
    const auto fixed = nonnegative(get(source, "fixed_count"), "fixed_count");
    if (static_cast<unsigned long long>(fixed) > arguments.size())
        throw std::invalid_argument("fixed_count exceeds the argument count");
    auto result = array();
    for (size_t i = 0; i < arguments.size(); ++i) {
        auto type = type_of(get(arguments[i], "type"));
        if (type.kind == TypeKind::no_value)
            throw std::invalid_argument("void is only supported as a result type");
        std::vector<unsigned char> bytes(type.size);
        write_value(type, get(arguments[i], "value"), bytes);
        auto value = read_value(type, bytes);
        auto spelling = type.spelling;
        if (i >= static_cast<size_t>(fixed)) {
            if (spelling == "f32")
                spelling = "f64";
            if (type.kind == TypeKind::boolean) {
                spelling = "i32";
                value = integer(value->as.boolean);
            } else if (type.size < 4 && (type.kind == TypeKind::signed_integer ||
                                         type.kind == TypeKind::unsigned_integer)) {
                spelling = "i32";
            }
        }
        auto argument = clone(arguments[i]);
        if (spelling != type.spelling)
            put(argument.get(), "type", string(spelling));
        put(argument.get(), "value", std::move(value));
        push(result.get(), std::move(argument));
    }
    auto promoted = wrap("arguments", std::move(result));
    put(promoted.get(), "fixed_count", integer(fixed));
    return promoted;
}

// SysV AMD64 uses six eight-byte integer slots followed by eight 16-byte
// vector slots. The model stores bytes, never host addresses or a C va_list.
constexpr size_t gp_limit = 6 * 8;
constexpr size_t fp_limit = gp_limit + 8 * 16;
constexpr std::string_view va_list_format = "mlvm.amd64-sysv.va-list.v1";

struct VaOffsets {
    size_t gp = 0;
    size_t fp = gp_limit;
    size_t overflow = 0;

    struct Slot {
        bool stack;
        size_t offset;
    };

    Slot take(const Type &type)
    {
        register_class(type); // Reject anything outside the scalar ABI profile.
        if (type.kind == TypeKind::floating && fp < fp_limit) {
            const auto prior = fp;
            fp += 16;
            return {false, prior};
        }
        if (type.kind != TypeKind::floating && gp < gp_limit) {
            const auto prior = gp;
            gp += 8;
            return {false, prior};
        }
        const auto prior = overflow;
        overflow += 8;
        if (overflow > byte_limit)
            throw std::invalid_argument("variadic overflow area exceeds the supported size");
        return {true, prior};
    }

    void store(mlvm_k_value *state) const
    {
        put(state, "gp_offset", integer(gp));
        put(state, "fp_offset", integer(fp));
        put(state, "overflow_offset", integer(overflow));
    }
};

std::vector<unsigned char> read_byte_array(Node bytes, std::string_view label)
{
    const auto input = sequence(bytes, label, byte_limit);
    std::vector<unsigned char> result;
    result.reserve(input.size());
    for (auto item : input) {
        const auto byte = nonnegative(item, "byte");
        if (byte > 255)
            throw std::invalid_argument("byte must be between 0 and 255");
        result.push_back(static_cast<unsigned char>(byte));
    }
    return result;
}

Type va_type(Node value)
{
    auto type = type_of(value);
    register_class(type);
    if (type.kind == TypeKind::boolean || type.spelling == "f32" ||
        (type.size < 4 && type.kind != TypeKind::pointer))
        throw std::invalid_argument("va_arg requires a type after default argument promotions");
    return type;
}

Value build_va_list(Node source)
{
    const auto promoted = promote_arguments(source);
    const auto arguments = sequence(get(promoted.get(), "arguments"), "promoted arguments");
    const auto fixed = static_cast<size_t>(get(promoted.get(), "fixed_count")->as.integer);
    VaOffsets next;
    std::vector<unsigned char> registers(fp_limit);
    std::vector<unsigned char> overflow;
    auto types = array();
    auto descriptors = array();
    VaOffsets entry;
    for (size_t i = 0; i < arguments.size(); ++i) {
        if (i == fixed)
            entry = next;
        const auto *descriptor = get(arguments[i], "type");
        const auto type = i < fixed ? type_of(descriptor) : va_type(descriptor);
        const auto slot = next.take(type);
        if (slot.stack)
            overflow.resize(next.overflow);
        auto &area = slot.stack ? overflow : registers;
        write_value(type, get(arguments[i], "value"), std::span(area).subspan(slot.offset, type.size));
        if (i >= fixed) {
            push(types.get(), clone(descriptor));
            push(descriptors.get(), clone(arguments[i]));
        }
    }
    if (fixed == arguments.size())
        entry = next;
    auto state = wrap("format", string(va_list_format));
    entry.store(state.get());
    put(state.get(), "register_save_area", packed_bytes(registers));
    put(state.get(), "overflow_arg_area", packed_bytes(overflow));
    put(state.get(), "argument_types", std::move(types));
    put(state.get(), "arguments", std::move(descriptors));
    put(state.get(), "cursor", integer(0));
    return wrap("va_list", std::move(state));
}

Value read_va_arg(Node source)
{
    const auto *state = require(get(source, "va_list"), MLVM_K_OBJECT, "owned va_list state");
    if (text(get(state, "format")) != va_list_format)
        throw std::invalid_argument("unknown AMD64 SysV va_list state format");
    const auto types = sequence(get(state, "argument_types"), "va_list argument types");
    const auto descriptors = sequence(get(state, "arguments"), "va_list arguments");
    if (descriptors.size() != types.size())
        throw std::invalid_argument("va_list arguments and types differ in length");
    const auto cursor = nonnegative(get(state, "cursor"), "va_list cursor");
    if (static_cast<unsigned long long>(cursor) >= types.size())
        throw std::invalid_argument("va_list is exhausted");
    const auto requested = va_type(get(source, "type"));
    const auto expected = va_type(types[static_cast<size_t>(cursor)]);
    if (!compatible_types(expected, va_type(get(descriptors[static_cast<size_t>(cursor)], "type"))))
        throw std::invalid_argument("va_list argument descriptor disagrees with its type");
    if (!compatible_types(requested, expected))
        throw std::invalid_argument("va_arg type does not match the actual promoted argument");
    const auto gp = nonnegative(get(state, "gp_offset"), "gp_offset");
    const auto fp = nonnegative(get(state, "fp_offset"), "fp_offset");
    const auto stack = nonnegative(get(state, "overflow_offset"), "overflow_offset");
    const auto registers = read_byte_array(get(state, "register_save_area"), "register save area");
    const auto overflow = read_byte_array(get(state, "overflow_arg_area"), "overflow argument area");
    if (static_cast<unsigned long long>(gp) > gp_limit || gp % 8 ||
        fp < static_cast<long long>(gp_limit) || static_cast<unsigned long long>(fp) > fp_limit ||
        (fp - gp_limit) % 16 || static_cast<unsigned long long>(stack) > overflow.size() ||
        stack % 8 || overflow.size() % 8 || registers.size() != fp_limit)
        throw std::invalid_argument("malformed AMD64 SysV va_list storage or offsets");
    VaOffsets next{static_cast<size_t>(gp), static_cast<size_t>(fp), static_cast<size_t>(stack)};
    const auto slot = next.take(requested);
    const auto &area = slot.stack ? overflow : registers;
    if (slot.offset > area.size() || requested.size > area.size() - slot.offset)
        throw std::invalid_argument("va_arg extends beyond the owned storage");
    auto advanced = clone(state);
    next.store(advanced.get());
    put(advanced.get(), "cursor", integer(cursor + 1));
    auto result = wrap("value", read_value(requested, std::span(area).subspan(slot.offset, requested.size)));
    put(result.get(), "argument", clone(descriptors[static_cast<size_t>(cursor)]));
    put(result.get(), "va_list", std::move(advanced));
    return result;
}

Value variadic(std::string_view operation, Node source)
{
    if (operation != "promote_arguments" && operation != "validate_format" &&
        operation != "build_va_list" && operation != "read_va_arg")
        return {};
    require_sysv(source);
    if (operation == "validate_format")
        return validate_format(source);
    if (operation == "build_va_list")
        return build_va_list(source);
    if (operation == "read_va_arg")
        return read_va_arg(source);
    return promote_arguments(source);
}

Value error_translation(std::string_view operation, Node source)
{
    if (operation != "encode_exception" && operation != "decode_error")
        return {};
    const bool encode = operation == "encode_exception";
    const auto exception = encode ? name(get(source, "exception"), "exception name") : std::string_view{};
    const auto code = encode ? 0 : require(get(source, "code"), MLVM_K_INTEGER, "error code")->as.integer;
    std::set<std::string_view> seen_names;
    std::set<long long> seen_codes;
    Value match;
    for (auto entry : sequence(get(source, "errors"), "error translations")) {
        const auto error_name = name(get(entry, "exception"), "exception name");
        const auto error_code = require(get(entry, "code"), MLVM_K_INTEGER, "error code")->as.integer;
        if (!seen_names.insert(error_name).second || !seen_codes.insert(error_code).second)
            throw std::invalid_argument("foreign error translation is not bijective");
        if ((encode && error_name == exception) || (!encode && error_code == code))
            match = clone(entry);
    }
    if (!match)
        throw std::invalid_argument("no translation for foreign exception or error code");
    return match;
}

Value native_symbol(std::string_view operation, Node source)
{
    if (operation != "lookup_symbol" && operation != "check_version" && operation != "apply_visibility")
        return {};
    const auto symbol = name(get(source, "symbol"), "symbol name");
    const auto *manifest = get(source, "library_manifest");
    const auto library = name(get(manifest, "id"), "library manifest id");
    const auto *version_input = get(source, "version");
    const auto requested_version = version_input ? name(version_input, "version") : std::string_view{};
    if (operation == "check_version" && requested_version.empty())
        throw std::invalid_argument("check_version requires a version");
    bool version_found = false;
    const mlvm_k_value *found = nullptr;
    for (auto candidate : sequence(get(manifest, "symbols"), "manifest symbols")) {
        if (name(get(candidate, "name"), "symbol name") != symbol)
            continue;
        const auto *version_value = get(candidate, "version");
        const auto version = version_value ? name(version_value, "symbol version") : std::string_view{};
        const auto *default_version = get(candidate, "default");
        const auto is_default = default_version ? flag(default_version, "default version") : version.empty();
        const auto visibility = name(get(candidate, "visibility"), "symbol visibility");
        if (visibility != "default" && visibility != "protected" && visibility != "hidden" &&
            visibility != "internal")
            throw std::invalid_argument("unknown symbol visibility");
        if (requested_version.empty() ? !is_default : requested_version != version)
            continue;
        if (found)
            throw std::invalid_argument("ambiguous symbol/version in the library manifest");
        found = candidate;
        version_found = visibility == "default" || visibility == "protected";
    }
    if (operation == "check_version")
        return wrap("compatible", boolean(version_found));
    if (!found)
        throw std::invalid_argument("symbol or version not in the supplied library manifest");
    if (operation == "apply_visibility")
        return wrap("visible", boolean(version_found));
    if (!version_found)
        throw std::invalid_argument("symbol is not visible outside its defining library");
    auto binding = wrap("library", string(library));
    put(binding.get(), "symbol", string(symbol));
    put(binding.get(), "version", clone(get(found, "version")));
    put(binding.get(), "visibility", clone(get(found, "visibility")));
    return binding;
}

} // namespace

Value foreign_interface(std::string_view kernel, std::string_view operation, const mlvm_k_value *source)
{
    if (kernel == "abi_lowering")
        return abi_lowering(operation, source);
    if (kernel == "call_marshalling")
        return marshalling(operation, source);
    if (kernel == "ffi_type_mapping")
        return type_mapping(operation, source);
    if (kernel == "variadic_adapter")
        return variadic(operation, source);
    if (kernel == "foreign_exception")
        return error_translation(operation, source);
    if (kernel == "native_symbol")
        return native_symbol(operation, source);
    return {};
}

} // namespace mlvm::ilkern::detail
