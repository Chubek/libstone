#include <dynamo/ssa_rewrite.hpp>

#include "ssa_bitvectors.hpp"
#include "ssa_graph.hpp"

#include <libir/DataDependenceGraph.hpp>

#include <map>
#include <set>
#include <stdexcept>

namespace dynamo {
namespace {

namespace ir = firestone::ir;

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

} // namespace

SsaRewriteResult rewrite_ssa_rooted_dce(const Model &model, const SsaProgram &source) {
    using enum SsaRewriteStatus;
    SsaRewriteResult out;
    ir::SimpleSSAGraph graph;
    out.comparison.source_diagnostics = detail::verify_ssa_with_graph(model, source, graph);
    if (!out.comparison.source_diagnostics.empty())
        return out;

    // Check proof bounds before constructing the dependence graph.
    detail::SsaBvFunction before;
    try {
        before = detail::lower_ssa_bitvectors(source, false);
    } catch (const std::invalid_argument &error) {
        out.status = rejected;
        out.comparison.proof = detail::unsupported_ssa_comparison(std::string("source: ") + error.what());
        return out;
    }

    auto candidate = source;
    const auto removed = remove_dead_values(graph, candidate);
    if (removed == 0) {
        out.status = unchanged;
        return out;
    }
    out.status = rejected;
    out.comparison.candidate_diagnostics = verify_ssa_program(model, candidate);
    if (!out.comparison.candidate_diagnostics.empty())
        return out;
    const auto after = detail::lower_ssa_bitvectors(candidate, true);
    out.comparison.proof = detail::compare_ssa_bitvectors(before, after);
    if (out.comparison.proof->verdict == "proved") {
        out.status = proved;
        out.removed = removed;
        out.candidate = std::move(candidate);
    }
    return out;
}

} // namespace dynamo
