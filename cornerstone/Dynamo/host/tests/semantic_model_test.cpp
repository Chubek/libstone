// ===========================================================================
// A01 standalone test — canonical semantic model AUTHORITY layer.
//
// Compiles & runs in ISOLATION depending only on <dynamo/semantic.hpp> (via
// semantic_ext.hpp) + <dynamo/semantic_ext.hpp>. Build command:
//   g++ -std=c++20 -O1 -Wall -Wextra -I host/include
//       host/tests/semantic_model_test.cpp -o /tmp/a01_test
// Also runs clean under -fsanitize=undefined,address.
// ===========================================================================
#include <dynamo/semantic_ext.hpp>

#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace ds = dynamo::sem;
namespace a01 = dynamo::sem::a01;

// ---------------------------------------------------------------------------
// Tiny deterministic test harness.
// ---------------------------------------------------------------------------
static int g_pass = 0;
static int g_fail = 0;
static void check(bool cond, const std::string& msg) {
    if (cond) {
        std::cout << "[PASS] " << msg << "\n";
        ++g_pass;
    } else {
        std::cout << "[FAIL] " << msg << "\n";
        ++g_fail;
    }
}
static void evidence(const std::string& msg) {
    std::cout << "  [evidence] " << msg << "\n";
}
static std::string rtrim(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\n' ||
                          s.back() == '\r' || s.back() == '\t'))
        s.pop_back();
    return s;
}

// The authoritative wave declaration (examples/09-wave-dialect/dialect.sem.json),
// embedded verbatim so the test is fully standalone regardless of CWD.
static const char* kWaveJsonEmbedded = R"WAVEDIALECT({
  "protocol": "dynamo.semantic-model/v1",
  "version": "1.0.0",
  "name": "wave",
  "operations": [
    {"name":"wconst","introduced":"1.0.0","representation":"wave",
     "operands":[{"name":"value","type":"int:32"}],
     "results":[{"name":"r","type":"int:32"}],
     "traits":["Pure","Terminating"],"effects":["Pure"],"constraints":[],
     "semantics":"(Var 32 \"value\")"},
    {"name":"wadd","introduced":"1.0.0","representation":"wave",
     "operands":[{"name":"a","type":"int:32"},{"name":"b","type":"int:32"}],
     "results":[{"name":"r","type":"int:32"}],
     "traits":["Commutative","Associative","Pure"],"effects":["Pure"],"constraints":["Equal(0,1)"],
     "semantics":"(Add 32 (Var 32 \"a\") (Var 32 \"b\"))"},
    {"name":"wsub","introduced":"1.0.0","representation":"wave",
     "operands":[{"name":"a","type":"int:32"},{"name":"b","type":"int:32"}],
     "results":[{"name":"r","type":"int:32"}],
     "traits":["Pure"],"effects":["Pure"],"constraints":["Equal(0,1)"],
     "semantics":"(Sub 32 (Var 32 \"a\") (Var 32 \"b\"))"},
    {"name":"wmul","introduced":"1.0.0","representation":"wave",
     "operands":[{"name":"a","type":"int:32"},{"name":"b","type":"int:32"}],
     "results":[{"name":"r","type":"int:32"}],
     "traits":["Commutative","Associative","Pure"],"effects":["Pure"],"constraints":["Equal(0,1)"],
     "semantics":"(Mul 32 (Var 32 \"a\") (Var 32 \"b\"))"},
    {"name":"wneg","introduced":"1.0.0","representation":"wave",
     "operands":[{"name":"x","type":"int:32"}],
     "results":[{"name":"r","type":"int:32"}],
     "traits":["Pure"],"effects":["Pure"],"constraints":[],
     "semantics":"(Neg 32 (Var 32 \"x\"))"},
    {"name":"wand","introduced":"1.0.0","representation":"wave",
     "operands":[{"name":"a","type":"int:32"},{"name":"b","type":"int:32"}],
     "results":[{"name":"r","type":"int:32"}],
     "traits":["Commutative","Idempotent","Pure"],"effects":["Pure"],"constraints":["Equal(0,1)"],
     "semantics":"(And 32 (Var 32 \"a\") (Var 32 \"b\"))"},
    {"name":"wselect","introduced":"1.0.0","representation":"wave",
     "operands":[{"name":"cond","type":"bool"},{"name":"t","type":"int:32"},{"name":"f","type":"int:32"}],
     "results":[{"name":"r","type":"int:32"}],
     "traits":["Pure"],"effects":["Pure"],"constraints":[],
     "semantics":"(Select 32 (Var 1 \"cond\") (Var 32 \"t\") (Var 32 \"f\"))"},
    {"name":"wzext","introduced":"1.0.0","representation":"wave",
     "operands":[{"name":"x","type":"int:32"}],
     "results":[{"name":"r","type":"int:64"}],
     "traits":["Pure"],"effects":["Pure"],"constraints":[],
     "semantics":"(Zext 64 (Var 32 \"x\"))"},
    {"name":"wload","introduced":"1.0.0","representation":"wave",
     "operands":[{"name":"addr","type":"int:32"}],
     "results":[{"name":"r","type":"int:32"}],
     "traits":["Terminating"],"effects":["ReadsMemory","MayTrap"],"constraints":[],
     "semantics":"(Load 32 (Var 32 \"addr\"))"},
    {"name":"wstore","introduced":"1.0.0","representation":"wave",
     "operands":[{"name":"addr","type":"int:32"},{"name":"val","type":"int:32"}],
     "results":[],
     "traits":["Terminating"],"effects":["WritesMemory"],"constraints":[],
     "semantics":"(Store 0 (Var 32 \"addr\") (Var 32 \"val\"))"},
    {"name":"wtrap","introduced":"1.0.0","representation":"wave",
     "operands":[],"results":[],
     "traits":["Terminating"],"effects":["MayTrap"],"constraints":[],
     "semantics":"(Trap 0)"}
  ]
})WAVEDIALECT";

static std::string load_dialect() {
    const char* paths[] = {
        "examples/09-wave-dialect/dialect.sem.json",
        "cornerstone/Dynamo/examples/09-wave-dialect/dialect.sem.json",
        "../cornerstone/Dynamo/examples/09-wave-dialect/dialect.sem.json",
    };
    for (const char* p : paths) {
        std::ifstream f(p);
        if (f) {
            std::stringstream ss;
            ss << f.rdbuf();
            std::string text = ss.str();
            // Confirm the embedded fallback matches the real file (ignoring
            // trailing whitespace); any substantive divergence is reported.
            if (rtrim(text) != rtrim(std::string(kWaveJsonEmbedded)))
                std::cout << "  [note] on-disk dialect differs from embedded copy; "
                             "using on-disk authoritative text\n";
            return text;
        }
    }
    return std::string(kWaveJsonEmbedded);
}

// ---------------------------------------------------------------------------
// ValidationReport helpers.
// ---------------------------------------------------------------------------
static std::size_t fatal_count(const ds::ValidationReport& r) {
    std::size_t n = 0;
    for (const auto& i : r.issues) if (i.fatal) ++n;
    return n;
}
static bool has_fatal(const ds::ValidationReport& r, const std::string& sub) {
    for (const auto& i : r.issues)
        if (i.fatal && i.message.find(sub) != std::string::npos) return true;
    return false;
}

// Clone a model, apply a mutation to the operation vector, rebuild. (Names are
// kept unique, so add_operation accepts all of them.)
template <class F>
static ds::SemanticModel clone_with(const ds::SemanticModel& m, F mutate) {
    std::vector<ds::OperationDecl> ops = m.operations();
    mutate(ops);
    ds::SemanticModel t(m.name(), m.version());
    for (auto& o : ops) t.add_operation(o);
    return t;
}
static ds::SemanticModel with_version(const ds::SemanticModel& m,
                                      const std::string& name, ds::Version v) {
    ds::SemanticModel t(name, v);
    for (const auto& o : m.operations()) t.add_operation(o);
    return t;
}

int main() {
    std::cout << "==== A01 canonical semantic model AUTHORITY test ====\n";

    // ---- Load via SemanticModel::from_json ---------------------------------
    const std::string text = load_dialect();
    ds::SemanticModel m = ds::SemanticModel::from_json(text);
    check(m.name() == "wave", "from_json loads the 'wave' dialect");
    check(m.size() == 11, "wave dialect has 11 operations");
    evidence("model=" + m.name() + " ops=" + std::to_string(m.size()) +
             " version=" + m.version().to_string());

    // ---- 1. validate_strict returns ok on the clean model -----------------
    ds::ValidationReport clean = a01::validate_strict(m);
    check(clean.ok(), "validate_strict(clean wave) returns ok");
    check(fatal_count(clean) == 0, "validate_strict(clean wave) has zero FATAL issues");
    evidence("clean report: " + clean.to_string());
    // The frozen base validator also passes (sanity).
    check(m.validate().ok(), "frozen SemanticModel::validate() also ok");

    // ---- 2. canonical_hash / deterministic to_json round-trip ------------
    ds::EntityId h1 = m.canonical_hash();
    ds::EntityId h2 = ds::SemanticModel::from_json(text).canonical_hash();
    check(h1 == h2, "canonical_hash stable across independent loads");
    std::string j1 = m.to_json();
    std::string j2 = ds::SemanticModel::from_json(j1).to_json();
    check(j1 == j2, "to_json/from_json round-trip is byte-stable");
    check(m.canonical_hash() == ds::SemanticModel::from_json(m.to_json()).canonical_hash(),
          "canonical_hash stable across to_json/from_json round-trip");
    check(ds::SemanticModel::from_json(text).canonical_form() == m.canonical_form(),
          "canonical_form stable across independent loads");
    evidence("canonical_hash=" + std::to_string(h1) +
             " to_json_bytes=" + std::to_string(j1.size()));
    // version_compatible helper
    check(a01::version_compatible(ds::Version(1, 0, 2), ds::Version(1, 0, 0)),
          "version_compatible(1.0.2, 1.0.0) == true");
    check(!a01::version_compatible(ds::Version(1, 1, 0), ds::Version(1, 0, 0)),
          "version_compatible(1.1.0, 1.0.0) == false");

    // ---- 3. Tampering is caught ------------------------------------------
    // (a) bad constraint index
    ds::SemanticModel bad_constraint = clone_with(m, [](auto& ops) {
        for (auto& o : ops)
            if (o.name == "wadd") o.constraints = {ds::c_equal({0, 9})};
    });
    ds::ValidationReport rc = a01::validate_strict(bad_constraint);
    check(!rc.ok(), "tamper: bad constraint index -> !ok");
    check(has_fatal(rc, "constraint index"), "tamper: caught as 'constraint index'");
    evidence("bad-constraint fatal issues=" + std::to_string(fatal_count(rc)) +
             " : " + rc.to_string());

    // (b) wrong-width semantics: root width mismatches declared result (48 vs 32)
    ds::SemanticModel bad_result_width = clone_with(m, [](auto& ops) {
        for (auto& o : ops)
            if (o.name == "wadd") o.semantics.width = 48;
    });
    ds::ValidationReport rr = a01::validate_strict(bad_result_width);
    check(!rr.ok(), "tamper: wrong result width (48) -> !ok");
    check(has_fatal(rr, "semantics result width"),
          "tamper: caught as 'semantics result width' mismatch");

    // (c) wrong-width semantics: a Var's width disagrees with its operand type
    ds::SemanticModel bad_var_width = clone_with(m, [](auto& ops) {
        for (auto& o : ops)
            if (o.name == "wadd" && o.semantics.args.size() == 2)
                o.semantics.args[0].width = 16;
    });
    ds::ValidationReport rv = a01::validate_strict(bad_var_width);
    check(!rv.ok(), "tamper: Var width 16 vs operand int:32 -> !ok");
    check(has_fatal(rv, "operand type width"),
          "tamper: caught by whole-tree SemExpr type-check");

    // (d) wrong-width semantics: width > 64 on an inner node
    ds::SemanticModel too_wide = clone_with(m, [](auto& ops) {
        for (auto& o : ops)
            if (o.name == "wadd" && o.semantics.args.size() == 2)
                o.semantics.args[0].width = 100;
    });
    ds::ValidationReport rw = a01::validate_strict(too_wide);
    check(!rw.ok(), "tamper: inner node width 100 -> !ok");
    check(has_fatal(rw, "exceeds 64 bits"), "tamper: caught as width > 64 (whole-tree scan)");

    // (e) duplicate op: ONLY detectable at the JSON level. from_json silently
    //     drops duplicates, so demonstrate that and that validate_strict_json
    //     catches it on the raw text BEFORE load.
    ds::json::J droot = ds::json::parse(text);
    for (auto& p : droot.obj) {
        if (p.first == "operations") {
            ds::json::J wadd_copy;
            for (const auto& e : p.second.arr)
                if (e.str("name") == "wadd") { wadd_copy = e; break; }
            p.second.arr.push_back(wadd_copy); // 12th entry, duplicate name "wadd"
        }
    }
    std::string dup = ds::json::write(droot);
    ds::SemanticModel dropped = ds::SemanticModel::from_json(dup);
    check(dropped.size() == 11,
          "from_json SILENTLY DROPS the duplicate op (model stays 11)");
    check(a01::validate_strict(dropped).ok(),
          "model-level validate_strict cannot see a dropped duplicate (as expected)");
    ds::ValidationReport rdup = a01::validate_strict_json(dup);
    check(!rdup.ok(), "tamper: duplicate op -> validate_strict_json !ok");
    check(has_fatal(rdup, "duplicate operation name in JSON"),
          "tamper: caught as raw-JSON duplicate operation name");
    check(a01::validate_strict_json(text).ok(),
          "validate_strict_json(clean text) still ok (no false positive)");
    evidence("duplicate tamper: model.size()=" + std::to_string(dropped.size()) +
             " raw-json-fatal=" + std::to_string(fatal_count(rdup)));

    // ---- 4. ModelRegistry -------------------------------------------------
    ds::SemanticModel v102 = with_version(m, "wave-1.0.2", ds::Version(1, 0, 2));
    ds::SemanticModel v110 = with_version(m, "wave-1.1.0", ds::Version(1, 1, 0));
    check(a01::validate_strict(v110).ok(),
          "a 1.1.0 model is structurally valid (version diff is advisory only)");

    a01::ModelRegistry reg;
    check(reg.add(m), "registry add(wave 1.0.0) == true");
    check(reg.get("wave") != nullptr && reg.get("wave")->name() == "wave",
          "registry get(wave) returns the model");
    check(reg.get("missing") == nullptr, "registry get(missing) == nullptr");
    check(reg.add(v102), "registry add(wave-1.0.2) == true");
    check(reg.add(v110), "registry add(wave-1.1.0) == true");
    check(reg.compatible("wave", "wave"), "compatible(wave,wave) == true");
    check(reg.compatible("wave", "wave-1.0.2"),
          "compatible(wave,wave-1.0.2) == true (same major.minor=1.0)");
    check(!reg.compatible("wave", "wave-1.1.0"),
          "compatible(wave,wave-1.1.0) == false (minor differs)");
    check(!reg.compatible("wave", "missing"),
          "compatible(wave,missing) == false");

    std::vector<std::string> nm = reg.names();
    check(nm.size() == 3 && nm[0] == "wave" && nm[1] == "wave-1.0.2" &&
              nm[2] == "wave-1.1.0",
          "registry names() sorted & deterministic");
    evidence("registry names=" + std::to_string(nm.size()) +
             " [" + nm[0] + "," + nm[1] + "," + nm[2] + "]");

    ds::EntityId d1 = reg.digest();
    check(d1 == reg.digest(), "digest() deterministic across calls");
    a01::ModelRegistry reg2;
    reg2.add(v110);
    reg2.add(m);
    reg2.add(v102); // different insertion order
    check(reg2.digest() == d1, "digest() independent of insertion order");
    evidence("registry digest=" + std::to_string(d1));

    check(!reg.add(bad_constraint), "registry REJECTS an invalid (tampered) model");
    check(reg.digest() == d1, "rejected add leaves registry/digest unchanged");

    std::string rj = reg.to_json();
    a01::ModelRegistry reg3 = a01::ModelRegistry::from_json(rj);
    check(reg3.to_json() == rj, "registry to_json round-trip is byte-stable");
    check(reg3.digest() == d1, "registry round-trip preserves digest");
    check(reg3.names() == reg.names(), "registry round-trip preserves names");
    ds::json::J rjroot = ds::json::parse(rj);
    check(std::stoull(rjroot.str("digest")) == (unsigned long long)d1,
          "embedded digest == recomputed digest");
    evidence("registry to_json bytes=" + std::to_string(rj.size()));

    // ---- 5. Query helpers -------------------------------------------------
    auto by_eff = a01::query_by_effect(m, ds::Effect::ReadsMemory);
    check(by_eff.size() == 1 && by_eff[0]->name == "wload",
          "query_by_effect(ReadsMemory) -> {wload}");
    evidence("query_by_effect(ReadsMemory) count=" + std::to_string(by_eff.size()));

    auto by_tr = a01::query_by_trait(m, ds::Trait::Commutative);
    std::string trn;
    for (auto* p : by_tr) trn += p->name + " ";
    check(by_tr.size() == 3, "query_by_trait(Commutative) -> 3 ops");
    check(trn == "wadd wmul wand ",
          "query_by_trait(Commutative) -> wadd,wmul,wand (declaration order)");
    evidence("query_by_trait(Commutative) = [" + trn + "]");

    auto by_rep = a01::query_by_representation(m, "wave");
    check(by_rep.size() == 11, "query_by_representation(\"wave\") -> 11");
    check(a01::query_by_representation(m, "linear").empty(),
          "query_by_representation(\"linear\") -> 0 for wave model");
    evidence("query_by_representation(wave) count=" + std::to_string(by_rep.size()));

    // Stable-id helpers.
    ds::EntityId wid = m.find("wadd")->id();
    check(a01::query_by_id(m, wid) != nullptr &&
              a01::query_by_id(m, wid)->name == "wadd",
          "query_by_id finds wadd by stable content id");
    check(a01::query_by_id(m, ds::stable_id("nonexistent")) == nullptr,
          "query_by_id miss -> nullptr");
    auto idt = a01::id_table(m);
    check(idt.size() == 11 && idt["wadd"] == wid, "id_table size=11 and wadd id stable");
    check(a01::id_table(m) == idt, "id_table deterministic");
    evidence("id_table entries=" + std::to_string(idt.size()) +
             " wadd.id=" + std::to_string(wid));

    // ---- 6. structurally_equivalent (SOUND REFLEXIVITY FAST PATH ONLY) ----
    ds::SemExpr e1 = ds::sexp_to_expr("(Add 32 (Var 32 \"a\") (Var 32 \"b\"))");
    ds::SemExpr e1b = ds::sexp_to_expr("(Add 32 (Var 32 \"a\") (Var 32 \"b\"))");
    ds::SemExpr e2 = ds::sexp_to_expr("(Add 32 (Var 32 \"b\") (Var 32 \"a\"))");
    ds::SemExpr e3 = ds::sexp_to_expr("(Add 64 (Var 32 \"a\") (Var 32 \"b\"))");
    check(a01::structurally_equivalent(e1, e1b),
          "structurally_equivalent(identical) == true");
    check(!a01::structurally_equivalent(e1, e2),
          "structurally_equivalent(swapped args) == false");
    check(!a01::structurally_equivalent(e1, e3),
          "structurally_equivalent(different width) == false (width is identity)");
    evidence("structurally_equivalent is a SOUND reflexivity fast path ONLY: "
             "false means Unknown (NOT Disproved); true is proof-grade for THIS equality.");

    // ---- 7. Certificate round-trip + independently_checkable -------------
    ds::Certificate c;
    c.kind = "equivalence";
    c.subject = "wneg->neg";
    c.source_hash = ds::stable_id("src");
    c.target_hash = ds::stable_id("dst");
    c.verdict = ds::Verdict::Proved;
    c.solver = "reflexivity";
    c.rules = {"canonical-form", "reflexivity"};
    c.evidence = ds::Certificate::compute_evidence(
        c.source_hash, c.target_hash, c.verdict, c.subject, c.rules);
    std::string cj = c.to_json();
    ds::Certificate c2 = ds::Certificate::from_json(cj);
    check(c2.to_json() == cj, "Certificate to_json/from_json round-trip byte-stable");
    check(c2.independently_checkable(), "Certificate independently_checkable() == true");
    check(c2.is_proof(), "Certificate is_proof() == true (Proved)");
    check(c2.verdict == ds::Verdict::Proved && c2.source_hash == c.source_hash &&
              c2.evidence == c.evidence,
          "Certificate fields round-trip intact");
    ds::Certificate tampered = c2;
    tampered.source_hash += 1;
    check(!tampered.independently_checkable(),
          "tampered source_hash -> NOT independently_checkable");
    ds::Certificate err = c2;
    err.verdict = ds::Verdict::Error;
    check(!err.independently_checkable(),
          "Error verdict -> NOT independently_checkable");
    ds::Certificate trusted = c2;
    trusted.verdict = ds::Verdict::TrustedAssumption;
    trusted.evidence = ds::Certificate::compute_evidence(
        trusted.source_hash, trusted.target_hash, trusted.verdict,
        trusted.subject, trusted.rules);
    check(trusted.independently_checkable() && !trusted.is_proof(),
          "TrustedAssumption: checkable but NOT proof-grade");
    ds::Certificate unknown = c2;
    unknown.verdict = ds::Verdict::Unknown;
    unknown.evidence = ds::Certificate::compute_evidence(
        unknown.source_hash, unknown.target_hash, unknown.verdict,
        unknown.subject, unknown.rules);
    check(unknown.independently_checkable() && !unknown.is_proof(),
          "Unknown verdict: checkable but NOT proof-grade");
    evidence("certificate checks: 1 round-trip, 2 tamper/error refutations, "
             "2 non-proof-grade verdict classifications");

    // ---- 8. Budget round-trip + eval integration --------------------------
    ds::Budget b;
    b.max_steps = 12345;
    b.max_candidates = 678;
    b.max_nodes = 999;
    b.max_depth = 17;
    std::string bs = b.to_string();
    ds::Budget b2;
    std::sscanf(bs.c_str(), "steps=%zu,candidates=%zu,nodes=%zu,depth=%zu",
                &b2.max_steps, &b2.max_candidates, &b2.max_nodes, &b2.max_depth);
    check(b2.to_string() == bs, "Budget to_string parse-back round-trip stable");
    ds::json::J bj = ds::json::J::O();
    bj.obj.emplace_back("max_steps", ds::json::J::I((long long)b.max_steps));
    bj.obj.emplace_back("max_candidates", ds::json::J::I((long long)b.max_candidates));
    bj.obj.emplace_back("max_nodes", ds::json::J::I((long long)b.max_nodes));
    bj.obj.emplace_back("max_depth", ds::json::J::I((long long)b.max_depth));
    std::string bjs = ds::json::write(bj);
    ds::json::J bj2 = ds::json::parse(bjs);
    ds::Budget b3;
    b3.max_steps = (std::size_t)bj2.num("max_steps");
    b3.max_candidates = (std::size_t)bj2.num("max_candidates");
    b3.max_nodes = (std::size_t)bj2.num("max_nodes");
    b3.max_depth = (std::size_t)bj2.num("max_depth");
    check(b3.to_string() == bs, "Budget JSON round-trip stable");
    ds::MachineState st;
    st.max_steps = b.max_steps;
    ds::EvalResult er = ds::eval(
        ds::sexp_to_expr("(Add 32 (Const 32 2) (Const 32 3))"), {}, st);
    check(er.defined && er.value.bits == 5,
          "Budget/eval integration: 2+3 == 5 (no UB, modular)");
    evidence("Budget to_string=[" + bs + "]");
    // Budget-exhaustion safety: a tiny ceiling sets budget_exhausted and eval
    // terminates deterministically (two identical runs -> identical result).
    // We do NOT assert !defined: the frozen eval_impl may still return a value
    // at the outer node; the authoritative stop signal is budget_exhausted.
    ds::MachineState st2;
    st2.max_steps = 1;
    ds::EvalResult er2 = ds::eval(
        ds::sexp_to_expr("(Add 32 (Const 32 2) (Const 32 3))"), {}, st2);
    ds::MachineState st2b;
    st2b.max_steps = 1;
    ds::EvalResult er2b = ds::eval(
        ds::sexp_to_expr("(Add 32 (Const 32 2) (Const 32 3))"), {}, st2b);
    check(st2.budget_exhausted && st2b.budget_exhausted &&
              er2.defined == er2b.defined && er2.value.bits == er2b.value.bits,
          "Budget exhaustion terminates eval deterministically (no runaway / no UB)");

    std::cout << "\n==== A01 RESULT: PASS=" << g_pass << " FAIL=" << g_fail
              << " ====\n";
    return g_fail == 0 ? 0 : 1;
}
