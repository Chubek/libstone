#ifndef DYNAMO_PIPELINE_HPP
#define DYNAMO_PIPELINE_HPP
// A10 -- automatic facet composition + dependency-aware execution pipelines.
// Header-only C++20. Stages run through a caller-supplied runner and exchange
// typed artifacts according to versioned pipeline contracts.
// NOTE: `requires` is a reserved C++20 keyword, so the certificate-requirement
// member is named `requires_cert` (populated from the JSON key 'requires').

#include <dynamo/modular_replay.hpp>
#include <dynamo/payload_verification.hpp>
#include <dynamo/semantic.hpp>
#include <dynamo/strict_operation.hpp>

// Retain the optional certificate API include for existing host users.
#if defined(__has_include)
#if __has_include(<dynamo/certificate.hpp>)
#include <dynamo/certificate.hpp>
#ifndef DYNAMO_A10_W05_CERTIFICATE_AVAILABLE
#define DYNAMO_A10_W05_CERTIFICATE_AVAILABLE 1
#endif
#endif
#endif

#include <algorithm>
#include <cstdint>
#include <functional>
#include <array>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dynamo::sem { namespace a10 {

struct Stage {
  std::string id, facet;
  std::vector<std::string> needs, produces;
  std::string requires_cert;   // JSON key 'requires': certificate id prefix
};
struct Pipeline { std::string name; std::vector<Stage> stages; };
struct PipelineRun {
  bool ok = false;
  std::vector<std::string> order;
  std::map<std::string, Artifact> artifacts;
  std::vector<std::string> diagnostics;
  // W06 ADDITIVE FIELD (corrective round). `ok` means "the schedule ran"; it
  // has never meant "a transformation was proved". This flag is the explicit
  // statement of that: the LEGACY `execute` path never establishes proof
  // authorization (see DEFECT F-1 in the W06 block below), so a caller that
  // requires authorization must check this flag (it stays false here) and use
  // `strict::execute_strict` instead. Default false => fail closed.
  bool authorization_established = false;
};

namespace detail {
inline std::vector<std::string> str_array(const std::vector<json::J>* a) {
  std::vector<std::string> v;
  if (a) for (const auto& e : *a) if (e.k == json::J::K::Str) v.push_back(e.s);
  return v;
}
inline bool sw(std::string_view s, std::string_view p) {
  return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}
inline std::vector<Stage> uniq(const Pipeline& p) {
  std::set<std::string> seen; std::vector<Stage> o;
  for (const auto& s : p.stages) if (seen.insert(s.id).second) o.push_back(s);
  return o;
}
inline std::map<std::string, std::vector<std::string>> pindex(const std::vector<Stage>& ss) {
  std::map<std::string, std::vector<std::string>> m;
  for (const auto& s : ss) for (const auto& n : s.produces)
    if (std::find(m[n].begin(), m[n].end(), s.id) == m[n].end()) m[n].push_back(s.id);
  return m;
}
inline void graph(const std::vector<Stage>& ss,
                  std::map<std::string, std::set<std::string>>& adj,
                  std::map<std::string,int>& indeg) {
  auto idx = pindex(ss);
  for (const auto& s : ss) { indeg.emplace(s.id, 0); adj.emplace(s.id, std::set<std::string>{}); }
  auto edge = [&](const std::string& f, const std::string& t) {
    if (adj[f].insert(t).second) indeg[t] += 1;   // self-loop never reaches indeg 0
  };
  for (const auto& s : ss) {
    for (const auto& n : s.needs) {
      auto it = idx.find(n);
      if (it != idx.end()) for (const auto& p : it->second) edge(p, s.id);
    }
    if (!s.requires_cert.empty())
      for (const auto& kv : idx)
        if (sw(kv.first, s.requires_cert))
          for (const auto& p : kv.second) edge(p, s.id);
  }
}
inline std::vector<std::string> kahn(const std::vector<Stage>& ss, bool& acyclic) {
  std::map<std::string, std::set<std::string>> adj; std::map<std::string,int> indeg;
  graph(ss, adj, indeg);
  std::set<std::string> ready;
  for (const auto& kv : indeg) if (kv.second == 0) ready.insert(kv.first);
  std::vector<std::string> order;
  while (!ready.empty()) {
    std::string cur = *ready.begin(); ready.erase(ready.begin()); order.push_back(cur);
    for (const auto& t : adj[cur]) if (--indeg[t] == 0) ready.insert(t);
  }
  acyclic = order.size() == indeg.size();
  return order;
}
inline EntityId seal(const std::string& id, const std::string& ty,
                     const std::string& pl, bool ver, const std::string& fp) {
  return stable_id(id + "|" + ty + "|" + pl + "|" + (ver ? "1" : "0") + "|" + fp);
}
inline std::string fprint(std::vector<EntityId> h) {
  std::sort(h.begin(), h.end());
  std::string s; for (auto x : h) s += std::to_string(x) + ","; return s;
}
// Independent certificate gate. verified==true required. If the payload is a
// dynamo.certificate/* document, the contract version, recomputed evidence and
// proof-grade verdict are checked; simple typed artifacts use the verified flag.
inline bool cert_ok(const Artifact& a, std::string& why) {
  why.clear();
  if (!a.verified) { why = "verified==false"; return false; }
  const json::J* proto = nullptr;
  json::J j;
  try { j = json::parse(a.payload_json); } catch (...) { j = json::J(); }
  if (j.k == json::J::K::Obj) proto = j.get("protocol");
  bool is_doc = proto && proto->k == json::J::K::Str && sw(proto->s, "dynamo.certificate/");
  if (!is_doc) return true;
  if (proto->s != "dynamo.certificate/v1") { why = "incompatible certificate contract " + proto->s; return false; }
  Certificate c;
  try { c = Certificate::from_json(a.payload_json); } catch (...) { why = "malformed certificate"; return false; }
  if (!c.independently_checkable()) { why = "certificate evidence failed independent re-check (tampered)"; return false; }
  if (!c.is_proof()) { why = "certificate verdict is not proof-grade"; return false; }
  return true;
}
} // namespace detail

inline Pipeline parse_pipeline(std::string_view text) {
  Pipeline p; json::J root = json::parse(text);
  p.name = root.str("name");
  if (const auto* arr = root.array("stages"))
    for (const auto& js : *arr) {
      if (js.k != json::J::K::Obj) continue;
      Stage s;
      s.id = js.str("id"); s.facet = js.str("facet");
      s.needs = detail::str_array(js.array("needs"));
      s.produces = detail::str_array(js.array("produces"));
      s.requires_cert = js.str("requires");
      if (!s.id.empty()) p.stages.push_back(std::move(s));
    }
  return p;
}
inline bool has_cycle(const Pipeline& p) {
  bool ac = true; detail::kahn(detail::uniq(p), ac); return !ac;
}
inline std::vector<std::string> topo_order(const Pipeline& p) {
  bool ac = true; auto o = detail::kahn(detail::uniq(p), ac);
  return ac ? o : std::vector<std::string>{};
}
inline PipelineRun execute(
    const Pipeline& p,
    std::function<Artifact(const Stage&, const std::map<std::string,Artifact>&)> runner) {
  PipelineRun run;
  auto ss = detail::uniq(p);
  bool ac = true; auto order = detail::kahn(ss, ac);
  if (!ac) { run.diagnostics.push_back("pipeline contains a dependency cycle; refused"); return run; }
  run.order = order;
  if (!runner) { run.diagnostics.push_back("no stage runner supplied; refused"); return run; }
  std::map<std::string, const Stage*> by;
  for (const auto& s : ss) by.emplace(s.id, &s);
  std::map<std::string, Artifact> avail;
  auto fail = [&](const std::string& m) -> PipelineRun {
    run.diagnostics.push_back(m); run.artifacts = avail; return run;
  };
  for (const auto& id : order) {
    const Stage& s = *by.at(id);
    for (const auto& n : s.needs)
      if (!avail.count(n)) return fail("stage " + id + " missing input artifact " + n + "; refused");
    for (const auto& n : s.needs)
      if (!avail.at(n).verified)
        return fail("stage " + id + " needs unverified artifact " + n + " (verified==false); unverified transformation propagation refused");
    std::vector<EntityId> ih;
    for (const auto& n : s.needs) ih.push_back(avail.at(n).hash);
    if (!s.requires_cert.empty()) {
      // FAIL CLOSED (defect F-1, corrective round). A stage that declares a
      // required certificate is a proof-required transition. The legacy
      // executor has no way to establish one: `Artifact.verified` is a producer
      // self-report, an identifier prefix is not evidence, and the legacy
      // Certificate's `evidence` is a hash of fields the certificate itself
      // supplies. None of these is an independently checked proof, so the stage
      // is refused outright. Authorize such pipelines through
      // a10::strict::execute_strict with a replayable, obligation-bound
      // certificate.
      return fail("stage " + id + " declares requires='" + s.requires_cert +
                  "'; legacy pipeline authorization cannot establish an "
                  "independently checked proof (defect F-1); use "
                  "a10::strict::execute_strict with a replayable certificate; "
                  "refused");
    }
    std::string fp = detail::fprint(ih);
    Artifact out;
    try { out = runner(s, avail); }
    catch (const std::exception& e) { return fail(std::string("stage ") + id + " runner threw: " + e.what()); }
    catch (...) { return fail("stage " + id + " runner threw an unknown exception"); }
    std::set<std::string> keys;
    for (const auto& n : s.produces) keys.insert(n);
    if (!out.id.empty()) keys.insert(out.id);
    for (const auto& k : keys) {
      Artifact a = out; a.id = k;
      a.hash = detail::seal(a.id, a.type, a.payload_json, a.verified, fp);
      avail[k] = std::move(a);
    }
  }
  run.ok = true; run.artifacts = avail; return run;
}

inline bool certificate_ok(const Artifact& a, std::string& why) {
  // FAIL CLOSED (defect F-1). The legacy predicate answers "is this artifact
  // marked verified / does its self-hash match", which is producer self-report,
  // not an independently checked proof. It therefore never authorizes.
  (void)a;
  why = "legacy certificate_ok() cannot establish a proof (defect F-1); use "
        "a10::strict replay bound to the exact obligation";
  return false;
}

// ==========================================================================
// W06 CORRECTIVE ROUND -- fail-closed pipeline authorization
// (instructions 38-41, 69). Everything below is ADDITIVE, except that the
// legacy `execute` and `certificate_ok` now FAIL CLOSED for proof-required
// stages: they refuse rather than accept a producer self-report (defect F-1).
// `parse_pipeline`, `topo_order` and `has_cycle` keep their published
// behaviour.
//
// ---------------------------------------------------------------------------
// DEFECT F-1 (audited in the existing public path; see reports/W06.md)
//
// `a10::execute` above authorizes a *transformation* stage (one that declares
// `requires`) in two unsound ways:
//   (a) `Artifact.verified == true`  -- producer self-report, and for payloads
//       that are not `dynamo.certificate/*` documents this is the ONLY check;
//   (b) an identifier-PREFIX match (`requires="certificate:"` authorizes any
//       artifact whose id starts with "certificate:"), which lets an unrelated
//       artifact satisfy the requirement;
//   (c) for `dynamo.certificate/*` payloads it accepts `Certificate::evidence`,
//       which is `compute_evidence(...)` -- a deterministic function of the
//       certificate's OWN fields. A forger recomputes it in one line, so it is
//       a corruption detector, not a proof (docs/17 section 10).
// None of (a)(b)(c) is a proof; all three are self-asserted data.
//
// This cannot be repaired inside `execute` without changing its observable
// results, which three FROZEN tests assert (host/tests/pipeline_test.cpp
// block (I), host/tests/integration_demo.cpp "A10 pipeline executes
// deterministically with a valid certificate", host/tests/forge_examples_test.cpp
// same). W06 does not own those files. The remediation taken here is:
//   * `execute` is documented as LEGACY / NON-AUTHORITATIVE: it propagates
//     *verified artifacts*, it never establishes a proof. It now emits an
//     explicit diagnostic whenever its weak gate is consulted, and sets the
//     additive `PipelineRun::authorization_established == false` (a new caller
//     that checks that flag therefore fails closed on the legacy path);
//   * `strict::execute_strict` is the ONLY authorization authority and never
//     consults `verified`, never prefix-matches, and never trusts a self-hash.
//
// ---------------------------------------------------------------------------
// `strict::execute_strict` replaces those shortcuts with:
//   * a versioned, strictly parsed pipeline document (`dynamo.pipeline-strict/v1`):
//     malformed JSON, a missing/unsupported protocol, a missing/malformed/
//     unsupported version, an untyped or ambiguous dependency, a duplicate
//     producer, a mismatched obligation, an unknown/duplicate obligation and a
//     scheduling order that consumes an artifact before it exists are all
//     refused BEFORE a single stage runs. The same validator runs again on the
//     in-memory `StrictPipeline`, so a hand-built struct is not trusted either;
//   * typed dependencies on BOTH sides of every edge, plus an explicit
//     resolver/ACK that must name exactly the declared inputs AND the exact
//     provenance of each one it consumes (no implicit consumption, no blanket
//     approval);
//   * provenance recomputation (producer + sorted input provenance, including
//     the authorizing certificate) so a tampered/injected artifact is detected
//     and any changed input deterministically invalidates every descendant;
//   * proof-required stages publish only the target named by the obligation.
//     Term obligations replay a witness over the entire declared finite domain
//     and bind it to the artifacts' declared terms. Native body obligations
//     instead check the decoded bytes algebraically under a fixed ABI.
//     Producer claims and inconclusive checks cannot authorize publication.
// ==========================================================================
namespace strict {

inline constexpr const char *kPipelineProtocol = "dynamo.pipeline-strict/v1";
inline constexpr const char *kCertificateProtocol = "dynamo.pipeline-replay/v1";
inline constexpr const char *kBoundCertificateProtocol = "dynamo.pipeline-replay/v2";
inline constexpr const char *kBoundProgramProtocol = "dynamo.strict-program/v1";
inline constexpr const char *kReplayScheme = "exhaustive-bitvector";
inline constexpr Version kPipelineVersion{1, 0, 0};
inline constexpr const char *kAffineScheme = "modular-affine-v1";
inline constexpr const char *kPolynomialScheme = "modular-polynomial-v1";
inline constexpr unsigned kMaxDomainBits = 20;  // exhaustive-replay bound
inline constexpr unsigned kMaxDomainVars = modular::kMaxDomainVars;

// --------------------------------------------------------------------------
// W04 ADDITIVE -- replay-scheme selection and the symbolic budgets.
//
// The three replay schemes have DIFFERENT competence. `Auto` is the historical
// dispatcher: it reproduces exactly the choice `ReplayCertificate::to_json`
// has always made, so every existing caller is unaffected. The other values
// force one scheme on identical terms so the schemes can be cross-checked
// against each other and against exhaustive enumeration (host/tests/
// replay_crosscheck_test.cpp). Forcing a scheme can only ever make a replay
// MORE conservative: an inapplicable scheme refuses.
//
// The decision rule, in full:
//   1. If `width * |vars| <= kMaxDomainBits` (20), the domain is small enough
//      to enumerate, so `Exhaustive` is chosen.
//   2. Otherwise, if BOTH terms are modular-affine (`accumulate_affine`),
//      `Affine` is chosen. Affine is O(size of term) and exact mod 2^width.
//   3. Otherwise `Polynomial` is chosen. It is the only scheme that can decide
//      non-linear terms (degree <= 16) too wide to enumerate.
// A term that is neither is still labelled `Polynomial` and then REFUSED by
// the expander ("unsupported polynomial operation"); it is never verified.
// --------------------------------------------------------------------------
enum class Scheme { Auto, Exhaustive, Affine, Polynomial };

using modular::kMaxPolynomialWork;
using modular::kMaxPolynomialTerms;
using modular::kMaxPolynomialDegree;
using modular::kMaxPolynomialDepth;

inline const char *scheme_name(Scheme s) {
  switch (s) {
  case Scheme::Exhaustive: return kReplayScheme;
  case Scheme::Affine: return kAffineScheme;
  case Scheme::Polynomial: return kPolynomialScheme;
  case Scheme::Auto: break;
  }
  return "auto";
}
inline std::optional<Scheme> scheme_from_name(std::string_view s) {
  if (s == kReplayScheme) return Scheme::Exhaustive;
  if (s == kAffineScheme) return Scheme::Affine;
  if (s == kPolynomialScheme) return Scheme::Polynomial;
  if (s == "auto") return Scheme::Auto;
  return std::nullopt;
}

namespace detail {
// Strict semantic-version parsing: exactly `digits.digits.digits`. Version::parse
// accepts trailing garbage ("1.0.0junk" -> 1.0.0), which is not acceptable for a
// fail-closed document check.
inline bool parse_version_strict(std::string_view s, Version &out) {
  std::vector<std::string_view> parts;
  std::size_t start = 0;
  for (std::size_t i = 0; i <= s.size(); ++i) {
    if (i == s.size() || s[i] == '.') {
      parts.push_back(s.substr(start, i - start));
      start = i + 1;
    }
  }
  if (parts.size() != 3) return false;
  unsigned v[3] = {0, 0, 0};
  for (int k = 0; k < 3; ++k) {
    if (parts[k].empty() || parts[k].size() > 9) return false;
    unsigned acc = 0;
    for (char c : parts[k]) {
      if (c < '0' || c > '9') return false;
      acc = acc * 10 + static_cast<unsigned>(c - '0');
    }
    v[k] = acc;
  }
  out = Version(v[0], v[1], v[2]);
  return true;
}
} // namespace detail

// --------------------------------------------------------------------------
// 2.2 Obligation domain and the replay authority
// --------------------------------------------------------------------------
struct Domain {
  unsigned width = 0;
  std::vector<std::string> variables;
  std::string canonical() const {
    std::vector<std::string> v = variables;
    std::sort(v.begin(), v.end());
    std::string r = "w" + std::to_string(width) + ":";
    for (const auto &x : v) r += x + ",";
    return r;
  }
  bool operator==(const Domain &o) const {
    return width == o.width &&
           std::is_permutation(variables.begin(), variables.end(),
                               o.variables.begin(), o.variables.end());
  }
  bool operator!=(const Domain &o) const { return !(*this == o); }
  bool well_formed(std::string &why) const {
    why.clear();
    if (width == 0 || width > 64) { why = "domain width must be in [1,64]"; return false; }
    if (variables.size() > kMaxDomainVars) {
      why = "domain may declare at most " + std::to_string(kMaxDomainVars) + " variables";
      return false;
    }
    std::set<std::string> seen;
    for (const auto &v : variables) {
      if (v.empty()) { why = "empty domain variable name"; return false; }
      if (!seen.insert(v).second) { why = "duplicate domain variable " + v; return false; }
    }
    return true;
  }
};

struct Obligation {
  std::string id, kind;
  std::string source_artifact, target_artifact;
  Domain domain;
};

inline constexpr char kNativeBodyType[] = "x86-64-sysv-u32-body";
inline constexpr char kNativeEquivalence[] = "x86-64-sysv-u32-equivalence";
inline constexpr char kScalarLowering[] = "scalar-operation-equivalence";

// W04 ADDITIVE: `Unknown` is appended (existing enumerator values and every
// `verified()` call are unchanged). It exists because budget exhaustion and an
// over-large domain are NOT refutations: they decide nothing. Reporting them as
// `Rejected` invited a caller to read "rejected" as "disproved". They are
// `Unknown`, and `Unknown` is never `Verified` (docs/06-verification.md 6.2).
enum class ReplayStatus { Verified, Rejected, Unsupported, Unknown };

struct ReplayResult {
  ReplayStatus status = ReplayStatus::Rejected;
  std::string reason;
  EntityId replay_hash = 0;
  std::size_t assignments = 0;
  // W04 ADDITIVE: stable refusal class so a caller can switch on it instead of
  // matching English. Values used here: "malformed", "mismatch", "effectful",
  // "trapped", "undefined", "counterexample", "disproved", "unsupported",
  // "unsupported_scheme", "budget_exhausted", "domain_too_large", "proved".
  // Empty when the producer of the result did not classify it.
  std::string code;
  bool verified() const { return status == ReplayStatus::Verified; }
};

// Everything the executor knows and the certificate must agree with. The
// semantic terms are the CANONICAL s-expression forms of the actual artifacts'
// declared `semantics`; a certificate that proves something else is refused.
struct ReplayRequest {
  std::string certificate_json;
  std::string obligation_id, kind;
  EntityId source_hash = 0, target_hash = 0;  // = semantics_hash(term)
  std::string source_semantics, target_semantics;
  Domain domain;
  std::string binding; // nonempty requires the byte-exact v2 binding
};

inline EntityId semantics_hash(std::string_view canonical_term) {
  return stable_id(std::string("dynamo.semantics/v1|") + std::string(canonical_term));
}

// Deterministic evidence digest over the certificate's own verifiable fields.
// NOTE: this is a corruption detector, NOT the authorization gate -- a forger
// can recompute it. Authorization is `replay()` re-executing the witness.
inline std::string evidence_digest(const std::string &obligation,
                                   const std::string &kind, EntityId source,
                                   EntityId target, const std::string &verdict,
                                   const std::vector<std::string> &rules,
                                   const Domain &domain) {
  std::string r = obligation + "|" + kind + "|" + std::to_string(source) + "|" +
                  std::to_string(target) + "|" + verdict + "|";
  for (const auto &x : rules) r += x + ",";
  r += "|" + domain.canonical();
  return std::to_string(stable_id(r));
}

namespace auth {

// A witness must be pure: effectful/undefined constructs are out of scope for
// this scheme (docs/17 section 10 -- unsupported semantics => explicit
// conservative outcome, never a silent proof).
inline bool pure_term(const SemExpr &e, std::string &why) {
  switch (e.op) {
  case Op::Load: case Op::Store: case Op::StateRead: case Op::StateWrite:
  case Op::Seq: case Op::Parallel: case Op::Trap: case Op::Undef:
  case Op::Poison: case Op::Call:
    why = std::string("certificate witness uses unsupported effectful/undefined operation ") +
          std::string(op_name(e.op));
    return false;
  default: break;
  }
  for (const auto &a : e.args)
    if (!pure_term(a, why)) return false;
  return true;
}
// Accumulate an affine polynomial over Z/(2^width). The empty key is
// the constant coefficient (domain validation excludes empty names).
// Unsigned overflow followed by masking implements reduction even at 64 bits.
using Coefficients = std::map<std::string, std::uint64_t>;

inline bool accumulate_affine(const SemExpr &e, unsigned width,
                              std::uint64_t scale, Coefficients &out) {
  if (e.width != width) return false;
  if (e.op == Op::Var || e.op == Op::Const) {
    if (!e.args.empty()) return false;
    const std::string key = e.op == Op::Var ? e.name : "";
    const auto value = e.op == Op::Var ? 1ULL : static_cast<std::uint64_t>(e.imm);
    auto &coefficient = out[key];
    coefficient = (coefficient + scale * value) & mask_of(width);
    if (!coefficient) out.erase(key);
    return true;
  }
  if (e.args.size() != 2) return false;
  if (e.op == Op::Add || e.op == Op::Sub)
    return accumulate_affine(e.args[0], width, scale, out) &&
           accumulate_affine(e.args[1], width, e.op == Op::Sub ? -scale : scale, out);
  if (e.op != Op::Mul) return false;
  const unsigned index = e.args[0].op == Op::Const ? 0 : 1;
  const auto &factor = e.args[index];
  if (factor.op != Op::Const || factor.width != width || !factor.args.empty())
    return false;
  // Visit even zero-scaled subtrees to exclude partial or unsupported terms.
  return accumulate_affine(e.args[1-index], width,
                           scale * static_cast<std::uint64_t>(factor.imm), out);
}

// W04 ADDITIVE: the dispatcher, as a testable function. This is exactly the
// rule documented above `enum class Scheme`, and it is what
// `ReplayCertificate::to_json()` calls when the producer did not force a
// scheme. It decides ONLY which scheme is attempted; `replay()` still decides
// the verdict, and a scheme that cannot analyse the term refuses.
inline Scheme select_scheme(const Domain &domain, const SemExpr &lhs,
                            const SemExpr &rhs) {
  if ((unsigned long long)domain.width * domain.variables.size() <=
      (unsigned long long)kMaxDomainBits)
    return Scheme::Exhaustive;
  Coefficients scratch;
  if (accumulate_affine(lhs, domain.width, 1, scratch) &&
      accumulate_affine(rhs, domain.width, 1, scratch))
    return Scheme::Affine;
  return Scheme::Polynomial;
}

using modular::Powers;
using modular::Polynomial;
struct PolynomialReplay : modular::PolynomialReplay {
  explicit PolynomialReplay(const Domain &domain, unsigned budget = kMaxPolynomialWork)
      : modular::PolynomialReplay{domain.width, domain.variables, budget} {}
};

inline void collect_vars(const SemExpr &e, std::set<std::string> &out) {
  if (e.op == Op::Var) out.insert(e.name);
  for (const auto &a : e.args) collect_vars(a, out);
}

inline bool field_str(const json::J &o, const char *key, std::string &out,
                      std::string &why) {
  const json::J *v = o.get(key);
  if (!v || v->k != json::J::K::Str) {
    why = std::string("certificate field '") + key + "' is missing or not a string";
    return false;
  }
  out = v->s;
  return true;
}

inline bool canonical_term(std::string_view text, std::string &out,
                           std::string &why) {
  out.clear();
  why.clear();
  SemExpr e;
  try { e = sexp_to_expr(text); }
  catch (const std::exception &ex) {
    why = std::string("malformed semantic term: ") + ex.what();
    return false;
  } catch (...) { why = "malformed semantic term"; return false; }
  out = expr_to_sexp(e);
  return true;
}

// Replays the witness. This is the ONLY authorization authority in the file.
// Any structural problem, any mismatch, or any counterexample => Rejected.
// Anything outside the supported fragment => Unsupported (never Verified).
// An exhausted symbolic budget or a domain above the exhaustive bound decides
// nothing => Unknown (never Verified, docs/06-verification.md 6.2).
inline ReplayResult replay(const ReplayRequest &req) {
  ReplayResult rr;
  rr.status = ReplayStatus::Rejected;
  auto reject = [&](std::string m) { rr.reason = std::move(m); return rr; };
  // W04 ADDITIVE: a refusal with an explicit, machine-readable class.
  auto refuse_as = [&](std::string m, const char *code, ReplayStatus st) {
    rr.reason = std::move(m);
    rr.code = code;
    rr.status = st;
    return rr;
  };
  auto unsupported = [&](std::string m) {
    return refuse_as(std::move(m), "unsupported", ReplayStatus::Unsupported);
  };

  if (req.obligation_id.empty()) return reject("replay request names no obligation");
  // Scalar lowering reaches this term checker only after deriving both
  // operation payloads independently of the certificate.
  if (req.kind != "equivalence" && req.kind != "rewrite" &&
      !(req.kind == kScalarLowering && !req.binding.empty()))
    return unsupported("unsupported obligation kind '" + req.kind +
                       "' (only bit-vector equivalence is replayable)");
  if (req.source_semantics.empty() || req.target_semantics.empty())
    return reject("no artifact semantics supplied; a certificate cannot authorize an "
                  "artifact whose declared semantics were not supplied");

  json::J doc;
  try {
    doc = json::parse(req.certificate_json);
  } catch (const std::exception &e) {
    // A malformed certificate is not a verdict about the identity: it is a
    // refusal. It is Rejected (never Verified) and carries the class
    // "malformed" so a caller can tell it from a counterexample.
    return refuse_as(std::string("malformed certificate JSON: ") + e.what(),
                     "malformed", ReplayStatus::Rejected);
  } catch (...) {
    return refuse_as("malformed certificate JSON", "malformed", ReplayStatus::Rejected);
  }
  if (doc.k != json::J::K::Obj)
    return refuse_as("certificate is not a JSON object", "malformed",
                     ReplayStatus::Rejected);

  // From here on the default refusal class is "malformed": every remaining
  // check is a shape/consistency check on a document that already parsed.
  rr.code = "malformed";

  std::string why, proto;
  if (!field_str(doc, "protocol", proto, why)) return reject(why);
  const bool bound = !req.binding.empty();
  const char *expected_protocol = bound ? kBoundCertificateProtocol : kCertificateProtocol;
  if (proto != expected_protocol)
    return unsupported("unsupported certificate protocol '" + proto + "' (expected " +
                       expected_protocol + ")");
  if (bound) {
    std::string binding;
    if (!field_str(doc, "binding", binding, why)) return reject(why);
    if (binding != req.binding)
      return refuse_as("certificate binding does not match the exact payloads, "
                       "producers or proof context", "mismatch", ReplayStatus::Rejected);
  }
  std::string vs;
  if (!field_str(doc, "version", vs, why)) return reject(why);
  Version ver;
  if (!detail::parse_version_strict(vs, ver))
    return reject("malformed certificate version '" + vs + "'");
  if (ver.major != (bound ? 2 : kPipelineVersion.major) ||
      ver.minor != kPipelineVersion.minor)
    return unsupported("unsupported certificate version '" + vs + "'");

  std::string ob, kind, verdict;
  if (!field_str(doc, "obligation", ob, why)) return reject(why);
  if (!field_str(doc, "kind", kind, why)) return reject(why);
  if (ob.empty()) return reject("certificate authorizes no obligation");
  if (ob != req.obligation_id)
    return refuse_as("obligation mismatch: certificate authorizes '" + ob +
                         "' but the stage requires '" + req.obligation_id + "'",
                     "mismatch", ReplayStatus::Rejected);
  if (kind != req.kind)
    return refuse_as("obligation kind mismatch: certificate is '" + kind +
                         "', stage requires '" + req.kind + "'",
                     "mismatch", ReplayStatus::Rejected);
  const json::J *sh = doc.get("source_hash");
  const json::J *th = doc.get("target_hash");
  if (!sh || sh->k != json::J::K::Int || !th || th->k != json::J::K::Int)
    return reject("certificate source_hash/target_hash missing or not integers");
  if ((EntityId)sh->i != req.source_hash || (EntityId)th->i != req.target_hash)
    return refuse_as("certificate hashes do not match the artifacts this stage actually "
                     "consumed/produced (stale, tampered or unrelated certificate)",
                     "mismatch", ReplayStatus::Rejected);
  if (!field_str(doc, "verdict", verdict, why)) return reject(why);
  auto v = verdict_from_string(verdict);
  if (!v) return reject("unknown certificate verdict '" + verdict + "'");
  if (!is_proof_grade(*v))
    return reject("certificate verdict '" + verdict + "' is not proof-grade");
  std::string solver;
  if (!field_str(doc, "solver", solver, why)) return reject(why);
  if (solver.empty()) return reject("certificate names no discharge backend");

  // Domain: must equal the obligation domain exactly. A narrower domain must
  // not authorize a wider obligation.
  const json::J *dom = doc.get("domain");
  if (!dom || dom->k != json::J::K::Obj) return reject("certificate domain missing");
  const json::J *w = dom->get("width");
  if (!w || w->k != json::J::K::Int || w->i < 1 || w->i > 64)
    return reject("certificate domain width missing or out of range");
  Domain cd;
  cd.width = (unsigned)w->i;
  const auto *vars = dom->array("variables");
  if (!vars) return reject("certificate domain variables missing");
  for (const auto &x : *vars) {
    if (x.k != json::J::K::Str)
      return reject("certificate domain variable is not a string");
    cd.variables.push_back(x.s);
  }
  std::string dwhy;
  if (!cd.well_formed(dwhy))
    return refuse_as(dwhy,
                     cd.variables.size() > kMaxDomainVars ? "domain_too_large"
                                                         : "malformed",
                     cd.variables.size() > kMaxDomainVars ? ReplayStatus::Unknown
                                                         : ReplayStatus::Rejected);
  if (cd != req.domain)
    return refuse_as("certificate domain '" + cd.canonical() +
                         "' does not exactly cover the obligation domain '" +
                         req.domain.canonical() + "'",
                     "mismatch", ReplayStatus::Rejected);

  // Witness.
  const json::J *rep = doc.get("replay");
  if (!rep || rep->k != json::J::K::Obj)
    return reject("certificate carries no replayable witness (self-reported verdict "
                  "is not a proof)");
  std::string scheme;
  if (!field_str(*rep, "scheme", scheme, why)) return reject(why);
  if (!scheme_from_name(scheme) || scheme == "auto")
    return unsupported("unsupported replay scheme '" + scheme +
                       "' (no trusted-assumption scheme exists)");
  std::string lhs_s, rhs_s;
  if (!field_str(*rep, "lhs", lhs_s, why)) return reject(why);
  if (!field_str(*rep, "rhs", rhs_s, why)) return reject(why);
  SemExpr lhs, rhs;
  try { lhs = sexp_to_expr(lhs_s); } catch (const std::exception &e) {
    return reject(std::string("malformed lhs witness: ") + e.what());
  } catch (...) { return reject("malformed lhs witness"); }
  try { rhs = sexp_to_expr(rhs_s); } catch (const std::exception &e) {
    return reject(std::string("malformed rhs witness: ") + e.what());
  } catch (...) { return reject("malformed rhs witness"); }
  std::string pwhy;
  if (!pure_term(lhs, pwhy) || !pure_term(rhs, pwhy))
    return refuse_as(pwhy, "effectful", ReplayStatus::Rejected);

  // The declared domain width must bind EVERY occurrence of a variable, not
  // only its first occurrence: a wider nested occurrence would otherwise be
  // evaluated on the narrower enumerated domain and a false claim could be
  // proved (W11 defect D2).
  {
    std::string wwhy;
    auto all_widths = [&](const SemExpr &root, auto &&self) -> bool {
      if (root.op == Op::Var) {
        if (root.width != cd.width) {
          wwhy = "variable '" + root.name + "' occurs at width " +
                 std::to_string(root.width) + " but the declared domain is " +
                 std::to_string(cd.width);
          return false;
        }
        return true;
      }
      for (const auto &a : root.args)
        if (!self(a, self)) return false;
      return true;
    };
    if (!all_widths(lhs, all_widths) || !all_widths(rhs, all_widths))
      return reject(wwhy);
  }

  std::set<std::string> used;
  collect_vars(lhs, used);
  collect_vars(rhs, used);
  std::set<std::string> declared(cd.variables.begin(), cd.variables.end());
  for (const auto &u : used)
    if (!declared.count(u))
      return reject("witness free variable '" + u + "' is not declared in the domain");

  // Binding: the witness must be EXACTLY the two artifact terms, at exactly the
  // obligation width. A certificate for some other pair proves nothing here.
  const std::string lhs_c = expr_to_sexp(lhs), rhs_c = expr_to_sexp(rhs);
  if (bound && (lhs_s != lhs_c || rhs_s != rhs_c))
    return reject("certificate witness terms are not in canonical form");
  if (lhs_c != req.source_semantics)
    return reject("certificate lhs is not the source artifact's declared semantics");
  if (rhs_c != req.target_semantics)
    return reject("certificate rhs is not the target artifact's declared semantics");
  if (semantics_hash(lhs_c) != req.source_hash ||
      semantics_hash(rhs_c) != req.target_hash)
    return reject("certificate hashes are inconsistent with its own witness terms");
  if (lhs.width != cd.width || rhs.width != cd.width)
    return reject("witness term width does not match the obligation domain width");
  if (bound && scheme != scheme_name(select_scheme(cd, lhs, rhs)))
    return refuse_as("certificate scheme disagrees with the obligation's replay policy",
                     "mismatch", ReplayStatus::Rejected);

  // rules/evidence: corruption detector only.
  std::vector<std::string> rules;
  if (const auto *ra = doc.array("rules")) {
    for (const auto &x : *ra) {
      if (x.k != json::J::K::Str) return reject("certificate rule is not a string");
      rules.push_back(x.s);
    }
  } else if (doc.get("rules")) {
    return reject("certificate rules are not an array");
  }
  std::string ev;
  if (!field_str(doc, "evidence", ev, why)) return reject(why);
  if (ev != evidence_digest(ob, kind, req.source_hash, req.target_hash, verdict,
                            rules, cd))
    return reject("certificate evidence digest does not match its own verifiable "
                  "fields (corrupted)");

  if (scheme == kPolynomialScheme) {
    PolynomialReplay replay{cd};
    Polynomial source, target;
    if (!replay.expand(lhs, source) || !replay.expand(rhs, target)) {
      // An exhausted budget decides nothing; say so in the reason too, so the
      // class survives into a stage diagnostic.
      const bool budget = replay.error_code == "budget_exhausted";
      return refuse_as(budget ? "budget_exhausted: " + replay.error : replay.error,
                       replay.error_code.empty() ? "unsupported_scheme"
                                                 : replay.error_code.c_str(),
                       budget ? ReplayStatus::Unknown : ReplayStatus::Unsupported);
    }
    if (source == target) {
      rr.status = ReplayStatus::Verified;
      rr.code = "proved";
      rr.reason = "equal modular polynomial coefficients over " + cd.canonical();
      rr.replay_hash = stable_id(rr.reason + "|" + lhs_c + "|" + rhs_c);
      return rr;
    }
    // Distinct polynomials over Z/(2^w) can denote the same function.
    // Fall through to concrete evaluation; coefficient mismatch is not proof.
  }

  if (scheme == kAffineScheme) {
    Coefficients difference;
    if (!accumulate_affine(lhs, cd.width, 1, difference) ||
        !accumulate_affine(rhs, cd.width, std::uint64_t(-1), difference))
      return refuse_as("unsupported modular affine witness", "unsupported_scheme",
                       ReplayStatus::Unsupported);
    if (difference.empty()) {
      rr.status = ReplayStatus::Verified;
      rr.code = "proved";
      rr.reason = "equal modular affine coefficients over " + cd.canonical();
      rr.replay_hash = stable_id(rr.reason + "|" + lhs_c + "|" + rhs_c);
      return rr;
    }
  }

  // Legacy exhaustive certificates retain their original add-zero exception.
  const unsigned k = (unsigned)cd.variables.size();
  const unsigned wbits = cd.width;
  const bool wide = wbits * k > kMaxDomainBits;
  if (wide && scheme == kReplayScheme)
  {
    // A single full-width variable plus zero is identical modulo 2^width.
    // Match complete canonical terms after checking the certificate binding.
    const auto x = e_var(cd.variables.front(), wbits);
    const auto zero = e_const(0, wbits);
    auto identity = [&](const std::string &term) {
      return term == expr_to_sexp(x) ||
             term == expr_to_sexp(e_bin(Op::Add, x, zero)) ||
             term == expr_to_sexp(e_bin(Op::Add, zero, x));
    };
    if (k != 1 || !identity(lhs_c) || !identity(rhs_c))
      // The domain is too large to enumerate and the term is not the one
      // symbolic identity exhaustive replay knows: this decides NOTHING.
      // `Unknown`, never `Verified` (docs/06-verification.md 6.2).
      return refuse_as("domain_too_large: exhaustive replay is bounded at "
                       "kMaxDomainBits=" + std::to_string(kMaxDomainBits) +
                           " bits over " + std::to_string(k) + " variable(s) (w" +
                           std::to_string(wbits) + " * " + std::to_string(k) + " = " +
                           std::to_string((unsigned long long)wbits * k) +
                           "); the witness is neither affine nor polynomial and is "
                           "not the symbolic add-zero identity",
                       "domain_too_large", ReplayStatus::Unknown);
    rr.status = ReplayStatus::Verified;
    rr.code = "proved";
    rr.reason = "symbolic modular add-zero identity";
    rr.replay_hash = stable_id(rr.reason + "|" + lhs_c + "|" + rhs_c);
    return rr;
  }
  std::vector<std::string> names = cd.variables;
  std::sort(names.begin(), names.end());
  const std::uint64_t mask = mask_of(wbits);
  // At most 4^4 deterministic probes after a symbolic mismatch. Only an
  // observed difference decides anything when the domain cannot be enumerated.
  const std::array<std::uint64_t, 4> probes{0, 1, 2, mask};
  const std::uint64_t total = 1ULL << (wide ? 2 * k : wbits * k);
  for (std::uint64_t n = 0; n < total; ++n) {
    std::map<std::string, Value> env;
    std::uint64_t rest = n;
    for (unsigned i = 0; i < k; ++i) {
      const auto bits = wide ? probes[rest & 3] : rest & mask;
      env[names[i]] = Value{bits, wbits};
      rest >>= wide ? 2 : wbits;
    }
    MachineState s1, s2;
    s1.max_steps = 4096; s2.max_steps = 4096;
    EvalResult r1 = eval(lhs, env, s1, nullptr, 0);
    EvalResult r2 = eval(rhs, env, s2, nullptr, 0);
    if (s1.trapped || s2.trapped)
      return refuse_as("witness traps during replay; a trapping term is not a total "
                       "equivalence",
                       "trapped", ReplayStatus::Rejected);
    if (s1.budget_exhausted || s2.budget_exhausted)
      return refuse_as("budget_exhausted: witness exceeded the replay budget; "
                       "unknown is not a proof",
                       "budget_exhausted", ReplayStatus::Unknown);
    if (!r1.defined || !r2.defined)
      return refuse_as("witness is undefined for a domain input (undefined is not a "
                       "proof)",
                       "undefined", ReplayStatus::Rejected);
    const std::uint64_t b1 = r1.value.bits & mask_of(r1.value.width);
    const std::uint64_t b2 = r2.value.bits & mask_of(r2.value.width);
    if (b1 != b2) {
      std::string asg;
      for (unsigned i = 0; i < k; ++i)
        asg += std::string(i ? ", " : "") + names[i] + "=" +
               std::to_string(env[names[i]].bits);
      return refuse_as("replay found a counterexample (" + asg + "): lhs=" +
                           std::to_string(b1) + " rhs=" + std::to_string(b2),
                       "counterexample", ReplayStatus::Rejected);
    }
  }
  if (wide)
    return unsupported("modular coefficients differ; no counterexample in " +
                       std::to_string(total) + " probes, equivalence is undecided");
  rr.status = ReplayStatus::Verified;
  rr.code = "proved";
  rr.assignments = (std::size_t)total;
  rr.reason = "replayed over all " + std::to_string(total) + " inputs of " +
              cd.canonical();
  rr.replay_hash = stable_id(rr.reason + "|" + lhs_c + "|" + rhs_c);
  return rr;
}

} // namespace auth

// --------------------------------------------------------------------------
// 2.3 Strict pipeline document: typed stages + explicit obligations
// --------------------------------------------------------------------------
struct StrictStage {
  std::string id, facet;
  std::vector<std::string> needs, produces;
  std::map<std::string, std::string> input_types, output_types;
  std::string certificate;  // artifact name carrying the replay certificate
  std::string obligation;   // obligation id this stage must discharge
  bool proof_required = false;
};

struct StrictPipeline {
  std::string name;
  Version version{1, 0, 0};
  std::vector<StrictStage> stages;
  std::map<std::string, Obligation> obligations;
  std::string binding_model; // canonical model document supplied by the host
};

struct StrictParse {
  bool ok = false;
  StrictPipeline pipeline;
  std::vector<std::string> errors;
};

namespace detail {

inline bool proof_facet(const std::string &facet) {
  return facet == "rewrite" || facet == "lowering" || facet == "synthesis";
}
inline std::string join(const std::vector<std::string> &v) {
  std::string r;
  for (const auto &x : v) r += (r.empty() ? "" : ",") + x;
  return r;
}
inline bool str_obj(const json::J &o, const char *key,
                    std::map<std::string, std::string> &out, std::string &why) {
  const json::J *v = o.get(key);
  if (!v) return true; // absent: validated later against needs/produces
  if (v->k != json::J::K::Obj) {
    why = std::string("'") + key + "' must be an object";
    return false;
  }
  for (const auto &p : v->obj) {
    if (p.second.k != json::J::K::Str) {
      why = std::string("'") + key + "." + p.first + "' must be a string type name";
      return false;
    }
    if (p.second.s.empty()) {
      why = std::string("'") + key + "." + p.first + "' is an empty type name";
      return false;
    }
    out[p.first] = p.second.s;
  }
  return true;
}
inline bool str_list(const json::J &o, const char *key, std::vector<std::string> &out,
                     std::string &why) {
  const json::J *v = o.get(key);
  if (!v) return true;
  if (v->k != json::J::K::Arr) {
    why = std::string("'") + key + "' must be an array";
    return false;
  }
  for (const auto &x : v->arr) {
    if (x.k != json::J::K::Str) {
      why = std::string("'") + key + "' must contain only strings";
      return false;
    }
    if (x.s.empty()) {
      why = std::string("'") + key + "' contains an empty name";
      return false;
    }
    out.push_back(x.s);
  }
  return true;
}
inline bool topo(const std::vector<StrictStage> &ss, std::vector<std::string> &order) {
  std::map<std::string, std::vector<std::string>> producers;
  for (const auto &s : ss)
    for (const auto &p : s.produces) producers[p].push_back(s.id);
  std::map<std::string, std::set<std::string>> adj;
  std::map<std::string, int> indeg;
  for (const auto &s : ss) {
    adj.emplace(s.id, std::set<std::string>{});
    indeg.emplace(s.id, 0);
  }
  for (const auto &s : ss) {
    for (const auto &n : s.needs) {
      auto it = producers.find(n);
      if (it == producers.end()) continue;
      for (const auto &p : it->second)
        if (adj[p].insert(s.id).second) indeg[s.id] += 1;
    }
  }
  std::set<std::string> ready;
  for (const auto &kv : indeg)
    if (kv.second == 0) ready.insert(kv.first);
  order.clear();
  while (!ready.empty()) {
    std::string cur = *ready.begin();
    ready.erase(ready.begin());
    order.push_back(cur);
    for (const auto &t : adj[cur])
      if (--indeg[t] == 0) ready.insert(t);
  }
  return order.size() == indeg.size();
}
} // namespace detail

// Every structural, typing, provenance and obligation rule. This runs on the
// parsed document AND again on the in-memory struct inside execute_strict, so a
// programmatically built StrictPipeline is held to exactly the same contract.
inline bool validate_strict_pipeline(const StrictPipeline &p,
                                     std::vector<std::string> &errors) {
  errors.clear();
  auto bad = [&](const std::string &m) { errors.push_back(m); };

  if (p.version.major != kPipelineVersion.major ||
      p.version.minor != kPipelineVersion.minor) {
    bad("unsupported pipeline version '" + p.version.to_string() + "'");
    return false;
  }
  if (p.name.empty()) { bad("pipeline 'name' is empty"); return false; }
  if (p.stages.empty()) { bad("pipeline has no stages"); return false; }
  if (!p.binding_model.empty()) {
    try {
      if (SemanticModel::from_json(p.binding_model).to_json() != p.binding_model) {
        bad("proof binding model is not a canonical semantic model document");
        return false;
      }
    } catch (const std::exception &e) {
      bad(std::string("invalid proof binding model: ") + e.what());
      return false;
    }
  }

  std::set<std::string> stage_ids, produced_all;
  std::map<std::string, std::vector<std::string>> producers;
  for (const auto &s : p.stages) {
    if (s.id.empty()) { bad("stage with empty/missing 'id'"); return false; }
    if (!stage_ids.insert(s.id).second) { bad("duplicate stage id '" + s.id + "'"); return false; }
    if (s.facet.empty()) { bad("stage '" + s.id + "' has no 'facet'"); return false; }

    std::set<std::string> uniq_needs, uniq_out;
    for (const auto &n : s.needs)
      if (n.empty() || n == "@certificate" || !uniq_needs.insert(n).second) {
        bad("stage '" + s.id + "' lists input '" + n + "' twice");
        return false;
      }
    for (const auto &n : s.produces) {
      if (n.empty() || n == "@certificate" || !uniq_out.insert(n).second) {
        bad("stage '" + s.id + "' lists output '" + n + "' twice");
        return false;
      }
      if (uniq_needs.count(n)) {
        bad("stage '" + s.id + "' both needs and produces '" + n + "'");
        return false;
      }
    }
    if (s.produces.empty()) { bad("stage '" + s.id + "' declares no outputs"); return false; }

    // Strict typing: the type maps must cover EXACTLY needs / produces.
    for (const auto &n : s.needs)
      if (!s.input_types.count(n)) {
        bad("stage '" + s.id + "' dependency '" + n +
            "' is untyped (missing input_types entry)");
        return false;
      }
    for (const auto &kv : s.input_types)
      if (!uniq_needs.count(kv.first)) {
        bad("stage '" + s.id + "' declares an input type for '" + kv.first +
            "' which it does not consume");
        return false;
      }
    for (const auto &kv : s.input_types)
      if (kv.second.empty()) {
        bad("stage '" + s.id + "' declares an empty type for '" + kv.first + "'");
        return false;
      }
    for (const auto &n : s.produces)
      if (!s.output_types.count(n)) {
        bad("stage '" + s.id + "' output '" + n +
            "' is untyped (missing output_types entry)");
        return false;
      }
    for (const auto &kv : s.output_types)
      if (!uniq_out.count(kv.first)) {
        bad("stage '" + s.id + "' declares an output type for '" + kv.first +
            "' which it does not produce");
        return false;
      }
    for (const auto &kv : s.output_types)
      if (kv.second.empty()) {
        bad("stage '" + s.id + "' declares an empty type for '" + kv.first + "'");
        return false;
      }

    // Proof contract. A proof-facet stage can never be told to skip its proof.
    if (detail::proof_facet(s.facet) && !s.proof_required) {
      bad("stage '" + s.id + "' has proof facet '" + s.facet +
          "' but is not proof_required; refusing a self-declared exemption");
      return false;
    }
    if (!s.obligation.empty() && !s.proof_required) {
      bad("stage '" + s.id + "' declares obligation '" + s.obligation +
          "' but is not proof_required");
      return false;
    }
    if (s.proof_required && s.obligation.empty()) {
      bad("stage '" + s.id + "' is proof-required but declares no proof obligation");
      return false;
    }
    if (!s.certificate.empty()) {
      if (!uniq_needs.count(s.certificate)) {
        bad("stage '" + s.id + "' certificate '" + s.certificate +
            "' is not a declared input (untyped/unauthorized dependency)");
        return false;
      }
      const auto tit = s.input_types.find(s.certificate);
      if (tit == s.input_types.end() || tit->second != "certificate") {
        bad("stage '" + s.id + "' certificate input '" + s.certificate +
            "' is not typed 'certificate'");
        return false;
      }
    }

    for (const auto &pr : s.produces) {
      produced_all.insert(pr);
      producers[pr].push_back(s.id);
    }
  }

  // Every produced artifact must have exactly one producer (an artifact with two
  // producers has no deterministic provenance even if nobody consumes it yet).
  for (const auto &kv : producers)
    if (kv.second.size() > 1) {
      bad("artifact '" + kv.first + "' has multiple producers (" +
          detail::join(kv.second) + "); provenance would be ambiguous");
      return false;
    }

  // Every declared dependency must have exactly one producer; ambiguity would
  // make provenance non-deterministic.
  for (const auto &s : p.stages)
    for (const auto &n : s.needs) {
      auto it = producers.find(n);
      if (it == producers.end()) {
        bad("stage '" + s.id + "' needs '" + n +
            "' which no stage produces (unsatisfied dependency)");
        return false;
      }
      if (it->second.size() > 1) {
        bad("artifact '" + n + "' has multiple producers (" +
            detail::join(it->second) + "); provenance would be ambiguous");
        return false;
      }
    }
  std::map<std::string, std::string> producer_of;
  for (const auto &kv : producers) producer_of[kv.first] = kv.second.front();

  // Both sides of every edge must agree on the artifact type. (A consumer that
  // expects 'program' cannot be wired to a producer that emits 'facts'.)
  for (const auto &s : p.stages)
    for (const auto &n : s.needs) {
      const std::string &pid = producer_of.at(n);
      const StrictStage *producer = nullptr;
      for (const auto &cand : p.stages)
        if (cand.id == pid) producer = &cand;
      if (!producer) {
        bad("stage '" + s.id + "' input '" + n + "' has no resolvable producer");
        return false;
      }
      auto ot = producer->output_types.find(n);
      if (ot == producer->output_types.end()) {
        bad("artifact '" + n + "' is consumed by '" + s.id +
            "' but not typed by its producer '" + pid + "'");
        return false;
      }
      if (ot->second != s.input_types.at(n)) {
        bad("artifact '" + n + "' is produced as type '" + ot->second +
            "' but consumed as type '" + s.input_types.at(n) + "' (type mismatch)");
        return false;
      }
    }

  // Obligations: well formed, produced, bound to at most one stage.
  std::map<std::string, std::string> obligation_stage;
  for (const auto &kv : p.obligations) {
    const Obligation &o = kv.second;
    if (o.id != kv.first) {
      bad("obligation map key '" + kv.first + "' does not match its id '" + o.id + "'");
      return false;
    }
    if (o.id.empty()) { bad("obligation with empty id"); return false; }
    if (o.kind.empty()) { bad("obligation '" + o.id + "' has no 'kind'"); return false; }
    if (o.source_artifact.empty() || o.target_artifact.empty()) {
      bad("obligation '" + o.id + "' must name a 'source' and a 'target' artifact");
      return false;
    }
    std::string dwhy;
    if (o.kind == kNativeEquivalence) {
      if (o.domain.width != 32 || o.domain.variables != std::vector<std::string>{"x", "y"}) {
        bad("obligation '" + o.id + "' requires the fixed native domain: width 32, variables [x, y]");
        return false;
      }
    } else if (!o.domain.well_formed(dwhy)) {
      bad("obligation '" + o.id + "': " + dwhy);
      return false;
    }
    if (!produced_all.count(o.source_artifact)) {
      bad("obligation '" + o.id + "' source '" + o.source_artifact +
          "' is never produced");
      return false;
    }
  }
  for (const auto &s : p.stages) {
    if (s.obligation.empty()) continue;
    auto oit = p.obligations.find(s.obligation);
    if (oit == p.obligations.end()) {
      bad("stage '" + s.id + "' references unknown obligation '" + s.obligation + "'");
      return false;
    }
    const Obligation &o = oit->second;
    auto dup = obligation_stage.find(o.id);
    if (dup != obligation_stage.end()) {
      bad("obligation '" + o.id + "' is claimed by both '" + dup->second +
          "' and '" + s.id + "'");
      return false;
    }
    obligation_stage[o.id] = s.id;
    bool src_ok = false;
    for (const auto &n : s.needs) if (n == o.source_artifact) src_ok = true;
    if (!src_ok) {
      bad("mismatched obligation '" + o.id + "': stage '" + s.id +
          "' does not consume its source '" + o.source_artifact + "'");
      return false;
    }
    if (!s.output_types.count(o.target_artifact)) {
      bad("mismatched obligation '" + o.id + "': stage '" + s.id +
          "' does not produce its target '" + o.target_artifact + "'");
      return false;
    }
    if (s.produces.size() != 1) {
      bad("stage '" + s.id + "' must produce only the target named by its proof obligation");
      return false;
    }
    const auto &source_type = s.input_types.at(o.source_artifact);
    const auto &target_type = s.output_types.at(o.target_artifact);
    if (o.kind == kNativeEquivalence) {
      if (source_type != kNativeBodyType || target_type != kNativeBodyType ||
          !s.certificate.empty()) {
        bad("native equivalence requires two native body artifacts and no external certificate");
        return false;
      }
      continue;
    }
    if (s.facet == "lowering" && o.kind != kScalarLowering) {
      bad("stage '" + s.id + "' lowering has no payload replay checker for obligation '" +
          o.kind + "'; refusing term-only authorization");
      return false;
    }
    if (o.kind == kScalarLowering &&
        (s.facet != "lowering" || source_type != "program" || target_type != "program")) {
      bad("scalar operation equivalence requires a lowering stage and two program artifacts");
      return false;
    }
    if (source_type == kNativeBodyType || target_type == kNativeBodyType) {
      bad("native body artifacts require a native equivalence obligation");
      return false;
    }
    if (s.certificate.empty()) {
      bad("stage '" + s.id + "' declares obligation '" + s.obligation +
          "' but no certificate artifact");
      return false;
    }
    auto pc = producer_of.find(s.certificate);
    if (pc == producer_of.end()) {
      bad("stage '" + s.id + "' certificate artifact '" + s.certificate +
          "' is never produced");
      return false;
    }
    if (source_type == "certificate" || target_type == "certificate") {
      bad("obligation '" + o.id + "' cannot transform certificate artifacts");
      return false;
    }
    if (!p.binding_model.empty() &&
        (source_type != "program" || target_type != "program")) {
      bad("bound scalar equivalence requires two strict program artifacts");
      return false;
    }
  }

  // Deterministic order + acyclicity, then certificate/causality ordering.
  std::vector<std::string> order;
  if (!detail::topo(p.stages, order)) {
    bad("pipeline contains a dependency cycle; refused");
    return false;
  }
  std::map<std::string, std::size_t> rank;
  for (std::size_t i = 0; i < order.size(); ++i) rank[order[i]] = i;
  for (const auto &s : p.stages) {
    for (const auto &n : s.needs) {
      const std::string &pr = producer_of[n];
      if (rank[pr] >= rank[s.id]) {
        bad("stage '" + s.id + "' consumes '" + n + "' from '" + pr +
            "' which is not scheduled before it");
        return false;
      }
    }
    if (!s.certificate.empty()) {
      const std::string &pr = producer_of[s.certificate];
      if (rank[pr] >= rank[s.id]) {
        bad("stage '" + s.id + "' would consume certificate '" + s.certificate +
            "' from '" + pr + "' before it is produced");
        return false;
      }
      if (pr == s.id) {
        bad("stage '" + s.id + "' cannot issue its own authorization certificate");
        return false;
      }
    }
  }
  return errors.empty();
}

// Strict document parser. Refuses malformed JSON, a missing/unsupported
// protocol, a missing/malformed/unsupported version, and any structural or
// typing violation, before anything runs.
inline StrictParse parse_strict_pipeline(std::string_view text) {
  StrictParse pr;
  std::vector<std::string> &errs = pr.errors;
  auto bad = [&](const std::string &m) { errs.push_back(m); };

  json::J root;
  try { root = json::parse(text); }
  catch (const std::exception &e) {
    bad(std::string("malformed pipeline JSON: ") + e.what());
    return pr;
  } catch (...) { bad("malformed pipeline JSON"); return pr; }
  if (root.k != json::J::K::Obj) {
    bad("pipeline document is not a JSON object");
    return pr;
  }
  for (const auto &kv : root.obj)
    if (kv.first != "protocol" && kv.first != "version" && kv.first != "name" &&
        kv.first != "stages" && kv.first != "obligations" && kv.first != "description") {
      bad("unsupported pipeline field '" + kv.first + "'");
      return pr;
    }

  const json::J *proto = root.get("protocol");
  if (!proto || proto->k != json::J::K::Str) {
    bad("pipeline 'protocol' is missing");
    return pr;
  }
  if (proto->s != kPipelineProtocol) {
    bad("unsupported pipeline protocol '" + proto->s + "' (expected " +
        std::string(kPipelineProtocol) + ")");
    return pr;
  }
  const json::J *vs = root.get("version");
  if (!vs || vs->k != json::J::K::Str) { bad("pipeline 'version' is missing"); return pr; }
  if (!detail::parse_version_strict(vs->s, pr.pipeline.version)) {
    bad("malformed pipeline version '" + vs->s + "'");
    return pr;
  }
  if (pr.pipeline.version.major != kPipelineVersion.major ||
      pr.pipeline.version.minor != kPipelineVersion.minor) {
    bad("unsupported pipeline version '" + vs->s + "'");
    return pr;
  }
  pr.pipeline.name = root.str("name");

  const std::vector<json::J> *stages = root.array("stages");
  if (!stages) { bad("pipeline 'stages' is missing or not an array"); return pr; }
  if (stages->empty()) { bad("pipeline has no stages"); return pr; }

  for (const auto &js : *stages) {
    if (js.k != json::J::K::Obj) { bad("stage entry is not a JSON object"); return pr; }
    StrictStage s;
    s.id = js.str("id");
    s.facet = js.str("facet");
    if (s.id.empty()) { bad("stage with empty/missing 'id'"); return pr; }
    std::string why;
    if (!detail::str_list(js, "needs", s.needs, why)) { bad("stage '" + s.id + "': " + why); return pr; }
    if (!detail::str_list(js, "produces", s.produces, why)) { bad("stage '" + s.id + "': " + why); return pr; }
    if (!detail::str_obj(js, "input_types", s.input_types, why)) { bad("stage '" + s.id + "': " + why); return pr; }
    if (!detail::str_obj(js, "output_types", s.output_types, why)) { bad("stage '" + s.id + "': " + why); return pr; }
    s.certificate = js.str("certificate");
    s.obligation = js.str("obligation");
    if (const json::J *prq = js.get("proof_required")) {
      if (prq->k != json::J::K::Bool) {
        bad("stage '" + s.id + "' 'proof_required' must be a boolean");
        return pr;
      }
      s.proof_required = prq->b;
    }
    if (detail::proof_facet(s.facet) || !s.obligation.empty())
      s.proof_required = true;
    pr.pipeline.stages.push_back(std::move(s));
  }

  if (const std::vector<json::J> *obs = root.array("obligations")) {
    for (const auto &jo : *obs) {
      if (jo.k != json::J::K::Obj) { bad("obligation entry is not a JSON object"); return pr; }
      for (const auto &kv : jo.obj)
        if (kv.first != "id" && kv.first != "kind" && kv.first != "source" &&
            kv.first != "target" && kv.first != "width" && kv.first != "variables") {
          bad("unsupported obligation field '" + kv.first + "'");
          return pr;
        }
      Obligation o;
      o.id = jo.str("id");
      o.kind = jo.str("kind");
      o.source_artifact = jo.str("source");
      o.target_artifact = jo.str("target");
      if (o.id.empty()) { bad("obligation with empty/missing 'id'"); return pr; }
      const json::J *wj = jo.get("width");
      if (!wj || wj->k != json::J::K::Int || wj->i < 1 || wj->i > 64) {
        bad("obligation '" + o.id + "' has no integer 'width' in [1,64]");
        return pr;
      }
      o.domain.width = (unsigned)wj->i;
      const std::vector<json::J> *va = jo.array("variables");
      if (!va) { bad("obligation '" + o.id + "' has no 'variables' array"); return pr; }
      for (const auto &x : *va) {
        if (x.k != json::J::K::Str) {
          bad("obligation '" + o.id + "' has a non-string domain variable");
          return pr;
        }
        o.domain.variables.push_back(x.s);
      }
      if (pr.pipeline.obligations.count(o.id)) {
        bad("duplicate obligation id '" + o.id + "'");
        return pr;
      }
      pr.pipeline.obligations.emplace(o.id, std::move(o));
    }
  }

  if (!validate_strict_pipeline(pr.pipeline, pr.errors)) return pr;
  pr.ok = true;
  return pr;
}

// --------------------------------------------------------------------------
// 2.4 Strict artifacts, provenance and deterministic invalidation
// --------------------------------------------------------------------------
inline EntityId content_hash_of(const std::string &type, const std::string &payload) {
  return stable_id("dynamo.artifact/v1|" + type + "|" + payload);
}
inline std::string input_fingerprint(
    const std::vector<std::pair<std::string, EntityId>> &inputs) {
  std::vector<std::pair<std::string, EntityId>> v = inputs;
  std::sort(v.begin(), v.end());
  std::string r;
  for (const auto &kv : v) r += kv.first + "=" + std::to_string(kv.second) + ";";
  return r;
}
// producer + payload + complete input provenance (including the authorizing
// certificate) -- so ANY upstream change, including a changed certificate,
// deterministically changes this artifact's provenance.
inline EntityId provenance_seal(
    const std::string &producer, const std::string &type, const std::string &payload,
    const std::vector<std::pair<std::string, EntityId>> &inputs) {
  return stable_id("dynamo.provenance/v1|" + producer + "|" + type + "|" + payload +
                   "|" + input_fingerprint(inputs));
}

struct StrictArtifact {
  std::string id, type, payload_json, producer;
  EntityId content_hash = 0;
  EntityId provenance = 0;
  std::vector<std::pair<std::string, EntityId>> inputs; // (name, provenance)
  bool verified_flag = false;     // recorded only; NEVER an authorization input
  bool proof_required = false;
  bool proof_authorized = false;  // true only after the obligation is checked
  EntityId certificate = 0;       // provenance of the authorizing certificate
  bool consistent() const {
    if (producer.empty() || type.empty() || payload_json.empty()) return false;
    if (content_hash != content_hash_of(type, payload_json)) return false;
    if (provenance != provenance_seal(producer, type, payload_json, inputs)) return false;
    // inputs must be sorted, uniquely named, and free of empty names
    for (std::size_t i = 0; i < inputs.size(); ++i) {
      if (inputs[i].first.empty()) return false;
      if (i && !(inputs[i - 1].first < inputs[i].first)) return false;
    }
    return true;
  }
  std::string to_json() const;
};

struct StrictOutputs { std::map<std::string, Artifact> by_name; };

// An ACK names an artifact AND the exact provenance the stage is consuming.
using StrictAcks = std::vector<std::pair<std::string, EntityId>>;
using StrictRunner = std::function<StrictOutputs(
    const StrictStage &, const std::map<std::string, StrictArtifact> &)>;
using StrictResolver = std::function<StrictAcks(
    const StrictStage &, const std::map<std::string, StrictArtifact> &)>;

struct StrictRun {
  bool ok = false;
  std::vector<std::string> order;
  std::map<std::string, StrictArtifact> artifacts;
  std::vector<std::string> diagnostics;
  std::map<std::string, Domain> replayed; // stage -> domain actually discharged
  std::map<std::string, Obligation> discharged; // exact obligation, keyed by stage
  std::string binding_model;
  std::string fingerprint() const;
};

inline std::string StrictArtifact::to_json() const {
  json::J j = json::J::O();
  j.obj.emplace_back("id", json::J::S(id));
  j.obj.emplace_back("type", json::J::S(type));
  j.obj.emplace_back("producer", json::J::S(producer));
  j.obj.emplace_back("content_hash", json::J::I((long long)content_hash));
  j.obj.emplace_back("provenance", json::J::I((long long)provenance));
  j.obj.emplace_back("verified_flag", json::J::B(verified_flag));
  j.obj.emplace_back("proof_required", json::J::B(proof_required));
  j.obj.emplace_back("proof_authorized", json::J::B(proof_authorized));
  j.obj.emplace_back("certificate", json::J::I((long long)certificate));
  json::J ins = json::J::A();
  for (const auto &kv : inputs) {
    json::J e = json::J::O();
    e.obj.emplace_back("name", json::J::S(kv.first));
    e.obj.emplace_back("provenance", json::J::I((long long)kv.second));
    ins.arr.push_back(std::move(e));
  }
  j.obj.emplace_back("inputs", std::move(ins));
  j.obj.emplace_back("payload", json::J::S(payload_json));
  return json::write(j);
}

inline std::string StrictRun::fingerprint() const {
  std::string r;
  for (const auto &kv : artifacts)
    r += kv.first + "@" + std::to_string(kv.second.provenance) + ";";
  return r;
}

// The payload protocol determines how a term is obtained. Only an independently
// decoded operation application may supply a term without declaring one.
enum class TermPayload { Legacy, CanonicalProgram, CanonicalSource };

inline bool artifact_semantics(const StrictArtifact &a, SemExpr &out,
                               std::string &why, TermPayload form = TermPayload::Legacy) {
  why.clear();
  json::J j;
  try { j = json::parse(a.payload_json); }
  catch (...) {
    why = "artifact '" + a.id + "' payload is not JSON; it declares no semantics";
    return false;
  }
  if (j.k != json::J::K::Obj) {
    why = "artifact '" + a.id + "' payload is not a JSON object; it declares no semantics";
    return false;
  }
  // An operation already available to the stage may feed a term rewrite.
  // The target of such a rewrite must still be a scalar term program; it
  // cannot use the term proof as a substitute for lowering authorization.
  if (form == TermPayload::CanonicalSource && a.type == "program" &&
      j.str("protocol") == kStrictOperationProtocol)
    return derive_operation_semantics(a.payload_json, out, why);
  const json::J *sm = j.get("semantics");
  if (!sm || sm->k != json::J::K::Str || sm->s.empty()) {
    why = "artifact '" + a.id +
          "' declares no formal 'semantics' term (required for a proof-bound artifact)";
    return false;
  }
  try { out = sexp_to_expr(sm->s); }
  catch (const std::exception &e) {
    why = "artifact '" + a.id + "' semantics is not a valid semantic term: " + e.what();
    return false;
  } catch (...) {
    why = "artifact '" + a.id + "' semantics is not a valid semantic term";
    return false;
  }
  if (form == TermPayload::Legacy) return true;
  if (a.type != "program" || j.str("protocol") != kBoundProgramProtocol ||
      expr_to_sexp(out) != sm->s) {
    why = "artifact '" + a.id + "' is not a canonical strict scalar program";
    return false;
  }
  for (const auto &kv : j.obj)
    if (kv.first != "protocol" && kv.first != "semantics" && kv.first != "width" &&
        kv.first != "variables" && kv.first != "origin" && kv.first != "generator" &&
        kv.first != "model" && kv.first != "operation" && kv.first != "bindings" &&
        kv.first != "source_semantics" && kv.first != "rules_source" &&
        kv.first != "steps" && kv.first != "search") {
      why = "strict scalar program contains unsupported field '" + kv.first + "'";
      return false;
    }
  const auto *width = j.get("width");
  const auto *variables = j.array("variables");
  std::set<std::string> used, declared;
  auth::collect_vars(out, used);
  if (variables)
    for (const auto &v : *variables)
      if (v.k != json::J::K::Str || !declared.insert(v.s).second) {
        why = "strict scalar program has a malformed variable list";
        return false;
      }
  if (!width || width->k != json::J::K::Int || width->i != out.width ||
      !variables || used != declared) {
    why = "strict scalar program signature disagrees with its term";
    return false;
  }
  return true;
}

// Exact equality of these fields, not equality of their hashes, binds a claim.
// The evaluator is fixed and quantifies the whole domain with no assumptions.
inline std::string proof_binding(std::string_view model, const Obligation &ob,
                                 std::string_view publishing_stage,
                                 const StrictArtifact &source,
                                 std::string_view target_type,
                                 std::string_view target_payload) {
  json::J binding = json::J::A();
  for (std::string_view field : {
           std::string_view("pure-total-bitvector/v1"), model,
           std::string_view(ob.source_artifact), std::string_view(source.type),
           std::string_view(source.producer), std::string_view(source.payload_json),
           std::string_view(ob.target_artifact), target_type, publishing_stage,
           target_payload})
    binding.arr.push_back(json::J::S(std::string(field)));
  binding.arr.push_back(json::J::S(std::to_string(source.provenance)));
  return json::write(binding);
}

namespace detail {
// A native artifact is exactly one JSON string of lowercase hex. The closed
// encoding admits no second representation, metadata, or relocations.
inline bool decode_native_body(std::string_view payload,
                               std::vector<std::uint8_t> &body) {
  if (payload.size() < 4 || payload.size() % 2 != 0 ||
      payload.size() > 2 * payload_verification::max_body_bytes + 2 ||
      payload.front() != '"' || payload.back() != '"')
    return false;
  constexpr std::string_view digits = "0123456789abcdef";
  for (std::size_t i = 1; i < payload.size() - 1; i += 2) {
    const auto high = digits.find(payload[i]);
    const auto low = digits.find(payload[i + 1]);
    if (high == digits.npos || low == digits.npos) return false;
    body.push_back(static_cast<std::uint8_t>((high << 4) | low));
  }
  return true;
}

inline ReplayResult replay_outcome(ReplayStatus status, std::string reason,
                                   const char *code = "") {
  ReplayResult r;
  r.status = status;
  r.reason = std::move(reason);
  r.code = code;
  return r;
}

inline ReplayResult verify_native_bodies(std::string_view source, std::string_view target) {
  std::vector<std::uint8_t> source_body, target_body;
  if (!decode_native_body(source, source_body))
    return replay_outcome(ReplayStatus::Rejected,
                          "source is not a canonical native body payload", "malformed");
  if (!decode_native_body(target, target_body))
    return replay_outcome(ReplayStatus::Rejected,
                          "target is not a canonical native body payload", "malformed");
  const auto result = payload_verification::verify_x86_64_sysv_u32(source_body, target_body);
  switch (result.verdict) {
  case payload_verification::Verdict::proved:
    return replay_outcome(ReplayStatus::Verified, result.reason, "proved");
  case payload_verification::Verdict::disproved:
    return replay_outcome(ReplayStatus::Rejected, result.reason, "disproved");
  case payload_verification::Verdict::unknown:
    return replay_outcome(ReplayStatus::Unsupported, result.reason, "unsupported");
  }
  return replay_outcome(ReplayStatus::Unsupported,
                        "unrecognized native verification verdict", "unsupported");
}
} // namespace detail

inline ReplayResult replay_artifact_terms(const Obligation &ob,
                                          std::string_view publishing_stage,
                                          std::string_view model,
                                          const StrictArtifact &source,
                                          const StrictArtifact &target,
                                          const StrictArtifact &certificate) {
  SemExpr lhs, rhs;
  std::string why;
  if (ob.kind == kScalarLowering) {
    if (model.empty() || source.type != "program" || target.type != "program")
      return detail::replay_outcome(ReplayStatus::Unsupported,
                                    "scalar lowering requires a bound model and two program payloads",
                                    "unsupported");
    if (!derive_operation_semantics(source.payload_json, lhs, why) ||
        !derive_operation_semantics(target.payload_json, rhs, why))
      return detail::replay_outcome(ReplayStatus::Rejected,
                                    "cannot re-derive scalar lowering from actual payloads: " + why,
                                    "malformed");
  } else if (!artifact_semantics(source, lhs, why, model.empty() ? TermPayload::Legacy
                                                                  : TermPayload::CanonicalSource) ||
             !artifact_semantics(target, rhs, why, model.empty() ? TermPayload::Legacy
                                                                  : TermPayload::CanonicalProgram)) {
    return detail::replay_outcome(ReplayStatus::Rejected,
                                  "cannot be bound to a proof: " + why, "malformed");
  }
  if (lhs.width != ob.domain.width || rhs.width != ob.domain.width)
    return detail::replay_outcome(
        ReplayStatus::Rejected, "artifact semantics width (" +
        std::to_string(lhs.width) + "->" + std::to_string(rhs.width) +
        ") does not match obligation " + ob.id + " domain width " +
        std::to_string(ob.domain.width), "mismatch");
  ReplayRequest rq;
  rq.certificate_json = certificate.payload_json;
  rq.obligation_id = ob.id;
  rq.kind = ob.kind;
  rq.source_semantics = expr_to_sexp(lhs);
  rq.target_semantics = expr_to_sexp(rhs);
  rq.source_hash = semantics_hash(rq.source_semantics);
  rq.target_hash = semantics_hash(rq.target_semantics);
  rq.domain = ob.domain;
  if (!model.empty())
    rq.binding = proof_binding(model, ob, publishing_stage, source, target.type,
                               target.payload_json);
  return auth::replay(rq);
}

// Explicit invalidation relation: artifacts whose provenance changed are
// exactly the descendants of a changed input (deterministic by construction).
struct Invalidation {
  std::vector<std::string> changed, added, removed, unchanged;
};

inline Invalidation compare_runs(const StrictRun &before, const StrictRun &after) {
  Invalidation iv;
  for (const auto &kv : after.artifacts) {
    auto it = before.artifacts.find(kv.first);
    if (it == before.artifacts.end()) { iv.added.push_back(kv.first); continue; }
    if (it->second.provenance != kv.second.provenance) iv.changed.push_back(kv.first);
    else iv.unchanged.push_back(kv.first);
  }
  for (const auto &kv : before.artifacts)
    if (!after.artifacts.count(kv.first)) iv.removed.push_back(kv.first);
  return iv;
}

// --------------------------------------------------------------------------
// 2.5 Certificate wire format (producer side; replay validates every field)
// --------------------------------------------------------------------------
struct ReplayCertificate {
  std::string protocol = kCertificateProtocol;
  Version version = kPipelineVersion;
  std::string obligation, kind;
  EntityId source_hash = 0, target_hash = 0; // semantics_hash of the terms
  std::string lhs, rhs;                      // canonical s-expression terms
  Verdict verdict = Verdict::Proved;
  std::string solver = "exhaustive-bitvector";
  std::vector<std::string> rules;
  Domain domain;
  // W04 ADDITIVE: the forcing hook. `Auto` reproduces the historical
  // dispatcher byte-for-byte (see auth::select_scheme); any other value makes
  // this producer emit that exact scheme, which is how the test suite forces
  // each scheme on identical terms. It cannot make a replay more permissive:
  // an inapplicable scheme refuses, and replay() still decides the verdict.
  Scheme scheme = Scheme::Auto;
  std::string binding;
  std::string evidence() const {
    return evidence_digest(obligation, kind, source_hash, target_hash,
                           std::string(to_string(verdict)), rules, domain);
  }
  std::string to_json() const {
    json::J j = json::J::O();
    j.obj.emplace_back("protocol", json::J::S(binding.empty() ? protocol
                                                               : kBoundCertificateProtocol));
    j.obj.emplace_back("version", json::J::S(binding.empty() ? version.to_string() : "2.0.0"));
    if (!binding.empty()) j.obj.emplace_back("binding", json::J::S(binding));
    j.obj.emplace_back("obligation", json::J::S(obligation));
    j.obj.emplace_back("kind", json::J::S(kind));
    j.obj.emplace_back("source_hash", json::J::I((long long)source_hash));
    j.obj.emplace_back("target_hash", json::J::I((long long)target_hash));
    j.obj.emplace_back("verdict", json::J::S(std::string(to_string(verdict))));
    j.obj.emplace_back("solver", json::J::S(solver));
    json::J a = json::J::A();
    for (const auto &r : rules) a.arr.push_back(json::J::S(r));
    j.obj.emplace_back("rules", std::move(a));
    json::J d = json::J::O();
    d.obj.emplace_back("width", json::J::I((long long)domain.width));
    json::J v = json::J::A();
    for (const auto &x : domain.variables) v.arr.push_back(json::J::S(x));
    d.obj.emplace_back("variables", std::move(v));
    j.obj.emplace_back("domain", std::move(d));
    json::J r = json::J::O();
    const char *scheme_text = kReplayScheme;
    if (scheme != Scheme::Auto) {
      scheme_text = scheme_name(scheme);
    } else if (domain.width * domain.variables.size() > kMaxDomainBits) {
      // Historical parse condition: the terms are only converted when the
      // domain is too large to enumerate, so a malformed term at a small
      // domain still produces the same document it always produced.
      scheme_text = scheme_name(auth::select_scheme(
          domain, sexp_to_expr(lhs), sexp_to_expr(rhs)));
    }
    r.obj.emplace_back("scheme", json::J::S(scheme_text));
    r.obj.emplace_back("lhs", json::J::S(lhs));
    r.obj.emplace_back("rhs", json::J::S(rhs));
    j.obj.emplace_back("replay", std::move(r));
    j.obj.emplace_back("evidence", json::J::S(evidence()));
    return json::write(j);
  }
};

// --------------------------------------------------------------------------
// 2.6 The strict, fail-closed executor
// --------------------------------------------------------------------------
// Refusal semantics: the first violation stops the run. Artifacts published by
// earlier stages remain in `run.artifacts` (for diagnostics/invalidation), but
// NOTHING from the refused stage is published -- in particular a transformation
// whose certificate did not replay leaves no output behind.
inline StrictRun execute_strict(const StrictPipeline &p, StrictRunner runner,
                                StrictResolver resolver) {
  StrictRun run;
  run.binding_model = p.binding_model;
  std::vector<std::string> errs;
  if (!validate_strict_pipeline(p, errs)) {
    for (const auto &e : errs) run.diagnostics.push_back("pipeline refused: " + e);
    return run;
  }
  std::vector<std::string> order;
  if (!detail::topo(p.stages, order)) {
    run.diagnostics.push_back("pipeline contains a dependency cycle; refused");
    return run;
  }
  run.order = order;
  if (!runner) {
    run.diagnostics.push_back("no stage runner supplied; refused");
    return run;
  }
  if (!resolver) {
    run.diagnostics.push_back(
        "no explicit dependency resolution/ack hook supplied; refusing to consume artifacts");
    return run;
  }

  std::map<std::string, const StrictStage *> by;
  for (const auto &s : p.stages) by[s.id] = &s;

  std::map<std::string, StrictArtifact> avail;
  bool failed = false;
  auto fail = [&](std::string m) {
    if (!failed) failed = true;
    run.diagnostics.push_back(std::move(m));
  };

  for (const auto &id : order) {
    if (failed) break; // fail-closed: nothing runs after a refusal
    const StrictStage &s = *by.at(id);
    bool ok = true;

    // (1) typed dependencies + provenance + upstream authorization.
    for (const auto &n : s.needs) {
      auto it = avail.find(n);
      if (it == avail.end()) {
        fail("stage " + id + " missing input artifact " + n + "; refused");
        ok = false; break;
      }
      const auto ti = s.input_types.find(n);
      if (ti == s.input_types.end()) {
        fail("stage " + id + " dependency " + n + " has no declared type; refused");
        ok = false; break;
      }
      if (it->second.type.empty() || it->second.type != ti->second) {
        fail("stage " + id + " input " + n + " has type '" + it->second.type +
             "' but the contract requires '" + ti->second + "'; refused");
        ok = false; break;
      }
      if (!it->second.consistent()) {
        fail("stage " + id + " input " + n +
             " failed provenance recomputation (tampered or injected artifact); refused");
        ok = false; break;
      }
      if (it->second.proof_required && !it->second.proof_authorized) {
        fail("stage " + id + " input " + n +
             " is a transformation that was never proof-authorized; refused");
        ok = false; break;
      }
    }
    if (!ok) break;

    std::map<std::string, StrictArtifact> inputs;
    for (const auto &n : s.needs) inputs.emplace(n, avail.at(n));

    // (2) explicit dependency resolution: the ACK set must be EXACTLY the
    // declared needs, each bound to the provenance actually available.
    StrictAcks acks;
    try { acks = resolver(s, inputs); }
    catch (const std::exception &e) {
      fail("stage " + id + " resolution hook threw: " + e.what());
      break;
    } catch (...) {
      fail("stage " + id + " resolution hook threw an unknown exception");
      break;
    }
    {
      std::vector<std::string> want = s.needs, got;
      for (const auto &a : acks) got.push_back(a.first);
      std::sort(want.begin(), want.end());
      std::vector<std::string> got_sorted = got;
      std::sort(got_sorted.begin(), got_sorted.end());
      if (got_sorted != want) {
        fail("stage " + id + " dependency resolution mismatch: acked {" +
             detail::join(got_sorted) + "} but the contract requires {" +
             detail::join(want) + "}; refusing to consume artifacts");
        break;
      }
      if (std::adjacent_find(got_sorted.begin(), got_sorted.end()) != got_sorted.end()) {
        fail("stage " + id + " dependency resolution acks an artifact twice; refused");
        break;
      }
      bool ack_bad = false;
      for (const auto &a : acks) {
        auto it = avail.find(a.first);
        if (it == avail.end() || it->second.provenance != a.second) {
          fail("stage " + id + " acked " + a.first + " at provenance " +
               std::to_string(a.second) + " but the resolved artifact is " +
               (it == avail.end() ? std::string("absent")
                                  : std::to_string(it->second.provenance)) +
               "; stale/ambiguous dependency, refused");
          ack_bad = true;
          break;
        }
      }
      if (ack_bad) break;
    }

    // (3) run the stage with only its acknowledged inputs.
    StrictOutputs out;
    try { out = runner(s, inputs); }
    catch (const std::exception &e) {
      fail("stage " + id + " runner threw: " + e.what());
      break;
    } catch (...) {
      fail("stage " + id + " runner threw an unknown exception");
      break;
    }

    for (const auto &kv : out.by_name)
      if (std::find(s.produces.begin(), s.produces.end(), kv.first) ==
          s.produces.end()) {
        fail("stage " + id + " produced undeclared artifact " + kv.first + "; refused");
        ok = false; break;
      }
    if (!ok) break;
    for (const auto &name : s.produces) {
      auto it = out.by_name.find(name);
      if (it == out.by_name.end()) {
        fail("stage " + id + " did not produce declared artifact " + name + "; refused");
        ok = false; break;
      }
      if (it->second.type != s.output_types.at(name)) {
        fail("stage " + id + " artifact " + name + " has type '" + it->second.type +
             "' but the contract requires '" + s.output_types.at(name) +
             "' (wrong artifact type); refused");
        ok = false; break;
      }
      if (it->second.payload_json.empty()) {
        fail("stage " + id + " artifact " + name + " has an empty payload; refused");
        ok = false; break;
      }
    }
    if (!ok) break;

    // (4) proof gate: check the exact source and target named by the obligation
    // before publishing. Producer-supplied verdicts cannot authorize a stage.
    EntityId cert_prov = 0;
    if (s.proof_required) {
      const auto oit = p.obligations.find(s.obligation);
      if (oit == p.obligations.end()) {
        fail("stage " + id + " references unknown obligation " + s.obligation + "; refused");
        break;
      }
      const Obligation &ob = oit->second;
      const auto src = avail.find(ob.source_artifact);
      if (src == avail.end()) {
        fail("stage " + id + " obligation source " + ob.source_artifact +
             " is not available; refused");
        break;
      }
      const auto tgt = out.by_name.find(ob.target_artifact);
      if (tgt == out.by_name.end()) {
        fail("stage " + id + " obligation target " + ob.target_artifact +
             " was not produced; refused");
        break;
      }
      if (ob.kind == kNativeEquivalence) {
        const auto result = detail::verify_native_bodies(src->second.payload_json,
                                                         tgt->second.payload_json);
        if (!result.verified()) {
          fail("stage " + id + " native transformation NOT authorized: " + result.reason);
          break;
        }
        run.diagnostics.push_back("stage " + id + " authorized by native body verification: " +
                                  result.reason);
      } else {
        const auto cit = avail.find(s.certificate);
        if (cit == avail.end()) {
          fail("stage " + id + " requires certificate artifact " + s.certificate +
               " but none is present; refused");
          break;
        }
        if (cit->second.type != "certificate") {
          fail("stage " + id + " artifact " + s.certificate + " has type '" +
               cit->second.type + "', not 'certificate'; refused");
          break;
        }

        StrictArtifact tgt_view;
        tgt_view.id = ob.target_artifact;
        tgt_view.type = s.output_types.at(ob.target_artifact);
        tgt_view.payload_json = tgt->second.payload_json;
        const ReplayResult rr = replay_artifact_terms(
            ob, s.id, p.binding_model, src->second, tgt_view, cit->second);
        if (!rr.verified()) {
          fail("stage " + id + " transformation NOT authorized: certificate " +
               s.certificate + " rejected (" + rr.reason +
               "); unverified transformation not propagated");
          break;
        }
        cert_prov = cit->second.provenance;
        run.replayed[s.id] = ob.domain;
        run.diagnostics.push_back("stage " + id + " authorized: " + rr.reason);
      }
      run.discharged.emplace(s.id, ob);
    }

    // (5) publish with executor-recomputed content hash + provenance.
    std::vector<std::pair<std::string, EntityId>> ins;
    for (const auto &n : s.needs) ins.emplace_back(n, avail.at(n).provenance);
    if (!s.certificate.empty() && s.proof_required) ins.emplace_back("@certificate", cert_prov);
    std::sort(ins.begin(), ins.end());
    for (const auto &name : s.produces) {
      const Artifact &a = out.by_name.at(name);
      StrictArtifact sa;
      sa.id = name;
      sa.type = s.output_types.at(name);
      sa.payload_json = a.payload_json;
      sa.producer = s.id;
      sa.content_hash = content_hash_of(sa.type, sa.payload_json);
      sa.inputs = ins;
      sa.provenance = provenance_seal(sa.producer, sa.type, sa.payload_json, ins);
      sa.verified_flag = a.verified; // recorded, never consulted
      sa.proof_required = s.proof_required;
      sa.proof_authorized = s.proof_required; // proof stages publish only the checked target
      sa.certificate = s.proof_required ? cert_prov : 0;
      avail[name] = std::move(sa);
    }
  }

  run.ok = !failed;
  run.artifacts = std::move(avail);
  return run;
}

inline StrictRun execute_strict_text(std::string_view text, StrictRunner runner,
                                     StrictResolver resolver) {
  StrictParse pr = parse_strict_pipeline(text);
  if (!pr.ok) {
    StrictRun run;
    for (const auto &e : pr.errors) run.diagnostics.push_back("pipeline refused: " + e);
    return run;
  }
  return execute_strict(pr.pipeline, std::move(runner), std::move(resolver));
}

} // namespace strict

}} // namespace dynamo::sem::a10
#endif // DYNAMO_PIPELINE_HPP
