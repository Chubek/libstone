#include "aot.hpp"

#include <MLVM/backend/native.h>

#include <array>
#include <initializer_list>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>

namespace tilly_aot {
namespace {

using Value = std::unique_ptr<mlvm_k_value, decltype(&mlvm_k_free)>;

Value record(mlvm_k_kind kind)
{
    Value value(mlvm_k_new(kind), mlvm_k_free);
    if (!value)
        throw std::bad_alloc();
    return value;
}

void put(mlvm_k_value *object, const char *key, mlvm_k_value *value)
{
    if (!mlvm_k_put(object, key, value))
        throw std::bad_alloc();
}

void push(mlvm_k_value *array, mlvm_k_value *value)
{
    if (!mlvm_k_push(array, value))
        throw std::bad_alloc();
}

std::string_view text(const mlvm_k_value *value)
{
    return value && value->kind == MLVM_K_STRING ? std::string_view(value->as.string)
                                                 : std::string_view{};
}

class Assembly {
public:
    Value lines = record(MLVM_K_ARRAY);

    void line(const char *text)
    {
        push(lines.get(), mlvm_k_string(text));
    }

    void instruction(const char *opcode, std::initializer_list<std::string> operands = {})
    {
        auto entry = record(MLVM_K_OBJECT);
        auto arguments = record(MLVM_K_ARRAY);
        for (const auto &operand : operands)
            push(arguments.get(), mlvm_k_string(operand.c_str()));
        put(entry.get(), "opcode", mlvm_k_string(opcode));
        put(entry.get(), "operands", arguments.release());
        put(entry.get(), "indent", mlvm_k_bool(1));
        push(lines.get(), entry.release());
    }
};

constexpr std::size_t slot_bytes = 8;
constexpr std::size_t stack_alignment = 16;

std::string slot(std::size_t index)
{
    return "-" + std::to_string((index + 1) * slot_bytes) + "(%rbp)";
}

Value lower_amd64(const Function &function)
{
    constexpr std::array parameter_registers{"%rdi", "%rsi", "%rdx", "%rcx", "%r8", "%r9"};
    constexpr auto max_frame = std::numeric_limits<std::int32_t>::max() /
                               stack_alignment * stack_alignment;
    const auto count = function.instructions.size();
    if (function.parameter_count > parameter_registers.size())
        throw std::invalid_argument("AMD64 AOT supports at most six integer parameters");
    if (function.result >= count)
        throw std::invalid_argument("invalid AOT result index");
    if (count > max_frame / slot_bytes)
        throw std::invalid_argument("AOT stack frame is too large for AMD64");
    const auto frame_size = (count * slot_bytes + stack_alignment - 1) /
                            stack_alignment * stack_alignment;

    Assembly out;
    out.line(".text");
    out.line(".globl tilly_aot_entry");
    out.line(".type tilly_aot_entry, @function");
    out.line("tilly_aot_entry:");
    out.instruction("push", {"%rbp"});
    out.instruction("movq", {"%rsp", "%rbp"});
    out.instruction("subq", {"$" + std::to_string(frame_size), "%rsp"});

    // Give each instruction its own slot; RAX and R10 leave the incoming
    // parameter registers intact.
    for (std::size_t i = 0; i < count; ++i) {
        const auto &instruction = function.instructions[i];
        const auto emit_binary = [&](const char *opcode) {
            if (instruction.lhs >= i || instruction.rhs >= i)
                throw std::invalid_argument("AOT arithmetic operands must name prior instructions");
            out.instruction("movq", {slot(instruction.lhs), "%rax"});
            out.instruction("movq", {slot(instruction.rhs), "%r10"});
            // These instructions keep the low 64 bits, as Lua integers do.
            out.instruction(opcode, {"%r10", "%rax"});
        };
        switch (instruction.op) {
        case Op::literal:
            out.instruction("movabsq", {"$" + std::to_string(instruction.immediate), "%rax"});
            break;
        case Op::parameter:
            if (instruction.lhs >= function.parameter_count)
                throw std::invalid_argument("invalid AOT parameter index");
            out.instruction("movq", {parameter_registers[instruction.lhs], "%rax"});
            break;
        case Op::add:
            emit_binary("addq");
            break;
        case Op::subtract:
            emit_binary("subq");
            break;
        case Op::multiply:
            emit_binary("imulq");
            break;
        default:
            throw std::invalid_argument("unsupported AOT instruction");
        }
        out.instruction("movq", {"%rax", slot(i)});
    }
    out.instruction("movq", {slot(function.result), "%rax"});
    out.instruction("movq", {"%rbp", "%rsp"});
    out.instruction("pop", {"%rbp"});
    out.instruction("ret");
    out.line(".size tilly_aot_entry, .-tilly_aot_entry");
    out.line(".section .note.GNU-stack,\"\",@progbits");
    out.line("");

    auto machine = record(MLVM_K_OBJECT);
    put(machine.get(), "instructions", out.lines.release());
    return machine;
}

// Keep the envelope alive as long as its result is being read.
class BekernResult {
public:
    BekernResult(const char *kernel, const char *operation, const mlvm_k_value *payload)
        : envelope_(nullptr, mlvm_k_free)
    {
        auto options = record(MLVM_K_OBJECT);
        put(options.get(), "operation", mlvm_k_string(operation));
        envelope_.reset(mlvm_bekern_run(kernel, payload, options.get()));
        const auto *result = mlvm_k_get(envelope_.get(), "result");
        if (text(mlvm_k_get(result, "status")) == "ok") {
            value = mlvm_k_get(result, "value");
            return;
        }

        std::string message = std::string("MLVM ") + operation + " failed";
        const auto *diagnostics = mlvm_k_get(result, "diagnostics");
        if (diagnostics && diagnostics->kind == MLVM_K_ARRAY) {
            for (std::size_t i = 0; i < diagnostics->as.array.len; ++i) {
                const auto *diagnostic = diagnostics->as.array.items[i];
                const auto detail = text(mlvm_k_get(diagnostic, "message"));
                if (!detail.empty())
                    message += ": " + std::string(detail);
            }
        }
        throw std::runtime_error(message);
    }

    const mlvm_k_value *value = nullptr;

private:
    Value envelope_;
};

std::vector<unsigned char> assemble_elf(const char *source)
{
    auto payload = record(MLVM_K_OBJECT);
    put(payload.get(), "assembly", mlvm_k_string(source));
    put(payload.get(), "target", mlvm_k_string("amd64"));
    put(payload.get(), "format", mlvm_k_string("elf"));
    // Sandstone's AT&T parser handles AMD64 frame addresses.
    put(payload.get(), "syntax", mlvm_k_string("att"));
    const BekernResult result("bekern.codegen.binary_encoding", "build_binary", payload.get());
    const auto *bytes = mlvm_k_get(result.value, "bytes");
    if (!bytes || bytes->kind != MLVM_K_ARRAY || bytes->as.array.len == 0)
        throw std::runtime_error("MLVM did not emit an AMD64 ELF object");
    std::vector<unsigned char> object;
    object.reserve(bytes->as.array.len);
    for (std::size_t i = 0; i < bytes->as.array.len; ++i) {
        const auto *byte = bytes->as.array.items[i];
        if (!byte || byte->kind != MLVM_K_INTEGER || byte->as.integer < 0 || byte->as.integer > 255)
            throw std::runtime_error("MLVM returned an invalid object byte");
        object.push_back(static_cast<unsigned char>(byte->as.integer));
    }
    return object;
}

} // namespace

std::vector<unsigned char> emit_object(const Function &function)
{
    const auto machine = lower_amd64(function);
    const BekernResult result("bekern.codegen.assembler_emission", "print_asm", machine.get());
    const auto assembly = text(mlvm_k_get(result.value, "assembly"));
    if (assembly.empty())
        throw std::runtime_error("MLVM did not emit AMD64 assembly");
    return assemble_elf(assembly.data());
}

} // namespace tilly_aot
