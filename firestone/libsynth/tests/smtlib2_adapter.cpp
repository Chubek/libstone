#include "common.hpp"
#include "SmtTypes.hpp"
#include "SmtLib2Solver.hpp"

#include <cstddef>
#include <functional>
#include <sstream>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace synth = libstone::firestone::synth;
namespace wire = libstone::firestone::synth::smt_wire;
namespace session = libstone::firestone::synth::smt_session;

namespace {

// A tiny caller-owned candidate: a name, caller-chosen dialect, raw SMT-LIB
// script and requested raw model names. LibSynth supplies no object language,
// semantics, evaluator, renderer or candidate identity here.
struct TinyCandidate {
    std::string name;
    std::string dialect;
    std::string script;
    std::vector<std::string> model_names;
};
struct CandidateHash {
    std::size_t operator()(const TinyCandidate& c) const noexcept {
        return std::hash<std::string>{}(c.name);
    }
};
struct CandidateEqual {
    bool operator()(const TinyCandidate& a, const TinyCandidate& b) const noexcept {
        return a.name == b.name;
    }
};
inline std::size_t candidate_cost(const TinyCandidate& c) noexcept {
    return c.script.size() + c.model_names.size();
}

// A fixed test clock avoids a hidden library clock. The budget is explicit and
// every transport call consumes a SolverCall tick under caller policy.
struct FrozenClock {
    synth::ClockPoint operator()() const noexcept { return synth::ClockPoint{}; }
};
using Meter = synth::Meter<FrozenClock>;

inline synth::Provenance make_provenance(const TinyCandidate& c, std::string request_id) {
    synth::Provenance p;
    p.format = "caller-wire";
    p.format_version = "1";
    p.logic = c.dialect;
    p.feature_set = "tiny-candidate";
    p.options = "caller-option=explicit";
    p.solver = "caller-chosen-in-process";
    p.request_id = std::move(request_id);
    p.bounds = "caller-bounds=explicit";
    return p;
}

// Caller-owned neutral rendering; it prints an abstract candidate description,
// never C++ and never a source-language program.
inline std::string describe(const TinyCandidate& c, const synth::SmtResponse& r) {
    const auto status = synth::status_name(r.status);
    std::string out = "candidate " + c.name + " dialect " + c.dialect + " wire ";
    out.append(status.data(), status.size());
    for (const auto& binding : r.model) {
        out += "; " + binding.name + "=" + binding.raw_value;
    }
    return out;
}
inline std::string raw_lookup(const synth::SmtResponse& r, std::string_view name) {
    for (const auto& binding : r.model)
        if (std::string_view(binding.name) == name) return binding.raw_value;
    return {};
}
inline bool accepts_complete_witness(const synth::SmtResponse& r) noexcept {
    return r.status == synth::SmtStatus::Sat && r.model_complete;
}

const std::string sat_script =
    "(set-logic QF_BV)\n"
    "(declare-fun flag () Bool)\n"
    "(declare-fun value () (_ BitVec 64))\n"
    "(assert flag)\n"
    "(assert (= value (_ bv7 64)))\n"
    "(check-sat)\n";
const std::string unknown_script =
    "(set-logic QF_LIA)\n"
    "(declare-const x Int)\n"
    "(declare-const y Int)\n"
    "(assert (> x 0))\n"
    "(assert (or (= x 1) (= y 2)))\n"
    "(check-sat)\n";

struct Query {
    std::string_view script;
    std::string_view names;
};

namespace checked_arithmetic {
#include "../../../headstone/SMTLIB2/tests/libsynth_queries.inc"
} // namespace checked_arithmetic

bool check_arithmetic_corpus() {
    using namespace checked_arithmetic;
    smtlib2::SatLimits budget;
    budget.max_work = 10'000'000;
    const session::SessionTransport transport{session::Limits{budget, 256, {}}};
    for (const Query* query : {&add, &square, &add_at_max, &guarded_ite,
                               &guarded_ground_square, &short_and, &short_or,
                               &signed_lt, &signed_le, &signed_le_equal}) {
        std::vector<std::string> names;
        std::istringstream input{std::string(query->names)};
        for (std::string name; input >> name;) names.push_back(name);
        if (names.empty()) return false;
        const auto reply = transport.execute(query->script, names, {});
        if (reply.status != synth::SmtStatus::Sat || !reply.model_complete
            || reply.model.size() != names.size()) return false;
        for (std::size_t i = 0; i < names.size(); ++i)
            if (reply.model[i].name != names[i] || reply.model[i].raw_value.empty())
                return false;
    }
    for (const Query* query : {&guarded_ite_safe, &guarded_ite_defined}) {
        const auto reply = transport.execute(query->script, {});
        if (reply.status != synth::SmtStatus::Unsat || reply.model_complete
            || !reply.model.empty()) return false;
    }
    budget.max_work = 1;
    const session::SessionTransport limited{session::Limits{budget, 256, {}}};
    const std::vector<std::string> names{"x0"};
    const auto reply = limited.execute(add_at_max.script, names, {});
    return reply.status == synth::SmtStatus::Unknown && !reply.model_complete
        && reply.model.empty();
}

} // namespace

int main() {
    if (!check_arithmetic_corpus()) return 100;
    static_assert(!std::is_default_constructible_v<session::Limits>);
    static_assert(!std::is_default_constructible_v<session::SessionTransport>);

    Meter meter(synth::Budget::bounded(32, 16, 4096, 64, 16), FrozenClock{});
    synth::CandidateSet<TinyCandidate, CandidateHash, CandidateEqual> seen{
        CandidateHash{}, CandidateEqual{}};
    auto consume_wire = [&meter]() { return meter.consume(synth::Tick::Work, 1); };
    auto consume_candidate = [&meter](const TinyCandidate& c) {
        return meter.consume(synth::Tick::Candidate, candidate_cost(c))
            && meter.consume(synth::Tick::SolverCall);
    };

    const TinyCandidate sat_candidate{"sat-model", "QF_BV", sat_script, {"flag", "value"}};
    const TinyCandidate unsat_candidate{
        "unsat", "QF_BV",
        "(set-logic QF_BV)\n(declare-fun x () (_ BitVec 8))\n"
        "(assert (distinct x x))\n(check-sat)\n", {}};
    const TinyCandidate unsupported_candidate{
        "unsupported", "BV", "(set-logic BV)\n(check-sat)\n", {}};
    const TinyCandidate missing_logic_candidate{
        "missing-logic", "QF_BV-expected",
        "(declare-fun p () Bool)\n(assert p)\n(check-sat)\n", {}};
    const TinyCandidate syntax_candidate{
        "syntax-error", "QF_BV-expected", "(check-sat", {}};
    const TinyCandidate no_check_candidate{
        "no-check", "QF_BV", "(set-logic QF_BV)\n", {}};
    const TinyCandidate missing_model_candidate{
        "missing-model", "QF_BV", sat_script, {"absent"}};
    const TinyCandidate unknown_candidate{
        "unknown", "QF_LIA", unknown_script, {"x"}};
    const TinyCandidate resource_candidate{
        "resource-limit", "QF_BV-expected", std::string(200, ' '), {}};
    const TinyCandidate quoted_candidate{
        "quoted-name", "QF_BV",
        "(set-logic QF_BV)\n(declare-fun |odd name| () Bool)\n"
        "(assert |odd name|)\n(check-sat)\n", {"odd name"}};
    const TinyCandidate invalid_name_candidate{
        "invalid-name", "QF_BV", sat_script, {"bad|name"}};
    const TinyCandidate duplicate_name_candidate{
        "duplicate-names", "QF_BV", sat_script, {"flag", "flag"}};
    const TinyCandidate models_disabled_candidate{
        "models-disabled", "QF_BV", "(set-option :produce-models false)\n" + sat_script,
        {"flag"}};

    for (const auto* c : {&sat_candidate, &unsat_candidate, &unsupported_candidate,
                          &missing_logic_candidate, &syntax_candidate, &no_check_candidate,
                          &missing_model_candidate, &unknown_candidate, &resource_candidate,
                          &quoted_candidate, &invalid_name_candidate,
                          &duplicate_name_candidate, &models_disabled_candidate}) {
        if (!seen.insert(*c)) return 1;
    }
    const TinyCandidate duplicate_identity{"sat-model", "another-dialect", "different", {}};
    if (seen.insert(duplicate_identity) || seen.size() != 13) return 2;

    // SmtTypes.hpp: honest raw wire classification, with no invented bindings.
    const auto wire_provenance = make_provenance(sat_candidate, "wire");
    if (!consume_wire()) return 3;
    const auto sat_wire = wire::classify("sat", "", wire_provenance);
    if (sat_wire.status != synth::SmtStatus::Sat || !sat_wire.model.empty()
        || sat_wire.model_complete || sat_wire.provenance.request_id != "wire"
        || sat_wire.provenance.options != "caller-option=explicit") return 4;
    if (!consume_wire()) return 5;
    const auto unsat_wire = wire::classify("unsat", "", wire_provenance);
    if (unsat_wire.status != synth::SmtStatus::Unsat || !unsat_wire.model.empty()) return 6;
    if (!consume_wire()) return 7;
    const auto unknown_wire = wire::classify("unknown", "timeout", wire_provenance);
    if (unknown_wire.status != synth::SmtStatus::Unknown
        || unknown_wire.reason_unknown != "timeout" || !unknown_wire.model.empty()) return 8;
    if (!consume_wire()) return 9;
    const auto unsupported_wire = wire::classify("unsupported", "", wire_provenance);
    if (unsupported_wire.status != synth::SmtStatus::Unsupported) return 10;
    if (!consume_wire()) return 11;
    const auto error_wire = wire::classify("(error \"oops\")", "", wire_provenance);
    if (error_wire.status != synth::SmtStatus::Error || !error_wire.model.empty()) return 12;
    if (!consume_wire()) return 13;
    const auto mixed_error = wire::classify("sat\n(error \"oops\")", "", wire_provenance);
    if (mixed_error.status != synth::SmtStatus::Error) return 14;
    if (!consume_wire()) return 15;
    const auto mixed_unsupported = wire::classify("sat\nunsupported", "", wire_provenance);
    if (mixed_unsupported.status != synth::SmtStatus::Unsupported) return 16;
    if (!consume_wire()) return 17;
    const auto diagnostic_error = wire::classify("sat", "(error \"diagnostic\")",
                                                 wire_provenance);
    if (diagnostic_error.status != synth::SmtStatus::Error) return 18;
    if (!consume_wire()) return 19;
    if (wire::classify("", "", wire_provenance).status != synth::SmtStatus::ParseError) return 20;
    if (!consume_wire()) return 21;
    if (wire::classify("satt", "", wire_provenance).status != synth::SmtStatus::ParseError)
        return 22;
    if (!consume_wire()) return 23;
    if (wire::classify("sat (", "", wire_provenance).status != synth::SmtStatus::ParseError)
        return 24;
    if (!consume_wire()) return 25;
    const auto raw_wire = wire::classify("sat\n((x true) (y (_ bv7 64)))", "", wire_provenance);
    if (raw_wire.status != synth::SmtStatus::Sat || raw_wire.model.size() != 2
        || raw_wire.model_complete || raw_wire.model[1].raw_value != "(_ bv7 64)") return 26;
    if (!consume_wire()) return 27;
    const auto unknown_model = wire::classify("unknown\n((x true))", "fallback",
                                              wire_provenance);
    if (unknown_model.status != synth::SmtStatus::Unknown || !unknown_model.model.empty()
        || unknown_model.model_complete || unknown_model.reason_unknown != "fallback") return 28;
    if (!consume_wire()) return 29;
    const auto reason_wire = wire::classify("unknown\n(:reason-unknown \"timeout\")", "",
                                            wire_provenance);
    if (reason_wire.status != synth::SmtStatus::Unknown
        || reason_wire.reason_unknown.find("timeout") == std::string::npos) return 30;
    if (!consume_wire()) return 31;
    if (wire::classify("success", "", wire_provenance).status != synth::SmtStatus::ParseError)
        return 32;

    // SmtTypes.hpp: lexical raw-pair reading only, no typed value decoding.
    if (!consume_wire()) return 33;
    const auto pairs = wire::parse_model(
        "((a true) (b (- 1)) (|c d| \"raw text\") (d #b01)) ; tail");
    if (pairs.size() != 4 || pairs[0].name != "a" || pairs[0].raw_value != "true"
        || pairs[1].raw_value != "(- 1)" || pairs[2].name != "c d"
        || pairs[2].raw_value != "\"raw text\"" || pairs[3].raw_value != "#b01") return 34;
    if (!consume_wire()) return 35;
    if (!wire::parse_model("(error \"x\")").empty()
        || !wire::parse_model("(define-fun x () Bool true)").empty()
        || !wire::parse_model("((a))").empty()) return 36;
    if (!consume_wire()) return 37;
    if (wire::parse_model("sat ((x true))").size() != 1) return 38;

    // SmtLib2Solver.hpp: explicitly bounded, explicitly constructed transport.
    const smtlib2::SatLimits sat{8192, 65536, 1000000, 64};
    const smtlib2::Limits reader{4096, 1000, 64, smtlib2::TextEncoding::preserve_bytes};
    session::Limits limits{sat, 256, reader};
    session::SessionTransport transport(limits);
    const auto options = session::SessionTransport::options();
    if (transport.limits().max_variables != 256
        || options.find("set-option :produce-models true") == std::string_view::npos
        || options.find("set-option :print-success false") == std::string_view::npos
        || options.find("LogicMode::require_explicit") == std::string_view::npos
        || options.find("SyntaxMode::compatible") == std::string_view::npos
        || options.find("FileOutputPolicy::streams_only") == std::string_view::npos) return 39;

    if (!consume_candidate(sat_candidate)) return 40;
    const auto sat_reply = transport.execute(sat_candidate.script, sat_candidate.model_names,
                                             make_provenance(sat_candidate, "sat-model"));
    if (sat_reply.status != synth::SmtStatus::Sat || !accepts_complete_witness(sat_reply)
        || sat_reply.model.size() != 2 || sat_reply.model[0].name != "flag"
        || sat_reply.model[0].raw_value != "true") return 41;
    const auto raw_value = raw_lookup(sat_reply, "value");
    if (raw_value.rfind("#b", 0) != 0 || raw_value.find('1') == std::string::npos) return 42;
    const auto description = describe(sat_candidate, sat_reply);
    if (description.find("candidate sat-model") == std::string::npos
        || description.find("flag=true") == std::string::npos
        || description.find("value=#b") == std::string::npos) return 43;
    if (sat_reply.provenance.request_id != "sat-model"
        || sat_reply.provenance.logic != "QF_BV"
        || sat_reply.provenance.solver != "caller-chosen-in-process"
        || sat_reply.provenance.options.find("caller-option=explicit") == std::string::npos
        || sat_reply.provenance.options.find("set-option :produce-models true") == std::string::npos
        || sat_reply.provenance.options.find("LogicMode::require_explicit") == std::string::npos
        || sat_reply.provenance.bounds.find("caller-bounds=explicit") == std::string::npos
        || sat_reply.provenance.bounds.find("max_variables=256") == std::string::npos
        || sat_reply.provenance.transport.empty()) return 44;
    if (!consume_wire()) return 45;
    if (wire::parse_model(sat_reply.regular).size() != 2) return 46;
    if (!consume_wire()) return 47;
    const auto reclassified = wire::classify(sat_reply.regular, "", wire_provenance);
    if (reclassified.status != synth::SmtStatus::Sat || reclassified.model.size() != 2
        || reclassified.model_complete) return 48;

    if (!consume_candidate(sat_candidate)) return 49;
    const auto status_only = transport.execute(sat_candidate.script,
                                               make_provenance(sat_candidate, "status-only"));
    if (status_only.status != synth::SmtStatus::Sat || status_only.model_complete
        || !status_only.model.empty()) return 50;
    if (!consume_candidate(unsat_candidate)) return 51;
    const auto unsat_reply = transport.execute(unsat_candidate.script,
                                               unsat_candidate.model_names,
                                               make_provenance(unsat_candidate, "unsat"));
    if (unsat_reply.status != synth::SmtStatus::Unsat || !unsat_reply.model.empty()) return 52;
    if (!consume_candidate(unsupported_candidate)) return 53;
    const auto unsupported_reply = transport.execute(unsupported_candidate.script,
        unsupported_candidate.model_names, make_provenance(unsupported_candidate, "unsupported"));
    if (unsupported_reply.status != synth::SmtStatus::Unsupported
        || !unsupported_reply.model.empty()) return 54;
    if (!consume_candidate(missing_logic_candidate)) return 55;
    const auto error_reply = transport.execute(missing_logic_candidate.script,
        missing_logic_candidate.model_names, make_provenance(missing_logic_candidate, "error"));
    if (error_reply.status != synth::SmtStatus::Error
        || error_reply.diagnostic.find("set-logic") == std::string::npos) return 56;
    if (!consume_candidate(syntax_candidate)) return 57;
    const auto syntax_reply = transport.execute(syntax_candidate.script,
        syntax_candidate.model_names, make_provenance(syntax_candidate, "syntax"));
    if (syntax_reply.status != synth::SmtStatus::ParseError) return 58;
    if (!consume_candidate(no_check_candidate)) return 59;
    const auto no_check_reply = transport.execute(no_check_candidate.script,
        no_check_candidate.model_names, make_provenance(no_check_candidate, "no-check"));
    if (no_check_reply.status != synth::SmtStatus::ParseError
        || no_check_reply.diagnostic.find("no check-sat result") == std::string::npos) return 60;
    if (!consume_candidate(missing_model_candidate)) return 61;
    const auto missing_model = transport.execute(missing_model_candidate.script,
        missing_model_candidate.model_names, make_provenance(missing_model_candidate, "missing"));
    if (missing_model.status == synth::SmtStatus::Sat
        || missing_model.status == synth::SmtStatus::Unsat || missing_model.model_complete
        || !missing_model.model.empty() || missing_model.diagnostic.empty()) return 62;

    const smtlib2::SatLimits tiny_sat{8192, 65536, 1, 64};
    session::SessionTransport tiny_transport(session::Limits{tiny_sat, 256, reader});
    if (!consume_candidate(unknown_candidate)) return 63;
    const auto unknown_reply = tiny_transport.execute(unknown_candidate.script,
        unknown_candidate.model_names, make_provenance(unknown_candidate, "unknown"));
    if (unknown_reply.status != synth::SmtStatus::Unknown || unknown_reply.model_complete
        || !unknown_reply.model.empty()
        || unknown_reply.regular.find("unknown") == std::string::npos
        || unknown_reply.regular.find("get-value") != std::string::npos) return 64;

    const smtlib2::Limits low_reader{128, 1000, 64, smtlib2::TextEncoding::preserve_bytes};
    session::SessionTransport limited_transport(session::Limits{sat, 256, low_reader});
    if (!consume_candidate(resource_candidate)) return 65;
    const auto resource_reply = limited_transport.execute(resource_candidate.script,
        resource_candidate.model_names, make_provenance(resource_candidate, "resource"));
    if (resource_reply.status != synth::SmtStatus::Unknown
        || resource_reply.reason_unknown.find("resource-limit") == std::string::npos
        || resource_reply.model_complete || !resource_reply.model.empty()) return 66;

    if (!consume_candidate(quoted_candidate)) return 67;
    const auto quoted_reply = transport.execute(quoted_candidate.script,
        quoted_candidate.model_names, make_provenance(quoted_candidate, "quoted"));
    if (quoted_reply.status != synth::SmtStatus::Sat || !quoted_reply.model_complete
        || quoted_reply.model.size() != 1 || quoted_reply.model[0].name != "odd name"
        || quoted_reply.model[0].raw_value != "true") return 68;
    if (!consume_candidate(invalid_name_candidate)) return 69;
    const auto invalid_name = transport.execute(invalid_name_candidate.script,
        invalid_name_candidate.model_names, make_provenance(invalid_name_candidate, "invalid"));
    if (invalid_name.status != synth::SmtStatus::Error || invalid_name.model_complete
        || !invalid_name.model.empty()) return 70;
    if (!consume_candidate(duplicate_name_candidate)) return 71;
    const auto duplicate_names = transport.execute(duplicate_name_candidate.script,
        duplicate_name_candidate.model_names,
        make_provenance(duplicate_name_candidate, "duplicate"));
    if (duplicate_names.status != synth::SmtStatus::Error || !duplicate_names.model.empty())
        return 72;
    if (!consume_candidate(models_disabled_candidate)) return 73;
    const auto disabled_models = transport.execute(models_disabled_candidate.script,
        models_disabled_candidate.model_names,
        make_provenance(models_disabled_candidate, "disabled"));
    if (disabled_models.status == synth::SmtStatus::Sat || disabled_models.model_complete
        || !disabled_models.model.empty()) return 74;

    if (meter.status() == synth::SearchStatus::Limit
        || meter.trace().solver_calls == 0
        || meter.trace().solver_calls > meter.budget().max_solver_calls
        || meter.trace().candidates > meter.budget().max_candidates
        || meter.trace().work > meter.budget().max_work) return 75;
    return 0;
}
