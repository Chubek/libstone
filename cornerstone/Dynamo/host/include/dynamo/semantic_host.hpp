#ifndef DYNAMO_SEMANTIC_HOST_A13_HPP
#define DYNAMO_SEMANTIC_HOST_A13_HPP

// ===========================================================================
// Dynamo canonical semantic model — HOST / DRIVER bridge (W1, "a13").
//
// This header is an ADDITIVE, header-only, standard-library-only layer that
// makes the FROZEN canonical C++ model reachable from the standalone `dynamo`
// driver CLI. It does NOT edit or shadow the frozen contract
// `dynamo::sem::SemanticModel` in <dynamo/semantic.hpp>, and it introduces NO
// competing opcode catalogue. Everything lives in namespace dynamo::sem::a13
// and is `inline`/ODR-safe when included together with the other facet headers.
//
// Responsibilities:
//   * parse a `dynamo.semantic-model/v1` document via SemanticModel::from_json;
//   * derive a deterministic, fixed-field-order JSON "semantic report"
//     (protocol dynamo.semantic-report/v1);
//   * gate structural/typed validity through A01's a01::validate_strict
//     (reuse, not reimplementation);
//   * emit every uint64_t content id (canonical_hash, per-op stable_id) as a
//     DECIMAL STRING so no id is ever truncated by a lossy JSON integer.
//
// Design rules honored: deterministic output (declaration order preserved for
// operations/traits; a FIXED Effect enumeration order for effects; canonical
// hash is order-independent by construction), malformed input -> std::runtime,
// no UB, additive only. `validation_ok` is a strictly structural/typed gate,
// NOT a universal-equivalence or proof claim.
// ===========================================================================

#include <dynamo/semantic.hpp>
#include <dynamo/semantic_ext.hpp>

#include <cstdint>
#include <fstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace dynamo {
namespace sem {
namespace a13 {

inline constexpr const char* kReportProtocol = "dynamo.semantic-report/v1";

// Build a deterministic JSON report string from a .sem.json document.
// Throws std::runtime_error on malformed input (bad JSON or wrong protocol).
inline std::string semantic_report(const std::string& sem_json) {
    SemanticModel model;
    try {
        model = SemanticModel::from_json(sem_json);
    } catch (const std::exception& ex) {
        // from_json / json::parse already throw std::runtime_error, but wrap so
        // the public contract is unconditional and carries context.
        throw std::runtime_error(std::string("malformed semantic model: ") + ex.what());
    }

    json::J root = json::J::O();
    root.obj.emplace_back("protocol", json::J::S(kReportProtocol));
    root.obj.emplace_back("name", json::J::S(model.name()));
    root.obj.emplace_back("version", json::J::S(model.version().to_string()));
    root.obj.emplace_back("op_count", json::J::I(static_cast<long long>(model.size())));
    // EntityId is uint64_t: emit as a decimal STRING, never a lossy JSON int.
    root.obj.emplace_back("canonical_hash",
                          json::J::S(std::to_string(model.canonical_hash())));
    root.obj.emplace_back("validation_ok",
                          json::J::B(a01::validate_strict(model).ok()));

    json::J ops = json::J::A();
    for (const OperationDecl& op : model.operations()) {
        json::J o = json::J::O();
        o.obj.emplace_back("name", json::J::S(op.name));
        o.obj.emplace_back("representation", json::J::S(op.representation));
        o.obj.emplace_back("operand_count",
                           json::J::I(static_cast<long long>(op.operands.size())));
        o.obj.emplace_back("result_count",
                           json::J::I(static_cast<long long>(op.results.size())));
        // Per-operation stable content id, again as a decimal STRING.
        o.obj.emplace_back("stable_id", json::J::S(std::to_string(op.id())));

        json::J traits = json::J::A();
        for (Trait t : op.traits)
            traits.arr.push_back(json::J::S(std::string(trait_name(t))));
        o.obj.emplace_back("traits", std::move(traits));

        // Fixed enumeration order keeps the output byte-identical across runs.
        json::J effects = json::J::A();
        for (Effect e : {Effect::Pure, Effect::ReadsMemory, Effect::WritesMemory,
                         Effect::MayTrap, Effect::MayDiverge, Effect::Observable,
                         Effect::External, Effect::Control, Effect::StateRead,
                         Effect::StateWrite})
            if (op.effects.has(e))
                effects.arr.push_back(json::J::S(std::string(effect_name(e))));
        o.obj.emplace_back("effects", std::move(effects));

        ops.arr.push_back(std::move(o));
    }
    root.obj.emplace_back("operations", std::move(ops));
    return json::write(root);
}

// Read a file and produce its semantic report. Unreadable file ->
// std::runtime_error (the standalone tool maps this to exit code 1).
inline std::string semantic_report_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in)
        throw std::runtime_error("cannot read file: " + path);
    std::string text;
    char buffer[4096];
    while (in.read(buffer, sizeof(buffer)) || in.gcount() != 0) {
        const auto count = static_cast<std::size_t>(in.gcount());
        if (count > json::kMaxDocumentBytes - text.size())
            throw std::runtime_error("JSON byte budget exhausted: " + path);
        text.append(buffer, count);
    }
    if (!in.eof() || in.bad())
        throw std::runtime_error("cannot read file: " + path);
    return semantic_report(text);
}

} // namespace a13
} // namespace sem
} // namespace dynamo

#endif // DYNAMO_SEMANTIC_HOST_A13_HPP
