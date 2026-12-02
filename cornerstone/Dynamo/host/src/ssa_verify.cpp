#include "ssa_graph.hpp"

#include <map>
#include <set>
#include <utility>

namespace dynamo {
namespace {

namespace ir = firestone::ir;

// Firestone computes sets of dominators; bound graph size and total IR work
// before reserving any blocks or values. Phi fan-in is bounded by block count.
constexpr std::size_t max_blocks = 256;
constexpr std::size_t max_records = 4096;

bool valid_name(std::string_view text) {
    return !text.empty() && text.find('\0') == std::string_view::npos;
}

std::string quote(std::string_view text) {
    constexpr char hex[] = "0123456789abcdef";
    std::string out = "\"";
    for (unsigned char c : text) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += static_cast<char>(c);
        } else if (c < 32 || c == 127) {
            out += "\\x";
            out += hex[c >> 4];
            out += hex[c & 15];
        } else {
            out += static_cast<char>(c);
        }
    }
    return out + '"';
}

std::optional<ir::Type> value_type(std::string_view text) {
    if (text == "i1") return ir::Type::boolean();
    if (text == "i8") return ir::Type::integer(8);
    if (text == "i16") return ir::Type::integer(16);
    if (text == "i32") return ir::Type::integer(32);
    if (text == "i64") return ir::Type::integer(64);
    return std::nullopt;
}

bool literal_fits(std::int64_t value, unsigned bits) {
    if (bits == 1) return value == 0 || value == 1;
    if (bits == 64) return true;
    const auto bound = std::int64_t{1} << (bits - 1);
    return value >= -bound && value < bound;
}

struct Op {
    std::string_view name;
    ir::Opcode opcode;
    std::size_t min_args, max_args, targets;
};

const Op *operation(std::string_view name) {
    using enum ir::Opcode;
    static constexpr Op ops[] = {
        {"const", Constant, 1, 1, 0}, {"copy", Copy, 1, 1, 0},
        {"add", Add, 2, 2, 0}, {"sub", Sub, 2, 2, 0}, {"mul", Mul, 2, 2, 0},
        {"eq", Eq, 2, 2, 0}, {"phi", Phi, 0, 0, 0},
        {"jump", Jump, 0, 0, 1}, {"branch", Branch, 1, 1, 2}, {"ret", Return, 0, 1, 0},
    };
    for (const auto &op : ops)
        if (op.name == name) return &op;
    return nullptr;
}

struct Location {
    const std::string *block = nullptr;
    std::optional<std::size_t> instruction;
};

class Verifier {
public:
    explicit Verifier(const SsaProgram &program) : program_(program) {}

    std::vector<SsaDiagnostic> run(const Model &model, ir::SimpleSSAGraph *output = nullptr) {
        if (check_program(model) && declare_ids() && build_graph()) {
            for (const auto &diagnostic : graph_.verify()) {
                Location location;
                if (diagnostic.node != ir::invalid_id && graph_.cfg().graph().contains(diagnostic.node))
                    location.block = &graph_.cfg().block(diagnostic.node).name;
                if (diagnostic.instruction != ir::invalid_id)
                    location.instruction = diagnostic.instruction;
                fail(diagnostic.code, diagnostic.message, location);
            }
        }
        if (output && diagnostics_.empty())
            *output = std::move(graph_);
        return std::move(diagnostics_);
    }

private:
    bool fail(std::string code, std::string message, Location at = {}) {
        SsaDiagnostic diagnostic{std::move(code), {}, std::nullopt, at.instruction};
        if (at.block) {
            diagnostic.block = *at.block;
            diagnostic.message = "block " + quote(*at.block);
            if (at.instruction)
                diagnostic.message += ", instruction " + std::to_string(*at.instruction);
            diagnostic.message += ": ";
        }
        diagnostic.message += message;
        diagnostics_.push_back(std::move(diagnostic));
        return false;
    }

    bool check_program(const Model &model) {
        if (model.kind() != "graphical")
            return fail("model", "SSA verification requires a graphical model");
        if (!valid_name(program_.ir) || program_.ir != model.name())
            return fail("ir", "program IR " + quote(program_.ir) + " does not match model " + quote(model.name()));
        if (program_.blocks.size() > max_blocks)
            return fail("limit", "SSA program exceeds the limit of " + std::to_string(max_blocks) + " blocks");
        auto count = program_.parameters.size();
        for (const auto &block : program_.blocks) {
            if (count > max_records || block.instructions.size() > max_records - count) {
                count = max_records + 1;
                break;
            }
            count += block.instructions.size();
        }
        if (count > max_records)
            return fail("limit", "SSA program exceeds the limit of " + std::to_string(max_records) +
                                 " parameters and instructions combined");
        if (!valid_name(program_.entry))
            return fail("entry", "entry block ID must be nonempty and contain no NUL");
        return true;
    }

    bool declare_value(const std::string &name, const std::string &type, bool parameter, Location at = {}) {
        if (!valid_name(name))
            return fail("value", "value ID must be nonempty and contain no NUL", at);
        const auto typed = value_type(type);
        if (!typed)
            return fail("type", "unsupported type " + quote(type) + " for value " + quote(name), at);
        if (values_.contains(name))
            return fail("ssa", "value " + quote(name) + " has multiple definitions", at);
        values_.emplace(name, parameter ? graph_.parameter(*typed) : graph_.reserve_value(*typed));
        return true;
    }

    // First bind all block labels and typed SSA IDs. In particular, a loop
    // header phi may refer to a value defined in a later-listed block.
    bool declare_ids() {
        for (const auto &block : program_.blocks) {
            const Location at{&block.id, std::nullopt};
            if (!valid_name(block.id))
                return fail("block", "block ID must be nonempty and contain no NUL", at);
            if (blocks_.contains(block.id))
                return fail("block", "duplicate block ID", at);
            blocks_.emplace(block.id, graph_.cfg().create_block(block.id));
        }
        const auto entry = blocks_.find(program_.entry);
        if (entry == blocks_.end())
            return fail("entry", "unknown entry block " + quote(program_.entry));
        graph_.cfg().set_entry(entry->second);
        for (const auto &parameter : program_.parameters)
            if (!declare_value(parameter.id, parameter.type, true)) return false;
        for (const auto &block : program_.blocks) {
            for (std::size_t index = 0; index < block.instructions.size(); ++index) {
                const auto &inst = block.instructions[index];
                const Location at{&block.id, index};
                const auto *op = operation(inst.op);
                if (!op)
                    return fail("opcode", "unsupported operation " + quote(inst.op), at);
                if (ir::is_terminator(op->opcode)) {
                    if (inst.result || inst.type)
                        return fail("result", "terminator cannot have a result or type", at);
                } else {
                    if (!inst.result || !inst.type)
                        return fail("result", "value-producing instruction requires a result and type", at);
                    if (!declare_value(*inst.result, *inst.type, false, at)) return false;
                }
            }
        }
        return true;
    }

    bool bind_operand(const SsaOperand &operand, ir::Operand &bound, Location at) {
        if (const auto *name = std::get_if<std::string>(&operand.value)) {
            if (!operand.type.empty())
                return fail("type", "value reference cannot specify a type", at);
            const auto value = values_.find(*name);
            if (value == values_.end())
                return fail("undefined", "unknown value " + quote(*name), at);
            bound = ir::Operand::ref(value->second);
        } else if (const auto *integer = std::get_if<std::int64_t>(&operand.value)) {
            const auto type = value_type(operand.type);
            if (!type)
                return fail("type", "unsupported literal type " + quote(operand.type), at);
            if (!literal_fits(*integer, type->bits))
                return fail("literal", "integer literal does not fit " + operand.type, at);
            bound = ir::Operand::constant(*integer, *type);
        } else {
            return fail("operand", "operand has no value", at);
        }
        return true;
    }

    // Lower shape-checked instructions without relying on builder exceptions.
    // Firestone checks the bound graph's types, use/definition dominance,
    // predecessor coverage and terminators once all control edges are in place.
    bool build_graph() {
        for (const auto &block : program_.blocks) {
            const auto id = blocks_.at(block.id);
            bool past_phi = false;
            for (std::size_t index = 0; index < block.instructions.size(); ++index) {
                const auto &inst = block.instructions[index];
                const Location at{&block.id, index};
                const auto &op = *operation(inst.op); // Validated in declare_ids().
                if (inst.args.size() < op.min_args || inst.args.size() > op.max_args)
                    return fail("arity", "invalid argument count for " + quote(op.name), at);
                if (inst.targets.size() != op.targets)
                    return fail("targets", "invalid target count for " + quote(op.name), at);
                if (op.opcode == ir::Opcode::Phi) {
                    if (past_phi)
                        return fail("phi", "phi follows a non-phi instruction", at);
                    if (!bind_phi(id, inst, at)) return false;
                } else {
                    past_phi = true;
                    if (!inst.incoming.empty())
                        return fail("phi", "non-phi instruction cannot have incoming operands", at);
                    if (ir::is_terminator(op.opcode)) {
                        if (index + 1 != block.instructions.size())
                            return fail("terminator", "terminator is not last", at);
                        if (!bind_terminator(id, op.opcode, inst, at)) return false;
                    } else {
                        const auto result = values_.at(*inst.result);
                        std::vector<ir::Operand> args;
                        for (const auto &argument : inst.args) {
                            ir::Operand bound;
                            if (!bind_operand(argument, bound, at)) return false;
                            if (bound.kind == ir::OperandKind::Value && bound.value == result)
                                return fail("dominance", "definition does not dominate its own use", at);
                            args.push_back(std::move(bound));
                        }
                        graph_.define_reserved(id, result, op.opcode, std::move(args));
                    }
                }
            }
        }
        return true;
    }

    bool bind_phi(ir::BlockId id, const SsaInstruction &inst, Location at) {
        if (inst.incoming.empty())
            return fail("phi", "phi requires at least one incoming operand", at);
        if (inst.incoming.size() > blocks_.size())
            return fail("phi", "phi has more incoming operands than blocks", at);
        std::set<ir::BlockId> labels;
        std::vector<ir::PhiInput> inputs;
        for (const auto &incoming : inst.incoming) {
            const auto predecessor = blocks_.find(incoming.block);
            if (predecessor == blocks_.end())
                return fail("phi", "unknown incoming block " + quote(incoming.block), at);
            if (!labels.insert(predecessor->second).second)
                return fail("phi", "duplicate phi predecessor " + quote(incoming.block), at);
            ir::Operand operand;
            if (!bind_operand(incoming.value, operand, at)) return false;
            inputs.push_back({predecessor->second, std::move(operand)});
        }
        graph_.phi_reserved(id, values_.at(*inst.result), std::move(inputs));
        return true;
    }

    bool bind_terminator(ir::BlockId id, ir::Opcode opcode, const SsaInstruction &inst, Location at) {
        ir::Instruction bound;
        bound.opcode = opcode;
        for (const auto &target : inst.targets) {
            const auto block = blocks_.find(target);
            if (block == blocks_.end())
                return fail("targets", "unknown target block " + quote(target), at);
            // Entry is reached from outside the function, not via a CFG edge.
            // In particular, an entry phi would have no operand for that first entry.
            if (block->second == graph_.cfg().entry())
                return fail("entry", "entry block cannot be a branch target", at);
            bound.targets.push_back(block->second); // True target first for branch.
        }
        if (opcode == ir::Opcode::Branch && bound.targets[0] == bound.targets[1])
            return fail("targets", "branch requires two distinct targets", at);
        for (const auto &argument : inst.args) {
            ir::Operand operand;
            if (!bind_operand(argument, operand, at)) return false;
            bound.operands.push_back(std::move(operand));
        }
        graph_.cfg().terminate(id, std::move(bound));
        return true;
    }

    const SsaProgram &program_;
    ir::SimpleSSAGraph graph_;
    std::map<std::string_view, ir::BlockId> blocks_;
    std::map<std::string_view, ir::ValueId> values_;
    std::vector<SsaDiagnostic> diagnostics_;
};

} // namespace

std::vector<SsaDiagnostic> verify_ssa_program(const Model &model, const SsaProgram &program) {
    return Verifier(program).run(model);
}

std::vector<SsaDiagnostic> detail::verify_ssa_with_graph(const Model &model, const SsaProgram &program,
                                                        ir::SimpleSSAGraph &graph) {
    return Verifier(program).run(model, &graph);
}

} // namespace dynamo
