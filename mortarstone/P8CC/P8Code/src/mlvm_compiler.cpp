#include <p8code/compiler.hpp>

#include <MLVM/interp/bytecode.h>
#include <memory>

namespace p8code {
namespace {
using MlvmValue = std::unique_ptr<mlvm_k_value, decltype(&mlvm_k_free)>;

MlvmValue value(mlvm_k_kind kind) {
    MlvmValue result(mlvm_k_new(kind), mlvm_k_free);
    if (!result) throw std::bad_alloc();
    return result;
}

void put(mlvm_k_value* object, const char* key, mlvm_k_value* field) {
    if (!mlvm_k_put(object, key, field)) throw std::bad_alloc();
}

void append(mlvm_k_value* array, mlvm_k_value* item) {
    if (!mlvm_k_push(array, item)) throw std::bad_alloc();
}

void emit_block(Bytes& output, const std::vector<Instruction>& code) {
    // MLVM assigns a fixed operand layout to each opcode per unit. P8's
    // variable-width LEB operands are lowered to byte fields; start a new
    // unit when an opcode's encoded width changes. Block IDs remain P8 IDs.
    constexpr std::size_t batch_limit = 1024;
    Bytes operands;
    auto next = code.begin();
    while (next != code.end()) {
        auto table = value(MLVM_K_ARRAY);
        auto instructions = value(MLVM_K_ARRAY);
        std::array<std::optional<std::size_t>, 256> widths{};
        std::size_t expected_size = 0;
        auto length = std::min(batch_limit, static_cast<std::size_t>(code.end()-next));
        auto end = next + length;
        for (; next != end; ++next) {
            operands.clear();
            object_detail::encode_instruction(operands, *next, false);
            const auto opcode = static_cast<std::uint8_t>(next->op);
            const auto name = lookup(next->op)->name.data();
            auto& width = widths[opcode];
            if (width && *width != operands.size()) break;
            if (!width) {
                auto layout = value(MLVM_K_ARRAY);
                for (std::size_t i = 0; i < operands.size(); ++i)
                    append(layout.get(), mlvm_k_string("u8"));
                auto row = value(MLVM_K_OBJECT);
                put(row.get(), "name", mlvm_k_string(name));
                put(row.get(), "code", mlvm_k_integer(opcode));
                put(row.get(), "operands", layout.release());
                append(table.get(), row.release());
                width = operands.size();
            }
            auto bytes = value(MLVM_K_ARRAY);
            for (const auto byte : operands) append(bytes.get(), mlvm_k_integer(byte));
            auto instruction = value(MLVM_K_OBJECT);
            put(instruction.get(), "opcode", mlvm_k_string(name));
            put(instruction.get(), "operands", bytes.release());
            append(instructions.get(), instruction.release());
            expected_size += 1 + operands.size();
        }

        auto request = value(MLVM_K_OBJECT);
        put(request.get(), "opcode_table", table.release());
        put(request.get(), "instructions", instructions.release());
        const char* error = nullptr;
        const MlvmValue encoded(mlvm_bytecode_encode("assemble_unit", request.get(),
                                                   nullptr, nullptr, &error), mlvm_k_free);
        if (!encoded) {
            if (error) throw Error(std::string("MLVM bytecode emission: ") + error);
            throw std::bad_alloc();
        }
        const auto* bytes = mlvm_k_get(encoded.get(), "bytecode");
        require(bytes && bytes->kind == MLVM_K_ARRAY && bytes->as.array.len == expected_size,
                "invalid MLVM bytecode result");
        for (std::size_t i = 0; i < bytes->as.array.len; ++i) {
            const auto* byte = bytes->as.array.items[i];
            require(byte->kind == MLVM_K_INTEGER && byte->as.integer >= 0 &&
                    byte->as.integer <= 255, "invalid MLVM byte");
            output.push_back(static_cast<std::uint8_t>(byte->as.integer));
        }
    }
}
} // namespace

Bytes compile_object(const Module& module) {
    verify(module);
    return object_detail::encode(module, emit_block);
}
} // namespace p8code
