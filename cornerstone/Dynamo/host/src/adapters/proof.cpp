// Proof facet adapter: binds to headstone/SMTLIB2 bounded solving to discharge
// equivalence / refinement / rewrite-correctness / safety obligations.
//
// Contract: a `dynamo.obligation.v1` document (see
// examples/02-graphical-ssa/contracts/obligation.schema.json). The adapter is
// deliberately thin: it extracts the obligation fields, runs the SMT-LIB2
// script through a real `smtlib2::Session`, and translates the bounded result
// into one of the four Archon verdicts.
//
// Truth rules (cornerstone/Dynamo/AGENTS.md §7, docs/06-verification.md §6.2):
//   - `unsat` (with `expect: unsat`, the negated-goal convention) => `proved`.
//   - `sat` under that convention => `disproved`, and the model is reported as
//     the counterexample.
//   - a timeout, an exhausted budget, or an unsupported logic/feature =>
//     `unknown`; it is NEVER promoted to `proved`.
//   - `trusted assumption` is reported only when the obligation actually
//     declares `assumptions` and the goal discharges conditional on them.
#include "adapter.hpp"
#include "contract_json.hpp"

#include <smtlib2/smtlib2.hpp>
#include <json/json.h>

// A06 corrected verdict truth table (instruction 73). Header-only, depends
// only on the frozen <dynamo/semantic.hpp>; introduces no new link dependency.
#include <dynamo/proof_engine.hpp>

#include <cctype>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dynamo::adapter {
namespace detail {

constexpr std::string_view kProtocol = "dynamo.obligation.v1";
constexpr std::string_view kEngine = "headstone/SMTLIB2";

// The bounded solver's documented defaults, kept as the adapter's own defaults
// when an obligation does not declare tighter bounds. `max_variables` bounds
// the referenced bit count for QF_BV; `max_work` is the structural budget.
constexpr std::size_t kDefaultMaxVariables = 65536;
constexpr std::size_t kDefaultMaxWork = 10000000;

// Strip a trailing `(exit)` so the session stays usable for a follow-up
// `(get-model)` after a sat result. The adapter owns the session lifecycle.
std::string strip_trailing_exit(std::string script)
{
    const auto trim_space = [](std::string &text) {
        while (!text.empty() &&
               std::isspace(static_cast<unsigned char>(text.back())))
            text.pop_back();
    };
    trim_space(script);
    constexpr std::string_view exit_command = "(exit)";
    if (script.size() >= exit_command.size() &&
        script.compare(script.size() - exit_command.size(), exit_command.size(),
                       exit_command) == 0) {
        script.resize(script.size() - exit_command.size());
        trim_space(script);
    }
    return script;
}

std::string reason_for(const smtlib2::Error &error)
{
    switch (error.category()) {
    case smtlib2::ErrorCategory::resource_limit:
        return "resource limit or budget exhausted";
    case smtlib2::ErrorCategory::unsupported:
        return "unsupported logic or feature";
    case smtlib2::ErrorCategory::lexical:
    case smtlib2::ErrorCategory::syntax:
        return "malformed SMT-LIB2 script";
    case smtlib2::ErrorCategory::semantic:
        return "SMT-LIB2 semantic error";
    case smtlib2::ErrorCategory::unspecified:
    default:
        return "solver error";
    }
}

std::optional<smtlib2::CheckResult>
last_check(const std::vector<smtlib2::Response> &responses)
{
    std::optional<smtlib2::CheckResult> result;
    for (const auto &response : responses) {
        if (response.kind == smtlib2::ResponseKind::check_result)
            result = std::get<smtlib2::CheckResult>(response.payload);
    }
    return result;
}

std::string capture_model(smtlib2::Session &session)
{
    try {
        std::string text;
        for (const auto &response : session.execute("(get-model)")) {
            if (response.kind == smtlib2::ResponseKind::model)
                text += response.text;
        }
        return text;
    } catch (...) {
        // A model is informative, never the verdict itself.
        return std::string{};
    }
}

std::string json(const Json::Value &value)
{
    Json::StreamWriterBuilder writer;
    return Json::writeString(writer, value);
}

ProofResult unknown_result(std::string reason, std::string error,
                           std::string discharge)
{
    Json::Value detail(Json::objectValue);
    detail["reason"] = std::move(reason);
    if (!error.empty())
        detail["error"] = std::move(error);
    return ProofResult{"unknown", std::move(discharge), json(detail),
                       std::string(kEngine)};
}

// Discharge one obligation through a real, bounded smtlib2::Session.
// Separated from run_proof so the adapter can be exercised without a Model.
ProofResult discharge_obligation(const std::string &contract_json)
{
    if (contract_json.empty())
        throw std::runtime_error("proof facet requires a contract "
                                 "(dynamo.obligation.v1), but none was provided");

    const auto obligation = read_contract_json(contract_json, "proof contract is not valid JSON: ");
    if (!obligation["protocol"].isString() || obligation["protocol"].asString() != kProtocol)
        throw std::runtime_error("proof contract must declare \"protocol\": \""
                                 + std::string(kProtocol) + "\"");

    const auto &script_text = obligation["smt"];
    if (!script_text.isString() || script_text.asString().empty())
        throw std::runtime_error("proof obligation requires a nonempty \"smt\" "
                                 "SMT-LIB2 script");
    const std::string smt = script_text.asString();
    if (smt.find('\0') != std::string::npos)
        throw std::runtime_error("proof obligation \"smt\" must not contain NUL");

    std::string expect = "unsat";
    if (obligation.isMember("expect"))
        expect = obligation["expect"].asString();
    if (expect != "unsat" && expect != "sat")
        throw std::runtime_error("proof obligation \"expect\" must be \"unsat\" "
                                 "or \"sat\"");

    std::vector<std::string> assumptions;
    if (obligation.isMember("assumptions")) {
        if (!obligation["assumptions"].isArray())
            throw std::runtime_error("proof obligation \"assumptions\" must be an array");
        if (obligation["assumptions"].size() > dynamo::detail::input_limit::nodes)
            throw std::runtime_error("proof obligation has too many assumptions [too-large]");
        for (const auto &entry : obligation["assumptions"]) {
            if (!entry.isString())
                throw std::runtime_error("proof obligation assumptions must be strings");
            assumptions.push_back(entry.asString());
        }
    }

    std::size_t max_variables = kDefaultMaxVariables;
    std::size_t max_work = kDefaultMaxWork;
    if (obligation.isMember("bounds")) {
        const auto &bounds = obligation["bounds"];
        if (!bounds.isObject())
            throw std::runtime_error("proof obligation \"bounds\" must be an object");
        if (bounds.isMember("max_variables"))
            max_variables = contract_number(bounds["max_variables"], contract_json,
                                            kDefaultMaxVariables, "proof obligation bounds.max_variables");
        if (bounds.isMember("max_work"))
            max_work = contract_number(bounds["max_work"], contract_json, kDefaultMaxWork,
                                       "proof obligation bounds.max_work");
    }

    std::string logic = "Bool";
    if (obligation.isMember("logic"))
        logic = obligation["logic"].asString();

    const std::string discharge =
        std::string(kEngine) + " bounded " + logic + " (produce-models, "
        "max_variables=" + std::to_string(max_variables) + ", max_work=" +
        std::to_string(max_work) + ")";

    // The negated-goal convention needs a model when a counterexample is
    // found. Mode:start options must precede set-logic, so inject first.
    std::string script = smt;
    if (script.find(":produce-models") == std::string::npos)
        script = "(set-option :produce-models true)\n" + script;
    script = strip_trailing_exit(std::move(script));

    smtlib2::SatLimits limits;
    limits.max_work = max_work;
    smtlib2::Session session(max_variables, limits,
                             smtlib2::LogicMode::compatibility,
                             smtlib2::SyntaxMode::compatible,
                             smtlib2::FileOutputPolicy::streams_only);

    std::optional<smtlib2::CheckResult> check;
    try {
        auto responses = session.execute(script);
        check = last_check(responses);
        if (!check) {
            responses = session.execute("(check-sat)");
            check = last_check(responses);
        }
    } catch (const smtlib2::Error &error) {
        return unknown_result(reason_for(error), error.what(), discharge);
    } catch (const std::exception &error) {
        return unknown_result("solver error", error.what(), discharge);
    }

    if (!check)
        return unknown_result("obligation produced no check-sat result",
                              std::string{}, discharge);

    if (*check == smtlib2::CheckResult::unknown)
        return unknown_result("solver returned unknown", std::string{}, discharge);

    // Route verdict classification through the SINGLE corrected truth table
    // (dynamo::sem::a06::classify_check). CRITICAL FIX (instruction 73): a
    // `sat` result under an `expect:sat` obligation is only a satisfiability
    // witness and must NEVER be reported as `proved`. A solver unknown/timeout
    // is handled above and stays `unknown`. The adapter keeps the four Archon
    // verdict strings of the existing JSON output contract.
    const std::string solver_result =
        (*check == smtlib2::CheckResult::unsat) ? "unsat" : "sat";
    const dynamo::sem::Verdict verdict = dynamo::sem::a06::classify_check(
        solver_result, expect, !assumptions.empty(), /*cert_status=*/"none");

    Json::Value detail(Json::objectValue);
    switch (verdict) {
    case dynamo::sem::Verdict::Proved:
        detail["reason"] = "negated goal unsatisfiable";
        return ProofResult{"proved", discharge, json(detail),
                           std::string(kEngine)};

    case dynamo::sem::Verdict::TrustedAssumption:
        detail["reason"] = "goal discharged under declared assumptions";
        {
            Json::Value list(Json::arrayValue);
            for (const auto &assumption : assumptions)
                list.append(assumption);
            detail["assumptions"] = std::move(list);
        }
        return ProofResult{"trusted assumption", discharge, json(detail),
                           std::string(kEngine)};

    case dynamo::sem::Verdict::Disproved:
        if (*check == smtlib2::CheckResult::sat) {
            const std::string model = capture_model(session);
            // Under expect:sat a `sat` is a witness, NOT a validity proof.
            detail["reason"] = (expect == "sat")
                                   ? "satisfiability witness (not a validity proof)"
                                   : "counterexample found";
            if (!model.empty())
                detail["model"] = model;
        } else {
            detail["reason"] = "goal unsatisfiable (no witness exists)";
        }
        return ProofResult{"disproved", discharge, json(detail),
                           std::string(kEngine)};

    default:
        // Unknown / Error / Conditional / Certified (the latter not reachable
        // here with cert_status="none") must NEVER be promoted to `proved`.
        detail["reason"] = "not discharged under corrected truth table";
        return ProofResult{"unknown", discharge, json(detail),
                           std::string(kEngine)};
    }
}

} // namespace detail

ProofResult run_proof(const FacetRun &run)
{
    return detail::discharge_obligation(run.contract_json);
}

} // namespace dynamo::adapter
