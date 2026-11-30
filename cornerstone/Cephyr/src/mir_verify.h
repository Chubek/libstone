#ifndef CEPHYR_MIR_VERIFY_H
#define CEPHYR_MIR_VERIFY_H

#include <Backend.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Check bounded Archon MIR v1 text and the native LP64 IR invariants without
 * selecting instructions, allocating registers, or emitting code. */
ArchonBackendStatus cephyr_verify_mir(const char *text, size_t size,
                                      ArchonBackendDiagnostic *diagnostic);
/* Calls the visitor only on verified input. Spans are [start, end), in
 * function/block/instruction order. All pointers expire at return. */
typedef void (*CephyrMIRVisitor)(void *, const ArchonMIRModule *, const size_t *, const size_t *);
ArchonBackendStatus cephyr_visit_mir(const char *, size_t, CephyrMIRVisitor, void *,
                                    ArchonBackendDiagnostic *);

/* Structural verification contracts.
 *
 * These identifiers are part of the public diagnostic contract: a code keeps
 * its meaning forever and is never reused. Every rejection names exactly one
 * contract, so a consumer can branch on the code instead of the message text.
 *
 * The contracts are:
 *   BLOCK_SHAPE        a block has exactly one region and exactly one
 *                      terminator, both owned by that block;
 *   TERMINATOR_ARITY   terminator data-input arity matches its opcode
 *                      (br = 0, cbr = 1, ret <= 1, trap = 0);
 *   BLOCK_PARAMETERS   the block parameter count equals the length of its
 *                      parameters range, and every entry is a distinct
 *                      parameter node of that block;
 *   EFFECT_CHAIN       ordered operations form one effect chain from the
 *                      region through every ordered operation to the
 *                      terminator, and pure operations carry no effect edge;
 *   SUCCESSOR_ARITY    a successor's argument count equals the destination
 *                      block's parameter count.
 *
 * The wire model (ArchonMIRModule) has no region nodes and no explicit effect
 * edges: block ownership and the effect chain are implicit in instruction
 * order. cephyr_mir_check_contracts therefore enforces BLOCK_SHAPE (one
 * known terminator per block), TERMINATOR_ARITY, BLOCK_PARAMETERS and
 * SUCCESSOR_ARITY, and reports EFFECT_CHAIN as satisfied by construction.
 * The C++ graph entry point below enforces all five contracts. */
typedef enum {
    CEPHYR_MIR_CONTRACT_OK = 0,
    CEPHYR_MIR_CONTRACT_BLOCK_SHAPE = 1,
    CEPHYR_MIR_CONTRACT_TERMINATOR_ARITY = 2,
    CEPHYR_MIR_CONTRACT_BLOCK_PARAMETERS = 3,
    CEPHYR_MIR_CONTRACT_EFFECT_CHAIN = 4,
    CEPHYR_MIR_CONTRACT_SUCCESSOR_ARITY = 5
} CephyrMIRContract;

/* Stable dotted name, for example "mir.contract.terminator-arity". Never
 * returns NULL; an unknown value yields "mir.contract.unknown". */
const char *cephyr_mir_contract_name(CephyrMIRContract contract);

/* Check the structural contracts of one parsed module. Additive: it does not
 * replace cephyr_verify_mir, and the existing entry points keep their
 * behaviour. On rejection the diagnostic message begins with the contract
 * name and *violated names the contract that failed; on acceptance *violated
 * is CEPHYR_MIR_CONTRACT_OK. Either out pointer may be NULL. */
ArchonBackendStatus cephyr_mir_check_contracts(const ArchonMIRModule *module,
    CephyrMIRContract *violated, ArchonBackendDiagnostic *diagnostic);

#ifdef __cplusplus
}
#endif

/* Graph-level contract verification for the Sea-of-Nodes model.
 *
 * Available only where the generated CephyrMIRModel.hpp is on the include
 * path; the C ABI above is unaffected. Unlike schedule(), which reports only
 * that a graph is unusable, this reports which contract failed and where. */
#if defined(__cplusplus) && defined(__has_include)
#if __has_include("CephyrMIRModel.hpp")
#include "CephyrMIRModel.hpp"

#include <cstddef>
#include <limits>
#include <span>
#include <vector>

namespace cephyr::mir {

struct ContractDiagnostic {
    CephyrMIRContract contract = CEPHYR_MIR_CONTRACT_OK;
    std::size_t block = std::numeric_limits<std::size_t>::max();
    std::size_t node = std::numeric_limits<std::size_t>::max();
    const char *message = "";
};

namespace contract_detail {

inline bool fail(ContractDiagnostic *out, CephyrMIRContract contract,
                 std::size_t block, std::size_t node, const char *message)
{
    if (out)
        *out = ContractDiagnostic{contract, block, node, message};
    return false;
}

// Terminator data-input arity from the opcode descriptor: br = 0, cbr = 1,
// ret <= 1, trap = 0. accepts_inputs() already encodes exactly that.
inline bool terminator_arity(const OpcodeInfo &info, std::size_t data)
{
    return info.is_terminator() && info.accepts_inputs(data);
}

} // namespace contract_detail

inline bool verify_contracts(const Graph &graph, ContractDiagnostic *out = nullptr)
{
    using namespace contract_detail;
    const auto &nodes = graph.nodes;
    const auto &blocks = graph.blocks;
    const auto node_count = nodes.size();
    const auto block_count = blocks.size();
    const auto none = std::numeric_limits<std::size_t>::max();

    if (out)
        *out = ContractDiagnostic{};
    if (block_count == 0 || block_count >= no_block || node_count >= no_node ||
        graph.start >= node_count || nodes[graph.start].kind != NodeKind::start)
        return fail(out, CEPHYR_MIR_CONTRACT_BLOCK_SHAPE, none, none,
                    "graph has no entry block or no start node");

    // BLOCK_SHAPE: exactly one region and one terminator per block, and no
    // region or terminator node that no block claims.
    std::vector<unsigned char> claimed(node_count, 0);
    for (std::size_t b = 0; b < block_count; ++b) {
        const auto &block = blocks[b];
        if (block.region >= node_count || block.terminator >= node_count ||
            nodes[block.region].kind != NodeKind::region ||
            nodes[block.terminator].kind != NodeKind::terminator ||
            nodes[block.region].block != b || nodes[block.terminator].block != b ||
            block.region == block.terminator ||
            claimed[block.region] || claimed[block.terminator])
            return fail(out, CEPHYR_MIR_CONTRACT_BLOCK_SHAPE, b, none,
                        "block does not own exactly one region and one terminator");
        claimed[block.region] = claimed[block.terminator] = 1;
    }
    for (std::size_t id = 0; id < node_count; ++id)
        if ((nodes[id].kind == NodeKind::region || nodes[id].kind == NodeKind::terminator) &&
            !claimed[id])
            return fail(out, CEPHYR_MIR_CONTRACT_BLOCK_SHAPE, none, id,
                        "region or terminator node is not claimed by a block");

    // BLOCK_PARAMETERS: the range length is the parameter count, every entry
    // is a distinct parameter node of the block, and entry has none.
    std::vector<unsigned char> parameter_seen(node_count, 0);
    for (std::size_t b = 0; b < block_count; ++b) {
        const auto params = graph.input_slice(blocks[b].parameters);
        if (!params)
            return fail(out, CEPHYR_MIR_CONTRACT_BLOCK_PARAMETERS, b, none,
                        "block parameters range is outside the input table");
        if (!b && !params->empty())
            return fail(out, CEPHYR_MIR_CONTRACT_BLOCK_PARAMETERS, b, none,
                        "entry block has block parameters");
        for (const auto &param : *params) {
            if (param.kind != EdgeKind::data || param.source >= node_count ||
                nodes[param.source].kind != NodeKind::parameter ||
                nodes[param.source].block != b || parameter_seen[param.source])
                return fail(out, CEPHYR_MIR_CONTRACT_BLOCK_PARAMETERS, b, param.source,
                            "block parameter is not a distinct parameter node of the block");
            parameter_seen[param.source] = 1;
        }
    }
    for (std::size_t id = 0; id < node_count; ++id)
        if (nodes[id].kind == NodeKind::parameter && nodes[id].block != no_block &&
            !parameter_seen[id])
            return fail(out, CEPHYR_MIR_CONTRACT_BLOCK_PARAMETERS, nodes[id].block, id,
                        "block parameter node is missing from the parameters range");

    // TERMINATOR_ARITY and EFFECT_CHAIN, per block, in graph order.
    for (std::size_t b = 0; b < block_count; ++b) {
        const auto term = blocks[b].terminator;
        const auto region = blocks[b].region;
        const auto info = opcode_info(nodes[term].opcode);
        const auto term_inputs = graph.input_slice(nodes[term].inputs);
        if (!info || !info->is_terminator())
            return fail(out, CEPHYR_MIR_CONTRACT_TERMINATOR_ARITY, b, term,
                        "terminator has no terminator opcode");
        if (!term_inputs)
            return fail(out, CEPHYR_MIR_CONTRACT_TERMINATOR_ARITY, b, term,
                        "terminator input range is outside the input table");
        std::size_t data = 0;
        for (const auto &input : *term_inputs)
            data += input.kind == EdgeKind::data ? 1u : 0u;
        if (!terminator_arity(*info, data))
            return fail(out, CEPHYR_MIR_CONTRACT_TERMINATOR_ARITY, b, term,
                        "terminator data-input arity does not match its opcode");

        NodeId expected_effect = region;
        for (std::size_t id = 0; id < node_count; ++id) {
            const auto &node = nodes[id];
            if (node.block != b || node.kind != NodeKind::operation)
                continue;
            const auto op_info = opcode_info(node.opcode);
            if (!op_info)
                return fail(out, CEPHYR_MIR_CONTRACT_EFFECT_CHAIN, b, id,
                            "operation has no opcode descriptor");
            const auto inputs = graph.input_slice(node.inputs);
            if (!inputs)
                return fail(out, CEPHYR_MIR_CONTRACT_EFFECT_CHAIN, b, id,
                            "operation input range is outside the input table");
            std::size_t effects = 0;
            NodeId source = no_node;
            for (const auto &input : *inputs)
                if (input.kind == EdgeKind::effect) {
                    ++effects;
                    source = input.source;
                }
            if (!op_info->is_ordered()) {
                if (effects)
                    return fail(out, CEPHYR_MIR_CONTRACT_EFFECT_CHAIN, b, id,
                                "pure operation carries an effect edge");
                continue;
            }
            if (effects != 1 || source != expected_effect)
                return fail(out, CEPHYR_MIR_CONTRACT_EFFECT_CHAIN, b, id,
                            "ordered operation is not the next link of the block effect chain");
            expected_effect = id;
        }
        std::size_t effects = 0;
        NodeId source = no_node;
        for (const auto &input : *term_inputs)
            if (input.kind == EdgeKind::effect) {
                ++effects;
                source = input.source;
            }
        if (effects != 1 || source != expected_effect)
            return fail(out, CEPHYR_MIR_CONTRACT_EFFECT_CHAIN, b, term,
                        "terminator does not close the block effect chain");
    }

    // SUCCESSOR_ARITY: arguments match the destination parameter count.
    for (const auto &edge : graph.successors) {
        if (edge.terminator >= node_count || edge.target == 0 || edge.target >= block_count)
            return fail(out, CEPHYR_MIR_CONTRACT_SUCCESSOR_ARITY, edge.target == no_block
                            ? none : static_cast<std::size_t>(edge.target),
                        edge.terminator, "successor does not leave a known terminator");
        const auto args = graph.input_slice(edge.arguments);
        const auto params = graph.input_slice(blocks[edge.target].parameters);
        if (!args || !params)
            return fail(out, CEPHYR_MIR_CONTRACT_SUCCESSOR_ARITY, edge.target,
                        edge.terminator, "successor argument range is outside the input table");
        if (args->size() != params->size())
            return fail(out, CEPHYR_MIR_CONTRACT_SUCCESSOR_ARITY, edge.target,
                        edge.terminator,
                        "successor argument count does not match the destination block");
        for (std::size_t i = 0; i < args->size(); ++i)
            if ((*args)[i].kind != EdgeKind::data)
                return fail(out, CEPHYR_MIR_CONTRACT_SUCCESSOR_ARITY, edge.target,
                            edge.terminator, "successor argument is not a data edge");
    }
    return true;
}

} // namespace cephyr::mir
#endif
#endif

#endif
