// Proof facet adapter test (Worker C, Phase 4).
//
// Exercises dynamo::adapter::run_proof against a real headstone/SMTLIB2
// session through a linear control plane, without needing the graphical
// example (whose control-plane normalisation is still being generalised).
// The four Archon verdicts are each driven by an inline `dynamo.obligation.v1`
// contract; the invariants under test are:
//
//   - negated goal `unsat` (expect:unsat)  -> proved
//   - negated goal `sat`   (expect:unsat)  -> disproved, with a counterexample
//   - `unsat` under declared assumptions   -> trusted assumption
//   - unsupported logic/feature            -> unknown, never proved
//   - a `sat` witness (expect:sat)         -> NEVER proved (instruction 73)
//
// The adapter is a thin binding: it must not upgrade an unknown/unsupported
// result to `proved`, must not report `trusted assumption` unless the
// obligation actually declares assumptions (AGENTS.md §7, docs/06 §6.2), and
// must NOT treat a successful `expect:sat` satisfiability witness as a proof of
// validity. The verdict classification is routed through the single corrected
// truth table in <dynamo/proof_engine.hpp> (a06::classify_check).
#include "../src/adapters/adapter.hpp"

#include <dynamo/facet.hpp>
#include <dynamo/ldynamo.hpp>

#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

void check(bool condition, const char *description) {
    if (!condition)
        throw std::runtime_error(description);
}

dynamo::Model build_model() {
    // A minimal linear control plane is enough: the proof adapter only reads
    // run.contract_json, but a real Model + FacetDescriptor keep the call on
    // the public run_facet path that main.cpp exercises.
    dynamo::Project project{
        "proof", "linear",
        {"control.lua", R"lua(
            return { name = "proof", kind = "linear", operations = {
                { name = "const", operands = { "dst", "imm" }, result = "Value" },
            }}
        )lua"},
        {{"proof", {"proof.lua", R"lua(
            {!origin#proof:(proof)}
            return { facet = "proof", name = "equality", ir = "proof", form = "linear",
                     obligation = "equivalence", script = "contracts/proof.smt2",
                     on_timeout = "unknown" }
        )lua"}}},
    };
    return dynamo::build(project);
}

dynamo::ProofResult run(const dynamo::Model &model,
                        const dynamo::FacetDescriptor &facet,
                        const std::string &obligation) {
    return dynamo::adapter::run_proof({model, facet, obligation});
}

void expect_verdict(const dynamo::ProofResult &result,
                    std::string_view verdict) {
    check(result.verdict == verdict, "unexpected verdict");
    check(result.engine == "headstone/SMTLIB2", "unexpected engine");
    check(!result.discharge.empty(), "missing discharge description");
    check(!result.detail.empty(), "missing detail");
}

void run() {
    const auto model = build_model();
    const auto *facet = model.find_facet("proof", "equality");
    check(facet != nullptr, "missing proof facet descriptor");

    // proved: bvadd x 0 == x  (negated goal -> unsat)
    {
        auto result = run(model, *facet, R"JSON({
            "protocol": "dynamo.obligation.v1",
            "id": "add-zero-identity",
            "kind": "equivalence",
            "logic": "QF_BV",
            "expect": "unsat",
            "smt": "(set-logic QF_BV)\n(declare-const x (_ BitVec 64))\n(assert (not (= (bvadd x (_ bv0 64)) x)))\n(check-sat)\n",
            "assumptions": []
        })JSON");
        expect_verdict(result, "proved");
    }

    // disproved: claim x == y always  (negated goal -> sat, counterexample)
    {
        auto result = run(model, *facet, R"JSON({
            "protocol": "dynamo.obligation.v1",
            "id": "x-equals-y",
            "kind": "equivalence",
            "logic": "QF_BV",
            "expect": "unsat",
            "smt": "(set-logic QF_BV)\n(declare-const x (_ BitVec 8))\n(declare-const y (_ BitVec 8))\n(assert (not (= x y)))\n(check-sat)\n",
            "assumptions": []
        })JSON");
        expect_verdict(result, "disproved");
        check(result.detail.find("counterexample") != std::string::npos,
              "disproved result should report a counterexample");
    }

    // trusted assumption: x >= 1 => x != 0 (declared assumption, goal unsat)
    {
        auto result = run(model, *facet, R"JSON({
            "protocol": "dynamo.obligation.v1",
            "id": "nonzero-under-bound",
            "kind": "safety",
            "logic": "QF_BV",
            "expect": "unsat",
            "smt": "(set-logic QF_BV)\n(declare-const x (_ BitVec 8))\n(assert (bvuge x (_ bv1 8)))\n(assert (= x (_ bv0 8)))\n(check-sat)\n",
            "assumptions": ["x >= 1 (declared, undischarged)"]
        })JSON");
        expect_verdict(result, "trusted assumption");
    }

    // REGRESSION (instruction 73): a SUCCESSFUL `expect:sat` obligation (the
    // asserted goal is satisfiable, solver returns sat) is only a witness, NOT
    // a proof of validity. It must NEVER be reported as `proved`. Before the
    // fix, the old `goal_holds` logic promoted sat+expect:sat to proved.
    {
        auto result = run(model, *facet, R"JSON({
            "protocol": "dynamo.obligation.v1",
            "id": "sat-witness-not-proof",
            "kind": "equivalence",
            "logic": "QF_BV",
            "expect": "sat",
            "smt": "(set-logic QF_BV)\n(declare-const x (_ BitVec 8))\n(declare-const y (_ BitVec 8))\n(assert (not (= x y)))\n(check-sat)\n",
            "assumptions": []
        })JSON");
        check(result.verdict != "proved",
              "sat under expect:sat must NEVER be reported as proved");
        check(result.verdict != "trusted assumption",
              "sat under expect:sat must not be trusted assumption");
        check(result.verdict == "disproved",
              "sat under expect:sat is a witness, classified disproved");
        check(result.detail.find("witness") != std::string::npos,
              "expect:sat witness result should explain it is not a proof");
    }

    // unknown: an unsupported logic must never be promoted to proved.
    {
        auto result = run(model, *facet, R"JSON({
            "protocol": "dynamo.obligation.v1",
            "id": "arrays",
            "kind": "equivalence",
            "logic": "QF_AX",
            "expect": "unsat",
            "smt": "(set-logic QF_AX)\n(check-sat)\n",
            "assumptions": []
        })JSON");
        expect_verdict(result, "unknown");
        check(result.verdict != "proved", "unsupported logic must not be proved");
    }

    // A malformed contract is an environment error, not a verdict.
    {
        bool threw = false;
        try {
            (void)run(model, *facet, R"JSON({"protocol": "dynamo.facts.v1"})JSON");
        } catch (const std::runtime_error &) {
            threw = true;
        }
        check(threw, "wrong protocol must be rejected");
    }
}

} // namespace

int main() {
    try {
        run();
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
