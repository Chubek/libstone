// A04 standalone test - depends ONLY on <dynamo/semantic.hpp> + <dynamo/abstract_analysis.hpp>.
// Build (from $DYN):
//   g++ -std=c++20 -O1 -Wall -Wextra -I host/include
//       host/tests/abstract_analysis_test.cpp -o /tmp/a04_test && /tmp/a04_test
#include <dynamo/semantic.hpp>
#include <dynamo/abstract_analysis.hpp>

#include <cassert>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>

using namespace dynamo::sem;
using namespace dynamo::sem::a04;

static int g_pass = 0;
static void PASS(const std::string &name) {
    ++g_pass;
    std::cout << "PASS " << name << "\n";
}
static void CHECK(bool cond, const std::string &name) {
    if (!cond) {
        std::cerr << "FAIL " << name << "\n";
        std::abort();
    }
    PASS(name);
}

static std::string read_file(const std::string &path) {
    std::ifstream f(path);
    if (!f) return {};
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

static SemanticModel load_wave_model() {
    const char *candidates[] = {
        "examples/09-wave-dialect/dialect.sem.json",
        "../examples/09-wave-dialect/dialect.sem.json",
        "/mnt/nvme/dynamo-wt/run-20261203-090625-1460716/A04/cornerstone/Dynamo/examples/09-wave-dialect/dialect.sem.json",
    };
    for (const char *p : candidates) {
        std::string text = read_file(p);
        if (!text.empty()) {
            SemanticModel m = SemanticModel::from_json(text);
            if (m.find("wadd")) return m;
        }
    }
    std::cerr << "FAIL could not load examples/09-wave-dialect/dialect.sem.json\n";
    std::abort();
}

int main() {
    SemanticModel model = load_wave_model();
    Budget budget; // generous default budget

    // ------------------------------------------------------------------
    // 1. analyze("wadd", {a=2,b=3}, Constant) -> fact "r" == "5",
    //    derived purely from the operation's SemExpr via sem::eval.
    // ------------------------------------------------------------------
    {
        std::map<std::string, Value> in;
        in["a"] = Value{2, 32};
        in["b"] = Value{3, 32};
        AnalysisResult r = analyze(model, "wadd", in, LatticeKind::Constant, budget);
        CHECK(r.status == AnalysisStatus::Complete, "wadd analyze status Complete");
        CHECK(r.facts.count("r") && r.facts.at("r") == "5",
              "wadd {a=2,b=3} derives r==5 from semantics");
        std::cout << "    facts[r]=" << r.facts.at("r")
                  << " iterations=" << r.iterations << "\n";
    }
    {
        std::map<std::string, Value> in;
        in["a"] = Value{10, 32};
        in["b"] = Value{7, 32};
        AnalysisResult r = analyze(model, "wadd", in, LatticeKind::Constant, budget);
        CHECK(r.facts.count("r") && r.facts.at("r") == "17",
              "wadd {a=10,b=7} derives r==17 (different constant)");
    }

    // ------------------------------------------------------------------
    // 2. transfer: Add(Const 4, Const 5) -> "9"; unknown Var -> Top.
    // ------------------------------------------------------------------
    {
        SemExpr add = e_bin(Op::Add, e_const(4, 32), e_const(5, 32));
        AbstractValue v = transfer(add, {}, LatticeKind::Constant);
        CHECK(!v.top && !v.bottom && v.repr == "9",
              "transfer Add(4,5) Constant -> 9");
    }
    {
        SemExpr add = e_bin(Op::Add, e_const(4, 32), e_var("x", 32));
        AbstractValue v = transfer(add, {}, LatticeKind::Constant);
        CHECK(v.top && !v.bottom,
              "transfer Add(4, unknown Var) -> Top (conservative)");
    }

    // ------------------------------------------------------------------
    // 3. Interval lattice: transfer yields an interval hull; join is hull.
    // ------------------------------------------------------------------
    {
        SemExpr add = e_bin(Op::Add, e_const(4, 32), e_const(5, 32));
        AbstractValue v = transfer(add, {}, LatticeKind::Interval);
        CHECK(!v.top && !v.bottom && v.repr == "[9,9]",
              "transfer Add(4,5) Interval -> point interval [9,9]");
    }
    {
        // Range operands -> interval hull of summed bounds (no modular wrap).
        std::map<std::string, AbstractValue> env;
        env["a"] = AbstractValue{"[1,3]", false, false};
        env["b"] = AbstractValue{"[10,20]", false, false};
        SemExpr add = e_bin(Op::Add, e_var("a", 32), e_var("b", 32));
        AbstractValue v = transfer(add, env, LatticeKind::Interval);
        CHECK(!v.top && !v.bottom && v.repr == "[11,23]",
              "transfer Add([1,3],[10,20]) Interval -> hull [11,23]");
    }
    {
        AbstractValue a{"[4,4]", false, false};
        AbstractValue b{"[5,5]", false, false};
        AbstractValue j = join(a, b, LatticeKind::Interval);
        CHECK(!j.top && !j.bottom && j.repr == "[4,5]",
              "Interval join([4,4],[5,5]) -> hull [4,5]");
    }

    // ------------------------------------------------------------------
    // 4. KnownBits join: only agreeing bit facts survive.
    // ------------------------------------------------------------------
    {
        AbstractValue a{"1100", false, false}; // width 4: {12}
        AbstractValue b{"1000", false, false}; // width 4: {8}
        AbstractValue j = join(a, b, LatticeKind::KnownBits);
        CHECK(!j.top && !j.bottom && j.repr == "1?00",
              "KnownBits join(1100,1000) -> 1?00");
        AbstractValue k = join(AbstractValue{"1100", false, false},
                               AbstractValue{"0011", false, false},
                               LatticeKind::KnownBits);
        CHECK(k.top, "KnownBits join of disjoint bit facts -> Top");
    }

    // ------------------------------------------------------------------
    // 5. Budget exhaustion -> Partial/Unknown, NOT a bogus constant.
    // ------------------------------------------------------------------
    {
        Budget tiny;
        tiny.max_steps = 1; // far too small to even evaluate the 3-node wadd tree
        std::map<std::string, Value> in;
        in["a"] = Value{2, 32};
        in["b"] = Value{3, 32};
        AnalysisResult r = analyze(model, "wadd", in, LatticeKind::Constant, tiny);
        CHECK(r.status == AnalysisStatus::Partial || r.status == AnalysisStatus::Unknown,
              "budget exhaustion -> Partial/Unknown (not Complete)");
        CHECK(r.facts.count("r") && r.facts.at("r") != "5",
              "budget exhaustion never reports a bogus precise constant");
        std::cout << "    exhausted status=" << static_cast<int>(r.status)
                  << " facts[r]=" << r.facts.at("r") << "\n";
    }

    // ------------------------------------------------------------------
    // 6. converges: simple converging transfer + widening case.
    // ------------------------------------------------------------------
    {
        SemExpr simple = e_bin(Op::Add, e_const(4, 32), e_const(5, 32));
        CHECK(converges(simple, LatticeKind::Constant, budget),
              "converges(simple constant expression) -> true");

        // Self-incrementing slot: an ascending chain tamed by widening.
        SemExpr widening = e_seq({
            e_state_write("x",
                e_bin(Op::Add, e_state_read("x", 32), e_const(1, 32))),
        });
        CHECK(converges(widening, LatticeKind::Interval, budget),
              "converges(widening of ascending interval chain) -> true");
        CHECK(converges(widening, LatticeKind::Constant, budget),
              "converges(widening in Constant lattice) -> true");
    }

    // ------------------------------------------------------------------
    // 7. Determinism: analyze twice -> identical facts.
    // ------------------------------------------------------------------
    {
        std::map<std::string, Value> in;
        in["a"] = Value{2, 32};
        in["b"] = Value{3, 32};
        AnalysisResult r1 = analyze(model, "wadd", in, LatticeKind::Constant, budget);
        AnalysisResult r2 = analyze(model, "wadd", in, LatticeKind::Constant, budget);
        CHECK(r1.facts == r2.facts && r1.status == r2.status &&
              r1.iterations == r2.iterations,
              "analyze is deterministic (identical facts twice)");
    }

    // ------------------------------------------------------------------
    // 8. Extra soundness: division by zero folds to Top (trap), not a value.
    // ------------------------------------------------------------------
    {
        SemExpr div = e_bin(Op::UDiv, e_const(8, 32), e_const(0, 32));
        AbstractValue v = transfer(div, {}, LatticeKind::Constant);
        CHECK(v.top, "transfer UDiv(8,0) -> Top (trap is unknown, not a value)");
    }

    // ------------------------------------------------------------------
    // 9. Generic derivation: several DISTINCT operations are analysed by the
    //    same engine, purely from their SemExpr semantics (no opcode catalogue).
    // ------------------------------------------------------------------
    {
        auto run = [&](std::string_view op, std::map<std::string, Value> in) {
            return analyze(model, op, in, LatticeKind::Constant, budget);
        };
        CHECK(run("wsub", {{"a", Value{10, 32}}, {"b", Value{3, 32}}}).facts.at("r") == "7",
              "wsub {a=10,b=3} -> r==7 (derived from Sub semantics)");
        CHECK(run("wmul", {{"a", Value{6, 32}}, {"b", Value{7, 32}}}).facts.at("r") == "42",
              "wmul {a=6,b=7} -> r==42 (derived from Mul semantics)");
        CHECK(run("wselect", {{"cond", Value{1, 1}}, {"t", Value{7, 32}},
                              {"f", Value{9, 32}}}).facts.at("r") == "7",
              "wselect cond=1 -> r==t==7 (derived from Select semantics)");
        CHECK(run("wzext", {{"x", Value{5, 32}}}).facts.at("r") == "5",
              "wzext {x=5} -> r==5 (derived from Zext semantics)");
        CHECK(run("wload", {{"addr", Value{0, 32}}}).facts.at("r") == "Top",
              "wload -> r==Top (unknown memory is conservative)");
    }

    std::cout << "ALL " << g_pass << " CHECKS PASSED\n";
    return 0;
}
