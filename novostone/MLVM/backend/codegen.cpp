#include "detail.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <set>

#ifdef MLVM_HAVE_SANDSTONE
#include <assembler.h>

#include <filesystem>
#include <fstream>
#include <random>
#endif

namespace mlvm::bekern::detail {
namespace {

constexpr std::string_view hex_digits = "0123456789abcdef";

bool has_kind(const mlvm_k_value *value, mlvm_k_kind kind)
{
    return value && value->kind == kind;
}

const mlvm_k_value *field(const mlvm_k_value *value, std::string_view key,
                          const mlvm_k_value *fallback)
{
    if (const auto *member = get(value, key))
        return member;
    return fallback;
}

const mlvm_k_value *sequence(const mlvm_k_value *value, std::string_view key)
{
    if (value && value->kind != MLVM_K_ARRAY)
        throw std::invalid_argument("'" + std::string(key) + "' must be a sequence");
    return value;
}

const mlvm_k_value *instructions(const mlvm_k_value *payload)
{
    for (const auto *key : {"instructions", "ops", "machine_ir", "ir"})
        if (const auto *value = get(payload, key))
            return sequence(value, key);
    return nullptr;
}

Value copy_sequence(const mlvm_k_value *value)
{
    return value ? clone(value) : array();
}

size_t count(const mlvm_k_value *value)
{
    return value ? value->as.array.len : 0;
}

// Several result keys are formed with Python's str(), including keys for
// non-string arguments and spill slots. Nested strings use repr() instead.
std::string python_quoted(std::string_view value)
{
    const char quote = value.find('\'') != value.npos && value.find('"') == value.npos
        ? '"' : '\'';
    std::string result(1, quote);
    for (const unsigned char ch : value) {
        switch (ch) {
        case '\n': result += "\\n"; break;
        case '\r': result += "\\r"; break;
        case '\t': result += "\\t"; break;
        default:
            if (ch < 32 || ch == 127) {
                result += "\\x";
                result += hex_digits[ch >> 4];
                result += hex_digits[ch & 15];
            } else {
                if (ch == quote || ch == '\\')
                    result += '\\';
                result += static_cast<char>(ch);
            }
        }
    }
    return result + quote;
}

std::string display(const mlvm_k_value *value, bool nested = false)
{
    switch (value->kind) {
    case MLVM_K_NULL: return "None";
    case MLVM_K_BOOL: return value->as.boolean ? "True" : "False";
    case MLVM_K_INTEGER: return std::to_string(value->as.integer);
    case MLVM_K_STRING: return nested ? python_quoted(text(value)) : std::string(text(value));
    case MLVM_K_NUMBER: {
        const double number = value->as.number;
        const double magnitude = std::abs(number);
        const auto format = magnitude == 0 || (magnitude >= 1e-4 && magnitude < 1e16)
            ? std::chars_format::fixed : std::chars_format::scientific;
        char buffer[64];
        const auto [end, error] = std::to_chars(buffer, buffer + sizeof(buffer), number, format);
        if (error != std::errc{})
            throw std::invalid_argument("cannot format number");
        std::string result(buffer, end);
        if (format == std::chars_format::fixed && result.find('.') == result.npos)
            result += ".0";
        return result;
    }
    case MLVM_K_ARRAY: {
        std::string result = "[";
        for (size_t i = 0; i < value->as.array.len; ++i) {
            if (i)
                result += ", ";
            result += display(value->as.array.items[i], true);
        }
        return result + ']';
    }
    case MLVM_K_OBJECT: {
        std::string result = "{";
        for (size_t i = 0; i < value->as.object.len; ++i) {
            if (i)
                result += ", ";
            result += python_quoted(value->as.object.keys[i]) + ": ";
            result += display(value->as.object.values[i], true);
        }
        return result + '}';
    }
    }
    throw std::invalid_argument("invalid value kind");
}

long long parse_integer(std::string_view input, int base)
{
    constexpr std::string_view whitespace = " \t\r\n\v\f";
    const auto start = input.find_first_not_of(whitespace);
    if (start == input.npos)
        throw std::invalid_argument("expected an integer");
    input = input.substr(start, input.find_last_not_of(whitespace) - start + 1);
    if (input.front() == '+') {
        input.remove_prefix(1);
        if (input.empty() || input.front() == '-')
            throw std::invalid_argument("expected an integer");
    }

    std::string digits;
    if (input.front() == '-') {
        digits += '-';
        input.remove_prefix(1);
    }
    if (base == 16 && (input.starts_with("0x") || input.starts_with("0X"))) {
        input.remove_prefix(2);
        if (input.starts_with('_'))
            input.remove_prefix(1);
    }
    bool previous_digit = false;
    for (const char ch : input) {
        if (ch == '_' && previous_digit) {
            previous_digit = false;
            continue;
        }
        const auto digit = hex_digits.find(ch >= 'A' && ch <= 'F' ? ch - 'A' + 'a' : ch);
        if (digit >= static_cast<size_t>(base))
            throw std::invalid_argument("expected an integer");
        digits += ch;
        previous_digit = true;
    }
    long long value = 0;
    const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), value, base);
    if (!previous_digit || error != std::errc{} || end != digits.data() + digits.size())
        throw std::invalid_argument("invalid or out-of-range integer");
    return value;
}

long long as_integer(const mlvm_k_value *value, long long fallback)
{
    if (!value)
        return fallback;
    if (value->kind == MLVM_K_INTEGER)
        return value->as.integer;
    if (value->kind == MLVM_K_BOOL)
        return value->as.boolean;
    if (value->kind == MLVM_K_STRING)
        return parse_integer(text(value), 10);
    if (value->kind == MLVM_K_NUMBER) {
        const double bound = std::ldexp(1.0, std::numeric_limits<long long>::digits);
        if (value->as.number >= -bound && value->as.number < bound)
            return static_cast<long long>(value->as.number);
    }
    throw std::invalid_argument("expected a signed integer");
}

Value utility(std::string_view operation, const mlvm_k_value *payload)
{
    if (operation != "validate_input" && operation != "normalize" && operation != "summarize")
        return {};
    const auto *source = field(payload, "instructions", get(payload, "machine_ir"));
    if (source && source->kind != MLVM_K_ARRAY)
        throw std::invalid_argument("instructions must be a list");
    auto result = object();
    if (operation == "validate_input") {
        put(result.get(), "valid", boolean(true));
        put(result.get(), "count", integer(count(source)));
    } else if (operation == "normalize") {
        auto normalized = array();
        bool changed = false;
        for (const auto *instruction : items(source)) {
            auto item = instruction->kind == MLVM_K_OBJECT ? clone(instruction) : object();
            if (!get(item.get(), "opcode")) {
                changed = true;
                if (instruction->kind != MLVM_K_OBJECT)
                    put(item.get(), "opcode", string(display(instruction)));
                else if (const auto *op = get(instruction, "op"))
                    put(item.get(), "opcode", clone(op));
                else
                    put(item.get(), "opcode", string("nop"));
            }
            push(normalized.get(), std::move(item));
        }
        put(result.get(), "instructions", std::move(normalized));
        put(result.get(), "changed", boolean(changed));
    } else {
        std::set<std::string> unique;
        for (const auto *instruction : items(source)) {
            if (instruction->kind != MLVM_K_OBJECT)
                continue;
            const auto *opcode = field(instruction, "opcode", get(instruction, "op"));
            unique.insert(opcode ? display(opcode) : "");
        }
        auto opcodes = array();
        for (const auto &opcode : unique)
            push(opcodes.get(), string(opcode));
        put(result.get(), "count", integer(count(source)));
        put(result.get(), "unique", integer(unique.size()));
        put(result.get(), "opcodes", std::move(opcodes));
    }
    return result;
}

Value print_assembly(const mlvm_k_value *payload)
{
    const auto *source = instructions(payload);
    std::string assembly;
    for (size_t i = 0; i < count(source); ++i) {
        const auto *instruction = source->as.array.items[i];
        if (i)
            assembly += '\n';
        if (instruction->kind == MLVM_K_STRING) {
            assembly += text(instruction);
        } else if (instruction->kind == MLVM_K_OBJECT) {
            if (const auto *line = get(instruction, "text")) {
                if (!has_kind(line, MLVM_K_STRING))
                    throw std::invalid_argument("assembly text must be a string");
                assembly += text(line);
                continue;
            }
            const auto opcode = text(field(instruction, "opcode", get(instruction, "op")));
            if (opcode.empty() || opcode.find_first_of(" \t\r\n") != opcode.npos)
                throw std::invalid_argument("machine instruction requires a single opcode");
            if (const auto *indent = get(instruction, "indent");
                has_kind(indent, MLVM_K_BOOL) && indent->as.boolean)
                assembly += "    ";
            assembly += opcode;
            const auto *operands = sequence(field(instruction, "operands", get(instruction, "args")),
                                            "operands");
            for (size_t j = 0; j < count(operands); ++j) {
                const auto *operand = operands->as.array.items[j];
                if (has_kind(operand, MLVM_K_INTEGER)) {
                    assembly += j ? ", " : " ";
                    assembly += std::to_string(operand->as.integer);
                } else if (has_kind(operand, MLVM_K_STRING) && !text(operand).empty() &&
                           text(operand).find_first_of("\r\n") == std::string_view::npos) {
                    assembly += j ? ", " : " ";
                    assembly += text(operand);
                } else {
                    throw std::invalid_argument("assembly operands must be integers or single-line strings");
                }
            }
        } else {
            throw std::invalid_argument("instructions must contain strings or objects");
        }
    }
    auto result = object();
    put(result.get(), "assembly", string(assembly));
    put(result.get(), "line_count", integer(count(source)));
    return result;
}

#ifdef MLVM_HAVE_SANDSTONE
// Sandstone's native object writer takes a file path; keep that file private
// and return its contents using the same owned value contract as flat output.
class ObjectFile {
public:
    ObjectFile()
    {
        std::random_device random;
        const auto temporary = std::filesystem::temp_directory_path();
        for (int attempt = 0; attempt < 8; ++attempt) {
            directory = temporary / ("mlvm-bekern-" + std::to_string(random()) +
                                     "-" + std::to_string(random()));
            if (std::filesystem::create_directory(directory))
                break;
            directory.clear();
        }
        if (directory.empty())
            throw std::runtime_error("cannot create a temporary object directory");
        try {
            std::filesystem::permissions(directory, std::filesystem::perms::owner_all);
            path = directory / "artifact.o";
        } catch (...) {
            cleanup();
            throw;
        }
    }

    ~ObjectFile() { cleanup(); }
    ObjectFile(const ObjectFile &) = delete;
    ObjectFile &operator=(const ObjectFile &) = delete;

    std::filesystem::path path;

private:
    std::filesystem::path directory;

    void cleanup() const
    {
        std::error_code ignored;
        if (!path.empty())
            std::filesystem::remove(path, ignored);
        std::filesystem::remove(directory, ignored);
    }
};
#endif

Value assemble_binary(const mlvm_k_value *payload, const mlvm_k_value *assembly)
{
    if (!has_kind(assembly, MLVM_K_STRING))
        throw std::invalid_argument("assembly must be a string");
    if (get(payload, "values") || get(payload, "words"))
        throw std::invalid_argument("assembly cannot be combined with values or words");
    const auto target = text(get(payload, "target"));
    if (target != "amd64" && target != "aarch64" && target != "riscv64")
        throw std::invalid_argument("assembly target must be amd64, aarch64, or riscv64");
    const auto *requested_format = get(payload, "format");
    const auto format = requested_format ? text(requested_format) : "bin";
    if (format != "bin" && format != "elf")
        throw std::invalid_argument("assembly format must be bin or elf");
#ifndef MLVM_HAVE_SANDSTONE
    throw mlvm::ilkern::detail::Unavailable("Sandstone assembler support is unavailable in this MLVM build");
#else
    sandstone_asm_t *context = nullptr;
    char error[512] = {};
    if (sandstone_asm_new_target(&context, target.data(), error, sizeof(error)) != 0)
        throw std::runtime_error(std::string("Sandstone: ") + error);
    const std::unique_ptr<sandstone_asm_t, decltype(&sandstone_asm_free)> owner(context, sandstone_asm_free);
    const auto check = [context](int status) {
        if (status != 0)
            throw std::runtime_error(std::string("Sandstone: ") + sandstone_asm_error(context));
    };

    auto bytes = array();
    std::string hex;
    const auto append = [&](unsigned char byte) {
        push(bytes.get(), integer(byte));
        hex += hex_digits[byte >> 4];
        hex += hex_digits[byte & 15];
    };
    const auto *source = text(assembly).data();
    if (format == "bin") {
        check(sandstone_asm_assemble_string(context, source, "<mlvm-assembly>"));
        const std::uint8_t *image = nullptr;
        size_t size = 0;
        check(sandstone_asm_flat_image(context, &image, &size));
        for (size_t i = 0; i < size; ++i)
            append(image[i]);
    } else {
        const ObjectFile output;
        check(sandstone_asm_assemble_elf(context, source, "<mlvm-assembly>", output.path.string().c_str()));
        std::ifstream file(output.path, std::ios::binary);
        char buffer[4096];
        while (file.read(buffer, sizeof(buffer)) || file.gcount()) {
            for (std::streamsize i = 0; i < file.gcount(); ++i)
                append(static_cast<unsigned char>(buffer[i]));
        }
        if (!file.eof() || file.bad())
            throw std::runtime_error("cannot read the Sandstone ELF object");
    }
    auto result = object();
    put(result.get(), "size", integer(count(bytes.get())));
    put(result.get(), "bytes", std::move(bytes));
    put(result.get(), "hex", string(hex));
    put(result.get(), "target", string(target));
    put(result.get(), "format", string(format));
    put(result.get(), "provider", string("sandstone"));
    return result;
#endif
}

Value binary_encoding(std::string_view operation, const mlvm_k_value *payload)
{
    if (operation != "encode_instruction" && operation != "build_binary" &&
        operation != "encode_relocation")
        return {};
    if (operation == "build_binary") {
        if (const auto *assembly = get(payload, "assembly"))
            return assemble_binary(payload, assembly);
    }
    if (operation.starts_with("encode_") && get(payload, "instruction"))
        throw std::invalid_argument("binary_encoding: unsupported textual instruction " +
                                    python_quoted(display(get(payload, "instruction"))) +
                                    "; use the kernel's structured encoding operation");
    auto result = object();
    if (operation == "encode_relocation") {
        const auto *relocations = sequence(field(payload, "relocations", get(payload, "jumps")),
                                           "relocations");
        put(result.get(), "relocations", copy_sequence(relocations));
        put(result.get(), "count", integer(count(relocations)));
        return result;
    }
    const auto *values = sequence(field(payload, "values", get(payload, "words")), "values");
    constexpr int width = 4;
    auto bytes = array();
    std::string hex;
    for (const auto *entry : items(values)) {
        long long word;
        if (entry->kind == MLVM_K_STRING) {
            auto input = text(entry);
            const bool hexadecimal = input.starts_with("0x");
            if (hexadecimal)
                input.remove_prefix(2);
            word = parse_integer(input, hexadecimal ? 16 : 10);
        } else if (entry->kind == MLVM_K_INTEGER || entry->kind == MLVM_K_BOOL) {
            word = as_integer(entry, 0);
        } else {
            throw std::invalid_argument("values must be integers or integer strings");
        }
        if (word < 0 || word > 0xffffffffLL)
            throw std::invalid_argument("word does not fit in four unsigned bytes");
        for (int offset = 0; offset < width; ++offset) {
            const auto byte = (word >> (offset * 8)) & 0xff;
            push(bytes.get(), integer(byte));
            hex += hex_digits[byte >> 4];
            hex += hex_digits[byte & 15];
        }
    }
    put(result.get(), "bytes", std::move(bytes));
    put(result.get(), "hex", string(hex));
    put(result.get(), "width", integer(width));
    put(result.get(), "count", integer(count(values)));
    return result;
}

Value calling_convention(std::string_view operation, const mlvm_k_value *payload)
{
    if (operation != "assign_args" && operation != "lower_call" && operation != "lower_return")
        return {};
    if (text(get(payload, "abi")) == "amd64-sysv") {
        if (operation != "assign_args")
            throw std::invalid_argument("amd64-sysv supports assign_args only; call and return lowering require operand moves");
        const auto *args = sequence(field(payload, "args", get(payload, "arguments")), "args");
        constexpr std::string_view gpr[] = {"rdi", "rsi", "rdx", "rcx", "r8", "r9"};
        constexpr std::string_view xmm[] = {"xmm0", "xmm1", "xmm2", "xmm3",
                                            "xmm4", "xmm5", "xmm6", "xmm7"};
        size_t gi = 0, fi = 0, stack = 0;
        std::set<std::string> names;
        auto locations = object();
        auto ordered = array();
        for (const auto *arg : items(args)) {
            if (!has_kind(arg, MLVM_K_OBJECT) || !has_kind(get(arg, "name"), MLVM_K_STRING) ||
                !has_kind(get(arg, "type"), MLVM_K_STRING))
                throw std::invalid_argument("amd64-sysv arguments require string name and type");
            const auto name = std::string(text(get(arg, "name")));
            const auto type = text(get(arg, "type"));
            if (name.empty() || !names.insert(name).second)
                throw std::invalid_argument("amd64-sysv argument names must be nonempty and unique");
            const bool fp = type == "f32" || type == "f64";
            if (!fp && type != "i8" && type != "i16" && type != "i32" &&
                type != "i64" && type != "ptr")
                throw std::invalid_argument("unsupported amd64-sysv argument type");
            Value location;
            if (fp && fi < std::size(xmm))
                location = string(xmm[fi++]);
            else if (!fp && gi < std::size(gpr))
                location = string(gpr[gi++]);
            else {
                if (stack > static_cast<size_t>(std::numeric_limits<long long>::max() - 8))
                    throw std::invalid_argument("argument stack size is out of range");
                location = object();
                // Offset from the caller's RSP immediately before call.
                put(location.get(), "stack_offset", integer(stack));
                stack += 8;
            }
            auto record = object();
            put(record.get(), "name", string(name));
            put(record.get(), "location", clone(location.get()));
            push(ordered.get(), std::move(record));
            put(locations.get(), name, std::move(location));
        }
        auto result = object();
        put(result.get(), "locations", std::move(locations));
        put(result.get(), "arguments", std::move(ordered));
        put(result.get(), "integer_registers_used", integer(gi));
        put(result.get(), "vector_registers_used", integer(fi));
        put(result.get(), "registers_used", integer(gi + fi));
        put(result.get(), "stack_args", integer(stack / 8));
        put(result.get(), "stack_size", integer(stack));
        return result;
    }
    const auto *args = sequence(field(payload, "args", get(payload, "arguments")), "args");
    auto result = object();
    if (operation == "assign_args") {
        const auto *registers = field(payload, "registers", get(payload, "regclass"));
        const bool supplied = has_kind(registers, MLVM_K_ARRAY);
        const size_t used = supplied
            ? std::min(count(args), count(registers))
            : std::min(count(args), static_cast<size_t>(std::max(
                  0LL, as_integer(get(payload, "register_count"), 4))));
        auto locations = object();
        for (size_t i = 0; i < count(args); ++i) {
            Value location;
            if (i < used) {
                location = string(supplied ? display(registers->as.array.items[i])
                                           : "r" + std::to_string(i));
            } else {
                location = object();
                put(location.get(), "stack_offset", integer((i - used) * 8));
            }
            put(locations.get(), display(args->as.array.items[i]), std::move(location));
        }
        put(result.get(), "locations", std::move(locations));
        put(result.get(), "registers_used", integer(used));
        put(result.get(), "stack_args", integer(count(args) - used));
    } else {
        const auto *callee = field(payload, "target", get(payload, "callee"));
        const auto target = callee ? display(callee) : "";
        auto instruction = object();
        put(instruction.get(), "opcode", string(operation == "lower_call" ? "call" : "ret"));
        put(instruction.get(), "target", string(target));
        put(instruction.get(), "args", copy_sequence(args));
        auto output = array();
        push(output.get(), std::move(instruction));
        put(result.get(), "instructions", std::move(output));
        put(result.get(), "target", string(target));
    }
    return result;
}

Value lower_frame(const mlvm_k_value *payload, const mlvm_k_value *options)
{
    constexpr long long default_limit = 0x7fffffff;
    const auto *constraints = get(payload, "target_constraints");
    const auto limit = !constraints || constraints->kind == MLVM_K_OBJECT
        ? as_integer(field(constraints, "max_immediate", get(options, "max_immediate")), default_limit)
        : default_limit;
    auto output = copy_sequence(instructions(payload));
    auto diagnostics = array();
    for (size_t i = 0; i < count(output.get()); ++i) {
        auto *instruction = output->as.array.items[i];
        const auto *immediate = get(instruction, "immediate");
        if (!immediate)
            continue;
        const auto value = as_integer(immediate, 0);
        if (limit >= 0 && value >= -limit && value <= limit)
            continue;
        put(instruction, "lowered", boolean(true));
        put(instruction, "materialized", boolean(true));
        auto note = object();
        put(note.get(), "severity", string("note"));
        put(note.get(), "code", string("large-immediate"));
        put(note.get(), "instruction", clone(field(instruction, "opcode", get(instruction, "op"))));
        push(diagnostics.get(), std::move(note));
    }
    auto result = object();
    put(result.get(), "instructions", std::move(output));
    put(result.get(), "changed", boolean(count(diagnostics.get()) != 0));
    put(result.get(), "diagnostics", std::move(diagnostics));
    return result;
}

Value stack_layout(const mlvm_k_value *payload)
{
    const auto *slots = sequence(field(payload, "slots", get(payload, "spills")), "slots");
    const auto alignment = as_integer(get(payload, "stack_alignment"), 1);
    const auto slot_size = as_integer(get(payload, "slot_size"), 8);
    if (alignment <= 0 || slot_size < 0)
        throw std::invalid_argument("stack_alignment must be positive and slot_size nonnegative");
    constexpr auto max_size = std::numeric_limits<long long>::max();
    if (slot_size && count(slots) > static_cast<unsigned long long>(max_size / slot_size))
        throw std::invalid_argument("stack frame size is out of range");
    const auto size = static_cast<long long>(count(slots)) * slot_size;
    const auto padding = size % alignment == 0 ? 0 : alignment - size % alignment;
    if (size > max_size - padding)
        throw std::invalid_argument("aligned stack frame size is out of range");
    auto offsets = object();
    for (size_t i = 0; i < count(slots); ++i)
        put(offsets.get(), display(slots->as.array.items[i]),
            integer(-static_cast<long long>(i + 1) * slot_size));
    auto result = object();
    put(result.get(), "slots", std::move(offsets));
    put(result.get(), "size", integer(size + padding));
    put(result.get(), "alignment", integer(alignment));
    return result;
}

Value emit_frame(std::string_view opcode, const mlvm_k_value *payload)
{
    const auto size = as_integer(get(payload, "frame_size"), 0);
    if (text(get(payload, "abi")) == "amd64-sysv") {
        if (size < 0 || size > 0x7fffffff || size % 16)
            throw std::invalid_argument("amd64-sysv frame_size must be a nonnegative 16-byte multiple fitting imm32");
        auto output = array();
        const auto emit = [&](std::string_view line) {
            auto instruction = object();
            put(instruction.get(), "text", string(line));
            push(output.get(), std::move(instruction));
        };
        if (opcode == "prologue") {
            emit("push rbp");
            emit("mov rbp, rsp");
            if (size)
                emit("sub rsp, " + std::to_string(size));
        } else {
            emit("mov rsp, rbp");
            emit("pop rbp");
            emit("ret");
        }
        auto result = object();
        put(result.get(), "instructions", std::move(output));
        put(result.get(), "frame_size", integer(size));
        return result;
    }
    auto instruction = object();
    put(instruction.get(), "opcode", string(opcode));
    put(instruction.get(), "frame_size", integer(size));
    auto output = array();
    push(output.get(), std::move(instruction));
    auto result = object();
    put(result.get(), "instructions", std::move(output));
    put(result.get(), "frame_size", integer(size));
    return result;
}

} // namespace

Value codegen(std::string_view name, std::string_view operation,
              const mlvm_k_value *payload, const mlvm_k_value *options)
{
    if (name == "bekern.codegen.assembler_emission") {
        if (operation == "print_asm" || operation == "print_directives" ||
            operation == "print_symbol_table")
            return print_assembly(payload);
    } else if (name == "bekern.codegen.binary_encoding") {
        return binary_encoding(operation, payload);
    } else if (name == "bekern.codegen.calling_convention") {
        return calling_convention(operation, payload);
    } else if (name == "bekern.codegen.debug_line" || name == "bekern.codegen.object_writer" ||
               name == "bekern.codegen.relocations") {
        return utility(operation, payload);
    } else if (name == "bekern.codegen.emission") {
        if (operation == "emit_instructions" || operation == "emit_data_sections")
            return print_assembly(payload);
        if (operation == "emit_prologue" || operation == "emit_epilogue")
            return emit_frame(operation == "emit_prologue" ? "prologue" : "epilogue", payload);
    } else if (name == "bekern.codegen.frame_lowering") {
        if (operation == "lower_frame")
            return lower_frame(payload, options);
        if (operation == "assign_stack_slots" || operation == "compute_frame_size")
            return stack_layout(payload);
    }
    return {};
}

} // namespace mlvm::bekern::detail
