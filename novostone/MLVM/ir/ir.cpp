#include "ir.h"
#include "../ilkern/detail.hpp"

#include <ccamr/ast_sexpr.hpp>
#include <ccamr/serialize.hpp>
#include <ccamr/tape.hpp>
#include <ccamr/vm.hpp>

#include <array>
#include <cmath>
#include <variant>

struct SourceAst {
    std::string source_name;
    ccamr::Chunk chunk;
};

struct mlvm_ir_module {
    std::variant<SourceAst, ccamr::ir::Module, ccamr::Program> body;
};

namespace {

namespace lua = ccamr;
namespace ir = ccamr::ir;
using namespace mlvm::ilkern::detail;

enum class Level { ast, semantic, bytecode };

struct Dialect {
    std::string_view name;
    std::string_view level;
    int version;
};

constexpr std::array dialects{
    Dialect{"ccamr.ast", "ast", 1},
    Dialect{"ccamr.semantic", "semantic", ir::kFormatVersion},
    Dialect{"ccamr.bytecode", "bytecode", lua::kBytecodeVersion},
};

static_assert(dialects.size() == std::variant_size_v<decltype(mlvm_ir_module::body)>);

Level level(const mlvm_ir_module &module)
{
    return static_cast<Level>(module.body.index());
}

Value describe(Level level)
{
    const auto index = static_cast<std::size_t>(level);
    const auto &dialect = dialects[index];
    auto result = object();
    put(result.get(), "dialect", string(dialect.name));
    put(result.get(), "level", string(dialect.level));
    put(result.get(), "version", integer(dialect.version));
    return result;
}

Value list_dialects()
{
    auto result = array();
    for (std::size_t index = 0; index < dialects.size(); ++index) {
        auto entry = describe(static_cast<Level>(index));
        if (index + 1 < dialects.size())
            put(entry.get(), "lowers_to", string(dialects[index + 1].name));
        push(result.get(), std::move(entry));
    }
    return result;
}

Value position(const lua::Position &where)
{
    auto result = object();
    // CCAMR decodes coordinates in [0, UINT32_MAX] on the wire and the
    // in-memory parser's coordinates are bounded by its source limit.
    put(result.get(), "offset", integer(where.offset));
    put(result.get(), "line", integer(where.line));
    put(result.get(), "column", integer(where.column));
    return result;
}

Value span(const lua::Span &where)
{
    auto result = object();
    put(result.get(), "begin", position(where.begin));
    put(result.get(), "end", position(where.end));
    return result;
}

mlvm_k_value *add_diagnostic(mlvm_k_value *diagnostics, std::string_view severity,
                             std::string_view code, std::string_view message,
                             const lua::Span *where = nullptr)
{
    auto record = object();
    put(record.get(), "severity", string(severity));
    put(record.get(), "code", string(code));
    put(record.get(), "message", string(message));
    if (where)
        put(record.get(), "span", span(*where));
    auto *entry = record.get();
    push(diagnostics, std::move(record));
    return entry;
}

template<typename Bytes>
std::string encode_hex(const Bytes &bytes)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(bytes.size() * 2);
    for (unsigned char byte : bytes) {
        result += digits[byte >> 4];
        result += digits[byte & 15];
    }
    return result;
}

std::vector<std::uint8_t> decode_hex(std::string_view input)
{
    if (input.size() % 2 != 0 || input.size() / 2 > ir::kMaxSerializedBytes)
        throw std::invalid_argument("invalid encoded IR size");
    const auto digit = [](char ch) -> unsigned {
        if (ch >= '0' && ch <= '9')
            return ch - '0';
        if (ch >= 'a' && ch <= 'f')
            return ch - 'a' + 10;
        throw std::invalid_argument("IR bytes must be lowercase hexadecimal");
    };
    std::vector<std::uint8_t> bytes;
    bytes.reserve(input.size() / 2);
    for (std::size_t i = 0; i < input.size(); i += 2)
        bytes.push_back(static_cast<std::uint8_t>(digit(input[i]) * 16 + digit(input[i + 1])));
    return bytes;
}

std::string_view field(const mlvm_k_value *payload, const char *name)
{
    const auto *value = get(payload, name);
    if (!value || value->kind != MLVM_K_STRING)
        throw std::invalid_argument(std::string(name) + " must be a string");
    return text(value);
}

Value scalar(const lua::Value &value)
{
    auto result = object();
    std::string_view type;
    Value content;
    if (value.is_nil()) {
        type = "nil";
        content = clone(nullptr);
    } else if (const auto *flag = value.as_boolean()) {
        type = "bool";
        content = boolean(*flag);
    } else if (const auto *number = value.as_integer()) {
        type = "i64";
        content = integer(*number);
    } else if (const auto *number = value.as_float()) {
        type = "f64";
        if (std::isfinite(*number)) {
            content = owned(mlvm_k_number(*number));
        } else {
            put(result.get(), "encoding", string("text"));
            content = string(std::isnan(*number) ? "nan" : *number < 0 ? "-inf" : "inf");
        }
    } else if (const auto *str = value.as_string()) {
        type = "string";
        if (str->find('\0') == str->npos) {
            content = string(*str);
        } else {
            put(result.get(), "encoding", string("hex"));
            content = string(encode_hex(*str));
        }
    } else {
        throw std::invalid_argument("the MLVM IR adapter only transports scalar Lua results");
    }
    put(result.get(), "type", string(type));
    put(result.get(), "value", std::move(content));
    return result;
}

template<typename Constants, typename Convert>
Value project_constants(const Constants &constants, Convert convert)
{
    auto table = array();
    for (const auto &constant : constants)
        push(table.get(), scalar(convert(constant)));
    return table;
}

Value project_instruction(const ir::Instr &instruction)
{
    constexpr std::string_view roles[] = {
        "", "register-write", "register-read", "register-read", "register-read",
        "immediate", "constant", "block", "block", "upvalue", "prototype", "count"
    };
    const auto &op = ir::op_info(instruction.op);
    const std::array fields{
        std::pair{op.a, instruction.a}, std::pair{op.b, instruction.b}, std::pair{op.c, instruction.c},
    };
    auto operands = array();
    for (const auto &[role, word] : fields) {
        if (role == ir::Role::none)
            continue;
        auto operand = object();
        put(operand.get(), "role", string(roles[static_cast<std::size_t>(role)]));
        put(operand.get(), "value", integer(word));
        push(operands.get(), std::move(operand));
    }
    auto record = object();
    put(record.get(), "op", string(op.name));
    put(record.get(), "operands", std::move(operands));
    put(record.get(), "aux", integer(instruction.aux));
    put(record.get(), "terminator", boolean(op.terminator));
    put(record.get(), "span", span(instruction.span));
    return record;
}

void project_semantic(mlvm_k_value *result, const ir::Module &module)
{
    auto functions = array();
    for (const auto &proto : module.protos) {
        auto function = object();
        put(function.get(), "name", string(proto.name));
        put(function.get(), "parameter_count", integer(proto.num_params));
        put(function.get(), "register_count", integer(proto.num_registers));
        auto blocks = array();
        for (const auto &block : proto.blocks) {
            auto record = object();
            put(record.get(), "id", integer(block.id));
            put(record.get(), "label", string(block.label));
            auto instructions = array();
            for (const auto &instruction : block.instructions)
                push(instructions.get(), project_instruction(instruction));
            put(record.get(), "instructions", std::move(instructions));
            push(blocks.get(), std::move(record));
        }
        put(function.get(), "blocks", std::move(blocks));
        push(functions.get(), std::move(function));
    }
    put(result, "source_name", string(module.source_name));
    put(result, "entry", integer(module.main));
    put(result, "functions", std::move(functions));
    put(result, "constants", project_constants(module.constants, lua::bytecode_detail::value_from_constant));
}

void project_bytecode(mlvm_k_value *result, const lua::Program &program)
{
    auto functions = array();
    for (const auto &proto : program.functions) {
        auto function = object();
        put(function.get(), "name", string(proto.name));
        put(function.get(), "parameter_count", integer(proto.num_params));
        put(function.get(), "slot_count", integer(proto.num_slots));
        put(function.get(), "constants", project_constants(proto.constants,
            [](const lua::Value &value) -> const lua::Value & { return value; }));
        auto code = array();
        for (std::size_t pc = 0; pc < proto.code.size(); ++pc) {
            const auto &instruction = proto.code[pc];
            auto record = object();
            put(record.get(), "op", string(lua::vmweave::opcode_name(instruction.op)));
            auto words = array();
            for (auto word : {instruction.a, instruction.b, instruction.c, instruction.d, instruction.aux})
                push(words.get(), integer(word));
            put(record.get(), "words", std::move(words));
            put(record.get(), "span", span(proto.spans[pc]));
            push(code.get(), std::move(record));
        }
        put(function.get(), "code", std::move(code));
        push(functions.get(), std::move(function));
    }
    put(result, "source_name", string(program.source_name));
    put(result, "entry", integer(program.main));
    put(result, "functions", std::move(functions));
}

Value project(const mlvm_ir_module &module)
{
    auto result = describe(level(module));
    if (const auto *ast = std::get_if<SourceAst>(&module.body)) {
        put(result.get(), "source_name", string(ast->source_name));
        put(result.get(), "format", string("ccamr-ast-sexpr"));
        put(result.get(), "text", string(lua::sexpr::serialize(ast->chunk, lua::sexpr::Format::sexpr, true, true)));
    } else if (const auto *semantic = std::get_if<ir::Module>(&module.body)) {
        project_semantic(result.get(), *semantic);
    } else {
        project_bytecode(result.get(), std::get<lua::Program>(module.body));
    }
    return result;
}

bool verify_semantic(const ir::Module &module, mlvm_k_value *diagnostics)
{
    const auto report = ir::verify(module);
    for (const auto &issue : report.diagnostics) {
        auto *entry = add_diagnostic(diagnostics, issue.severity == ir::Severity::error ? "error" : "warning",
                                     ir::verify_rule_name(issue.rule), issue.message, &issue.span);
        if (issue.proto != ir::kNoParent)
            put(entry, "prototype", integer(issue.proto));
        if (issue.block != ir::kNoParent)
            put(entry, "block", integer(issue.block));
    }
    return report.ok();
}

ir::LowerResult lower_ast(const SourceAst &ast, mlvm_k_value *diagnostics)
{
    auto lowered = ir::lower_checked(ast.chunk);
    lowered.module.source_name = ast.source_name;
    for (const auto &issue : lowered.errors) {
        auto *entry = add_diagnostic(diagnostics, "error", ir::lower_error_name(issue.kind),
                                     issue.message, &issue.span);
        put(entry, "source_name", string(ast.source_name));
    }
    return lowered;
}

bool verify(const mlvm_ir_module &module, mlvm_k_value *diagnostics)
{
    if (const auto *ast = std::get_if<SourceAst>(&module.body)) {
        const auto semantic = lower_ast(*ast, diagnostics);
        return semantic.ok() && verify_semantic(semantic.module, diagnostics);
    }
    if (const auto *semantic = std::get_if<ir::Module>(&module.body))
        return verify_semantic(*semantic, diagnostics);
    lua::verify(std::get<lua::Program>(module.body));
    return true;
}

std::unique_ptr<mlvm_ir_module> parse(const mlvm_k_value *payload)
{
    const auto source = field(payload, "source");
    std::string_view name = "=(mlvm)";
    if (get(payload, "source_name"))
        name = field(payload, "source_name");
    if (source.size() > lua::Limits{}.source_bytes || name.size() > lua::Limits{}.source_bytes)
        throw lua::Error({}, "source or source name exceeds byte limit", lua::ErrorCategory::limit);
    const auto *check_types = get(payload, "check_types");
    if (check_types && check_types->kind != MLVM_K_BOOL)
        throw std::invalid_argument("check_types must be a boolean");
    auto ast = lua::parse(lua::SourceFile(std::string(name), std::string(source)));
    if (check_types && check_types->as.boolean) {
        try {
            lua::typing::check(ast);
        } catch (lua::typing::CheckError &error) {
            error.with_source_name(std::string(name));
            throw;
        }
    }
    return std::make_unique<mlvm_ir_module>(mlvm_ir_module{SourceAst{std::string(name), std::move(ast)}});
}

std::unique_ptr<mlvm_ir_module> lower(const mlvm_ir_module &input, mlvm_k_value *diagnostics)
{
    if (const auto *ast = std::get_if<SourceAst>(&input.body)) {
        auto lowered = lower_ast(*ast, diagnostics);
        if (!lowered.ok() || !verify_semantic(lowered.module, diagnostics))
            return {};
        return std::make_unique<mlvm_ir_module>(mlvm_ir_module{std::move(lowered.module)});
    }
    if (const auto *semantic = std::get_if<ir::Module>(&input.body)) {
        if (!verify_semantic(*semantic, diagnostics))
            return {};
        auto executable = lua::compile_module(*semantic);
        lua::verify(executable);
        return std::make_unique<mlvm_ir_module>(mlvm_ir_module{std::move(executable)});
    }
    throw std::invalid_argument("bytecode is already at the final level");
}

std::unique_ptr<mlvm_ir_module> deserialize(const mlvm_k_value *payload, mlvm_k_value *diagnostics)
{
    if (field(payload, "format") != "ccamr-ir" || field(payload, "encoding") != "hex")
        throw std::invalid_argument("expected CCAMR IR with hex encoding");
    auto decoded = ir::deserialize(decode_hex(field(payload, "bytes")));
    for (const auto &issue : decoded.errors) {
        auto *entry = add_diagnostic(diagnostics, "error", "invalid-serialized-ir", issue.message);
        put(entry, "offset", integer(issue.offset));
    }
    if (!decoded.ok())
        return {};
    return std::make_unique<mlvm_ir_module>(mlvm_ir_module{std::move(decoded.module)});
}

Value serialize(const mlvm_ir_module &input)
{
    const auto *semantic = std::get_if<ir::Module>(&input.body);
    if (!semantic)
        throw std::invalid_argument("only semantic IR has a serialized interchange format");
    auto result = object();
    put(result.get(), "format", string("ccamr-ir"));
    put(result.get(), "encoding", string("hex"));
    put(result.get(), "bytes", string(encode_hex(ir::serialize(*semantic))));
    return result;
}

Value execute(const mlvm_ir_module &input)
{
    const auto *bytecode = std::get_if<lua::Program>(&input.body);
    if (!bytecode)
        throw std::invalid_argument("execute requires bytecode");
    lua::verify(*bytecode);
    lua::State state(lua::StateOptions{});
    const auto result = lua::state_execute_retained(state, *bytecode);
    return scalar(result.value());
}

} // namespace

extern "C" mlvm_k_value *mlvm_ir_run(const char *operation, const mlvm_ir_module *input,
                                     const mlvm_k_value *payload, mlvm_ir_module **output)
{
    if (!operation)
        return nullptr;
    try {
        const std::string_view op(operation);
        auto diagnostics = array();
        Value value;
        std::unique_ptr<mlvm_ir_module> created;
        try {
            if (payload && payload->kind != MLVM_K_OBJECT)
                throw std::invalid_argument("IR payload must be an object");
            const bool produces = op == "parse" || op == "lower" || op == "deserialize";
            if (produces && (!output || *output))
                throw std::invalid_argument("operation requires an empty output handle");
            if (op == "list_dialects") {
                value = list_dialects();
            } else if (op == "parse") {
                created = parse(payload);
            } else if (op == "deserialize") {
                created = deserialize(payload, diagnostics.get());
            } else if (op == "lower" || op == "verify" || op == "project" ||
                       op == "serialize" || op == "execute") {
                if (!input)
                    throw std::invalid_argument("operation requires an input handle");
                if (op == "lower")
                    created = lower(*input, diagnostics.get());
                else if (op == "verify") {
                    if (verify(*input, diagnostics.get()))
                        value = describe(level(*input));
                } else if (op == "project")
                    value = project(*input);
                else if (op == "serialize")
                    value = serialize(*input);
                else
                    value = execute(*input);
            } else {
                add_diagnostic(diagnostics.get(), "error", "unsupported-operation", "unknown IR operation");
            }
            if (created)
                value = describe(level(*created));
        } catch (const lua::StateError &error) {
            add_diagnostic(diagnostics.get(), "error", lua::error_kind_name(error.kind()),
                           error.what(), &error.where());
        } catch (const lua::typing::CheckError &error) {
            auto *entry = add_diagnostic(diagnostics.get(), "error", "type-check", error.what(), &error.where());
            put(entry, "source_name", string(error.source_name()));
        } catch (const lua::Error &error) {
            auto *entry = add_diagnostic(diagnostics.get(), "error", lua::to_string(error.category()),
                                         error.what(), &error.where());
            if (!error.source_name().empty())
                put(entry, "source_name", string(error.source_name()));
        } catch (const std::invalid_argument &error) {
            add_diagnostic(diagnostics.get(), "error", "invalid-input", error.what());
        }
        auto result = object();
        put(result.get(), "status", string(value ? "ok" : "error"));
        put(result.get(), "operation", string(op));
        put(result.get(), "value", value ? std::move(value) : clone(nullptr));
        put(result.get(), "diagnostics", std::move(diagnostics));
        if (created)
            *output = created.release();
        return result.release();
    } catch (...) {
        return nullptr;
    }
}

extern "C" void mlvm_ir_free(mlvm_ir_module *module)
{
    delete module;
}

extern "C" mlvm_ir_level mlvm_ir_get_level(const mlvm_ir_module *module)
{
    if (!module)
        return MLVM_IR_INVALID;
    switch (level(*module)) {
    case Level::ast: return MLVM_IR_AST;
    case Level::semantic: return MLVM_IR_SEMANTIC;
    case Level::bytecode: return MLVM_IR_BYTECODE;
    }
    return MLVM_IR_INVALID;
}
