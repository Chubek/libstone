#ifndef DYNAMO_A02_CCAMR_PROFILE_HPP
#define DYNAMO_A02_CCAMR_PROFILE_HPP

// ===========================================================================
// A02 -- CCAMR ingestion & executable semantic profiles.
// Protocol: dynamo.ccamr-profile/v1    (see contracts/A02-interface.md)
//
// A02 translates a SUPPORTED subset of CCAMR Lua declarations -- represented
// as a serialized, IMMUTABLE S-expression AST string -- into the canonical
// dynamo::sem::SemanticModel, and provides deterministic, resource-bounded,
// capability-gated evaluation of bounded callbacks.
//
// It does NOT parse Lua and does NOT reimplement CCAMR's Lua engine. The
// Lua -> immutable sexp AST step is the job of the headstone/CCAMR Pebble
// (adapter interop/adapters/ccamr-ast.lua, contract dynamo.ast.v1, trust
// "checked"); A02 consumes a normalized projection of that AST. Bounded
// evaluation follows the headstone/CCAMR lua_invariant.cpp discipline
// (dynamo.invariants.v1): no Lua VM, no host capabilities, no callbacks,
// unsupported source / errors / resource exhaustion are reported explicitly.
//
// Design rules honored here:
//   * consumes ONLY the frozen <dynamo/semantic.hpp> canonical model; no
//     competing opcode catalogue, no edits to semantic.hpp.
//   * semantics sub-forms are parsed with sem::sexp_to_expr (as required),
//     but the raw sexp tree is validated FIRST so unknown op tags -- which
//     sexp_to_expr would silently coerce to Op::Undef -- are rejected
//     EXPLICITLY (Unsupported) and never approximated.
//   * capability whitelist = pure ops only; anything else => CapabilityDenied.
//   * evaluation runs on a COPY of the (const) inputs (immutability), with
//     node-count / parse-depth / step budgets enforced deterministically;
//     exhaustion yields BudgetExceeded with NO partial value.
//   * bounded concrete evaluation is evidence, never universal proof; no
//     proved/certified claim is ever produced here.
// ===========================================================================

#include <dynamo/semantic.hpp>

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dynamo::sem::a02 {

enum class ProfileStatus { Ok, Unsupported, BudgetExceeded, Malformed, CapabilityDenied };

inline const char* to_string(ProfileStatus s) {
    switch (s) {
    case ProfileStatus::Ok: return "Ok";
    case ProfileStatus::Unsupported: return "Unsupported";
    case ProfileStatus::BudgetExceeded: return "BudgetExceeded";
    case ProfileStatus::Malformed: return "Malformed";
    case ProfileStatus::CapabilityDenied: return "CapabilityDenied";
    }
    return "Malformed";
}

struct IngestResult {
    ProfileStatus status = ProfileStatus::Malformed;
    SemanticModel model;
    std::vector<std::string> rejected;
    std::string detail;
};

struct CallbackResult {
    ProfileStatus status = ProfileStatus::Malformed;
    EvalResult value;
    std::string reason;
};

// --------------------------------------------------------------------------
// Capability whitelist (pure ops only). Defined first so detail helpers can
// use it. Everything not enumerated here is DENIED.
// --------------------------------------------------------------------------
inline bool capability_allowed(Op op) {
    switch (op) {
    // leaves
    case Op::Const:
    case Op::Var:
    // arithmetic / bitwise / shifts / division (pure, deterministic; div-by-0
    // is a faithful trap, not UB, and yields a conservative undefined value)
    case Op::Add: case Op::Sub: case Op::Mul:
    case Op::And: case Op::Or: case Op::Xor:
    case Op::Shl: case Op::LShr: case Op::AShr:
    case Op::UDiv: case Op::URem: case Op::SDiv: case Op::SRem:
    // unary
    case Op::Not: case Op::Neg:
    // comparisons
    case Op::Eq: case Op::Ne:
    case Op::ULT: case Op::ULE: case Op::UGT: case Op::UGE:
    case Op::SLT: case Op::SLE: case Op::SGT: case Op::SGE:
    // select + conversions
    case Op::Select:
    case Op::Zext: case Op::Sext: case Op::Trunc: case Op::Bitcast:
        return true;
    // memory / state / control / trap / undef / poison / external: DENIED
    default:
        return false;
    }
}

namespace detail {

// ----- immutable generic S-expression AST ---------------------------------
struct Sexp {
    bool is_atom = true;
    std::string atom;        // atom value (string contents for quoted atoms)
    bool quoted = false;     // did this atom come from a quoted string?
    std::vector<Sexp> list;  // children when is_atom == false
};

struct sexp_syntax_error : std::runtime_error {
    using std::runtime_error::runtime_error;
};
struct sexp_depth_error : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// Recursive-descent reader; recursion is bounded by max_depth (from the
// Budget), so a malicious deep input cannot exhaust the host stack.
class SexpReader {
public:
    SexpReader(std::string_view s, std::size_t max_depth)
        : s_(s), max_depth_(max_depth) {}

    Sexp parse() {
        Sexp top = node(0);
        ws();
        if (pos_ != s_.size())
            throw sexp_syntax_error("trailing content after top-level form");
        return top;
    }

private:
    std::string_view s_;
    std::size_t pos_ = 0;
    std::size_t max_depth_;

    void ws() {
        while (pos_ < s_.size() &&
               std::isspace(static_cast<unsigned char>(s_[pos_]))) ++pos_;
    }

    Sexp node(std::size_t depth) {
        if (depth > max_depth_)
            throw sexp_depth_error("sexp nesting exceeds budget.max_depth");
        ws();
        if (pos_ >= s_.size())
            throw sexp_syntax_error("unexpected end of input");
        char c = s_[pos_];
        if (c == '(') {
            ++pos_;
            Sexp lst;
            lst.is_atom = false;
            for (;;) {
                ws();
                if (pos_ >= s_.size())
                    throw sexp_syntax_error("unterminated list");
                if (s_[pos_] == ')') { ++pos_; break; }
                lst.list.push_back(node(depth + 1));
            }
            return lst;
        }
        if (c == ')')
            throw sexp_syntax_error("unexpected ')'");
        if (c == '"') {
            ++pos_;
            std::string v;
            while (pos_ < s_.size() && s_[pos_] != '"') {
                char d = s_[pos_++];
                if (d == '\\' && pos_ < s_.size()) d = s_[pos_++];
                v += d;
            }
            if (pos_ >= s_.size())
                throw sexp_syntax_error("unterminated string");
            ++pos_; // closing quote
            Sexp a;
            a.is_atom = true;
            a.atom = std::move(v);
            a.quoted = true;
            return a;
        }
        // bare atom
        std::size_t st = pos_;
        while (pos_ < s_.size() &&
               !std::isspace(static_cast<unsigned char>(s_[pos_])) &&
               s_[pos_] != '(' && s_[pos_] != ')') ++pos_;
        Sexp a;
        a.is_atom = true;
        a.atom = std::string(s_.substr(st, pos_ - st));
        a.quoted = false;
        return a;
    }
};

// Deterministic re-serialization: used to hand the semantics sub-form to
// sem::sexp_to_expr (the canonical parser required by the task).
inline std::string sexp_string(const Sexp& n) {
    if (n.is_atom)
        return n.quoted ? std::string(quote(n.atom)) : n.atom;
    std::string r = "(";
    for (std::size_t i = 0; i < n.list.size(); ++i) {
        if (i) r += " ";
        r += sexp_string(n.list[i]);
    }
    return r + ")";
}

inline std::size_t count_nodes(const Sexp& n) {
    std::size_t c = 1;
    if (!n.is_atom)
        for (const auto& ch : n.list) c += count_nodes(ch);
    return c;
}

// Canonical widths are non-negative decimal atoms. Rejecting '-'/'+' here
// prevents a negative width silently becoming a huge unsigned width.
inline bool is_width_atom(const std::string& s) {
    if (s.empty()) return false;
    for (char c : s)
        if (!std::isdigit(static_cast<unsigned char>(c))) return false;
    return true;
}

// Ops that require a leading atom field immediately after the width
// (Const imm; Var/StateRead name; StateWrite/Call name).
inline bool op_needs_field(Op op) {
    switch (op) {
    case Op::Const: case Op::Var: case Op::StateRead:
    case Op::StateWrite: case Op::Call:
        return true;
    default:
        return false;
    }
}

// Minimum number of list-child arguments a canonical op requires.
inline int op_min_args(Op op) {
    switch (op) {
    case Op::Not: case Op::Neg:
    case Op::Zext: case Op::Sext: case Op::Trunc: case Op::Bitcast:
    case Op::Freeze: case Op::Load: case Op::StateWrite:
        return 1;
    case Op::Add: case Op::Sub: case Op::Mul:
    case Op::And: case Op::Or: case Op::Xor:
    case Op::Shl: case Op::LShr: case Op::AShr:
    case Op::UDiv: case Op::URem: case Op::SDiv: case Op::SRem:
    case Op::Eq: case Op::Ne:
    case Op::ULT: case Op::ULE: case Op::UGT: case Op::UGE:
    case Op::SLT: case Op::SLE: case Op::SGT: case Op::SGE:
    case Op::Store:
        return 2;
    case Op::Select:
        return 3;
    default: // Const, Var, StateRead, Trap, Undef, Poison, Seq, Parallel, Call
        return 0;
    }
}

struct SemClass {
    ProfileStatus structural = ProfileStatus::Ok; // becomes Malformed
    std::vector<std::string> unsupported_ops;     // unknown op tags
    std::string detail;
};

// Validate one semantic sub-form tree BEFORE calling sexp_to_expr. This is the
// guard against the silent `op_from_name(tag).value_or(Op::Undef)` coercion:
// any unknown op tag is collected (=> explicit Unsupported), and structural
// problems (bare atom, non-numeric width, missing field, wrong arity) are
// reported as Malformed. Never appro ximates.
inline void classify_sem(const Sexp& n, SemClass& out) {
    if (n.is_atom) {
        out.structural = ProfileStatus::Malformed;
        out.detail = "bare atom used where a SemExpr node is required";
        return;
    }
    if (n.list.size() < 2) {
        out.structural = ProfileStatus::Malformed;
        out.detail = "SemExpr node has fewer than 2 elements (op + width)";
        return;
    }
    const Sexp& head = n.list[0];
    const Sexp& width = n.list[1];
    if (!head.is_atom || head.atom.empty()) {
        out.structural = ProfileStatus::Malformed;
        out.detail = "SemExpr head is not a non-empty atom";
        return;
    }
    if (!width.is_atom || !is_width_atom(width.atom)) {
        out.structural = ProfileStatus::Malformed;
        out.detail = "SemExpr width is not a non-negative integer atom";
        return;
    }

    std::optional<Op> op = op_from_name(head.atom);
    if (!op) {
        out.unsupported_ops.push_back(head.atom);
    } else {
        // collect list-child arguments
        std::vector<const Sexp*> args;
        for (std::size_t i = 2; i < n.list.size(); ++i)
            if (!n.list[i].is_atom) args.push_back(&n.list[i]);

        if (op_needs_field(*op)) {
            if (n.list.size() < 3 || !n.list[2].is_atom) {
                out.structural = ProfileStatus::Malformed;
                out.detail = "op '" + head.atom + "' is missing its atom field";
                return;
            }
        }
        if (static_cast<int>(args.size()) < op_min_args(*op)) {
            out.structural = ProfileStatus::Malformed;
            out.detail = "op '" + head.atom + "' has too few arguments";
            return;
        }
        for (const Sexp* a : args) classify_sem(*a, out);
    }
    // For an unknown op we still descend into any list children so nested
    // unknown tags are reported too, even though the whole form is rejected.
    if (!op) {
        for (std::size_t i = 2; i < n.list.size(); ++i)
            if (!n.list[i].is_atom) classify_sem(n.list[i], out);
    }
}

struct SemBuild {
    ProfileStatus status = ProfileStatus::Malformed;
    std::vector<std::string> rejected; // unsupported op tags
    std::string reason;
    SemExpr expr;
};

// Validate + build a SemExpr from an already-parsed generic sexp tree.
inline SemBuild build_semexpr(const Sexp& sem_node) {
    SemBuild b;
    SemClass sc;
    classify_sem(sem_node, sc);
    if (sc.structural != ProfileStatus::Ok) {
        b.status = ProfileStatus::Malformed;
        b.reason = sc.detail;
        return b;
    }
    if (!sc.unsupported_ops.empty()) {
        b.status = ProfileStatus::Unsupported;
        b.rejected = std::move(sc.unsupported_ops);
        std::string r = "unknown/unsupported op tag(s): ";
        for (std::size_t i = 0; i < b.rejected.size(); ++i)
            r += (i ? "," : "") + b.rejected[i];
        b.reason = r;
        return b;
    }
    try {
        b.expr = sexp_to_expr(sexp_string(sem_node));
    } catch (const std::exception& ex) {
        b.status = ProfileStatus::Malformed;
        b.reason = std::string("canonical SemExpr parse failed: ") + ex.what();
        return b;
    }
    b.status = ProfileStatus::Ok;
    b.reason = "ok";
    return b;
}

inline bool tree_allowed(const SemExpr& e) {
    if (!capability_allowed(e.op)) return false;
    for (const auto& a : e.args)
        if (!tree_allowed(a)) return false;
    return true;
}

inline std::string join_reasons(const std::vector<std::string>& v,
                                std::string_view prefix) {
    std::string r(prefix);
    for (std::size_t i = 0; i < v.size(); ++i)
        r += (i ? "; " : "") + v[i];
    return r;
}

} // namespace detail

// --------------------------------------------------------------------------
// ingest: translate a supported CCAMR-style declaration sexp into a model.
// --------------------------------------------------------------------------
inline IngestResult ingest(std::string_view ccamr_sexp, const Budget& budget) {
    IngestResult res;

    detail::Sexp tree;
    try {
        tree = detail::SexpReader(ccamr_sexp, budget.max_depth).parse();
    } catch (const detail::sexp_depth_error& e) {
        res.status = ProfileStatus::BudgetExceeded;
        res.detail = std::string("ingest: ") + e.what();
        return res;
    } catch (const detail::sexp_syntax_error& e) {
        res.status = ProfileStatus::Malformed;
        res.detail = std::string("ingest malformed sexp: ") + e.what();
        return res;
    }

    if (detail::count_nodes(tree) > budget.max_nodes) {
        res.status = ProfileStatus::BudgetExceeded;
        res.detail = "ingest: declaration node count exceeds budget.max_nodes";
        return res;
    }

    if (tree.is_atom || tree.list.empty() || !tree.list[0].is_atom) {
        res.status = ProfileStatus::Malformed;
        res.detail = "ingest: top-level form must be a list with an atom head";
        return res;
    }
    if (tree.list[0].atom != "dynamo-profile") {
        res.status = ProfileStatus::Unsupported;
        res.rejected.push_back("top-level head '" + tree.list[0].atom +
                               "' (expected 'dynamo-profile')");
        res.detail = "unsupported CCAMR declaration form";
        return res;
    }

    std::string model_name;
    bool have_name = false;
    bool malformed = false;
    std::string malformed_detail;
    std::vector<std::string> rejected;      // exotic / unsupported constructs
    std::vector<OperationDecl> decls;

    auto set_malformed = [&](std::string d) {
        if (!malformed) { malformed = true; malformed_detail = std::move(d); }
    };

    for (std::size_t i = 1; i < tree.list.size(); ++i) {
        const detail::Sexp& clause = tree.list[i];
        if (clause.is_atom || clause.list.empty() || !clause.list[0].is_atom) {
            set_malformed("top-level clause is not a list with an atom head");
            continue;
        }
        const std::string& head = clause.list[0].atom;

        if (head == "name") {
            if (have_name || clause.list.size() != 2 || !clause.list[1].is_atom) {
                set_malformed("duplicate or malformed (name ...) clause");
                continue;
            }
            model_name = clause.list[1].atom;
            have_name = true;
            continue;
        }

        if (head == "representation") {
            // profile-level representation hint: ignored (additive, harmless)
            continue;
        }

        if (head != "operation") {
            rejected.push_back("clause '" + head + "'");
            continue;
        }

        // ----- operation clause -----
        if (clause.list.size() < 2 || !clause.list[1].is_atom) {
            set_malformed("(operation ...) requires a name atom");
            continue;
        }
        const std::string op_name = clause.list[1].atom;
        if (op_name.empty()) {
            set_malformed("operation name is empty");
            continue;
        }

        OperationDecl decl;
        decl.name = op_name;
        bool have_semantics = false;
        bool seen_operands = false, seen_results = false;
        bool seen_traits = false, seen_effects = false, seen_repr = false;

        for (std::size_t j = 2; j < clause.list.size(); ++j) {
            const detail::Sexp& sub = clause.list[j];
            if (sub.is_atom || sub.list.empty() || !sub.list[0].is_atom) {
                set_malformed("operation '" + op_name +
                              "' has a malformed sub-clause");
                continue;
            }
            const std::string& sh = sub.list[0].atom;

            auto parse_operands = [&](std::vector<Operand>& dest) {
                for (std::size_t k = 1; k < sub.list.size(); ++k) {
                    const detail::Sexp& o = sub.list[k];
                    if (o.is_atom || o.list.size() != 2 ||
                        !o.list[0].is_atom || !o.list[1].is_atom) {
                        set_malformed("operation '" + op_name +
                                      "' has a malformed operand (name type)");
                        continue;
                    }
                    try {
                        dest.push_back(Operand{o.list[0].atom,
                                               type_from_string(o.list[1].atom)});
                    } catch (const std::exception&) {
                        set_malformed("operation '" + op_name +
                                      "' has an unknown type string '" +
                                      o.list[1].atom + "'");
                    }
                }
            };

            if (sh == "operands") {
                if (seen_operands) { set_malformed("duplicate (operands)"); continue; }
                seen_operands = true;
                parse_operands(decl.operands);
            } else if (sh == "results") {
                if (seen_results) { set_malformed("duplicate (results)"); continue; }
                seen_results = true;
                parse_operands(decl.results);
            } else if (sh == "traits") {
                if (seen_traits) { set_malformed("duplicate (traits)"); continue; }
                seen_traits = true;
                for (std::size_t k = 1; k < sub.list.size(); ++k) {
                    const detail::Sexp& t = sub.list[k];
                    if (!t.is_atom) { set_malformed("trait is not an atom"); continue; }
                    auto tr = trait_from_name(t.atom);
                    if (!tr) rejected.push_back("operation '" + op_name +
                                                "' trait '" + t.atom + "'");
                    else decl.traits.push_back(*tr);
                }
            } else if (sh == "effects") {
                if (seen_effects) { set_malformed("duplicate (effects)"); continue; }
                seen_effects = true;
                for (std::size_t k = 1; k < sub.list.size(); ++k) {
                    const detail::Sexp& e = sub.list[k];
                    if (!e.is_atom) { set_malformed("effect is not an atom"); continue; }
                    auto ef = effect_from_name(e.atom);
                    if (!ef) rejected.push_back("operation '" + op_name +
                                                "' effect '" + e.atom + "'");
                    else decl.effects.add(*ef);
                }
            } else if (sh == "representation") {
                if (seen_repr) { set_malformed("duplicate (representation)"); continue; }
                seen_repr = true;
                if (sub.list.size() != 2 || !sub.list[1].is_atom) {
                    set_malformed("(representation) requires one atom");
                } else {
                    decl.representation = sub.list[1].atom;
                }
            } else if (sh == "semantics") {
                if (have_semantics) { set_malformed("duplicate (semantics)"); continue; }
                have_semantics = true;
                if (sub.list.size() != 2 || sub.list[1].is_atom) {
                    set_malformed("(semantics) requires exactly one sexp node");
                    continue;
                }
                detail::SemBuild b = detail::build_semexpr(sub.list[1]);
                if (b.status == ProfileStatus::Malformed) {
                    set_malformed("operation '" + op_name + "' semantics: " +
                                  b.reason);
                } else if (b.status == ProfileStatus::Unsupported) {
                    for (const auto& r : b.rejected)
                        rejected.push_back("operation '" + op_name +
                                           "' semantics op '" + r + "'");
                } else {
                    decl.semantics = std::move(b.expr);
                }
            } else {
                rejected.push_back("operation '" + op_name + "' clause '" +
                                   sh + "'");
            }
        }

        if (!have_semantics)
            set_malformed("operation '" + op_name + "' is missing (semantics ...)");
        decls.push_back(std::move(decl));
    }

    if (!have_name)
        set_malformed("profile is missing (name ...)");
    if (model_name.empty())
        set_malformed("profile name is empty");

    if (malformed) {
        res.status = ProfileStatus::Malformed;
        res.detail = malformed_detail;
        return res;
    }
    if (!rejected.empty()) {
        res.status = ProfileStatus::Unsupported;
        res.rejected = std::move(rejected);
        res.detail = detail::join_reasons(res.rejected,
                                          "unsupported/exotic construct(s): ");
        return res;
    }

    // Build the canonical model; duplicate names are a malformed declaration.
    SemanticModel model(model_name);
    for (auto& d : decls) {
        if (!model.add_operation(std::move(d))) {
            res.status = ProfileStatus::Malformed;
            res.detail = "duplicate operation name in profile";
            return res;
        }
    }
    res.status = ProfileStatus::Ok;
    res.model = std::move(model);
    res.detail = "ok: ingested " + std::to_string(res.model.size()) +
                 " operation(s)";
    return res;
}

// --------------------------------------------------------------------------
// eval_callback: capability-gated, budgeted, immutable evaluation.
// --------------------------------------------------------------------------
inline CallbackResult eval_callback(std::string_view expr_sexp,
                                   const std::map<std::string, Value>& inputs,
                                   const Budget& budget) {
    CallbackResult res;

    detail::Sexp tree;
    try {
        tree = detail::SexpReader(expr_sexp, budget.max_depth).parse();
    } catch (const detail::sexp_depth_error& e) {
        res.status = ProfileStatus::BudgetExceeded;
        res.reason = std::string("parse: ") + e.what();
        return res;
    } catch (const detail::sexp_syntax_error& e) {
        res.status = ProfileStatus::Malformed;
        res.reason = std::string("malformed sexp: ") + e.what();
        return res;
    }

    if (detail::count_nodes(tree) > budget.max_nodes) {
        res.status = ProfileStatus::BudgetExceeded;
        res.reason = "expression node count exceeds budget.max_nodes";
        return res;
    }

    detail::SemBuild b = detail::build_semexpr(tree);
    if (b.status == ProfileStatus::Malformed) {
        res.status = ProfileStatus::Malformed;
        res.reason = b.reason;
        return res;
    }
    if (b.status == ProfileStatus::Unsupported) {
        res.status = ProfileStatus::Unsupported;
        res.reason = b.reason;
        return res;
    }

    // Capability whitelist over the WHOLE tree.
    if (!detail::tree_allowed(b.expr)) {
        res.status = ProfileStatus::CapabilityDenied;
        res.reason = "expression contains an op outside the pure capability whitelist";
        return res;
    }

    // Evaluate on a COPY of inputs: the caller's map is const and is never
    // mutated (immutability). Arithmetic is the canonical modular, UB-free eval.
    std::map<std::string, Value> env = inputs;
    MachineState st;
    st.max_steps = budget.max_steps;
    st.max_call_depth = budget.max_depth; // Call is whitelist-denied anyway

    EvalResult r;
    try {
        r = eval(b.expr, env, st, nullptr, 0);
    } catch (const std::exception& ex) {
        res.status = ProfileStatus::Malformed;
        res.reason = std::string("evaluation error: ") + ex.what();
        return res;
    }

    // Step/depth budget exhaustion: conservative, NO partial value.
    if (st.budget_exhausted) {
        res.status = ProfileStatus::BudgetExceeded;
        res.value = EvalResult{}; // defined=false, no partial value
        res.reason = "step budget exhausted";
        return res;
    }

    res.status = ProfileStatus::Ok;
    res.value = r;
    if (st.trapped)
        res.reason = "trapped: " + st.trap_reason + " (conservative undefined value)";
    else if (!r.defined)
        res.reason = "undefined result (conservative; no fabricated value)";
    else
        res.reason = "ok";
    return res;
}

// ===========================================================================
// ADDITIVE EXTENSION (W3 fix round, 2026-12-03).
//
// Fixes FINAL_REPORT section 7 (A02): ingest previously accepted ONLY a fixed
// immutable CCAMR S-expression projection. This adds ingestion of the CANONICAL
// PUBLIC declaration form `dynamo.semantic-model/v1` (the `.sem.json` files) as
// an ALTERNATIVE immutable input. `ingest`, `eval_callback` and
// `capability_allowed` are UNCHANGED. eval_callback capability restrictions
// CONTINUE to apply to any callback execution; ingest_semantic_model does NOT
// execute callbacks (it only parses + structurally validates a declaration).
// Unknown `representation` tags are DATA (allowed). No raw Lua is parsed; no
// host capability, native hook or Pebble adapter is invoked.
// ===========================================================================

namespace detail {

// Depth-bounded SemExpr node count (deterministic; guards recursion). A depth
// overflow reports depth_cap+1 so the caller conservatively hits the budget.
inline std::size_t w3_sem_node_count(const SemExpr& e, std::size_t depth_cap,
                                     std::size_t depth = 0) {
    if (depth > depth_cap) return depth_cap + 1;
    std::size_t n = 1;
    for (const auto& a : e.args)
        n += w3_sem_node_count(a, depth_cap, depth + 1);
    return n;
}

} // namespace detail

// Ingest the CANONICAL public `.sem.json` declaration form as an ALTERNATIVE
// immutable input to the fixed CCAMR S-expression projection of `ingest`.
inline IngestResult ingest_semantic_model(std::string_view sem_json,
                                          const Budget& budget) {
    IngestResult res; // default status = Malformed

    // (1) Budget: bound BOTH the raw declaration string length and the total
    //     SemExpr node count by Budget.max_nodes (a tiny budget => BudgetExceeded).
    if (sem_json.size() > budget.max_nodes) {
        res.status = ProfileStatus::BudgetExceeded;
        res.detail = "ingest_semantic_model: declaration string length exceeds "
                     "budget.max_nodes";
        return res;
    }

    // (2) Parse via the CANONICAL public declaration form. from_json checks the
    //     protocol tag and throws on malformed JSON / wrong protocol / bad
    //     version. Any throw => Malformed (never a fabricated/partial model).
    SemanticModel model;
    try {
        model = SemanticModel::from_json(sem_json);
    } catch (const std::exception& ex) {
        res.status = ProfileStatus::Malformed;
        res.detail = std::string("ingest_semantic_model: malformed JSON / wrong "
                                 "protocol / bad version: ") + ex.what();
        return res;
    }

    // (3) Node-count budget over ALL operation semantics (conservative).
    std::size_t nodes = 0;
    for (const auto& op : model.operations()) {
        nodes += detail::w3_sem_node_count(op.semantics, budget.max_depth);
        if (nodes > budget.max_nodes) {
            res.status = ProfileStatus::BudgetExceeded;
            res.detail = "ingest_semantic_model: SemExpr node count exceeds "
                         "budget.max_nodes";
            return res;
        }
    }

    // (4) STRUCTURAL validation via the self-contained SemanticModel::validate()
    //     (no link dependency on a01 or any adapter). Unknown `representation`
    //     tags are data and are ALLOWED (validate() never rejects them).
    ValidationReport vr = model.validate();
    if (!vr.ok()) {
        res.status = ProfileStatus::Malformed;
        res.detail = "ingest_semantic_model: canonical structural validation "
                     "failed: " + vr.to_string();
        return res;
    }

    // (5) Ok with the populated model. Deterministic: from_json/to_json are
    //     deterministic, so two calls on identical input yield identical
    //     to_json()/canonical_hash(). No callbacks are executed here.
    res.status = ProfileStatus::Ok;
    res.model = std::move(model);
    res.detail = "ok: ingested canonical .sem.json declaration with " +
                 std::to_string(res.model.size()) + " operation(s); "
                 "no callbacks executed; unknown representation tags kept as data";
    return res;
}

} // namespace dynamo::sem::a02
#endif // DYNAMO_A02_CCAMR_PROFILE_HPP
