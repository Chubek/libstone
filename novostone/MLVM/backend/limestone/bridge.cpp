#include "bridge.hpp"

#include <unordered_set>
#include <utility>

namespace mlvm::backend::limestone {
namespace {

using ::limestone::Error;
using ::limestone::Result;
namespace unisel = ::limestone::unisel;
namespace schedrow = ::limestone::schedrow;

} // namespace

Result<unisel::Program> lower_scalar(std::span<const ScalarInstruction> instructions) {
    unisel::Program program;
    program.nodes.reserve(instructions.size());
    std::unordered_set<uint32_t> definitions;
    for (const auto& instruction : instructions) {
        auto fail = [&](Error::Code code, std::string message) {
            std::string context = "MLVM scalar ";
            if (!instruction.origin.empty())
                context += instruction.origin + ": ";
            context += "%" + std::to_string(instruction.id) + " " + instruction.opcode;
            return Result<unisel::Program>::err({code, context + ": " + message});
        };

        const auto& opcode = instruction.opcode;
        const bool constant = opcode == "const";
        const bool returns = opcode == "ret";
        if (!constant && !returns && opcode != "add" && opcode != "sub" && opcode != "mul")
            return fail(Error::Code::Unsupported, "unsupported opcode");
        if (returns && &instruction != &instructions.back())
            return fail(Error::Code::InvalidArgument, "ret must end the block");
        if (returns && !instruction.type.empty())
            return fail(Error::Code::InvalidArgument, "ret has no result type");
        if (!returns && instruction.type != "i64")
            return fail(Error::Code::Unsupported, "expected i64 result, got '" + instruction.type + "'");
        if (definitions.contains(instruction.id))
            return fail(Error::Code::Conflict, "duplicate instruction ID");

        const size_t arity = constant ? 0 : (returns ? 1 : 2);
        if (instruction.operands.size() != arity)
            return fail(Error::Code::InvalidArgument, "expected " + std::to_string(arity) + " SSA operands");
        if (constant != instruction.immediate.has_value())
            return fail(Error::Code::InvalidArgument, constant ? "const requires an immediate" : "unexpected immediate");
        for (auto operand : instruction.operands) {
            if (!definitions.contains(operand))
                return fail(Error::Code::InvalidArgument, "operand %" + std::to_string(operand) +
                            " must name an earlier definition");
        }

        unisel::Node node{};
        node.id = instruction.id;
        node.op = opcode;
        node.inputs = instruction.operands;
        node.constant = instruction.immediate;
        node.type = instruction.type;
        node.origin = instruction.origin;
        if (returns) {
            node.produces_value = false;
            node.side_effect = true;
            node.terminator = true;
            node.control = schedrow::ControlFlow::Return;
            program.outputs = instruction.operands;
        } else {
            definitions.insert(instruction.id);
        }
        program.nodes.push_back(std::move(node));
    }

    if (program.outputs.empty())
        return Result<unisel::Program>::err({Error::Code::InvalidArgument, "MLVM scalar block requires a final ret"});
    return Result<unisel::Program>::ok(std::move(program));
}

Result<::limestone::Module> compile_scalar(std::span<const ScalarInstruction> instructions,
                                          const ::limestone::metacode::Architecture& architecture,
                                          const ::limestone::PipelineOptions& options) {
    auto program = lower_scalar(instructions);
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

} // namespace mlvm::backend::limestone
