#include "compiler_detail.hpp"
#include "compiler.h"

#include <algorithm>
#include <charconv>
#include <map>
#include <set>

namespace mlvm::ilkern::detail {
namespace {

bool is(const mlvm_k_value *value, mlvm_k_kind kind)
{
    return value && value->kind == kind;
}

bool present(const mlvm_k_value *value)
{
    return value && value->kind != MLVM_K_NULL;
}

bool truthy(const mlvm_k_value *value)
{
    if (!value)
        return false;
    switch (value->kind) {
    case MLVM_K_NULL: return false;
    case MLVM_K_BOOL: return value->as.boolean != 0;
    case MLVM_K_INTEGER: return value->as.integer != 0;
    case MLVM_K_NUMBER: return value->as.number != 0;
    case MLVM_K_STRING: return !text(value).empty();
    case MLVM_K_ARRAY: return value->as.array.len != 0;
    case MLVM_K_OBJECT: return value->as.object.len != 0;
    }
    return false;
}

const mlvm_k_value *either(const mlvm_k_value *first, const mlvm_k_value *second)
{
    return first ? first : second;
}

std::string quoted(std::string_view input)
{
    const char quote = input.find('\'') != input.npos && input.find('"') == input.npos ? '"' : '\'';
    std::string result(1, quote);
    for (const unsigned char ch : input) {
        switch (ch) {
        case '\t': result += "\\t"; break;
        case '\n': result += "\\n"; break;
        case '\r': result += "\\r"; break;
        default:
            if (ch == quote || ch == '\\')
                result += '\\';
            if (ch < 32 || ch == 127) {
                constexpr char hex[] = "0123456789abcdef";
                result += "\\x";
                result += hex[ch >> 4];
                result += hex[ch & 15];
            } else {
                result += static_cast<char>(ch);
            }
        }
    }
    result += quote;
    return result;
}

std::string spelling(const mlvm_k_value *value, std::string_view fallback = "None", bool quote = false)
{
    if (!value)
        return std::string(fallback);
    switch (value->kind) {
    case MLVM_K_NULL: return "None";
    case MLVM_K_BOOL: return value->as.boolean ? "True" : "False";
    case MLVM_K_INTEGER: return std::to_string(value->as.integer);
    case MLVM_K_NUMBER: {
        char buffer[64];
        const auto [end, error] = std::to_chars(buffer, buffer + sizeof(buffer),
                                               value->as.number, std::chars_format::general);
        if (error != std::errc{})
            throw std::invalid_argument("cannot convert number to text");
        std::string result(buffer, end);
        if (result.find_first_of(".e") == result.npos && result != "inf" &&
            result != "-inf" && result != "nan" && result != "-nan")
            result += ".0";
        return result;
    }
    case MLVM_K_STRING:
        return quote ? quoted(text(value)) : std::string(text(value));
    case MLVM_K_ARRAY: {
        std::string result = "[";
        for (size_t i = 0; i < value->as.array.len; ++i) {
            if (i)
                result += ", ";
            result += spelling(value->as.array.items[i], "None", true);
        }
        return result + "]";
    }
    case MLVM_K_OBJECT: {
        std::string result = "{";
        for (size_t i = 0; i < value->as.object.len; ++i) {
            if (i)
                result += ", ";
            result += quoted(value->as.object.keys[i]) + ": ";
            result += spelling(value->as.object.values[i], "None", true);
        }
        return result + "}";
    }
    }
    throw std::invalid_argument("invalid JSON value");
}

Value mapping(const mlvm_k_value *value)
{
    if (is(value, MLVM_K_OBJECT))
        return clone(value);
    auto result = object();
    if (present(value))
        put(result.get(), "data", clone(value));
    return result;
}

Value list(const mlvm_k_value *value)
{
    auto result = array();
    for (const auto *item : items(value))
        push(result.get(), clone(item));
    return result;
}

Value copy_or(const mlvm_k_value *value, std::string_view fallback)
{
    return value ? clone(value) : string(fallback);
}

Value wrap(std::string_view key, Value value)
{
    auto result = object();
    put(result.get(), key, std::move(value));
    return result;
}

void default_text(mlvm_k_value *record, std::string_view key,
                  const mlvm_k_value *payload, std::string_view fallback)
{
    if (!get(record, key))
        put(record, key, copy_or(get(payload, key), fallback));
}

void default_array(mlvm_k_value *record, std::string_view key, const mlvm_k_value *payload = nullptr)
{
    if (!get(record, key))
        put(record, key, list(get(payload, key)));
}

void append(mlvm_k_value *record, std::string_view key, const mlvm_k_value *value, bool extend = false)
{
    if (!extend && !present(value))
        return;
    default_array(record, key);
    auto *target = get(record, key);
    if (!is(target, MLVM_K_ARRAY))
        throw std::invalid_argument(std::string(key) + " must be an array");
    if (extend) {
        for (const auto *item : items(value))
            push(target, clone(item));
    } else {
        push(target, clone(value));
    }
}

Value names(const mlvm_k_value *value)
{
    auto result = array();
    for (const auto *item : items(value))
        push(result.get(), clone(get(item, "name")));
    return result;
}

Value branch(const mlvm_k_value *successors)
{
    auto result = wrap("op", string("br"));
    put(result.get(), "operands", list(successors));
    return result;
}

Value il_block(std::string_view op, const mlvm_k_value *raw, const mlvm_k_value *payload)
{
    auto block = mapping(raw);
    if (op == "make_block") {
        default_text(block.get(), "name", payload, "entry");
        default_array(block.get(), "instructions", payload);
        default_array(block.get(), "predecessors");
        default_array(block.get(), "successors");
    } else if (op == "append_instruction") {
        append(block.get(), "instructions", get(payload, "instruction"));
    } else if (op == "set_terminator") {
        const auto *term = get(payload, "terminator");
        put(block.get(), "terminator", term ? clone(term) : branch(nullptr));
    } else if (op == "link_successors") {
        put(block.get(), "successors", list(either(get(payload, "successors"), get(block.get(), "successors"))));
        if (!get(block.get(), "terminator"))
            put(block.get(), "terminator", branch(get(block.get(), "successors")));
    } else if (op == "list_phis") {
        auto phis = array();
        for (const auto *instruction : items(get(block.get(), "instructions")))
            if (text(get(instruction, "op")) == "phi")
                push(phis.get(), clone(instruction));
        auto result = wrap("count", integer(phis->as.array.len));
        put(result.get(), "phis", std::move(phis));
        return result;
    } else {
        return {};
    }
    return wrap("block", std::move(block));
}

Value il_dialect(std::string_view op, const mlvm_k_value *raw, const mlvm_k_value *payload)
{
    auto dialect = mapping(raw);
    auto *operations = get(dialect.get(), "operations");
    if (op == "define_dialect") {
        default_text(dialect.get(), "name", payload, "custom");
        if (!operations)
            put(dialect.get(), "operations", object());
    } else if (op == "register_operation") {
        auto operation = mapping(either(get(payload, "operation"), get(payload, "op")));
        const auto *name = get(operation.get(), "name");
        if (!truthy(name))
            name = get(operation.get(), "op");
        if (!truthy(name))
            name = get(payload, "name");
        if (!operations) {
            put(dialect.get(), "operations", object());
            operations = get(dialect.get(), "operations");
        }
        put(operations, truthy(name) ? spelling(name) : "op", std::move(operation));
    } else if (op == "lower_operation") {
        const auto *operation = get(payload, "operation");
        if (!present(operation) && is(get(payload, "op"), MLVM_K_OBJECT))
            operation = get(payload, "op");
        if (!is(operation, MLVM_K_OBJECT))
            throw std::invalid_argument("operation to lower must be an object");
        const auto *opcode = get(operation, "op");
        const auto name = text(either(opcode, get(operation, "name")));
        if (name.empty())
            throw std::invalid_argument("operation to lower requires a name");
        const auto *rule = get(operations, name);
        const auto target = text(get(rule, "lower_to"));
        if (target.empty())
            return {};
        auto lowered = clone(operation);
        put(lowered.get(), opcode ? "op" : "name", string(target));
        auto result = wrap("dialect", clone(get(dialect.get(), "name")));
        put(result.get(), "operation", std::move(lowered));
        put(result.get(), "lowered", boolean(true));
        return result;
    } else if (op == "describe_dialect") {
        auto table = mapping(operations);
        std::set<std::string_view> keys;
        for (size_t i = 0; i < table->as.object.len; ++i)
            keys.insert(table->as.object.keys[i]);
        auto names = array();
        for (auto key : keys)
            push(names.get(), string(key));
        auto result = wrap("name", clone(get(dialect.get(), "name")));
        put(result.get(), "operations", std::move(names));
        return result;
    } else {
        return {};
    }
    return wrap("dialect", std::move(dialect));
}

Value il_function(std::string_view op, const mlvm_k_value *raw, const mlvm_k_value *payload)
{
    auto function = mapping(raw);
    if (op == "make_function") {
        default_text(function.get(), "name", payload, "anonymous");
        default_array(function.get(), "blocks", payload);
        default_array(function.get(), "locals", payload);
        default_text(function.get(), "entry", payload, "entry");
    } else if (op == "set_entry") {
        put(function.get(), "entry", copy_or(either(get(payload, "entry"), get(function.get(), "entry")), "entry"));
    } else if (op == "add_block") {
        append(function.get(), "blocks", get(payload, "block"));
    } else if (op == "add_local") {
        append(function.get(), "locals", get(payload, "local"));
    } else if (op == "describe_signature") {
        auto result = wrap("name", clone(get(function.get(), "name")));
        put(result.get(), "entry", clone(get(function.get(), "entry")));
        put(result.get(), "locals", list(get(function.get(), "locals")));
        put(result.get(), "blocks", names(get(function.get(), "blocks")));
        return result;
    } else {
        return {};
    }
    return wrap("function", std::move(function));
}

Value il_instruction(std::string_view op, const mlvm_k_value *raw, const mlvm_k_value *payload)
{
    auto instruction = mapping(raw);
    if (op == "make_instruction") {
        default_text(instruction.get(), "op", payload, "nop");
        default_array(instruction.get(), "operands", payload);
        default_text(instruction.get(), "result", payload, "");
        if (!get(instruction.get(), "flags"))
            put(instruction.get(), "flags", object());
    } else if (op == "set_opcode") {
        put(instruction.get(), "op", copy_or(either(get(payload, "op"), get(instruction.get(), "op")), "nop"));
    } else if (op == "bind_operands") {
        put(instruction.get(), "operands", list(either(get(payload, "operands"), get(instruction.get(), "operands"))));
    } else if (op == "set_flags") {
        put(instruction.get(), "flags", mapping(either(get(payload, "flags"), get(instruction.get(), "flags"))));
    } else if (op == "clone_instruction") {
        auto result = wrap("clone", clone(instruction.get()));
        put(result.get(), "instruction", std::move(instruction));
        return result;
    } else {
        return {};
    }
    return wrap("instruction", std::move(instruction));
}

Value il_module(std::string_view op, const mlvm_k_value *raw, const mlvm_k_value *payload)
{
    auto target = module(raw);
    if (op == "make_module") {
        default_text(target.get(), "name", nullptr, "module");
    } else if (op == "add_function") {
        append(target.get(), "functions", get(payload, "function"));
    } else if (op == "add_global") {
        append(target.get(), "globals", get(payload, "global"));
    } else if (op == "add_external") {
        append(target.get(), "declarations", get(payload, "declaration"));
    } else if (op == "merge_modules") {
        auto source = module(either(get(payload, "module"), get(payload, "source")));
        for (const auto *key : {"functions", "globals", "declarations"})
            append(target.get(), key, get(source.get(), key), true);
        const auto *name = get(target.get(), "name");
        if (!truthy(name))
            name = get(source.get(), "name");
        put(target.get(), "name", truthy(name) ? clone(name) : string("module"));
    } else {
        return {};
    }
    return wrap("module", std::move(target));
}

Value il_region(std::string_view op, const mlvm_k_value *raw, const mlvm_k_value *payload)
{
    auto region = mapping(raw);
    if (op == "make_region") {
        default_text(region.get(), "name", payload, "region");
        default_array(region.get(), "blocks", payload);
        default_array(region.get(), "children", payload);
    } else if (op == "add_block") {
        append(region.get(), "blocks", get(payload, "block"));
    } else if (op == "nest_region") {
        append(region.get(), "children", get(payload, "child"));
    } else if (op == "list_regions") {
        auto result = wrap("regions", names(get(region.get(), "children")));
        put(result.get(), "blocks", names(get(region.get(), "blocks")));
        return result;
    } else {
        return {};
    }
    return wrap("region", std::move(region));
}

Value il_type(std::string_view op, const mlvm_k_value *raw, const mlvm_k_value *payload)
{
    auto type = mapping(raw);
    if (op == "make_type") {
        default_text(type.get(), "name", payload, "void");
        default_text(type.get(), "shape", payload, "scalar");
        if (!get(type.get(), "params"))
            put(type.get(), "params", mapping(get(payload, "params")));
    } else if (op == "parse_type") {
        const auto input = spelling(is(raw, MLVM_K_STRING) ? raw : get(type.get(), "text"), "void");
        auto stripped = std::string_view(input);
        constexpr std::string_view whitespace = " \t\r\n\f\v\x1c\x1d\x1e\x1f";
        const auto first = stripped.find_first_not_of(whitespace);
        if (first == stripped.npos)
            stripped = {};
        else
            stripped = stripped.substr(first, stripped.find_last_not_of(whitespace) - first + 1);
        type = wrap("name", string(stripped));
        put(type.get(), "shape", string("parsed"));
    } else if (op == "join_types") {
        const auto *left = get(type.get(), "left");
        const auto *right = get(type.get(), "right");
        const auto left_name = spelling(get(present(left) ? left : get(payload, "left"), "name"), "unknown");
        const auto right_name = spelling(get(present(right) ? right : get(payload, "right"), "name"), "unknown");
        type = wrap("name", string(left_name == right_name ? left_name : "joined"));
        put(type.get(), "left", string(left_name));
        put(type.get(), "right", string(right_name));
    } else if (op == "is_subtype") {
        const auto child = spelling(get(either(get(type.get(), "child"), type.get()), "name"), "");
        const auto parent = spelling(get(either(get(type.get(), "parent"), get(payload, "parent")), "name"), "");
        return wrap("subtype", boolean(!child.empty() && !parent.empty() &&
                                        (child == parent || parent == "any" || parent == "object")));
    } else {
        return {};
    }
    return wrap("type", std::move(type));
}

Value il_unit(std::string_view op, const mlvm_k_value *raw, const mlvm_k_value *payload)
{
    auto unit = module(raw);
    if (op == "create_unit") {
        default_text(unit.get(), "name", nullptr, "unit");
        default_array(unit.get(), "notes");
        return wrap("unit", std::move(unit));
    }
    if (op == "add_note") {
        const auto *note = get(payload, "note");
        if (present(note))
            append(unit.get(), "notes", note);
        else
            append(unit.get(), "notes", get(payload, "notes"), true);
        auto result = wrap("notes", clone(get(unit.get(), "notes")));
        put(result.get(), "unit", std::move(unit));
        return result;
    }
    if (op == "list_notes" || op == "summarize")
        return wrap("notes", list(get(unit.get(), "notes")));
    return {};
}

Value il_value(std::string_view op, const mlvm_k_value *raw, const mlvm_k_value *payload)
{
    auto value = mapping(raw);
    if (op == "make_value") {
        default_text(value.get(), "kind", nullptr, "value");
        default_text(value.get(), "name", payload, "");
        default_text(value.get(), "type", payload, "void");
        default_array(value.get(), "uses");
    } else if (op == "bind_type") {
        put(value.get(), "type", copy_or(either(get(payload, "type"), get(value.get(), "type")), "void"));
    } else if (op == "remap_value") {
        const auto *name = get(value.get(), "name");
        if (is(name, MLVM_K_OBJECT) || is(name, MLVM_K_ARRAY))
            throw std::invalid_argument("name must be a scalar for remapping");
        const auto *replacement = !name || is(name, MLVM_K_STRING)
            ? get(get(payload, "replacements"), text(name)) : nullptr;
        put(value.get(), "name", copy_or(either(replacement, name), ""));
        put(value.get(), "kind", copy_or(either(get(payload, "kind"), get(value.get(), "kind")), "value"));
    } else if (op == "describe_value") {
        auto result = object();
        for (const auto *key : {"kind", "type", "name"})
            put(result.get(), key, clone(get(value.get(), key)));
        const auto *uses = get(value.get(), "uses");
        size_t count = 0;
        if (is(uses, MLVM_K_STRING)) {
            for (const unsigned char ch : text(uses))
                count += (ch & 0xc0) != 0x80;
        } else if (is(uses, MLVM_K_ARRAY)) {
            count = uses->as.array.len;
        } else if (is(uses, MLVM_K_OBJECT)) {
            count = uses->as.object.len;
        } else if (uses) {
            throw std::invalid_argument("uses must be an array, object, or string");
        }
        put(result.get(), "uses", integer(count));
        return result;
    } else {
        return {};
    }
    return wrap("value", std::move(value));
}

const mlvm_k_value *opcode(const mlvm_k_value *instruction)
{
    return either(get(instruction, "op"), get(instruction, "opcode"));
}

const mlvm_k_value *operands(const mlvm_k_value *instruction)
{
    return either(get(instruction, "operands"), get(instruction, "args"));
}

const mlvm_k_value *declared_type(const mlvm_k_value *instruction)
{
    return either(get(instruction, "type"), get(instruction, "result_type"));
}

void diagnose(mlvm_k_value *diagnostics, std::string_view severity, std::string_view message)
{
    auto diagnostic = wrap("severity", string(severity));
    put(diagnostic.get(), "message", string(message));
    push(diagnostics, std::move(diagnostic));
}

Value checked(Value diagnostics, bool valid)
{
    auto result = wrap("valid", boolean(valid));
    put(result.get(), "diagnostics", std::move(diagnostics));
    return result;
}

Value nested_result(std::string_view operation, Value value)
{
    auto result = wrap("status", string("ok"));
    put(result.get(), "operation", string(operation));
    put(result.get(), "value", std::move(value));
    put(result.get(), "diagnostics", array());
    return result;
}

Value langsys_result(const char *kernel, std::string_view operation, Value input)
{
    auto payload = wrap("data", std::move(input));
    auto options = wrap("operation", string(operation));
    auto envelope = owned(mlvm_ilkern_run(kernel, payload.get(), options.get()));
    return clone(get(envelope.get(), "result"));
}

std::string literal_type(const mlvm_k_value *value)
{
    if (is(value, MLVM_K_OBJECT))
        return spelling(declared_type(value), "unknown");
    if (is(value, MLVM_K_BOOL))
        return "bool";
    if (is(value, MLVM_K_INTEGER))
        return "i64";
    if (is(value, MLVM_K_NUMBER))
        return "f64";
    if (is(value, MLVM_K_STRING))
        return "string";
    return "unknown";
}

bool one_of(std::string_view value, std::initializer_list<std::string_view> choices)
{
    return std::ranges::find(choices, value) != choices.end();
}

std::string infer_type(const mlvm_k_value *instruction, const mlvm_k_value *values)
{
    if (const auto *declared = declared_type(instruction); truthy(declared))
        return spelling(declared);
    const auto op = text(opcode(instruction));
    if (one_of(op, {"eq", "ne", "lt", "le", "gt", "ge", "and", "or", "not"}))
        return "bool";
    if (one_of(op, {"fadd", "fsub", "fmul", "fdiv"}))
        return "f64";
    if (one_of(op, {"load", "store", "alloca"}))
        return spelling(get(instruction, "memory_type"), "ptr");
    for (const auto *operand : items(operands(instruction)))
        if (const auto *known = get(values, spelling(operand)))
            return std::string(text(known));
    return literal_type(either(get(instruction, "value"), get(instruction, "literal")));
}

Value typed_ir(std::string_view op, const mlvm_k_value *raw, const mlvm_k_value *)
{
    if (!one_of(op, {"infer_types", "annotate_types", "check_typed_ir"}))
        return {};
    const bool check = op == "check_typed_ir";
    const bool annotate = op == "annotate_types";
    auto values = object();
    auto diagnostics = array();
    auto functions = annotate ? array() : Value{};
    for (const auto *function : items(get(raw, "functions"))) {
        auto blocks = annotate ? array() : Value{};
        for (const auto *block : items(get(function, "blocks"))) {
            auto instructions = annotate ? array() : Value{};
            for (const auto *instruction : items(get(block, "instructions"))) {
                std::string type;
                if (check) {
                    type = spelling(declared_type(instruction), "unknown");
                    for (const auto *operand : items(operands(instruction))) {
                        const auto name = text(operand);
                        if (name.starts_with('%') && !get(values.get(), name))
                            diagnose(diagnostics.get(), "warning", "operand " + quoted(name) + " has no known type");
                    }
                } else {
                    type = infer_type(instruction, values.get());
                }
                if (const auto *name = get(instruction, "result"); truthy(name))
                    put(values.get(), spelling(name), string(type));
                if (annotate) {
                    auto typed = mapping(instruction);
                    put(typed.get(), "type", string(type));
                    push(instructions.get(), std::move(typed));
                }
            }
            if (annotate) {
                auto typed = mapping(block);
                put(typed.get(), "instructions", std::move(instructions));
                push(blocks.get(), std::move(typed));
            }
        }
        if (annotate) {
            auto typed = mapping(function);
            put(typed.get(), "blocks", std::move(blocks));
            push(functions.get(), std::move(typed));
        }
    }
    if (check) {
        auto result = checked(std::move(diagnostics), true);
        put(result.get(), "type_table", std::move(values));
        return result;
    }
    auto summary = wrap("typed_values", integer(values->as.object.len));
    put(summary.get(), "type_table", clone(values.get()));
    if (!annotate)
        return summary;
    auto result_module = module(raw);
    put(result_module.get(), "typed", boolean(true));
    put(result_module.get(), "functions", std::move(functions));
    put(result_module.get(), "type_table", std::move(values));
    auto result = wrap("module", std::move(result_module));
    // The local type inference also supplies the FEKERN result slot.
    put(result.get(), "fekern_type_check", nested_result("infer_types", std::move(summary)));
    return result;
}

Value to_anf(const mlvm_k_value *raw)
{
    auto input = module(raw);
    auto functions = array();
    size_t temp_index = 0;
    for (const auto *function : items(get(input.get(), "functions"))) {
        auto bindings = array();
        auto tail = wrap("op", string("unit"));
        put(tail.get(), "operands", array());
        for (const auto *block : items(get(function, "blocks"))) {
            for (const auto *instruction : items(get(block, "instructions"))) {
                const auto *result = get(instruction, "result");
                const auto name = truthy(result) ? spelling(result) : "%anf" + std::to_string(temp_index);
                ++temp_index;
                auto value = wrap("op", copy_or(opcode(instruction), "nop"));
                put(value.get(), "operands", list(operands(instruction)));
                put(value.get(), "type", copy_or(declared_type(instruction), "unknown"));
                auto binding = wrap("name", string(name));
                put(binding.get(), "value", std::move(value));
                push(bindings.get(), std::move(binding));
                tail = wrap("op", string("var"));
                put(tail.get(), "name", string(name));
            }
        }
        auto anf_function = wrap("name", copy_or(get(function, "name"), "anonymous"));
        put(anf_function.get(), "params", list(get(function, "params")));
        put(anf_function.get(), "lets", std::move(bindings));
        put(anf_function.get(), "tail", std::move(tail));
        push(functions.get(), std::move(anf_function));
    }
    auto anf = wrap("profile", string("anf"));
    put(anf.get(), "functions", std::move(functions));
    auto result = wrap("module", std::move(anf));
    auto frontend_input = wrap("data", std::move(input));
    auto normalization = frontend("ilkern.frontend.rewrite_import", "normalize_terms",
                                  frontend_input.get(), nullptr);
    put(result.get(), "fekern_rewrite", nested_result("normalize_terms", std::move(normalization)));
    return result;
}

Value anf_ir(std::string_view op, const mlvm_k_value *raw, const mlvm_k_value *)
{
    if (op == "to_anf")
        return to_anf(raw);
    if (op == "from_anf") {
        auto functions = array();
        for (const auto *function : items(get(raw, "functions"))) {
            auto instructions = array();
            for (const auto *binding : items(get(function, "lets"))) {
                const auto *value = get(binding, "value");
                auto instruction = wrap("op", copy_or(get(value, "op"), "nop"));
                put(instruction.get(), "operands", list(get(value, "operands")));
                put(instruction.get(), "result", copy_or(get(binding, "name"), ""));
                put(instruction.get(), "type", copy_or(get(value, "type"), "unknown"));
                push(instructions.get(), std::move(instruction));
            }
            auto block = wrap("name", string("entry"));
            put(block.get(), "instructions", std::move(instructions));
            auto blocks = array();
            push(blocks.get(), std::move(block));
            auto lowered = wrap("name", copy_or(get(function, "name"), "anonymous"));
            put(lowered.get(), "blocks", std::move(blocks));
            push(functions.get(), std::move(lowered));
        }
        return wrap("module", wrap("functions", std::move(functions)));
    }
    if (op == "verify_anf") {
        auto diagnostics = array();
        for (const auto *function : items(get(raw, "functions"))) {
            std::set<std::string> seen;
            for (const auto *binding : items(get(function, "lets"))) {
                const auto name = spelling(get(binding, "name"), "");
                if (name.empty())
                    diagnose(diagnostics.get(), "error", "ANF binding is missing a name");
                if (!seen.insert(name).second)
                    diagnose(diagnostics.get(), "error", "duplicate ANF binding " + quoted(name));
            }
        }
        const bool valid = !diagnostics->as.array.len;
        return checked(std::move(diagnostics), valid);
    }
    return {};
}

Value to_cps(const mlvm_k_value *raw)
{
    auto continuations = array();
    auto calls = array();
    for (const auto *function : items(get(raw, "functions"))) {
        const auto prefix = "k_" + spelling(get(function, "name"), "anonymous") + "_";
        for (const auto *block : items(get(function, "blocks"))) {
            const auto name = prefix + spelling(get(block, "name"), "entry");
            const auto *successors = get(block, "successors");
            auto continuation = wrap("name", string(name));
            put(continuation.get(), "params", list(get(block, "params")));
            put(continuation.get(), "body", list(get(block, "instructions")));
            put(continuation.get(), "successors", list(successors));
            push(continuations.get(), std::move(continuation));
            for (const auto *successor : items(successors)) {
                auto call = wrap("from", string(name));
                put(call.get(), "to", string(prefix + spelling(successor)));
                put(call.get(), "args", array());
                push(calls.get(), std::move(call));
            }
        }
    }
    auto langsys = langsys_result("langsys.interp.cps_eval", "build_continuation",
                                  wrap("continuations", clone(continuations.get())));
    auto cps = wrap("profile", string("cps"));
    put(cps.get(), "continuations", std::move(continuations));
    put(cps.get(), "calls", std::move(calls));
    auto result = wrap("module", std::move(cps));
    put(result.get(), "langsys_cps", std::move(langsys));
    return result;
}

Value cps_ir(std::string_view op, const mlvm_k_value *raw, const mlvm_k_value *)
{
    if (op == "to_cps")
        return to_cps(raw);
    if (op == "defunctionalize") {
        auto tags = array();
        auto dispatch = object();
        size_t index = 0;
        for (const auto *continuation : items(get(raw, "continuations"))) {
            const auto tag = spelling(get(continuation, "name"), "k" + std::to_string(index));
            push(tags.get(), string(tag));
            auto entry = wrap("case", integer(index++));
            const auto *body = get(continuation, "body");
            put(entry.get(), "body", body ? clone(body) : array());
            put(dispatch.get(), tag, std::move(entry));
        }
        auto result = wrap("tags", std::move(tags));
        put(result.get(), "dispatch", std::move(dispatch));
        return result;
    }
    if (op == "inline_continuations") {
        auto cps = mapping(raw);
        std::map<std::string, const mlvm_k_value *> continuations;
        for (const auto *continuation : items(get(cps.get(), "continuations")))
            if (is(continuation, MLVM_K_OBJECT))
                continuations.insert_or_assign(spelling(get(continuation, "name")), continuation);
        auto calls = array();
        for (const auto *raw_call : items(get(cps.get(), "calls"))) {
            auto call = mapping(raw_call);
            const auto target = continuations.find(spelling(get(call.get(), "to")));
            const auto *body = target == continuations.end() ? nullptr : get(target->second, "body");
            put(call.get(), "inlined_body", body ? clone(body) : array());
            push(calls.get(), std::move(call));
        }
        auto result = wrap("inlined", integer(calls->as.array.len));
        put(cps.get(), "calls", std::move(calls));
        put(result.get(), "module", std::move(cps));
        return result;
    }
    return {};
}

Value pruned_phis(const mlvm_k_value *input)
{
    struct ValueBlocks {
        std::set<std::string> definitions;
        std::set<std::string> uses;
    };
    std::map<std::string, ValueBlocks> blocks_by_value;
    for (const auto *function : items(get(input, "functions"))) {
        for (const auto *block : items(get(function, "blocks"))) {
            const auto name = spelling(get(block, "name"), "entry");
            for (const auto *instruction : items(get(block, "instructions"))) {
                if (const auto *result = get(instruction, "result"); truthy(result))
                    blocks_by_value[spelling(result)].definitions.insert(name);
                for (const auto *operand : items(operands(instruction))) {
                    const auto use = text(operand);
                    if (use.starts_with('%'))
                        blocks_by_value[std::string(use)].uses.insert(name);
                }
            }
        }
    }
    auto phis = array();
    for (auto &[name, blocks] : blocks_by_value) {
        if (blocks.definitions.size() < 2 || blocks.uses.empty())
            continue;
        blocks.definitions.merge(blocks.uses);
        auto locations = array();
        for (const auto &block : blocks.definitions)
            push(locations.get(), string(block));
        auto phi = wrap("value", string(name));
        put(phi.get(), "blocks", std::move(locations));
        put(phi.get(), "pruned", boolean(true));
        push(phis.get(), std::move(phi));
    }
    return phis;
}

Value memory_accesses(const mlvm_k_value *input)
{
    auto accesses = array();
    size_t version = 0;
    for (const auto *function : items(get(input, "functions"))) {
        for (const auto *block : items(get(function, "blocks"))) {
            for (const auto *instruction : items(get(block, "instructions"))) {
                const auto op = text(opcode(instruction));
                if (!one_of(op, {"load", "store", "call", "alloca"}))
                    continue;
                auto access = wrap("version", string("mem" + std::to_string(++version)));
                put(access.get(), "op", string(op));
                put(access.get(), "block", copy_or(get(block, "name"), "entry"));
                put(access.get(), "result", copy_or(get(instruction, "result"), ""));
                push(accesses.get(), std::move(access));
            }
        }
    }
    return accesses;
}

Value gated_blocks(const mlvm_k_value *input)
{
    auto gates = array();
    for (const auto *function : items(get(input, "functions"))) {
        for (const auto *block : items(get(function, "blocks"))) {
            const auto *condition = either(get(block, "condition"), get(block, "guard"));
            if (!present(condition))
                continue;
            auto gate = wrap("block", copy_or(get(block, "name"), "entry"));
            put(gate.get(), "condition", clone(condition));
            put(gate.get(), "successors", list(get(block, "successors")));
            push(gates.get(), std::move(gate));
        }
    }
    return gates;
}

Value cssa_copies(const mlvm_k_value *input)
{
    auto copies = array();
    for (const auto *phi : items(get(input, "phis"))) {
        const auto target = spelling(either(get(phi, "result"), get(phi, "value")), "");
        size_t index = 0;
        for (const auto *incoming : items(get(phi, "incoming"))) {
            auto copy = wrap("from", clone(incoming));
            put(copy.get(), "to", string(target + ".cssa" + std::to_string(index++)));
            put(copy.get(), "phi", string(target));
            push(copies.get(), std::move(copy));
        }
    }
    return copies;
}

Value advanced_ssa(std::string_view op, const mlvm_k_value *raw, const mlvm_k_value *)
{
    auto ssa = module(raw);
    auto result = object();
    std::string_view form;
    if (op == "build_pruned_ssa") {
        form = "pruned";
        put(result.get(), "langsys_ssa", langsys_result("langsys.ir.ssa_builder", "build_ssa",
                                                        clone(ssa.get())));
        put(ssa.get(), "phis", pruned_phis(ssa.get()));
    } else if (op == "build_memory_ssa") {
        form = "memory";
        put(result.get(), "langsys_mem2reg", langsys_result("langsys.ir.mem2reg", "promote_memory",
                                                            clone(ssa.get())));
        put(ssa.get(), "memory_ssa", memory_accesses(ssa.get()));
    } else if (op == "build_gated_ssa") {
        form = "gated";
        put(ssa.get(), "gates", gated_blocks(ssa.get()));
    } else if (op == "build_cssa") {
        form = "cssa";
        put(ssa.get(), "parallel_copies", cssa_copies(ssa.get()));
    } else {
        return {};
    }
    put(ssa.get(), "ssa_form", string(form));
    put(result.get(), "module", std::move(ssa));
    return result;
}

} // namespace

Value core(std::string_view kernel, std::string_view operation, const mlvm_k_value *payload,
           const mlvm_k_value *options)
{
    (void)options;
    using Handler = Value (*)(std::string_view, const mlvm_k_value *, const mlvm_k_value *);
    struct Kernel {
        std::string_view name;
        Handler run;
    };
    static constexpr Kernel kernels[] = {
        {"ilkern.core.il_block", il_block},
        {"ilkern.core.il_dialect", il_dialect},
        {"ilkern.core.il_function", il_function},
        {"ilkern.core.il_instruction", il_instruction},
        {"ilkern.core.il_module", il_module},
        {"ilkern.core.il_region", il_region},
        {"ilkern.core.il_type", il_type},
        {"ilkern.core.il_unit", il_unit},
        {"ilkern.core.il_value", il_value},
        {"ilkern.typed.typed_ir", typed_ir},
        {"ilkern.forms.anf_ir", anf_ir},
        {"ilkern.forms.cps_ir", cps_ir},
        {"ilkern.ssa.advanced_ssa", advanced_ssa},
    };
    const auto handler = std::ranges::find(kernels, kernel, &Kernel::name);
    if (handler == std::end(kernels))
        return {};
    if (present(payload) && !is(payload, MLVM_K_OBJECT))
        throw std::invalid_argument("ILKERN payload must be an object");
    return handler->run(operation, data(payload), payload);
}

} // namespace mlvm::ilkern::detail
