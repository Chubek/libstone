#ifndef DYNAMO_CERTIFICATE_HPP
#define DYNAMO_CERTIFICATE_HPP

// ===========================================================================
// Dynamo v2 replayable certificate architecture  (dynamo.certificate/v2)
//
// The frozen `dynamo::sem::Certificate` (semantic.hpp §13) is a METADATA
// record: `evidence = stable_id(source|target|verdict|subject|rules)` and
// `independently_checkable()` merely recomputes that same hash from the same
// fields.  A producer can therefore set `verdict = proved`, recompute the
// hash, and the record becomes "independently checkable".  That is a
// self-hash, never a proof.  semantic.hpp is frozen for this round and stays
// as-is (honestly documented as metadata); nothing here consumes it as proof.
//
// This header separates five layers that v1 conflates:
//
//   integrity           Integrity{content_hash, body_bytes}
//                       detects accidental corruption ONLY.
//   structural validity check_structure()
//                       protocol / kinds / canonical forms / rule registry /
//                       model version / integrity.  NEVER a proof.
//   provenance          Provenance{producer, tool_version, model_version,
//                       backend, trust, created} - a claim, not a proof.
//   declared verdict    DeclaredVerdict{recorded, backend, trusted}
//                       what a named backend reported - a claim, at best
//                       replayable, never proof-authoritative.
//   semantic replay     Evidence + replay()
//                       re-derives the outcome from the obligation and the
//                       evidence by executing the engine's own rules /
//                       complete finite-domain enumeration.  ONLY replay()
//                       can return ReplayStatus::Proved.
//
// Truth conditions (brief §3, docs/17 §10):
//   * a metadata hash, a self-reported verdict, `declared.trusted`, or a
//     matching content hash is NEVER proof;
//   * complete enumeration of a declared FINITE domain is a genuine universal
//     statement about exactly that domain and nothing wider;
//   * non-enumerable rule instances may be proved by checked modular
//     coefficients; unsupported instances need explicitly opted-in solver trust;
//   * solver timeout / unknown / unsupported / malformed input fails closed.
//
// Header-only, stdlib-only, depends only on the frozen semantic.hpp.
// ===========================================================================

#include <dynamo/semantic.hpp>
#include <dynamo/modular_replay.hpp>
#include <dynamo/proof_engine.hpp>

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dynamo {
namespace sem {
namespace cert {

// ---------------------------------------------------------------------------
// 0. Protocol identity
// ---------------------------------------------------------------------------
inline constexpr const char *kProtocol = "dynamo.certificate/v2";
inline constexpr const char *kModelProtocol = "dynamo.semantic-model/v1";
inline constexpr const char *kToolVersion = "dynamo 0.1+corrective/w05";

inline constexpr const char *kKindEquivalence = "equivalence";
inline constexpr const char *kKindRefinement = "refinement";
inline constexpr const char *kKindLowering = "lowering";
inline constexpr const char *kKindRewrite = "rewrite";
inline constexpr const char *kKindAnalysis = "analysis";

inline bool is_known_kind(std::string_view k) {
    return k == kKindEquivalence || k == kKindRefinement ||
           k == kKindLowering || k == kKindRewrite || k == kKindAnalysis;
}

enum class EvidenceKind {
    None,
    RewriteChain,   // directed applications of registry rules
    SmtScript,      // requires a host-bound SmtChecker to mean anything
    Counterexample, // a claimed witness; replay re-executes it
    Enumeration,    // complete enumeration of the declared finite domain
};

inline std::string_view evidence_kind_name(EvidenceKind k) {
    switch (k) {
    case EvidenceKind::None: return "none";
    case EvidenceKind::RewriteChain: return "rewrite-chain";
    case EvidenceKind::SmtScript: return "smt-script";
    case EvidenceKind::Counterexample: return "counterexample";
    case EvidenceKind::Enumeration: return "enumeration";
    }
    return "none";
}
inline std::optional<EvidenceKind> evidence_kind_from_name(std::string_view s) {
    if (s == "none") return EvidenceKind::None;
    if (s == "rewrite-chain") return EvidenceKind::RewriteChain;
    if (s == "smt-script") return EvidenceKind::SmtScript;
    if (s == "counterexample") return EvidenceKind::Counterexample;
    if (s == "enumeration") return EvidenceKind::Enumeration;
    return std::nullopt;
}

enum class ReplayStatus { Proved, Disproved, Unknown, Error };
inline std::string_view replay_status_name(ReplayStatus s) {
    switch (s) {
    case ReplayStatus::Proved: return "proved";
    case ReplayStatus::Disproved: return "disproved";
    case ReplayStatus::Unknown: return "unknown";
    case ReplayStatus::Error: return "error";
    }
    return "error";
}

// ---------------------------------------------------------------------------
// 1. Obligation — WHAT is claimed.  Its id() is a content hash of the whole
//    claim (kind, model version, both canonical forms, variables, assumptions,
//    detail), so a certificate bound to one obligation cannot authorize
//    another.
// ---------------------------------------------------------------------------
struct VarDecl {
    std::string name;
    unsigned width = 0;
};

struct Assumption {
    std::string id;   // "pure-total" | "closed-terms" (checked vocabulary)
    std::string note; // producer note; not trusted, hashed for identity
};

struct Obligation {
    std::string kind = kKindRewrite;
    std::string model_version = "1.0.0";
    std::string source_sexp; // canonical form of the LHS
    std::string target_sexp; // canonical form of the RHS
    std::vector<Assumption> assumptions;
    std::vector<VarDecl> variables;
    std::string detail;

    std::string canonical_body() const;
    EntityId id() const { return stable_id(canonical_body()); }
};

// ---------------------------------------------------------------------------
// 2. Provenance, declared verdict, evidence, integrity
// ---------------------------------------------------------------------------
struct Provenance {
    std::string producer;      // e.g. "rewrite_engine"
    std::string tool_version;  // e.g. kToolVersion
    std::string model_version; // must match the obligation / kModelVersion
    std::string backend;       // e.g. "canonicalization"
    std::string trust;         // producer claim; NEVER consulted
    std::string created;       // producer claim; hashed, not trusted
};

struct DeclaredVerdict {
    std::string recorded = "unknown"; // proved|disproved|unknown|error|...
    std::string backend;
    bool trusted = false; // producer assertion; still not a proof
};

struct ProofStep {
    std::string rule;
    std::string rule_version = "1";
    std::string from_sexp;
    std::string to_sexp;
};

struct Evidence {
    EvidenceKind kind = EvidenceKind::None;
    std::vector<ProofStep> steps;                                    // RewriteChain
    std::string smt_script;                                          // SmtScript
    std::vector<std::pair<std::string, std::uint64_t>> counterexample; // Counterexample
};

struct Integrity {
    std::uint64_t content_hash = 0; // stable_id(canonical_body())
    std::size_t body_bytes = 0;     // canonical_body().size()
};

// ---------------------------------------------------------------------------
// 3. Certificate
// ---------------------------------------------------------------------------
struct Certificate {
    std::string protocol = kProtocol;
    std::string kind = kKindRewrite;
    std::string subject;
    Obligation obligation;
    Provenance provenance;
    DeclaredVerdict declared;
    Evidence evidence;
    Integrity integrity;

    // Everything except `integrity` (identical bytes => identical hash).
    json::J body_json() const;
    std::string canonical_body() const;
    std::uint64_t compute_content_hash() const {
        return stable_id(canonical_body());
    }
    void seal() {
        integrity.content_hash = compute_content_hash();
        integrity.body_bytes = canonical_body().size();
    }
    bool integrity_ok() const {
        return integrity.content_hash == compute_content_hash() &&
               integrity.body_bytes == canonical_body().size();
    }
    std::string to_json() const;
    static Certificate from_json(std::string_view text); // STRICT: throws
};

// ---------------------------------------------------------------------------
// 4. Structural validity report
// ---------------------------------------------------------------------------
struct StructuralIssue {
    std::string code;
    std::string detail;
    bool fatal = true;
};

struct StructuralReport {
    std::vector<StructuralIssue> issues;
    bool ok() const {
        for (const auto &i : issues)
            if (i.fatal) return false;
        return true;
    }
    std::string to_string() const {
        if (issues.empty()) return "valid";
        std::string r;
        for (const auto &i : issues)
            r += (i.fatal ? "[fatal] " : "[warn] ") + i.code + ": " + i.detail + "\n";
        return r;
    }
    bool has(std::string_view code) const {
        for (const auto &i : issues)
            if (i.code == code) return true;
        return false;
    }
};

// ---------------------------------------------------------------------------
// 5. Strict JSON plumbing (reuses the deterministic writer in semantic.hpp)
// ---------------------------------------------------------------------------
namespace detail {

inline const json::J &field(const json::J &o, const std::string &key,
                            const std::string &ctx, json::J::K kind) {
    const json::J *found = nullptr;
    for (const auto &p : o.obj) {
        if (p.first != key) continue;
        if (found)
            throw std::runtime_error(ctx + ": duplicate key '" + key + "'");
        found = &p.second;
    }
    if (!found)
        throw std::runtime_error(ctx + ": missing required key '" + key + "'");
    if (found->k != kind)
        throw std::runtime_error(ctx + ": key '" + key + "' has the wrong JSON type");
    return *found;
}

inline std::string str_field(const json::J &o, const std::string &key,
                             const std::string &ctx) {
    return field(o, key, ctx, json::J::K::Str).s;
}
inline long long int_field(const json::J &o, const std::string &key,
                           const std::string &ctx) {
    return field(o, key, ctx, json::J::K::Int).i;
}
inline bool bool_field(const json::J &o, const std::string &key,
                       const std::string &ctx) {
    return field(o, key, ctx, json::J::K::Bool).b;
}
inline const json::J *obj_field(const json::J &o, const std::string &key,
                                const std::string &ctx) {
    return &field(o, key, ctx, json::J::K::Obj);
}
inline const json::J *arr_field(const json::J &o, const std::string &key,
                                const std::string &ctx) {
    return &field(o, key, ctx, json::J::K::Arr);
}

inline json::J obj() { return json::J::O(); }
inline json::J str(std::string v) { return json::J::S(std::move(v)); }
inline json::J num(long long v) { return json::J::I(v); }
inline json::J boolean(bool v) { return json::J::B(v); }

} // namespace detail

// ---------------------------------------------------------------------------
// 6. Canonical forms
// ---------------------------------------------------------------------------
namespace detail {

// Parse `text` and require it to already be in canonical form.  Comparing the
// re-emitted form is what makes whitespace/alias tricks impossible: the
// certificate's bytes are the identity that gets hashed.
inline bool canonical_sexp(const std::string &text, SemExpr &out,
                           std::string *why) {
    try {
        out = sexp_to_expr(text);
    } catch (const std::exception &e) {
        if (why) *why = std::string("unparseable: ") + e.what();
        return false;
    }
    const std::string again = expr_to_sexp(out);
    if (again != text) {
        if (why) *why = "not in canonical form (expected " + again + ")";
        return false;
    }
    return true;
}

inline json::J obligation_json(const Obligation &o) {
    json::J j = detail::obj();
    j.obj.emplace_back("kind", detail::str(o.kind));
    j.obj.emplace_back("model_version", detail::str(o.model_version));
    j.obj.emplace_back("source", detail::str(o.source_sexp));
    j.obj.emplace_back("target", detail::str(o.target_sexp));
    json::J vars = json::J::A();
    for (const auto &v : o.variables) {
        json::J e = detail::obj();
        e.obj.emplace_back("name", detail::str(v.name));
        e.obj.emplace_back("width", detail::num(static_cast<long long>(v.width)));
        vars.arr.push_back(std::move(e));
    }
    j.obj.emplace_back("variables", std::move(vars));
    json::J as = json::J::A();
    for (const auto &a : o.assumptions) {
        json::J e = detail::obj();
        e.obj.emplace_back("id", detail::str(a.id));
        e.obj.emplace_back("note", detail::str(a.note));
        as.arr.push_back(std::move(e));
    }
    j.obj.emplace_back("assumptions", std::move(as));
    j.obj.emplace_back("detail", detail::str(o.detail));
    return j;
}

inline Obligation obligation_from_json(const json::J &j, const std::string &ctx) {
    Obligation o;
    o.kind = detail::str_field(j, "kind", ctx);
    o.model_version = detail::str_field(j, "model_version", ctx);
    o.source_sexp = detail::str_field(j, "source", ctx);
    o.target_sexp = detail::str_field(j, "target", ctx);
    for (const auto &e : detail::arr_field(j, "variables", ctx)->arr) {
        if (e.k != json::J::K::Obj)
            throw std::runtime_error(ctx + ": variable entry is not an object");
        VarDecl v;
        v.name = detail::str_field(e, "name", ctx + ".variables[]");
        v.width = static_cast<unsigned>(
            detail::int_field(e, "width", ctx + ".variables[]"));
        o.variables.push_back(std::move(v));
    }
    for (const auto &e : detail::arr_field(j, "assumptions", ctx)->arr) {
        if (e.k != json::J::K::Obj)
            throw std::runtime_error(ctx + ": assumption entry is not an object");
        Assumption a;
        a.id = detail::str_field(e, "id", ctx + ".assumptions[]");
        a.note = detail::str_field(e, "note", ctx + ".assumptions[]");
        o.assumptions.push_back(std::move(a));
    }
    o.detail = detail::str_field(j, "detail", ctx);
    return o;
}

} // namespace detail

inline std::string Obligation::canonical_body() const {
    return json::write(detail::obligation_json(*this));
}

// One serializer for both the hashed body and the emitted document, so the
// integrity hash and the bytes a consumer parses can never diverge.
inline json::J Certificate::body_json() const {
    json::J j = detail::obj();
    j.obj.emplace_back("protocol", detail::str(protocol));
    j.obj.emplace_back("kind", detail::str(kind));
    j.obj.emplace_back("subject", detail::str(subject));
    j.obj.emplace_back("obligation", detail::obligation_json(obligation));

    json::J prov = detail::obj();
    prov.obj.emplace_back("producer", detail::str(provenance.producer));
    prov.obj.emplace_back("tool_version", detail::str(provenance.tool_version));
    prov.obj.emplace_back("model_version", detail::str(provenance.model_version));
    prov.obj.emplace_back("backend", detail::str(provenance.backend));
    prov.obj.emplace_back("trust", detail::str(provenance.trust));
    prov.obj.emplace_back("created", detail::str(provenance.created));
    j.obj.emplace_back("provenance", std::move(prov));

    json::J dec = detail::obj();
    dec.obj.emplace_back("recorded", detail::str(declared.recorded));
    dec.obj.emplace_back("backend", detail::str(declared.backend));
    dec.obj.emplace_back("trusted", detail::boolean(declared.trusted));
    j.obj.emplace_back("declared", std::move(dec));

    json::J ev = detail::obj();
    ev.obj.emplace_back("kind",
                        detail::str(std::string(evidence_kind_name(evidence.kind))));
    json::J st = json::J::A();
    for (const auto &s : evidence.steps) {
        json::J e = detail::obj();
        e.obj.emplace_back("rule", detail::str(s.rule));
        e.obj.emplace_back("version", detail::str(s.rule_version));
        e.obj.emplace_back("from", detail::str(s.from_sexp));
        e.obj.emplace_back("to", detail::str(s.to_sexp));
        st.arr.push_back(std::move(e));
    }
    ev.obj.emplace_back("steps", std::move(st));
    ev.obj.emplace_back("smt_script", detail::str(evidence.smt_script));
    json::J ce = json::J::A();
    for (const auto &p : evidence.counterexample) {
        json::J e = json::J::A();
        e.arr.push_back(detail::str(p.first));
        e.arr.push_back(detail::num(static_cast<long long>(p.second)));
        ce.arr.push_back(std::move(e));
    }
    ev.obj.emplace_back("counterexample", std::move(ce));
    j.obj.emplace_back("evidence", std::move(ev));
    return j;
}

inline std::string Certificate::canonical_body() const {
    return json::write(body_json());
}

inline std::string Certificate::to_json() const {
    json::J j = body_json();
    json::J integ = detail::obj();
    integ.obj.emplace_back(
        "content_hash", detail::num(static_cast<long long>(integrity.content_hash)));
    integ.obj.emplace_back(
        "body_bytes", detail::num(static_cast<long long>(integrity.body_bytes)));
    j.obj.emplace_back("integrity", std::move(integ));
    return json::write(j);
}

inline Certificate Certificate::from_json(std::string_view text) {
    json::J j;
    try {
        j = json::parse(text);
    } catch (const std::exception &e) {
        throw std::runtime_error(std::string("malformed certificate JSON: ") + e.what());
    }
    if (j.k != json::J::K::Obj)
        throw std::runtime_error("certificate JSON root is not an object");
    const std::string ctx = "$";
    Certificate c;
    c.protocol = detail::str_field(j, "protocol", ctx);
    c.kind = detail::str_field(j, "kind", ctx);
    c.subject = detail::str_field(j, "subject", ctx);
    c.obligation = detail::obligation_from_json(
        *detail::obj_field(j, "obligation", ctx), ctx + ".obligation");

    const json::J &prov = *detail::obj_field(j, "provenance", ctx);
    c.provenance.producer = detail::str_field(prov, "producer", ctx + ".provenance");
    c.provenance.tool_version =
        detail::str_field(prov, "tool_version", ctx + ".provenance");
    c.provenance.model_version =
        detail::str_field(prov, "model_version", ctx + ".provenance");
    c.provenance.backend = detail::str_field(prov, "backend", ctx + ".provenance");
    c.provenance.trust = detail::str_field(prov, "trust", ctx + ".provenance");
    c.provenance.created = detail::str_field(prov, "created", ctx + ".provenance");

    const json::J &dec = *detail::obj_field(j, "declared", ctx);
    c.declared.recorded = detail::str_field(dec, "recorded", ctx + ".declared");
    c.declared.backend = detail::str_field(dec, "backend", ctx + ".declared");
    c.declared.trusted = detail::bool_field(dec, "trusted", ctx + ".declared");

    const json::J &ev = *detail::obj_field(j, "evidence", ctx);
    const std::string ek = detail::str_field(ev, "kind", ctx + ".evidence");
    auto kind = evidence_kind_from_name(ek);
    if (!kind)
        throw std::runtime_error("unknown evidence kind '" + ek + "'");
    c.evidence.kind = *kind;
    for (const auto &e : detail::arr_field(ev, "steps", ctx + ".evidence")->arr) {
        if (e.k != json::J::K::Obj)
            throw std::runtime_error("evidence step is not an object");
        ProofStep s;
        s.rule = detail::str_field(e, "rule", ctx + ".evidence.steps[]");
        s.rule_version = detail::str_field(e, "version", ctx + ".evidence.steps[]");
        s.from_sexp = detail::str_field(e, "from", ctx + ".evidence.steps[]");
        s.to_sexp = detail::str_field(e, "to", ctx + ".evidence.steps[]");
        c.evidence.steps.push_back(std::move(s));
    }
    c.evidence.smt_script = detail::str_field(ev, "smt_script", ctx + ".evidence");
    for (const auto &e : detail::arr_field(ev, "counterexample", ctx + ".evidence")->arr) {
        if (e.k != json::J::K::Arr || e.arr.size() != 2 ||
            e.arr[0].k != json::J::K::Str || e.arr[1].k != json::J::K::Int)
            throw std::runtime_error("counterexample entry must be [name, value]");
        c.evidence.counterexample.emplace_back(
            e.arr[0].s, static_cast<std::uint64_t>(e.arr[1].i));
    }

    const json::J &integ = *detail::obj_field(j, "integrity", ctx);
    c.integrity.content_hash = static_cast<std::uint64_t>(
        detail::int_field(integ, "content_hash", ctx + ".integrity"));
    c.integrity.body_bytes = static_cast<std::size_t>(
        detail::int_field(integ, "body_bytes", ctx + ".integrity"));
    return c;
}

// ---------------------------------------------------------------------------
// 7. Pattern engine for directed rewrite rules
//
// Patterns use the canonical S-expression shape produced by expr_to_sexp():
//   (Add $w $x (Const $w 0))  =>  $x
// `$w` is a *width* metavariable, `$op` an *operator* metavariable, `$x` a
// *term* metavariable, and a literal integer is a constant.  Rewriting is
// purely syntactic substitution: the engine (not the certificate) decides
// what a rule produces, which is what makes tampered steps detectable.
// ---------------------------------------------------------------------------
struct Pattern {
    enum class NodeKind { Node, Meta };
    NodeKind node_kind = NodeKind::Node;
    std::string meta;            // Meta: name without '$'
    std::string op;              // Node: op name, or "$op" for an op meta
    std::string width;           // literal, or "$w"
    std::string imm;             // Const: literal, or "$k"
    std::string name;            // Var/StateRead/StateWrite/Call
    std::vector<Pattern> args;
};

class PatternParser {
public:
    explicit PatternParser(std::string_view text) : s_(text) {}
    Pattern parse() {
        Pattern p = term();
        skip_ws();
        if (pos_ != s_.size())
            throw std::runtime_error("trailing pattern content");
        return p;
    }

private:
    std::string_view s_;
    std::size_t pos_ = 0;

    void skip_ws() {
        while (pos_ < s_.size() &&
               std::isspace(static_cast<unsigned char>(s_[pos_]))) ++pos_;
    }
    char peek() { skip_ws(); return pos_ < s_.size() ? s_[pos_] : '\0'; }
    void expect(char c) {
        skip_ws();
        if (pos_ >= s_.size() || s_[pos_] != c)
            throw std::runtime_error(std::string("expected '") + c + "' in pattern");
        ++pos_;
    }
    std::string atom() {
        skip_ws();
        if (pos_ < s_.size() && s_[pos_] == '"') {
            ++pos_;
            std::string r;
            while (pos_ < s_.size() && s_[pos_] != '"') {
                char c = s_[pos_++];
                if (c == '\\' && pos_ < s_.size()) c = s_[pos_++];
                r += c;
            }
            if (pos_ < s_.size()) ++pos_;
            return r;
        }
        const std::size_t start = pos_;
        while (pos_ < s_.size() &&
               !std::isspace(static_cast<unsigned char>(s_[pos_])) &&
               s_[pos_] != '(' && s_[pos_] != ')') ++pos_;
        if (start == pos_) throw std::runtime_error("empty atom in pattern");
        return std::string(s_.substr(start, pos_ - start));
    }
    Pattern term() {
        if (peek() != '(') {
            const std::string a = atom();
            if (a.size() < 2 || a[0] != '$')
                throw std::runtime_error("expected '(' or metavariable, got '" + a + "'");
            Pattern p;
            p.node_kind = Pattern::NodeKind::Meta;
            p.meta = a.substr(1);
            return p;
        }
        expect('(');
        Pattern p;
        p.op = atom();
        p.width = atom();
        if (p.op == "Const") {
            p.imm = atom();
        } else if (p.op == "Var" || p.op == "StateRead") {
            p.name = atom();
        } else if (p.op == "StateWrite" || p.op == "Call") {
            p.name = atom();
            while (peek() != ')' && peek() != '\0') p.args.push_back(term());
        } else if (p.op == "Trap" || p.op == "Undef" || p.op == "Poison") {
            // no payload
        } else {
            while (peek() != ')' && peek() != '\0') p.args.push_back(term());
        }
        expect(')');
        return p;
    }
};

struct Bindings {
    std::map<std::string, unsigned> width;
    std::map<std::string, long long> imm;
    std::map<std::string, Op> op;
    std::map<std::string, SemExpr> term;
};

namespace detail {

inline bool bind_width(Bindings &b, const std::string &w, unsigned v) {
    if (!w.empty() && w[0] == '$') {
        const std::string n = w.substr(1);
        auto it = b.width.find(n);
        if (it != b.width.end()) return it->second == v;
        b.width.emplace(n, v);
        return true;
    }
    unsigned lit = 0;
    if (std::sscanf(w.c_str(), "%u", &lit) != 1) return false;
    return lit == v;
}

inline bool bind_imm(Bindings &b, const std::string &lit, long long v) {
    if (!lit.empty() && lit[0] == '$') {
        const std::string n = lit.substr(1);
        auto it = b.imm.find(n);
        if (it != b.imm.end()) return it->second == v;
        b.imm.emplace(n, v);
        return true;
    }
    long long want = 0;
    if (std::sscanf(lit.c_str(), "%lld", &want) != 1) return false;
    return want == v;
}

inline bool match_pattern(const Pattern &p, const SemExpr &e, Bindings &b) {
    if (p.node_kind == Pattern::NodeKind::Meta) {
        auto it = b.term.find(p.meta);
        if (it != b.term.end())
            return expr_to_sexp(it->second) == expr_to_sexp(e);
        b.term.emplace(p.meta, e);
        return true;
    }
    if (!p.op.empty() && p.op[0] == '$') {
        auto it = b.op.find(p.op.substr(1));
        if (it != b.op.end()) {
            if (it->second != e.op) return false;
        } else {
            b.op.emplace(p.op.substr(1), e.op);
        }
    } else if (p.op != op_name(e.op)) {
        return false;
    }
    if (!bind_width(b, p.width, e.width)) return false;
    if (p.op == "Const") return bind_imm(b, p.imm, e.imm);
    if (p.op == "Var" || p.op == "StateRead")
        return p.name == e.name;
    if (p.op == "StateWrite" || p.op == "Call")
        if (p.name != e.name) return false;
    if (p.op == "Trap" || p.op == "Undef" || p.op == "Poison")
        return e.args.empty();
    if (p.args.size() != e.args.size()) return false;
    for (std::size_t i = 0; i < p.args.size(); ++i)
        if (!match_pattern(p.args[i], e.args[i], b)) return false;
    return true;
}

inline unsigned resolve_width(const std::string &w, const Bindings &b) {
    if (!w.empty() && w[0] == '$') {
        auto it = b.width.find(w.substr(1));
        if (it == b.width.end())
            throw std::runtime_error("unbound width metavariable " + w);
        return it->second;
    }
    unsigned v = 0;
    if (std::sscanf(w.c_str(), "%u", &v) != 1)
        throw std::runtime_error("bad width literal '" + w + "'");
    return v;
}

inline long long resolve_imm(const std::string &lit, const Bindings &b) {
    if (!lit.empty() && lit[0] == '$') {
        auto it = b.imm.find(lit.substr(1));
        if (it == b.imm.end())
            throw std::runtime_error("unbound immediate metavariable " + lit);
        return it->second;
    }
    long long v = 0;
    std::sscanf(lit.c_str(), "%lld", &v);
    return v;
}

inline SemExpr instantiate_pattern(const Pattern &p, const Bindings &b) {
    if (p.node_kind == Pattern::NodeKind::Meta) {
        auto it = b.term.find(p.meta);
        if (it == b.term.end())
            throw std::runtime_error("unbound term metavariable $" + p.meta);
        return it->second;
    }
    SemExpr e;
    if (!p.op.empty() && p.op[0] == '$') {
        auto it = b.op.find(p.op.substr(1));
        if (it == b.op.end())
            throw std::runtime_error("unbound operator metavariable " + p.op);
        e.op = it->second;
    } else {
        auto op = op_from_name(p.op);
        if (!op) throw std::runtime_error("unknown op in pattern: " + p.op);
        e.op = *op;
    }
    e.width = resolve_width(p.width, b);
    if (e.op == Op::Const) e.imm = resolve_imm(p.imm, b);
    if (e.op == Op::Var || e.op == Op::StateRead || e.op == Op::StateWrite ||
        e.op == Op::Call)
        e.name = p.name;
    for (const auto &a : p.args) e.args.push_back(instantiate_pattern(a, b));
    return e;
}

// A subtree is *pure-total* when evaluating it cannot read/write memory,
// cannot trap, cannot diverge and cannot be undefined.  Division is allowed
// only with a non-zero constant divisor (so it cannot trap).  This is the
// documented domain of the evaluation-dropping rules (AndSelf, OrSelf,
// XorSelf, SubSelfZero) and of CommutativeSort's operand reordering.
inline bool is_pure_total(const SemExpr &e) {
    if (e.width == 0 || e.width > 64) return false;
    switch (e.op) {
    case Op::Const:
    case Op::Var:
        return e.args.empty();
    case Op::Add: case Op::Sub: case Op::Mul:
    case Op::And: case Op::Or: case Op::Xor:
    case Op::Shl: case Op::LShr: case Op::AShr:
    case Op::Eq: case Op::Ne: case Op::ULT: case Op::ULE:
    case Op::UGT: case Op::UGE: case Op::SLT: case Op::SLE:
    case Op::SGT: case Op::SGE:
        if (e.args.size() != 2) return false;
        break;
    case Op::Not: case Op::Neg:
    case Op::Zext: case Op::Sext: case Op::Trunc: case Op::Bitcast:
        if (e.args.size() != 1) return false;
        break;
    case Op::Select:
        if (e.args.size() != 3 || e.args[1].width != e.width ||
            e.args[2].width != e.width)
            return false;
        break;
    case Op::UDiv: case Op::URem: case Op::SDiv: case Op::SRem:
        if (e.args.size() != 2) return false;
        if (e.args[1].op != Op::Const ||
            !(static_cast<std::uint64_t>(e.args[1].imm) &
              mask_of(e.args[1].width) & mask_of(e.width)))
            return false;
        break;
    default:
        return false; // Load/Store/state/Seq/Parallel/Trap/Undef/Poison/
                      // Freeze/Call: not total, not pure
    }
    for (const auto &a : e.args)
        if (!is_pure_total(a)) return false;
    return true;
}

} // namespace detail

// ---------------------------------------------------------------------------
// 8. Sound-rule registry (documented domain; directed)
//
// Every rule is a mathematical identity of modular bit-vector arithmetic
// (`justification`).  Replay additionally re-derives each *use* by complete
// enumeration of the metavariable values at the width actually used, when
// that finite domain fits the budget; beyond the budget the result is
// left unknown unless checked modular replay succeeds or a host explicitly
// trusts a solver on an engine-generated query.
// ---------------------------------------------------------------------------
struct Rule {
    std::string id;
    unsigned version = 1;
    std::string lhs;
    std::string rhs;
    bool requires_pure_total = false;
    std::string justification;
    Pattern lhs_pat;
    Pattern rhs_pat;

    std::string identity() const {
        return id + "@" + std::to_string(version) + ": " + lhs + " => " + rhs;
    }
    EntityId hash() const { return stable_id(identity()); }
};

inline const std::vector<Rule> &rule_registry() {
    static const std::vector<Rule> table = [] {
        auto make = [](std::string id, std::string lhs, std::string rhs,
                       bool pure_total, std::string just) {
            Rule r;
            r.id = std::move(id);
            r.lhs = std::move(lhs);
            r.rhs = std::move(rhs);
            r.requires_pure_total = pure_total;
            r.justification = std::move(just);
            r.lhs_pat = PatternParser(r.lhs).parse();
            r.rhs_pat = PatternParser(r.rhs).parse();
            return r;
        };
        std::vector<Rule> v;
        v.push_back(make("NegToSub", "(Neg $w $x)",
                         "(Sub $w (Const $w 0) $x)", false,
                         "two's complement: ~x + 1 == 0 - x (mod 2^w)"));
        v.push_back(make("NotNotElim", "(Not $w (Not $w $x))", "$x", false,
                         "involution: ~~x == x (mod 2^w)"));
        v.push_back(make("NegNegElim", "(Neg $w (Neg $w $x))", "$x", false,
                         "involution: -(-x) == x (mod 2^w)"));
        v.push_back(make("AddZeroR", "(Add $w $x (Const $w 0))", "$x", false,
                         "additive identity: x + 0 == x (mod 2^w)"));
        v.push_back(make("AddZeroL", "(Add $w (Const $w 0) $x)", "$x", false,
                         "additive identity: 0 + x == x (mod 2^w)"));
        v.push_back(make("MulOneR", "(Mul $w $x (Const $w 1))", "$x", false,
                         "multiplicative identity: x * 1 == x (mod 2^w)"));
        v.push_back(make("AndSelf", "(And $w $x $x)", "$x", true,
                         "idempotence: x & x == x (drops one evaluation)"));
        v.push_back(make("OrSelf", "(Or $w $x $x)", "$x", true,
                         "idempotence: x | x == x (drops one evaluation)"));
        v.push_back(make("XorSelf", "(Xor $w $x $x)", "(Const $w 0)", true,
                         "x ^ x == 0 (drops one evaluation)"));
        v.push_back(make("SubSelfZero", "(Sub $w $x $x)", "(Const $w 0)", true,
                         "x - x == 0 (mod 2^w); drops one evaluation"));
        v.push_back(make("CommutativeSort", "($op $w $a $b)", "($op $w $b $a)",
                         true,
                         "commutativity of Add/Mul/And/Or/Xor; reorders two "
                         "pure-total evaluations into canonical order"));
        v.push_back(make("Reflexivity", "$x", "$x", false,
                         "reflexivity of the canonical form"));
        v.push_back(make("FactorCommonLeft",
                         "(Add $w (Mul $w $a $a) (Mul $w $a $b))",
                         "(Mul $w $a (Add $w $a $b))", true,
                         "distributivity modulo 2^w; drops a repeated evaluation"));
        return v;
    }();
    return table;
}

inline const Rule *find_rule(std::string_view id, unsigned version) {
    for (const auto &r : rule_registry())
        if (r.id == id && r.version == version) return &r;
    return nullptr;
}
inline const Rule *find_rule(std::string_view id) {
    for (const auto &r : rule_registry())
        if (r.id == id) return &r;
    return nullptr;
}

inline const std::vector<Rule> &rules() { return rule_registry(); }

inline std::string rule_catalogue() {
    std::string r;
    for (const auto &rule : rule_registry()) {
        r += rule.identity();
        if (rule.requires_pure_total) r += "   [requires pure-total]";
        r += "\n    justification: " + rule.justification + "\n";
    }
    return r;
}

namespace detail {

inline unsigned parse_rule_version(std::string_view text) {
    unsigned version = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), version);
    return error == std::errc{} && end == text.data() + text.size() ? version : 0;
}

// Premises that are part of a rule's documented domain, evaluated against the
// values the engine matched (never against producer claims).
inline bool rule_premise(const Rule &r, const Bindings &b, std::string *why) {
    auto wit = b.width.find("w");
    if (wit != b.width.end()) {
        for (const auto &kv : b.term) {
            if (kv.second.width != wit->second) {
                if (why)
                    *why = "width of $" + kv.first + " (" +
                           std::to_string(kv.second.width) +
                           ") differs from the rule width (" +
                           std::to_string(wit->second) + ")";
                return false;
            }
        }
    }
    if (r.id == "CommutativeSort") {
        auto oit = b.op.find("op");
        if (oit == b.op.end()) {
            if (why) *why = "missing operator binding";
            return false;
        }
        const Op o = oit->second;
        if (!(o == Op::Add || o == Op::Mul || o == Op::And || o == Op::Or ||
              o == Op::Xor)) {
            if (why) *why = "operator is not commutative";
            return false;
        }
        auto a = b.term.find("a");
        auto c = b.term.find("b");
        if (a == b.term.end() || c == b.term.end()) {
            if (why) *why = "missing operand binding";
            return false;
        }
        if (!(expr_to_sexp(a->second) > expr_to_sexp(c->second))) {
            if (why) *why = "operands are not in canonical order";
            return false;
        }
    }
    return true;
}

struct RuleSoundness {
    bool checked = false;
    bool sound = false;
    unsigned long long domain = 0;
    std::string detail;
};

// Re-derive `lhs == rhs` for the *given* metavariable widths by complete
// enumeration (every value of every metavariable, not a sample).  Domain
// product is bounded by `max_assignments`; a width >= 32 or an overflowing
// product is reported as not checked.
inline RuleSoundness check_rule_soundness(const Rule &r, const Bindings &matched,
                                          std::size_t max_assignments) {
    RuleSoundness out;
    // Structural side conditions that make a *value* identity applicable to
    // arbitrary subtrees:
    //   * a rule that does NOT require pure-total must contain every
    //     metavariable exactly as often on both sides (no evaluation is
    //     dropped or duplicated);
    //   * a rule that requires pure-total may only drop metavariable
    //     occurrences, never invent new ones (the caller checks that the
    //     matched subtrees really are pure-total, so dropping is sound).
    {
        auto counts = [](const Pattern &p, std::map<std::string, int> &c) {
            std::function<void(const Pattern &)> walk = [&](const Pattern &n) {
                if (n.node_kind == Pattern::NodeKind::Meta) {
                    ++c[n.meta];
                    return;
                }
                for (const auto &a : n.args) walk(a);
            };
            walk(p);
        };
        std::map<std::string, int> lhs_c, rhs_c;
        counts(r.lhs_pat, lhs_c);
        counts(r.rhs_pat, rhs_c);
        for (const auto &kv : rhs_c) {
            auto it = lhs_c.find(kv.first);
            const int have = (it == lhs_c.end()) ? 0 : it->second;
            const bool ok = r.requires_pure_total ? (kv.second <= have)
                                                 : (kv.second == have);
            if (!ok) {
                out.checked = true;
                out.sound = false;
                out.detail = "structural side condition violated: metavariable $" +
                             kv.first + " occurs " + std::to_string(kv.second) +
                             "x on the right and " + std::to_string(have) +
                             "x on the left";
                return out;
            }
        }
        if (!r.requires_pure_total) {
            for (const auto &kv : lhs_c) {
                auto it = rhs_c.find(kv.first);
                const int have = (it == rhs_c.end()) ? 0 : it->second;
                if (have != kv.second) {
                    out.checked = true;
                    out.sound = false;
                    out.detail =
                        "structural side condition violated: metavariable $" +
                        kv.first + " occurs " + std::to_string(kv.second) +
                        "x on the left and " + std::to_string(have) +
                        "x on the right (dropping an evaluation requires "
                        "pure-total)";
                    return out;
                }
            }
        }
    }
    std::vector<std::string> metas;
    std::vector<unsigned> widths;
    std::vector<unsigned> radix;
    std::function<void(const Pattern &)> walk = [&](const Pattern &p) {
        if (p.node_kind == Pattern::NodeKind::Meta) {
            if (std::find(metas.begin(), metas.end(), p.meta) == metas.end()) {
                auto it = matched.term.find(p.meta);
                if (it == matched.term.end()) return;
                metas.push_back(p.meta);
                widths.push_back(it->second.width);
            }
            return;
        }
        for (const auto &a : p.args) walk(a);
    };
    walk(r.lhs_pat);
    unsigned long long product = 1;
    if (max_assignments == 0) {
        out.detail = "zero assignment budget";
        return out;
    }
    for (unsigned w : widths) {
        if (w == 0 || w >= 32) {
            out.detail = "metavariable width " + std::to_string(w) +
                         " is outside the enumerable domain";
            return out;
        }
        const unsigned long long radix_n = 1ULL << w;
        if (product > max_assignments / radix_n) {
            out.detail = "domain 2^(" + std::to_string(w) +
                         "...) exceeds max_assignments";
            return out;
        }
        product *= radix_n;
        radix.push_back(static_cast<unsigned>(radix_n));
    }
    out.domain = product;
    out.checked = true;
    for (unsigned long long idx = 0; idx < product; ++idx) {
        Bindings b = matched;
        unsigned long long rest = idx;
        std::string witness;
        for (std::size_t i = 0; i < metas.size(); ++i) {
            const unsigned long long v = rest % radix[i];
            rest /= radix[i];
            b.term[metas[i]] = e_const(static_cast<long long>(v), widths[i]);
            witness += (i ? "," : "") + metas[i] + "=" + std::to_string(v);
        }
        SemExpr lhs = instantiate_pattern(r.lhs_pat, b);
        SemExpr rhs = instantiate_pattern(r.rhs_pat, b);
        MachineState s1, s2;
        EvalResult rl = eval(lhs, {}, s1, nullptr);
        EvalResult rr = eval(rhs, {}, s2, nullptr);
        const bool bad = s1.trapped || s2.trapped || s1.budget_exhausted ||
                         s2.budget_exhausted || !rl.defined || !rr.defined ||
                         rl.value.width != rr.value.width ||
                         rl.value.bits != rr.value.bits;
        if (bad) {
            out.sound = false;
            out.detail = "counterexample at " + witness + ": lhs=" +
                         expr_to_sexp(lhs) + " rhs=" + expr_to_sexp(rhs);
            return out;
        }
    }
    out.sound = true;
    out.detail = "exhaustive over " + std::to_string(product) + " assignment(s)";
    return out;
}

} // namespace detail

// ---------------------------------------------------------------------------
// 9. Structural validity (never a proof)
// ---------------------------------------------------------------------------
inline StructuralReport check_structure(const Certificate &c,
                                        bool require_provenance = true) {
    StructuralReport rep;
    auto issue = [&](std::string code, std::string detail, bool fatal = true) {
        rep.issues.push_back({std::move(code), std::move(detail), fatal});
    };

    if (c.protocol != kProtocol)
        issue("unknown_protocol", "protocol '" + c.protocol + "' is not " + kProtocol);
    if (!is_known_kind(c.kind))
        issue("unknown_kind", "unknown certificate kind '" + c.kind + "'");
    if (c.subject.empty()) issue("missing_subject", "subject is empty");
    if (c.obligation.kind != c.kind)
        issue("kind_mismatch", "certificate kind '" + c.kind +
                                   "' != obligation kind '" + c.obligation.kind + "'");

    // Model version binding: obligation, provenance and the frozen model must
    // all be on the same major.minor line.
    std::optional<Version> obl, prov;
    try {
        obl = Version::parse(c.obligation.model_version);
    } catch (const std::exception &) {
        issue("model_version_mismatch",
              "obligation model version '" + c.obligation.model_version + "' is not a version");
    }
    try {
        prov = Version::parse(c.provenance.model_version);
    } catch (const std::exception &) {
        issue("model_version_mismatch",
              "provenance model version '" + c.provenance.model_version + "' is not a version");
    }
    if (obl && !obl->compatible_with(kModelVersion))
        issue("model_version_mismatch",
              "obligation model " + obl->to_string() + " is incompatible with " +
                  kModelVersion.to_string());
    if (prov && !prov->compatible_with(kModelVersion))
        issue("model_version_mismatch",
              "provenance model " + prov->to_string() + " is incompatible with " +
                  kModelVersion.to_string());
    if (obl && prov && c.obligation.model_version != c.provenance.model_version)
        issue("model_version_mismatch",
              "provenance model " + c.provenance.model_version +
                  " != obligation model " + c.obligation.model_version);

    if (require_provenance) {
        if (c.provenance.producer.empty())
            issue("missing_provenance", "producer is empty");
        if (c.provenance.tool_version.empty())
            issue("missing_provenance", "tool_version is empty");
        if (c.provenance.model_version.empty())
            issue("missing_provenance", "model_version is empty");
    }

    SemExpr src, dst;
    std::string why;
    if (!detail::canonical_sexp(c.obligation.source_sexp, src, &why))
        issue(c.obligation.source_sexp.empty() ? "malformed_sexp" : "non_canonical_sexp",
              "obligation source: " + why);
    if (!detail::canonical_sexp(c.obligation.target_sexp, dst, &why))
        issue(c.obligation.target_sexp.empty() ? "malformed_sexp" : "non_canonical_sexp",
              "obligation target: " + why);

    std::set<std::string> var_names;
    for (const auto &v : c.obligation.variables) {
        if (v.name.empty())
            issue("structural_invalid", "empty variable name");
        if (v.width == 0 || v.width > 64)
            issue("structural_invalid",
                  "variable '" + v.name + "' width " + std::to_string(v.width) +
                      " is outside [1,64]");
        if (!var_names.insert(v.name).second)
            issue("structural_invalid", "duplicate variable '" + v.name + "'");
    }
    std::set<std::string> assumption_ids;
    for (const auto &a : c.obligation.assumptions) {
        if (a.id.empty())
            issue("structural_invalid", "empty assumption id");
        if (a.id != "pure-total" && a.id != "closed-terms")
            issue("assumption_violated",
                  "assumption '" + a.id + "' is not in the checked vocabulary");
        if (!assumption_ids.insert(a.id).second)
            issue("structural_invalid", "duplicate assumption '" + a.id + "'");
    }

    if (!verdict_from_string(c.declared.recorded))
        issue("unknown_declared_verdict",
              "declared verdict '" + c.declared.recorded + "' is not a verdict token");

    switch (c.evidence.kind) {
    case EvidenceKind::None:
        issue("no_evidence", "evidence kind is 'none'; there is nothing to replay");
        break;
    case EvidenceKind::RewriteChain:
        if (c.evidence.steps.empty())
            issue("no_evidence", "rewrite-chain evidence has no steps");
        break;
    case EvidenceKind::SmtScript:
        if (c.evidence.smt_script.empty())
            issue("no_evidence", "smt-script evidence has an empty script");
        break;
    case EvidenceKind::Counterexample:
        if (c.evidence.counterexample.empty())
            issue("no_evidence", "counterexample evidence has no witness");
        break;
    case EvidenceKind::Enumeration:
        break;
    }

    for (std::size_t i = 0; i < c.evidence.steps.size(); ++i) {
        const ProofStep &s = c.evidence.steps[i];
        const std::string where = "step " + std::to_string(i + 1) + " ";
        if (s.rule.empty())
            issue("unknown_rule", where + "has an empty rule id");
        const unsigned version = detail::parse_rule_version(s.rule_version);
        if (version == 0)
            issue("rule_version_mismatch",
                  where + "has unparseable rule version '" + s.rule_version + "'");
        else if (!s.rule.empty() && !find_rule(s.rule, version))
            issue("unsupported_rule", where + "names rule '" + s.rule + "@" +
                                          s.rule_version + "' which is not in the registry");
        SemExpr tmp;
        if (!detail::canonical_sexp(s.from_sexp, tmp, &why))
            issue("non_canonical_sexp", where + "from: " + why);
        if (!detail::canonical_sexp(s.to_sexp, tmp, &why))
            issue("non_canonical_sexp", where + "to: " + why);
    }

    if (!c.integrity_ok())
        issue("integrity_mismatch",
              "content hash / body size does not match the canonical body");

    return rep;
}

// ---------------------------------------------------------------------------
// 10. Replay
// ---------------------------------------------------------------------------
struct SmtChecker {
    virtual ~SmtChecker() = default;
    // Returns the backend's raw reply ("unsat", "sat", "unknown", ...).
    virtual std::string check(std::string_view script) const = 0;
};

struct ReplayOptions {
    bool require_provenance = true;
    std::optional<Version> expected_model_version = kModelVersion;
    const SmtChecker *smt_checker = nullptr;
    std::size_t max_steps = 1024;
    // Upper bound on the number of assignments of a *complete* finite-domain
    // enumeration (obligation replay and per-use rule soundness).
    std::size_t max_assignments = 1u << 16;
    // Require independently checked reasoning, even when solver trust is
    // enabled. Unchecked documented identities are always rejected.
    bool require_machine_checked_rules = false;
    // Opt in to trusting the host-bound solver and the A06 SMT encoder. The
    // checker must execute the exact engine-generated script, not a producer
    // script. An unsat response is trusted, not a checked proof certificate.
    bool trust_smt_checker_for_rules = false;
    // Replay-wide budget shared by the coefficient proofs of all rule uses.
    unsigned max_polynomial_work = modular::kMaxPolynomialWork;
};

struct ReplayResult {
    ReplayStatus status = ReplayStatus::Error;
    std::string code = "structural_invalid";
    std::string detail;
    std::vector<std::string> trace;
    StructuralReport structure;
    bool declared_agrees = false; // diagnostics only, never consulted
    bool machine_checked = false; // independently re-derived
    std::string soundness;        // "exhaustive" | "modular-polynomial-v1" | "trusted-smt" | ""
    bool proof() const { return status == ReplayStatus::Proved; }
    bool refutation() const { return status == ReplayStatus::Disproved; }
    bool accepted() const { return proof() || refutation(); }
};

namespace detail {

inline bool has_assumption(const Obligation &o, std::string_view id) {
    for (const auto &a : o.assumptions)
        if (a.id == id) return true;
    return false;
}

inline bool is_proof_declared(const std::string &recorded) {
    auto v = verdict_from_string(recorded);
    return v && (*v == Verdict::Proved || *v == Verdict::Certified);
}

inline std::string join_witness(
    const std::vector<std::pair<std::string, std::uint64_t>> &w) {
    std::string r;
    for (const auto &p : w)
        r += (r.empty() ? "" : ",") + p.first + "=" + std::to_string(p.second);
    return r;
}

inline void collect_free_vars(const SemExpr &e, std::vector<VarDecl> &out) {
    if (e.op == Op::Var) {
        // Record EVERY occurrence, including repeats with a different width.
        // Deduplicating by name would let a wider later occurrence escape the
        // declared-domain width check (W11 defect D2).
        out.push_back(VarDecl{e.name, e.width});
        return;
    }
    for (const auto &a : e.args) collect_free_vars(a, out);
}

// The engine — never the certificate — decides what a rule produces.
inline bool find_first_application(const Rule &r, const SemExpr &e,
                                   std::vector<unsigned> &path, Bindings &b,
                                   std::string *why) {
    Bindings local;
    if (match_pattern(r.lhs_pat, e, local)) {
        std::string reason;
        if (rule_premise(r, local, &reason)) {
            if (!r.requires_pure_total || [&] {
                    for (const auto &kv : local.term)
                        if (!is_pure_total(kv.second)) return false;
                    return true;
                }()) {
                path.clear();
                b = local;
                return true;
            }
            if (why) *why = "a metavariable subtree is not pure-total";
        } else if (why) {
            *why = reason;
        }
    }
    for (unsigned i = 0; i < e.args.size(); ++i) {
        std::vector<unsigned> sub;
        if (find_first_application(r, e.args[i], sub, b, why)) {
            path.clear();
            path.push_back(i);
            path.insert(path.end(), sub.begin(), sub.end());
            return true;
        }
    }
    return false;
}

inline bool apply_rule_at(const Rule &r, const SemExpr &e,
                          const std::vector<unsigned> &path, SemExpr &out,
                          Bindings &b, std::string *why) {
    if (path.empty()) {
        Bindings local;
        if (!match_pattern(r.lhs_pat, e, local)) {
            if (why) *why = "rule pattern does not match at this position";
            return false;
        }
        if (!rule_premise(r, local, why)) return false;
        try {
            out = instantiate_pattern(r.rhs_pat, local);
        } catch (const std::exception &ex) {
            if (why) *why = ex.what();
            return false;
        }
        b = local;
        return true;
    }
    if (path[0] >= e.args.size()) {
        if (why) *why = "path index out of range";
        return false;
    }
    SemExpr copy = e;
    SemExpr child;
    const std::vector<unsigned> rest(path.begin() + 1, path.end());
    if (!apply_rule_at(r, e.args[path[0]], rest, child, b, why)) return false;
    copy.args[path[0]] = std::move(child);
    out = std::move(copy);
    return true;
}

// Locate a position at which `r` reproduces `want` on `e`.  The certificate
// does not get to say where the rule applies: the engine searches every
// position, re-applies the rule itself, and accepts only if its own rewrite of
// the whole term equals the claimed result.
inline const SemExpr &node_at(const SemExpr &e, const std::vector<unsigned> &path) {
    const SemExpr *cur = &e;
    for (unsigned i : path) cur = &cur->args.at(i);
    return *cur;
}

inline void collect_paths(const SemExpr &e, std::vector<unsigned> &prefix,
                          std::vector<std::vector<unsigned>> &out) {
    out.push_back(prefix);
    for (std::size_t i = 0; i < e.args.size(); ++i) {
        prefix.push_back(static_cast<unsigned>(i));
        collect_paths(e.args[i], prefix, out);
        prefix.pop_back();
    }
}

inline bool apply_rule_anywhere(const Rule &r, const SemExpr &e,
                                const std::string &want, SemExpr &out,
                                Bindings &b, std::string *why, bool &saw_match,
                                bool &saw_premise_failure) {
    std::vector<std::vector<unsigned>> paths;
    std::vector<unsigned> prefix;
    collect_paths(e, prefix, paths);
    for (const auto &path : paths) {
        Bindings local;
        std::string reason;
        if (!match_pattern(r.lhs_pat, node_at(e, path), local)) continue;
        saw_match = true;
        if (!rule_premise(r, local, &reason)) {
            saw_premise_failure = true;
            if (why) *why = reason;
            continue;
        }
        SemExpr cand;
        Bindings cb;
        if (!apply_rule_at(r, e, path, cand, cb, &reason)) continue;
        if (expr_to_sexp(cand) == want) {
            out = std::move(cand);
            b = cb;
            return true;
        }
    }
    return false;
}

inline ReplayResult finish(ReplayResult r, const Certificate &c, ReplayStatus s,
                           std::string code, std::string detail) {
    r.status = s;
    r.code = std::move(code);
    r.detail = std::move(detail);
    auto recorded = verdict_from_string(c.declared.recorded);
    bool agree = false;
    if (recorded) {
        switch (s) {
        case ReplayStatus::Proved:
            agree = (*recorded == Verdict::Proved || *recorded == Verdict::Certified);
            break;
        case ReplayStatus::Disproved:
            agree = (*recorded == Verdict::Disproved);
            break;
        case ReplayStatus::Unknown:
            agree = (*recorded == Verdict::Unknown ||
                     *recorded == Verdict::Conditional ||
                     *recorded == Verdict::TrustedAssumption);
            break;
        case ReplayStatus::Error:
            agree = (*recorded == Verdict::Error);
            break;
        }
    }
    r.declared_agrees = agree;
    return r;
}

} // namespace detail

// --- 10.1 Rewrite-chain replay --------------------------------------------
namespace detail {

inline ReplayResult replay_chain(const Certificate &c, const Obligation &ob,
                                 const ReplayOptions &opts, ReplayResult res) {
    const auto &steps = c.evidence.steps;
    if (steps.size() > opts.max_steps)
        return finish(res, c, ReplayStatus::Unknown, "steps_budget_exceeded",
                      std::to_string(steps.size()) + " steps > max_steps " +
                          std::to_string(opts.max_steps));

    SemExpr cur;
    std::string why;
    if (!canonical_sexp(ob.source_sexp, cur, &why))
        return finish(res, c, ReplayStatus::Error, "malformed_sexp",
                      "obligation source: " + why);
    SemExpr target;
    if (!canonical_sexp(ob.target_sexp, target, &why))
        return finish(res, c, ReplayStatus::Error, "malformed_sexp",
                      "obligation target: " + why);
    std::vector<VarDecl> occurrences;
    collect_free_vars(cur, occurrences);
    collect_free_vars(target, occurrences);
    if (has_assumption(ob, "closed-terms") && !occurrences.empty())
        return finish(res, c, ReplayStatus::Error, "assumption_violated",
                      "closed-terms requires endpoints without free variables");
    std::map<std::string, unsigned> declared;
    for (const auto &v : ob.variables) declared.emplace(v.name, v.width);
    for (const auto &v : occurrences) {
        const auto it = declared.find(v.name);
        if (it == declared.end() || it->second != v.width)
            return finish(res, c, ReplayStatus::Error, "structural_invalid",
                          "variable '" + v.name + "' is undeclared or differs in width");
    }

    // A rule that may drop or reorder evaluation needs the pure-total domain
    // declared explicitly on the obligation.
    bool needs_pure_total = false;
    for (const auto &s : steps) {
        const Rule *r = find_rule(s.rule, parse_rule_version(s.rule_version));
        if (r && r->requires_pure_total) needs_pure_total = true;
    }
    if (needs_pure_total && !has_assumption(ob, "pure-total"))
        return finish(res, c, ReplayStatus::Error, "assumption_missing",
                      "a rule that drops/reorders evaluation is used but the "
                      "obligation does not declare the 'pure-total' assumption");

    std::map<std::string, std::string> soundness_cache;
    bool used_trusted_smt = false;
    bool used_polynomial = false;
    unsigned polynomial_work = std::min(opts.max_polynomial_work, modular::kMaxPolynomialWork);

    for (std::size_t i = 0; i < steps.size(); ++i) {
        const ProofStep &s = steps[i];
        const std::string where = "step " + std::to_string(i + 1) + " (" + s.rule + ")";
        const unsigned version = parse_rule_version(s.rule_version);
        if (version == 0)
            return finish(res, c, ReplayStatus::Error, "rule_version_mismatch",
                          where + ": unparseable rule version '" + s.rule_version + "'");
        const Rule *r = find_rule(s.rule, version);
        if (!r)
            return finish(res, c, ReplayStatus::Error, "unsupported_rule",
                          where + ": rule is not in the engine registry");

        if (expr_to_sexp(cur) != s.from_sexp)
            return finish(res, c, ReplayStatus::Unknown, "chain_discontinuity",
                          where + ": declared 'from' is not the current term");

        Bindings b;
        std::string reason;
        bool saw_match = false, saw_premise_failure = false;
        SemExpr applied;
        if (!apply_rule_anywhere(*r, cur, s.to_sexp, applied, b, &reason,
                                 saw_match, saw_premise_failure))
            return finish(res, c, ReplayStatus::Error,
                          saw_premise_failure ? "premise_not_met"
                                              : "rule_application_mismatch",
                          where + ": " +
                              (saw_premise_failure
                                   ? reason
                                   : (saw_match
                                          ? "the rule applies but the engine's "
                                            "result differs from the claimed 'to'"
                                          : "the rule does not apply anywhere in "
                                            "the current term")));
        if (r->requires_pure_total) {
            for (const auto &kv : b.term)
                if (!is_pure_total(kv.second))
                    return finish(res, c, ReplayStatus::Error,
                                  "assumption_violated",
                                  where + ": subtree $" + kv.first +
                                      " is not pure-total, so eliminating/"
                                      "reordering its evaluation is unsound");
        }
        const std::string applied_sexp = expr_to_sexp(applied);

        // Re-derive the rule's soundness at the widths actually matched.
        std::string key = r->id + "@" + std::to_string(version) + "[";
        for (const auto &[name, value] : b.width)
            key += name + ":" + std::to_string(value) + ";";
        for (const auto &kv : b.op)
            key += kv.first + ":" + std::string(op_name(kv.second)) + ";";
        for (const auto &[name, value] : b.imm)
            key += name + ":" + std::to_string(value) + ";";
        key += "](";
        for (const auto &kv : b.term)
            key += kv.first + ":" + std::to_string(kv.second.width) + ",";
        key += ")";
        auto it = soundness_cache.find(key);
        if (it == soundness_cache.end()) {
            RuleSoundness rs = check_rule_soundness(*r, b, opts.max_assignments);
            if (rs.checked && !rs.sound)
                return finish(res, c, ReplayStatus::Error, "rule_not_sound",
                              where + ": rule is UNSOUND at the used width: " +
                                  rs.detail);
            if (!rs.checked) {
                // Abstract the matched terms as fresh variables: the generated
                // terms check the rule itself for all values, never a
                // certificate-supplied script. Restrict substitution to pure,
                // total terms; these backends model values, not effects.
                Bindings abstract = b;
                std::vector<std::string> variables;
                for (auto &kv : abstract.term) {
                    if (!is_pure_total(kv.second))
                        return finish(res, c, ReplayStatus::Unknown,
                                      "unsupported_rule_semantics",
                                      where + ": wide rule replay requires pure-total subterms");
                    variables.push_back("dynamo_meta_" + std::to_string(variables.size()));
                    kv.second = e_var(variables.back(), kv.second.width);
                }
                try {
                    a06::Obligation goal;
                    goal.name = "rule";
                    goal.lhs = instantiate_pattern(r->lhs_pat, abstract);
                    goal.rhs = instantiate_pattern(r->rhs_pat, abstract);
                    if (goal.lhs.width != goal.rhs.width)
                        return finish(res, c, ReplayStatus::Unknown,
                                      "unsupported_rule_semantics", where + ": width mismatch");
                    modular::Polynomial lhs, rhs;
                    modular::PolynomialReplay checker{goal.lhs.width, variables, polynomial_work};
                    const bool expanded = checker.expand(goal.lhs, lhs) && checker.expand(goal.rhs, rhs);
                    polynomial_work = checker.remaining;
                    if (expanded && lhs == rhs) {
                        used_polynomial = true;
                        it = soundness_cache.emplace(key, "modular-polynomial-v1").first;
                    } else if (checker.error_code == "budget_exhausted") {
                        return finish(res, c, ReplayStatus::Unknown, checker.error_code,
                                      where + ": " + checker.error);
                    } else if (opts.require_machine_checked_rules ||
                               !opts.trust_smt_checker_for_rules || !opts.smt_checker) {
                        const std::string detail = expanded ? "modular coefficients differ"
                                                            : checker.error;
                        return finish(res, c, ReplayStatus::Unknown,
                                      expanded ? "coefficient_mismatch" : "domain_too_large",
                                      where + ": " + detail + "; " + rs.detail);
                    } else {
                        const auto reply = opts.smt_checker->check(a06::obligation_to_smtlib2(goal));
                        if (reply != "unsat")
                            return finish(res, c, ReplayStatus::Unknown, "solver_inconclusive",
                                          where + ": solver returned '" + reply + "'");
                        used_trusted_smt = true;
                        it = soundness_cache.emplace(key, "trusted-smt").first;
                    }
                } catch (const std::exception &e) {
                    return finish(res, c, ReplayStatus::Unknown, "solver_error",
                                  where + ": " + e.what());
                }
            } else {
                it = soundness_cache.emplace(key, "exhaustive(" +
                                                     std::to_string(rs.domain) + ")").first;
            }
        }
        res.trace.push_back(where + " [" + it->second + "] " +
                            s.from_sexp + " -> " + applied_sexp);
        cur = std::move(applied);
    }

    if (expr_to_sexp(cur) != ob.target_sexp)
        return finish(res, c, ReplayStatus::Unknown, "incomplete_chain",
                      "the chain is sound so far but ends at " + expr_to_sexp(cur) +
                          ", not at the obligation target");

    res.machine_checked = !used_trusted_smt;
    res.soundness = used_trusted_smt ? "trusted-smt" :
                    used_polynomial ? "modular-polynomial-v1" : "exhaustive";
    res.trace.push_back("final: " + ob.target_sexp);
    return finish(res, c, ReplayStatus::Proved, "ok",
                  "chain re-applied by the engine and reaches the target");
}

} // namespace detail

// --- 10.2 Complete finite-domain enumeration replay ------------------------
namespace detail {

inline ReplayResult replay_enumeration(const Certificate &c, const Obligation &ob,
                                       const ReplayOptions &opts,
                                       ReplayResult res) {
    SemExpr src, dst;
    std::string why;
    if (!canonical_sexp(ob.source_sexp, src, &why))
        return finish(res, c, ReplayStatus::Error, "malformed_sexp",
                      "obligation source: " + why);
    if (!canonical_sexp(ob.target_sexp, dst, &why))
        return finish(res, c, ReplayStatus::Error, "malformed_sexp",
                      "obligation target: " + why);
    if (!is_pure_total(src) || !is_pure_total(dst))
        return finish(res, c, ReplayStatus::Unknown, "unsupported_semantics",
                      "enumeration compares pure total values only, not state or effects");

    std::vector<VarDecl> free_vars;
    collect_free_vars(src, free_vars);
    collect_free_vars(dst, free_vars);

    std::map<std::string, unsigned> declared;
    for (const auto &v : ob.variables) declared[v.name] = v.width;
    for (const auto &v : free_vars) {
        auto it = declared.find(v.name);
        if (it == declared.end())
            return finish(res, c, ReplayStatus::Error, "structural_invalid",
                          "free variable '" + v.name + "' is not declared");
        if (it->second != v.width)
            return finish(res, c, ReplayStatus::Error, "structural_invalid",
                          "variable '" + v.name + "' width " + std::to_string(v.width) +
                              " != declared " + std::to_string(it->second));
    }

    // The domain is the *whole* declared finite domain: every assignment of
    // every declared variable, not a sample.
    std::vector<VarDecl> order;
    for (const auto &v : ob.variables) order.push_back(v);
    std::sort(order.begin(), order.end(),
              [](const VarDecl &a, const VarDecl &b) { return a.name < b.name; });
    unsigned long long product = 1;
    if (opts.max_assignments == 0)
        return finish(res, c, ReplayStatus::Unknown, "domain_too_large",
                      "enumeration budget is zero");
    for (const auto &v : order) {
        if (v.width == 0 || v.width >= 32)
            return finish(res, c, ReplayStatus::Unknown, "domain_too_large",
                          "width " + std::to_string(v.width) + " of '" + v.name +
                              "' is outside the enumerable domain");
        const unsigned long long radix = 1ULL << v.width;
        if (product > opts.max_assignments / radix)
            return finish(res, c, ReplayStatus::Unknown, "domain_too_large",
                          "2^(" + std::to_string(v.width) +
                              "...) exceeds max_assignments " +
                              std::to_string(opts.max_assignments));
        product *= radix;
    }

    std::vector<std::uint64_t> values(order.size(), 0);
    for (unsigned long long idx = 0; idx < product; ++idx) {
        unsigned long long rest = idx;
        std::map<std::string, Value> env;
        std::vector<std::pair<std::string, std::uint64_t>> witness;
        for (std::size_t i = 0; i < order.size(); ++i) {
            const std::uint64_t mask = mask_of(order[i].width);
            values[i] = rest & mask;
            rest >>= order[i].width;
            env[order[i].name] = Value{values[i], order[i].width};
            witness.emplace_back(order[i].name, values[i]);
        }
        MachineState s1, s2;
        EvalResult a = eval(src, env, s1, nullptr);
        EvalResult b = eval(dst, env, s2, nullptr);
        const bool trapped = s1.trapped || s2.trapped;
        if (trapped)
            return finish(res, c, ReplayStatus::Unknown, "counterexample_undefined",
                          "input " + join_witness(witness) +
                              " traps; equivalence over trapping inputs is "
                              "outside this replay's domain");
        if (!a.defined || !b.defined)
            return finish(res, c, ReplayStatus::Unknown, "counterexample_undefined",
                          "input " + join_witness(witness) +
                              " is undefined; equivalence over undefined "
                              "behaviour is outside this replay's domain");
        if (a.value.width != b.value.width)
            return finish(res, c, ReplayStatus::Disproved, "ok",
                          "input " + join_witness(witness) + ": widths differ (" +
                              std::to_string(a.value.width) + " vs " +
                              std::to_string(b.value.width) + ")");
        if (a.value.bits != b.value.bits)
            return finish(res, c, ReplayStatus::Disproved, "ok",
                          "counterexample " + join_witness(witness) + ": " +
                              std::to_string(a.value.bits) + " != " +
                              std::to_string(b.value.bits));
    }

    res.machine_checked = true;
    res.soundness = "exhaustive";
    res.trace.push_back("enumerated " + std::to_string(product) + " assignment(s)");
    return finish(res, c, ReplayStatus::Proved, "ok",
                  "both sides agree on all " + std::to_string(product) +
                      " assignment(s) of the declared domain");
}

} // namespace detail

// --- 10.3 Producer-supplied SMT script -------------------------------------
namespace detail {

inline ReplayResult replay_smt_script(const Certificate &c,
                                      const ReplayOptions &opts,
                                      ReplayResult res) {
    if (opts.smt_checker) {
        std::string reply;
        try {
            reply = opts.smt_checker->check(c.evidence.smt_script);
        } catch (const std::exception &e) {
            reply = std::string("error: ") + e.what();
        }
        res.trace.push_back("smt backend reply: " + reply);
    }
    // The script is chosen by the producer and the engine has no verified
    // encoder tying it to the obligation (e.g. `(assert false)` would be
    // "unsat").  A solver reply is therefore evidence, never a proof, and
    // this replay never reports Proved for it.
    return finish(res, c, ReplayStatus::Unknown, "unchecked_smt_script",
                  "a producer-supplied SMT script is not independently tied to "
                  "the obligation (no verified encoder is bound); the recorded "
                  "solver verdict is evidence only");
}

// --- 10.4 Counterexample evidence (a refutation, never a proof) ------------
inline ReplayResult replay_counterexample(const Certificate &c,
                                          const Obligation &ob,
                                          ReplayResult res) {
    SemExpr src, dst;
    std::string why;
    if (!canonical_sexp(ob.source_sexp, src, &why))
        return finish(res, c, ReplayStatus::Error, "malformed_sexp",
                      "obligation source: " + why);
    if (!canonical_sexp(ob.target_sexp, dst, &why))
        return finish(res, c, ReplayStatus::Error, "malformed_sexp",
                      "obligation target: " + why);

    std::vector<VarDecl> free_vars;
    collect_free_vars(src, free_vars);
    collect_free_vars(dst, free_vars);

    std::map<std::string, unsigned> declared;
    for (const auto &v : ob.variables) declared[v.name] = v.width;
    std::map<std::string, std::uint64_t> witness;
    for (const auto &p : c.evidence.counterexample) {
        if (!witness.emplace(p.first, p.second).second)
            return finish(res, c, ReplayStatus::Error, "structural_invalid",
                          "duplicate witness assignment for '" + p.first + "'");
    }
    std::map<std::string, Value> env;
    for (const auto &v : free_vars) {
        auto it = declared.find(v.name);
        if (it == declared.end())
            return finish(res, c, ReplayStatus::Error, "structural_invalid",
                          "free variable '" + v.name + "' is not declared");
        auto w = witness.find(v.name);
        if (w == witness.end())
            return finish(res, c, ReplayStatus::Unknown,
                          "counterexample_not_refuting",
                          "witness does not assign '" + v.name + "'");
        env[v.name] = Value{w->second & mask_of(it->second), it->second};
    }
    if (witness.size() != env.size())
        return finish(res, c, ReplayStatus::Error, "structural_invalid",
                      "the witness assigns a variable that is not free in the "
                      "obligation");

    MachineState s1, s2;
    EvalResult a = eval(src, env, s1, nullptr);
    EvalResult b = eval(dst, env, s2, nullptr);
    if (s1.trapped || s2.trapped || !a.defined || !b.defined)
        return finish(res, c, ReplayStatus::Unknown, "counterexample_undefined",
                      "the witness evaluates to an undefined/trapping value; it "
                      "does not refute the obligation");
    if (a.value.width == b.value.width && a.value.bits == b.value.bits)
        return finish(res, c, ReplayStatus::Unknown,
                      "counterexample_not_refuting",
                      "the witness evaluates both sides to the same value");
    res.machine_checked = true;
    res.trace.push_back("re-executed witness " + join_witness(
                            std::vector<std::pair<std::string, std::uint64_t>>(
                                witness.begin(), witness.end())));
    return finish(res, c, ReplayStatus::Disproved, "ok",
                  "witness re-executed: source and target differ");
}

} // namespace detail

// --- 10.5 The single replay entry point -----------------------------------
inline ReplayResult replay(const Certificate &c, const Obligation &expected,
                           const ReplayOptions &opts = {}) {
    ReplayResult res;
    res.structure = check_structure(c, opts.require_provenance);
    if (!res.structure.ok()) {
        std::string code = "structural_invalid";
        std::string detail;
        for (const auto &i : res.structure.issues) {
            if (!i.fatal) continue;
            if (code == "structural_invalid") code = i.code;
            detail += i.code + ": " + i.detail + "; ";
        }
        return detail::finish(res, c, ReplayStatus::Error, code, detail);
    }

    // Bind exact canonical data, including assumptions and variable widths.
    // The short content hash is an identifier, not that equality check.
    if (c.obligation.canonical_body() != expected.canonical_body())
        return detail::finish(
            res, c, ReplayStatus::Error, "different_obligation",
            "certificate obligation differs from the obligation being authorized");
    if (opts.expected_model_version) {
        try {
            const Version v = Version::parse(c.obligation.model_version);
            if (!v.compatible_with(*opts.expected_model_version))
                return detail::finish(res, c, ReplayStatus::Error,
                                      "model_version_mismatch",
                                      "obligation model " + v.to_string() +
                                          " is incompatible with the expected " +
                                          opts.expected_model_version->to_string());
        } catch (const std::exception &e) {
            return detail::finish(res, c, ReplayStatus::Error,
                                  "model_version_mismatch", e.what());
        }
    }

    switch (c.evidence.kind) {
    case EvidenceKind::RewriteChain:
        return detail::replay_chain(c, c.obligation, opts, res);
    case EvidenceKind::Enumeration:
        return detail::replay_enumeration(c, c.obligation, opts, res);
    case EvidenceKind::SmtScript:
        return detail::replay_smt_script(c, opts, res);
    case EvidenceKind::Counterexample:
        return detail::replay_counterexample(c, c.obligation, res);
    case EvidenceKind::None:
        break;
    }
    return detail::finish(res, c, ReplayStatus::Error, "no_evidence",
                          "evidence kind is 'none'; there is nothing to replay");
}

// Self-consistency replay: the certificate's own obligation is the expected
// one.  Weaker than passing an independently held obligation, never weaker in
// how the outcome is derived.
inline ReplayResult replay(const Certificate &c, const ReplayOptions &opts = {}) {
    return replay(c, c.obligation, opts);
}

inline ReplayResult replay_json(std::string_view text, const Obligation &expected,
                                const ReplayOptions &opts = {},
                                std::string *failure = nullptr) {
    Certificate c;
    try {
        c = Certificate::from_json(text);
    } catch (const std::exception &e) {
        ReplayResult r;
        r.status = ReplayStatus::Error;
        r.code = "malformed_json";
        r.detail = e.what();
        if (failure) *failure = r.code + ": " + r.detail;
        return r;
    }
    ReplayResult r = replay(c, expected, opts);
    if (failure && !r.proof()) *failure = r.code + ": " + r.detail;
    return r;
}

// ---------------------------------------------------------------------------
// 11. Authorization gate (fail-closed; the only accepted status is Proved)
// ---------------------------------------------------------------------------
struct GateDecision {
    bool authorized = false;
    ReplayStatus status = ReplayStatus::Error;
    std::string code = "structural_invalid";
    std::string detail;
};

inline GateDecision authorize(const Certificate &c, const Obligation &expected,
                              const ReplayOptions &opts = {}) {
    const ReplayResult r = replay(c, expected, opts);
    GateDecision g;
    g.authorized = r.proof();
    g.status = r.status;
    g.code = r.code;
    g.detail = r.detail;
    return g;
}

// ---------------------------------------------------------------------------
// 12. Producer helpers (untrusted by construction: replay decides)
// ---------------------------------------------------------------------------
inline ProofStep make_step(std::string rule, const SemExpr &from,
                           const SemExpr &to, std::string version = "1") {
    ProofStep s;
    s.rule = std::move(rule);
    s.rule_version = std::move(version);
    s.from_sexp = expr_to_sexp(from);
    s.to_sexp = expr_to_sexp(to);
    return s;
}

inline Obligation make_obligation(std::string kind, const SemExpr &src,
                                  const SemExpr &dst,
                                  std::vector<Assumption> assumptions = {},
                                  std::vector<VarDecl> variables = {},
                                  std::string detail = {}) {
    Obligation o;
    o.kind = std::move(kind);
    o.model_version = kModelVersion.to_string();
    o.source_sexp = expr_to_sexp(src);
    o.target_sexp = expr_to_sexp(dst);
    o.assumptions = std::move(assumptions);
    o.variables = std::move(variables);
    o.detail = std::move(detail);
    return o;
}

struct Derivation {
    std::string form;
    std::vector<ProofStep> steps;
    bool complete = false;
    std::string error;
};

// Producer-side canonicalizer: applies the registry's rules (in priority
// order, leftmost-outermost first match) until no rule applies.
inline Derivation derive(const std::string &source_sexp,
                         const std::vector<std::string> &priority,
                         std::size_t max_rule_uses = 64) {
    Derivation d;
    SemExpr cur;
    std::string why;
    if (!detail::canonical_sexp(source_sexp, cur, &why)) {
        d.error = why;
        return d;
    }
    for (;;) {
        if (d.steps.size() >= max_rule_uses) {
            d.error = "rule-use budget exhausted";
            d.form = expr_to_sexp(cur);
            return d;
        }
        bool changed = false;
        for (const auto &id : priority) {
            const Rule *r = find_rule(id);
            if (!r) {
                d.error = "unknown rule '" + id + "'";
                return d;
            }
            std::vector<unsigned> path;
            Bindings b, b2;
            std::string reason;
            if (!detail::find_first_application(*r, cur, path, b, &reason))
                continue;
            SemExpr next;
            if (!detail::apply_rule_at(*r, cur, path, next, b2, &reason)) {
                d.error = reason;
                return d;
            }
            d.steps.push_back(make_step(r->id, cur, next,
                                        std::to_string(r->version)));
            cur = std::move(next);
            changed = true;
            break;
        }
        if (!changed) {
            d.complete = true;
            d.form = expr_to_sexp(cur);
            return d;
        }
    }
}

inline Certificate issue_chain(const Obligation &ob, std::vector<ProofStep> steps,
                               std::string subject, std::string producer,
                               std::string backend = "canonicalization") {
    Certificate c;
    c.protocol = kProtocol;
    c.kind = ob.kind;
    c.subject = std::move(subject);
    c.obligation = ob;
    c.provenance.producer = std::move(producer);
    c.provenance.tool_version = kToolVersion;
    c.provenance.model_version = ob.model_version;
    c.provenance.backend = std::move(backend);
    c.provenance.trust = "untrusted-producer";
    c.provenance.created = "deterministic";
    c.declared.recorded = "proved"; // a CLAIM; replay ignores it
    c.declared.backend = c.provenance.backend;
    c.declared.trusted = true;      // explicitly a claim, still not a proof
    c.evidence.kind = EvidenceKind::RewriteChain;
    c.evidence.steps = std::move(steps);
    c.seal();
    return c;
}

inline Certificate issue_enumeration(const Obligation &ob, std::string subject,
                                     std::string producer) {
    Certificate c;
    c.protocol = kProtocol;
    c.kind = ob.kind;
    c.subject = std::move(subject);
    c.obligation = ob;
    c.provenance.producer = std::move(producer);
    c.provenance.tool_version = kToolVersion;
    c.provenance.model_version = ob.model_version;
    c.provenance.backend = "exhaustive-enumeration";
    c.provenance.trust = "untrusted-producer";
    c.provenance.created = "deterministic";
    c.declared.recorded = "proved";
    c.declared.backend = c.provenance.backend;
    c.declared.trusted = true;
    c.evidence.kind = EvidenceKind::Enumeration;
    c.seal();
    return c;
}

// Re-derive EVERY registry rule at each requested width by complete
// enumeration.  `sound == false` with `checked == true` is a defect in the
// rule table (the brief requires that it be reported, not papered over);
// `checked == false` means the finite domain exceeded `max_assignments` and
// the rule's soundness was NOT machine-established at that width.
struct RuleCheck {
    std::string rule;
    unsigned width = 0;
    bool checked = false;
    bool sound = false;
    std::string detail;
};

inline std::vector<RuleCheck> verify_rule_table(
    const std::vector<unsigned> &widths, std::size_t max_assignments = 1u << 16) {
    std::vector<RuleCheck> out;
    for (const auto &r : rule_registry()) {
        // A rule whose operator is a metavariable (CommutativeSort) is checked
        // once per operator it claims to cover.
        bool has_op_meta = false;
        std::function<void(const Pattern &)> find_op = [&](const Pattern &p) {
            if (p.node_kind == Pattern::NodeKind::Meta) return;
            if (!p.op.empty() && p.op[0] == '$') has_op_meta = true;
            for (const auto &a : p.args) find_op(a);
        };
        find_op(r.lhs_pat);
        std::vector<std::pair<std::string, std::optional<Op>>> instances;
        if (has_op_meta) {
            for (Op o : {Op::Add, Op::Mul, Op::And, Op::Or, Op::Xor})
                instances.emplace_back(std::string(op_name(o)), o);
        } else {
            instances.emplace_back(std::string(), std::nullopt);
        }
        for (unsigned w : widths) {
            for (const auto &inst : instances) {
                Bindings b;
                b.width["w"] = w;
                if (inst.second) b.op["op"] = *inst.second;
                std::function<void(const Pattern &)> walk = [&](const Pattern &p) {
                    if (p.node_kind == Pattern::NodeKind::Meta) {
                        if (b.term.find(p.meta) == b.term.end())
                            b.term.emplace(p.meta, e_var(p.meta, w));
                        return;
                    }
                    for (const auto &a : p.args) walk(a);
                };
                walk(r.lhs_pat);
                detail::RuleSoundness rs =
                    detail::check_rule_soundness(r, b, max_assignments);
                RuleCheck rc;
                rc.rule = inst.first.empty() ? r.id : r.id + "[" + inst.first + "]";
                rc.width = w;
                rc.checked = rs.checked;
                rc.sound = rs.sound;
                rc.detail = rs.detail;
                out.push_back(std::move(rc));
            }
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// 13. Compatibility adapter for W06's strict pipeline gate
//    (`dynamo.pipeline-replay/v1`, scheme `exhaustive-bitvector`).
//
// W06 asked for a single switch point in pipeline.hpp.  This adapter maps its
// document to the v2 engine, so the authorization decision is still made by
// `sem::cert::replay` and never by the document's self-hash.  Unknown
// protocols / versions / schemes are `Unsupported`, never `Verified`.
// ---------------------------------------------------------------------------
} // namespace cert
} // namespace sem
} // namespace dynamo

namespace dynamo {
namespace cert {

using EntityId = sem::EntityId;

struct Domain {
    unsigned width = 0;
    std::vector<std::string> variables;
};

struct Obligation {
    std::string id;
    std::string kind;
    EntityId source_hash = 0;
    EntityId target_hash = 0;
    Domain domain;
};

struct ReplayRequest {
    std::string certificate_json;
    Obligation obligation;
};

struct ReplayResult {
    enum class Status { Verified, Rejected, Unsupported };
    Status status = Status::Rejected;
    std::string reason;
    EntityId replay_hash = 0;
};

inline ReplayResult replay(const ReplayRequest &req) {
    using sem::json::J;
    ReplayResult out;
    auto reject = [&](std::string why) {
        out.status = ReplayResult::Status::Rejected;
        out.reason = std::move(why);
        return out;
    };
    auto unsupported = [&](std::string why) {
        out.status = ReplayResult::Status::Unsupported;
        out.reason = std::move(why);
        return out;
    };

    J j;
    try {
        j = sem::json::parse(req.certificate_json);
    } catch (const std::exception &e) {
        return reject(std::string("malformed JSON: ") + e.what());
    }
    if (j.k != J::K::Obj) return reject("replay document is not an object");

    if (j.str("protocol") != "dynamo.pipeline-replay/v1")
        return unsupported("unsupported protocol '" + j.str("protocol") + "'");
    const std::string version = j.str("version");
    if (version.rfind("1.0", 0) != 0)
        return unsupported("unsupported version '" + version + "'");

    if (j.str("obligation") != req.obligation.id)
        return reject("obligation id mismatch ('" + j.str("obligation") + "')");
    if (j.str("kind") != req.obligation.kind)
        return reject("obligation kind mismatch");

    const J *sh = j.get("source_hash");
    const J *th = j.get("target_hash");
    if (!sh || sh->k != J::K::Int || !th || th->k != J::K::Int)
        return reject("missing source_hash/target_hash");
    if (static_cast<EntityId>(sh->i) != req.obligation.source_hash ||
        static_cast<EntityId>(th->i) != req.obligation.target_hash)
        return reject("source/target content hash does not match the artifacts");

    if (!sem::cert::detail::is_proof_declared(j.str("verdict")))
        return reject("declared verdict '" + j.str("verdict") + "' is not proof-grade");

    const J *dom = j.get("domain");
    if (!dom || dom->k != J::K::Obj) return reject("missing domain");
    if (static_cast<unsigned>(dom->num("width")) != req.obligation.domain.width)
        return reject("domain width mismatch");
    std::vector<std::string> vars;
    if (const auto *a = dom->array("variables")) {
        for (const auto &v : *a)
            if (v.k == J::K::Str) vars.push_back(v.s);
    }
    if (vars != req.obligation.domain.variables)
        return reject("domain variables mismatch");

    const J *rep = j.get("replay");
    if (!rep || rep->k != J::K::Obj) return reject("missing replay object");
    const std::string scheme = rep->str("scheme");
    if (scheme != "exhaustive-bitvector")
        return unsupported("unsupported replay scheme '" + scheme + "'");

    sem::cert::Obligation ob;
    ob.kind = req.obligation.kind;
    ob.model_version = sem::kModelVersion.to_string();
    // Bind the witness to the artifacts the caller named. Without this, a
    // document can claim the real hashes while carrying a tautological witness
    // for an unrelated transition (W11 defect D1). The canonical forms are the
    // artifact identities; the hashes must be derived from exactly those terms.
    const std::string lhs_sexp = rep->str("lhs");
    const std::string rhs_sexp = rep->str("rhs");
    sem::SemExpr lhs_term;
    sem::SemExpr rhs_term;
    try {
        lhs_term = sem::sexp_to_expr(lhs_sexp);
        rhs_term = sem::sexp_to_expr(rhs_sexp);
    } catch (const std::exception &e) {
        return reject(std::string("malformed witness terms: ") + e.what());
    }
    const std::string lhs_c = sem::expr_to_sexp(lhs_term);
    const std::string rhs_c = sem::expr_to_sexp(rhs_term);
    auto semantics_hash = [](const std::string &canonical) {
        return sem::stable_id(std::string("dynamo.semantics/v1|") + canonical);
    };
    if (semantics_hash(lhs_c) != req.obligation.source_hash ||
        semantics_hash(rhs_c) != req.obligation.target_hash)
        return reject("witness terms are not the artifacts this obligation names");
    ob.source_sexp = lhs_c;
    ob.target_sexp = rhs_c;
    ob.detail = "pipeline-replay/adapter";
    for (const auto &v : vars)
        ob.variables.push_back(sem::cert::VarDecl{v, req.obligation.domain.width});

    sem::cert::Certificate c = sem::cert::issue_enumeration(
        ob, "pipeline:" + req.obligation.id, "pipeline-adapter");
    c.declared.recorded = j.str("verdict");
    c.seal(); // re-seal after mutating a hashed field

    sem::cert::ReplayOptions opts;
    opts.require_provenance = false;
    opts.max_assignments = 1u << 20;
    const auto r = sem::cert::replay(c, ob, opts);

    out.replay_hash = sem::stable_id(c.canonical_body() + "|" +
                                     std::string(sem::cert::replay_status_name(r.status)));
    if (r.proof()) {
        out.status = ReplayResult::Status::Verified;
        out.reason = "witness replayed over the whole declared domain";
        return out;
    }
    return reject(std::string(sem::cert::replay_status_name(r.status)) + ": " +
                  r.code + ": " + r.detail);
}

} // namespace cert
} // namespace dynamo

#endif // DYNAMO_CERTIFICATE_HPP
