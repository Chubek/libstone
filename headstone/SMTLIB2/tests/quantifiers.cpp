#ifdef NDEBUG
#undef NDEBUG
#endif
// Standalone test for the opt-in smtlib2::quant bounded-instantiation fragment.
// Build (from the SMTLIB2 root):
//   c++ -std=c++17 -O1 -Iinclude tests/quantifiers.cpp -o /tmp/q && /tmp/q
//   clang++ -std=c++17 -O1 -fsanitize=address,undefined -Iinclude tests/quantifiers.cpp -o /tmp/q_san && /tmp/q_san
#include <smtlib2/quantifiers.hpp>
#include <cassert>
#include <cstdint>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

// Bring in smtlib2::Integer plus the smtlib2::quant public API. quant::Status
// is its OWN enum (not CheckResult), in the unique namespace smtlib2::quant.
using namespace smtlib2;
using namespace smtlib2::quant;

template <class Exception, class Function>
void expect_throw(Function f) {
    bool caught = false;
    try { f(); } catch (const Exception&) { caught = true; }
    assert(caught);
}

// ---- concise problem builders ---------------------------------------------
static Assertion uni(std::vector<std::string> vars, std::vector<Clause> body) {
    return Assertion{Quantifier::forall, std::move(vars), std::move(body)};
}
static Assertion grd(std::vector<Clause> body) {
    return Assertion{Quantifier::forall, {}, std::move(body)};
}
static Assertion exi(std::vector<std::string> vars, std::vector<Clause> body) {
    return Assertion{Quantifier::exists, std::move(vars), std::move(body)};
}
// (forall x. P(x)) AND (not P(0)) over domain {0,1}. This is UNSAT when the
// finite domain is fully enumerated; used for the critical "incomplete
// instantiation -> unknown, never unsat" checks.
static Problem pred_unsat() {
    return Problem{{Integer(0), Integer(1)}, {
        uni({"x"}, {Clause{pos(pred("P", {var("x")}))}}),
        grd({Clause{neg(pred("P", {con(0)}))}}),
    }};
}

// ---- fully independent brute-force oracle (no solver internals) -----------
// This evaluates the ORIGINAL quantified formula directly over the finite
// domain (all tuples) and all propositional assignments to ground predicate
// atoms. It shares no code with the solver's reduced-CNF search or ground
// instantiation, so it is a genuine independent cross-check.
namespace {
using Env = std::map<std::string, Integer>;

Env make_env(const std::vector<std::string>& vars,
             const std::vector<Integer>& domain,
             const std::vector<std::size_t>& idx) {
    Env e;
    for (std::size_t i = 0; i < vars.size(); ++i) e[vars[i]] = domain[idx[i]];
    return e;
}
bool adv_idx(std::vector<std::size_t>& idx, std::size_t D) {
    for (std::size_t i = 0; i < idx.size(); ++i) {
        if (idx[i] + 1 < D) { ++idx[i]; return true; }
        idx[i] = 0;
    }
    return false;
}
bool adv_bits(std::vector<bool>& bits) {
    for (std::size_t i = 0; i < bits.size(); ++i) {
        if (!bits[i]) { bits[i] = true; return true; }
        bits[i] = false;
    }
    return false;
}
template <class F>
void for_tuples(const std::vector<std::string>& vars,
                const std::vector<Integer>& domain, F fn) {
    std::vector<std::size_t> idx(vars.size(), 0);
    for (;;) {
        fn(make_env(vars, domain, idx));
        if (!adv_idx(idx, domain.size())) break;
    }
}
Integer term_value(const Term& t, const Env& e) {
    return t.kind == TermKind::constant ? t.value : e.at(t.name);
}
std::string key_of(const std::string& name, const std::vector<Integer>& args) {
    std::string s = name;
    for (const auto& a : args) s += "#" + a.to_string();
    return s;
}

std::vector<std::string> oracle_keys(const Problem& p) {
    std::set<std::string> keys;
    for (const auto& a : p.assertions)
        for_tuples(a.vars, p.domain, [&](const Env& e) {
            for (const auto& clause : a.body)
                for (const auto& lit : clause)
                    if (lit.atom.kind == AtomKind::pred) {
                        std::vector<Integer> args;
                        for (const auto& t : lit.atom.args) args.push_back(term_value(t, e));
                        keys.insert(key_of(lit.atom.name, args));
                    }
        });
    return std::vector<std::string>(keys.begin(), keys.end());
}

bool oracle_satisfies(const Problem& p, const std::map<std::string, bool>& model) {
    bool all = true;
    for (const auto& a : p.assertions)
        for_tuples(a.vars, p.domain, [&](const Env& e) {
            for (const auto& clause : a.body) {
                bool satisfied = false;
                for (const auto& lit : clause) {
                    bool atom;
                    if (lit.atom.kind == AtomKind::eq) {
                        atom = term_value(lit.atom.args[0], e) ==
                               term_value(lit.atom.args[1], e);
                    } else {
                        std::vector<Integer> args;
                        for (const auto& t : lit.atom.args) args.push_back(term_value(t, e));
                        auto it = model.find(key_of(lit.atom.name, args));
                        atom = (it == model.end()) ? false : it->second;
                    }
                    if (lit.positive ? atom : !atom) { satisfied = true; break; }
                }
                if (!satisfied) all = false;
            }
        });
    return all;
}

Status oracle(const Problem& p) {
    const std::vector<std::string> keys = oracle_keys(p);
    std::vector<bool> bits(keys.size(), false);
    for (;;) {
        std::map<std::string, bool> model;
        for (std::size_t i = 0; i < keys.size(); ++i) model[keys[i]] = bits[i];
        if (oracle_satisfies(p, model)) return Status::sat;
        if (!adv_bits(bits)) break;
    }
    return Status::unsat;
}
} // namespace

int main() {
    // 1. Universal SAT, trivially true (x = x) over a 3-value finite domain.
    //    FINITE-DOMAIN COMPLETE case -> sat allowed.
    {
        Problem p{{Integer(0), Integer(1), Integer(2)}, {
            uni({"x"}, {Clause{pos(eq(var("x"), var("x")))}}),
        }};
        auto r = solve(p);
        assert(r.status == Status::sat);
        assert(r.instantiation_complete);   // finite domain fully enumerated
        assert(r.instances == 3);
        assert(r.model.empty());
        assert(!r.reason.empty());
        assert(check_model(p, r.model));    // independent model checker
    }

    // 2. Universal UNSAT from structural equality: forall x in {0,1}. x = 0.
    //    FINITE-DOMAIN COMPLETE case -> unsat allowed (full exhaustion).
    {
        Problem p{{Integer(0), Integer(1)}, {
            uni({"x"}, {Clause{pos(eq(var("x"), con(0)))}}),
        }};
        auto r = solve(p);
        assert(r.status == Status::unsat);
        assert(r.instantiation_complete);
        assert(check_certificate(p, r.certificate));
        assert(r.certificate.violated.size() == 1); // m == 0 -> 1 assignment
        assert(!check_model(p, {}));                // no model exists
        // Tampered / truncated / over-long certificates are rejected.
        auto c = r.certificate; c.violated.push_back(0);
        assert(!check_certificate(p, c));
        c = r.certificate; c.violated[0] = 999;
        assert(!check_certificate(p, c));
        c = r.certificate; c.violated.clear();
        assert(!check_certificate(p, c));
        assert(!check_certificate(p, Certificate{}));
    }

    // 3. Universal SAT requiring a predicate model, plus BOGUS MODEL REJECTION.
    //    forall x in {0,1}. (x = 0 OR P(x)).
    {
        Problem p{{Integer(0), Integer(1)}, {
            uni({"x"}, {Clause{pos(eq(var("x"), con(0))),
                               pos(pred("P", {var("x")}))}}),
        }};
        auto r = solve(p);
        assert(r.status == Status::sat);
        assert(check_model(p, r.model));
        AtomKey k1{"P", {Integer(1)}};
        assert(r.model.at(k1) == true);
        Model wrong = r.model; wrong[k1] = false;
        assert(!check_model(p, wrong));   // violates the x=1 instance
        assert(!check_model(p, {}));      // empty model rejected
    }

    // 4. Universal UNSAT requiring predicate reasoning.
    //    (forall x. P(x)) AND (not P(0)).
    {
        Problem p = pred_unsat();
        auto r = solve(p);
        assert(r.status == Status::unsat);
        assert(r.instances == 3); // 2 tuples + 1 ground
        assert(r.certificate.violated.size() == 4); // 2 atoms -> 4 assignments
        assert(check_certificate(p, r.certificate));
        auto c = r.certificate; c.violated.pop_back();
        assert(!check_certificate(p, c)); // truncated
        c = r.certificate; c.violated[2] = 2; // wrong "first violated" index
        assert(!check_certificate(p, c));
    }

    // 5. CRITICAL SOUNDNESS CASE: INCOMPLETE INSTANTIATION NEVER YIELDS UNSAT.
    //    pred_unsat() is UNSAT with a complete instantiation; a budget that
    //    cannot enumerate all tuples MUST return unknown, NOT unsat (nor sat).
    //    An UNSAT subset of ground instances is NEVER used to fabricate unsat.
    {
        auto full = solve(pred_unsat());
        assert(full.status == Status::unsat); // control: complete -> unsat

        Config too_few_instances;
        too_few_instances.max_instances = 2; // needs 3
        auto r = solve(pred_unsat(), too_few_instances);
        assert(r.status == Status::unknown);
        assert(r.status != Status::unsat); // the whole point
        assert(r.status != Status::sat);
        assert(!r.instantiation_complete); // NOT fully enumerated
        assert(r.model.empty() && r.certificate.violated.empty());
        assert(!r.reason.empty());

        // Exactly enough budget is complete and decides UNSAT.
        Config enough;
        enough.max_instances = 3;
        assert(solve(pred_unsat(), enough).status == Status::unsat);

        // An exhausted ground-search / instantiation work budget is also only
        // unknown, never a refutation, even for a genuinely UNSAT problem.
        Config tiny_work;
        tiny_work.max_work = 2;
        auto w = solve(pred_unsat(), tiny_work);
        assert(w.status == Status::unknown);
        assert(w.status != Status::unsat);
        assert(!w.instantiation_complete);
    }

    // 5b. INCOMPLETE INSTANTIATION ALSO NEVER YIELDS SAT. A satisfiable
    //     problem whose full enumeration does not fit the budget returns
    //     unknown (we do NOT do partial-instantiation sat).
    {
        Problem p{{Integer(0), Integer(1), Integer(2)}, {
            uni({"x"}, {Clause{pos(pred("P", {var("x")}))}}),
        }};
        assert(solve(p).status == Status::sat); // control: complete -> sat
        Config incomplete;
        incomplete.max_instances = 2; // needs 3
        auto r = solve(p, incomplete);
        assert(r.status == Status::unknown);
        assert(r.status != Status::sat);
        assert(r.model.empty());
    }

    // 6. Two-variable universal instantiation (|D|^2 tuples) + UNSAT.
    {
        Problem p{{Integer(0), Integer(1)}, {
            uni({"x", "y"}, {Clause{pos(pred("R", {var("x"), var("y")}))}}),
            grd({Clause{neg(pred("R", {con(1), con(0)}))}}),
        }};
        auto r = solve(p);
        assert(r.status == Status::unsat);
        assert(r.instances == 5); // 4 tuples + 1 ground
        assert(check_certificate(p, r.certificate));
        Config incomplete;
        incomplete.max_instances = 4; // needs 5
        auto inc = solve(p, incomplete);
        assert(inc.status == Status::unknown);
        assert(inc.status != Status::unsat);
    }

    // 7. Model must satisfy EVERY ground instance (partial / bogus model
    //    rejected by the independent checker).
    {
        Problem p{{Integer(0), Integer(1), Integer(2)}, {
            uni({"x"}, {Clause{pos(pred("P", {var("x")}))}}),
        }};
        auto r = solve(p);
        assert(r.status == Status::sat);
        assert(r.model.size() == 3);
        for (const auto& kv : r.model) assert(kv.second == true);
        assert(check_model(p, r.model));
        Model partial;
        partial[AtomKey{"P", {Integer(0)}}] = true;
        assert(!check_model(p, partial)); // only 1 of 3 instances satisfied
        Model bogus = r.model;
        bogus[AtomKey{"P", {Integer(2)}}] = false; // break the x=2 instance
        assert(!check_model(p, bogus));
    }

    // 8. Existential-only and mixed-quantifier problems -> unknown (never
    //    sat/unsat), and their independent checkers decline to certify.
    {
        Problem existential{{Integer(0), Integer(1)}, {
            exi({"x"}, {Clause{pos(pred("P", {var("x")}))}}),
        }};
        auto e = solve(existential);
        assert(e.status == Status::unknown);
        assert(!e.instantiation_complete);
        assert(!e.reason.empty());
        assert(!check_model(existential, {}));
        assert(!check_certificate(existential, {}));

        // Even a trivially-true existential is not decided.
        Problem trivial_existential{{Integer(0), Integer(1)}, {
            exi({"x"}, {Clause{pos(eq(var("x"), var("x")))}}),
        }};
        assert(solve(trivial_existential).status == Status::unknown);

        Problem mixed = existential;
        mixed.assertions.push_back(
            uni({"y"}, {Clause{pos(pred("Q", {var("y")}))}}));
        auto m = solve(mixed);
        assert(m.status == Status::unknown);
        assert(m.status != Status::unsat && m.status != Status::sat);
    }

    // 9. Malformed problems are ERRORS (std::invalid_argument), NOT unknown.
    //    `unknown` is distinct from errors.
    {
        expect_throw<std::invalid_argument>([] {
            Problem p; solve(p); // empty domain
        });
        expect_throw<std::invalid_argument>([] {
            Problem p{{Integer(1), Integer(1)}, {}}; solve(p); // duplicate
        });
        expect_throw<std::invalid_argument>([] {
            Atom eq_atom; eq_atom.kind = AtomKind::eq;
            eq_atom.args.push_back(con(0)); // eq needs 2 args
            Problem p{{Integer(0)}, {grd({Clause{pos(eq_atom)}})}};
            solve(p);
        });
        expect_throw<std::invalid_argument>([] {
            // a ground assertion may not reference an unbound variable
            Problem p{{Integer(0)}, {
                grd({Clause{pos(pred("P", {var("x")}))}}),
            }};
            solve(p);
        });
        expect_throw<std::invalid_argument>([] {
            Problem p{{Integer(0)}, {
                uni({"x", "x"}, {Clause{pos(eq(var("x"), con(0)))}}),
            }};
            solve(p); // duplicate bound variable
        });
        // Checkers validate too.
        expect_throw<std::invalid_argument>([] {
            Problem p; check_model(p, {});
        });
    }

    // 10. Results are deterministic per-instance: solving the same problem
    //     twice yields identical status/model/certificate.
    {
        auto a = solve(pred_unsat());
        auto b = solve(pred_unsat());
        assert(a.status == b.status);
        assert(a.model == b.model);
        assert(a.certificate.violated == b.certificate.violated);
        assert(a.instances == b.instances);
    }

    // 11. Differential oracle: many small universal/ground problems checked
    //     against an independent brute-force evaluator of the ORIGINAL formula.
    {
        std::uint64_t seed = 0x9e3779b97f4a7c15ULL;
        auto rnd = [&]() {
            seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
            return static_cast<unsigned>(seed >> 33);
        };
        const std::vector<Integer> domain{Integer(0), Integer(1)};
        for (int iter = 0; iter < 500; ++iter) {
            const unsigned n_assertions = 1 + rnd() % 2;
            Problem p;
            p.domain = domain;
            for (unsigned ai = 0; ai < n_assertions; ++ai) {
                const unsigned kind = rnd() % 3;
                std::vector<std::string> vars;
                if (kind == 1) vars = {"x"};
                else if (kind == 2) vars = {"x", "y"};
                // else ground (vars empty)
                std::vector<Term> pool;
                if (!vars.empty()) {
                    pool.push_back(var(vars[0]));
                    if (vars.size() > 1) pool.push_back(var(vars[1]));
                }
                pool.push_back(con(0));
                pool.push_back(con(1));
                auto pick = [&]() -> Term { return pool[rnd() % pool.size()]; };

                std::vector<Clause> body;
                const unsigned n_clauses = 1 + rnd() % 2;
                for (unsigned c = 0; c < n_clauses; ++c) {
                    Clause clause;
                    const unsigned n_lits = 1 + rnd() % 3;
                    for (unsigned l = 0; l < n_lits; ++l) {
                        Atom atom;
                        if (rnd() % 2 == 0) {
                            atom = eq(pick(), pick());
                        } else {
                            atom = pred(rnd() % 2 ? "P" : "Q", {pick()});
                        }
                        clause.push_back((rnd() % 2) ? pos(atom) : neg(atom));
                    }
                    body.push_back(std::move(clause));
                }
                p.assertions.push_back(Assertion{Quantifier::forall, vars, std::move(body)});
            }

            const Status expected = oracle(p);
            Config generous;
            generous.max_instances = 100000;
            generous.max_work = 1000000;
            const auto r = solve(p, generous);
            assert(r.status == expected); // never unknown for these small inputs
            assert(r.instantiation_complete);
            if (r.status == Status::sat) {
                assert(check_model(p, r.model));
            } else {
                assert(check_certificate(p, r.certificate));
            }
        }
    }

    return 0;
}
