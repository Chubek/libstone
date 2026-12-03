// A02 standalone test — depends only on <dynamo/semantic.hpp> + <dynamo/ccamr_profile.hpp>.
// Build (single line):
//   cd $DYN && g++ -std=c++20 -O1 -Wall -Wextra -I host/include host/tests/ccamr_profile_test.cpp -o /tmp/a02_test && /tmp/a02_test
#include <dynamo/ccamr_profile.hpp>
#include <dynamo/semantic.hpp>

#include <cstdint>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using dynamo::sem::Budget;
using dynamo::sem::EvalResult;
using dynamo::sem::Op;
using dynamo::sem::Value;
using dynamo::sem::expr_to_sexp;
using dynamo::sem::mask_of;
using dynamo::sem::a02::CallbackResult;
using dynamo::sem::a02::IngestResult;
using dynamo::sem::a02::ProfileStatus;
using dynamo::sem::a02::capability_allowed;
using dynamo::sem::a02::eval_callback;
using dynamo::sem::a02::ingest;
using dynamo::sem::a02::to_string;

namespace {

int passed = 0;
void check(bool cond, const std::string& msg) {
    if (!cond) throw std::runtime_error("CHECK FAILED: " + msg);
    ++passed;
}

// A valid supported profile with two pure operations.
constexpr std::string_view kValidProfile = R"SEXP(
(dynamo-profile
  (name wave)
  (operation wadd
    (operands (a int:32) (b int:32))
    (results (r int:32))
    (traits Pure Commutative)
    (effects Pure)
    (semantics (Add 32 (Var 32 "a") (Var 32 "b"))))
  (operation wneg
    (operands (x int:32))
    (results (r int:32))
    (traits Pure)
    (effects Pure)
    (representation wave)
    (semantics (Neg 32 (Var 32 "x")))))
)SEXP";

// An exotic/unsupported profile: an unknown clause, an unknown trait, and an
// unknown op tag in the semantics (which sexp_to_expr would silently coerce to
// Op::Undef if not caught explicitly).
constexpr std::string_view kExoticProfile = R"SEXP(
(dynamo-profile
  (name exotic)
  (macro (name fuse))
  (operation wfoo
    (operands (a int:32))
    (results (r int:32))
    (traits Telepathic)
    (effects Pure)
    (semantics (Frobnicate 32 (Var 32 "a")))))
)SEXP";

void test_valid_ingest() {
    Budget generous; // max_steps=1e6, max_candidates=1e5, max_nodes=1e5, max_depth=32
    IngestResult a = ingest(kValidProfile, generous);
    check(a.status == ProfileStatus::Ok,
          "valid profile status is Ok (got " + std::string(to_string(a.status)) +
              ": " + a.detail + ")");
    check(a.model.size() == 2, "model has exactly two operations");
    check(a.model.find("wadd") != nullptr, "model has wadd");
    check(a.model.find("wneg") != nullptr, "model has wneg");
    check(a.model.find("wadd")->semantics.op == Op::Add,
          "wadd semantics root is Add");
    check(expr_to_sexp(a.model.find("wadd")->semantics) ==
              "(Add 32 (Var 32 \"a\") (Var 32 \"b\"))",
          "wadd semantics canonical sexp round-trip");
    check(expr_to_sexp(a.model.find("wneg")->semantics) ==
              "(Neg 32 (Var 32 \"x\"))",
          "wneg semantics canonical sexp round-trip");
    check(a.model.find("wneg")->representation == "wave",
          "wneg representation tag preserved");
    check(a.model.validate().ok(), "ingested model passes canonical validate()");

    // Determinism: identical input twice -> identical to_json / canonical_hash.
    IngestResult b = ingest(kValidProfile, generous);
    check(b.status == ProfileStatus::Ok, "second ingest is Ok");
    check(a.model.to_json() == b.model.to_json(),
          "ingest is deterministic: identical to_json()");
    check(a.model.canonical_hash() == b.model.canonical_hash(),
          "ingest is deterministic: identical canonical_hash()");
    // JSON round-trips through the canonical model parser.
    auto rt = dynamo::sem::SemanticModel::from_json(a.model.to_json());
    check(rt.to_json() == a.model.to_json(), "to_json/from_json round-trip stable");
    std::cout << "[PASS] valid ingest: 2 ops, deterministic, canonical round-trip\n";
}

void test_unsupported_explicit() {
    Budget generous;
    IngestResult r = ingest(kExoticProfile, generous);
    check(r.status == ProfileStatus::Unsupported,
          "exotic profile status is Unsupported (got " +
              std::string(to_string(r.status)) + ")");
    check(!r.rejected.empty(), "rejected list is non-empty (explicit, not approximated)");
    check(r.model.size() == 0,
          "no partial/approximated model is returned on Unsupported");

    bool has_clause = false, has_trait = false, has_op = false;
    for (const auto& s : r.rejected) {
        if (s.find("macro") != std::string::npos) has_clause = true;
        if (s.find("Telepathic") != std::string::npos) has_trait = true;
        if (s.find("Frobnicate") != std::string::npos) has_op = true;
    }
    check(has_clause, "exotic clause 'macro' named in rejected");
    check(has_trait, "unknown trait 'Telepathic' named in rejected");
    check(has_op, "unknown semantics op 'Frobnicate' named in rejected (no silent Undef)");
    std::cout << "[PASS] unsupported/exotic: status=Unsupported, rejected=[";
    for (std::size_t i = 0; i < r.rejected.size(); ++i)
        std::cout << (i ? "; " : "") << r.rejected[i];
    std::cout << "]\n";
}

void test_capability_whitelist() {
    // whitelist allows pure ops
    check(capability_allowed(Op::Add), "Add allowed");
    check(capability_allowed(Op::Mul), "Mul allowed");
    check(capability_allowed(Op::Var), "Var allowed");
    check(capability_allowed(Op::Select), "Select allowed");
    check(capability_allowed(Op::Zext), "Zext allowed");
    // whitelist denies forbidden ops
    check(!capability_allowed(Op::Trap), "Trap denied");
    check(!capability_allowed(Op::Call), "Call (external) denied");
    check(!capability_allowed(Op::Load), "Load denied");
    check(!capability_allowed(Op::Store), "Store denied");
    check(!capability_allowed(Op::StateRead), "StateRead denied");
    check(!capability_allowed(Op::StateWrite), "StateWrite denied");
    check(!capability_allowed(Op::Seq), "Seq denied");
    check(!capability_allowed(Op::Parallel), "Parallel denied");
    check(!capability_allowed(Op::Undef), "Undef denied");
    check(!capability_allowed(Op::Poison), "Poison denied");
    check(!capability_allowed(Op::Freeze), "Freeze denied");

    Budget generous;
    std::map<std::string, Value> env{{"a", Value{5, 32}}, {"b", Value{7, 32}}};
    // Forbidden op nested inside an otherwise-allowed tree -> CapabilityDenied.
    CallbackResult c = eval_callback(
        "(Add 32 (Var 32 \"a\") (Load 32 (Var 32 \"b\")))", env, generous);
    check(c.status == ProfileStatus::CapabilityDenied,
          "eval_callback with Load -> CapabilityDenied (got " +
              std::string(to_string(c.status)) + ")");
    check(!c.value.defined, "CapabilityDenied returns no value");
    // A bare forbidden op also denied.
    check(eval_callback("(Trap 0)", env, generous).status ==
              ProfileStatus::CapabilityDenied,
          "eval_callback with Trap -> CapabilityDenied");
    std::cout << "[PASS] capability whitelist: pure ops allowed; Trap/Call/Load/... denied; "
                 "eval_callback -> CapabilityDenied\n";
}

// ingest is FAITHFUL (stores known canonical ops, including effectful ones),
// while eval_callback GATES execution behind the pure-op whitelist. A known-but-
// forbidden op (Load) is stored verbatim, not approximated, but cannot execute.
void test_faithful_ingest_gated_eval() {
    constexpr std::string_view profile = R"SEXP(
(dynamo-profile
  (name mem)
  (operation ldi
    (operands (p int:64))
    (results (r int:32))
    (traits Pure)
    (effects ReadsMemory)
    (semantics (Load 32 (Var 64 "p")))))
)SEXP";
    Budget generous;
    IngestResult in = ingest(profile, generous);
    check(in.status == ProfileStatus::Ok,
          "ingest of known-but-forbidden Load semantics is faithful (Ok)");
    check(in.model.size() == 1 && in.model.find("ldi") != nullptr,
          "Load operation stored verbatim in model");
    check(expr_to_sexp(in.model.find("ldi")->semantics) ==
              "(Load 32 (Var 64 \"p\"))",
          "Load semantics stored verbatim (not coerced to Undef)");

    std::map<std::string, Value> env{{"p", Value{0, 64}}};
    CallbackResult c =
        eval_callback("(Load 32 (Var 64 \"p\"))", env, generous);
    check(c.status == ProfileStatus::CapabilityDenied,
          "eval_callback gates the same Load op -> CapabilityDenied");
    std::cout << "[PASS] faithful ingest (known ops stored verbatim) + gated eval "
                 "(Load denied at execution)\n";
}

void test_budget_exhaustion() {
    std::map<std::string, Value> env{{"a", Value{5, 32}}, {"b", Value{7, 32}}};
    constexpr std::string_view expr =
        "(Add 32 (Var 32 \"a\") (Var 32 \"b\"))";

    // Tiny step budget: evaluation starts, hits the step ceiling -> BudgetExceeded.
    Budget tiny_steps{1, 100000, 100000, 32};
    CallbackResult s = eval_callback(expr, env, tiny_steps);
    check(s.status == ProfileStatus::BudgetExceeded,
          "tiny max_steps -> BudgetExceeded (got " +
              std::string(to_string(s.status)) + ")");
    check(!s.value.defined, "budget exhaustion yields NO partial value");
    check(s.reason.find("step") != std::string::npos,
          "budget reason names exhausted step budget");

    // Tiny node budget: node-count check fires before evaluation.
    Budget tiny_nodes{1000000, 100000, 3, 32};
    CallbackResult n = eval_callback(expr, env, tiny_nodes);
    check(n.status == ProfileStatus::BudgetExceeded,
          "tiny max_nodes -> BudgetExceeded");
    check(!n.value.defined, "node-budget exhaustion yields NO partial value");

    // Ingest also enforces the node budget conservatively (no partial model).
    Budget tiny_ingest{1000000, 100000, 3, 32};
    IngestResult i = ingest(kValidProfile, tiny_ingest);
    check(i.status == ProfileStatus::BudgetExceeded,
          "ingest node-budget -> BudgetExceeded");
    check(i.model.size() == 0, "ingest budget exhaustion -> no partial model");

    std::cout << "[PASS] budget exhaustion: step + node ceilings -> BudgetExceeded, "
                 "no partial value/model\n";
}

void test_immutability_and_malformed() {
    std::map<std::string, Value> env{{"a", Value{5, 32}}, {"b", Value{7, 32}}};
    const std::map<std::string, Value> before = env;
    Budget generous;

    // Successful, fully-defined computation.
    CallbackResult ok = eval_callback(
        "(Add 32 (Var 32 \"a\") (Var 32 \"b\"))", env, generous);
    check(ok.status == ProfileStatus::Ok, "successful eval status Ok");
    check(ok.value.defined, "successful eval is defined");
    check(ok.value.value.bits == 12u && ok.value.value.width == 32u,
          "5 + 7 modular 32 == 12");

    // Immutability: inputs map unchanged after eval_callback (COPY of inputs).
    check(env.size() == before.size(), "inputs size unchanged");
    check(env.at("a").bits == 5u && env.at("a").width == 32u,
          "inputs['a'] unchanged");
    check(env.at("b").bits == 7u && env.at("b").width == 32u,
          "inputs['b'] unchanged");

    // Modulo/negation correctness (faithful canonical eval, not approximated).
    CallbackResult neg = eval_callback("(Neg 32 (Var 32 \"x\"))",
                                      std::map<std::string, Value>{{"x", Value{9, 32}}},
                                      generous);
    check(neg.status == ProfileStatus::Ok && neg.value.defined,
          "Neg eval Ok/defined");
    check(neg.value.value.bits ==
              ((~std::uint64_t{9} + 1) & mask_of(32)),
          "Neg modular result is -9 mod 2^32");

    // A trap is a faithful, conservative undefined value (never fabricated).
    CallbackResult trap = eval_callback(
        "(UDiv 32 (Var 32 \"a\") (Const 32 0))", env, generous);
    check(trap.status == ProfileStatus::Ok, "div-by-zero trap is faithful status Ok");
    check(!trap.value.defined, "trap yields undefined value (no fabrication)");
    check(trap.reason.find("trapped") != std::string::npos,
          "trap reason is explicit");

    // Unknown op tag -> Unsupported (explicit; sexp_to_expr would coerce to Undef).
    CallbackResult exotic =
        eval_callback("(Frobnicate 32 (Var 32 \"a\"))", env, generous);
    check(exotic.status == ProfileStatus::Unsupported,
          "unknown op tag in callback -> Unsupported (no silent Undef)");

    // Malformed sexps -> Malformed.
    check(eval_callback("(Add 32 (Var 32 \"a\")", env, generous).status ==
              ProfileStatus::Malformed,
          "unbalanced sexp -> Malformed");
    check(eval_callback("(Add 32)", env, generous).status ==
              ProfileStatus::Malformed,
          "binary op with too few args -> Malformed");
    check(eval_callback("(Add foo (Var 32 \"a\") (Var 32 \"b\"))", env, generous)
              .status == ProfileStatus::Malformed,
          "non-numeric width -> Malformed");
    check(ingest("(dynamo-profile", generous).status == ProfileStatus::Malformed,
          "malformed declaration sexp -> Malformed");
    check(ingest("(lua-profile (name x))", generous).status ==
              ProfileStatus::Unsupported,
          "wrong top-level head -> Unsupported");

    std::cout << "[PASS] immutability (inputs unchanged), correctness (add/neg), "
                 "trap conservative, malformed/unknown -> Malformed/Unsupported\n";
}

} // namespace

int main() {
    try {
        test_valid_ingest();
        test_unsupported_explicit();
        test_capability_whitelist();
        test_faithful_ingest_gated_eval();
        test_budget_exhaustion();
        test_immutability_and_malformed();
        std::cout << "ALL PASS (" << passed << " checks) — A02 ccamr_profile\n";
        return 0;
    } catch (const std::exception& e) {
        std::cout << "FAIL: " << e.what() << "\n";
        return 1;
    }
}
