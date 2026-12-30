#ifdef NDEBUG
#undef NDEBUG
#endif
#include <smtlib2/solver.hpp>
#include <smtlib2/incremental_sat.hpp>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <vector>

using namespace smtlib2;

namespace {
using Variables = std::vector<std::string>;

// Validate that a SAT model satisfies every assertion and non-SAT carries no
// model (mirrors tests/solver.cpp::check_model).
void check_model(const SolveResult& result, const Variables& vars,
                  const std::vector<SExpr>& terms) {
    if (result.status != CheckResult::sat) {
        assert(result.model.empty());
        return;
    }
    BoolModel projected;
    for (const auto& name : vars) projected.emplace(name, result.model.at(name));
    assert(projected == result.model);
    for (const auto& term : terms) {
        bool value = false;
        assert(BoolSolver::evaluate(term, result.model, value) && value);
    }
}

// ---------------------------------------------------------------------------
// Test theory plugins for the generic registry / DPLL(T) combination contract.
// ---------------------------------------------------------------------------
class RecordingPlugin : public BooleanTheoryPlugin {
public:
    void assign(int literal, std::size_t) override { trail_.push_back(literal); }
    void backtrack(std::size_t size) override {
        if (size <= trail_.size()) trail_.resize(size);
    }
protected:
    int value_of(int var) const {
        for (int lit : trail_)
            if ((lit < 0 ? -lit : lit) == var) return lit > 0 ? 1 : -1;
        return 0;
    }
    std::vector<int> trail_;
};

// Requires CNF variable `var` to be TRUE. If it is false, conflict explained
// by unit clause {+var}, which is false under a trail with var=false.
class RequireTrue : public RecordingPlugin {
public:
    explicit RequireTrue(int var) : var_(var) {}
    TheoryCheck check(std::vector<int>& explanation) override {
        explanation.clear();
        const int v = value_of(var_);
        if (v == -1) { explanation.push_back(var_); return TheoryCheck::conflict; }
        if (v == 1) return TheoryCheck::consistent;
        return TheoryCheck::incomplete;
    }
    bool construct_model() override { return true; }
private:
    int var_;
};

class AlwaysConsistent : public BooleanTheoryPlugin {
public:
    void assign(int, std::size_t) override {}
    void backtrack(std::size_t) override {}
    TheoryCheck check(std::vector<int>& explanation) override {
        explanation.clear(); return TheoryCheck::consistent;
    }
    bool construct_model() override { return true; }
};

class AlwaysIncomplete : public BooleanTheoryPlugin {
public:
    void assign(int, std::size_t) override {}
    void backtrack(std::size_t) override {}
    TheoryCheck check(std::vector<int>& explanation) override {
        explanation.clear(); return TheoryCheck::incomplete;
    }
    bool construct_model() override { return true; }
};

// conflict with an empty explanation -> must be downgraded to incomplete.
class ConflictEmpty : public BooleanTheoryPlugin {
public:
    void assign(int, std::size_t) override {}
    void backtrack(std::size_t) override {}
    TheoryCheck check(std::vector<int>& explanation) override {
        explanation.clear(); return TheoryCheck::conflict;
    }
    bool construct_model() override { return true; }
};

// conflict whose explanation literal is TRUE under the trail -> invalid.
class ConflictBadLiteral : public BooleanTheoryPlugin {
public:
    void assign(int, std::size_t) override {}
    void backtrack(std::size_t) override {}
    TheoryCheck check(std::vector<int>& explanation) override {
        explanation = {1}; return TheoryCheck::conflict;
    }
    bool construct_model() override { return true; }
};

class ModelFail : public BooleanTheoryPlugin {
public:
    void assign(int, std::size_t) override {}
    void backtrack(std::size_t) override {}
    TheoryCheck check(std::vector<int>& explanation) override {
        explanation.clear(); return TheoryCheck::consistent;
    }
    bool construct_model() override { return false; }
};

// Helper: set up a registry's trails from a complete signed trail, then run
// the combined check with an independent is_false predicate.
struct RegistryRun {
    TheoryCheck tc;
    std::vector<int> explanation;
    bool models;
};
RegistryRun run(TheoryPluginRegistry& r, const std::vector<int>& trail) {
    r.backtrack_all(0);
    std::map<int, int> model;
    for (int lit : trail) {
        r.assign_all(lit, 0);
        model[lit < 0 ? -lit : lit] = lit > 0 ? 1 : -1;
    }
    auto is_false = [&](int lit) {
        auto it = model.find(lit < 0 ? -lit : lit);
        if (it == model.end()) return false;
        return it->second == (lit > 0 ? -1 : 1);
    };
    std::vector<int> expl;
    const TheoryCheck tc = r.check(expl, is_false);
    return {tc, expl, r.construct_models()};
}

// ---------------------------------------------------------------------------
// (2) Generic theory-plugin registry: container + explicit combination contract
// ---------------------------------------------------------------------------
void registry_container_and_combination() {
    // Container semantics: order preserved, null ignored, clear/size/empty.
    TheoryPluginRegistry r;
    assert(r.empty() && r.size() == 0 && r.plugins().empty());
    r.add(nullptr);
    assert(r.empty());
    AlwaysConsistent a, b;
    r.add(&a);
    r.add(&b);
    assert(r.size() == 2 && !r.empty());
    assert(r.plugins()[0] == &a && r.plugins()[1] == &b);
    r.clear();
    assert(r.empty());

    // All consistent -> consistent, models buildable.
    {
        TheoryPluginRegistry x;
        AlwaysConsistent c1, c2;
        x.add(&c1); x.add(&c2);
        auto res = run(x, {1, -2});
        assert(res.tc == TheoryCheck::consistent && res.explanation.empty() && res.models);
    }
    // A single valid conflict wins; explanation is the falsified unit clause.
    {
        TheoryPluginRegistry x;
        RequireTrue req(1);
        x.add(&req);
        auto res = run(x, {-1}); // var1 = false
        assert(res.tc == TheoryCheck::conflict);
        assert(res.explanation == std::vector<int>{1});
    }
    // Conflict wins over a trailing consistent plugin ...
    {
        TheoryPluginRegistry x;
        RequireTrue req(1); AlwaysConsistent c;
        x.add(&req); x.add(&c);
        auto res = run(x, {-1});
        assert(res.tc == TheoryCheck::conflict && res.explanation == std::vector<int>{1});
    }
    // ... and over a leading consistent plugin (first VALID conflict wins).
    {
        TheoryPluginRegistry x;
        AlwaysConsistent c; RequireTrue req(1);
        x.add(&c); x.add(&req);
        auto res = run(x, {-1});
        assert(res.tc == TheoryCheck::conflict && res.explanation == std::vector<int>{1});
    }
    // Valid conflict also wins over incompleteness (a definite impossibility).
    {
        TheoryPluginRegistry x;
        RequireTrue req(1); AlwaysIncomplete inc;
        x.add(&req); x.add(&inc);
        auto res = run(x, {-1});
        assert(res.tc == TheoryCheck::conflict);
    }
    // Any incompleteness (and no conflict) -> incomplete, not a refutation.
    {
        TheoryPluginRegistry x;
        AlwaysConsistent c; AlwaysIncomplete inc;
        x.add(&c); x.add(&inc);
        auto res = run(x, {1});
        assert(res.tc == TheoryCheck::incomplete && res.explanation.empty());
    }
    // Invalid explanations are downgraded to incomplete, NEVER trusted.
    {
        TheoryPluginRegistry x;
        ConflictEmpty ce;
        x.add(&ce);
        auto res = run(x, {1});
        assert(res.tc == TheoryCheck::incomplete && res.explanation.empty());
    }
    {
        TheoryPluginRegistry x;
        ConflictBadLiteral bad;
        x.add(&bad);
        auto res = run(x, {1}); // +1 is TRUE here, so explanation {1} is not false
        assert(res.tc == TheoryCheck::incomplete && res.explanation.empty());
    }
    // construct_models requires EVERY plugin to succeed.
    {
        TheoryPluginRegistry x;
        AlwaysConsistent c; ModelFail mf;
        x.add(&c); x.add(&mf);
        auto res = run(x, {1});
        assert(res.tc == TheoryCheck::consistent && !res.models);
    }
    // First valid conflict's explanation is used (deterministic order).
    {
        TheoryPluginRegistry x;
        RequireTrue r1(1), r2(2); AlwaysConsistent c;
        x.add(&c); x.add(&r1); x.add(&r2);
        auto res = run(x, {-1, -2}); // both false
        assert(res.tc == TheoryCheck::conflict && res.explanation == std::vector<int>{1});
    }
}

// ---------------------------------------------------------------------------
// (2) MULTIPLE plugins participate in one check via CDCLBoolSolver::check.
// ---------------------------------------------------------------------------
void plugin_integration() {
    const CDCLBoolSolver solver;
    // Two consistent plugins, ordinary SAT assertion.
    {
        TheoryPluginRegistry reg;
        AlwaysConsistent c1, c2;
        reg.add(&c1); reg.add(&c2);
        const auto terms = parse("p");
        const auto r = solver.check({"p"}, terms, reg);
        assert(r.status == CheckResult::sat);
        check_model(r, {"p"}, terms);
    }
    // A theory conflict turns a satisfiable-looking model into UNSAT by lemma.
    // (not p) forces var1 false; RequireTrue(1) forbids that combination.
    {
        TheoryPluginRegistry reg;
        RequireTrue req(1);
        reg.add(&req);
        const auto terms = parse("(not p)");
        const auto r = solver.check({"p"}, terms, reg);
        assert(r.status == CheckResult::unsat && r.model.empty());
    }
    // RequireTrue(1) with p true is consistent -> SAT.
    {
        TheoryPluginRegistry reg;
        RequireTrue req(1);
        reg.add(&req);
        const auto terms = parse("p");
        const auto r = solver.check({"p"}, terms, reg);
        assert(r.status == CheckResult::sat);
        check_model(r, {"p"}, terms);
    }
    // Multiple plugins: a conflict in the second plugin still prunes (lemma).
    {
        TheoryPluginRegistry reg;
        AlwaysConsistent c; RequireTrue req(1);
        reg.add(&c); reg.add(&req);
        const auto terms = parse("(not p)");
        const auto r = solver.check({"p"}, terms, reg);
        assert(r.status == CheckResult::unsat);
    }
    // CEGAR: several Boolean models are tried until one satisfies the theory.
    // (or p q) admits p=false,q=true (rejected) then p=true (accepted).
    {
        TheoryPluginRegistry reg;
        RequireTrue req(1);
        reg.add(&req);
        const auto terms = parse("(or p q)");
        const auto r = solver.check({"p", "q"}, terms, reg);
        assert(r.status == CheckResult::sat);
        check_model(r, {"p", "q"}, terms);
        assert(r.model.at("p")); // p forced true by the theory
    }
    // Incompleteness -> unknown, never unsat.
    {
        TheoryPluginRegistry reg;
        AlwaysIncomplete inc;
        reg.add(&inc);
        const auto terms = parse("p");
        const auto r = solver.check({"p"}, terms, reg);
        assert(r.status == CheckResult::unknown && r.model.empty());
    }
    // Invalid conflict explanation -> unknown, never a fake unsat.
    {
        TheoryPluginRegistry reg;
        ConflictEmpty ce;
        reg.add(&ce);
        const auto terms = parse("p");
        const auto r = solver.check({"p"}, terms, reg);
        assert(r.status == CheckResult::unknown && r.model.empty());
    }
    // construct_model failure -> unknown, never a fabricated sat.
    {
        TheoryPluginRegistry reg;
        ModelFail mf;
        reg.add(&mf);
        const auto terms = parse("p");
        const auto r = solver.check({"p"}, terms, reg);
        assert(r.status == CheckResult::unknown && r.model.empty());
    }
    // Single-plugin path (a strict generalization of the single-plugin case).
    {
        TheoryPluginRegistry reg;
        AlwaysConsistent c;
        reg.add(&c);
        const auto terms = parse("p (or p q)");
        const auto r = solver.check({"p", "q"}, terms, reg);
        assert(r.status == CheckResult::sat);
        check_model(r, {"p", "q"}, terms);
    }
}

// Deterministic xorshift formula generator (mirrors tests/solver.cpp).
class Formulas {
public:
    std::uint32_t draw(std::uint32_t n) {
        bits_ ^= bits_ << 13;
        bits_ ^= bits_ >> 17;
        bits_ ^= bits_ << 5;
        return bits_ % n;
    }
    std::string term(unsigned depth) {
        if (!depth || draw(4) == 0) {
            const char* leaves[] = {"a", "b", "c", "d", "|a|", "|a b|", "false", "true"};
            return leaves[draw(8)];
        }
        const char* operations[] = {"not", "and", "or", "xor", "=>", "=", "distinct", "ite"};
        const auto op = draw(8);
        const auto argc = op == 0 ? 1U : op == 7 ? 3U : 2 + draw(4);
        auto result = std::string("(") + operations[op];
        for (unsigned i = 0; i < argc; ++i) result += " " + term(depth - 1);
        return result + ')';
    }
private:
    std::uint32_t bits_ = 0x87cf843bU;
};

// ---------------------------------------------------------------------------
// (1) CDCL learned clauses / 1-UIP: correctness on UNSAT & SAT CNFs, and
//     a differential against the reference truth-table enumerator.
// ---------------------------------------------------------------------------
void cdcl_correctness_and_differential() {
    const BoolSolver bool_solver;
    const CDCLBoolSolver cdcl_solver;
    const ReferenceBoolSolver reference;
    const Variables vars{"d", "a", "c", "a b", "b", "unused"};

    // Explicit UNSAT/SAT cases, including a pigeonhole instance (3 pigeons,
    // 2 holes) that is UNSAT only at a deeper decision level and therefore
    // exercises learned clauses and non-chronological backjumping.
    const char* php =
        "(or a b) (or c d) (or e f) "
        "(or (not a) (not c)) (or (not a) (not e)) (or (not c) (not e)) "
        "(or (not b) (not d)) (or (not b) (not f)) (or (not d) (not f))";
    const Variables php_vars{"a", "b", "c", "d", "e", "f"};
    for (auto* src : {php,
                      "(or p q) (or p (not q)) (or (not p) q) (or (not p) (not q))",
                      "p (not p)", "true false"}) {
        const auto terms = parse(src);
        const CheckResult expected = reference.check({"p", "q", "a", "b", "c", "d", "e", "f"},
                                                     terms).status;
        const auto a = bool_solver.check({"p", "q", "a", "b", "c", "d", "e", "f"}, terms);
        const auto b = cdcl_solver.check({"p", "q", "a", "b", "c", "d", "e", "f"}, terms);
        assert(a.status == b.status);
        assert(b.status == expected);
        (void)php_vars;
    }
    // SAT witnesses from CDCL validate against the original terms.
    const Variables sat_vars{"p", "q", "r", "a", "b", "c"};
    for (auto* src : {"(or p q) (or p (not q))", "(and p (or q r))", "true",
                      "(xor a b c) (not a)"}) {
        const auto terms = parse(src);
        const auto r = cdcl_solver.check(sat_vars, terms);
        assert(r.status == CheckResult::sat);
        check_model(r, sat_vars, terms);
    }

    // Broad differential: BoolSolver, CDCLBoolSolver and the reference
    // enumerator must agree on every formula, with validated SAT models.
    Formulas formulas;
    unsigned sats = 0, unsats = 0;
    for (unsigned test = 0; test < 900; ++test) {
        std::string input;
        const auto length = 1 + formulas.draw(6);
        for (unsigned i = 0; i < length; ++i)
            input += formulas.term(1 + formulas.draw(4)) + ' ';
        const auto assertions = parse(input);
        const auto expected = reference.check(vars, assertions);
        assert(expected.status != CheckResult::unknown);
        const auto old = bool_solver.check(vars, assertions);
        const auto cdl = cdcl_solver.check(vars, assertions);
        assert(old.status == expected.status);
        assert(cdl.status == expected.status);
        check_model(cdl, vars, assertions);
        // Determinism: repeated CDCL check returns the same result/model.
        const auto again = cdcl_solver.check(vars, assertions);
        assert(again.status == cdl.status && again.model == cdl.model);
        sats += cdl.status == CheckResult::sat;
        unsats += cdl.status == CheckResult::unsat;
    }
    assert(sats > 100 && unsats > 100);
}

// Exercise the direct CNF interface used by BV, including non-canonical
// clauses with duplicate literals and both polarities of one variable.
void watched_cnf_differential() {
    using CNF = std::vector<std::vector<int>>;
    constexpr unsigned n = 6;
    Formulas random;
    for (unsigned test = 0; test < 2000; ++test) {
        CNF cnf;
        for (auto count = random.draw(32); count; --count) {
            auto& clause = cnf.emplace_back();
            for (auto size = 1 + random.draw(5); size; --size) {
                const auto v = static_cast<int>(1 + random.draw(n));
                clause.push_back(random.draw(5) < 2 ? -v : v);
            }
        }
        const auto satisfies = [&](const auto& is_true) {
            for (const auto& c : cnf)
                if (std::none_of(c.begin(), c.end(), is_true)) return false;
            return true;
        };
        auto var = [](int l) { return l < 0 ? -l : l; };
        bool possible = false;
        for (unsigned bits = 0; bits < (1u << n) && !possible; ++bits)
            possible = satisfies([&](int l) { return bool(bits & (1u << (var(l) - 1))) == (l > 0); });
        sat_detail::WorkBudget work{100000};
        std::vector<signed char> assignment;
        const auto status = sat_detail::cdcl_search(cnf, n, work, assignment);
        assert(status == (possible ? CheckResult::sat : CheckResult::unsat));
        if (possible) assert(satisfies([&](int l) { return assignment[var(l)] == (l > 0 ? 1 : -1); }));
    }

    // Reverse the clause order relative to propagation order. A full-scan
    // fixpoint would require quadratic work even though there are no decisions.
    constexpr int depth = 4096;
    CNF chain;
    for (int v = depth; v > 1; --v) chain.push_back({1-v, v});
    chain.push_back({1});
    std::vector<signed char> assignment;
    sat_detail::WorkBudget low{100}, high{depth * 12};
    assert(sat_detail::cdcl_search(chain, depth, low, assignment) == CheckResult::unknown);
    assert(sat_detail::cdcl_search(chain, depth, high, assignment) == CheckResult::sat);
    assert(assignment.back() == 1);
    chain.push_back({-depth});
    high = {depth * 12};
    assert(sat_detail::cdcl_search(chain, depth, high, assignment) == CheckResult::unsat);
}

void exact_cnf_trace_and_limits() {
    const CnfClauses split{{1, 1, 2}, {1, -2}, {-1, 2}, {-1, -2}, {3, -3}};
    const auto trace = solve_cnf_cdcl(split, 4);
    assert(trace.status == CnfCdclStatus::unsat && trace.model.empty());
    // Under -1 the first two clauses force both 2 and -2. The learned
    // unit {1} then makes the next two clauses contradict at root level.
    assert((trace.additions == CnfClauses{{1}, {}}));
    assert(trace.stats.conflicts == 2 && trace.stats.learned == trace.additions.size());
    assert(trace.stats.decisions == 1 && trace.stats.backjumps == 1);

    const auto model = solve_cnf_cdcl({{-3, -3}, {1, -1}}, 4);
    assert(model.status == CnfCdclStatus::sat && model.additions.empty());
    assert(model.model == (std::vector<signed char>{0, -1, -1, -1, -1}));
    assert(solve_cnf_cdcl({{}, {0}}, 1).status == CnfCdclStatus::invalid);
    assert(solve_cnf_cdcl({{1}, {-1}, {2}}, 1).status == CnfCdclStatus::invalid);
    assert(solve_cnf_cdcl({{std::numeric_limits<int>::min()}}, 1).status == CnfCdclStatus::invalid);

    auto expect_limited = [&](CnfCdclLimits limits) {
        const auto exhausted = solve_cnf_cdcl(split, 4, limits);
        assert(exhausted.status == CnfCdclStatus::resource_limit);
        assert(exhausted.additions.empty() && exhausted.model.empty());
        assert(exhausted.stats.steps <= limits.max_work);
    };
    auto limits = CnfCdclLimits{};
    limits.max_work = trace.stats.steps - 1; // the terminal empty proof line
    expect_limited(limits);
    limits = CnfCdclLimits{};
    limits.max_clauses = split.size(); // no room to learn a clause
    expect_limited(limits);
    limits = CnfCdclLimits{};
    limits.max_literals = 11; // original literal payload only
    expect_limited(limits);
    limits = CnfCdclLimits{};
    limits.max_decision_depth = 0;
    expect_limited(limits);
    assert(solve_cnf_cdcl({{1}, {-1}}, 1, limits).status == CnfCdclStatus::unsat);
    limits.max_clauses = 2; // The final empty proof clause also occupies a slot.
    const auto no_final_slot = solve_cnf_cdcl({{1}, {-1}}, 1, limits);
    assert(no_final_slot.status == CnfCdclStatus::resource_limit);
    assert(no_final_slot.additions.empty() && no_final_slot.model.empty());
}

// ---------------------------------------------------------------------------
// Regression: existing BoolSolver / IncrementalBoolSolver behavior unchanged.
// ---------------------------------------------------------------------------
void regression_existing_behavior() {
    const BoolSolver bool_solver;
    const ReferenceBoolSolver reference;
    const Variables vars{"p", "q", "r"};
    // BoolSolver::check_certified's result agrees with check(), and any
    // (original-generator) certificate is independently valid.
    for (auto* src : {"(or p q) (or p (not q)) (or (not p) q) (or (not p) (not q))",
                      "p (not p)", "p (or p q)"}) {
        const auto terms = parse(src);
        const auto plain = bool_solver.check(vars, terms);
        const auto certified = bool_solver.check_certified(vars, terms);
        assert(certified.result.status == plain.status);
        if (certified.result.status == CheckResult::unsat && certified.certificate)
            assert(check_unsat_certificate(certified.variables, certified.clauses,
                                           *certified.certificate));
    }
    // IncrementalBoolSolver push/pop/check still works.
    IncrementalBoolSolver inc(vars);
    inc.assert_formula(parse("(or p q)").front());
    inc.push();
    inc.assert_formula(parse("(not p)").front());
    assert(inc.check().status == CheckResult::sat);
    assert(inc.pop(1));
    assert(inc.check().status == CheckResult::sat);
    (void)reference;
}

// ---------------------------------------------------------------------------
// (3) D7 certificate availability + re-check acceptance/rejection + no fakes.
// ---------------------------------------------------------------------------
void certificate_acceptance_and_rejection() {
    const BoolSolver bool_solver;
    const CDCLBoolSolver cdcl_solver;
    const Variables vars{"p", "q"};

    // Independent checker: accept a genuine refutation, reject tampering.
    const auto terms = parse("(or p q) (or p (not q)) (or (not p) q) (or (not p) (not q))");
    const auto good = bool_solver.check_certified(vars, terms);
    assert(good.result.status == CheckResult::unsat && good.certificate);
    assert(check_unsat_certificate(good.variables, good.clauses, *good.certificate));
    assert(!check_unsat_certificate(good.variables, good.clauses, *good.certificate, 0));
    auto bad = *good.certificate;
    bad.preorder.pop_back();
    assert(!check_unsat_certificate(good.variables, good.clauses, bad));
    bad = *good.certificate; bad.preorder.push_back(0);
    assert(!check_unsat_certificate(good.variables, good.clauses, bad));
    bad.preorder = {-1};
    assert(!check_unsat_certificate(good.variables, good.clauses, bad));
    bad.preorder = {std::numeric_limits<int>::max(), 0, 0};
    assert(!check_unsat_certificate(good.variables, good.clauses, bad));
    bad.preorder = {1, 1, 0, 0, 0};
    assert(!check_unsat_certificate(good.variables, good.clauses, bad));
    assert(!check_unsat_certificate(1, {{1}}, UnsatCertificate{{0}}));
    assert(check_unsat_certificate(0, {{}}, UnsatCertificate{{0}}));

    // Every improved-generator certificate is independently valid.
    const char* unsat_sources[] = {
        "p (not p)",
        "true false",
        "(or p q) (or p (not q)) (or (not p) q) (or (not p) (not q))",
        "(and (or p q) (or (not p) q) (or p (not q)) (or (not p) (not q)))",
        "(xor p q) p q",
    };
    for (auto* src : unsat_sources) {
        const auto t = parse(src);
        const auto ex = bool_solver.check_certified_ex(vars, t);
        assert(ex.result.status == CheckResult::unsat);
        if (ex.certificate) {
            assert(ex.variables > 0 && !ex.clauses.empty());
            assert(check_unsat_certificate(ex.variables, ex.clauses, *ex.certificate));
        }
        const auto cd = cdcl_solver.check_certified(vars, t);
        assert(cd.result.status == CheckResult::unsat);
        if (cd.certificate) {
            assert(cd.variables > 0 && !cd.clauses.empty());
            assert(check_unsat_certificate(cd.variables, cd.clauses, *cd.certificate));
        }
    }

    // SAT never yields a certificate (no fabricated proof), and result matches
    // the plain check.
    for (auto* src : {"p", "p (or p q)", "true"}) {
        const auto t = parse(src);
        const auto plain = cdcl_solver.check(vars, t);
        const auto ex = bool_solver.check_certified_ex(vars, t);
        const auto cd = cdcl_solver.check_certified(vars, t);
        assert(plain.status == CheckResult::sat);
        assert(ex.result.status == CheckResult::sat && !ex.certificate);
        assert(cd.result.status == CheckResult::sat && !cd.certificate);
    }

    // Exhausted/incomplete certificate is unavailable, NEVER a fake refutation:
    // with a zero proof budget the search still correctly reports unsat but no
    // certificate is exposed.
    for (std::size_t budget : {std::size_t{0}, std::size_t{1}, std::size_t{2}}) {
        const auto ex = bool_solver.check_certified_ex(vars, terms, budget);
        const auto cd = cdcl_solver.check_certified(vars, terms, budget);
        assert(ex.result.status == CheckResult::unsat);
        assert(cd.result.status == CheckResult::unsat);
        // If any certificate is present it MUST verify; none may be a fake.
        if (ex.certificate)
            assert(check_unsat_certificate(ex.variables, ex.clauses, *ex.certificate));
        if (cd.certificate)
            assert(check_unsat_certificate(cd.variables, cd.clauses, *cd.certificate));
    }
    assert(!bool_solver.check_certified_ex(vars, terms, 0).certificate);
    assert(!cdcl_solver.check_certified(vars, terms, 0).certificate);
}

// D7: the additive improved generator (certificate_ex) makes certificates
// available for MORE UNSAT checks within a bounded proof budget than the
// original certificate() used by BoolSolver::check_certified, without ever
// fabricating a refutation.
void certificate_availability_d7() {
    Variables many;
    for (int i = 0; i < 24; ++i) many.push_back("v" + std::to_string(i));
    const auto t = parse("(or v0 v1) (or v0 (not v1)) (or (not v0) v1) (or (not v0) (not v1))");
    const BoolSolver solver;
    int orig_avail = 0, ex_avail = 0;
    for (std::size_t budget : {std::size_t{30}, std::size_t{60}, std::size_t{120},
                               std::size_t{240}, std::size_t{480}, std::size_t{960},
                               std::size_t{2000}, std::size_t{5000}}) {
        const auto orig = solver.check_certified(many, t, budget);
        const auto ex = solver.check_certified_ex(many, t, budget);
        assert(orig.result.status == CheckResult::unsat);
        assert(ex.result.status == CheckResult::unsat);
        if (orig.certificate) {
            ++orig_avail;
            assert(check_unsat_certificate(orig.variables, orig.clauses, *orig.certificate));
        }
        if (ex.certificate) {
            ++ex_avail;
            assert(check_unsat_certificate(ex.variables, ex.clauses, *ex.certificate));
        }
        // Monotonic availability: improved is never worse at the same budget.
        assert(!orig.certificate || ex.certificate);
    }
    // The improved generator succeeds within these budgets ...
    assert(ex_avail >= 1);
    // ... and is at least as available as the original ...
    assert(ex_avail >= orig_avail);
    // ... and, because it avoids the O(variables) rescans and yields smaller
    // trees, succeeds strictly MORE often within the bounded budgets (D7).
    assert(ex_avail > orig_avail);
}

} // namespace

int main() {
    registry_container_and_combination();
    plugin_integration();
    cdcl_correctness_and_differential();
    watched_cnf_differential();
    exact_cnf_trace_and_limits();
    regression_existing_behavior();
    certificate_acceptance_and_rejection();
    certificate_availability_d7();
    return 0;
}
