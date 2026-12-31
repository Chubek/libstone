#include "skemata/skemata.hpp"

#include "skml_ir.h"

#include <span>
#include <stdexcept>

namespace skemata {
namespace {

std::span<const dynamo_generated_skml_operation> operations() {
    std::size_t count;
    const auto* descriptors = dynamo_generated_skml_operations(&count);
    return {descriptors, count};
}

void append_string(std::string& json, std::string_view text) {
    constexpr char hex[] = "0123456789abcdef";
    json += '"';
    for (unsigned char byte : text) {
        if (byte == '"' || byte == '\\') {
            json += '\\';
            json += static_cast<char>(byte);
        } else if (byte < 0x20) {
            json += "\\u00";
            json += hex[byte >> 4];
            json += hex[byte & 0x0f];
        } else {
            json += static_cast<char>(byte);
        }
    }
    json += '"';
}

} // namespace

std::string lower_ir(const Format& format) {
    validate_format(format);

    const auto descriptors = operations();
    const auto count = format.aspects.size() + 1;
    std::vector<dynamo_generated_skml_operation_instance> storage(count);
    // Each operation borrows one pointer slot until serialization finishes.
    // The slot points at a string owned by the caller's Format.
    std::vector<const void*> operands(count);
    dynamo_generated_skml_program program;
    if (!dynamo_generated_skml_init_program(&program, storage.data(), storage.size()))
        throw std::logic_error("cannot initialize SkML Dynamo program");

    const auto append = [&](std::size_t opcode, const std::string& value) {
        auto& operand = operands[program.count];
        operand = &value;
        dynamo_generated_skml_operation_instance operation;
        if (!dynamo_generated_skml_build_operation(&operation, opcode, 1, &operand) ||
            !dynamo_generated_skml_append_operation(&program, &operation))
            throw std::logic_error("cannot append SkML Dynamo operation");
    };

    append(0, format.name);
    for (std::size_t opcode = 1; opcode < descriptors.size(); ++opcode) {
        const auto value = format.aspects.find(descriptors[opcode].name);
        if (value != format.aspects.end())
            append(opcode, value->second);
    }
    if (program.count != count || !dynamo_generated_skml_verify_program(&program))
        throw std::logic_error("invalid SkML Dynamo program");

    std::string json = R"({"schema":"skemata.skml.ir/v1","profile":"skml","kind":"linear","name":)";
    append_string(json, format.name);
    json += R"(,"operations":[)";
    for (std::size_t index = 0; index < program.count; ++index) {
        if (index != 0)
            json += ',';
        const auto& operation = program.operations[index];
        json += R"({"op":)";
        append_string(json, descriptors[operation.opcode].name);
        json += R"(,"operands":[)";
        append_string(json, *static_cast<const std::string*>(operation.operands[0]));
        json += "]}";
    }
    json += "]}\n";
    return json;
}

} // namespace skemata
