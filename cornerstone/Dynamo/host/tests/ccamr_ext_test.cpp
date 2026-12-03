// W3 standalone test — A02 additive canonical .sem.json declaration ingest.
// Compiles & runs in ISOLATION with only <dynamo/semantic.hpp> + <dynamo/ccamr_profile.hpp>.
//
//   cd $DYN
//   g++ -std=c++20 -O1 -Wall -Wextra -I host/include host/tests/ccamr_ext_test.cpp -o /tmp/ccamr_ext_test && /tmp/ccamr_ext_test
//   (optional argv[1] = example dir, default examples/09-wave-dialect)
//
// Additive-only: confirms the EXISTING a02::ingest / eval_callback /
// capability_allowed still behave, then exercises the NEW
// a02::ingest_semantic_model() (canonical dynamo.semantic-model/v1 declarations).

#include <dynamo/ccamr_profile.hpp>
#include <dynamo/semantic.hpp>

#include <fstream>
#include <initializer_list>
#include <iostream>
#include <map>
#include <sstream>
#include <string>

using dynamo::sem::Budget;
using dynamo::sem::Op;
using dynamo::sem::SemanticModel;
using dynamo::sem::Value;
using dynamo::sem::a02::CallbackResult;
using dynamo::sem::a02::IngestResult;
using dynamo::sem::a02::ProfileStatus;
using dynamo::sem::a02::capability_allowed;
using dynamo::sem::a02::eval_callback;
using dynamo::sem::a02::ingest;
using dynamo::sem::a02::ingest_semantic_model;
using dynamo::sem::a02::to_string;

static int g_failures = 0;
static void check(bool cond, const std::string &msg) {
    if (cond) std::cout << "PASS: " << msg << "\n";
    else { std::cout << "FAIL: " << msg << "\n"; ++g_failures; }
}

static std::string read_first(std::initializer_list<std::string> paths) {
    for (const auto &p : paths) {
        std::ifstream f(p);
        if (f) { std::stringstream ss; ss << f.rdbuf(); return ss.str(); }
    }
    return {};
}

// A valid canonical declaration with an UNKNOWN (data) representation tag.
static const char *kExoticRepr =
    R"JSON({"protocol":"dynamo.semantic-model/v1","version":"1.0.0","name":"exotic","operations":[{"name":"op","introduced":"1.0.0","representation":"quantum_fusion_9000","operands":[],"results":[{"name":"r","type":"int:32"}],"traits":["Pure"],"effects":["Pure"],"constraints":[],"semantics":"(Const 32 7)"}]})JSON";

// A small valid fixed CCAMR S-expression projection (for EXISTING ingest).
static const char *kValidSexp =
    R"SEXP((dynamo-profile (name wave)
  (operation wadd (operands (a int:32)(b int:32)) (results (r int:32))
    (traits Pure Commutative) (effects Pure)
    (semantics (Add 32 (Var 32 "a") (Var 32 "b"))))))SEXP";

int main(int argc, char **argv) {
    const std::string base = argc > 1 ? argv[1] : "examples/09-wave-dialect";
    const std::string abs_w3 =
        "/mnt/nvme/dynamo-wt/run-20261203-090625-1460716/W3/cornerstone/Dynamo/examples/09-wave-dialect/";
    const std::string abs_a09 =
        "/mnt/nvme/dynamo-wt/run-20261203-090625-1460716/A09/cornerstone/Dynamo/examples/09-wave-dialect/";
    auto read = [&](const char *f) {
        return read_first({base + "/" + f,
                           std::string("examples/09-wave-dialect/") + f,
                           abs_w3 + f, abs_a09 + f});
    };
    std::string wave_text = read("dialect.sem.json");
    check(!wave_text.empty(), "loaded canonical wave .sem.json declaration");

    Budget generous;

    // =====================================================================
    // (1) NEW ingest_semantic_model: canonical .sem.json declaration form.
    // =====================================================================
    IngestResult r = ingest_semantic_model(wave_text, generous);
    check(r.status == ProfileStatus::Ok,
          std::string("ingest_semantic_model(wave) -> Ok (got ") +
              to_string(r.status) + ": " + r.detail + ")");
    check(r.model.size() == 11, "ingested model has exactly 11 operations");
    check(r.model.name() == "wave", "ingested model name is 'wave'");
    check(r.model.validate().ok(),
          "ingested model passes canonical structural validate()");
    // Memory/state ops are stored FAITHFULLY (not approximated to Undef).
    check(r.model.find("wload") != nullptr &&
          r.model.find("wload")->semantics.op == Op::Load,
          "canonical memory op (wload/Load) ingested faithfully, not approximated");
    check(r.model.find("wadd") != nullptr &&
          r.model.find("wadd")->semantics.op == Op::Add,
          "canonical pure op (wadd/Add) ingested faithfully");

    // Determinism: two calls on identical input -> identical to_json/hash.
    IngestResult r2 = ingest_semantic_model(wave_text, generous);
    check(r2.status == ProfileStatus::Ok, "second ingest_semantic_model -> Ok");
    check(r.model.to_json() == r2.model.to_json(),
          "ingest_semantic_model deterministic: identical to_json()");
    check(r.model.canonical_hash() == r2.model.canonical_hash(),
          "ingest_semantic_model deterministic: identical canonical_hash()");

    // Unknown representation tags are DATA (allowed), stored verbatim.
    IngestResult ex = ingest_semantic_model(kExoticRepr, generous);
    check(ex.status == ProfileStatus::Ok && ex.model.size() == 1,
          "unknown representation tag accepted as data (Ok)");
    check(ex.model.find("op") != nullptr &&
          ex.model.find("op")->representation == "quantum_fusion_9000",
          "unknown representation tag preserved verbatim");

    // Malformed JSON -> Malformed.
    IngestResult mal = ingest_semantic_model("{ this is not json", generous);
    check(mal.status == ProfileStatus::Malformed,
          "malformed JSON -> Malformed (never a fabricated model)");
    // Wrong protocol -> Malformed.
    IngestResult wrong = ingest_semantic_model(
        "{\"protocol\":\"bogus/v9\",\"version\":\"1.0.0\",\"name\":\"x\",\"operations\":[]}",
        generous);
    check(wrong.status == ProfileStatus::Malformed,
          "wrong protocol -> Malformed");
    check(wrong.model.size() == 0,
          "malformed/wrong-protocol returns NO partial model");

    // Tiny Budget -> BudgetExceeded (string-size and node-count ceilings).
    Budget tiny;
    tiny.max_nodes = 1;
    IngestResult tb = ingest_semantic_model(wave_text, tiny);
    check(tb.status == ProfileStatus::BudgetExceeded,
          "tiny Budget (max_nodes=1) -> BudgetExceeded");
    check(tb.model.size() == 0, "budget exhaustion returns NO partial model");

    // =====================================================================
    // (2) ADDITIVE SAFETY: EXISTING ingest / eval_callback / capability.
    // =====================================================================
    IngestResult old = ingest(kValidSexp, generous);
    check(old.status == ProfileStatus::Ok && old.model.size() == 1,
          "EXISTING ingest(sexp projection) still Ok (additive safety)");
    check(old.model.find("wadd") != nullptr,
          "EXISTING ingest still builds the wadd operation");

    std::map<std::string, Value> env{{"a", Value{5, 32}}, {"b", Value{7, 32}}};
    CallbackResult cb = eval_callback("(Add 32 (Const 32 2) (Const 32 3))", env, generous);
    check(cb.status == ProfileStatus::Ok && cb.value.defined &&
          cb.value.value.bits == 5u,
          "EXISTING eval_callback still evaluates 2+3=5 (additive safety)");
    check(capability_allowed(Op::Add) && !capability_allowed(Op::Load),
          "EXISTING capability_allowed still allows Add / denies Load");

    // eval_callback capability restrictions CONTINUE to apply: even though
    // ingest_semantic_model ingested a Load op, running a Load callback is denied.
    CallbackResult denied = eval_callback("(Load 32 (Var 32 \"a\"))", env, generous);
    check(denied.status == ProfileStatus::CapabilityDenied && !denied.value.defined,
          "eval_callback STILL denies a Load (ingest_semantic_model executes NO callbacks)");

    std::cout << "\n==== SUMMARY: " << (g_failures == 0 ? "ALL PASS" : "FAILURES")
              << " (" << g_failures << " failed) ====\n";
    return g_failures == 0 ? 0 : 1;
}
