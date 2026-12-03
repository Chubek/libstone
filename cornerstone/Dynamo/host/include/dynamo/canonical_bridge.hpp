#ifndef DYNAMO_CANONICAL_BRIDGE_HPP
#define DYNAMO_CANONICAL_BRIDGE_HPP

// ===========================================================================
// W08 -- Consolidation bridge into the canonical semantic model.
// Protocol: dynamo.canonical-bridge/v1
//
// The canonical model is <dynamo/semantic.hpp> (FROZEN). Every downstream
// engine must consume ONE `dynamo::sem::SemanticModel`, not a private opcode
// catalogue. This header adapts the legacy declaration carriers that already
// exist in Dynamo into that model:
//
//   * legacy `dynamo::Model` operation records (untyped: name/operands/result)
//   * CCAMR-ingested declarations (A02 `dynamo::sem::a02::ingest`)
//   * typed SSA programs (`dynamo::SsaProgram`)
//   * register-VM and stack-VM profiles
//
// DESIGN RULE -- NO DUPLICATED OPERATION SEMANTICS
//   The bridge NEVER supplies an instruction's meaning. It only transports an
//   already-canonical SemExpr from exactly one origin:
//
//     - a caller-supplied `BridgeDecl::semantics` (canonical S-expression), or
//     - the result of A02's CCAMR ingest (which itself builds SemExpr via the
//       canonical parser), or
//     - a legacy profile binding that the caller maps, by name, to a canonical
//       declaration in `BridgeCatalog`.
//
//   Legacy register/stack VM `semantics` fields are opaque Firestone binding
//   strings (e.g. "i64.add.checked"), not SemExpr. They are never interpreted
//   here: an unmapped binding is an explicit rejection, never a guessed
//   semantics. The same is true for legacy `dynamo::Operation`, which carries
//   names only.
//
// HEADER-ONLY / LINK-FREE
//   The core accepts plain-data `BridgeDecl` / `LegacyModelView` values. It
//   does not call `dynamo::Model` accessors (those live in ldynamo.cpp), so a
//   consumer can adopt a linked Model with
//   `legacy_model_view(m.name(), m.kind(), m.operations())` and then stay
//   header-only. The SSA/VM overloads only read POD fields that are defined
//   inline in their headers; no library is linked.
//
// HONEST LIMITATIONS (see also the W08 report)
//   * `SemanticModel` v1 describes operations only. Architectural state,
//     register files, stack effects, encodings, lifting policy and SSA/CFG
//     structure are OUT OF SCOPE and are reported as notes, not silently
//     represented as semantics.
//   * Bridging validates declarations and usage signatures; it does not run
//     `verify_ssa_program`, execute a VM, or prove anything. `ok()` means
//     "no unsupported item was encountered and the canonical model validates",
//     never "the program is correct".
//   * Residual duplication that remains in the repository (and is NOT added
//     to here): the Firestone-backed VM execution subset implements fixed
//     `i64.*`/`i32.*` binding meanings outside the canonical model, and the
//     SSA interchange's fixed `add/sub/mul/eq` semantics likewise live in
//     Firestone. This bridge refuses to duplicate either; callers must supply
//     canonical declarations for those names if they want them bridged.
// ===========================================================================

#include <dynamo/ccamr_profile.hpp>
#include <dynamo/ldynamo.hpp>
#include <dynamo/register_vm.hpp>
#include <dynamo/semantic.hpp>
#include <dynamo/ssa.hpp>
#include <dynamo/stack_vm.hpp>

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace dynamo::sem::bridge {

inline constexpr const char *kBridgeProtocol = "dynamo.canonical-bridge/v1";

// ---------------------------------------------------------------------------
// Source kinds and report
// ---------------------------------------------------------------------------
enum class SourceKind {
    Declarations,       // caller-supplied BridgeDecl list
    LegacyModel,        // dynamo::Model operation records (via POD view)
    CcamrDeclaration,   // A02 ingest of a CCAMR declaration
    SsaProgram,         // typed SSA program
    RegisterVmProfile,  // register VM declaration profile
    StackVmProfile,     // stack VM declaration profile
};

inline std::string_view to_string(SourceKind k) {
    switch (k) {
    case SourceKind::Declarations: return "declarations";
    case SourceKind::LegacyModel: return "legacy-model";
    case SourceKind::CcamrDeclaration: return "ccamr-declaration";
    case SourceKind::SsaProgram: return "ssa-program";
    case SourceKind::RegisterVmProfile: return "register-vm-profile";
    case SourceKind::StackVmProfile: return "stack-vm-profile";
    }
    return "unknown";
}

// One explicitly refused item. `code` is stable and machine-checkable;
// `item` names the offending operation/instruction/binding; `detail` explains
// why it cannot be bridged. Rejections are never approximations: the affected
// declaration is absent from the returned model.
struct BridgeRejection {
    std::string code;
    std::string item;
    std::string detail;
    std::optional<std::size_t> index; // zero-based source position, if any
};

struct BridgeReport {
    SourceKind source = SourceKind::Declarations;
    std::string source_name;
    std::string detail;
    std::size_t source_items = 0;     // declarations/instructions examined
    SemanticModel model;
    std::vector<BridgeRejection> rejected;
    std::vector<std::string> notes;   // out-of-scope metadata, not a failure
    std::string validation;           // SemanticModel::validate().to_string()

    std::size_t count() const { return model.size(); }

    // True only when every examined item was bridged, at least one operation
    // exists, and the canonical model has no fatal validation issue.
    bool ok() const { return rejected.empty() && model.size() > 0; }

    // Deterministic: accepted operations are stored sorted by name and
    // rejections are sorted at finalization. Two runs on the same input, or on
    // a reordered-but-equivalent input, produce the same bytes.
    std::string to_json() const;
    EntityId canonical_hash() const { return stable_id(to_json()); }
};

// ---------------------------------------------------------------------------
// Plain-data declaration description (the link-free core)
// ---------------------------------------------------------------------------
struct BridgeOperand {
    std::string name;
    std::string type; // canonical type string, e.g. "int:32", "bool", "vec:4:int:8"
};

struct BridgeDecl {
    std::string name;
    std::string representation = "custom";
    std::vector<BridgeOperand> operands;
    std::vector<BridgeOperand> results;
    std::vector<std::string> traits;      // canonical trait names
    std::vector<std::string> effects;     // canonical effect names
    std::vector<std::string> constraints; // canonical constraint strings
    std::string semantics;                // canonical S-expression (required)
    std::string origin;                   // provenance label, not serialized
};

// Legacy `dynamo::Model` adapter. Construct from a linked model with:
//   legacy_model_view(m.name(), m.kind(), m.operations())
struct LegacyModelView {
    std::string name;
    std::string kind;
    std::vector<dynamo::Operation> operations;
};

inline LegacyModelView legacy_model_view(std::string name, std::string kind,
                                         std::vector<dynamo::Operation> operations) {
    return LegacyModelView{std::move(name), std::move(kind), std::move(operations)};
}

// ---------------------------------------------------------------------------
// Catalog: canonical declarations plus explicit opaque-binding mappings
// ---------------------------------------------------------------------------
struct BridgeCatalog {
    std::vector<BridgeDecl> declarations;
    // Opaque legacy binding string -> canonical declaration name. A binding is
    // a provenance mapping, not an alternative semantics.
    std::map<std::string, std::string> bindings;

    bool empty() const { return declarations.empty(); }

    bool add(BridgeDecl decl) {
        for (const auto &d : declarations)
            if (d.name == decl.name) return false;
        declarations.push_back(std::move(decl));
        return true;
    }

    void bind(std::string binding, std::string declaration_name) {
        bindings[std::move(binding)] = std::move(declaration_name);
    }

    const BridgeDecl *find(std::string_view name) const {
        for (const auto &d : declarations)
            if (d.name == name) return &d;
        return nullptr;
    }

    const BridgeDecl *resolve_binding(std::string_view binding) const {
        auto it = bindings.find(std::string(binding));
        if (it == bindings.end()) return nullptr;
        return find(it->second);
    }

    // Copy a canonical model into the plain-data form. This is a structural
    // copy (SemExpr S-expression, type names, effect/trait names), not a second
    // semantics; it is what lets a CCAMR-ingested model feed the SSA/VM paths.
    static BridgeCatalog from_model(const SemanticModel &model) {
        BridgeCatalog c;
        for (const auto &op : model.operations()) {
            BridgeDecl d;
            d.name = op.name;
            d.representation = op.representation;
            for (const auto &o : op.operands)
                d.operands.push_back({o.name, o.type.to_string()});
            for (const auto &o : op.results)
                d.results.push_back({o.name, o.type.to_string()});
            for (auto t : op.traits) d.traits.emplace_back(trait_name(t));
            for (auto e : {Effect::Pure, Effect::ReadsMemory, Effect::WritesMemory,
                           Effect::MayTrap, Effect::MayDiverge, Effect::Observable,
                           Effect::External, Effect::Control, Effect::StateRead,
                           Effect::StateWrite})
                if (op.effects.has(e)) d.effects.emplace_back(effect_name(e));
            for (const auto &con : op.constraints) d.constraints.push_back(con.to_string());
            d.semantics = expr_to_sexp(op.semantics);
            d.origin = "canonical-model";
            c.declarations.push_back(std::move(d));
        }
        return c;
    }
};

// ---------------------------------------------------------------------------
// Public entry points
// ---------------------------------------------------------------------------
inline BridgeReport from_declarations(const std::vector<BridgeDecl> &decls,
                                      std::string model_name,
                                      const Budget &budget = {});
inline BridgeReport from_legacy_model(const LegacyModelView &view,
                                      const BridgeCatalog &catalog,
                                      const Budget &budget = {});
inline BridgeReport from_ccamr_declaration(std::string_view ccamr_sexp,
                                           const Budget &budget = {});
inline BridgeReport from_ssa_program(const SsaProgram &program,
                                     const BridgeCatalog &catalog,
                                     const Budget &budget = {});
inline BridgeReport from_register_vm(const RegisterVmProfile &profile,
                                     const BridgeCatalog &catalog,
                                     std::string model_name = "register-vm",
                                     const Budget &budget = {});
inline BridgeReport from_stack_vm(const StackVmProfile &profile,
                                  const BridgeCatalog &catalog,
                                  std::string model_name = "stack-vm",
                                  const Budget &budget = {});

// ---------------------------------------------------------------------------
// Implementation details
// ---------------------------------------------------------------------------
namespace detail {

inline void reject(BridgeReport &r, std::string code, std::string item,
                   std::string why, std::optional<std::size_t> index = std::nullopt) {
    r.rejected.push_back(
        BridgeRejection{std::move(code), std::move(item), std::move(why), index});
}

inline void note(BridgeReport &r, std::string text) {
    for (const auto &n : r.notes)
        if (n == text) return;
    r.notes.push_back(std::move(text));
}

inline std::string rejected_json(const BridgeRejection &x) {
    json::J j = json::J::O();
    j.obj.emplace_back("code", json::J::S(x.code));
    j.obj.emplace_back("item", json::J::S(x.item));
    j.obj.emplace_back("detail", json::J::S(x.detail));
    if (x.index) j.obj.emplace_back("index", json::J::I((long long)*x.index));
    return json::write(j);
}

inline std::string report_json(const BridgeReport &r) {
    json::J root = json::J::O();
    root.obj.emplace_back("protocol", json::J::S(kBridgeProtocol));
    root.obj.emplace_back("source", json::J::S(std::string(to_string(r.source))));
    root.obj.emplace_back("source_name", json::J::S(r.source_name));
    root.obj.emplace_back("detail", json::J::S(r.detail));
    root.obj.emplace_back("source_items", json::J::I((long long)r.source_items));
    root.obj.emplace_back("count", json::J::I((long long)r.count()));
    root.obj.emplace_back("ok", json::J::B(r.ok()));
    root.obj.emplace_back("validation", json::J::S(r.validation));
    json::J rej = json::J::A();
    for (const auto &x : r.rejected) rej.arr.push_back(json::parse(rejected_json(x)));
    root.obj.emplace_back("rejected", std::move(rej));
    json::J notes = json::J::A();
    for (const auto &n : r.notes) notes.arr.push_back(json::J::S(n));
    root.obj.emplace_back("notes", std::move(notes));
    root.obj.emplace_back("model", json::parse(r.model.to_json()));
    return json::write(root);
}

inline void sort_rejections(BridgeReport &r) {
    std::sort(r.rejected.begin(), r.rejected.end(),
              [](const BridgeRejection &a, const BridgeRejection &b) {
                  return std::tie(a.code, a.item, a.index, a.detail) <
                         std::tie(b.code, b.item, b.index, b.detail);
              });
}

inline void finalize(BridgeReport &r) {
    if (r.model.size() > 0) {
        ValidationReport v = r.model.validate();
        r.validation = v.to_string();
        if (!v.ok()) {
            reject(r, "bridge.invalid-model", r.model.name(),
                   "canonical validation failed: " + v.to_string());
            r.model = SemanticModel(r.model.name().empty() ? "bridge" : r.model.name());
            r.detail += " [model cleared after canonical validation failure]";
        }
    } else {
        r.validation = "valid";
        if (r.rejected.empty())
            reject(r, "bridge.empty", r.source_name,
                   "no operation declarations were bridged");
    }
    sort_rejections(r);
}

// Strict canonical type parse: the string must round-trip through the
// canonical Type representation, so "i32" / "int:032" are rejected instead of
// being silently coerced.
inline bool parse_type(const std::string &s, Type &out, std::string &why) {
    if (s.empty()) { why = "empty type string"; return false; }
    try {
        Type t = type_from_string(s);
        if (t.to_string() != s) {
            why = "non-canonical type string '" + s + "' (canonical form '" +
                  t.to_string() + "')";
            return false;
        }
        switch (t.kind) {
        case TypeKind::Int:
        case TypeKind::Float:
        case TypeKind::Bits:
            if (t.width == 0) { why = "zero-width type '" + s + "'"; return false; }
            break;
        case TypeKind::Vector:
            if (t.width == 0 || t.name.empty()) {
                why = "malformed vector type '" + s + "'";
                return false;
            }
            break;
        case TypeKind::Pointer:
        case TypeKind::Token:
        case TypeKind::Custom:
            if (t.name.empty()) { why = "missing name in type '" + s + "'"; return false; }
            break;
        case TypeKind::Bool:
            break;
        }
        out = std::move(t);
        return true;
    } catch (const std::exception &e) {
        why = std::string("unknown type: ") + e.what();
        return false;
    }
}

inline bool parse_ssa_type(const std::string &s, Type &out, std::string &why) {
    // Exact spellings only: the interchange format is a closed subset. This
    // rejects "i01", "i128", "int:32" and any other near-miss.
    if (s == "i1") { out = t_int(1); return true; }
    if (s == "i8") { out = t_int(8); return true; }
    if (s == "i16") { out = t_int(16); return true; }
    if (s == "i32") { out = t_int(32); return true; }
    if (s == "i64") { out = t_int(64); return true; }
    why = "unsupported SSA type '" + s + "' (expected i1/i8/i16/i32/i64)";
    return false;
}

inline bool parse_constraint(const std::string &s, TypeConstraint &out,
                             std::string &why) {
    auto lp = s.find('(');
    auto rp = s.rfind(')');
    if (lp == std::string::npos || rp == std::string::npos || rp != s.size() - 1 ||
        lp > rp) {
        why = "malformed constraint '" + s + "'";
        return false;
    }
    std::string head = s.substr(0, lp);
    TypeConstraint c;
    if (head == "Equal") c.kind = TypeConstraint::Kind::Equal;
    else if (head == "SameWidth") c.kind = TypeConstraint::Kind::SameWidth;
    else if (head == "Integer") c.kind = TypeConstraint::Kind::Integer;
    else if (head == "Distinct") c.kind = TypeConstraint::Kind::Distinct;
    else if (head == "WidthIn") {
        why = "WidthIn constraints are not bridgeable: canonical to_string() "
              "omits the width set, so preserving it would be lossy";
        return false;
    } else {
        why = "unknown constraint kind '" + head + "'";
        return false;
    }

    std::string body = s.substr(lp + 1, rp - lp - 1);
    std::size_t pos = 0;
    while (pos <= body.size()) {
        auto comma = body.find(',', pos);
        std::string tok = body.substr(pos, comma == std::string::npos
                                               ? std::string::npos
                                               : comma - pos);
        if (tok.empty()) { why = "empty constraint index in '" + s + "'"; return false; }
        unsigned v = 0;
        auto res = std::from_chars(tok.data(), tok.data() + tok.size(), v);
        if (res.ec != std::errc{} || res.ptr != tok.data() + tok.size()) {
            why = "non-numeric constraint index in '" + s + "'";
            return false;
        }
        c.indices.push_back(v);
        if (comma == std::string::npos) break;
        pos = comma + 1;
    }
    out = std::move(c);
    return true;
}

inline bool build_operation(const BridgeDecl &d, const Budget &budget,
                            OperationDecl &out, BridgeRejection &why) {
    why.item = d.name;
    if (d.name.empty()) {
        why.code = "decl.empty-name";
        why.detail = "operation name is empty";
        return false;
    }
    if (d.semantics.empty()) {
        why.code = "decl.missing-semantics";
        why.detail = "no canonical semantics S-expression was supplied; the "
                     "bridge never invents instruction semantics";
        return false;
    }

    OperationDecl op;
    op.name = d.name;
    op.representation = d.representation.empty() ? "custom" : d.representation;

    auto add_operand = [&](const BridgeOperand &b, std::vector<Operand> &dest) {
        if (b.name.empty()) {
            why.code = "decl.empty-operand-name";
            why.detail = "operand/result name is empty";
            return false;
        }
        Type t;
        std::string twhy;
        if (!parse_type(b.type, t, twhy)) {
            why.code = "decl.unknown-type";
            why.detail = "operand '" + b.name + "': " + twhy;
            return false;
        }
        dest.push_back(Operand{b.name, std::move(t)});
        return true;
    };
    for (const auto &o : d.operands)
        if (!add_operand(o, op.operands)) return false;
    for (const auto &o : d.results)
        if (!add_operand(o, op.results)) return false;

    std::set<std::string> seen_traits;
    for (const auto &t : d.traits) {
        auto tr = trait_from_name(t);
        if (!tr) {
            why.code = "decl.unknown-trait";
            why.detail = "unknown trait '" + t + "'";
            return false;
        }
        if (!seen_traits.insert(t).second) {
            why.code = "decl.duplicate-trait";
            why.detail = "duplicate trait '" + t + "'";
            return false;
        }
        op.traits.push_back(*tr);
    }

    std::set<std::string> seen_effects;
    for (const auto &e : d.effects) {
        auto ef = effect_from_name(e);
        if (!ef) {
            why.code = "decl.unknown-effect";
            why.detail = "unknown effect '" + e + "'";
            return false;
        }
        if (!seen_effects.insert(e).second) {
            why.code = "decl.duplicate-effect";
            why.detail = "duplicate effect '" + e + "'";
            return false;
        }
        op.effects.add(*ef);
    }

    for (const auto &c : d.constraints) {
        TypeConstraint tc;
        std::string cwhy;
        if (!parse_constraint(c, tc, cwhy)) {
            why.code = "decl.unsupported-constraint";
            why.detail = cwhy;
            return false;
        }
        op.constraints.push_back(std::move(tc));
    }

    // Validate the semantics tree BEFORE the canonical parser can coerce an
    // unknown op tag to Op::Undef (the A02 guard, reused rather than copied).
    try {
        a02::detail::Sexp tree =
            a02::detail::SexpReader(d.semantics, budget.max_depth).parse();
        if (a02::detail::count_nodes(tree) > budget.max_nodes) {
            why.code = "decl.semantics-budget";
            why.detail = "semantics node count exceeds budget.max_nodes";
            return false;
        }
        a02::detail::SemBuild b = a02::detail::build_semexpr(tree);
        if (b.status == a02::ProfileStatus::Unsupported) {
            why.code = "decl.unsupported-semantics";
            why.detail = b.reason;
            return false;
        }
        if (b.status != a02::ProfileStatus::Ok) {
            why.code = "decl.malformed-semantics";
            why.detail = b.reason;
            return false;
        }
        op.semantics = std::move(b.expr);
    } catch (const a02::detail::sexp_depth_error &e) {
        why.code = "decl.semantics-budget";
        why.detail = std::string("semantics nesting: ") + e.what();
        return false;
    } catch (const a02::detail::sexp_syntax_error &e) {
        why.code = "decl.malformed-semantics";
        why.detail = std::string("malformed semantics S-expression: ") + e.what();
        return false;
    } catch (const std::exception &e) {
        why.code = "decl.malformed-semantics";
        why.detail = std::string("semantics parse failed: ") + e.what();
        return false;
    }

    out = std::move(op);
    return true;
}

inline bool catalog_ok(const BridgeCatalog &catalog, BridgeReport &r) {
    std::set<std::string> names;
    bool ok = true;
    for (const auto &d : catalog.declarations) {
        if (!names.insert(d.name).second) {
            reject(r, "catalog.duplicate-declaration", d.name,
                   "duplicate declaration name in BridgeCatalog");
            ok = false;
        }
    }
    return ok;
}

inline void insert_sorted(const std::map<std::string, OperationDecl> &accepted,
                          SemanticModel &model) {
    for (const auto &kv : accepted) model.add_operation(kv.second);
}

inline std::string model_name_for(std::string_view prefix, std::string_view name) {
    if (name.empty()) return std::string(prefix);
    return std::string(prefix) + ":" + std::string(name);
}

} // namespace detail

// ---------------------------------------------------------------------------
// Core: plain-data declarations -> canonical model
// ---------------------------------------------------------------------------
inline BridgeReport from_declarations(const std::vector<BridgeDecl> &decls,
                                      std::string model_name,
                                      const Budget &budget) {
    BridgeReport r;
    r.source = SourceKind::Declarations;
    r.source_name = model_name;
    r.source_items = decls.size();
    if (model_name.empty()) {
        detail::reject(r, "bridge.empty-name", "", "model name is empty");
        model_name = "bridge";
    }

    std::map<std::string, OperationDecl> accepted;
    for (std::size_t i = 0; i < decls.size(); ++i) {
        OperationDecl op;
        BridgeRejection why;
        if (!detail::build_operation(decls[i], budget, op, why)) {
            why.index = i;
            r.rejected.push_back(std::move(why));
            continue;
        }
        if (accepted.count(op.name)) {
            detail::reject(r, "decl.duplicate", op.name,
                           "duplicate operation name", i);
            continue;
        }
        accepted.emplace(op.name, std::move(op));
    }

    r.model = SemanticModel(model_name);
    detail::insert_sorted(accepted, r.model);
    r.detail = "bridged " + std::to_string(accepted.size()) + " of " +
               std::to_string(decls.size()) + " declaration(s)";
    detail::finalize(r);
    return r;
}

// ---------------------------------------------------------------------------
// A02 CCAMR declaration ingestion
// ---------------------------------------------------------------------------
inline BridgeReport from_ccamr_declaration(std::string_view ccamr_sexp,
                                           const Budget &budget) {
    BridgeReport r;
    r.source = SourceKind::CcamrDeclaration;
    r.source_items = 1;

    a02::IngestResult ing = a02::ingest(ccamr_sexp, budget);
    r.detail = ing.detail;
    if (ing.status != a02::ProfileStatus::Ok) {
        detail::reject(r, std::string("ccamr.") + a02::to_string(ing.status),
                       "ccamr-declaration", ing.detail);
        for (const auto &x : ing.rejected)
            detail::reject(r, "ccamr.unsupported", x, "A02 rejected this construct");
        r.model = SemanticModel("ccamr");
        r.source_name = "ccamr";
        detail::finalize(r);
        return r;
    }

    r.model = ing.model;
    r.source_name = r.model.name();
    r.source_items = r.model.size();
    for (const auto &x : ing.rejected)
        detail::reject(r, "ccamr.unsupported", x, "A02 rejected this construct");
    r.detail = "ingested CCAMR declaration: " + std::to_string(r.model.size()) +
               " operation(s); no callbacks executed";
    detail::finalize(r);
    return r;
}

// ---------------------------------------------------------------------------
// Legacy dynamo::Model operation records
// ---------------------------------------------------------------------------
inline BridgeReport from_legacy_model(const LegacyModelView &view,
                                      const BridgeCatalog &catalog,
                                      const Budget &budget) {
    BridgeReport r;
    r.source = SourceKind::LegacyModel;
    r.source_name = view.name;
    r.source_items = view.operations.size();
    detail::catalog_ok(catalog, r);

    if (view.name.empty())
        detail::reject(r, "legacy.empty-name", "", "legacy model name is empty");

    std::map<std::string, OperationDecl> accepted;
    std::set<std::string> seen;
    for (std::size_t i = 0; i < view.operations.size(); ++i) {
        const auto &legacy = view.operations[i];
        if (!seen.insert(legacy.name).second) {
            detail::reject(r, "legacy.duplicate-operation", legacy.name,
                           "duplicate legacy operation name", i);
            continue;
        }
        const BridgeDecl *d = catalog.find(legacy.name);
        if (!d) {
            detail::reject(r, "legacy.unbound-operation", legacy.name,
                           "legacy operation records carry no semantics; add a "
                           "canonical declaration to BridgeCatalog",
                           i);
            continue;
        }

        OperationDecl op;
        BridgeRejection why;
        if (!detail::build_operation(*d, budget, op, why)) {
            why.index = i;
            r.rejected.push_back(std::move(why));
            continue;
        }

        bool shape_ok = true;
        if (op.operands.size() != legacy.operands.size()) {
            detail::reject(r, "legacy.operand-count", legacy.name,
                           "legacy operation has " +
                               std::to_string(legacy.operands.size()) +
                               " operand(s), canonical declaration has " +
                               std::to_string(op.operands.size()),
                           i);
            shape_ok = false;
        } else {
            for (std::size_t k = 0; k < op.operands.size(); ++k) {
                if (op.operands[k].name != legacy.operands[k]) {
                    detail::reject(r, "legacy.operand-name", legacy.name,
                                   "operand " + std::to_string(k) + " is '" +
                                       legacy.operands[k] + "' in the legacy model "
                                       "but '" + op.operands[k].name +
                                       "' in the canonical declaration; refusing "
                                       "to rename",
                                   i);
                    shape_ok = false;
                    break;
                }
            }
        }

        if (legacy.result) {
            if (op.results.size() != 1) {
                detail::reject(r, "legacy.result-count", legacy.name,
                               "legacy operation has one result but the canonical "
                               "declaration has " +
                                   std::to_string(op.results.size()),
                               i);
                shape_ok = false;
            } else if (op.results[0].name != *legacy.result) {
                detail::reject(r, "legacy.result-name", legacy.name,
                               "result is '" + *legacy.result +
                                   "' in the legacy model but '" +
                                   op.results[0].name +
                                   "' in the canonical declaration; refusing to "
                                   "rename",
                               i);
                shape_ok = false;
            }
        } else if (!op.results.empty()) {
            detail::reject(r, "legacy.result-count", legacy.name,
                           "legacy operation has no result but the canonical "
                           "declaration has " +
                               std::to_string(op.results.size()),
                           i);
            shape_ok = false;
        }

        if (!shape_ok) continue;
        if (!accepted.emplace(op.name, std::move(op)).second)
            detail::reject(r, "legacy.duplicate-operation", legacy.name,
                           "duplicate accepted operation", i);
    }

    r.model = SemanticModel(detail::model_name_for("legacy", view.name));
    detail::insert_sorted(accepted, r.model);
    if (!view.kind.empty())
        r.detail = "legacy model kind '" + view.kind + "': bridged " +
                   std::to_string(accepted.size()) + " of " +
                   std::to_string(view.operations.size()) + " operation(s)";
    else
        r.detail = "bridged " + std::to_string(accepted.size()) + " of " +
                   std::to_string(view.operations.size()) + " operation(s)";
    detail::note(r, "legacy Model carries operation names only; every semantic "
                    "detail came from BridgeCatalog declarations");
    detail::finalize(r);
    return r;
}

// ---------------------------------------------------------------------------
// Typed SSA programs
// ---------------------------------------------------------------------------
namespace detail {

inline bool resolve_ssa_operand(const SsaOperand &a,
                                const std::map<std::string, Type> &env,
                                Type &out, std::string &why) {
    if (std::holds_alternative<std::string>(a.value)) {
        const auto &name = std::get<std::string>(a.value);
        auto it = env.find(name);
        if (it == env.end()) {
            why = "use of undefined SSA value '" + name + "'";
            return false;
        }
        out = it->second;
        return true;
    }
    if (a.type.empty()) {
        why = "immediate operand has no type";
        return false;
    }
    return parse_ssa_type(a.type, out, why);
}

} // namespace detail

inline BridgeReport from_ssa_program(const SsaProgram &program,
                                     const BridgeCatalog &catalog,
                                     const Budget &budget) {
    BridgeReport r;
    r.source = SourceKind::SsaProgram;
    r.source_name = program.ir;
    detail::catalog_ok(catalog, r);

    if (program.blocks.empty())
        detail::reject(r, "ssa.empty-program", program.ir, "program has no blocks");

    std::map<std::string, Type> env;
    for (const auto &p : program.parameters) {
        Type t;
        std::string why;
        if (!detail::parse_ssa_type(p.type, t, why)) {
            detail::reject(r, "ssa.unsupported-type", p.id + ":" + p.type, why);
            continue;
        }
        if (!env.emplace(p.id, std::move(t)).second)
            detail::reject(r, "ssa.duplicate-definition", p.id,
                           "duplicate SSA value definition");
    }

    std::map<std::string, OperationDecl> accepted;
    std::set<std::string> built_ok;
    std::size_t flat = 0;

    for (const auto &block : program.blocks) {
        for (const auto &inst : block.instructions) {
            const std::size_t index = flat++;
            ++r.source_items;

            const BridgeDecl *d = catalog.find(inst.op);
            if (!d) {
                detail::reject(r, "ssa.unbound-operation", inst.op,
                               "SSA operation has no canonical declaration; the "
                               "bridge does not invent semantics from its name",
                               index);
                continue;
            }

            OperationDecl op;
            BridgeRejection why;
            if (!detail::build_operation(*d, budget, op, why)) {
                why.index = index;
                r.rejected.push_back(std::move(why));
                continue;
            }

            // Operand arity: phi consumes `incoming`, others consume `args`.
            // Branch/jump `targets` are control-flow edges, not value operands.
            std::size_t actual_operands =
                inst.op == "phi" ? inst.incoming.size() : inst.args.size();
            if (actual_operands != op.operands.size()) {
                detail::reject(r, "ssa.operand-count", inst.op,
                               "instruction has " + std::to_string(actual_operands) +
                                   " value operand(s), canonical declaration has " +
                                   std::to_string(op.operands.size()),
                               index);
                continue;
            }

            bool types_ok = true;
            for (std::size_t k = 0; k < actual_operands; ++k) {
                const SsaOperand &arg =
                    inst.op == "phi" ? inst.incoming[k].value : inst.args[k];
                Type actual;
                std::string why_t;
                if (!detail::resolve_ssa_operand(arg, env, actual, why_t)) {
                    detail::reject(r, "ssa.undefined-value", inst.op, why_t, index);
                    types_ok = false;
                    continue;
                }
                if (actual != op.operands[k].type) {
                    detail::reject(r, "ssa.operand-type", inst.op,
                                   "operand " + std::to_string(k) + " is " +
                                       actual.to_string() + ", canonical declaration "
                                       "expects " + op.operands[k].type.to_string(),
                                   index);
                    types_ok = false;
                }
            }
            if (!types_ok) continue;

            if (inst.result) {
                if (op.results.size() != 1) {
                    detail::reject(r, "ssa.result-count", inst.op,
                                   "SSA instruction defines a result but the "
                                   "canonical declaration has " +
                                       std::to_string(op.results.size()) +
                                       " result(s)",
                                   index);
                    continue;
                }
                if (!inst.type || inst.type->empty()) {
                    detail::reject(r, "ssa.missing-result-type", *inst.result,
                                   "SSA value definition has no type", index);
                    continue;
                }
                Type actual;
                std::string why_t;
                if (!detail::parse_ssa_type(*inst.type, actual, why_t)) {
                    detail::reject(r, "ssa.unsupported-type",
                                   *inst.result + ":" + *inst.type, why_t, index);
                    continue;
                }
                if (actual != op.results[0].type) {
                    detail::reject(r, "ssa.result-type", inst.op,
                                   "result is " + actual.to_string() +
                                       ", canonical declaration expects " +
                                       op.results[0].type.to_string(),
                                   index);
                    continue;
                }
                if (!env.emplace(*inst.result, actual).second) {
                    detail::reject(r, "ssa.duplicate-definition", *inst.result,
                                   "duplicate SSA value definition", index);
                    continue;
                }
            } else if (!op.results.empty()) {
                detail::reject(r, "ssa.result-count", inst.op,
                               "SSA instruction has no result but the canonical "
                               "declaration has " +
                                   std::to_string(op.results.size()) + " result(s)",
                               index);
                continue;
            }

            if (!built_ok.insert(op.name).second) continue;
            accepted.emplace(op.name, std::move(op));
        }
    }

    std::string name = detail::model_name_for("ssa", program.ir);
    r.model = SemanticModel(name);
    detail::insert_sorted(accepted, r.model);
    r.detail = "bridged " + std::to_string(accepted.size()) +
               " canonical operation(s) from " +
               std::to_string(r.source_items) + " SSA instruction(s)";
    detail::note(r, "SSA bridging checks typed declaration signatures only; it "
                    "does not verify dominance, CFG or execution");
    detail::finalize(r);
    return r;
}

// ---------------------------------------------------------------------------
// Register VM declaration profile
// ---------------------------------------------------------------------------
inline BridgeReport from_register_vm(const RegisterVmProfile &profile,
                                     const BridgeCatalog &catalog,
                                     std::string model_name,
                                     const Budget &budget) {
    BridgeReport r;
    r.source = SourceKind::RegisterVmProfile;
    r.source_name = model_name;
    r.source_items = profile.operations.size();
    detail::catalog_ok(catalog, r);

    std::map<std::string, std::string> binding_of;
    std::set<std::string> seen_bindings;
    for (const auto &[op, binding] : profile.semantics) {
        if (!seen_bindings.insert(op).second) {
            detail::reject(r, "register-vm.duplicate-binding", op,
                           "duplicate semantics binding for operation '" + op + "'");
            continue;
        }
        binding_of.emplace(op, binding);
    }

    std::map<std::string, OperationDecl> accepted;
    std::set<std::string> seen_ops;
    for (std::size_t i = 0; i < profile.operations.size(); ++i) {
        const std::string &op_name = profile.operations[i];
        if (!seen_ops.insert(op_name).second) {
            detail::reject(r, "register-vm.duplicate-operation", op_name,
                           "duplicate operation in profile", i);
            continue;
        }
        auto bit = binding_of.find(op_name);
        if (bit == binding_of.end()) {
            detail::reject(r, "register-vm.unbound-semantics", op_name,
                           "profile declares no semantics binding for this "
                           "operation; it is documentation-only and cannot be "
                           "bridged without an explicit canonical declaration",
                           i);
            continue;
        }
        const BridgeDecl *d = catalog.resolve_binding(bit->second);
        if (!d) {
            detail::reject(r, "register-vm.unknown-binding", op_name,
                           "opaque binding '" + bit->second + "' is not mapped to "
                           "a canonical declaration in BridgeCatalog",
                           i);
            continue;
        }
        OperationDecl op;
        BridgeRejection why;
        if (!detail::build_operation(*d, budget, op, why)) {
            why.index = i;
            r.rejected.push_back(std::move(why));
            continue;
        }
        if (!accepted.emplace(op.name, std::move(op)).second) {
            // A second profile name may legitimately share a canonical
            // operation (pseudo/mnemonic alias). The canonical model describes
            // operations, not instruction spellings, so this is not a failure.
            detail::note(r, "multiple profile operations resolve to one canonical "
                            "operation; the model keeps one declaration");
        }
    }

    for (const auto &[op, binding] : profile.semantics) {
        (void)binding;
        if (!seen_ops.count(op))
            detail::reject(r, "register-vm.undeclared-binding", op,
                           "semantics binding names an undeclared operation");
    }

    r.model = SemanticModel(detail::model_name_for("register-vm", model_name));
    detail::insert_sorted(accepted, r.model);
    r.detail = "bridged " + std::to_string(accepted.size()) + " of " +
               std::to_string(profile.operations.size()) + " register-VM operation(s)";
    if (!profile.register_type.empty() || profile.register_count != 0 ||
        !profile.state.empty() || !profile.register_state.empty() ||
        !profile.memory_state.empty() || !profile.normalise.empty() ||
        !profile.recover.empty())
        detail::note(r, "register/state/lifting declarations are not represented "
                        "by dynamo.semantic-model/v1; only operation semantics "
                        "were bridged");
    detail::finalize(r);
    return r;
}

// ---------------------------------------------------------------------------
// Stack VM declaration profile
// ---------------------------------------------------------------------------
inline BridgeReport from_stack_vm(const StackVmProfile &profile,
                                  const BridgeCatalog &catalog,
                                  std::string model_name,
                                  const Budget &budget) {
    BridgeReport r;
    r.source = SourceKind::StackVmProfile;
    r.source_name = model_name;
    r.source_items = profile.instructions.size();
    detail::catalog_ok(catalog, r);

    std::map<std::string, OperationDecl> accepted;
    std::set<std::string> seen;
    for (std::size_t i = 0; i < profile.instructions.size(); ++i) {
        const auto &inst = profile.instructions[i];
        if (!seen.insert(inst.name).second) {
            detail::reject(r, "stack-vm.duplicate-instruction", inst.name,
                           "duplicate instruction name in profile", i);
            continue;
        }
        if (!inst.semantics) {
            detail::reject(r, "stack-vm.unbound-semantics", inst.name,
                           "instruction declares no semantics binding; it is "
                           "documentation-only and cannot be bridged without an "
                           "explicit canonical declaration",
                           i);
            continue;
        }
        const BridgeDecl *d = catalog.resolve_binding(*inst.semantics);
        if (!d) {
            detail::reject(r, "stack-vm.unknown-binding", inst.name,
                           "opaque binding '" + *inst.semantics + "' is not mapped "
                           "to a canonical declaration in BridgeCatalog",
                           i);
            continue;
        }
        OperationDecl op;
        BridgeRejection why;
        if (!detail::build_operation(*d, budget, op, why)) {
            why.index = i;
            r.rejected.push_back(std::move(why));
            continue;
        }
        if (op.operands.size() != inst.pop || op.results.size() != inst.push) {
            detail::reject(r, "stack-vm.stack-effect", inst.name,
                           "declared stack effect pop=" + std::to_string(inst.pop) +
                               " push=" + std::to_string(inst.push) +
                               " disagrees with canonical signature operands=" +
                               std::to_string(op.operands.size()) +
                               " results=" + std::to_string(op.results.size()),
                           i);
            continue;
        }
        if (!accepted.emplace(op.name, std::move(op)).second) {
            // Two instruction names may share one canonical operation; the
            // stack effect was already checked against the same declaration.
            detail::note(r, "multiple profile instructions resolve to one "
                            "canonical operation; the model keeps one declaration");
        }
    }

    r.model = SemanticModel(detail::model_name_for("stack-vm", model_name));
    detail::insert_sorted(accepted, r.model);
    r.detail = "bridged " + std::to_string(accepted.size()) + " of " +
               std::to_string(profile.instructions.size()) +
               " stack-VM instruction(s)";
    if (!profile.value_type.empty() || !profile.verification.empty() ||
        !profile.state.empty())
        detail::note(r, "value type, verification policy, state and encodings are "
                        "not represented by dynamo.semantic-model/v1; only "
                        "operation semantics were bridged");
    detail::finalize(r);
    return r;
}

// ---------------------------------------------------------------------------
// BridgeReport serialization (defined here so it sees detail helpers)
// ---------------------------------------------------------------------------
inline std::string BridgeReport::to_json() const { return detail::report_json(*this); }

} // namespace dynamo::sem::bridge

#endif // DYNAMO_CANONICAL_BRIDGE_HPP
