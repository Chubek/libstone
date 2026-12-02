#include <dynamo/ssa_compare.hpp>

#include "ssa_bitvectors.hpp"

#include <json/json.h>

#include <stdexcept>

namespace dynamo::adapter::detail {
ProofResult discharge_obligation(const std::string &contract_json);
}

namespace dynamo {
namespace {

std::string comparison_obligation(const detail::SsaBvFunction &source,
                                  const detail::SsaBvFunction &candidate) {
    // Both sides use the same positional symbols regardless of SSA names.
    std::string script = "(set-logic QF_BV)\n";
    for (std::size_t i = 0; i < source.parameter_widths.size(); ++i) {
        script += "(declare-const arg" + std::to_string(i) + " (_ BitVec " +
                  std::to_string(source.parameter_widths[i]) + "))\n";
    }
    script += "(assert (not (= " + source.result + " " + candidate.result + ")))\n(check-sat)\n";

    // This contract is constructed solely from the verified SSA lowering,
    // not from project-authored SMT or semantic declarations. Omit bounds to
    // use the proof adapter's fixed defaults.
    Json::Value obligation(Json::objectValue);
    obligation["protocol"] = "dynamo.obligation.v1";
    obligation["kind"] = "translation-validation";
    obligation["source"] = "source lowered from verified dynamo.ssa-program.v1 to bit vectors";
    obligation["candidate"] = "candidate lowered from verified dynamo.ssa-program.v1 to bit vectors";
    obligation["assumptions"] = Json::Value(Json::arrayValue);
    obligation["logic"] = "QF_BV";
    obligation["expect"] = "unsat";
    obligation["smt"] = script;
    return Json::writeString(Json::StreamWriterBuilder{}, obligation);
}

} // namespace

ProofResult detail::unsupported_ssa_comparison(std::string reason) {
    Json::Value detail(Json::objectValue);
    detail["reason"] = std::move(reason);
    return {"unknown", {}, Json::writeString(Json::StreamWriterBuilder{}, detail), {}};
}

ProofResult detail::compare_ssa_bitvectors(const SsaBvFunction &source, const SsaBvFunction &candidate) {
    if (source.parameter_widths != candidate.parameter_widths || source.result_width != candidate.result_width)
        return unsupported_ssa_comparison(
            "incompatible signatures: ordered parameter widths and return width must match");
    return adapter::detail::discharge_obligation(comparison_obligation(source, candidate));
}

SsaComparison compare_ssa_programs(const Model &model, const SsaProgram &source,
                                   const SsaProgram &candidate) {
    SsaComparison comparison{verify_ssa_program(model, source),
                             verify_ssa_program(model, candidate), std::nullopt};
    if (!comparison.source_diagnostics.empty() || !comparison.candidate_diagnostics.empty())
        return comparison;

    detail::SsaBvFunction src{}, dst{};
    const char *side = "source";
    try {
        src = detail::lower_ssa_bitvectors(source, false);
        side = "candidate";
        dst = detail::lower_ssa_bitvectors(candidate, true);
    } catch (const std::invalid_argument &error) {
        comparison.proof = detail::unsupported_ssa_comparison(std::string(side) + ": " + error.what());
        return comparison;
    }

    comparison.proof = detail::compare_ssa_bitvectors(src, dst);
    return comparison;
}

} // namespace dynamo
