#ifndef DYNAMO_SEMANTIC_EXT_A01_HPP
#define DYNAMO_SEMANTIC_EXT_A01_HPP

// ===========================================================================
// Dynamo canonical semantic model — AUTHORITY layer (A01).
//
// This header ADDS strict validation, semantic-version compatibility, a
// versioned model registry with a deterministic digest, stable-id/query
// helpers, and a sound structural-equivalence fast path ON TOP OF the FROZEN
// published contract `dynamo::sem::SemanticModel` in <dynamo/semantic.hpp>.
//
// It does NOT edit, replace, or shadow the frozen model. There is NO competing
// opcode catalogue. Everything lives in namespace dynamo::sem::a01 to avoid ODR
// collisions when all agent headers are included together at integration.
//
// Design rules honored:
//   * everything is `inline` + header-only (standard library only);
//   * deterministic outputs (std::map ordering, canonical serialization);
//   * proven/certified only from a discharged obligation or a SOUND fast path:
//     structurally_equivalent is a reflexivity/canonical-form fast path ONLY;
//     `false` is "not established here" (Unknown), NEVER "disproved";
//   * no UB: guarded recursion depth, checked arg counts, unsigned widths;
//   * conservative: unsupported/malformed constructs produce explicit issues,
//     never silent approximations.
// ===========================================================================

#include <dynamo/semantic.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dynamo {
namespace sem {
namespace a01 {

inline constexpr const char* kRegistryProtocol = "dynamo.model-registry/v1";

// ==========================================================================
// Internal helpers (detail namespace — not part of the published surface).
// ==========================================================================
namespace detail {

inline bool is_binary_arith(Op o) {
    switch (o) {
    case Op::Add: case Op::Sub: case Op::Mul:
    case Op::And: case Op::Or: case Op::Xor:
    case Op::Shl: case Op::LShr: case Op::AShr:
    case Op::UDiv: case Op::URem: case Op::SDiv: case Op::SRem:
        return true;
    default:
        return false;
    }
}
inline bool is_compare(Op o) {
    switch (o) {
    case Op::Eq: case Op::Ne:
    case Op::ULT: case Op::ULE: case Op::UGT: case Op::UGE:
    case Op::SLT: case Op::SLE: case Op::SGT: case Op::SGE:
        return true;
    default:
        return false;
    }
}
inline bool is_effectful(Op o) {
    switch (o) {
    case Op::Load: case Op::Store: case Op::StateRead:
    case Op::StateWrite: case Op::Trap: case Op::Call:
        return true;
    default:
        return false;
    }
}
inline bool contains_effectful(const SemExpr& e) {
    if (is_effectful(e.op)) return true;
    for (const auto& a : e.args)
        if (contains_effectful(a)) return true;
    return false;
}

struct InferredEffects {
    bool reads = false;
    bool writes = false;
    bool trap = false;
};
inline InferredEffects infer_effects(const SemExpr& e) {
    InferredEffects r;
    switch (e.op) {
    case Op::Load: case Op::StateRead: r.reads = true; break;
    case Op::Store: case Op::StateWrite: r.writes = true; break;
    case Op::Trap: r.trap = true; break;
    case Op::Call: r.reads = true; r.writes = true; break; // conservative
    default: break;
    }
    for (const auto& a : e.args) {
        InferredEffects x = infer_effects(a);
        r.reads = r.reads || x.reads;
        r.writes = r.writes || x.writes;
        r.trap = r.trap || x.trap;
    }
    return r;
}

// Recursive, whole-tree type check of a SemExpr against an operation's declared
// operand types. FATAL issues are "real errors"; WARNING issues are advisory.
inline void typecheck_expr(const SemExpr& e,
                           const std::map<std::string, Type>& otypes,
                           ValidationReport& rep,
                           const std::string& where,
                           std::size_t depth) {
    if (depth > 256) {
        rep.issues.push_back({where, "semantic expression nesting exceeds 256", true});
        return;
    }
    const std::string tag(op_name(e.op));
    const std::string loc = where + "/" + tag;

    // Width cap applies to EVERY node, not just the root (frozen validate()
    // only checks the root).
    if (e.width > 64)
        rep.issues.push_back({loc, "node width " + std::to_string(e.width) +
                                      " exceeds 64 bits", true});

    auto need_args = [&](std::size_t n) {
        if (e.args.size() != n)
            rep.issues.push_back({loc, tag + " expects " + std::to_string(n) +
                                          " argument(s), got " +
                                          std::to_string(e.args.size()), true});
    };
    auto leaf_no_args = [&]() {
        if (!e.args.empty())
            rep.issues.push_back({loc, tag + " must not have arguments", false});
    };

    switch (e.op) {
    case Op::Const:
        leaf_no_args();
        break;
    case Op::Var: {
        leaf_no_args();
        auto it = otypes.find(e.name);
        if (it == otypes.end()) {
            rep.issues.push_back({loc, "variable '" + e.name +
                                          "' is not a declared operand (width unchecked)", false});
        } else if (e.width != it->second.width) {
            rep.issues.push_back({loc, "variable '" + e.name + "' width " +
                                          std::to_string(e.width) +
                                          " does not match operand type width " +
                                          std::to_string(it->second.width), true});
        }
        break;
    }
    case Op::StateRead:
        leaf_no_args();
        break;
    case Op::Trap:
    case Op::Undef:
    case Op::Poison:
        leaf_no_args();
        break;
    case Op::Not:
    case Op::Neg:
    case Op::Freeze:
        need_args(1);
        if (e.args.size() == 1 && e.args[0].width != e.width)
            rep.issues.push_back({loc, tag + " operand width " +
                                          std::to_string(e.args[0].width) +
                                          " does not match node width " +
                                          std::to_string(e.width), true});
        break;
    case Op::Zext:
    case Op::Sext:
    case Op::Trunc:
    case Op::Bitcast:
        need_args(1);
        if (e.args.size() == 1) {
            if ((e.op == Op::Zext || e.op == Op::Sext) && e.width < e.args[0].width)
                rep.issues.push_back({loc, tag + " result narrower than source", false});
            if (e.op == Op::Trunc && e.width > e.args[0].width)
                rep.issues.push_back({loc, tag + " result wider than source", false});
        }
        break;
    case Op::Select:
        need_args(3);
        if (e.args.size() == 3) {
            if (e.args[0].width != 1)
                rep.issues.push_back({loc, "Select condition width should be 1 (bool)", false});
            if (e.args[1].width != e.width || e.args[2].width != e.width)
                rep.issues.push_back({loc, "Select arm widths do not match node width " +
                                              std::to_string(e.width), true});
        }
        break;
    case Op::Load:
        need_args(1);
        break;
    case Op::Store:
        need_args(2);
        if (e.width != 0)
            rep.issues.push_back({loc, "Store result width should be 0 (statement)", false});
        break;
    case Op::StateWrite:
        if (e.width != 0)
            rep.issues.push_back({loc, "StateWrite result width should be 0 (statement)", false});
        break;
    case Op::Call:
    case Op::Seq:
    case Op::Parallel:
        break; // variable-arity / statement lists; args still checked recursively
    default:
        if (is_binary_arith(e.op)) {
            need_args(2);
            if (e.args.size() == 2 &&
                (e.args[0].width != e.width || e.args[1].width != e.width))
                rep.issues.push_back({loc, tag + " operand widths [" +
                                              std::to_string(e.args[0].width) + "," +
                                              std::to_string(e.args[1].width) +
                                              "] do not match node width " +
                                              std::to_string(e.width), true});
        } else if (is_compare(e.op)) {
            need_args(2);
            if (e.width != 1)
                rep.issues.push_back({loc, tag + " result width should be 1 (bool)", false});
            if (e.args.size() == 2 && e.args[0].width != e.args[1].width)
                rep.issues.push_back({loc, tag + " compares differing operand widths", false});
        }
        break;
    }

    for (const auto& a : e.args)
        typecheck_expr(a, otypes, rep, loc, depth + 1);
}

} // namespace detail

// ==========================================================================
// 1. Strict validation (the authoritative gate).
// ==========================================================================
inline ValidationReport validate_strict(const SemanticModel& m) {
    ValidationReport rep;

    if (m.name().empty())
        rep.issues.push_back({"$.name", "model name is empty", true});

    // Semantic versioning: the model's own version is metadata. Being off the
    // 1.0 line is an advisory WARNING (does not flip ok()); compatibility gating
    // is the job of version_compatible()/ModelRegistry::compatible().
    if (!(m.version() == kModelVersion))
        rep.issues.push_back({"$.version", "model version " + m.version().to_string() +
                                              " differs from protocol version " +
                                              kModelVersion.to_string() +
                                              " (advisory; gate with version_compatible)", false});

    if (m.size() == 0)
        rep.issues.push_back({"$.operations", "model has no operations", false});

    std::set<std::string> seen;
    for (const auto& o : m.operations()) {
        const std::string w = "$.operations[" + o.name + "]";
        if (o.name.empty()) {
            rep.issues.push_back({w, "empty operation name", true});
            continue;
        }
        if (!seen.insert(o.name).second)
            rep.issues.push_back({w, "duplicate operation name", true});

        // Constraint index bounds + WidthIn width sanity.
        for (const auto& c : o.constraints) {
            for (unsigned ix : c.indices)
                if (static_cast<std::size_t>(ix) >= o.operands.size())
                    rep.issues.push_back({w, "constraint index " + std::to_string(ix) +
                                                  " out of range (" +
                                                  std::to_string(o.operands.size()) +
                                                  " operands)", true});
            if (c.kind == TypeConstraint::Kind::WidthIn) {
                if (c.widths.empty())
                    rep.issues.push_back({w, "WidthIn constraint has no widths", false});
                for (unsigned ww : c.widths)
                    if (ww > 64)
                        rep.issues.push_back({w, "WidthIn width " + std::to_string(ww) +
                                                      " exceeds 64 bits", true});
            }
        }

        // Full-tree SemExpr type check against declared operand widths/types.
        std::map<std::string, Type> otypes;
        for (const auto& a : o.operands) otypes[a.name] = a.type;
        detail::typecheck_expr(o.semantics, otypes, rep, w, 0);

        // Root result width vs declared result type width.
        if (o.results.size() == 1) {
            if (o.semantics.width != o.results[0].type.width)
                rep.issues.push_back({w, "semantics result width " +
                                              std::to_string(o.semantics.width) +
                                              " does not match declared result type width " +
                                              std::to_string(o.results[0].type.width), true});
        } else if (o.results.empty()) {
            if (o.semantics.width != 0)
                rep.issues.push_back({w, "operation has no results but semantics has "
                                              "non-zero width", false});
        }

        // Effect / trait consistency.
        bool pure_trait = std::find(o.traits.begin(), o.traits.end(), Trait::Pure) !=
                          o.traits.end();
        if (pure_trait) {
            if (!o.effects.pure())
                rep.issues.push_back({w, "declares Pure trait but has non-pure effects (" +
                                              o.effects.to_string() + ")", true});
            if (detail::contains_effectful(o.semantics))
                rep.issues.push_back({w, "declares Pure trait but semantics contains "
                                              "effectful nodes", true});
        }
        if (o.effects.pure() && o.results.empty())
            rep.issues.push_back({w, "pure operation has no results", true});
        if (o.traits.empty() && !o.effects.pure())
            rep.issues.push_back({w, "effectful operation declares no traits", false});

        detail::InferredEffects inf = detail::infer_effects(o.semantics);
        if (inf.reads && !o.effects.has(Effect::ReadsMemory) &&
            !o.effects.has(Effect::StateRead))
            rep.issues.push_back({w, "semantics reads memory/state but ReadsMemory/"
                                          "StateRead not declared", false});
        if (inf.writes && !o.effects.has(Effect::WritesMemory) &&
            !o.effects.has(Effect::StateWrite))
            rep.issues.push_back({w, "semantics writes memory/state but WritesMemory/"
                                          "StateWrite not declared", false});
        if (inf.trap && !o.effects.has(Effect::MayTrap))
            rep.issues.push_back({w, "semantics contains Trap but MayTrap not declared", false});
    }
    return rep;
}

// Semantic-version compatibility (same major.minor line).
inline bool version_compatible(const Version& a, const Version& b) {
    return a.compatible_with(b);
}

// ==========================================================================
// 2. Stable-id / query helpers (declaration order preserved -> deterministic).
//    Returned pointers point into model.operations(); valid while model lives.
// ==========================================================================
inline std::vector<const OperationDecl*> query_by_effect(const SemanticModel& m, Effect e) {
    std::vector<const OperationDecl*> r;
    for (const auto& o : m.operations())
        if (o.effects.has(e)) r.push_back(&o);
    return r;
}
inline std::vector<const OperationDecl*> query_by_trait(const SemanticModel& m, Trait t) {
    std::vector<const OperationDecl*> r;
    for (const auto& o : m.operations())
        if (std::find(o.traits.begin(), o.traits.end(), t) != o.traits.end())
            r.push_back(&o);
    return r;
}
inline std::vector<const OperationDecl*>
query_by_representation(const SemanticModel& m, std::string_view rep) {
    std::vector<const OperationDecl*> r;
    for (const auto& o : m.operations())
        if (std::string_view(o.representation) == rep) r.push_back(&o);
    return r;
}
inline const OperationDecl* query_by_id(const SemanticModel& m, EntityId id) {
    for (const auto& o : m.operations())
        if (o.id() == id) return &o;
    return nullptr;
}
inline std::map<std::string, EntityId> id_table(const SemanticModel& m) {
    std::map<std::string, EntityId> t;
    for (const auto& o : m.operations()) t[o.name] = o.id();
    return t;
}

// ==========================================================================
// 3. Structural equivalence — SOUND REFLEXIVITY FAST PATH ONLY.
//    `true`  : canonical S-expressions are byte-identical (width is part of
//              identity) -> a reflexivity/canonical-form-equality fast path,
//              safe to treat as proof-grade for THIS equivalence.
//    `false` : NOT established by this fast path -> downstream must treat as
//              Unknown, NEVER as Disproved. This is not a semantic decision.
// ==========================================================================
inline bool structurally_equivalent(const SemExpr& a, const SemExpr& b) {
    return expr_to_sexp(a) == expr_to_sexp(b);
}

// ==========================================================================
// 4. Versioned model registry with a deterministic, stable digest.
// ==========================================================================
struct ModelRegistry {
    // Rejects an empty name or a model that fails strict validation. Re-adding
    // an existing name replaces it (idempotent).
    bool add(const SemanticModel& m) {
        if (m.name().empty()) return false;
        if (!validate_strict(m).ok()) return false;
        models_.insert_or_assign(m.name(), m);
        return true;
    }
    // Stable pointer thanks to std::map node stability; nullptr if absent.
    const SemanticModel* get(std::string name) const {
        auto it = models_.find(name);
        return it == models_.end() ? nullptr : &it->second;
    }
    // True iff both names exist and their Versions share the same major.minor.
    bool compatible(std::string a, std::string b) const {
        auto ia = models_.find(a);
        auto ib = models_.find(b);
        if (ia == models_.end() || ib == models_.end()) return false;
        return ia->second.version().compatible_with(ib->second.version());
    }
    std::vector<std::string> names() const {
        std::vector<std::string> r;
        for (const auto& kv : models_) r.push_back(kv.first);
        return r;
    }
    std::string to_json() const {
        json::J root = json::J::O();
        root.obj.emplace_back("protocol", json::J::S(kRegistryProtocol));
        // Hashes are stored as decimal STRINGS: EntityId is uint64_t and may
        // exceed LLONG_MAX, so a JSON integer (long long) would be lossy/ambiguous.
        root.obj.emplace_back("digest", json::J::S(std::to_string(digest())));
        json::J arr = json::J::A();
        for (const auto& kv : models_) {
            json::J e = json::J::O();
            e.obj.emplace_back("name", json::J::S(kv.first));
            e.obj.emplace_back("version", json::J::S(kv.second.version().to_string()));
            e.obj.emplace_back("canonical_hash",
                               json::J::S(std::to_string(kv.second.canonical_hash())));
            e.obj.emplace_back("model", json::J::S(kv.second.to_json()));
            arr.arr.push_back(std::move(e));
        }
        root.obj.emplace_back("models", std::move(arr));
        return json::write(root);
    }
    // Digest depends ONLY on (name, version, canonical_hash) of each stored
    // model, in sorted-by-name order: deterministic, insertion-order independent,
    // and NOT derived from to_json()'s own digest field (no circularity).
    EntityId digest() const {
        std::string s = std::string(kRegistryProtocol) + "|";
        for (const auto& kv : models_)
            s += kv.first + "@" + kv.second.version().to_string() + "#" +
                 std::to_string(kv.second.canonical_hash()) + ";";
        return stable_id(s);
    }
    static ModelRegistry from_json(std::string_view text) {
        json::J root = json::parse(text);
        if (root.str("protocol") != kRegistryProtocol)
            throw std::runtime_error("not a dynamo.model-registry/v1 document");
        ModelRegistry r;
        if (const auto* arr = root.array("models"))
            for (const auto& e : *arr) {
                SemanticModel m = SemanticModel::from_json(e.str("model"));
                r.add(m); // validation re-run on reconstruction
            }
        return r;
    }

private:
    std::map<std::string, SemanticModel> models_;
};

// ==========================================================================
// 5. JSON-level strict validation (extension).
//    SemanticModel::from_json silently DROPS duplicate operation names
//    (add_operation's false result is ignored), so duplicate-name tampering is
//    undetectable at the SemanticModel level. This overload inspects the raw
//    .sem.json text first, then delegates to validate_strict(model).
// ==========================================================================
inline ValidationReport validate_strict_json(std::string_view text) {
    ValidationReport rep;
    json::J root;
    try {
        root = json::parse(text);
    } catch (const std::exception& ex) {
        rep.issues.push_back({"$.json", std::string("malformed JSON: ") + ex.what(), true});
        return rep;
    }
    if (root.str("protocol") != kProtocol)
        rep.issues.push_back({"$.protocol", "not a dynamo.semantic-model/v1 document", true});
    if (const auto* arr = root.array("operations")) {
        std::set<std::string> seen;
        for (const auto& j : *arr) {
            std::string n = j.str("name");
            if (!seen.insert(n).second)
                rep.issues.push_back({"$.operations[" + n + "]",
                                     "duplicate operation name in JSON (from_json "
                                     "would silently drop it)", true});
        }
    }
    try {
        SemanticModel m = SemanticModel::from_json(text);
        ValidationReport mr = validate_strict(m);
        for (auto& i : mr.issues) rep.issues.push_back(i);
    } catch (const std::exception& ex) {
        rep.issues.push_back({"$.json", std::string("cannot load model: ") + ex.what(), true});
    }
    return rep;
}

} // namespace a01
} // namespace sem
} // namespace dynamo

#endif // DYNAMO_SEMANTIC_EXT_A01_HPP
