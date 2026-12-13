#include <dynamo/ssa_rewrite.hpp>

#include "ssa_bitvectors.hpp"
#include "ssa_graph.hpp"
#include "ssa_loop_rewrite.hpp"

#include <libir/DataDependenceGraph.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace dynamo {
namespace {

namespace ir = firestone::ir;

// A pass either returns a new program or the diagnostics that stop the
// pipeline. Passes preserve validity by construction in the supported subset;
// the final program is still verified before it can be proved or emitted.
struct PassResult {
    SsaProgram program;
    std::size_t changed = 0;
    std::size_t removed = 0;
    std::vector<SsaDiagnostic> diagnostics;
};

std::optional<unsigned> bit_width(std::string_view type) {
    if (type == "i1") return 1;
    if (type == "i8") return 8;
    if (type == "i16") return 16;
    if (type == "i32") return 32;
    if (type == "i64") return 64;
    return std::nullopt;
}

std::optional<std::int64_t> literal(const SsaOperand &operand) {
    if (const auto *value = std::get_if<std::int64_t>(&operand.value))
        return *value;
    return std::nullopt;
}

using KnownValues = std::map<std::string, std::int64_t, std::less<>>;

std::optional<std::int64_t> resolve(const SsaOperand &operand, const KnownValues &known) {
    if (auto value = literal(operand))
        return value;
    const auto found = known.find(std::get<std::string>(operand.value));
    if (found == known.end())
        return std::nullopt;
    return found->second;
}

// Compute a folded result at the declared width and sign-extend it into the
// interchange format's signed literal range. Width one keeps 0 and 1 as-is.
std::optional<std::int64_t> fold(std::string_view op, std::int64_t lhs, std::int64_t rhs,
                                 unsigned width) {
    if (op == "eq")
        return lhs == rhs ? 1 : 0;
    if (op != "add" && op != "sub" && op != "mul")
        return std::nullopt;
    const auto a = static_cast<std::uint64_t>(lhs);
    const auto b = static_cast<std::uint64_t>(rhs);
    std::uint64_t result = op == "add" ? a + b : op == "sub" ? a - b : a * b;
    const std::uint64_t mask = width >= 64 ? ~std::uint64_t{0}
                                           : (std::uint64_t{1} << width) - 1;
    result &= mask;
    if (width > 1 && width < 64 && ((result >> (width - 1)) & 1) != 0)
        result |= ~mask; // Sign-extend so the literal fits its signed width.
    return static_cast<std::int64_t>(result);
}

// Propagate constants defined earlier in the same block. Reset at block
// boundaries: a definition in another block may not dominate this one.
PassResult fold_constants(const SsaProgram &program) {
    PassResult out{program, 0, 0, {}};
    for (auto &block : out.program.blocks) {
        KnownValues known;
        for (auto &inst : block.instructions) {
            if (!inst.result || !inst.type)
                continue;
            if (inst.op == "const" || inst.op == "copy") {
                if (inst.args.size() == 1)
                    if (auto value = resolve(inst.args.front(), known))
                        known.insert_or_assign(*inst.result, *value);
                continue;
            }
            if (inst.op != "add" && inst.op != "sub" && inst.op != "mul" && inst.op != "eq")
                continue;
            if (inst.args.size() != 2)
                continue;
            const auto lhs = resolve(inst.args[0], known);
            const auto rhs = resolve(inst.args[1], known);
            if (!lhs || !rhs)
                continue;
            const auto width = bit_width(*inst.type);
            if (!width)
                continue;
            const auto value = fold(inst.op, *lhs, *rhs, *width);
            if (!value)
                continue;
            inst.op = "const";
            inst.args.assign(1, SsaOperand{*value, *inst.type});
            known.insert_or_assign(*inst.result, *value);
            ++out.changed;
        }
    }
    return out;
}

// Every ordinary argument position in the verified subset accepts a typed
// immediate. Phi inputs are edge uses, so they are deliberately left alone.
PassResult propagate_constants(const SsaProgram &program) {
    PassResult out{program, 0, 0, {}};
    for (auto &block : out.program.blocks) {
        std::map<std::string, SsaOperand> known;
        for (auto &inst : block.instructions) {
            bool changed = false;
            for (auto &arg : inst.args) {
                if (const auto *name = std::get_if<std::string>(&arg.value)) {
                    if (const auto found = known.find(*name); found != known.end()) {
                        arg = found->second;
                        changed = true;
                    }
                }
            }
            if (changed)
                ++out.changed;
            if (inst.op == "const" && inst.result && inst.args.size() == 1)
                known.emplace(*inst.result, inst.args.front());
        }
    }
    return out;
}

bool identical(const SsaOperand &lhs, const SsaOperand &rhs) {
    return lhs.value == rhs.value && lhs.type == rhs.type;
}

// The input is already type-checked. Modular arithmetic has these identities
// at every supported width, and these pure, total operations cannot trap.
PassResult simplify_algebra(const SsaProgram &program,
                            const std::set<std::string_view> *selected_blocks = nullptr) {
    PassResult out{program, 0, 0, {}};
    for (auto &block : out.program.blocks) {
        if (selected_blocks && !selected_blocks->contains(block.id))
            continue;
        for (auto &inst : block.instructions) {
            if (!inst.result || !inst.type || inst.args.size() != 2)
                continue;
            if (inst.op == "eq" && *inst.type == "i1" &&
                identical(inst.args[0], inst.args[1])) {
                inst.op = "const";
                inst.args.assign(1, SsaOperand{std::int64_t{1}, "i1"});
            } else {
                const auto rhs = literal(inst.args[1]);
                if (!bit_width(*inst.type) || !rhs || inst.args[1].type != *inst.type)
                    continue;
                if (((inst.op == "add" || inst.op == "sub") && *rhs == 0) ||
                    (inst.op == "mul" && *rhs == 1)) {
                    inst.op = "copy";
                    inst.args.resize(1);
                } else if (inst.op == "mul" && *rhs == 0) {
                    inst.op = "const";
                    inst.args.assign(1, SsaOperand{std::int64_t{0}, *inst.type});
                } else {
                    continue;
                }
            }
            ++out.changed;
        }
    }
    return out;
}

using Substitutions = std::map<std::string, SsaOperand>;

SsaOperand substitute(SsaOperand operand, const Substitutions &substitutions) {
    std::set<std::string> seen;
    while (const auto *name = std::get_if<std::string>(&operand.value)) {
        const auto found = substitutions.find(*name);
        if (found == substitutions.end() || !seen.insert(*name).second)
            break;
        operand = found->second;
    }
    return operand;
}

// Match only pure ordinary expressions with identical ordered operands. The
// earlier result dominates the duplicate and therefore all of its uses, even
// uses in other blocks or on phi edges. Only matching is block-local.
PassResult eliminate_common_expressions(const SsaProgram &program) {
    PassResult out{program, 0, 0, {}};
    using OperandKey = std::pair<decltype(SsaOperand::value), std::string>;
    using Expression = std::tuple<std::string, std::string, std::vector<OperandKey>>;
    Substitutions duplicates;
    for (auto &block : out.program.blocks) {
        std::map<Expression, std::string> expressions;
        for (const auto &inst : block.instructions) {
            if (!inst.result || !inst.type ||
                (inst.op != "const" && inst.op != "copy" && inst.op != "add" &&
                 inst.op != "sub" && inst.op != "mul" && inst.op != "eq"))
                continue;
            std::vector<OperandKey> operands;
            for (const auto &arg : inst.args)
                operands.emplace_back(arg.value, arg.type);
            const auto [earlier, inserted] = expressions.emplace(
                Expression{inst.op, *inst.type, std::move(operands)}, *inst.result);
            if (!inserted)
                duplicates.emplace(*inst.result, SsaOperand{earlier->second, {}});
        }
        const auto before = block.instructions.size();
        std::erase_if(block.instructions, [&duplicates](const SsaInstruction &inst) {
            return inst.result && duplicates.contains(*inst.result);
        });
        out.removed += before - block.instructions.size();
    }
    out.changed = out.removed;
    for (auto &block : out.program.blocks) {
        for (auto &inst : block.instructions) {
            for (auto &arg : inst.args)
                arg = substitute(std::move(arg), duplicates);
            for (auto &incoming : inst.incoming)
                incoming.value = substitute(std::move(incoming.value), duplicates);
        }
    }
    return out;
}

// Replace every use of a copy result with the copied operand and delete the
// copy. A copy's operand dominates the copy, which dominates every use, so the
// substitution preserves dominance; a cycle guard keeps a malformed copy chain
// from looping.
PassResult propagate_copies(const SsaProgram &program) {
    PassResult out{program, 0, 0, {}};
    Substitutions copies;
    for (const auto &block : out.program.blocks)
        for (const auto &inst : block.instructions)
            if (inst.op == "copy" && inst.result && inst.args.size() == 1)
                copies.emplace(*inst.result, inst.args.front());
    if (copies.empty())
        return out;

    for (auto &block : out.program.blocks) {
        for (auto &inst : block.instructions) {
            if (inst.op == "copy")
                continue; // Removed below; substituting into it would be wasted work.
            for (auto &arg : inst.args)
                arg = substitute(std::move(arg), copies);
            for (auto &incoming : inst.incoming)
                incoming.value = substitute(std::move(incoming.value), copies);
        }
        const auto before = block.instructions.size();
        std::erase_if(block.instructions,
                      [](const SsaInstruction &inst) { return inst.op == "copy"; });
        const auto removed = before - block.instructions.size();
        out.changed += removed;
        out.removed += removed;
    }
    return out;
}

std::size_t remove_dead_values(const ir::SimpleSSAGraph &graph, SsaProgram &candidate) {
    auto dependence = ir::DataDependenceGraph::from_ssa(graph);
    // Keep every terminator and all its data dependencies. In this fixed
    // subset all other instructions are pure, total value definitions.
    const auto root = dependence.add_node();
    for (auto node : dependence.nodes()) {
        const auto &location = dependence.node(node);
        if (location.block == ir::invalid_id)
            continue;
        const auto &inst = graph.cfg().block(location.block).instructions[location.instruction];
        if (ir::is_terminator(inst.opcode))
            dependence.add_edge(node, root);
    }
    const auto live = dependence.backward_slice(root);
    std::map<std::string_view, std::set<std::size_t>> dead_by_block;
    std::size_t removed = 0;
    for (auto node : dependence.nodes()) {
        const auto &location = dependence.node(node);
        if (location.block == ir::invalid_id || live.contains(node))
            continue;
        dead_by_block[graph.cfg().block(location.block).name].insert(location.instruction);
        ++removed;
    }
    for (auto &block : candidate.blocks) {
        if (const auto dead = dead_by_block.find(block.id); dead != dead_by_block.end()) {
            for (auto index = dead->second.rbegin(); index != dead->second.rend(); ++index)
                block.instructions.erase(block.instructions.begin() + static_cast<std::ptrdiff_t>(*index));
        }
    }
    return removed;
}

PassResult eliminate_dead_values(const Model &model, const SsaProgram &program) {
    PassResult out{program, 0, 0, {}};
    ir::SimpleSSAGraph graph;
    out.diagnostics = detail::verify_ssa_with_graph(model, program, graph);
    if (!out.diagnostics.empty())
        return out;
    out.removed = remove_dead_values(graph, out.program);
    out.changed = out.removed;
    return out;
}

std::string join(const std::span<const std::string> passes) {
    std::string out;
    for (const auto &pass : passes) {
        if (!out.empty())
            out += ',';
        out += pass;
    }
    return out;
}

} // namespace

std::span<const std::string_view> ssa_rewrite_pass_names() {
    static constexpr std::string_view names[] = {
        "rooted-dce", "const-fold", "copy-prop", "const-prop", "algebraic", "cse",
        "loop-algebraic", "branch-constants"};
    return names;
}

bool is_ssa_rewrite_pass(std::string_view name) {
    for (const auto pass : ssa_rewrite_pass_names())
        if (pass == name)
            return true;
    return false;
}

SsaRewriteResult rewrite_ssa_pipeline(const Model &model, const SsaProgram &source,
                                      std::span<const std::string> passes) {
    using enum SsaRewriteStatus;
    SsaRewriteResult out;
    out.rule = join(passes);
    for (const auto &pass : passes)
        if (!is_ssa_rewrite_pass(pass))
            throw std::invalid_argument("unknown SSA rewrite pass: " + pass);

    if (std::ranges::find(passes, "branch-constants") != passes.end()) {
        if (passes.size() == 1)
            return rewrite_ssa_branch_constants(model, source);
        out.status = rejected;
        out.comparison.proof = detail::unsupported_ssa_comparison(
            "branch-constants must run as a single pass");
        return out;
    }

    ir::SimpleSSAGraph source_graph;
    out.comparison.source_diagnostics = detail::verify_ssa_with_graph(model, source, source_graph);
    if (!out.comparison.source_diagnostics.empty())
        return out;

    if (std::ranges::find(passes, "loop-algebraic") != passes.end()) {
        // Only this closed rule has a loop certificate. Never fall back to it
        // after another pipeline's SMT comparison reports unknown.
        out.status = rejected;
        if (std::ranges::any_of(passes, [](const auto &pass) { return pass != "loop-algebraic"; })) {
            out.comparison.proof = detail::unsupported_ssa_comparison(
                "loop-algebraic cannot be combined with SMT-validated passes");
            return out;
        }
        if (!source_graph.cfg().unreachable_blocks().empty()) {
            out.comparison.proof = detail::unsupported_ssa_comparison(
                "loop-algebraic requires all blocks to be reachable from entry");
            return out;
        }
        const auto cyclic = detail::ssa_cyclic_blocks(source_graph);
        SsaProgram current = source;
        std::size_t changed = 0;
        for (const auto &pass : passes) {
            auto step = simplify_algebra(current, &cyclic);
            out.steps.push_back({pass, step.changed});
            changed += step.changed;
            current = std::move(step.program);
        }
        if (changed == 0) {
            out.status = unchanged;
            return out;
        }
        out.comparison.candidate_diagnostics = verify_ssa_program(model, current);
        if (!out.comparison.candidate_diagnostics.empty())
            return out;
        auto certificate = check_ssa_loop_algebraic(model, source, current);
        if (!certificate || certificate->checked != changed) {
            out.comparison.proof = detail::unsupported_ssa_comparison(
                "loop-algebraic structural certificate check failed");
            return out;
        }
        out.status = certified;
        out.certificate = std::move(certificate);
        out.candidate = std::move(current);
        return out;
    }

    // Check proof bounds before constructing any candidate.
    detail::SsaBvFunction before;
    try {
        before = detail::lower_ssa_bitvectors(source, false);
    } catch (const std::invalid_argument &error) {
        out.status = rejected;
        out.comparison.proof = detail::unsupported_ssa_comparison(std::string("source: ") + error.what());
        return out;
    }

    SsaProgram current = source;
    std::size_t removed = 0;
    bool changed = false;
    for (const auto &pass : passes) {
        PassResult step = pass == "rooted-dce" ? eliminate_dead_values(model, current)
                        : pass == "const-fold"  ? fold_constants(current)
                        : pass == "copy-prop"   ? propagate_copies(current)
                        : pass == "const-prop"  ? propagate_constants(current)
                        : pass == "algebraic"   ? simplify_algebra(current)
                                               : eliminate_common_expressions(current);
        if (!step.diagnostics.empty()) {
            out.status = rejected;
            out.comparison.candidate_diagnostics = std::move(step.diagnostics);
            return out;
        }
        out.steps.push_back({pass, step.changed});
        removed += step.removed;
        changed = changed || step.changed != 0;
        current = std::move(step.program);
    }

    if (!changed) {
        out.status = unchanged;
        return out;
    }
    out.status = rejected;
    out.comparison.candidate_diagnostics = verify_ssa_program(model, current);
    if (!out.comparison.candidate_diagnostics.empty())
        return out;
    detail::SsaBvFunction after;
    try {
        after = detail::lower_ssa_bitvectors(current, true);
    } catch (const std::invalid_argument &error) {
        out.comparison.proof =
            detail::unsupported_ssa_comparison(std::string("candidate: ") + error.what());
        return out;
    }
    out.comparison.proof = detail::compare_ssa_bitvectors(before, after);
    if (out.comparison.proof->verdict == "proved") {
        out.status = proved;
        out.removed = removed;
        out.candidate = std::move(current);
    }
    return out;
}

SsaRewriteResult rewrite_ssa_rooted_dce(const Model &model, const SsaProgram &source) {
    const std::array<std::string, 1> passes{"rooted-dce"};
    return rewrite_ssa_pipeline(model, source, passes);
}

} // namespace dynamo
