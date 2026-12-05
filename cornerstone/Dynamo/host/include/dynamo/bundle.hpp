#ifndef DYNAMO_BUNDLE_HPP
#define DYNAMO_BUNDLE_HPP
// W08 -- versioned multi-artifact certificate bundles, offline replay and the
// seven outcome classes.
//
// Header-only C++20. Consumes `dynamo/pipeline.hpp` READ-ONLY: a bundle is
// derived from a `strict::StrictRun` and replay never re-runs a stage, it
// re-executes the recorded witness against the recorded artifacts.
//
// Protocol: `dynamo.certificate-bundle/v1`, `version: 1`.
//
// A bundle carries
//   * `inputs`      -- the original documents, byte-exact (a payload string is
//                      carried with JSON escaping only; bytes >= 0x20 are never
//                      transformed),
//   * `order`       -- the stage graph that actually ran, in execution order,
//   * `stages`      -- per stage: obligation, evidence scheme, verdict, producer,
//                      source/target artifacts, certificate artifact, rules,
//                      evidence digest,
//   * `artifacts`   -- per artifact: stable ID, content hash, provenance seal,
//                      producer, the IDs it was derived from, recorded outcome,
//   * `trust`       -- explicit, recorded trust decisions (see the rule below),
//   * `summary`     -- counts per outcome class (all seven keys always present).
//
// IDENTITY RULE (also in docs/22-certificate-bundles.md):
//   artifact.id   = stable_id("dynamo.bundle-artifact/v1|" + name + "|" + type +
//                              "|" + payload)
//   content_hash  = strict::content_hash_of(type, payload)
// Two artifacts with equal (name, type, payload) therefore collide BY IDENTITY:
// that collision is intentional and is what makes re-export byte-identical. Two
// artifacts with equal (type, payload) but different names share a
// `content_hash` and differ in `id`: content identity is not artifact identity.
// Unequal payloads never share an `id`; `import_bundle` recomputes every id,
// content hash and provenance seal and REFUSES a mismatch, so a bundle cannot
// claim either kind of collision.
//
// CANONICAL ENCODING: object keys are sorted bytewise, integers are written in
// shortest decimal form, arrays are emitted in the order the model keeps them
// (semantic sets are sorted: `inputs`, `artifacts`, `stages[].needs`,
// `artifacts[].derived_from`, `rules`, `domain.variables`; execution order is
// kept only in `order`), and no field depends on the wall clock, the locale or
// the process. Two bundles describing the same run serialise byte-identically.
// `import_bundle` re-serialises the parsed model and refuses any input whose
// bytes differ from the canonical form (code `bundle.not-canonical`), which is
// what makes a non-canonical number such as `01` a refusal.
//
// OUTCOME RULE (normative):
//   Only `Outcome::Proved` may ever satisfy a dependent obligation. `Trusted`
//   requires an explicit, recorded trust decision (`TrustDecision` with
//   decision "accepted") naming the stage or artifact; absent that record a
//   trusted claim is downgraded and cannot authorize anything. `Sampled`,
//   `Disproved`, `Unsupported`, `BudgetExhausted` and `Malformed` never
//   authorize. A solver timeout, an exhausted budget, a missing solver, a
//   sampled check, a trusted native hook and a truncated certificate all map
//   into these classes explicitly (`from_verdict`, `from_replay`,
//   `from_strict_replay`, `from_payload_verdict`, `from_analysis`, `from_truth`,
//   `from_synthesis`, `from_discharge`) -- never into `Proved`.

#include <dynamo/certificate.hpp>
#include <dynamo/payload_verification.hpp>
#include <dynamo/pipeline.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <initializer_list>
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
namespace a10 {
namespace bundle {

// ---------------------------------------------------------------------------
// 0. Protocol identity
// ---------------------------------------------------------------------------
inline constexpr const char *kProtocol = "dynamo.certificate-bundle/v1";
inline constexpr const char *kReportProtocol = "dynamo.certificate-bundle-report/v1";
inline constexpr long long kVersion = 1;
inline constexpr const char *kProducerName = "dynamo-bundle";
inline constexpr const char *kProducerVersion = "0.1+corrective/w08";

// Bounds. Every one of them is a refusal, not a truncation.
inline constexpr std::size_t kMaxBundleBytes = 8u << 20;
inline constexpr std::size_t kMaxArtifacts = 4096;
inline constexpr std::size_t kMaxInputs = 4096;
inline constexpr std::size_t kMaxStages = 4096;
inline constexpr unsigned kMaxJsonDepth = 64;
// Exhaustive offline replay bound, identical to strict::kMaxDomainBits so a
// bundle cannot widen (or narrow) the domain the executor used.
inline constexpr unsigned kMaxOfflineBits = 20;
inline constexpr unsigned long long kMaxOfflineAssignments = 1ULL << 20;

// ---------------------------------------------------------------------------
// 1. The seven outcome classes
// ---------------------------------------------------------------------------
// `proved`          an obligation was discharged and re-derived from the
//                   recorded evidence; the ONLY authorizing outcome.
// `trusted`         a claim accepted under an explicit, recorded trust decision
//                   (native hook, declared assumption). Never proof.
// `sampled`         evidence from one execution / a completed analysis /
//                   finding a candidate: evidence, not proof.
// `disproved`       a refutation exists: a counterexample, a trap where the
//                   claim required totality, or a differing coefficient.
// `unsupported`     the claim is outside the fragment this checker can decide
//                   (effectful witness, unknown scheme, missing solver).
// `budget-exhausted` a solver timeout, an exceeded work/domain budget, or a
//                   partially completed analysis: "unknown" is never `proved`.
// `malformed`       the record itself is corrupt: bad JSON, wrong protocol or
//                   version, dangling reference, id/hash mismatch, truncated
//                   certificate.
enum class Outcome {
  Proved,
  Trusted,
  Sampled,
  Disproved,
  Unsupported,
  BudgetExhausted,
  Malformed
};

inline constexpr std::array<Outcome, 7> kAllOutcomes{
    Outcome::Proved,       Outcome::Trusted,        Outcome::Sampled,
    Outcome::Disproved,    Outcome::Unsupported,    Outcome::BudgetExhausted,
    Outcome::Malformed};

inline constexpr std::size_t outcome_index(Outcome o) {
  switch (o) {
  case Outcome::Proved: return 0;
  case Outcome::Trusted: return 1;
  case Outcome::Sampled: return 2;
  case Outcome::Disproved: return 3;
  case Outcome::Unsupported: return 4;
  case Outcome::BudgetExhausted: return 5;
  case Outcome::Malformed: return 6;
  }
  return 6;
}

// Canonical JSON spelling: lowercase with hyphens.
inline std::string_view to_string(Outcome o) {
  switch (o) {
  case Outcome::Proved: return "proved";
  case Outcome::Trusted: return "trusted";
  case Outcome::Sampled: return "sampled";
  case Outcome::Disproved: return "disproved";
  case Outcome::Unsupported: return "unsupported";
  case Outcome::BudgetExhausted: return "budget-exhausted";
  case Outcome::Malformed: return "malformed";
  }
  return "malformed";
}

inline std::optional<Outcome> outcome_from_string(std::string_view s) {
  for (Outcome o : kAllOutcomes)
    if (to_string(o) == s) return o;
  return std::nullopt;
}

// The authorization rule, stated once.
inline constexpr bool may_authorize(Outcome o) { return o == Outcome::Proved; }
// `Trusted` may only ever be honoured together with a recorded decision.
inline constexpr bool needs_trust_record(Outcome o) {
  return o == Outcome::Trusted;
}
// Severity used to *downgrade* a dependent claim: the worst input wins.
inline constexpr unsigned severity(Outcome o) {
  switch (o) {
  case Outcome::Proved: return 0;
  case Outcome::Trusted: return 1;
  case Outcome::Sampled: return 2;
  case Outcome::Unsupported: return 3;
  case Outcome::BudgetExhausted: return 4;
  case Outcome::Disproved: return 5;
  case Outcome::Malformed: return 6;
  }
  return 6;
}

// ---------------------------------------------------------------------------
// 2. Total, documented mappings into the seven classes
// ---------------------------------------------------------------------------
// No `default:` anywhere below: adding an enumerator is a compile-time warning
// (`-Wswitch`) and a test-time failure (`bundle_replay_test.cpp` enumerates
// every value of every input enumeration).
inline Outcome from_verdict(sem::Verdict v) {
  switch (v) {
  case sem::Verdict::Proved: return Outcome::Proved;
  case sem::Verdict::Certified: return Outcome::Proved; // proof-grade
  case sem::Verdict::Disproved: return Outcome::Disproved;
  case sem::Verdict::Unknown: return Outcome::BudgetExhausted; // timeout/budget
  case sem::Verdict::Conditional: return Outcome::Trusted;
  case sem::Verdict::TrustedAssumption: return Outcome::Trusted;
  case sem::Verdict::Error: return Outcome::Malformed;
  }
  return Outcome::Malformed;
}

inline Outcome from_replay(sem::cert::ReplayStatus s) {
  switch (s) {
  case sem::cert::ReplayStatus::Proved: return Outcome::Proved;
  case sem::cert::ReplayStatus::Disproved: return Outcome::Disproved;
  case sem::cert::ReplayStatus::Unknown: return Outcome::BudgetExhausted;
  case sem::cert::ReplayStatus::Error: return Outcome::Malformed;
  }
  return Outcome::Malformed;
}

inline Outcome from_strict_replay(strict::ReplayStatus s) {
  switch (s) {
  case strict::ReplayStatus::Verified: return Outcome::Proved;
  case strict::ReplayStatus::Rejected: return Outcome::Disproved;
  case strict::ReplayStatus::Unsupported: return Outcome::Unsupported;
  // Appended by the replay-scheme cross-check (W04): budget exhaustion and an
  // over-large domain are 'unknown', never a malformed certificate. Mapping
  // them to Malformed would accuse a well-formed certificate of corruption.
  case strict::ReplayStatus::Unknown: return Outcome::BudgetExhausted;
  }
  return Outcome::Malformed;
}

inline Outcome from_payload_verdict(payload_verification::Verdict v) {
  switch (v) {
  case payload_verification::Verdict::proved: return Outcome::Proved;
  case payload_verification::Verdict::disproved: return Outcome::Disproved;
  case payload_verification::Verdict::unknown: return Outcome::Unsupported;
  }
  return Outcome::Malformed;
}

// A completed analysis yields facts, not a discharged obligation => sampled.
inline Outcome from_analysis(sem::AnalysisStatus s) {
  switch (s) {
  case sem::AnalysisStatus::Complete: return Outcome::Sampled;
  case sem::AnalysisStatus::Partial: return Outcome::BudgetExhausted;
  case sem::AnalysisStatus::Unknown: return Outcome::BudgetExhausted;
  case sem::AnalysisStatus::Error: return Outcome::Malformed;
  }
  return Outcome::Malformed;
}

inline Outcome from_truth(sem::Truth t) {
  switch (t) {
  case sem::Truth::Satisfied: return Outcome::Sampled;
  case sem::Truth::Violated: return Outcome::Disproved;
  case sem::Truth::Unknown: return Outcome::BudgetExhausted;
  }
  return Outcome::Malformed;
}

inline Outcome from_synthesis(sem::SynthesisStatus s) {
  switch (s) {
  case sem::SynthesisStatus::Found: return Outcome::Sampled; // a candidate
  case sem::SynthesisStatus::Exhausted: return Outcome::BudgetExhausted;
  case sem::SynthesisStatus::Unknown: return Outcome::BudgetExhausted;
  case sem::SynthesisStatus::Error: return Outcome::Malformed;
  }
  return Outcome::Malformed;
}

// The six situations the completion item names explicitly.
enum class Discharge {
  Discharged,           // the obligation was re-derived here => proved
  Refuted,              // a counterexample exists => disproved
  MissingSolver,        // no discharge mechanism available => unsupported
  Timeout,              // budget/time exhausted => budget-exhausted
  SampledCheck,         // one execution / sampled inputs => sampled
  TrustedHook,          // accepted native hook => trusted (needs a decision)
  TruncatedCertificate  // evidence cut short / corrupt => malformed
};

inline Outcome from_discharge(Discharge d) {
  switch (d) {
  case Discharge::Discharged: return Outcome::Proved;
  case Discharge::Refuted: return Outcome::Disproved;
  case Discharge::MissingSolver: return Outcome::Unsupported;
  case Discharge::Timeout: return Outcome::BudgetExhausted;
  case Discharge::SampledCheck: return Outcome::Sampled;
  case Discharge::TrustedHook: return Outcome::Trusted;
  case Discharge::TruncatedCertificate: return Outcome::Malformed;
  }
  return Outcome::Malformed;
}

// ---------------------------------------------------------------------------
// 3. Canonical JSON and stable IDs
// ---------------------------------------------------------------------------
namespace detail {

// Bytewise key-sorted, whitespace-free, integer-canonical serialisation. This
// is the only writer used for bundle bytes, so export/import/re-export agree.
inline std::string canonical(const json::J &j) {
  switch (j.k) {
  case json::J::K::Null: return "null";
  case json::J::K::Bool: return j.b ? "true" : "false";
  case json::J::K::Int: return std::to_string(j.i);
  case json::J::K::Str: return "\"" + json::escape(j.s) + "\"";
  case json::J::K::Arr: {
    std::string r = "[";
    for (std::size_t i = 0; i < j.arr.size(); ++i)
      r += (i ? "," : "") + canonical(j.arr[i]);
    return r + "]";
  }
  case json::J::K::Obj: {
    std::vector<const std::pair<std::string, json::J> *> kv;
    kv.reserve(j.obj.size());
    for (const auto &p : j.obj) kv.push_back(&p);
    std::sort(kv.begin(), kv.end(),
              [](const auto *a, const auto *b) { return a->first < b->first; });
    std::string r = "{";
    for (std::size_t i = 0; i < kv.size(); ++i)
      r += (i ? "," : "") + std::string("\"") + json::escape(kv[i]->first) +
           "\":" + canonical(kv[i]->second);
    return r + "}";
  }
  }
  return "null";
}

inline unsigned json_depth(const json::J &j) {
  unsigned d = 0;
  if (j.k == json::J::K::Obj) {
    for (const auto &p : j.obj) d = std::max(d, json_depth(p.second));
    return d + 1;
  }
  if (j.k == json::J::K::Arr) {
    for (const auto &e : j.arr) d = std::max(d, json_depth(e));
    return d + 1;
  }
  return 1;
}

// json::parse keeps duplicate keys in document order; canonical() would merge
// them, so duplicates are found before any canonicalisation.
inline bool duplicate_key(const json::J &j, std::string &where) {
  if (j.k == json::J::K::Obj) {
    std::set<std::string> seen;
    for (const auto &p : j.obj) {
      if (!seen.insert(p.first).second) {
        where = p.first;
        return true;
      }
      std::string inner;
      if (duplicate_key(p.second, inner)) {
        where = p.first + "." + inner;
        return true;
      }
    }
  } else if (j.k == json::J::K::Arr) {
    for (const auto &e : j.arr) {
      std::string inner;
      if (duplicate_key(e, inner)) {
        where = inner;
        return true;
      }
    }
  }
  return false;
}

inline json::J JObj() { return json::J::O(); }
inline json::J JArr() { return json::J::A(); }
inline json::J JStr(std::string v) { return json::J::S(std::move(v)); }
inline json::J JInt(long long v) { return json::J::I(v); }
inline json::J JBool(bool v) { return json::J::B(v); }
// 64-bit unsigned digests are carried as canonical decimal STRINGS: json::J
// stores signed 64-bit integers, and a mis-signed hash would not round-trip.
inline json::J JId(std::uint64_t v) { return json::J::S(std::to_string(v)); }

inline bool get_string(const json::J &o, const char *key, std::string &out,
                       bool required, std::string &missing) {
  const json::J *v = o.get(key);
  if (!v) {
    if (required) missing = key;
    return false;
  }
  if (v->k != json::J::K::Str) {
    missing = std::string(key) + " (not a string)";
    return false;
  }
  out = v->s;
  return true;
}
inline bool get_bool(const json::J &o, const char *key, bool &out, bool required,
                     std::string &missing) {
  const json::J *v = o.get(key);
  if (!v) {
    if (required) missing = key;
    return false;
  }
  if (v->k != json::J::K::Bool) {
    missing = std::string(key) + " (not a boolean)";
    return false;
  }
  out = v->b;
  return true;
}
inline bool parse_id(std::string_view text, std::uint64_t &out) {
  if (text.empty() || text.size() > 20) return false;
  std::uint64_t acc = 0;
  for (char ch : text) {
    if (ch < '0' || ch > '9') return false;
    const std::uint64_t digit = static_cast<std::uint64_t>(ch - '0');
    if (acc > (UINT64_MAX - digit) / 10) return false;
    acc = acc * 10 + digit;
  }
  out = acc;
  return true;
}

} // namespace detail

// Artifact identity: (name, type, payload). Documented collision rule above.
inline std::uint64_t artifact_id_of(std::string_view name, std::string_view type,
                                    std::string_view payload) {
  return stable_id(std::string("dynamo.bundle-artifact/v1|") + std::string(name) +
                   "|" + std::string(type) + "|" + std::string(payload));
}
inline std::string artifact_id_text(std::string_view name, std::string_view type,
                                    std::string_view payload) {
  return std::to_string(artifact_id_of(name, type, payload));
}
// Content identity: (type, payload). Equal payloads collide intentionally here.
inline std::uint64_t content_hash_of(std::string_view type,
                                     std::string_view payload) {
  return strict::content_hash_of(std::string(type), std::string(payload));
}

// ---------------------------------------------------------------------------
// 4. The bundle model
// ---------------------------------------------------------------------------
struct Refusal {
  std::string code, detail;
  bool ok() const { return code.empty(); }
};

// One original document, byte-exact. `payload` is carried with JSON escaping
// only; every byte >= 0x20 survives unchanged and bytes < 0x20 are escaped.
struct InputDoc {
  std::string name, type, payload;
};

struct StageRecord {
  std::string id;          // stage id (also its producer identity)
  std::string obligation;  // obligation id, empty when none was declared
  std::string kind;        // obligation kind ("equivalence", "native" ...)
  std::string scheme;      // evidence scheme ("exhaustive-bitvector", ...)
  std::string producer;    // == id; recorded explicitly for machine readers
  std::string source;      // artifact the obligation is about
  std::string target;      // artifact the stage produced under the obligation
  std::string certificate; // certificate artifact name, empty for native stages
  std::string evidence;    // recorded evidence digest (corruption detector)
  std::string detail;      // recorded reason, free text
  std::vector<std::string> needs, produces, rules;
  std::vector<std::string> variables;  // obligation domain variables
  unsigned width = 0;                  // obligation domain width, 0 = none
  Outcome recorded = Outcome::Sampled;

  strict::Domain domain() const {
    strict::Domain d;
    d.width = width;
    d.variables = variables;
    return d;
  }
  bool has_obligation() const { return !obligation.empty(); }
};

// One artifact, with the IDs it was derived from. `name` is the pipeline
// artifact name; `@certificate` is the synthetic dependency on the authorizing
// certificate, exactly as `strict::execute_strict` records it.
struct DependencyRecord {
  std::string name, id;
  std::uint64_t provenance = 0;
};

struct ArtifactRecord {
  std::string id;      // (name, type, payload) identity, canonical decimal
  std::string name, type, payload, producer;
  std::uint64_t content_hash = 0;
  std::uint64_t provenance = 0;
  std::vector<DependencyRecord> derived_from; // sorted by name
  bool proof_required = false;
  bool authorized = false;
  Outcome recorded = Outcome::Sampled;
};

// An explicit, recorded trust decision. `decision` must be "accepted"; anything
// else is a refusal, because a bundle may not carry a half-made decision.
struct TrustDecision {
  std::string subject; // stage id or artifact name
  std::string decision = "accepted";
  std::string reason;
  std::string by;
};

struct Bundle {
  std::string producer_name = kProducerName;
  std::string producer_version = kProducerVersion;
  std::string pipeline;
  std::vector<std::string> order;
  std::vector<InputDoc> inputs;
  std::vector<StageRecord> stages;
  std::vector<ArtifactRecord> artifacts;
  std::vector<TrustDecision> trust;

  json::J to_json() const;
  std::string canonical() const { return detail::canonical(to_json()); }
  json::J summary_json() const;
  std::array<std::size_t, 7> summary() const {
    std::array<std::size_t, 7> n{};
    for (const auto &a : artifacts) ++n[outcome_index(a.recorded)];
    return n;
  }
  const ArtifactRecord *artifact(std::string_view name) const {
    for (const auto &a : artifacts)
      if (a.name == name) return &a;
    return nullptr;
  }
  const StageRecord *stage(std::string_view id) const {
    for (const auto &s : stages)
      if (s.id == id) return &s;
    return nullptr;
  }
  // A trust decision exists for exactly this subject, with decision "accepted".
  bool trusted_subject(std::string_view subject) const {
    for (const auto &t : trust)
      if (t.subject == subject && t.decision == "accepted") return true;
    return false;
  }
};

inline void push_str_array(json::J &o, const char *key,
                           const std::vector<std::string> &v) {
  json::J a = json::J::A();
  for (const auto &x : v) a.arr.push_back(json::J::S(x));
  o.obj.emplace_back(key, std::move(a));
}

inline json::J Bundle::summary_json() const {
  json::J s = json::J::O();
  const auto n = summary();
  for (Outcome o : kAllOutcomes)
    s.obj.emplace_back(std::string(to_string(o)),
                       json::J::I(static_cast<long long>(n[outcome_index(o)])));
  return s;
}

inline json::J Bundle::to_json() const {
  json::J root = json::J::O();
  root.obj.emplace_back("protocol", json::J::S(kProtocol));
  root.obj.emplace_back("version", json::J::I(kVersion));
  json::J prod = json::J::O();
  prod.obj.emplace_back("name", json::J::S(producer_name));
  prod.obj.emplace_back("version", json::J::S(producer_version));
  root.obj.emplace_back("producer", std::move(prod));
  root.obj.emplace_back("pipeline", json::J::S(pipeline));

  json::J ord = json::J::A();
  for (const auto &s : order) ord.arr.push_back(json::J::S(s));
  root.obj.emplace_back("order", std::move(ord));

  json::J in = json::J::A();
  for (const auto &i : inputs) {
    json::J e = json::J::O();
    e.obj.emplace_back("name", json::J::S(i.name));
    e.obj.emplace_back("type", json::J::S(i.type));
    e.obj.emplace_back("payload", json::J::S(i.payload));
    e.obj.emplace_back("content_hash",
                       json::J::S(std::to_string(content_hash_of(i.type, i.payload))));
    in.arr.push_back(std::move(e));
  }
  root.obj.emplace_back("inputs", std::move(in));

  json::J st = json::J::A();
  for (const auto &s : stages) {
    json::J e = json::J::O();
    e.obj.emplace_back("id", json::J::S(s.id));
    e.obj.emplace_back("producer", json::J::S(s.producer.empty() ? s.id : s.producer));
    e.obj.emplace_back("obligation", json::J::S(s.obligation));
    e.obj.emplace_back("kind", json::J::S(s.kind));
    e.obj.emplace_back("scheme", json::J::S(s.scheme));
    e.obj.emplace_back("source", json::J::S(s.source));
    e.obj.emplace_back("target", json::J::S(s.target));
    e.obj.emplace_back("certificate", json::J::S(s.certificate));
    e.obj.emplace_back("evidence", json::J::S(s.evidence));
    e.obj.emplace_back("detail", json::J::S(s.detail));
    e.obj.emplace_back("outcome", json::J::S(std::string(to_string(s.recorded))));
    push_str_array(e, "needs", s.needs);
    push_str_array(e, "produces", s.produces);
    push_str_array(e, "rules", s.rules);
    if (!s.variables.empty() || s.width) {
      json::J d = json::J::O();
      d.obj.emplace_back("width", json::J::I(static_cast<long long>(s.width)));
      push_str_array(d, "variables", s.variables);
      e.obj.emplace_back("domain", std::move(d));
    }
    st.arr.push_back(std::move(e));
  }
  root.obj.emplace_back("stages", std::move(st));

  json::J ar = json::J::A();
  for (const auto &a : artifacts) {
    json::J e = json::J::O();
    e.obj.emplace_back("id", json::J::S(a.id));
    e.obj.emplace_back("name", json::J::S(a.name));
    e.obj.emplace_back("type", json::J::S(a.type));
    e.obj.emplace_back("payload", json::J::S(a.payload));
    e.obj.emplace_back("producer", json::J::S(a.producer));
    e.obj.emplace_back("content_hash", json::J::S(std::to_string(a.content_hash)));
    e.obj.emplace_back("provenance", json::J::S(std::to_string(a.provenance)));
    json::J deps = json::J::A();
    for (const auto &d : a.derived_from) {
      json::J de = json::J::O();
      de.obj.emplace_back("name", json::J::S(d.name));
      de.obj.emplace_back("id", json::J::S(d.id));
      de.obj.emplace_back("provenance", json::J::S(std::to_string(d.provenance)));
      deps.arr.push_back(std::move(de));
    }
    e.obj.emplace_back("derived_from", std::move(deps));
    e.obj.emplace_back("proof_required", json::J::B(a.proof_required));
    e.obj.emplace_back("authorized", json::J::B(a.authorized));
    e.obj.emplace_back("outcome", json::J::S(std::string(to_string(a.recorded))));
    ar.arr.push_back(std::move(e));
  }
  root.obj.emplace_back("artifacts", std::move(ar));

  json::J tr = json::J::A();
  for (const auto &t : trust) {
    json::J e = json::J::O();
    e.obj.emplace_back("subject", json::J::S(t.subject));
    e.obj.emplace_back("decision", json::J::S(t.decision));
    e.obj.emplace_back("reason", json::J::S(t.reason));
    e.obj.emplace_back("by", json::J::S(t.by));
    tr.arr.push_back(std::move(e));
  }
  root.obj.emplace_back("trust", std::move(tr));
  root.obj.emplace_back("summary", summary_json());
  return root;
}

// ---------------------------------------------------------------------------
// 5. Export from a strict run
// ---------------------------------------------------------------------------
namespace detail {

// The declared formal semantics of an artifact payload. A bundle binds proof
// obligations to THIS term, never to a producer-supplied hash.
inline bool payload_semantics(const std::string &payload, SemExpr &out,
                              std::string &why) {
  why.clear();
  json::J j;
  try {
    j = json::parse(payload);
  } catch (...) {
    why = "payload is not JSON";
    return false;
  }
  if (j.k != json::J::K::Obj) {
    why = "payload is not a JSON object";
    return false;
  }
  const json::J *sm = j.get("semantics");
  if (!sm || sm->k != json::J::K::Str || sm->s.empty()) {
    why = "payload declares no formal 'semantics' term";
    return false;
  }
  try {
    out = sexp_to_expr(sm->s);
  } catch (const std::exception &e) {
    why = std::string("payload 'semantics' is not a valid term: ") + e.what();
    return false;
  } catch (...) {
    why = "payload 'semantics' is not a valid term";
    return false;
  }
  return true;
}

// A read-only view of a recorded replay certificate. Parsing is strict: every
// field the replay reads must be present with its declared type.
struct CertView {
  std::string protocol, version, obligation, kind, verdict, solver, evidence;
  std::string lhs, rhs;
  std::vector<std::string> rules, variables;
  unsigned width = 0;
  std::uint64_t source_hash = 0, target_hash = 0;
};

inline bool parse_cert_view(const std::string &payload, CertView &v,
                            std::string &why) {
  why.clear();
  json::J j;
  try {
    j = json::parse(payload);
  } catch (const std::exception &e) {
    why = std::string("certificate payload is not JSON: ") + e.what();
    return false;
  } catch (...) {
    why = "certificate payload is not JSON";
    return false;
  }
  if (j.k != json::J::K::Obj) {
    why = "certificate payload is not a JSON object";
    return false;
  }
  std::string missing;
  if (!get_string(j, "protocol", v.protocol, true, missing) ||
      !get_string(j, "version", v.version, true, missing) ||
      !get_string(j, "obligation", v.obligation, true, missing) ||
      !get_string(j, "kind", v.kind, true, missing) ||
      !get_string(j, "verdict", v.verdict, true, missing) ||
      !get_string(j, "solver", v.solver, true, missing) ||
      !get_string(j, "evidence", v.evidence, true, missing)) {
    why = "certificate field '" + missing + "' is missing or mistyped";
    return false;
  }
  const json::J *sh = j.get("source_hash");
  const json::J *th = j.get("target_hash");
  if (!sh || sh->k != json::J::K::Int || !th || th->k != json::J::K::Int) {
    why = "certificate source_hash/target_hash are missing or not integers";
    return false;
  }
  v.source_hash = static_cast<std::uint64_t>(sh->i);
  v.target_hash = static_cast<std::uint64_t>(th->i);
  const json::J *dom = j.get("domain");
  if (!dom || dom->k != json::J::K::Obj) {
    why = "certificate 'domain' is missing or not an object";
    return false;
  }
  const json::J *w = dom->get("width");
  if (!w || w->k != json::J::K::Int || w->i < 1 || w->i > 64) {
    why = "certificate domain 'width' is missing or outside [1,64]";
    return false;
  }
  v.width = static_cast<unsigned>(w->i);
  const std::vector<json::J> *vars = dom->array("variables");
  if (!vars) {
    why = "certificate domain 'variables' is missing or not an array";
    return false;
  }
  for (const auto &x : *vars) {
    if (x.k != json::J::K::Str) {
      why = "certificate domain variable is not a string";
      return false;
    }
    v.variables.push_back(x.s);
  }
  const json::J *rep = j.get("replay");
  if (!rep || rep->k != json::J::K::Obj) {
    why = "certificate carries no 'replay' witness";
    return false;
  }
  if (!get_string(*rep, "scheme", v.solver, true, missing) ||
      !get_string(*rep, "lhs", v.lhs, true, missing) ||
      !get_string(*rep, "rhs", v.rhs, true, missing)) {
    why = "certificate replay field '" + missing + "' is missing or mistyped";
    return false;
  }
  if (const std::vector<json::J> *rules = j.array("rules"))
    for (const auto &x : *rules)
      if (x.k == json::J::K::Str) v.rules.push_back(x.s);
  return true;
}

} // namespace detail

// Derived execution order over the run's producers (only used when the run
// carries none). Kahn over artifact dependencies, deterministic tie-break.
inline bool topological_stages(const strict::StrictRun &run,
                               std::vector<std::string> &order) {
  std::map<std::string, std::string> producer_of;
  std::map<std::uint64_t, std::string> owner_of_provenance;
  for (const auto &kv : run.artifacts) {
    producer_of.emplace(kv.first, kv.second.producer);
    owner_of_provenance.emplace(kv.second.provenance, kv.first);
  }
  std::map<std::string, std::set<std::string>> adj;
  std::map<std::string, int> indeg;
  for (const auto &kv : run.artifacts) indeg.emplace(kv.second.producer, 0);
  for (auto &kv : adj) (void)kv;
  for (const auto &kv : run.artifacts) {
    for (const auto &dep : kv.second.inputs) {
      std::string from = dep.first;
      if (from == "@certificate") {
        const auto it = owner_of_provenance.find(dep.second);
        if (it == owner_of_provenance.end()) return false;
        from = it->second;
      }
      const auto pit = producer_of.find(from);
      if (pit == producer_of.end()) return false;
      if (pit->second == kv.second.producer) continue;
      if (adj[pit->second].insert(kv.second.producer).second)
        indeg[kv.second.producer] += 1;
    }
  }
  std::set<std::string> ready;
  for (const auto &kv : indeg)
    if (kv.second == 0) ready.insert(kv.first);
  order.clear();
  while (!ready.empty()) {
    const std::string cur = *ready.begin();
    ready.erase(ready.begin());
    order.push_back(cur);
    for (const auto &to : adj[cur])
      if (--indeg[to] == 0) ready.insert(to);
  }
  return order.size() == indeg.size();
}

struct ExportOptions {
  std::string producer_name = kProducerName;
  std::string producer_version = kProducerVersion;
  std::string pipeline;             // pipeline name, recorded verbatim
  std::vector<InputDoc> inputs;     // byte-exact originals
  std::vector<TrustDecision> trust; // explicit decisions the producer records
};

struct ExportResult {
  bool ok = false;
  Refusal refusal;
  std::string text;
};

// Builds a bundle from a completed strict run. Every artifact is re-audited:
// its id, content hash and provenance seal must recompute, every dependency
// must resolve, a proof-required artifact must have actually been authorized,
// and a recorded certificate must still bind the exact artifacts it is filed
// against. Anything else is a refusal -- export never repairs a run.
inline ExportResult try_export_bundle(const strict::StrictRun &run,
                                      const ExportOptions &opts = {}) {
  ExportResult res;
  auto refuse = [&](std::string code, std::string detail) {
    res.ok = false;
    res.refusal.code = std::move(code);
    res.refusal.detail = std::move(detail);
    return res;
  };

  if (opts.producer_name.empty())
    return refuse("bundle.missing-producer", "the bundle names no producer");
  if (!run.ok)
    return refuse("bundle.run-refused",
                  "the strict run did not complete; a refused run is not a bundle");
  if (run.artifacts.empty())
    return refuse("bundle.no-artifacts", "the strict run published no artifacts");
  if (run.artifacts.size() > kMaxArtifacts)
    return refuse("bundle.too-large", "more than " +
                                          std::to_string(kMaxArtifacts) +
                                          " artifacts");
  if (opts.inputs.size() > kMaxInputs)
    return refuse("bundle.too-large", "more than " + std::to_string(kMaxInputs) +
                                          " inputs");

  // (1) artifact audit.
  for (const auto &kv : run.artifacts) {
    const strict::StrictArtifact &a = kv.second;
    if (a.id != kv.first)
      return refuse("bundle.artifact-inconsistent",
                    "artifact map key '" + kv.first + "' disagrees with id '" + a.id + "'");
    if (!a.consistent())
      return refuse("bundle.artifact-inconsistent",
                    "artifact '" + kv.first +
                        "' fails its own content-hash/provenance recomputation");
    if (a.proof_required && !a.proof_authorized)
      return refuse("bundle.unauthorized-artifact",
                    "artifact '" + kv.first +
                        "' is proof-required but was never proof-authorized");
  }

  // (2) dependency audit: every named input exists at the recorded provenance.
  for (const auto &kv : run.artifacts) {
    for (const auto &dep : kv.second.inputs) {
      if (dep.first == "@certificate") {
        if (kv.second.certificate == 0)
          return refuse("bundle.dangling-input",
                        "artifact '" + kv.first +
                            "' records an @certificate dependency but no certificate");
        bool found = false;
        for (const auto &c : run.artifacts)
          if (c.second.provenance == kv.second.certificate) found = true;
        if (!found)
          return refuse("bundle.dangling-input",
                        "artifact '" + kv.first +
                            "' records an @certificate dependency that is not in the run");
        continue;
      }
      const auto it = run.artifacts.find(dep.first);
      if (it == run.artifacts.end())
        return refuse("bundle.dangling-input",
                      "artifact '" + kv.first + "' names input '" + dep.first +
                          "' which the run never produced");
      if (it->second.provenance != dep.second)
        return refuse("bundle.provenance-mismatch",
                      "artifact '" + kv.first + "' records input '" + dep.first +
                          "' at provenance " + std::to_string(dep.second) +
                          " but the run holds " +
                          std::to_string(it->second.provenance));
    }
  }

  // (3) the stage graph that actually ran.
  // The executed order is the run's order: it is semantically significant and
  // is never re-sorted. Duplicates are folded; an empty order (a hand-built
  // run) is derived from the artifacts' own dependencies.
  std::vector<std::string> order;
  {
    std::set<std::string> seen;
    for (const auto &id : run.order)
      if (seen.insert(id).second) order.push_back(id);
  }
  if (order.empty()) {
    if (!topological_stages(run, order))
      return refuse("bundle.stage-graph",
                    "the run declares no order and its artifact dependencies do "
                    "not form a DAG");
  }
  if (order.size() > kMaxStages)
    return refuse("bundle.too-large", "more than " + std::to_string(kMaxStages) +
                                          " stages");
  std::map<std::string, std::vector<std::string>> produced;
  for (const auto &kv : run.artifacts) produced[kv.second.producer].push_back(kv.first);
  for (auto &kv : produced) std::sort(kv.second.begin(), kv.second.end());
  for (const auto &id : order)
    if (!produced.count(id))
      return refuse("bundle.stage-graph",
                    "stage '" + id + "' ran but recorded no output");
  for (const auto &kv : produced)
    if (std::find(order.begin(), order.end(), kv.first) == order.end())
      return refuse("bundle.stage-graph",
                    "stage '" + kv.first + "' produced artifacts but is absent from the run order");

  {
    std::map<std::string, std::size_t> rank;
    for (std::size_t i = 0; i < order.size(); ++i) rank[order[i]] = i;
    for (const auto &kv : run.artifacts) {
      for (const auto &dep : kv.second.inputs) {
        if (dep.first == "@certificate") continue;
        const auto it = run.artifacts.find(dep.first);
        if (it == run.artifacts.end()) continue; // audited above
        if (rank[it->second.producer] >= rank[kv.second.producer])
          return refuse("bundle.stage-graph",
                        "stage '" + kv.second.producer + "' consumes '" + dep.first +
                            "' from '" + it->second.producer +
                            "' but the recorded order schedules it first");
      }
    }
  }

  Bundle b;
  b.producer_name = opts.producer_name;
  b.producer_version = opts.producer_version;
  b.pipeline = opts.pipeline;
  b.order = order;
  b.inputs = opts.inputs;
  std::sort(b.inputs.begin(), b.inputs.end(),
            [](const InputDoc &x, const InputDoc &y) { return x.name < y.name; });
  for (std::size_t i = 1; i < b.inputs.size(); ++i)
    if (b.inputs[i - 1].name == b.inputs[i].name)
      return refuse("bundle.duplicate-input",
                    "input '" + b.inputs[i].name + "' is declared twice");
  b.trust = opts.trust;
  std::sort(b.trust.begin(), b.trust.end(),
            [](const TrustDecision &x, const TrustDecision &y) {
              return x.subject < y.subject;
            });

  // (4) stage records, evidence and obligation binding.
  for (const auto &id : order) {
    StageRecord st;
    st.id = id;
    st.producer = id;
    st.produces = produced.at(id);
    std::set<std::string> needs;
    const strict::StrictArtifact *proof_art = nullptr;
    for (const auto &name : st.produces) {
      const strict::StrictArtifact &a = run.artifacts.at(name);
      for (const auto &dep : a.inputs)
        if (dep.first != "@certificate") needs.insert(dep.first);
      if (a.proof_required && !proof_art) proof_art = &a;
    }
    st.needs.assign(needs.begin(), needs.end());
    st.recorded = Outcome::Sampled;
    st.scheme = "execution";
    st.detail = "stage ran; no proof obligation recorded";

    if (proof_art) {
      const strict::StrictArtifact *cert = nullptr;
      for (const auto &kv : run.artifacts)
        if (kv.second.type == "certificate" &&
            kv.second.provenance == proof_art->certificate)
          cert = &kv.second;
      if (proof_art->certificate != 0 && !cert)
        return refuse("bundle.evidence-format",
                      "stage '" + id +
                          "' cites a certificate that is not present at that provenance");
      if (cert) {
        st.certificate = cert->id;
        detail::CertView v;
        std::string why;
        if (!detail::parse_cert_view(cert->payload_json, v, why))
          return refuse("bundle.evidence-format", "stage '" + id + "': " + why);
        if (v.protocol != strict::kCertificateProtocol)
          return refuse("bundle.evidence-format",
                        "stage '" + id + "' certificate protocol '" + v.protocol +
                            "' is not " + std::string(strict::kCertificateProtocol));
        Version ver;
        if (!strict::detail::parse_version_strict(v.version, ver))
          return refuse("bundle.evidence-format",
                        "stage '" + id + "' certificate version '" + v.version +
                            "' is malformed");
        const auto verdict = verdict_from_string(v.verdict);
        if (!verdict)
          return refuse("bundle.unknown-outcome",
                        "stage '" + id + "' certificate verdict '" + v.verdict +
                            "' is not a known verdict");
        if (!is_proof_grade(*verdict))
          return refuse("bundle.unauthorized-artifact",
                        "stage '" + id + "' published under a non-proof-grade verdict '" +
                            v.verdict + "'");
        st.obligation = v.obligation;
        st.kind = v.kind;
        st.scheme = v.solver;
        st.rules = v.rules;
        std::sort(st.rules.begin(), st.rules.end());
        st.evidence = v.evidence;
        st.width = v.width;
        st.variables = v.variables;
        std::sort(st.variables.begin(), st.variables.end());
        st.recorded = from_verdict(*verdict);
        st.detail = "recorded " + std::string(to_string(st.recorded)) +
                    " under scheme " + st.scheme;

        std::string dwhy;
        if (!st.domain().well_formed(dwhy))
          return refuse("bundle.evidence-format",
                        "stage '" + id + "' certificate domain: " + dwhy);
        // The digest is a corruption detector only; a forger recomputes it.
        const std::string want = strict::evidence_digest(
            v.obligation, v.kind, v.source_hash, v.target_hash, v.verdict, v.rules,
            st.domain());
        if (want != v.evidence)
          return refuse("bundle.evidence-mismatch",
                        "stage '" + id +
                            "' certificate evidence digest does not match its own fields");

        // Bind the certificate to the artifacts it is filed against: the
        // source must be one of the stage's inputs, the target one of its
        // outputs, and each hash must be the hash of that artifact's declared
        // semantics. Nothing here trusts a producer string.
        bool source_found = false, target_found = false;
        for (const auto &name : st.needs) {
          SemExpr e;
          std::string why2;
          if (!detail::payload_semantics(run.artifacts.at(name).payload_json, e, why2))
            continue;
          if (strict::semantics_hash(expr_to_sexp(e)) == v.source_hash) {
            st.source = name;
            source_found = true;
          }
        }
        for (const auto &name : st.produces) {
          SemExpr e;
          std::string why2;
          if (!detail::payload_semantics(run.artifacts.at(name).payload_json, e, why2))
            continue;
          if (strict::semantics_hash(expr_to_sexp(e)) == v.target_hash) {
            st.target = name;
            target_found = true;
          }
        }
        if (!source_found || !target_found)
          return refuse("bundle.obligation-mismatch",
                        "stage '" + id +
                            "' certificate does not bind a declared input and a "
                            "declared output of the stage");
      } else {
        // No certificate: the only self-contained obligation form is a native
        // body equivalence, re-derived here from the two payloads.
        const strict::StrictArtifact &tgt = run.artifacts.at(st.produces.front());
        const strict::StrictArtifact *src = nullptr;
        for (const auto &name : st.needs) {
          const auto &cand = run.artifacts.at(name);
          if (cand.type == strict::kNativeBodyType && tgt.type == strict::kNativeBodyType)
            src = &cand;
        }
        if (!src) {
          st.recorded = Outcome::Unsupported;
          st.scheme = "none";
          st.detail = "no recorded evidence: neither a certificate nor a native body pair";
        } else {
          st.obligation = "native:" + tgt.id;
          st.kind = strict::kNativeEquivalence;
          st.scheme = "native-body-v1";
          st.source = src->id;
          st.target = tgt.id;
          st.width = 32;
          st.variables = {"x", "y"};
          const auto vr = strict::detail::verify_native_bodies(src->payload_json,
                                                              tgt.payload_json);
          st.recorded = from_strict_replay(vr.status);
          st.detail = "native body verification: " + vr.reason;
          if (!may_authorize(st.recorded))
            return refuse("bundle.unauthorized-artifact",
                          "stage '" + id + "' native equivalence did not re-derive as "
                          "proved: " + vr.reason);
        }
      }
    }
    b.stages.push_back(std::move(st));
  }

  // (5) artifact records.
  for (const auto &kv : run.artifacts) {
    const strict::StrictArtifact &a = kv.second;
    ArtifactRecord r;
    r.name = a.id;
    r.type = a.type;
    r.payload = a.payload_json;
    r.producer = a.producer;
    r.id = artifact_id_text(r.name, r.type, r.payload);
    r.content_hash = content_hash_of(r.type, r.payload);
    r.provenance = a.provenance;
    r.proof_required = a.proof_required;
    for (const auto &dep : a.inputs) {
      DependencyRecord d;
      d.name = dep.first;
      d.provenance = dep.second;
      if (dep.first == "@certificate") {
        for (const auto &c : run.artifacts)
          if (c.second.provenance == dep.second)
            d.id = artifact_id_text(c.second.id, c.second.type, c.second.payload_json);
      } else {
        const auto it = run.artifacts.find(dep.first);
        d.id = artifact_id_text(it->second.id, it->second.type, it->second.payload_json);
      }
      r.derived_from.push_back(std::move(d));
    }
    std::sort(r.derived_from.begin(), r.derived_from.end(),
              [](const DependencyRecord &x, const DependencyRecord &y) {
                return x.name < y.name;
              });
    // The recorded outcome is the verdict of the stage that produced it.
    const StageRecord *prod = b.stage(a.producer);
    r.recorded = prod ? prod->recorded : Outcome::Sampled;
    r.authorized = !r.proof_required || may_authorize(r.recorded);
    b.artifacts.push_back(std::move(r));
  }
  std::sort(b.artifacts.begin(), b.artifacts.end(),
            [](const ArtifactRecord &x, const ArtifactRecord &y) {
              return x.name < y.name;
            });

  res.text = b.canonical();
  if (res.text.size() > kMaxBundleBytes)
    return refuse("bundle.too-large", "the encoded bundle exceeds " +
                                          std::to_string(kMaxBundleBytes) + " bytes");
  res.ok = true;
  return res;
}

// Throwing wrapper. Refusal is a `bundle_export_error` carrying the stable code.
class export_error : public std::runtime_error {
public:
  export_error(std::string code, const std::string &detail)
      : std::runtime_error("bundle export refused [" + code + "]: " + detail),
        code_(std::move(code)) {}
  const std::string &code() const { return code_; }

private:
  std::string code_;
};

inline std::string export_bundle(const strict::StrictRun &run,
                                 const ExportOptions &opts = {}) {
  ExportResult r = try_export_bundle(run, opts);
  if (!r.ok) throw export_error(r.refusal.code, r.refusal.detail);
  return r.text;
}

// ---------------------------------------------------------------------------
// 6. Import and audit
// ---------------------------------------------------------------------------
struct ImportResult {
  bool ok = false;
  Refusal refusal;
  Bundle bundle;
};

namespace detail {

inline bool string_list(const std::vector<json::J> &j,
                        std::vector<std::string> &out, std::string &why) {
  out.clear();
  for (const auto &x : j) {
    if (x.k != json::J::K::Str) {
      why = "must contain only strings";
      return false;
    }
    out.push_back(x.s);
  }
  return true;
}

} // namespace detail

// Refuses malformed bytes with a stable code. The final gate is byte identity
// with the canonical re-serialisation of the parsed model: whitespace, key
// order, array order and number formatting are all part of "canonical".
inline ImportResult import_bundle(std::string_view text) {
  ImportResult res;
  auto refuse = [&](std::string code, std::string detail) {
    res.ok = false;
    res.refusal.code = std::move(code);
    res.refusal.detail = std::move(detail);
    return res;
  };

  if (text.empty()) return refuse("bundle.empty", "the bundle is empty");
  if (text.size() > kMaxBundleBytes)
    return refuse("bundle.too-large",
                  "the bundle exceeds " + std::to_string(kMaxBundleBytes) + " bytes");

  json::J root;
  try {
    root = json::parse(text);
  } catch (const std::exception &e) {
    // The shared JSON reader now refuses a repeated key before this function's
    // own duplicate audit can run. Keep the documented stable code rather than
    // reclassifying a well-identified refusal as generic malformed JSON.
    std::string what = e.what();
    if (what.rfind("duplicate JSON key", 0) == 0)
      return refuse("bundle.duplicate-key", what);
    return refuse("bundle.malformed-json", what);
  } catch (...) {
    return refuse("bundle.malformed-json", "unparseable JSON");
  }
  if (root.k != json::J::K::Obj)
    return refuse("bundle.not-object", "the bundle is not a JSON object");
  if (detail::json_depth(root) > kMaxJsonDepth)
    return refuse("bundle.too-deep", "the bundle nests deeper than " +
                                         std::to_string(kMaxJsonDepth) + " levels");
  std::string dup;
  if (detail::duplicate_key(root, dup))
    return refuse("bundle.duplicate-key", "duplicate object key '" + dup + "'");

  std::string missing, proto;
  if (!detail::get_string(root, "protocol", proto, true, missing))
    return refuse("bundle.missing-field", "field '" + missing + "'");
  if (proto != kProtocol)
    return refuse("bundle.unknown-protocol",
                  "protocol '" + proto + "' is not " + std::string(kProtocol));
  const json::J *ver = root.get("version");
  if (!ver || ver->k != json::J::K::Int)
    return refuse("bundle.missing-field", "field 'version'");
  if (ver->i != kVersion)
    return refuse("bundle.unsupported-version",
                  "bundle version " + std::to_string(ver->i) + " is not " +
                      std::to_string(kVersion));

  const json::J *prod = root.get("producer");
  if (!prod || prod->k != json::J::K::Obj)
    return refuse("bundle.missing-producer", "field 'producer'");
  Bundle b;
  if (!detail::get_string(*prod, "name", b.producer_name, true, missing) ||
      b.producer_name.empty())
    return refuse("bundle.missing-producer",
                  "producer 'name' is missing or empty" +
                      (missing.empty() ? std::string() : " (" + missing + ")"));
  if (!detail::get_string(*prod, "version", b.producer_version, true, missing))
    b.producer_version.clear();

  if (!detail::get_string(root, "pipeline", b.pipeline, true, missing))
    return refuse("bundle.missing-field", "field '" + missing + "'");

  const std::vector<json::J> *ord = root.array("order");
  if (!ord) return refuse("bundle.missing-field", "field 'order'");
  {
    std::string why;
    if (!detail::string_list(*ord, b.order, why))
      return refuse("bundle.field-type", "order " + why);
  }

  const std::vector<json::J> *in = root.array("inputs");
  if (!in) return refuse("bundle.missing-field", "field 'inputs'");
  if (in->size() > kMaxInputs)
    return refuse("bundle.too-large", "more than " + std::to_string(kMaxInputs) +
                                          " inputs");
  for (const auto &e : *in) {
    if (e.k != json::J::K::Obj)
      return refuse("bundle.field-type", "input entry is not an object");
    InputDoc d;
    if (!detail::get_string(e, "name", d.name, true, missing) || d.name.empty())
      return refuse("bundle.missing-field", "input 'name'");
    if (!detail::get_string(e, "type", d.type, true, missing) || d.type.empty())
      return refuse("bundle.missing-field", "input 'type'");
    if (!detail::get_string(e, "payload", d.payload, true, missing))
      return refuse("bundle.missing-field", "input 'payload'");
    std::string ch;
    if (!detail::get_string(e, "content_hash", ch, true, missing))
      return refuse("bundle.missing-field", "input 'content_hash'");
    std::uint64_t h = 0;
    if (!detail::parse_id(ch, h))
      return refuse("bundle.field-type", "input 'content_hash' is not a digest");
    if (h != content_hash_of(d.type, d.payload))
      return refuse("bundle.hash-mismatch",
                    "input '" + d.name + "' content hash does not recompute");
    b.inputs.push_back(std::move(d));
  }

  const std::vector<json::J> *st = root.array("stages");
  if (!st) return refuse("bundle.missing-field", "field 'stages'");
  if (st->size() > kMaxStages)
    return refuse("bundle.too-large", "more than " + std::to_string(kMaxStages) +
                                          " stages");
  for (const auto &e : *st) {
    if (e.k != json::J::K::Obj)
      return refuse("bundle.field-type", "stage entry is not an object");
    StageRecord s;
    if (!detail::get_string(e, "id", s.id, true, missing) || s.id.empty())
      return refuse("bundle.missing-field", "stage 'id'");
    if (!detail::get_string(e, "producer", s.producer, true, missing))
      return refuse("bundle.missing-field", "stage 'producer'");
    if (!detail::get_string(e, "obligation", s.obligation, false, missing))
      return refuse("bundle.field-type", "stage '" + s.id + "' obligation");
    if (!detail::get_string(e, "kind", s.kind, false, missing))
      return refuse("bundle.field-type", "stage '" + s.id + "' kind");
    if (!detail::get_string(e, "scheme", s.scheme, true, missing))
      return refuse("bundle.missing-field", "stage '" + s.id + "' scheme");
    if (!detail::get_string(e, "source", s.source, false, missing))
      return refuse("bundle.field-type", "stage '" + s.id + "' source");
    if (!detail::get_string(e, "target", s.target, false, missing))
      return refuse("bundle.field-type", "stage '" + s.id + "' target");
    if (!detail::get_string(e, "certificate", s.certificate, false, missing))
      return refuse("bundle.field-type", "stage '" + s.id + "' certificate");
    if (!detail::get_string(e, "evidence", s.evidence, false, missing))
      return refuse("bundle.field-type", "stage '" + s.id + "' evidence");
    if (!detail::get_string(e, "detail", s.detail, false, missing))
      return refuse("bundle.field-type", "stage '" + s.id + "' detail");
    std::string outcome;
    if (!detail::get_string(e, "outcome", outcome, true, missing))
      return refuse("bundle.missing-field", "stage '" + s.id + "' outcome");
    const auto o = outcome_from_string(outcome);
    if (!o)
      return refuse("bundle.unknown-outcome",
                    "stage '" + s.id + "' outcome '" + outcome +
                        "' is not one of the seven classes");
    s.recorded = *o;

    const std::vector<json::J> *arr = e.array("needs");
    if (!arr) return refuse("bundle.missing-field", "stage '" + s.id + "' needs");
    {
      std::string why;
      if (!detail::string_list(*arr, s.needs, why))
        return refuse("bundle.field-type", "stage '" + s.id + "' needs " + why);
    }
    arr = e.array("produces");
    if (!arr) return refuse("bundle.missing-field", "stage '" + s.id + "' produces");
    {
      std::string why;
      if (!detail::string_list(*arr, s.produces, why))
        return refuse("bundle.field-type", "stage '" + s.id + "' produces " + why);
    }
    if (const std::vector<json::J> *r = e.array("rules")) {
      std::string why;
      if (!detail::string_list(*r, s.rules, why))
        return refuse("bundle.field-type", "stage '" + s.id + "' rules " + why);
    }
    if (const json::J *d = e.get("domain")) {
      if (d->k != json::J::K::Obj)
        return refuse("bundle.field-type", "stage '" + s.id + "' domain");
      const json::J *w = d->get("width");
      if (!w || w->k != json::J::K::Int || w->i < 0 || w->i > 64)
        return refuse("bundle.field-type", "stage '" + s.id + "' domain width");
      s.width = static_cast<unsigned>(w->i);
      if (const std::vector<json::J> *v = d->array("variables")) {
        std::string why;
        if (!detail::string_list(*v, s.variables, why))
          return refuse("bundle.field-type", "stage '" + s.id + "' domain variables " + why);
      }
    }
    std::sort(s.needs.begin(), s.needs.end());
    std::sort(s.produces.begin(), s.produces.end());
    b.stages.push_back(std::move(s));
  }

  const std::vector<json::J> *ar = root.array("artifacts");
  if (!ar) return refuse("bundle.missing-field", "field 'artifacts'");
  if (ar->size() > kMaxArtifacts)
    return refuse("bundle.too-large", "more than " + std::to_string(kMaxArtifacts) +
                                          " artifacts");
  for (const auto &e : *ar) {
    if (e.k != json::J::K::Obj)
      return refuse("bundle.field-type", "artifact entry is not an object");
    ArtifactRecord a;
    if (!detail::get_string(e, "id", a.id, true, missing) || a.id.empty())
      return refuse("bundle.missing-field", "artifact 'id'");
    if (!detail::get_string(e, "name", a.name, true, missing) || a.name.empty())
      return refuse("bundle.missing-field", "artifact 'name'");
    if (!detail::get_string(e, "type", a.type, true, missing) || a.type.empty())
      return refuse("bundle.missing-field", "artifact '" + a.name + "' type");
    if (!detail::get_string(e, "payload", a.payload, true, missing) ||
        a.payload.empty())
      return refuse("bundle.missing-field", "artifact '" + a.name + "' payload");
    if (!detail::get_string(e, "producer", a.producer, true, missing) ||
        a.producer.empty())
      return refuse("bundle.missing-field", "artifact '" + a.name + "' producer");
    std::string hash, prov;
    if (!detail::get_string(e, "content_hash", hash, true, missing))
      return refuse("bundle.missing-field", "artifact '" + a.name + "' content_hash");
    if (!detail::get_string(e, "provenance", prov, true, missing))
      return refuse("bundle.missing-field", "artifact '" + a.name + "' provenance");
    if (!detail::parse_id(hash, a.content_hash) ||
        !detail::parse_id(prov, a.provenance))
      return refuse("bundle.field-type",
                    "artifact '" + a.name + "' carries a non-digest hash/provenance");
    if (!detail::get_bool(e, "proof_required", a.proof_required, true, missing))
      return refuse("bundle.missing-field", "artifact '" + a.name + "' proof_required");
    if (!detail::get_bool(e, "authorized", a.authorized, true, missing))
      return refuse("bundle.missing-field", "artifact '" + a.name + "' authorized");
    std::string outcome;
    if (!detail::get_string(e, "outcome", outcome, true, missing))
      return refuse("bundle.missing-field", "artifact '" + a.name + "' outcome");
    const auto o = outcome_from_string(outcome);
    if (!o)
      return refuse("bundle.unknown-outcome",
                    "artifact '" + a.name + "' outcome '" + outcome +
                        "' is not one of the seven classes");
    a.recorded = *o;
    const std::vector<json::J> *deps = e.array("derived_from");
    if (!deps) return refuse("bundle.missing-field", "artifact '" + a.name + "' derived_from");
    for (const auto &d : *deps) {
      if (d.k != json::J::K::Obj)
        return refuse("bundle.field-type", "artifact '" + a.name + "' dependency");
      DependencyRecord dep;
      if (!detail::get_string(d, "name", dep.name, true, missing) || dep.name.empty())
        return refuse("bundle.missing-field", "artifact '" + a.name + "' dependency name");
      if (!detail::get_string(d, "id", dep.id, true, missing))
        return refuse("bundle.missing-field", "artifact '" + a.name + "' dependency id");
      std::string pv;
      if (!detail::get_string(d, "provenance", pv, true, missing))
        return refuse("bundle.missing-field",
                      "artifact '" + a.name + "' dependency provenance");
      if (!detail::parse_id(pv, dep.provenance))
        return refuse("bundle.field-type",
                      "artifact '" + a.name + "' dependency provenance is not a digest");
      a.derived_from.push_back(std::move(dep));
    }
    std::sort(a.derived_from.begin(), a.derived_from.end(),
              [](const DependencyRecord &x, const DependencyRecord &y) {
                return x.name < y.name;
              });
    b.artifacts.push_back(std::move(a));
  }

  const std::vector<json::J> *tr = root.array("trust");
  if (!tr) return refuse("bundle.missing-field", "field 'trust'");
  for (const auto &e : *tr) {
    if (e.k != json::J::K::Obj)
      return refuse("bundle.field-type", "trust entry is not an object");
    TrustDecision t;
    if (!detail::get_string(e, "subject", t.subject, true, missing) || t.subject.empty())
      return refuse("bundle.missing-field", "trust 'subject'");
    if (!detail::get_string(e, "decision", t.decision, true, missing))
      return refuse("bundle.missing-field", "trust 'decision'");
    if (!detail::get_string(e, "reason", t.reason, true, missing))
      return refuse("bundle.missing-field", "trust 'reason'");
    if (!detail::get_string(e, "by", t.by, true, missing) || t.by.empty())
      return refuse("bundle.missing-field", "trust 'by'");
    if (t.decision != "accepted")
      return refuse("bundle.trust-refused",
                    "trust decision for '" + t.subject + "' is '" + t.decision +
                        "', not 'accepted'");
    b.trust.push_back(std::move(t));
  }
  std::sort(b.trust.begin(), b.trust.end(),
            [](const TrustDecision &x, const TrustDecision &y) {
              return x.subject < y.subject;
            });
  for (std::size_t i = 1; i < b.trust.size(); ++i)
    if (b.trust[i - 1].subject == b.trust[i].subject)
      return refuse("bundle.duplicate-trust",
                    "subject '" + b.trust[i].subject + "' has two trust decisions");

  const json::J *sum = root.get("summary");
  if (!sum || sum->k != json::J::K::Obj)
    return refuse("bundle.missing-field", "field 'summary'");

  // ---- semantic audit -----------------------------------------------------
  // (a) stage ids and order.
  std::map<std::string, const StageRecord *> stage_by;
  for (const auto &s : b.stages) {
    if (!stage_by.emplace(s.id, &s).second)
      return refuse("bundle.duplicate-stage", "stage id '" + s.id + "' appears twice");
  }
  {
    std::set<std::string> seen;
    for (const auto &id : b.order) {
      if (!seen.insert(id).second)
        return refuse("bundle.stage-graph", "order lists stage '" + id + "' twice");
      if (!stage_by.count(id))
        return refuse("bundle.stage-graph",
                      "order names stage '" + id + "' which has no record");
    }
    if (seen.size() != stage_by.size())
      return refuse("bundle.stage-graph",
                    "order and the stage set disagree (" + std::to_string(seen.size()) +
                        " ordered, " + std::to_string(stage_by.size()) + " recorded)");
  }

  // (b) artifact identity, uniqueness and dependencies.
  std::map<std::string, const ArtifactRecord *> by_name;
  std::map<std::string, std::string> id_owner;
  for (const auto &a : b.artifacts) {
    if (!by_name.emplace(a.name, &a).second)
      return refuse("bundle.duplicate-artifact", "artifact name '" + a.name + "' appears twice");
    const auto ins = id_owner.emplace(a.id, a.name);
    if (!ins.second)
      return refuse("bundle.duplicate-artifact-id",
                    "artifacts '" + ins.first->second + "' and '" + a.name +
                        "' share id " + a.id + " (identity is (name,type,payload))");
    if (a.id != artifact_id_text(a.name, a.type, a.payload))
      return refuse("bundle.id-mismatch",
                    "artifact '" + a.name + "' id does not recompute from "
                    "(name,type,payload)");
    if (a.content_hash != content_hash_of(a.type, a.payload))
      return refuse("bundle.hash-mismatch",
                    "artifact '" + a.name + "' content hash does not recompute");
  }
  for (const auto &a : b.artifacts) {
    if (!stage_by.count(a.producer))
      return refuse("bundle.stage-graph",
                    "artifact '" + a.name + "' names unknown producer '" + a.producer + "'");
    std::set<std::string> dep_names;
    for (const auto &d : a.derived_from) {
      if (!dep_names.insert(d.name).second)
        return refuse("bundle.duplicate-dependency",
                      "artifact '" + a.name + "' lists dependency '" + d.name + "' twice");
      const ArtifactRecord *src = nullptr;
      if (d.name == "@certificate") {
        for (const auto &cand : b.artifacts)
          if (cand.provenance == d.provenance) src = &cand;
        if (!src)
          return refuse("bundle.dangling-input",
                        "artifact '" + a.name +
                            "' derives from @certificate provenance " +
                            std::to_string(d.provenance) + " which is absent");
      } else {
        const auto it = by_name.find(d.name);
        if (it == by_name.end())
          return refuse("bundle.dangling-input",
                        "artifact '" + a.name + "' derives from '" + d.name +
                            "' which the bundle does not contain");
        src = it->second;
      }
      if (src->provenance != d.provenance)
        return refuse("bundle.provenance-mismatch",
                      "artifact '" + a.name + "' records dependency '" + d.name +
                          "' at provenance " + std::to_string(d.provenance) +
                          " but the bundle holds " + std::to_string(src->provenance));
      if (src->id != d.id)
        return refuse("bundle.dangling-input",
                      "artifact '" + a.name + "' records dependency '" + d.name +
                          "' with id " + d.id + " but that artifact's id is " + src->id);
    }
    std::vector<std::pair<std::string, EntityId>> ins;
    for (const auto &d : a.derived_from) ins.emplace_back(d.name, d.provenance);
    std::sort(ins.begin(), ins.end());
    if (a.provenance != strict::provenance_seal(a.producer, a.type, a.payload, ins))
      return refuse("bundle.provenance-mismatch",
                    "artifact '" + a.name + "' provenance seal does not recompute from "
                    "its producer, payload and inputs");
  }

  // (c) stage records must describe the artifacts the bundle carries.
  for (const auto &s : b.stages) {
    std::vector<std::string> want_produces, want_needs;
    for (const auto &a : b.artifacts) {
      if (a.producer != s.id) continue;
      want_produces.push_back(a.name);
      for (const auto &d : a.derived_from)
        if (d.name != "@certificate") want_needs.push_back(d.name);
    }
    std::sort(want_produces.begin(), want_produces.end());
    want_produces.erase(std::unique(want_produces.begin(), want_produces.end()),
                        want_produces.end());
    std::sort(want_needs.begin(), want_needs.end());
    want_needs.erase(std::unique(want_needs.begin(), want_needs.end()), want_needs.end());
    if (s.produces != want_produces)
      return refuse("bundle.stage-graph",
                    "stage '" + s.id + "' declares outputs that do not match the "
                    "artifacts it produced");
    if (s.needs != want_needs)
      return refuse("bundle.stage-graph",
                    "stage '" + s.id + "' declares inputs that do not match the "
                    "dependencies it consumed");
    // An artifact's recorded outcome IS its producing stage's verdict.
    for (const auto &a : b.artifacts)
      if (a.producer == s.id && a.recorded != s.recorded)
        return refuse("bundle.outcome-mismatch",
                      "artifact '" + a.name + "' records '" +
                          std::string(to_string(a.recorded)) + "' but its stage '" +
                          s.id + "' records '" + std::string(to_string(s.recorded)) + "'");
    if (!s.source.empty() && !by_name.count(s.source))
      return refuse("bundle.dangling-input",
                    "stage '" + s.id + "' names source '" + s.source +
                        "' which the bundle does not contain");
    if (!s.target.empty() && !by_name.count(s.target))
      return refuse("bundle.dangling-input",
                    "stage '" + s.id + "' names target '" + s.target +
                        "' which the bundle does not contain");
    if (!s.source.empty() && !std::binary_search(s.needs.begin(), s.needs.end(), s.source))
      return refuse("bundle.obligation-mismatch",
                    "stage '" + s.id + "' source '" + s.source +
                        "' is not one of its inputs");
    if (!s.target.empty() &&
        !std::binary_search(s.produces.begin(), s.produces.end(), s.target))
      return refuse("bundle.obligation-mismatch",
                    "stage '" + s.id + "' target '" + s.target +
                        "' is not one of its outputs");
    if (!s.certificate.empty()) {
      const auto it = by_name.find(s.certificate);
      if (it == by_name.end())
        return refuse("bundle.dangling-input",
                      "stage '" + s.id + "' cites certificate '" + s.certificate +
                          "' which the bundle does not contain");
      if (it->second->type != "certificate")
        return refuse("bundle.stage-graph",
                      "stage '" + s.id + "' cites '" + s.certificate +
                          "' which is not a certificate artifact");
    }
    if (s.recorded == Outcome::Trusted && !b.trusted_subject(s.id) &&
        !b.trusted_subject(s.target))
      return refuse("bundle.untrusted-claim",
                    "stage '" + s.id +
                        "' claims 'trusted' with no recorded trust decision");
  }

  // (c2) the recorded order must be a topological order of the graph, or replay
  // could not trust that a dependency was decided before its consumer.
  {
    std::map<std::string, std::size_t> rank;
    for (std::size_t i = 0; i < b.order.size(); ++i) rank[b.order[i]] = i;
    for (const auto &a : b.artifacts) {
      for (const auto &d : a.derived_from) {
        const ArtifactRecord *src = nullptr;
        if (d.name == "@certificate") {
          for (const auto &cand : b.artifacts)
            if (cand.provenance == d.provenance) src = &cand;
        } else {
          const auto it = by_name.find(d.name);
          if (it != by_name.end()) src = it->second;
        }
        if (!src) continue; // already refused as dangling
        if (rank[src->producer] >= rank[a.producer])
          return refuse("bundle.stage-graph",
                        "artifact '" + a.name + "' consumes '" + d.name +
                            "' from '" + src->producer +
                            "' but the recorded order schedules it first");
      }
    }
  }

  // (d) a proof artifact is authorized only by a proved claim (or by an
  // explicit trust decision, which never satisfies a dependent obligation).
  for (const auto &a : b.artifacts) {
    if (a.recorded == Outcome::Trusted && !b.trusted_subject(a.name))
      return refuse("bundle.untrusted-claim",
                    "artifact '" + a.name +
                        "' claims 'trusted' with no recorded trust decision");
    if (a.authorized && a.proof_required) {
      const bool proved = may_authorize(a.recorded);
      const bool trusted = a.recorded == Outcome::Trusted && b.trusted_subject(a.name);
      if (!proved && !trusted)
        return refuse("bundle.unauthorized-claim",
                      "artifact '" + a.name + "' is recorded authorized under outcome '" +
                          std::string(to_string(a.recorded)) + "'");
    }
  }
  for (const auto &t : b.trust)
    if (!stage_by.count(t.subject) && !by_name.count(t.subject))
      return refuse("bundle.unknown-trust-subject",
                    "trust decision names '" + t.subject +
                        "' which is neither a stage nor an artifact");

  // (e) the summary must describe the artifacts the bundle carries.
  {
    const auto counts = b.summary();
    for (Outcome o : kAllOutcomes) {
      const json::J *v = sum->get(std::string(to_string(o)));
      if (!v || v->k != json::J::K::Int ||
          v->i != static_cast<long long>(counts[outcome_index(o)]))
        return refuse("bundle.summary-mismatch",
                      "summary['" + std::string(to_string(o)) +
                          "'] disagrees with the artifacts it counts");
    }
  }

  // (f) canonical bytes: the last gate, so every other defect reports its own
  // code. Any whitespace, key order, array order or number-format difference
  // is refused here.
  if (b.canonical() != text)
    return refuse("bundle.not-canonical",
                  "the bundle is not in canonical form (expected " +
                      std::to_string(b.canonical().size()) + " bytes, got " +
                      std::to_string(text.size()) + ")");

  res.ok = true;
  res.bundle = std::move(b);
  return res;
}

inline Bundle parse_bundle(std::string_view text, Refusal &refusal) {
  ImportResult r = import_bundle(text);
  refusal = r.refusal;
  if (!r.ok) return Bundle{};
  return std::move(r.bundle);
}

// ---------------------------------------------------------------------------
// 7. Offline replay
// ---------------------------------------------------------------------------
// Replay re-derives each stage's verdict from the recorded artifacts alone: no
// stage runner, no SMT solver, no facet engine, no network. It re-executes the
// recorded witness (exhaustive enumeration or the modular affine/polynomial
// decision procedures) against the semantics the artifacts declare, and
// re-audits the certificate binding. It does NOT re-run a producer, so it
// cannot manufacture a proof for a claim whose witness is absent, and it can
// never upgrade a `sampled`, `trusted`, `unsupported` or `budget-exhausted`
// claim to `proved`. If a witness is outside the supported fragment the answer
// is `unsupported`; if the domain exceeds the offline budget it is
// `budget-exhausted`. Neither is a proof.
struct ReplayOptions {
  bool reexecute = true;    // false: only structural replay, no evaluation
  bool accept_trust = true; // honour recorded trust decisions
};

struct StageVerdict {
  std::string id;
  Outcome recorded = Outcome::Malformed;
  Outcome offline = Outcome::Malformed;
  bool authorized = false;
  std::string reason;
};

struct ArtifactVerdict {
  std::string name;
  Outcome recorded = Outcome::Malformed;
  Outcome offline = Outcome::Malformed;
  bool proof_required = false;
  bool authorized = false;
  std::string reason;
};

struct ReplayReport {
  bool ok = false;
  Refusal refusal;
  std::string pipeline, producer;
  std::vector<StageVerdict> stages;
  std::vector<ArtifactVerdict> artifacts;
  std::array<std::size_t, 7> counts{};
  std::size_t obligations = 0;
  std::size_t proved_obligations = 0;
  bool fully_proved = false;
  json::J to_json() const;
  std::string canonical() const { return detail::canonical(to_json()); }
  std::string text() const;
};

namespace detail {

inline std::string assignment_text(const std::vector<std::string> &names,
                                   const std::map<std::string, Value> &env) {
  std::string r;
  for (std::size_t i = 0; i < names.size(); ++i)
    r += std::string(i ? ", " : "") + names[i] + "=" +
         std::to_string(env.at(names[i]).bits);
  return r;
}

// The decision procedure. Deterministic and self-contained.
inline Outcome term_outcome(const SemExpr &lhs, const SemExpr &rhs,
                            const strict::Domain &dom, const std::string &scheme,
                            std::string &reason) {
  reason.clear();
  if (scheme != strict::kReplayScheme && scheme != strict::kAffineScheme &&
      scheme != strict::kPolynomialScheme) {
    reason = "unsupported evidence scheme '" + scheme +
             "' (no offline decision procedure exists)";
    return Outcome::Unsupported;
  }
  std::string why;
  if (!strict::auth::pure_term(lhs, why) || !strict::auth::pure_term(rhs, why)) {
    reason = why;
    return Outcome::Unsupported;
  }
  if (lhs.width != dom.width || rhs.width != dom.width) {
    reason = "witness term width does not match the obligation domain width";
    return Outcome::Malformed;
  }
  // Every occurrence of a variable must be at the declared width, not just the
  // first (a wider nested occurrence would be enumerated on a narrower domain).
  {
    std::string wwhy;
    auto widths_ok = [&](const SemExpr &e, auto &&self) -> bool {
      if (e.op == Op::Var) {
        if (e.width != dom.width) {
          wwhy = "variable '" + e.name + "' occurs at width " +
                 std::to_string(e.width) + ", domain is " +
                 std::to_string(dom.width);
          return false;
        }
        return true;
      }
      for (const auto &a : e.args)
        if (!self(a, self)) return false;
      return true;
    };
    if (!widths_ok(lhs, widths_ok) || !widths_ok(rhs, widths_ok)) {
      reason = wwhy;
      return Outcome::Malformed;
    }
  }
  std::set<std::string> used;
  strict::auth::collect_vars(lhs, used);
  strict::auth::collect_vars(rhs, used);
  const std::set<std::string> declared(dom.variables.begin(), dom.variables.end());
  for (const auto &u : used)
    if (!declared.count(u)) {
      reason = "witness free variable '" + u + "' is not declared in the domain";
      return Outcome::Malformed;
    }

  std::vector<std::string> names = dom.variables;
  std::sort(names.begin(), names.end());
  const unsigned k = static_cast<unsigned>(names.size());
  const std::uint64_t bits =
      static_cast<std::uint64_t>(dom.width) * static_cast<std::uint64_t>(k);

  if (bits <= kMaxOfflineBits) {
    const std::uint64_t total = k == 0 ? 1ULL : (1ULL << bits);
    if (total > kMaxOfflineAssignments) {
      reason = "offline replay would enumerate " + std::to_string(total) +
               " inputs, above the budget of " +
               std::to_string(kMaxOfflineAssignments);
      return Outcome::BudgetExhausted;
    }
    const std::uint64_t mask = mask_of(dom.width);
    for (std::uint64_t n = 0; n < total; ++n) {
      std::map<std::string, Value> env;
      std::uint64_t rest = n;
      for (unsigned i = 0; i < k; ++i) {
        env[names[i]] = Value{rest & mask, dom.width};
        if (dom.width) rest >>= dom.width;
      }
      MachineState s1, s2;
      s1.max_steps = 4096;
      s2.max_steps = 4096;
      const EvalResult r1 = eval(lhs, env, s1, nullptr, 0);
      const EvalResult r2 = eval(rhs, env, s2, nullptr, 0);
      if (s1.trapped || s2.trapped) {
        reason = "witness traps at (" + assignment_text(names, env) +
                 "); a trapping term is not a total equivalence";
        return Outcome::Disproved;
      }
      if (s1.budget_exhausted || s2.budget_exhausted) {
        reason = "witness exceeded the evaluation budget; unknown is not a proof";
        return Outcome::BudgetExhausted;
      }
      if (!r1.defined && !r2.defined) {
        reason = "witness is undefined on both sides at (" +
                 assignment_text(names, env) +
                 "); not a total equivalence, not a refutation";
        return Outcome::Unsupported;
      }
      if (!r1.defined || !r2.defined) {
        reason = "witness is undefined on one side at (" +
                 assignment_text(names, env) + ")";
        return Outcome::Disproved;
      }
      const std::uint64_t b1 = r1.value.bits & mask_of(r1.value.width);
      const std::uint64_t b2 = r2.value.bits & mask_of(r2.value.width);
      if (b1 != b2) {
        reason = "counterexample (" + assignment_text(names, env) + "): lhs=" +
                 std::to_string(b1) + " rhs=" + std::to_string(b2);
        return Outcome::Disproved;
      }
    }
    reason = "replayed over all " + std::to_string(total) + " inputs of " +
             dom.canonical();
    return Outcome::Proved;
  }

  if (scheme == strict::kAffineScheme) {
    strict::auth::Coefficients difference;
    if (!strict::auth::accumulate_affine(lhs, dom.width, 1, difference) ||
        !strict::auth::accumulate_affine(rhs, dom.width, std::uint64_t(-1),
                                         difference)) {
      reason = "witness is outside the modular affine fragment";
      return Outcome::Unsupported;
    }
    if (!difference.empty()) {
      reason = "modular affine coefficients differ over " + dom.canonical();
      return Outcome::Disproved;
    }
    reason = "equal modular affine coefficients over " + dom.canonical();
    return Outcome::Proved;
  }

  if (scheme == strict::kPolynomialScheme) {
    strict::auth::PolynomialReplay rp{dom};
    strict::auth::Polynomial source, target;
    if (!rp.expand(lhs, source) || !rp.expand(rhs, target)) {
      const bool limit = rp.error.find("limit") != std::string::npos;
      reason = "polynomial replay: " + rp.error;
      return limit ? Outcome::BudgetExhausted : Outcome::Unsupported;
    }
    if (source != target) {
      reason = "modular polynomial coefficients differ over " + dom.canonical();
      return Outcome::Disproved;
    }
    reason = "equal modular polynomial coefficients over " + dom.canonical();
    return Outcome::Proved;
  }

  reason = "domain " + dom.canonical() +
           " exceeds the exhaustive offline bound and no symbolic scheme was recorded";
  return Outcome::BudgetExhausted;
}

// One proof-required stage, re-derived from the bundle alone.
inline Outcome replay_stage(const Bundle &b, const StageRecord &s,
                            const ReplayOptions &opts, std::string &reason) {
  reason.clear();
  if (!s.has_obligation()) {
    reason = s.detail.empty() ? "stage ran; no obligation recorded" : s.detail;
    return Outcome::Sampled;
  }
  if (s.recorded == Outcome::Trusted && opts.accept_trust &&
      (b.trusted_subject(s.id) || b.trusted_subject(s.target))) {
    reason = "accepted under the recorded trust decision for '" +
             std::string(b.trusted_subject(s.id) ? s.id : s.target) +
             "'; a trusted claim is never re-proved here";
    return Outcome::Trusted;
  }
  if (!opts.reexecute) {
    reason = "structural replay only (re-execution disabled)";
    return Outcome::Unsupported;
  }
  const ArtifactRecord *target = b.artifact(s.target);
  if (!target) {
    reason = "stage names target '" + s.target + "' which the bundle does not contain";
    return Outcome::Malformed;
  }
  if (s.scheme == "native-body-v1") {
    const ArtifactRecord *source = b.artifact(s.source);
    if (!source) {
      reason = "native stage names source '" + s.source + "' which is absent";
      return Outcome::Malformed;
    }
    const auto vr = strict::detail::verify_native_bodies(source->payload, target->payload);
    reason = "native body verification: " + vr.reason;
    return from_strict_replay(vr.status);
  }

  const ArtifactRecord *cert = b.artifact(s.certificate);
  if (!cert) {
    reason = "stage cites no certificate artifact; there is no witness to replay";
    return Outcome::Malformed;
  }
  CertView v;
  std::string why;
  if (!parse_cert_view(cert->payload, v, why)) {
    reason = why;
    return Outcome::Malformed;
  }
  if (v.protocol != strict::kCertificateProtocol) {
    reason = "certificate protocol '" + v.protocol + "' is not " +
             std::string(strict::kCertificateProtocol);
    return Outcome::Malformed;
  }
  Version ver;
  if (!strict::detail::parse_version_strict(v.version, ver)) {
    reason = "certificate version '" + v.version + "' is malformed";
    return Outcome::Malformed;
  }
  if (ver.major != strict::kPipelineVersion.major ||
      ver.minor != strict::kPipelineVersion.minor) {
    reason = "certificate version '" + v.version + "' is not supported by this checker";
    return Outcome::Unsupported;
  }
  if (v.obligation != s.obligation) {
    reason = "certificate authorizes '" + v.obligation + "' but the stage records '" +
             s.obligation + "'";
    return Outcome::Malformed;
  }
  if (v.kind != s.kind) {
    reason = "certificate kind '" + v.kind + "' disagrees with the stage's '" + s.kind + "'";
    return Outcome::Malformed;
  }
  const auto verdict = verdict_from_string(v.verdict);
  if (!verdict) {
    reason = "certificate verdict '" + v.verdict + "' is not a known verdict";
    return Outcome::Malformed;
  }
  if (from_verdict(*verdict) != s.recorded) {
    reason = "stage records outcome '" + std::string(to_string(s.recorded)) +
             "' but its certificate declares '" + v.verdict + "'";
    return Outcome::Malformed;
  }
  const strict::Domain dom = s.domain();
  std::string dwhy;
  if (!dom.well_formed(dwhy)) {
    reason = "recorded domain: " + dwhy;
    return Outcome::Malformed;
  }
  {
    strict::Domain cd;
    cd.width = v.width;
    cd.variables = v.variables;
    if (cd != dom) {
      reason = "certificate domain '" + cd.canonical() +
               "' does not cover the obligation domain '" + dom.canonical() + "'";
      return Outcome::Malformed;
    }
  }
  {
    const std::string want = strict::evidence_digest(
        v.obligation, v.kind, v.source_hash, v.target_hash, v.verdict, v.rules, dom);
    if (want != v.evidence) {
      reason = "certificate evidence digest does not match its own fields";
      return Outcome::Malformed;
    }
  }
  const ArtifactRecord *source = b.artifact(s.source);
  if (!source) {
    reason = "stage names source '" + s.source + "' which the bundle does not contain";
    return Outcome::Malformed;
  }
  SemExpr src_expr, tgt_expr;
  if (!payload_semantics(source->payload, src_expr, why)) {
    reason = "source artifact: " + why;
    return Outcome::Malformed;
  }
  if (!payload_semantics(target->payload, tgt_expr, why)) {
    reason = "target artifact: " + why;
    return Outcome::Malformed;
  }
  const std::string src_term = expr_to_sexp(src_expr);
  const std::string tgt_term = expr_to_sexp(tgt_expr);
  if (strict::semantics_hash(src_term) != v.source_hash ||
      strict::semantics_hash(tgt_term) != v.target_hash) {
    reason = "certificate does not bind the artifacts this stage names "
             "(stale, tampered or unrelated certificate)";
    return Outcome::Malformed;
  }
  if (src_expr.width != dom.width || tgt_expr.width != dom.width) {
    reason = "artifact semantics width does not match the obligation domain";
    return Outcome::Malformed;
  }
  SemExpr lhs, rhs;
  try {
    lhs = sexp_to_expr(v.lhs);
    rhs = sexp_to_expr(v.rhs);
  } catch (const std::exception &e) {
    reason = std::string("certificate witness is not a valid term: ") + e.what();
    return Outcome::Malformed;
  } catch (...) {
    reason = "certificate witness is not a valid term";
    return Outcome::Malformed;
  }
  if (expr_to_sexp(lhs) != src_term) {
    reason = "certificate lhs is not the source artifact's declared semantics";
    return Outcome::Malformed;
  }
  if (expr_to_sexp(rhs) != tgt_term) {
    reason = "certificate rhs is not the target artifact's declared semantics";
    return Outcome::Malformed;
  }
  return term_outcome(lhs, rhs, dom, s.scheme, reason);
}

} // namespace detail

inline ReplayReport replay_bundle(const Bundle &b, const ReplayOptions &opts = {}) {
  ReplayReport rep;
  rep.pipeline = b.pipeline;
  rep.producer = b.producer_name;
  std::map<std::string, Outcome> offline;   // artifact name -> offline outcome
  std::map<std::string, std::string> why_of;
  for (const auto &id : b.order) {
    const StageRecord *s = b.stage(id);
    if (!s) continue; // import already refused this
    StageVerdict sv;
    sv.id = id;
    sv.recorded = s->recorded;
    std::string reason;
    sv.offline = detail::replay_stage(b, *s, opts, reason);
    // An obligation may only be satisfied by artifacts that are themselves
    // proved: a dependent obligation is downgraded by its worst input.
    for (const auto &n : s->needs) {
      const ArtifactRecord *in = b.artifact(n);
      if (!in || !in->proof_required) continue;
      auto it = offline.find(n);
      if (it == offline.end()) {
        reason = "input '" + n +
                 "' has no verdict yet: the recorded order is not topological";
        sv.offline = Outcome::Malformed;
        continue;
      }
      if (!may_authorize(it->second)) {
        const Outcome meet = severity(it->second) > severity(sv.offline)
                                 ? it->second
                                 : sv.offline;
        if (may_authorize(sv.offline) || severity(meet) > severity(sv.offline)) {
          reason = "input '" + n + "' is '" +
                   std::string(to_string(it->second)) +
                   "', which cannot satisfy a dependent obligation";
          sv.offline = may_authorize(meet) ? Outcome::Unsupported : meet;
        }
      }
    }
    sv.authorized = !s->has_obligation() ||
                    may_authorize(sv.offline) ||
                    (sv.offline == Outcome::Trusted && opts.accept_trust &&
                     (b.trusted_subject(s->id) || b.trusted_subject(s->target)));
    sv.reason = reason;
    for (const auto &name : s->produces) {
      offline[name] = sv.offline;
      why_of[name] = reason;
    }
    if (s->has_obligation()) {
      ++rep.obligations;
      if (may_authorize(sv.offline)) ++rep.proved_obligations;
    }
    ++rep.counts[outcome_index(sv.offline)];
    rep.stages.push_back(std::move(sv));
  }
  for (const auto &a : b.artifacts) {
    ArtifactVerdict av;
    av.name = a.name;
    av.recorded = a.recorded;
    av.proof_required = a.proof_required;
    const auto it = offline.find(a.name);
    av.offline = it == offline.end() ? Outcome::Malformed : it->second;
    if (it == offline.end())
      av.reason = "artifact has no producing stage in the replay order";
    else
      av.reason = why_of[a.name];
    av.authorized = !a.proof_required ||
                    may_authorize(av.offline) ||
                    (av.offline == Outcome::Trusted && opts.accept_trust &&
                     b.trusted_subject(a.name));
    if (!a.proof_required) av.offline = Outcome::Sampled;
    rep.artifacts.push_back(std::move(av));
  }
  rep.fully_proved = rep.obligations == rep.proved_obligations;
  rep.ok = true;
  return rep;
}

inline ReplayReport replay_bundle(std::string_view text,
                                  const ReplayOptions &opts = {}) {
  ImportResult ir = import_bundle(text);
  if (!ir.ok) {
    ReplayReport rep;
    rep.ok = false;
    rep.refusal = ir.refusal;
    return rep;
  }
  return replay_bundle(ir.bundle, opts);
}

// ---------------------------------------------------------------------------
// 8. Invalidation after edits
// ---------------------------------------------------------------------------
// Given a bundle and a set of edited artifacts, compute exactly the transitive
// dependents that must be invalidated. Provenance is `producer + payload +
// (name, provenance) of every input`, so recomputing it in execution order
// yields the closure by construction: an artifact whose own bytes changed gets
// a new seal, and every descendant's seal changes because its input provenance
// changed. An artifact whose seal is unchanged has, by construction, an
// unchanged ancestry.
//
// An invalidated artifact is NEVER reported as verified: its `after` outcome is
// `unsupported` (the recorded evidence no longer applies to the bytes on disk)
// and `authorized_after` is false.
struct Edit {
  std::string name;    // artifact name
  std::string type;    // empty: keep the recorded type
  std::string payload; // replacement payload (must be non-empty)
};

struct InvalidationEntry {
  std::string name;
  Outcome before = Outcome::Malformed;
  Outcome after = Outcome::Malformed;
  bool proof_required = false;
  bool authorized_before = false;
  bool authorized_after = false;
  std::string reason;
};

struct InvalidationReport {
  bool ok = false;
  Refusal refusal;
  std::vector<std::string> edited, invalidated, unchanged, unknown, stale_stages;
  std::vector<InvalidationEntry> entries;
  json::J to_json() const;
  std::string canonical() const { return detail::canonical(to_json()); }
  std::string text() const;
};

inline InvalidationReport invalidate_bundle(const Bundle &b,
                                            const std::vector<Edit> &edits,
                                            bool accept_trust = true) {
  InvalidationReport rep;
  auto refuse = [&](std::string code, std::string detail) {
    rep.ok = false;
    rep.refusal.code = std::move(code);
    rep.refusal.detail = std::move(detail);
    return rep;
  };

  std::map<std::string, const ArtifactRecord *> index;
  for (const auto &a : b.artifacts) index.emplace(a.name, &a);

  std::map<std::string, std::string> payload, type;
  for (const auto &a : b.artifacts) {
    payload[a.name] = a.payload;
    type[a.name] = a.type;
  }
  std::set<std::string> edited;
  for (const auto &e : edits) {
    if (e.name.empty()) return refuse("bundle.empty-edit", "an edit names no artifact");
    if (e.payload.empty())
      return refuse("bundle.empty-payload",
                    "edit for '" + e.name + "' carries an empty payload");
    auto it = index.find(e.name);
    if (it == index.end()) {
      rep.unknown.push_back(e.name);
      continue;
    }
    const std::string ty = e.type.empty() ? it->second->type : e.type;
    if (!e.type.empty() && e.type != it->second->type)
      return refuse("bundle.type-change",
                    "edit for '" + e.name + "' changes the artifact type from '" +
                        it->second->type + "' to '" + e.type +
                        "'; a type change is a different artifact, not an edit");
    type[e.name] = ty;
    payload[e.name] = e.payload;
    // An edit that reproduces the recorded bytes is not an edit: it does not
    // enter `edited`, so it cannot enter the invalidation closure either.
    if (payload[e.name] != it->second->payload || type[e.name] != it->second->type)
      edited.insert(e.name);
  }
  rep.unknown.erase(std::unique(rep.unknown.begin(), rep.unknown.end()),
                    rep.unknown.end());

  // Recompute content hashes and provenance seals in execution order.
  std::map<std::string, std::uint64_t> new_provenance, new_content;
  std::set<std::string> invalidated;
  for (const auto &id : b.order) {
    const StageRecord *s = b.stage(id);
    if (!s) continue;
    for (const auto &name : s->produces) {
      const ArtifactRecord *a = index.at(name);
      std::vector<std::pair<std::string, EntityId>> ins;
      for (const auto &d : a->derived_from) {
        std::string dep_name = d.name;
        if (d.name == "@certificate") {
          for (const auto &cand : b.artifacts)
            if (cand.provenance == d.provenance) dep_name = cand.name;
        }
        const auto np = new_provenance.find(dep_name);
        if (np == new_provenance.end())
          return refuse("bundle.dangling-input",
                        "editing invalidated the bundle: '" + name +
                            "' consumes '" + dep_name +
                            "' which is not scheduled before it");
        ins.emplace_back(d.name, np->second);
      }
      std::sort(ins.begin(), ins.end());
      const std::uint64_t ch = content_hash_of(type[name], payload[name]);
      const std::uint64_t pv =
          strict::provenance_seal(a->producer, type[name], payload[name], ins);
      new_content[name] = ch;
      new_provenance[name] = pv;
      if (pv != a->provenance || ch != a->content_hash) invalidated.insert(name);
    }
  }
  // Every artifact must have been recomputed exactly once.
  for (const auto &a : b.artifacts)
    if (!new_provenance.count(a.name))
      return refuse("bundle.stage-graph",
                    "artifact '" + a.name + "' is not produced by any ordered stage");

  for (const auto &e : edited)
    if (!invalidated.count(e))
      return refuse("bundle.hash-collision",
                    "edited artifact '" + e + "' kept its identity; refusing to "
                    "report a change that did not change the seal");

  for (const auto &a : b.artifacts) {
    InvalidationEntry en;
    en.name = a.name;
    en.before = a.recorded;
    en.proof_required = a.proof_required;
    en.authorized_before =
        !a.proof_required || may_authorize(a.recorded) ||
        (a.recorded == Outcome::Trusted && accept_trust && b.trusted_subject(a.name));
    if (invalidated.count(a.name)) {
      en.after = Outcome::Unsupported;
      en.authorized_after = false;
      en.reason = "invalidated: its payload, or the provenance of an input, changed";
      rep.invalidated.push_back(a.name);
    } else {
      en.after = a.recorded;
      en.authorized_after = en.authorized_before;
      en.reason = "unchanged: payload and every input provenance are identical";
      rep.unchanged.push_back(a.name);
    }
    rep.entries.push_back(std::move(en));
  }
  std::sort(rep.invalidated.begin(), rep.invalidated.end());
  std::sort(rep.unchanged.begin(), rep.unchanged.end());
  rep.edited.assign(edited.begin(), edited.end());
  for (const auto &id : b.order) {
    const StageRecord *s = b.stage(id);
    if (!s) continue;
    for (const auto &p : s->produces)
      if (invalidated.count(p)) {
        rep.stale_stages.push_back(id);
        break;
      }
  }
  std::sort(rep.stale_stages.begin(), rep.stale_stages.end());
  rep.ok = true;
  return rep;
}

// ---------------------------------------------------------------------------
// 9. Machine-readable reports
// ---------------------------------------------------------------------------
namespace detail {
inline json::J outcome_counts_json(const std::array<std::size_t, 7> &n) {
  json::J o = json::J::O();
  for (Outcome outcome : kAllOutcomes)
    o.obj.emplace_back(std::string(to_string(outcome)),
                       json::J::I(static_cast<long long>(n[outcome_index(outcome)])));
  return o;
}
inline json::J refusal_json(const Refusal &r) {
  json::J o = json::J::O();
  o.obj.emplace_back("code", json::J::S(r.code));
  o.obj.emplace_back("detail", json::J::S(r.detail));
  return o;
}
} // namespace detail

inline json::J ReplayReport::to_json() const {
  json::J root = json::J::O();
  root.obj.emplace_back("protocol", json::J::S(kReportProtocol));
  root.obj.emplace_back("operation", json::J::S("replay"));
  root.obj.emplace_back("ok", json::J::B(ok));
  root.obj.emplace_back("fully_proved", json::J::B(fully_proved));
  root.obj.emplace_back("obligations", json::J::I(static_cast<long long>(obligations)));
  root.obj.emplace_back("proved_obligations",
                        json::J::I(static_cast<long long>(proved_obligations)));
  root.obj.emplace_back("pipeline", json::J::S(pipeline));
  root.obj.emplace_back("producer", json::J::S(producer));
  root.obj.emplace_back("refusal", detail::refusal_json(refusal));
  root.obj.emplace_back("outcomes", detail::outcome_counts_json(counts));
  json::J st = json::J::A();
  for (const auto &s : stages) {
    json::J e = json::J::O();
    e.obj.emplace_back("id", json::J::S(s.id));
    e.obj.emplace_back("recorded", json::J::S(std::string(to_string(s.recorded))));
    e.obj.emplace_back("offline", json::J::S(std::string(to_string(s.offline))));
    e.obj.emplace_back("authorized", json::J::B(s.authorized));
    e.obj.emplace_back("reason", json::J::S(s.reason));
    st.arr.push_back(std::move(e));
  }
  root.obj.emplace_back("stages", std::move(st));
  json::J ar = json::J::A();
  for (const auto &a : artifacts) {
    json::J e = json::J::O();
    e.obj.emplace_back("name", json::J::S(a.name));
    e.obj.emplace_back("recorded", json::J::S(std::string(to_string(a.recorded))));
    e.obj.emplace_back("offline", json::J::S(std::string(to_string(a.offline))));
    e.obj.emplace_back("proof_required", json::J::B(a.proof_required));
    e.obj.emplace_back("authorized", json::J::B(a.authorized));
    e.obj.emplace_back("reason", json::J::S(a.reason));
    ar.arr.push_back(std::move(e));
  }
  root.obj.emplace_back("artifacts", std::move(ar));
  return root;
}

inline std::string ReplayReport::text() const {
  std::string r;
  if (!ok) {
    r += "REPLAY REFUSED [" + refusal.code + "]: " + refusal.detail + "\n";
    return r;
  }
  for (const auto &s : stages)
    r += "stage " + s.id + ": recorded=" + std::string(to_string(s.recorded)) +
         " offline=" + std::string(to_string(s.offline)) +
         " authorized=" + (s.authorized ? "yes" : "no") + " -- " + s.reason + "\n";
  for (const auto &a : artifacts) {
    if (!a.proof_required) continue;
    r += "artifact " + a.name + ": recorded=" + std::string(to_string(a.recorded)) +
         " offline=" + std::string(to_string(a.offline)) +
         " authorized=" + (a.authorized ? "yes" : "no") + "\n";
  }
  r += std::string("verdict: ") + (fully_proved ? "FULLY-PROVED" : "NOT-FULLY-PROVED");
  r += " (" + std::to_string(proved_obligations) + "/" +
       std::to_string(obligations) + " obligations re-derived)\n";
  return r;
}

inline json::J InvalidationReport::to_json() const {
  json::J root = json::J::O();
  root.obj.emplace_back("protocol", json::J::S(kReportProtocol));
  root.obj.emplace_back("operation", json::J::S("invalidate"));
  root.obj.emplace_back("ok", json::J::B(ok));
  root.obj.emplace_back("refusal", detail::refusal_json(refusal));
  auto arr = [](const std::vector<std::string> &v) {
    json::J a = json::J::A();
    for (const auto &x : v) a.arr.push_back(json::J::S(x));
    return a;
  };
  root.obj.emplace_back("edited", arr(edited));
  root.obj.emplace_back("invalidated", arr(invalidated));
  root.obj.emplace_back("unchanged", arr(unchanged));
  root.obj.emplace_back("unknown", arr(unknown));
  root.obj.emplace_back("stale_stages", arr(stale_stages));
  json::J en = json::J::A();
  for (const auto &e : entries) {
    json::J x = json::J::O();
    x.obj.emplace_back("name", json::J::S(e.name));
    x.obj.emplace_back("before", json::J::S(std::string(to_string(e.before))));
    x.obj.emplace_back("after", json::J::S(std::string(to_string(e.after))));
    x.obj.emplace_back("proof_required", json::J::B(e.proof_required));
    x.obj.emplace_back("authorized_before", json::J::B(e.authorized_before));
    x.obj.emplace_back("authorized_after", json::J::B(e.authorized_after));
    x.obj.emplace_back("reason", json::J::S(e.reason));
    en.arr.push_back(std::move(x));
  }
  root.obj.emplace_back("entries", std::move(en));
  return root;
}

inline std::string InvalidationReport::text() const {
  std::string r;
  if (!ok) {
    r += "INVALIDATE REFUSED [" + refusal.code + "]: " + refusal.detail + "\n";
    return r;
  }
  for (const auto &e : entries)
    r += "artifact " + e.name + ": " + std::string(to_string(e.before)) + " -> " +
         std::string(to_string(e.after)) +
         " authorized=" + (e.authorized_after ? "yes" : "no") + " -- " + e.reason +
         "\n";
  for (const auto &u : unknown) r += "unknown artifact: " + u + "\n";
  r += "invalidated=" + std::to_string(invalidated.size()) +
       " unchanged=" + std::to_string(unchanged.size()) +
       " stale_stages=" + std::to_string(stale_stages.size()) + "\n";
  return r;
}

// ---------------------------------------------------------------------------
// 10. Refusal catalogue (the doc and the CLI print this table)
// ---------------------------------------------------------------------------
struct RefusalCode {
  const char *code;
  const char *meaning;
};

inline const std::vector<RefusalCode> &refusal_catalog() {
  static const std::vector<RefusalCode> table = {
      {"bundle.empty", "the bundle is empty"},
      {"bundle.too-large", "bundle, artifact, input or stage count over the bound"},
      {"bundle.too-deep", "JSON nesting deeper than the parser bound"},
      {"bundle.malformed-json", "unparseable or truncated JSON"},
      {"bundle.not-object", "the top-level value is not a JSON object"},
      {"bundle.duplicate-key", "an object repeats a key"},
      {"bundle.missing-field", "a required field is absent or mistyped"},
      {"bundle.field-type", "a field has the wrong JSON type"},
      {"bundle.missing-producer", "no non-empty producer name"},
      {"bundle.unknown-protocol", "protocol is not dynamo.certificate-bundle/v1"},
      {"bundle.unsupported-version", "bundle version is not 1"},
      {"bundle.not-canonical", "bytes differ from the canonical encoding (key order, "
                                "array order, whitespace or number formatting)"},
      {"bundle.duplicate-artifact", "two artifacts share a name"},
      {"bundle.duplicate-artifact-id", "two artifacts share an id"},
      {"bundle.duplicate-stage", "two stages share an id"},
      {"bundle.duplicate-input", "two original inputs share a name"},
      {"bundle.duplicate-trust", "one subject carries two trust decisions"},
      {"bundle.duplicate-dependency", "an artifact lists one dependency twice"},
      {"bundle.id-mismatch", "an artifact id does not recompute from (name,type,payload)"},
      {"bundle.hash-mismatch", "a content hash does not recompute"},
      {"bundle.provenance-mismatch", "a provenance seal does not recompute"},
      {"bundle.dangling-input", "a dependency or reference names something absent"},
      {"bundle.unknown-outcome", "an outcome spelling is not one of the seven"},
      {"bundle.unauthorized-claim", "an artifact is authorized under a non-proving outcome"},
      {"bundle.untrusted-claim", "a 'trusted' claim has no recorded trust decision"},
      {"bundle.trust-refused", "a trust decision is not 'accepted'"},
      {"bundle.unknown-trust-subject", "a trust decision names no stage or artifact"},
      {"bundle.summary-mismatch", "the summary disagrees with the artifacts it counts"},
      {"bundle.outcome-mismatch", "an artifact's outcome disagrees with its stage's"},
      {"bundle.stage-graph", "order, stages and artifacts do not describe one graph"},
      {"bundle.obligation-mismatch", "a stage's source/target do not match its obligation"},
      {"bundle.evidence-format", "a recorded certificate is missing or structurally invalid"},
      {"bundle.evidence-mismatch", "a recorded evidence digest does not recompute"},
      {"bundle.run-refused", "export: the strict run did not complete"},
      {"bundle.no-artifacts", "export: the run published nothing"},
      {"bundle.artifact-inconsistent", "export: an artifact fails its own recomputation"},
      {"bundle.unauthorized-artifact", "export: a proof-required artifact was never authorized"},
      {"bundle.empty-edit", "invalidate: an edit names no artifact"},
      {"bundle.empty-payload", "invalidate: an edit carries an empty payload"},
      {"bundle.type-change", "invalidate: an edit changes an artifact's type"},
      {"bundle.hash-collision", "invalidate: an edited artifact kept its seal"},
  };
  return table;
}

}}}} // namespace dynamo::sem::a10::bundle
#endif // DYNAMO_BUNDLE_HPP
