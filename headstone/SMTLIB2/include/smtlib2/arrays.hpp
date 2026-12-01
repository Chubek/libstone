#pragma once
// SPDX-License-Identifier: MIT
// Standalone, opt-in QF_AX ground decision procedure. NOT wired into
// smtlib2.hpp / theory.hpp / Session. The entire public API lives in the
// unique namespace smtlib2::arrays so it cannot collide with the other opt-in
// theory headers. Includes only arithmetic.hpp and the C++17 standard library.
#include "arithmetic.hpp"
#include <cstddef>
#include <vector>
#include <map>
#include <set>
#include <string>
#include <algorithm>
#include <functional>
#include <utility>

namespace smtlib2::arrays {

/// @implstring Decides the quantifier-free theory of arrays (McCarthy
/// select/store WITH extensionality) over GROUND terms drawn from ONE element
/// sort (indices and values) built from nullary element/array variables,
/// select(array,index) and store(array,index,value). A problem is a CONJUNCTION
/// of equality/disequality literals between same-sort terms. Arrays are
/// interpreted as finite maps over the element domain with a shared default.
/// The procedure:
///   (1) builds a finite term universe closed under select for every array term
///       and every ground index, plus one FRESH extensionality witness `e` per
///       asserted array disequality,
///   (2) runs congruence closure: McCarthy ROW1 (select(store(a,i,v),i)=v) as
///       definite equalities, asserted equalities, and congruence of
///       select/store,
///   (3) case-splits over theory lemmas -- ROW2 (i=j \/ select(store(a,i,v),j)
///       = select(a,j)), a valid McCarthy axiom, and binary extensionality
///       (a=b \/ select(a,e)!=select(b,e)) with fresh `e`, a SAT-preserving
///       Skolemization of extensionality. Every lemma is satisfiability-
///       preserving, so a checked refutation of (problem CONJOINED WITH the
///       lemmas) proves the original problem UNSAT; no tautology is faked,
///   (4) returns a concrete finite-map model (SAT) or a refutation decision
///       tree over lemma splits (UNSAT).
/// INDEPENDENT CHECKERS: check_arrays_model structurally re-interprets every
/// asserted term against the given model (no congruence closure, no trust in
/// solver state); check_arrays_certificate re-derives the whole instance from
/// the problem and re-checks every leaf's contradiction. SAT is reported only
/// with a model accepted by check_arrays_model against ALL assertions; UNSAT
/// only with a certificate accepted by check_arrays_certificate. Both checkers
/// take their own work budget, which must be adequate for the instance size.
///
/// UNKNOWN (never sat/unsat) for: work-budget exhaustion or any incomplete
/// search; quantified / non-ground properties (bound variables);
/// non-conjunctive formulas (disjunction, ite, arbitrary Boolean structure);
/// combination with any other theory; structurally ill-formed problems (bad
/// term ids, forward/cyclic DAG references, ill-sorted assertions); and
/// sort-ill-typed select/store. All state is per-call; every free function is
/// inline; there is NO global mutable state; results are deterministic.
///
/// Limits: single element sort; no arithmetic on indices or values (they are
/// opaque and assigned distinct integers per congruence class); no array-typed
/// ite, nested/second-order arrays, quantifiers, or Boolean structure beyond
/// a conjunction of literals. The work budget bounds congruence closure
/// (O(n^2) pair checks) and the case-split tree (exponential in the number of
/// lemmas in the worst case); a hard problem can exceed the budget and return
/// unknown rather than a fabricated result.

enum class ArraysStatus { sat, unsat, unknown };

// ---------------------------------------------------------------------------
// Public value types
// ---------------------------------------------------------------------------

enum class ArraysSort { element, array };

// Term kinds. `bound_var` marks a variable bound by an enclosing quantifier;
// its presence makes the problem non-ground (unknown). `variable` is a GROUND
// nullary constant (a symbol), of element or array sort.
enum class ArraysTermKind { variable, store, select, bound_var };

// A ground term in a closed DAG: children have smaller ids than the parent.
//   variable / bound_var : no children (args = -1); `name` is a label.
//   store(array, index, value): arg0=array(array sort), arg1/arg2=element.
//   select(array, index):       arg0=array(array sort), arg1=element.
struct ArraysTerm {
    ArraysTermKind kind = ArraysTermKind::variable;
    ArraysSort sort = ArraysSort::element;
    int arg0 = -1, arg1 = -1, arg2 = -1;
    std::string name;
};

// lhs/rhs are term ids into ArraysProblem::terms. `equality` is true for "=".
struct ArraysLiteral {
    int lhs = -1, rhs = -1;
    bool equality = true;
};

// An array value = a default plus a finite map of index->value. Entries with a
// value equal to the default may be omitted; equality is functional.
struct ArrayValue {
    Integer default_value;
    std::map<Integer, Integer> entries;
};

// A concrete model: values of nullary element variables (by term id), values
// of nullary array variables (by term id), and the shared array default.
struct ArraysModel {
    std::map<int, Integer> elements;
    std::map<int, ArrayValue> arrays;
    Integer default_value;
};

// A refutation is a decision tree over lemma splits. Each internal node names
// a lemma (index into the derived lemma list) and has one child per disjunct;
// each leaf names a violated disequality (index into that path's active
// disequality list). Nodes are stored in a flat pool; `root` indexes it.
struct ArraysCertNode {
    bool leaf = false;
    int violated = -1;             // leaf: active-disequality index
    int lemma = -1;                // internal: derived-lemma index
    std::vector<int> children;     // internal: one node id per disjunct
};
struct ArraysCertificate {
    std::vector<ArraysCertNode> nodes;
    int root = -1;
};

struct ArraysProblem {
    std::vector<ArraysTerm> terms;        // closed DAG (children first)
    std::vector<ArraysLiteral> assertions;
    // Fragment markers. Any true value leaves the decided fragment -> unknown.
    bool has_quantifiers = false;         // quantified / non-ground property
    bool non_conjunctive = false;         // disjunction / ite / Boolean structure
    bool unsupported_combination = false; // mixed with another theory
};

struct ArraysResult {
    ArraysStatus status = ArraysStatus::unknown;
    ArraysModel model;            // valid iff status == sat
    ArraysCertificate certificate; // valid iff status == unsat
};

// ---------------------------------------------------------------------------
// Internal deterministic derivation (shared by solver and certificate checker)
// ---------------------------------------------------------------------------
namespace arrays_detail {

inline bool spend(std::size_t& work) { if (!work) return false; --work; return true; }

struct Instance {
    std::vector<ArraysTerm> terms;   // universe; ids [0,orig) preserve problem
    std::size_t orig = 0;
    std::vector<int> array_terms;    // ids of array-sort terms
    std::vector<int> index_set;      // element-sort ids usable as indices
    std::vector<int> select_terms;   // ids of select terms
    std::vector<int> store_terms;    // ids of store terms
    std::map<std::pair<int,int>, int> select_of; // (array,index)->select id
    std::vector<std::pair<int,int>> definite_merges;   // equalities
    std::vector<std::pair<int,int>> definite_diseqs;   // disequalities
    // (array_diseq_pair -> fresh witness id) for extensionality
    std::vector<std::pair<std::pair<int,int>, int>> ext_witness;
    // Lemmas: tautological disjunctions of literals.
    std::vector<std::vector<ArraysLiteral>> lemmas;
    bool ok = false;
};

inline int intern_select(Instance& in, int a, int j, std::size_t& work) {
    if (!spend(work)) return -1;
    auto key = std::make_pair(a, j);
    auto it = in.select_of.find(key);
    if (it != in.select_of.end()) return it->second;
    ArraysTerm t;
    t.kind = ArraysTermKind::select;
    t.sort = ArraysSort::element;
    t.arg0 = a; t.arg1 = j;
    int id = static_cast<int>(in.terms.size());
    in.terms.push_back(t);
    in.select_terms.push_back(id);
    in.select_of[key] = id;
    return id;
}

inline bool validate_sort(const std::vector<ArraysTerm>& terms, int id,
                          ArraysSort expected) {
    if (id < 0 || static_cast<std::size_t>(id) >= terms.size()) return false;
    return terms[id].sort == expected;
}

// Build the deterministic instance. Returns false on invalid input or
// exhaustion (caller maps this to unknown).
inline bool build_instance(const ArraysProblem& p, Instance& in,
                           std::size_t& work) {
    if (p.has_quantifiers || p.non_conjunctive || p.unsupported_combination)
        return false;
    in = Instance{};
    in.terms = p.terms;
    in.orig = p.terms.size();
    if (p.terms.empty()) return false;

    // Validate the DAG, detect non-ground terms, and collect type info.
    for (std::size_t k = 0; k < in.orig; ++k) {
        if (!spend(work)) return false;
        const auto& t = in.terms[k];
        if (t.kind == ArraysTermKind::bound_var) return false; // non-ground
        int id = static_cast<int>(k);
        if (t.kind == ArraysTermKind::variable) {
            // no children
        } else if (t.kind == ArraysTermKind::select) {
            if (t.arg0 >= id || t.arg1 >= id) return false;
            if (!validate_sort(in.terms, t.arg0, ArraysSort::array)) return false;
            if (!validate_sort(in.terms, t.arg1, ArraysSort::element)) return false;
            if (t.sort != ArraysSort::element) return false;
            in.select_terms.push_back(id);
            in.select_of[std::make_pair(t.arg0, t.arg1)] = id;
        } else if (t.kind == ArraysTermKind::store) {
            if (t.arg0 >= id || t.arg1 >= id || t.arg2 >= id) return false;
            if (!validate_sort(in.terms, t.arg0, ArraysSort::array)) return false;
            if (!validate_sort(in.terms, t.arg1, ArraysSort::element)) return false;
            if (!validate_sort(in.terms, t.arg2, ArraysSort::element)) return false;
            if (t.sort != ArraysSort::array) return false;
            in.store_terms.push_back(id);
        } else {
            return false;
        }
    }

    // Collect array terms and the initial index set (original element terms).
    for (std::size_t k = 0; k < in.orig; ++k) {
        if (!spend(work)) return false;
        if (in.terms[k].sort == ArraysSort::array)
            in.array_terms.push_back(static_cast<int>(k));
        else
            in.index_set.push_back(static_cast<int>(k));
    }

    // Validate assertions: ids in range (original only) and same sort.
    std::vector<std::pair<int,int>> array_disequality_pairs;
    for (const auto& a : p.assertions) {
        if (!spend(work)) return false;
        if (a.lhs < 0 || a.rhs < 0) return false;
        if (static_cast<std::size_t>(a.lhs) >= in.orig ||
            static_cast<std::size_t>(a.rhs) >= in.orig) return false;
        if (in.terms[a.lhs].sort != in.terms[a.rhs].sort) return false;
        if (a.equality) {
            in.definite_merges.emplace_back(a.lhs, a.rhs);
        } else {
            in.definite_diseqs.emplace_back(a.lhs, a.rhs);
            if (in.terms[a.lhs].sort == ArraysSort::array)
                array_disequality_pairs.emplace_back(a.lhs, a.rhs);
        }
    }

    // One fresh extensionality witness per asserted array disequality.
    for (const auto& pr : array_disequality_pairs) {
        if (!spend(work)) return false;
        ArraysTerm w;
        w.kind = ArraysTermKind::variable;
        w.sort = ArraysSort::element;
        w.name = "ext!" + std::to_string(in.ext_witness.size());
        int id = static_cast<int>(in.terms.size());
        in.terms.push_back(w);
        in.index_set.push_back(id);
        in.ext_witness.push_back(std::make_pair(pr, id));
    }

    // Close the universe: select(a, j) for every array term and every index.
    // index_set is now fixed (witnesses included); generated selects are NOT
    // added to index_set, so the universe stays finite.
    const std::size_t index_count = in.index_set.size();
    for (int a : in.array_terms) {
        for (std::size_t q = 0; q < index_count; ++q) {
            if (!spend(work)) return false;
            int j = in.index_set[q];
            if (intern_select(in, a, j, work) < 0) return false;
        }
    }
    // Re-register generated selects in select_terms is already done by intern.
    // Rebuild array/store term lists in case terms were appended (they were:
    // only selects, which are element sort, plus witnesses element sort).
    // array_terms and store_terms are unchanged (no new array/store terms).

    // McCarthy ROW1: select(store(a,i,v), i) = v (definite).
    for (int sid : in.store_terms) {
        if (!spend(work)) return false;
        const auto& s = in.terms[sid];
        int i = s.arg1, v = s.arg2;
        int sel = intern_select(in, sid, i, work);
        if (sel < 0) return false;
        in.definite_merges.emplace_back(sel, v);
    }

    // Lemmas.
    // ROW2: for each store s=store(a,i,v) and each index j:
    //   (i = j)  \/  (select(s,j) = select(a,j))
    for (int sid : in.store_terms) {
        const auto& s = in.terms[sid];
        int a = s.arg0, i = s.arg1;
        for (int j : in.index_set) {
            if (!spend(work)) return false;
            int sel_sj = intern_select(in, sid, j, work);
            int sel_aj = intern_select(in, a, j, work);
            if (sel_sj < 0 || sel_aj < 0) return false;
            std::vector<ArraysLiteral> d;
            d.push_back({i, j, true});
            d.push_back({sel_sj, sel_aj, true});
            in.lemmas.push_back(std::move(d));
        }
    }
    // Extensionality: for each asserted array disequality (a != b) with fresh
    // witness e:  (a = b)  \/  (select(a,e) != select(b,e)).
    for (const auto& ew : in.ext_witness) {
        if (!spend(work)) return false;
        int a = ew.first.first, b = ew.first.second, e = ew.second;
        int sel_ae = intern_select(in, a, e, work);
        int sel_be = intern_select(in, b, e, work);
        if (sel_ae < 0 || sel_be < 0) return false;
        std::vector<ArraysLiteral> d;
        d.push_back({a, b, true});
        d.push_back({sel_ae, sel_be, false});
        in.lemmas.push_back(std::move(d));
    }

    in.ok = true;
    return true;
}

// Union-find, rebuilt fresh for each congruence-closure computation.
struct UF {
    mutable std::vector<int> p; // path compression mutates; find() stays const
    explicit UF(int n) : p(n) { for (int i = 0; i < n; ++i) p[i] = i; }
    int find(int x) const { while (p[x] != x) { p[x] = p[p[x]]; x = p[x]; } return x; }
    void unite(int a, int b) { a = find(a); b = find(b); if (a != b) p[b] = a; }
};

// Congruence closure with definite merges + path equality literals, and a
// fixpoint over select/store congruence. Fills `uf` and `active_diseq`.
inline bool closure(const Instance& in,
                    const std::vector<ArraysLiteral>& path,
                    std::size_t& work, UF& uf,
                    std::vector<ArraysLiteral>& active_diseq) {
    uf = UF(static_cast<int>(in.terms.size()));
    for (const auto& m : in.definite_merges) {
        if (!spend(work)) return false;
        uf.unite(m.first, m.second);
    }
    for (const auto& l : path) if (l.equality) {
        if (!spend(work)) return false;
        uf.unite(l.lhs, l.rhs);
    }
    bool changed = true;
    while (changed) {
        changed = false;
        for (int x : in.select_terms) for (int y : in.select_terms) {
            if (!spend(work)) return false;
            if (uf.find(x) == uf.find(y)) continue;
            const auto& tx = in.terms[x];
            const auto& ty = in.terms[y];
            if (uf.find(tx.arg0) == uf.find(ty.arg0) &&
                uf.find(tx.arg1) == uf.find(ty.arg1)) {
                uf.unite(x, y); changed = true;
            }
        }
        for (int x : in.store_terms) for (int y : in.store_terms) {
            if (!spend(work)) return false;
            if (uf.find(x) == uf.find(y)) continue;
            const auto& tx = in.terms[x];
            const auto& ty = in.terms[y];
            if (uf.find(tx.arg0) == uf.find(ty.arg0) &&
                uf.find(tx.arg1) == uf.find(ty.arg1) &&
                uf.find(tx.arg2) == uf.find(ty.arg2)) {
                uf.unite(x, y); changed = true;
            }
        }
    }
    active_diseq.clear();
    for (const auto& d : in.definite_diseqs) active_diseq.push_back({d.first, d.second, false});
    for (const auto& l : path) if (!l.equality) active_diseq.push_back(l);
    return true;
}

// Returns index of first violated disequality, -1 if none, -2 on exhaustion.
inline int first_violation(const UF& uf,
                           const std::vector<ArraysLiteral>& active_diseq,
                           std::size_t& work) {
    for (std::size_t k = 0; k < active_diseq.size(); ++k) {
        if (!spend(work)) return -2;
        if (uf.find(active_diseq[k].lhs) == uf.find(active_diseq[k].rhs))
            return static_cast<int>(k);
    }
    return -1;
}

inline bool lemma_satisfied(const UF& uf,
                            const std::vector<ArraysLiteral>& disjuncts) {
    for (const auto& d : disjuncts) {
        bool eq = uf.find(d.lhs) == uf.find(d.rhs);
        if (d.equality ? eq : !eq) return true;
    }
    return false;
}

inline int first_unsatisfied(const Instance& in, const UF& uf) {
    for (std::size_t k = 0; k < in.lemmas.size(); ++k)
        if (!lemma_satisfied(uf, in.lemmas[k])) return static_cast<int>(k);
    return -1;
}

// Construct a concrete model from the final congruence partition.
inline bool build_model(const Instance& in, const UF& uf, ArraysModel& m,
                        std::size_t& work) {
    // Assign each element-sort congruence class a distinct integer value.
    std::set<int> roots;
    for (std::size_t k = 0; k < in.terms.size(); ++k) {
        if (!spend(work)) return false;
        if (in.terms[k].sort == ArraysSort::element) roots.insert(uf.find(static_cast<int>(k)));
    }
    std::map<int, Integer> val;
    Integer next(0);
    for (int r : roots) { val[r] = next; next = next + Integer(1); }
    Integer def = next; // one past all element class values -> shared default
    m = ArraysModel{};
    m.default_value = def;

    // Nullary element variables.
    for (std::size_t k = 0; k < in.orig; ++k) {
        if (!spend(work)) return false;
        const auto& t = in.terms[k];
        if (t.kind == ArraysTermKind::variable && t.sort == ArraysSort::element) {
            int r = uf.find(static_cast<int>(k));
            auto it = val.find(r);
            if (it == val.end()) return false;
            m.elements[static_cast<int>(k)] = it->second;
        }
    }
    // Nullary array variables: finite map from index values to select values.
    for (std::size_t k = 0; k < in.orig; ++k) {
        if (!spend(work)) return false;
        const auto& t = in.terms[k];
        if (t.kind == ArraysTermKind::variable && t.sort == ArraysSort::array) {
            ArrayValue av; av.default_value = def;
            int a = static_cast<int>(k);
            for (int j : in.index_set) {
                if (!spend(work)) return false;
                auto sit = in.select_of.find(std::make_pair(a, j));
                if (sit == in.select_of.end()) return false;
                int sel = sit->second;
                int rj = uf.find(j), rs = uf.find(sel);
                auto ij = val.find(rj), is = val.find(rs);
                if (ij == val.end() || is == val.end()) return false;
                Integer key = ij->second, value = is->second;
                if (value != def) av.entries[key] = value;
                else av.entries.erase(key);
            }
            m.arrays[a] = av;
        }
    }
    return true;
}

// Recursive search. Appends certificate nodes to `nodes` on UNSAT branches.
struct SearchRet {
    enum class K { sat, unsat, unknown } k = K::unknown;
    ArraysModel model;
    int root = -1;
};

inline SearchRet search(const Instance& in, std::vector<ArraysLiteral>& path,
                        std::size_t& work, std::vector<ArraysCertNode>& nodes) {
    UF uf(0);
    std::vector<ArraysLiteral> diseq;
    if (!closure(in, path, work, uf, diseq)) return {};
    int v = first_violation(uf, diseq, work);
    if (v == -2) return {};
    if (v >= 0) {
        ArraysCertNode leaf;
        leaf.leaf = true; leaf.violated = v;
        int id = static_cast<int>(nodes.size());
        nodes.push_back(leaf);
        SearchRet r; r.k = SearchRet::K::unsat; r.root = id; return r;
    }
    int li = first_unsatisfied(in, uf);
    if (li < 0) {
        SearchRet r;
        ArraysModel m;
        if (!build_model(in, uf, m, work)) return {};
        r.k = SearchRet::K::sat; r.model = std::move(m);
        return r;
    }
    ArraysCertNode node;
    node.lemma = li;
    int myid = static_cast<int>(nodes.size());
    nodes.push_back(node); // reserve; children filled below by index
    std::size_t nchildren = in.lemmas[li].size();
    for (std::size_t d = 0; d < nchildren; ++d) {
        path.push_back(in.lemmas[li][d]);
        SearchRet sub = search(in, path, work, nodes);
        path.pop_back();
        if (sub.k == SearchRet::K::sat) return sub;      // found a model
        if (sub.k == SearchRet::K::unknown) return {};   // budget exhausted
        nodes[myid].children.push_back(sub.root);
    }
    SearchRet r; r.k = SearchRet::K::unsat; r.root = myid; return r;
}

// Independent structural term evaluation for the model checker.
struct SemVal {
    bool is_array = false;
    Integer elem;
    ArrayValue arr;
};

inline Integer array_lookup(const ArrayValue& a, const Integer& i) {
    auto it = a.entries.find(i);
    return it == a.entries.end() ? a.default_value : it->second;
}

inline bool array_equal(const ArrayValue& a, const ArrayValue& b) {
    if (!(a.default_value == b.default_value)) return false;
    std::set<Integer> keys;
    for (const auto& kv : a.entries) keys.insert(kv.first);
    for (const auto& kv : b.entries) keys.insert(kv.first);
    for (const auto& k : keys)
        if (!(array_lookup(a, k) == array_lookup(b, k))) return false;
    return true;
}

inline bool eval_term(const ArraysProblem& p, const ArraysModel& m, int id,
                      std::map<int, SemVal>& memo, std::size_t& work,
                      SemVal& out) {
    if (!spend(work)) return false;
    auto mit = memo.find(id);
    if (mit != memo.end()) { out = mit->second; return true; }
    if (id < 0 || static_cast<std::size_t>(id) >= p.terms.size()) return false;
    const auto& t = p.terms[id];
    SemVal r;
    if (t.kind == ArraysTermKind::variable) {
        if (t.sort == ArraysSort::element) {
            auto it = m.elements.find(id);
            if (it == m.elements.end()) return false;
            r.is_array = false; r.elem = it->second;
        } else {
            auto it = m.arrays.find(id);
            if (it == m.arrays.end()) return false;
            r.is_array = true; r.arr = it->second;
        }
    } else if (t.kind == ArraysTermKind::store) {
        SemVal a, i, v;
        if (!eval_term(p, m, t.arg0, memo, work, a)) return false;
        if (!a.is_array) return false;
        if (!eval_term(p, m, t.arg1, memo, work, i)) return false;
        if (i.is_array) return false;
        if (!eval_term(p, m, t.arg2, memo, work, v)) return false;
        if (v.is_array) return false;
        r.is_array = true;
        r.arr = a.arr;
        if (v.elem == r.arr.default_value) r.arr.entries.erase(i.elem);
        else r.arr.entries[i.elem] = v.elem;
    } else if (t.kind == ArraysTermKind::select) {
        SemVal a, i;
        if (!eval_term(p, m, t.arg0, memo, work, a)) return false;
        if (!a.is_array) return false;
        if (!eval_term(p, m, t.arg1, memo, work, i)) return false;
        if (i.is_array) return false;
        r.is_array = false;
        r.elem = array_lookup(a.arr, i.elem);
    } else {
        return false; // bound_var / non-ground
    }
    memo[id] = r;
    out = r;
    return true;
}

} // namespace arrays_detail

// ---------------------------------------------------------------------------
// Independent model checker
// ---------------------------------------------------------------------------
// Validates `model` against ALL assertions by structurally interpreting every
// term. It shares NO state with the solver: it neither runs congruence closure
// nor trusts any derived value. Returns false on any violated assertion, an
// ill-typed evaluation, an unsupported problem, or work exhaustion.
inline bool check_arrays_model(const ArraysProblem& p, const ArraysModel& m,
                               std::size_t max_work = 1000000) {
    std::size_t work = max_work;
    if (p.has_quantifiers || p.non_conjunctive || p.unsupported_combination)
        return false;
    for (const auto& a : p.assertions) {
        if (!arrays_detail::spend(work)) return false;
        using namespace arrays_detail;
        // Validate ids/sort without rebuilding the universe.
        if (a.lhs < 0 || a.rhs < 0 ||
            static_cast<std::size_t>(a.lhs) >= p.terms.size() ||
            static_cast<std::size_t>(a.rhs) >= p.terms.size()) return false;
        if (p.terms[a.lhs].sort != p.terms[a.rhs].sort) return false;
        std::map<int, SemVal> memo;
        SemVal L, R;
        if (!eval_term(p, m, a.lhs, memo, work, L)) return false;
        if (!eval_term(p, m, a.rhs, memo, work, R)) return false;
        if (L.is_array != R.is_array) return false;
        bool eq;
        if (L.is_array) eq = array_equal(L.arr, R.arr);
        else eq = (L.elem == R.elem);
        if (a.equality != eq) return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Independent UNSAT certificate checker
// ---------------------------------------------------------------------------
inline bool check_arrays_certificate(const ArraysProblem& p,
                                     const ArraysCertificate& cert,
                                     std::size_t max_work = 1000000) {
    std::size_t work = max_work;
    using namespace arrays_detail;
    Instance in;
    if (!build_instance(p, in, work)) return false;
    if (cert.root < 0 || static_cast<std::size_t>(cert.root) >= cert.nodes.size())
        return false;

    // Recursive walk with cycle/depth guard. Each internal node must split on
    // a real derived lemma, with exactly one child per disjunct. Each leaf must
    // name a disequality that is genuinely violated under its path.
    std::vector<int> on_path;
    std::function<bool(int, std::vector<ArraysLiteral>&)> walk =
        [&](int nid, std::vector<ArraysLiteral>& path) -> bool {
            if (!spend(work)) return false;
            if (nid < 0 || static_cast<std::size_t>(nid) >= cert.nodes.size())
                return false;
            if (static_cast<std::size_t>(on_path.size()) > cert.nodes.size())
                return false; // too deep / cyclic
            for (int x : on_path) if (x == nid) return false; // cycle
            on_path.push_back(nid);
            const auto& node = cert.nodes[nid];
            bool ok = false;
            if (node.leaf) {
                UF uf(0);
                std::vector<ArraysLiteral> diseq;
                if (!closure(in, path, work, uf, diseq)) { ok = false; }
                else if (node.violated < 0 ||
                         static_cast<std::size_t>(node.violated) >= diseq.size()) {
                    ok = false;
                } else {
                    const auto& d = diseq[node.violated];
                    ok = (uf.find(d.lhs) == uf.find(d.rhs));
                }
            } else {
                if (node.lemma < 0 ||
                    static_cast<std::size_t>(node.lemma) >= in.lemmas.size()) {
                    ok = false;
                } else if (node.children.size() != in.lemmas[node.lemma].size()) {
                    ok = false;
                } else {
                    ok = true;
                    for (std::size_t d = 0; d < node.children.size(); ++d) {
                        path.push_back(in.lemmas[node.lemma][d]);
                        bool child_ok = walk(node.children[d], path);
                        path.pop_back();
                        if (!child_ok) { ok = false; break; }
                    }
                }
            }
            on_path.pop_back();
            return ok;
        };
    std::vector<ArraysLiteral> path;
    return walk(cert.root, path);
}

// ---------------------------------------------------------------------------
// Solver
// ---------------------------------------------------------------------------
inline ArraysResult solve_arrays(const ArraysProblem& p,
                                 std::size_t max_work = 1000000) {
    ArraysResult result;
    std::size_t work = max_work;
    using namespace arrays_detail;
    Instance in;
    if (!build_instance(p, in, work)) return result; // unknown

    std::vector<ArraysCertNode> nodes;
    std::vector<ArraysLiteral> path;
    SearchRet r = search(in, path, work, nodes);

    if (r.k == SearchRet::K::sat) {
        // Independent validation of the model against ALL assertions.
        if (check_arrays_model(p, r.model, max_work)) {
            result.status = ArraysStatus::sat;
            result.model = std::move(r.model);
        }
        return result; // model rejected -> unknown
    }
    if (r.k == SearchRet::K::unsat) {
        ArraysCertificate cert;
        cert.nodes = std::move(nodes);
        cert.root = r.root;
        if (check_arrays_certificate(p, cert, max_work)) {
            result.status = ArraysStatus::unsat;
            result.certificate = std::move(cert);
        }
        return result; // certificate rejected -> unknown
    }
    return result; // unknown (budget / incompleteness)
}

} // namespace smtlib2::arrays
