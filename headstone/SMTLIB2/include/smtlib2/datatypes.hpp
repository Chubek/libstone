#pragma once
// Standalone, opt-in datatype theory solver. NOT wired into smtlib2.hpp / Session.
// The entire public API lives in the unique namespace smtlib2::datatypes so it
// cannot collide with the other opt-in theory headers.
// Only dependency: arithmetic.hpp (for the standalone convention) + C++17 stdlib.
#include "arithmetic.hpp"
#include <cstddef>
#include <string>
#include <utility>
#include <vector>
#include <algorithm>
#include <map>

namespace smtlib2::datatypes {

/// @implstring Standalone, opt-in decision procedure for the theory of
/// algebraic datatypes over FINITE GROUND terms. NOT wired into smtlib2.hpp /
/// Session; the whole public API lives in namespace smtlib2::datatypes,
/// includes only arithmetic.hpp + the C++17 standard library and defines its
/// own DatatypesStatus. Header-only, ODR-safe (all free functions inline,
/// per-instance state, no global mutable state), deterministic.
///
/// DECLARATIONS: DatatypesEnv declares datatype sorts first (ids handed out up
/// front) then constructors referencing any declared sort, so MUTUALLY
/// RECURSIVE sorts are supported. Each constructor owns ordered selectors;
/// each selector records its owning constructor, field index and result sort.
/// Constructors/selectors/testers are exposed as constructor `sym`, selector
/// `sym`, and `is_true`/`is_false` tester literals (`b` = tested ctor id).
///
/// DECIDED FRAGMENT (conjunctions only): ground equalities `t1 = t2`,
/// disequalities `t1 != t2`, and positive/negative tester literals `is-C(t)` /
/// `!is-C(t)`, where ground terms are built from variables (0-ary constants),
/// constructor applications, and selector applications over the declared
/// datatypes. Decision procedure = congruence closure saturated with the
/// datatype axioms: congruence for constructor/selector applications,
/// injectivity of equal constructors, constructor disjointness (distinct
/// constructors of one sort can never be equal), selector reduction
/// `sel_j(C(a..)) = a_j`, tester constraints, and ACYCLICITY (occurs check):
/// a closed walk in the immediate-subterm graph of the saturated classes means
/// a finite constructor term would be a proper subterm of itself, which the
/// well-founded (finite, initial) term algebra forbids, so e.g.
/// `x = cons(a, x)` is UNSAT. Acyclicity is decided as UNSAT with an
/// independently re-checkable certificate that describes the closed walk; its
/// checker re-derives the classes and verifies every edge is a genuine
/// constructor-argument subterm link forming a closed loop. UNSAT is reported
/// ONLY when an independently re-checkable certificate is accepted; SAT is
/// reported ONLY when an independent finite constructor-term model checker
/// validates a model against ALL assertions.
///
/// UNSUPPORTED -> `unknown` (never sat/unsat, never an error):
///   - a selector whose argument's congruence class exposes an explicit
///     constructor application of a DIFFERENT constructor ("selector applied to
///     wrong constructor");
///   - a selector whose argument's class exposes NO constructor application at
///     all (undetermined / "unground" selector);
///   - uninhabited sorts (no finite ground term exists);
///   - structurally ill-formed problems, and explicit work-budget exhaustion;
///   - disjunctions, negation (other than negated testers), quantifiers,
///     non-ground terms, other theories, and combinations with them.
/// Occurs-check CYCLES are NOT in this list: they are decided UNSAT (above).
/// Resource exhaustion and incomplete model searches NEVER masquerade as
/// `unsat`; an unvalidated model NEVER masquerades as `sat`.
///
/// LIMITS / SOUNDNESS: the procedure is SOUND, not claimed complete. It never
/// reports `sat` without a model validated by check_datatypes_model, never
/// reports `unsat` without a certificate accepted by
/// check_datatypes_certificate, and reports `unknown` for everything else.
/// UNSAT contradictions derivable by the saturated axioms (disjointness,
/// injectivity, congruence, selector reduction, tester conflicts, and
/// occurs-check/acyclicity cycles) are decided; but some SATISFIABLE inputs
/// may still return `unknown`: an uninhabited sort, a finite sort with more
/// distinct equivalence classes than distinct constructor terms (pigeonhole
/// coloring), or a model-construction value collision unresolved within the
/// bounded offset retries. Such incompleteness is always `unknown`, never a
/// fabricated `sat`/`unsat`. All declared datatypes are assumed well-founded
/// (finite free term algebra) for both SAT model construction and the
/// acyclicity UNSAT argument. The UNSAT certificate is a reduced assertion
/// core plus a contradiction descriptor (for a cycle: the ordered subterm
/// edges of a closed walk); the checker re-derives the saturated classes from
/// the core alone (it never consults solve()) and verifies every contradiction
/// by local reasoning over those sound classes, not by trusting the saturation
/// kernel's conflict flag.
///
/// API: solve_datatypes(problem, max_work) -> DatatypesResult{status, model,
/// certificate}; check_datatypes_model(problem, model, max_work) -> bool;
/// check_datatypes_certificate(problem, certificate, max_work) -> bool.
/// Build with DatatypesProblem::{var, ctor, sel, assert_eq, assert_neq,
/// assert_is_true, assert_is_false}.

// Standalone status: unknown is a first-class, distinct answer (never an error).
enum class DatatypesStatus { sat, unsat, unknown };

// A finite ground constructor term (a value in the initial/free term algebra).
struct DtValue {
    int ctor = -1;                // constructor id, or -1 for an uninitialised value
    std::vector<DtValue> args;    // children, one per constructor selector
};
inline bool operator==(const DtValue& a, const DtValue& b) {
    if (a.ctor != b.ctor || a.args.size() != b.args.size()) return false;
    for (std::size_t i = 0; i < a.args.size(); ++i)
        if (!(a.args[i] == b.args[i])) return false;
    return true;
}
inline bool operator!=(const DtValue& a, const DtValue& b) { return !(a == b); }

// Declaration environment. Datatypes are declared first (ids handed out up
// front), then constructors may refer to any declared datatype, which permits
// mutually recursive sorts. Each constructor owns an ordered list of selectors;
// each selector records its owning constructor, its field index and result sort.
struct DatatypesEnv {
    struct Sel { std::string name; int ctor; int index; int sort; };
    struct Ctor { std::string name; int datatype; std::vector<int> sel_ids; };
    std::vector<std::string> datatype_names;
    std::vector<Ctor> ctors;   // ctor id -> Ctor
    std::vector<Sel> sels;     // sel id -> Sel

    int add_datatype(std::string name) {
        int id = static_cast<int>(datatype_names.size());
        datatype_names.push_back(std::move(name));
        return id;
    }
    // selectors: vector of (selector name, argument datatype id).
    int add_ctor(std::string name, int datatype,
                 std::vector<std::pair<std::string, int>> selectors) {
        int cid = static_cast<int>(ctors.size());
        Ctor c; c.name = std::move(name); c.datatype = datatype;
        for (auto& s : selectors) {
            int sid = static_cast<int>(sels.size());
            sels.push_back(Sel{std::move(s.first), cid,
                               static_cast<int>(c.sel_ids.size()), s.second});
            c.sel_ids.push_back(sid);
        }
        ctors.push_back(std::move(c));
        return cid;
    }
    int datatype_count() const { return static_cast<int>(datatype_names.size()); }
    int ctor_count() const { return static_cast<int>(ctors.size()); }
    int sel_count() const { return static_cast<int>(sels.size()); }
    int ctor_datatype(int cid) const {
        return (cid >= 0 && cid < ctor_count()) ? ctors[cid].datatype : -1;
    }
    // All constructor ids belonging to a datatype, in declaration order.
    std::vector<int> ctors_of(int datatype) const {
        std::vector<int> out;
        for (int c = 0; c < ctor_count(); ++c)
            if (ctors[c].datatype == datatype) out.push_back(c);
        return out;
    }
};

// Ground term nodes. kinds: var (0-ary constant), ctor (application),
// sel (selector application). Testers are literals, not terms, which keeps the
// term algebra single-sorted over datatypes.
struct DtTerm {
    enum class Kind { var, ctor, sel } kind = Kind::var;
    int sym = -1;             // ctor id (ctor), sel id (sel); unused for var
    std::vector<int> args;    // ctor: children; sel: exactly one child
    int sort = -1;            // result datatype id
};

struct DtLit {
    enum class Kind { eq, neq, is_true, is_false } kind = Kind::eq;
    int a = 0, b = 0;        // eq/neq: term ids; is_*: a = term id, b = ctor id
};

struct DatatypesProblem {
    DatatypesEnv env;
    std::vector<DtTerm> terms;
    std::vector<DtLit> assertions;
    bool well_formed = true;  // builders flag structural ill-formedness here

    int var(int datatype) {
        DtTerm t; t.kind = DtTerm::Kind::var; t.sort = datatype;
        if (datatype < 0 || datatype >= env.datatype_count()) well_formed = false;
        terms.push_back(std::move(t));
        return static_cast<int>(terms.size()) - 1;
    }
    int ctor(int cid, std::vector<int> args) {
        DtTerm t; t.kind = DtTerm::Kind::ctor; t.sym = cid; t.args = std::move(args);
        if (cid < 0 || cid >= env.ctor_count()) { well_formed = false; t.sort = -1; }
        else {
            const auto& c = env.ctors[cid];
            t.sort = c.datatype;
            if (t.args.size() != c.sel_ids.size()) well_formed = false;
            else for (std::size_t i = 0; i < t.args.size(); ++i) {
                int want = env.sels[c.sel_ids[i]].sort;
                int got = term_sort(t.args[i]);
                if (got != want) well_formed = false;
            }
        }
        terms.push_back(std::move(t));
        return static_cast<int>(terms.size()) - 1;
    }
    int sel(int sid, int arg) {
        DtTerm t; t.kind = DtTerm::Kind::sel; t.sym = sid; t.args = {arg};
        if (sid < 0 || sid >= env.sel_count()) { well_formed = false; t.sort = -1; }
        else {
            const auto& s = env.sels[sid];
            t.sort = s.sort;
            int owner_dt = env.ctor_datatype(s.ctor);
            if (term_sort(arg) != owner_dt) well_formed = false;
        }
        terms.push_back(std::move(t));
        return static_cast<int>(terms.size()) - 1;
    }
    void assert_eq(int a, int b) { add(DtLit::Kind::eq, a, b); }
    void assert_neq(int a, int b) { add(DtLit::Kind::neq, a, b); }
    void assert_is_true(int term, int cid) { add(DtLit::Kind::is_true, term, cid); }
    void assert_is_false(int term, int cid) { add(DtLit::Kind::is_false, term, cid); }

private:
    int term_sort(int id) const {
        return (id >= 0 && id < static_cast<int>(terms.size())) ? terms[id].sort : -2;
    }
    void add(DtLit::Kind k, int a, int b) {
        DtLit l; l.kind = k; l.a = a; l.b = b;
        if (a < 0 || a >= static_cast<int>(terms.size())) well_formed = false;
        if (k == DtLit::Kind::eq || k == DtLit::Kind::neq) {
            if (b < 0 || b >= static_cast<int>(terms.size())) well_formed = false;
            else if (a >= 0 && a < static_cast<int>(terms.size()) &&
                     term_sort(a) != term_sort(b)) well_formed = false;
        } else { // tester
            if (b < 0 || b >= env.ctor_count()) well_formed = false;
            else if (a >= 0 && a < static_cast<int>(terms.size()) &&
                     term_sort(a) != env.ctor_datatype(b)) well_formed = false;
        }
        assertions.push_back(std::move(l));
    }
};

// A model is a finite constructor term for EVERY term node. The independent
// checker verifies local structural consistency plus all assertions; it does
// not consult any solver state or run congruence closure.
struct DatatypesModel { std::vector<DtValue> node_values; };

// An UNSAT certificate: a (reduced) assertion core plus a contradiction
// descriptor. The independent checker re-establishes the contradiction from
// the core alone.
enum class DtConflictKind { none, diseq, disjoint, tester, cycle };
// One edge of a closed walk in the immediate-subterm graph: a constructor
// application node whose `arg_index`-th argument lies in the next class.
struct DtCycleEdge {
    int ctor_node = -1;   // term node id (must be a constructor application)
    int arg_index = -1;   // index into terms[ctor_node].args
};
struct DatatypesCertificate {
    std::vector<std::size_t> core;   // indices into problem.assertions
    DtConflictKind kind = DtConflictKind::none;
    int x = -1, y = -1;              // kind-specific descriptor (documented below)
    // For DtConflictKind::cycle: ordered edges of a closed walk in the
    // subterm graph. The independent checker re-derives the classes and
    // verifies a genuine acyclicity violation (a finite constructor term
    // would have to be a proper subterm of itself).
    std::vector<DtCycleEdge> cycle_edges;
};

struct DatatypesResult {
    DatatypesStatus status = DatatypesStatus::unknown;
    DatatypesModel model;
    DatatypesCertificate certificate;
};

namespace dt_detail {

inline bool spend(std::size_t& work) { if (!work) return false; --work; return true; }

// Verify a DtValue is a finite, well-sorted constructor term of `sort`.
inline bool value_wf(const DatatypesEnv& env, const DtValue& v, int sort,
                     std::size_t& work) {
    if (!spend(work)) return false;
    if (sort < 0 || sort >= env.datatype_count()) return false;
    if (v.ctor < 0 || v.ctor >= env.ctor_count()) return false;
    const auto& c = env.ctors[v.ctor];
    if (c.datatype != sort) return false;
    if (v.args.size() != c.sel_ids.size()) return false;
    for (std::size_t i = 0; i < v.args.size(); ++i)
        if (!value_wf(env, v.args[i], env.sels[c.sel_ids[i]].sort, work)) return false;
    return true;
}

} // namespace dt_detail

// ---------------- Independent model checker ----------------
// check_datatypes_model: a model is accepted iff every node value is a
// well-sorted finite constructor term, constructor/selector nodes are locally
// consistent with their children, and every assertion holds. Selector nodes
// whose argument value has the WRONG constructor are rejected (the model is
// not a witness for our decided fragment).
inline bool check_datatypes_model(const DatatypesProblem& p,
                                 const DatatypesModel& m,
                                 std::size_t max_work = 1000000) {
    std::size_t work = max_work;
    if (!p.well_formed) return false;
    const auto n = p.terms.size();
    if (m.node_values.size() != n) return false;
    for (std::size_t i = 0; i < n; ++i)
        if (!dt_detail::value_wf(p.env, m.node_values[i], p.terms[i].sort, work))
            return false;
    // Local structural consistency of every application node.
    for (std::size_t i = 0; i < n; ++i) {
        if (!dt_detail::spend(work)) return false;
        const DtTerm& t = p.terms[i];
        if (t.kind == DtTerm::Kind::ctor) {
            DtValue expect; expect.ctor = t.sym;
            for (int a : t.args) {
                if (a < 0 || a >= static_cast<int>(n)) return false;
                expect.args.push_back(m.node_values[a]);
            }
            if (!(m.node_values[i] == expect)) return false;
        } else if (t.kind == DtTerm::Kind::sel) {
            const auto& s = p.env.sels[t.sym];
            int xnode = t.args.empty() ? -1 : t.args[0];
            if (xnode < 0 || xnode >= static_cast<int>(n)) return false;
            const DtValue& xv = m.node_values[xnode];
            if (xv.ctor != s.ctor) return false;             // wrong constructor
            if (s.index < 0 || s.index >= static_cast<int>(xv.args.size())) return false;
            if (!(m.node_values[i] == xv.args[s.index])) return false;
        }
    }
    // Every assertion must hold under the interpretation.
    for (const DtLit& l : p.assertions) {
        if (!dt_detail::spend(work)) return false;
        const DtValue& va = m.node_values[l.a];
        switch (l.kind) {
        case DtLit::Kind::eq:
            if (l.b < 0 || l.b >= static_cast<int>(n)) return false;
            if (va != m.node_values[l.b]) return false;
            break;
        case DtLit::Kind::neq:
            if (l.b < 0 || l.b >= static_cast<int>(n)) return false;
            if (va == m.node_values[l.b]) return false;
            break;
        case DtLit::Kind::is_true:
            if (va.ctor != l.b) return false;
            break;
        case DtLit::Kind::is_false:
            if (va.ctor == l.b) return false;
            break;
        }
    }
    return true;
}

// ---------------- Shared saturation kernel (sound rules only) ----------------
namespace dt_detail {

struct UF {
    std::vector<int> parent, rnk;
    explicit UF(int n) : parent(n), rnk(n, 0) {
        for (int i = 0; i < n; ++i) parent[i] = i;
    }
    int find(int x) {
        while (parent[x] != x) { parent[x] = parent[parent[x]]; x = parent[x]; }
        return x;
    }
    bool unite(int a, int b) {
        a = find(a); b = find(b);
        if (a == b) return false;
        if (rnk[a] < rnk[b]) std::swap(a, b);
        parent[b] = a;
        if (rnk[a] == rnk[b]) ++rnk[a];
        return true;
    }
};

struct SatResult {
    bool unknown = false;    // budget exhausted, unground/wrong-constructor selector
    bool conflict = false;   // a sound contradiction was found
    DtConflictKind kind = DtConflictKind::none;
    std::size_t dis_lit = 0; // local assertion index of the violated `neq`
    int x = -1, y = -1;      // disjoint: two ctor node ids; tester: representative node
    std::vector<int> parent; // compacted root per term node
    std::vector<DtCycleEdge> cycle_edges; // cycle: ordered closed-walk edges
};

// A representative node id whose compacted root equals `root`.
inline int class_node(const DatatypesProblem&, const std::vector<int>& parent,
                      int root) {
    for (int i = 0; i < static_cast<int>(parent.size()); ++i)
        if (parent[i] == root) return i;
    return -1;
}

// Acyclicity / occurs check over the saturated (sound) classes. Build the
// immediate-proper-subterm graph: for every constructor application node i in
// class `parent[i]`, each argument a_k yields an edge parent[i] -> parent[a_k]
// labelled (i, k). A closed walk in this graph means some finite constructor
// term would have to be a proper subterm of itself, which is impossible for
// the well-founded (finite) term algebra -> an acyclicity contradiction.
// Returns the ordered edges of one closed walk, or empty when the graph is
// acyclic. `exhausted` is set (and an empty walk returned) on work-budget
// exhaustion, so the caller can map that to `unknown`, never to `unsat`.
inline std::vector<DtCycleEdge> find_subterm_cycle(const DatatypesProblem& p,
                                                   const std::vector<int>& parent,
                                                   std::size_t& work,
                                                   bool& exhausted) {
    exhausted = false;
    struct E { int to, ctor_node, arg_index; };
    const int n = static_cast<int>(p.terms.size());
    // Adjacency keyed by (root) class id; only classes owning a constructor
    // application have outgoing edges.
    std::map<int, std::vector<E>> adj;
    for (int i = 0; i < n; ++i) {
        if (!spend(work)) { exhausted = true; return {}; }
        const DtTerm& t = p.terms[i];
        if (t.kind != DtTerm::Kind::ctor) continue;
        const int from = parent[i];
        for (int k = 0; k < static_cast<int>(t.args.size()); ++k) {
            if (!spend(work)) { exhausted = true; return {}; }
            const int a = t.args[k];
            if (a < 0 || a >= n) return {}; // ill-formed -> no cycle claimed
            adj[from].push_back(E{parent[a], i, k});
        }
    }
    // Deterministic, iterative colored DFS; a back edge to a GRAY node closes
    // a walk, reconstructed from the current DFS path.
    std::vector<char> color(n, 0); // 0 white, 1 gray, 2 black; indexed by root id
    std::vector<int> starts;
    for (const auto& kv : adj) starts.push_back(kv.first);
    struct Frame { int root; std::size_t idx; };
    for (int s : starts) {
        if (color[s] != 0) continue;
        std::vector<int> roots_stack;          // classes on the current path
        std::vector<DtCycleEdge> edge_stack;   // edge that led into roots_stack[k+1]
        std::vector<Frame> frames;
        color[s] = 1;
        roots_stack.push_back(s);
        frames.push_back(Frame{s, 0});
        while (!frames.empty()) {
            if (!spend(work)) { exhausted = true; return {}; }
            Frame& fr = frames.back();
            const std::vector<E>* es = nullptr;
            auto ait = adj.find(fr.root);
            if (ait != adj.end()) es = &ait->second;
            if (es == nullptr || fr.idx >= es->size()) {
                color[fr.root] = 2;
                frames.pop_back();
                roots_stack.pop_back();
                if (!edge_stack.empty()) edge_stack.pop_back();
                continue;
            }
            const E& e = (*es)[fr.idx++];
            const int v = e.to;
            const DtCycleEdge ce{e.ctor_node, e.arg_index};
            if (color[v] == 1) { // back edge -> cycle
                std::size_t j = 0;
                for (std::size_t q = 0; q < roots_stack.size(); ++q)
                    if (roots_stack[q] == v) { j = q; break; }
                std::vector<DtCycleEdge> cyc;
                for (std::size_t q = j; q < edge_stack.size(); ++q)
                    cyc.push_back(edge_stack[q]); // v -> ... -> current root
                cyc.push_back(ce);                // closing edge current -> v
                return cyc;
            }
            if (color[v] == 0) {
                color[v] = 1;
                roots_stack.push_back(v);
                edge_stack.push_back(ce);
                frames.push_back(Frame{v, 0});
            }
            // color[v] == 2: no cycle through this edge.
        }
    }
    return {}; // acyclic
}

// Congruence closure saturated with the datatype axioms: congruence for
// constructor/selector applications, injectivity of constructors, selector
// reduction when the argument class exposes a matching constructor application,
// constructor disjointness, and tester constraints. Every rule is sound: any
// equality derived here is entailed by the assertions and the datatype theory.
inline SatResult dt_saturate(const DatatypesProblem& p, std::size_t& work) {
    SatResult r;
    const int n = static_cast<int>(p.terms.size());
    if (!p.well_formed || n == 0) { r.unknown = true; return r; }
    UF uf(n);

    // Asserted equalities.
    for (const DtLit& l : p.assertions) {
        if (!spend(work)) { r.unknown = true; return r; }
        if (l.kind == DtLit::Kind::eq) uf.unite(l.a, l.b);
    }

    // Fixpoint: congruence, injectivity, selector reduction.
    bool changed = true;
    while (changed) {
        changed = false;
        if (!spend(work)) { r.unknown = true; return r; }

        // Congruence for constructor applications: group by (ctor, arg classes).
        {
            std::map<std::vector<int>, int> seen;
            for (int i = 0; i < n; ++i) {
                if (!spend(work)) { r.unknown = true; return r; }
                const DtTerm& t = p.terms[i];
                if (t.kind != DtTerm::Kind::ctor) continue;
                std::vector<int> key;
                key.push_back(0); key.push_back(t.sym);
                for (int a : t.args) key.push_back(uf.find(a));
                auto it = seen.find(key);
                if (it == seen.end()) seen.emplace(std::move(key), i);
                else if (uf.unite(i, it->second)) changed = true;
            }
        }
        // Congruence for selector applications: group by (sel, arg class).
        {
            std::map<std::vector<int>, int> seen;
            for (int i = 0; i < n; ++i) {
                if (!spend(work)) { r.unknown = true; return r; }
                const DtTerm& t = p.terms[i];
                if (t.kind != DtTerm::Kind::sel || t.args.empty()) continue;
                std::vector<int> key = {1, t.sym, uf.find(t.args[0])};
                auto it = seen.find(key);
                if (it == seen.end()) seen.emplace(std::move(key), i);
                else if (uf.unite(i, it->second)) changed = true;
            }
        }
        // Injectivity: two applications of the SAME constructor in the SAME
        // class force their corresponding arguments to be equal.
        {
            std::map<std::pair<int, int>, int> rep; // (ctor, self-class) -> node
            for (int i = 0; i < n; ++i) {
                if (!spend(work)) { r.unknown = true; return r; }
                const DtTerm& t = p.terms[i];
                if (t.kind != DtTerm::Kind::ctor) continue;
                auto key = std::make_pair(t.sym, uf.find(i));
                auto it = rep.find(key);
                if (it == rep.end()) { rep.emplace(key, i); continue; }
                const DtTerm& q = p.terms[it->second];
                if (q.args.size() != t.args.size()) continue;
                for (std::size_t k = 0; k < t.args.size(); ++k)
                    if (uf.unite(t.args[k], q.args[k])) changed = true;
            }
        }
        // Constructor nodes grouped by current class (for selector reduction).
        std::map<int, std::vector<int>> ctors_at_root;
        for (int i = 0; i < n; ++i) {
            if (!spend(work)) { r.unknown = true; return r; }
            if (p.terms[i].kind == DtTerm::Kind::ctor)
                ctors_at_root[uf.find(i)].push_back(i);
        }
        // Selector reduction: sel_j(X) = P.args[j] when X's class contains a
        // constructor application P of the selector's owning constructor.
        for (int i = 0; i < n; ++i) {
            if (!spend(work)) { r.unknown = true; return r; }
            const DtTerm& t = p.terms[i];
            if (t.kind != DtTerm::Kind::sel || t.args.empty()) continue;
            const auto& s = p.env.sels[t.sym];
            auto it = ctors_at_root.find(uf.find(t.args[0]));
            if (it == ctors_at_root.end()) continue;
            for (int pnode : it->second) {
                if (p.terms[pnode].sym != s.ctor) continue;
                if (s.index >= 0 && s.index < static_cast<int>(p.terms[pnode].args.size()))
                    if (uf.unite(i, p.terms[pnode].args[s.index])) changed = true;
                break;
            }
        }
    }

    r.parent.resize(n);
    for (int i = 0; i < n; ++i) r.parent[i] = uf.find(i);
    auto cls = [&](int node) { return r.parent[node]; };

    // Final class -> constructor nodes.
    std::map<int, std::vector<int>> ctor_nodes;
    for (int i = 0; i < n; ++i)
        if (p.terms[i].kind == DtTerm::Kind::ctor)
            ctor_nodes[cls(i)].push_back(i);

    // Selector grounding: every selector must have an explicit, matching
    // constructor application in its argument's class. Wrong constructor or
    // no constructor at all => unsupported (unknown).
    for (int i = 0; i < n; ++i) {
        if (!spend(work)) { r.unknown = true; return r; }
        const DtTerm& t = p.terms[i];
        if (t.kind != DtTerm::Kind::sel || t.args.empty()) continue;
        const auto& s = p.env.sels[t.sym];
        bool matching = false;
        auto it = ctor_nodes.find(cls(t.args[0]));
        if (it != ctor_nodes.end())
            for (int pnode : it->second)
                if (p.terms[pnode].sym == s.ctor) { matching = true; break; }
        if (!matching) { r.unknown = true; return r; }
    }

    // Constructor disjointness: distinct constructors of the same sort in one
    // class is a contradiction.
    for (const auto& kv : ctor_nodes) {
        if (!spend(work)) { r.unknown = true; return r; }
        const auto& nodes = kv.second;
        for (std::size_t a = 0; a < nodes.size(); ++a)
            for (std::size_t b = a + 1; b < nodes.size(); ++b)
                if (p.terms[nodes[a]].sym != p.terms[nodes[b]].sym) {
                    r.conflict = true; r.kind = DtConflictKind::disjoint;
                    r.x = nodes[a]; r.y = nodes[b];
                    return r;
                }
    }

    // Tester requirements and forbidden constructors per class.
    std::map<int, int> req;                 // class -> required ctor (-1 none)
    std::map<int, std::vector<int>> forbid;// class -> forbidden ctors
    for (const auto& kv : ctor_nodes)
        req[kv.first] = p.terms[kv.second.front()].sym; // disjointness already fixed this
    for (std::size_t idx = 0; idx < p.assertions.size(); ++idx) {
        if (!spend(work)) { r.unknown = true; return r; }
        const DtLit& l = p.assertions[idx];
        int c = cls(l.a);
        if (l.kind == DtLit::Kind::is_true) {
            auto it = req.find(c);
            if (it != req.end() && it->second != l.b) {
                r.conflict = true; r.kind = DtConflictKind::tester;
                r.x = l.a; return r;
            }
            req[c] = l.b;
        } else if (l.kind == DtLit::Kind::is_false) {
            forbid[c].push_back(l.b);
        }
    }
    // A required constructor that is forbidden, or every constructor of the
    // sort forbidden, is a contradiction.
    for (const auto& kv : req) {
        if (!spend(work)) { r.unknown = true; return r; }
        int root = kv.first, want = kv.second;
        if (want < 0) continue;
        auto fi = forbid.find(root);
        if (fi != forbid.end() &&
            std::find(fi->second.begin(), fi->second.end(), want) != fi->second.end()) {
            r.conflict = true; r.kind = DtConflictKind::tester;
            r.x = class_node(p, r.parent, root); return r;
        }
    }
    // "All constructors of the sort forbidden" for some class.
    for (const auto& kv : forbid) {
        if (!spend(work)) { r.unknown = true; return r; }
        int root = kv.first;
        int rep = class_node(p, r.parent, root);
        if (rep < 0) continue;
        int sort = p.terms[rep].sort;
        auto cs = p.env.ctors_of(sort);
        bool all = !cs.empty();
        for (int c : cs)
            if (std::find(kv.second.begin(), kv.second.end(), c) == kv.second.end())
                { all = false; break; }
        if (all) {
            r.conflict = true; r.kind = DtConflictKind::tester;
            r.x = rep; return r;
        }
    }

    // Disequality within one class is a contradiction.
    for (std::size_t idx = 0; idx < p.assertions.size(); ++idx) {
        if (!spend(work)) { r.unknown = true; return r; }
        const DtLit& l = p.assertions[idx];
        if (l.kind == DtLit::Kind::neq && cls(l.a) == cls(l.b)) {
            r.conflict = true; r.kind = DtConflictKind::diseq;
            r.dis_lit = idx; return r;
        }
    }
    // Acyclicity (occurs check): a closed walk in the immediate-subterm graph
    // means a finite constructor term would be a proper subterm of itself,
    // which the well-founded term algebra forbids -> UNSAT with a certificate.
    {
        bool exhausted = false;
        std::vector<DtCycleEdge> cyc = find_subterm_cycle(p, r.parent, work, exhausted);
        if (exhausted) { r.unknown = true; return r; }
        if (!cyc.empty()) {
            r.conflict = true; r.kind = DtConflictKind::cycle;
            r.cycle_edges = std::move(cyc);
            return r;
        }
    }
    return r; // saturated, no conflict
}

} // namespace dt_detail

// ---------------- Distinct finite constructor terms ----------------
namespace dt_detail {

inline bool contains_value(const std::vector<DtValue>& v, const DtValue& x) {
    for (const auto& e : v) if (e == x) return true;
    return false;
}

// Bounded least-fixed-point enumeration of distinct finite constructor terms
// for every sort at once (handles mutual recursion). Returns vals[sort], each
// a list of distinct well-sorted finite terms (possibly empty for an
// uninhabited sort). Work-bounded; never claims completeness on exhaustion.
inline std::vector<std::vector<DtValue>> enumerate_values(const DatatypesEnv& env,
                                                          int cap, std::size_t& work) {
    const int nsorts = env.datatype_count();
    std::vector<std::vector<DtValue>> vals(nsorts > 0 ? nsorts : 0);
    if (nsorts <= 0) return vals;
    bool changed = true;
    int passes = 0;
    const int max_passes = cap + 2 + env.ctor_count();
    while (changed && passes < max_passes) {
        changed = false; ++passes;
        if (!spend(work)) break;
        const auto snap = vals; // fixed frontier for this layer
        for (int cid = 0; cid < env.ctor_count(); ++cid) {
            if (!spend(work)) return vals;
            const auto& c = env.ctors[cid];
            const int s = c.datatype;
            if (s < 0 || s >= nsorts) continue;
            if (static_cast<int>(vals[s].size()) >= cap) continue;
            const std::size_t nsel = c.sel_ids.size();
            // child sorts and their snapshot sizes
            std::vector<int> cs(nsel);
            bool ready = true;
            for (std::size_t k = 0; k < nsel; ++k) {
                cs[k] = env.sels[c.sel_ids[k]].sort;
                if (cs[k] < 0 || cs[k] >= nsorts || snap[cs[k]].empty())
                    { ready = false; break; }
            }
            if (!ready) continue;
            // odometer over the snapshot child values; bound combinations.
            std::vector<std::size_t> idx(nsel, 0);
            std::size_t combos = 0;
            const std::size_t combo_cap = static_cast<std::size_t>(cap) * 8 + 8;
            for (;;) {
                if (!spend(work)) return vals;
                if (++combos > combo_cap) break;
                DtValue v; v.ctor = cid;
                for (std::size_t k = 0; k < nsel; ++k) v.args.push_back(snap[cs[k]][idx[k]]);
                if (!contains_value(vals[s], v)) {
                    vals[s].push_back(std::move(v));
                    changed = true;
                    if (static_cast<int>(vals[s].size()) >= cap) break;
                }
                if (nsel == 0) break;
                int d = static_cast<int>(nsel) - 1;
                while (d >= 0) {
                    if (idx[d] + 1 < snap[cs[d]].size()) { ++idx[d]; break; }
                    idx[d] = 0; --d;
                }
                if (d < 0) break;
            }
        }
    }
    return vals;
}

// Build a full node -> value model for a saturated, consistent problem.
// `offset` perturbs free-class value selection so callers can retry after a
// failed model validation. Returns false on occurs-check (cycle) failure, an
// uninhabited sort, or work exhaustion -> all map to `unknown`, never `sat`.
inline bool build_model_attempt(const DatatypesProblem& p, const SatResult& sat,
                                const std::vector<std::vector<DtValue>>& vals,
                                int offset, std::size_t& work, DatatypesModel& out) {
    const int n = static_cast<int>(p.terms.size());
    auto cls = [&](int node) { return sat.parent[node]; };

    std::map<int, int> req;
    std::map<int, std::vector<int>> forbid;
    for (const DtLit& l : p.assertions) {
        int c = cls(l.a);
        if (l.kind == DtLit::Kind::is_true) req[c] = l.b;
        else if (l.kind == DtLit::Kind::is_false) forbid[c].push_back(l.b);
    }
    // Unique, deterministic tag per free class (rank among free classes).
    std::vector<int> roots;
    for (int i = 0; i < n; ++i)
        if (std::find(roots.begin(), roots.end(), cls(i)) == roots.end())
            roots.push_back(cls(i));
    std::map<int, int> tag_of;
    int rank = 0;
    for (int root : roots) {
        bool structured = false;
        for (int i = 0; i < n; ++i)
            if (cls(i) == root && p.terms[i].kind == DtTerm::Kind::ctor)
                { structured = true; break; }
        if (!structured) tag_of[root] = rank++;
    }

    std::vector<char> state(n, 0); // 0 unvisited, 1 visiting, 2 done
    std::vector<DtValue> memo(n);

    auto pick_free = [&](int root, DtValue& out) -> bool {
        int sort = p.terms[root].sort;
        if (sort < 0 || sort >= static_cast<int>(vals.size())) return false;
        const auto& vs = vals[sort];
        if (vs.empty()) return false; // uninhabited sort
        const std::size_t m = vs.size();
        int base = tag_of.count(root) ? tag_of[root] + offset : offset;
        if (base < 0) base = -base;
        auto fit = forbid.find(root);
        int rq = req.count(root) ? req[root] : -1;
        for (std::size_t t = 0; t < m; ++t) {
            if (!spend(work)) return false;
            std::size_t i = (static_cast<std::size_t>(base) + t) % m;
            if (rq >= 0 && vs[i].ctor != rq) continue;
            if (fit != forbid.end() &&
                std::find(fit->second.begin(), fit->second.end(), vs[i].ctor) != fit->second.end())
                continue;
            out = vs[i]; return true;
        }
        return false;
    };

    auto value_of = [&](auto&& self, int root, DtValue& out) -> bool {
        if (root < 0 || root >= n) return false;
        if (state[root] == 2) { out = memo[root]; return true; }
        if (state[root] == 1) return false; // occurs check: cyclic/infinite term
        state[root] = 1;
        if (!spend(work)) { return false; }
        int pnode = -1;
        for (int i = 0; i < n; ++i)
            if (cls(i) == root && p.terms[i].kind == DtTerm::Kind::ctor)
                { pnode = i; break; }
        DtValue v;
        if (pnode >= 0) {
            v.ctor = p.terms[pnode].sym;
            for (int a : p.terms[pnode].args) {
                DtValue child;
                if (!self(self, cls(a), child)) return false;
                v.args.push_back(std::move(child));
            }
        } else {
            if (!pick_free(root, v)) return false;
        }
        memo[root] = v; state[root] = 2; out = std::move(v);
        return true;
    };

    out.node_values.assign(n, DtValue{});
    for (int root : roots) {
        DtValue v;
        if (!value_of(value_of, root, v)) return false;
        for (int i = 0; i < n; ++i)
            if (cls(i) == root) out.node_values[i] = v;
    }
    return true;
}

} // namespace dt_detail

namespace dt_detail {
// Independent, local detection of a tester contradiction over the saturated
// (sound) classes. Uses only the core's assertions and the term nodes; it does
// not consult dt_saturate's conflict verdict. A genuine contradiction here
// means the core conjunction is unsatisfiable.
inline bool local_tester_conflict(const DatatypesProblem& p,
                                  const std::vector<DtLit>& lits,
                                  const std::vector<int>& parent) {
    const int n = static_cast<int>(p.terms.size());
    auto root = [&](int node) { return parent[node]; };
    std::map<int, std::vector<int>> req, forbid;
    for (int i = 0; i < n; ++i)
        if (p.terms[i].kind == DtTerm::Kind::ctor)
            req[root(i)].push_back(p.terms[i].sym);
    for (const DtLit& l : lits) {
        int c = root(l.a);
        if (l.kind == DtLit::Kind::is_true) req[c].push_back(l.b);
        else if (l.kind == DtLit::Kind::is_false) forbid[c].push_back(l.b);
    }
    auto has = [](const std::vector<int>& v, int x) {
        return std::find(v.begin(), v.end(), x) != v.end();
    };
    for (const auto& kv : req) {
        const auto& rs = kv.second;
        if (rs.empty()) continue;
        for (int c : rs) if (c != rs.front()) return true; // two required ctors
        int want = rs.front();
        auto fi = forbid.find(kv.first);
        if (fi != forbid.end() && has(fi->second, want)) return true; // req forbidden
    }
    for (const auto& kv : forbid) {
        int rep = class_node(p, parent, kv.first);
        if (rep < 0) continue;
        auto cs = p.env.ctors_of(p.terms[rep].sort);
        if (cs.empty()) continue;
        bool all = true;
        for (int c : cs) if (!has(kv.second, c)) { all = false; break; }
        if (all) return true; // no constructor of the sort is available
    }
    return false;
}

// Independently verify that a cycle certificate describes a genuine closed
// walk in the immediate-subterm graph over the (sound) saturated classes.
// This uses only the certificate's own edges and the re-derived `parent`
// classes; it does NOT consult dt_saturate's conflict verdict or cycle_edges.
// A closed walk means some finite constructor term would have to be a proper
// subterm of itself -> an acyclicity contradiction, hence UNSAT. Every edge
// must come from a real constructor application and consecutive edges must
// chain class-to-class, with the last closing back onto the first.
inline bool verify_cycle(const DatatypesProblem& core,
                         const std::vector<int>& parent,
                         const std::vector<DtCycleEdge>& edges,
                         std::size_t& work) {
    if (edges.empty()) return false;
    const int n = static_cast<int>(core.terms.size());
    std::vector<int> from(edges.size()), to(edges.size());
    for (std::size_t k = 0; k < edges.size(); ++k) {
        if (!spend(work)) return false;
        const int cn = edges[k].ctor_node;
        const int ai = edges[k].arg_index;
        if (cn < 0 || cn >= n) return false;
        const DtTerm& t = core.terms[cn];
        if (t.kind != DtTerm::Kind::ctor) return false;
        if (ai < 0 || ai >= static_cast<int>(t.args.size())) return false;
        const int a = t.args[ai];
        if (a < 0 || a >= n) return false;
        from[k] = parent[cn];
        to[k]   = parent[a];
    }
    for (std::size_t k = 0; k + 1 < edges.size(); ++k)
        if (to[k] != from[k + 1]) return false; // edges must chain
    if (to.back() != from.front()) return false; // walk must close
    return true;
}
} // namespace dt_detail

// ---------------- Independent UNSAT certificate checker ----------------
// Re-derives the saturated classes from the certificate's assertion core alone
// (it does not consult solve()) and verifies the contradiction locally. Every
// contradiction kind is checked by local reasoning over the sound classes,
// never by trusting dt_saturate's conflict flag.
inline bool check_datatypes_certificate(const DatatypesProblem& p,
                                       const DatatypesCertificate& cert,
                                       std::size_t max_work = 1000000) {
    std::size_t work = max_work;
    const int n = static_cast<int>(p.terms.size());
    for (std::size_t i : cert.core)
        if (i >= p.assertions.size()) return false;
    DatatypesProblem core = p;
    core.assertions.clear();
    for (std::size_t i : cert.core) core.assertions.push_back(p.assertions[i]);
    dt_detail::SatResult sat = dt_detail::dt_saturate(core, work);
    if (sat.unknown || !sat.conflict) return false;
    if (sat.kind != cert.kind) return false;
    switch (cert.kind) {
    case DtConflictKind::diseq: {
        std::size_t idx = static_cast<std::size_t>(cert.x);
        if (idx >= p.assertions.size()) return false;
        if (std::find(cert.core.begin(), cert.core.end(), idx) == cert.core.end())
            return false;
        const DtLit& l = p.assertions[idx];
        if (l.kind != DtLit::Kind::neq) return false;
        if (l.a < 0 || l.b < 0 || l.a >= n || l.b >= n) return false;
        return sat.parent[l.a] == sat.parent[l.b];
    }
    case DtConflictKind::disjoint: {
        int pn = cert.x, qn = cert.y;
        if (pn < 0 || qn < 0 || pn >= n || qn >= n) return false;
        if (p.terms[pn].kind != DtTerm::Kind::ctor ||
            p.terms[qn].kind != DtTerm::Kind::ctor) return false;
        if (p.terms[pn].sym == p.terms[qn].sym) return false;
        if (p.env.ctor_datatype(p.terms[pn].sym) !=
            p.env.ctor_datatype(p.terms[qn].sym)) return false;
        return sat.parent[pn] == sat.parent[qn];
    }
    case DtConflictKind::tester:
        // Independently verify that a tester contradiction really exists in
        // the core's saturated classes; the descriptor names the class.
        if (cert.x < 0 || cert.x >= n) return false;
        return dt_detail::local_tester_conflict(p, core.assertions, sat.parent);
    case DtConflictKind::cycle:
        // Independently re-verify the acyclicity contradiction: the edges must
        // form a genuine closed walk over the sound, re-derived classes. This
        // never trusts dt_saturate's conflict verdict.
        return dt_detail::verify_cycle(core, sat.parent, cert.cycle_edges, work);
    default:
        return false;
    }
}

namespace dt_detail {
// Build a reduced unsat core by bounded deletion, then a certificate whose
// descriptor is taken from the final core's own saturation.
inline DatatypesCertificate make_certificate(const DatatypesProblem& p,
                                             std::size_t& work) {
    DatatypesCertificate cert;
    std::vector<std::size_t> core;
    for (std::size_t i = 0; i < p.assertions.size(); ++i) core.push_back(i);
    bool removed = true;
    while (removed) {
        removed = false;
        for (std::size_t j = 0; j < core.size(); ++j) {
            if (!spend(work)) break;
            std::vector<std::size_t> trial;
            for (std::size_t k = 0; k < core.size(); ++k) if (k != j) trial.push_back(core[k]);
            DatatypesProblem tp = p; tp.assertions.clear();
            for (std::size_t i : trial) tp.assertions.push_back(p.assertions[i]);
            std::size_t w2 = 200000;
            SatResult s2 = dt_saturate(tp, w2);
            if (s2.conflict && !s2.unknown) { core = std::move(trial); removed = true; break; }
        }
    }
    cert.core = core;
    DatatypesProblem cp = p; cp.assertions.clear();
    for (std::size_t i : core) cp.assertions.push_back(p.assertions[i]);
    std::size_t w3 = 200000;
    SatResult fs = dt_saturate(cp, w3);
    cert.kind = fs.kind;
    switch (fs.kind) {
    case DtConflictKind::diseq:
        cert.x = (fs.dis_lit < core.size()) ? static_cast<int>(core[fs.dis_lit]) : -1;
        cert.y = -1; break;
    case DtConflictKind::disjoint:
        cert.x = fs.x; cert.y = fs.y; break;
    case DtConflictKind::tester:
        cert.x = fs.x; cert.y = -1; break;
    case DtConflictKind::cycle:
        cert.cycle_edges = fs.cycle_edges; break;
    default: break;
    }
    return cert;
}
} // namespace dt_detail

// ---------------- Decision procedure ----------------
inline DatatypesResult solve_datatypes(const DatatypesProblem& p,
                                       std::size_t max_work = 1000000) {
    DatatypesResult res; // default: unknown
    if (!p.well_formed) return res;
    std::size_t work = max_work;
    dt_detail::SatResult sat = dt_detail::dt_saturate(p, work);
    if (sat.unknown) return res;                 // inconclusive
    if (sat.conflict) {
        DatatypesCertificate cert = dt_detail::make_certificate(p, work);
        // Never fabricate unsat: only report it if the independent checker
        // accepts the certificate.
        if (!check_datatypes_certificate(p, cert, max_work)) return res;
        res.status = DatatypesStatus::unsat;
        res.certificate = std::move(cert);
        return res;
    }
    // Consistent: try to construct a finite constructor-term model.
    const int cap = static_cast<int>(p.terms.size()) + 4;
    auto vals = dt_detail::enumerate_values(p.env, cap, work);
    const int max_offsets = 8;
    for (int offset = 0; offset < max_offsets && work > 0; ++offset) {
        DatatypesModel m;
        std::size_t aw = work;
        if (dt_detail::build_model_attempt(p, sat, vals, offset, aw, m)) {
            work = aw;
            if (check_datatypes_model(p, m, max_work)) {
                res.status = DatatypesStatus::sat;
                res.model = std::move(m);
                return res;
            }
        }
    }
    return res; // no validated model -> unknown (incomplete, never unsat)
}

} // namespace smtlib2::datatypes
