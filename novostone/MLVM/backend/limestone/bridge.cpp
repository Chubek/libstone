#include "bridge.hpp"

#include <utility>

namespace mlvm::backend::limestone {
namespace {

using ::limestone::Error;
using ::limestone::Result;
namespace unisel = ::limestone::unisel;
namespace schedrow = ::limestone::schedrow;
namespace scalar = ir::scalar;

bool supported(std::string_view opcode)
{
    return opcode == "const" || opcode == "ret" || opcode == "add" || opcode == "sub" || opcode == "mul";
}

Error contextual(const auto& instruction, Error::Code code, std::string_view message)
{
    std::string context = "MLVM scalar ";
    if (!instruction.origin.empty())
        context += instruction.origin + ": ";
    context += "%" + std::to_string(instruction.id) + " " + instruction.opcode;
    return {code, context + ": " + std::string(message)};
}

Result<scalar::Block> adapt(std::span<const ScalarInstruction> instructions)
{
    scalar::Block block;
    for (const auto& instruction : instructions) {
        const auto& opcode = instruction.opcode;
        const bool returns = opcode == "ret";
        const auto fail = [&](Error::Code code, std::string message) {
            return Result<scalar::Block>::err(contextual(instruction, code, message));
        };
        if (!supported(opcode))
            return fail(Error::Code::Unsupported, "unsupported opcode");
        if (returns && !instruction.type.empty())
            return fail(Error::Code::InvalidArgument, "ret has no result type");
        if (!returns && instruction.type != "i64")
            return fail(Error::Code::Unsupported, "expected i64 result, got '" + instruction.type + "'");
        scalar::Literal immediate;
        if (instruction.immediate)
            immediate = *instruction.immediate;
        try {
            block.append({instruction.id, opcode, returns ? scalar::Type::none : scalar::Type::i64,
                          instruction.operands, immediate, instruction.origin});
        } catch (const scalar::Error& error) {
            const auto code = error.issue == scalar::Issue::conflict ? Error::Code::Conflict : Error::Code::InvalidArgument;
            return fail(code, error.what());
        }
    }
    return Result<scalar::Block>::ok(std::move(block));
}

Result<::limestone::Module> compile(Result<unisel::Program> program,
                                     const ::limestone::metacode::Architecture& architecture,
                                     const ::limestone::PipelineOptions& options)
{
    if (!program)
        return Result<::limestone::Module>::err(program.error());
    if (options.trace_execution)
        return Result<::limestone::Module>::err({Error::Code::Unsupported,
                                                "MLVM scalar blocks do not support TraceML execution tracing"});
    auto target = ::limestone::make_target(architecture);
    if (!target)
        return Result<::limestone::Module>::err(target.error());
    return ::limestone::run_pipeline(program.value(), target.value(), options);
}

} // namespace

Result<unisel::Program> lower_block(const scalar::Block& block)
{
    const std::vector<scalar::Instruction> *code;
    try {
        code = &block.code();
    } catch (const scalar::Error& error) {
        return Result<unisel::Program>::err({Error::Code::InvalidArgument, error.what()});
    }
    unisel::Program program;
    program.nodes.reserve(code->size());
    for (const auto& instruction : *code) {
        const bool returns = instruction.opcode == "ret";
        if (!supported(instruction.opcode) || (!returns && instruction.type != scalar::Type::i64))
            return Result<unisel::Program>::err(contextual(instruction, Error::Code::Unsupported,
                "Limestone supports i64 const/add/sub/mul/ret only"));
        unisel::Node node{};
        node.id = instruction.id;
        node.op = instruction.opcode;
        node.inputs = instruction.operands;
        if (const auto *constant = std::get_if<std::int64_t>(&instruction.literal))
            node.constant = *constant;
        node.type = scalar::spelling(instruction.type);
        node.origin = instruction.origin;
        if (returns) {
            node.produces_value = false;
            node.side_effect = true;
            node.terminator = true;
            node.control = schedrow::ControlFlow::Return;
            program.outputs = instruction.operands;
        }
        program.nodes.push_back(std::move(node));
    }
    return Result<unisel::Program>::ok(std::move(program));
}

Result<unisel::Program> lower_scalar(std::span<const ScalarInstruction> instructions)
{
    auto block = adapt(instructions);
    if (!block)
        return Result<unisel::Program>::err(block.error());
    return lower_block(block.value());
}

Result<::limestone::Module> compile_scalar(std::span<const ScalarInstruction> instructions,
                                           const ::limestone::metacode::Architecture& architecture,
                                           const ::limestone::PipelineOptions& options) {
    return compile(lower_scalar(instructions), architecture, options);
}

Result<::limestone::Module> compile_block(const scalar::Block& block,
                                         const ::limestone::metacode::Architecture& architecture,
                                         const ::limestone::PipelineOptions& options)
{
    return compile(lower_block(block), architecture, options);
}

} // namespace mlvm::backend::limestone
