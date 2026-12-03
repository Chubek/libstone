// A11 - standalone property / fuzz / differential harness test.
// Depends ONLY on <dynamo/semantic.hpp> (frozen) + <dynamo/testing.hpp> (this module).
#include <dynamo/semantic.hpp>
#include <dynamo/testing.hpp>

#include <cassert>
#include <cstdint>
#include <iostream>
#include <map>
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

int main() {
    std::cout << "=== A11 testing.hpp : property / fuzz / differential harness ===\n";
    std::cout << "Self-contained: includes ONLY <dynamo/semantic.hpp> + <dynamo/testing.hpp>.\n";

    // --- fixed-seed deterministic PRNG (instruction 84) -------------------
    rng_reset();
    std::uint64_t r0 = rng_next();
    rng_reset();
    std::uint64_t r0b = rng_next();
    expect(r0 == r0b, "rng_next fixed-seed determinism (r0=" + std::to_string(r0) + ")");
    rng_reset();
    std::uint64_t seq[4];
    for (int i = 0; i < 4; ++i) seq[i] = rng_next();
    rng_reset();
    bool seq_ok = true;
    for (int i = 0; i < 4; ++i) if (rng_next() != seq[i]) seq_ok = false;
    expect(seq_ok, "rng stream reproducible after rng_reset");

    // --- random_inputs ----------------------------------------------------
    {
        auto v = random_inputs(8, 16);
        bool ok = v.size() == 16;
        for (auto &x : v) {
            if (x.width != 8) ok = false;
            if (x.bits & ~imask(8)) ok = false;
        }
        expect(ok, "random_inputs(8,16): 16 Values, width 8, bits masked");
        auto v64 = random_inputs(64, 4);
        expect(v64.size() == 4 && v64[0].width == 64, "random_inputs(64,4) full-width");
    }

    // --- independent engine agreement on concrete examples ----------------
    {
        IndependentEvaluator eng2;
        auto run = [&](const SemExpr &e, std::map<std::string, Value> env)
            -> std::pair<EvalResult, EvalResult> {
            MachineState s1, s2;
            auto r1 = dynamo::sem::eval(e, env, s1, nullptr);
            auto r2 = eng2.eval(e, env, s2);
            return {r1, r2};
        };
        // modular wraparound: 0xFFFFFFFF + 1 == 0 at width 32
        SemExpr wrap = e_bin(Op::Add, e_const(0xFFFFFFFFLL, 32), e_const(1, 32));
        auto [w1, w2] = run(wrap, {});
        expect(w1.defined && w1.value.bits == 0 && w2.defined && w2.value.bits == 0,
               "modular add wraparound 0xFFFFFFFF+1==0 (both engines)");
        // wneg(5) == neg(5) via two different syntactic forms (EVIDENCE)
        SemExpr wneg = e_unary(Op::Neg, e_var("x", 32));
        SemExpr neg  = e_bin(Op::Sub, e_const(0, 32), e_var("x", 32));
        std::map<std::string, Value> env{{"x", Value{5, 32}}};
        auto [n1, n2] = run(wneg, env);
        auto [g1, g2] = run(neg, env);
        bool neg_eq = n1.defined && g1.defined && n1.value.bits == g1.value.bits &&
                      n2.defined && g2.defined && n2.value.bits == g2.value.bits;
        expect(neg_eq, "wneg(5)==neg(5) concrete cross-check (EVIDENCE, not proof)");
        std::cout << "    wneg(5)=0x" << std::hex << n1.value.bits << " neg(5)=0x"
                  << g1.value.bits << std::dec << "\n";
    }

    // --- differential_check: positive, reflexive, negative control --------
    Budget budget; // default: generous step ceiling
    {
        SemExpr x = e_var("x", 32), y = e_var("y", 32);
        expect(differential_check(x, x, 256, budget),
               "differential_check(a,a) reflexive -> true");
        SemExpr add = e_bin(Op::Add, x, y), addc = e_bin(Op::Add, y, x);
        expect(differential_check(add, addc, 256, budget),
               "differential_check add-commutativity -> true (evidence)");
        SemExpr sub = e_bin(Op::Sub, x, y);
        expect(!differential_check(add, sub, 256, budget),
               "differential_check detects non-equivalence -> false");
    }

    // --- fuzz_semantics (comprehensive) -----------------------------------
    std::cout << "-- fuzz_semantics(trials=4000) --\n";
    TestReport rep = fuzz_semantics(4000, budget);
    for (const auto &f : rep.failures) std::cout << "  [fuzz-failure] " << f << "\n";
    expect(rep.failed == 0, "fuzz_semantics: 0 failed / " + std::to_string(rep.passed) + " passed");

    // --- explicit boundary / invalid / exhaustion summary lines -----------
    std::cout << "-- boundary conditions --\n";
    std::cout << "  imask(1)=" << imask(1) << " imask(8)=0x" << std::hex << imask(8)
              << " imask(32)=0x" << imask(32) << " imask(64)=0x" << imask(64)
              << std::dec << "\n";
    {
        // division by zero traps (no crash)
        SemExpr t = e_bin(Op::UDiv, e_const(5, 32), e_const(0, 32));
        MachineState s;
        std::map<std::string, Value> env;
        EvalResult r = dynamo::sem::eval(t, env, s, nullptr);
        expect(!r.defined && s.trapped, "boundary: division-by-zero traps, no crash");
    }
    std::cout << "-- invalid-input handling --\n";
    std::cout << "  malformed sexp/JSON/contract -> rejected via try/catch (see fuzz above)\n";
    std::cout << "-- resource-exhaustion handling --\n";
    {
        Budget tiny; tiny.max_steps = 0;
        SemExpr t = e_bin(Op::Add, e_var("x", 32), e_var("y", 32));
        MachineState s; s.max_steps = tiny.max_steps;
        std::map<std::string, Value> env{{"x", Value{1, 32}}, {"y", Value{2, 32}}};
        EvalResult r = dynamo::sem::eval(t, env, s, nullptr);
        expect(!r.defined && s.budget_exhausted,
               "boundary: tiny max_steps -> undefined + budget_exhausted");
    }

    std::cout << "=== differential evidence is NOT a universal proof (instruction 76) ===\n";
    std::cout << "=== RESULT: " << g_checks << " checks, " << g_fails
              << " failures; fuzz " << rep.passed << " passed / " << rep.failed
              << " failed ===\n";
    if (g_fails == 0 && rep.failed == 0) std::cout << "All pass.\n";
    else std::cout << "FAILURES PRESENT.\n";
    return (g_fails == 0 && rep.failed == 0) ? 0 : 1;
}
