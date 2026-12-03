// A11 - SELF-CONTAINED model-level dialect demo (instructions 81-82 partially).
//
// Depends ONLY on <dynamo/semantic.hpp> (frozen) + <dynamo/testing.hpp> (this
// module). It includes NO other agent's header. The FULL cross-engine
// integration demo is assembled by A00 after merge - this file deliberately
// exercises only the canonical model + A11's own differential harness.
//
// Loads the two public declaration files (dialect.sem.json = 'wave' IR,
// threeaddr.sem.json = 'threeaddr' IR) via SemanticModel::from_json, validates
// them, evaluates wave ops, cross-checks wneg(5)==neg(5) as EVIDENCE, checks
// deterministic serialization round-trip + independently-checkable
// certificates, and checks that a tampered certificate is rejected.
#include <dynamo/semantic.hpp>
#include <dynamo/testing.hpp>

#include <cstdint>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace dynamo::sem;
using namespace dynamo::sem::a11;

static int g_checks = 0, g_fails = 0;
static void expect(bool cond, const std::string &name) {
    ++g_checks;
    if (!cond) { ++g_fails; std::cout << "  [FAIL] " << name << "\n"; }
    else std::cout << "  [ ok ] " << name << "\n";
}

static std::string read_file(const std::string &path) {
    std::ifstream f(path);
    if (!f) throw std::runtime_error("cannot open file: " + path);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

struct EvalOut {
    bool defined = false;
    std::uint64_t bits = 0;
    unsigned width = 0;
    bool trapped = false;
};

// Evaluate a declared operation's authoritative semantics over concrete inputs.
static EvalOut eval_op(const SemanticModel &m, const std::string &name,
                       const std::map<std::string, std::uint64_t> &inputs,
                       std::size_t max_steps = 100000) {
    const OperationDecl *op = m.find(name);
    if (!op) return {};
    std::map<std::string, Value> env;
    for (const auto &kv : inputs) env[kv.first] = Value{kv.second, 0};
    MachineState st;
    st.max_steps = max_steps;
    EvalResult r = dynamo::sem::eval(op->semantics, env, st, nullptr);
    return EvalOut{r.defined, r.value.bits, r.value.width, st.trapped};
}

int main(int argc, char **argv) {
    std::string base = (argc > 1) ? argv[1] : "examples/09-wave-dialect";
    std::cout << "=== A11 self-contained model-level dialect demo ===\n";
    std::cout << "Includes ONLY <dynamo/semantic.hpp> + <dynamo/testing.hpp> "
                 "(no other-agent headers).\n";
    std::cout << "-- loading declaration inputs from: " << base << " --\n";

    SemanticModel wave, threeaddr;
    try {
        wave = SemanticModel::from_json(read_file(base + "/dialect.sem.json"));
        threeaddr = SemanticModel::from_json(read_file(base + "/threeaddr.sem.json"));
    } catch (const std::exception &e) {
        std::cout << "  [FATAL] could not load declarations: " << e.what() << "\n";
        std::cout << "  (pass the directory containing dialect.sem.json as argv[1])\n";
        return 1;
    }
    expect(wave.size() == 11, "wave model loaded (11 operations, name=" + wave.name() + ")");
    expect(threeaddr.size() == 11, "threeaddr model loaded (11 operations, name=" + threeaddr.name() + ")");

    // ---- validate both models --------------------------------------------
    ValidationReport vw = wave.validate(), vt = threeaddr.validate();
    expect(vw.ok(), "wave model validate().ok()");
    expect(vt.ok(), "threeaddr model validate().ok()");
    if (!vw.ok()) std::cout << vw.to_string();
    if (!vt.ok()) std::cout << vt.to_string();

    // ---- evaluate several wave ops ---------------------------------------
    std::cout << "-- wave op evaluation (boundary / concrete) --\n";
    {
        // wadd modular wraparound: 0xFFFFFFFF + 1 == 0 at width 32 (boundary).
        EvalOut r = eval_op(wave, "wadd", {{"a", 0xFFFFFFFFULL}, {"b", 1}});
        expect(r.defined && r.bits == 0 && r.width == 32,
               "wadd 0xFFFFFFFF+1 wraps to 0 (width 32)");
        std::cout << "    wadd(0xFFFFFFFF,1)=0x" << std::hex << r.bits << std::dec << "\n";
    }
    {
        EvalOut r = eval_op(wave, "wneg", {{"x", 5}});
        expect(r.defined && r.bits == 0xFFFFFFFBULL,
               "wneg(5)==0xFFFFFFFB");
        std::cout << "    wneg(5)=0x" << std::hex << r.bits << std::dec << "\n";
    }
    {
        EvalOut t = eval_op(wave, "wselect", {{"cond", 1}, {"t", 0xAAAA}, {"f", 0xBBBB}});
        EvalOut f = eval_op(wave, "wselect", {{"cond", 0}, {"t", 0xAAAA}, {"f", 0xBBBB}});
        expect(t.defined && t.bits == 0xAAAA && f.defined && f.bits == 0xBBBB,
               "wselect cond=1->t, cond=0->f");
    }
    {
        EvalOut r = eval_op(wave, "wzext", {{"x", 0xFFFFFFFFULL}});
        expect(r.defined && r.bits == 0xFFFFFFFFULL && r.width == 64,
               "wzext(0xFFFFFFFF)==0x00000000FFFFFFFF (width 64 boundary)");
        std::cout << "    wzext(0xFFFFFFFF)=0x" << std::hex << r.bits
                  << " width=" << std::dec << r.width << "\n";
    }

    // ---- cross-check wneg(5)==neg(5) as EVIDENCE (NOT a proof) ----------
    std::cout << "-- differential cross-check wneg -> neg (EVIDENCE) --\n";
    {
        const OperationDecl *w = wave.find("wneg");
        const OperationDecl *n = threeaddr.find("neg");
        expect(w != nullptr && n != nullptr, "wneg / neg declarations present");
        EvalOut a = eval_op(wave, "wneg", {{"x", 5}});
        EvalOut b = eval_op(threeaddr, "neg", {{"x", 5}});
        expect(a.defined && b.defined && a.bits == b.bits,
               "wneg(5)==neg(5) concrete cross-check (EVIDENCE, not proof)");
        Budget budget;
        bool dc = differential_check(w->semantics, n->semantics, 512, budget);
        expect(dc, "differential_check(wneg_sem, neg_sem, 512) -> true (EVIDENCE)");
        std::cout << "    differential evidence is NOT a universal proof (instruction 76)\n";
    }

    // ---- deterministic serialization round-trip --------------------------
    std::cout << "-- deterministic serialization round-trip --\n";
    {
        std::string j1 = wave.to_json();
        SemanticModel w2 = SemanticModel::from_json(j1);
        std::string j2 = w2.to_json();
        expect(j1 == j2, "wave to_json/from_json deterministic round-trip");
        std::string k1 = threeaddr.to_json();
        SemanticModel t2 = SemanticModel::from_json(k1);
        expect(k1 == t2.to_json(), "threeaddr to_json/from_json deterministic round-trip");
        expect(w2.canonical_hash() == wave.canonical_hash() &&
               w2.canonical_form() == wave.canonical_form(),
               "canonical_hash / canonical_form stable across round-trip");
    }

    // ---- certificate: independently checkable + tamper rejection --------
    std::cout << "-- certificate independently_checkable + tamper rejection "
                 "(invalid-input handling) --\n";
    {
        const OperationDecl *w = wave.find("wneg");
        const OperationDecl *n = threeaddr.find("neg");
        EntityId sh = stable_id(expr_to_sexp(w->semantics));
        EntityId th = stable_id(expr_to_sexp(n->semantics));
        Certificate c;
        c.kind = "lowering";
        c.subject = "wneg->neg";
        c.source_hash = sh;
        c.target_hash = th;
        c.verdict = Verdict::Proved;
        c.rules = {"canonicalize", "reflexivity"};
        c.solver = "reflexivity";
        c.evidence = Certificate::compute_evidence(sh, th, c.verdict, c.subject, c.rules);
        expect(c.independently_checkable(), "well-formed certificate independently_checkable()");
        expect(c.is_proof(), "certificate verdict Proved is proof-grade");

        // JSON round-trip preserves independent checkability.
        Certificate c2 = Certificate::from_json(c.to_json());
        expect(c2.independently_checkable(), "certificate to_json/from_json still checkable");

        // Tamper 1: corrupt the evidence string -> rejected.
        Certificate t1 = c;
        t1.evidence = "0";
        expect(!t1.independently_checkable(), "tampered evidence certificate rejected");
        // Tamper 2: change source_hash without recomputing evidence -> rejected.
        Certificate t2 = c;
        t2.source_hash ^= 0x1ULL;
        expect(!t2.independently_checkable(), "tampered source_hash certificate rejected");
        // Tamper 3: escalate verdict without recompute -> rejected.
        Certificate t3 = c;
        t3.verdict = Verdict::Certified;
        expect(!t3.independently_checkable(), "escalated-verdict certificate rejected");
        // Error verdict is never checkable / never proof-grade.
        Certificate t4 = c;
        t4.verdict = Verdict::Error;
        t4.evidence = Certificate::compute_evidence(sh, th, t4.verdict, t4.subject, t4.rules);
        expect(!t4.independently_checkable() && !t4.is_proof(),
               "Error-verdict certificate rejected (never proof-grade)");
    }

    // ---- resource-exhaustion handling on a declared op ------------------
    std::cout << "-- resource-exhaustion handling --\n";
    {
        EvalOut r = eval_op(wave, "wadd", {{"a", 7}, {"b", 8}}, /*max_steps=*/0);
        expect(!r.defined && !r.trapped,
               "declared op under max_steps=0 -> undefined, no crash");
    }

    std::cout << "=== differential evidence is NOT a universal proof (instruction 76) ===\n";
    std::cout << "=== RESULT: " << g_checks << " checks, " << g_fails << " failures ===\n";
    if (g_fails == 0) std::cout << "All pass.\n";
    else std::cout << "FAILURES PRESENT.\n";
    return g_fails == 0 ? 0 : 1;
}
