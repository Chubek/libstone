#ifndef DYNAMO_PIPELINE_HPP
#define DYNAMO_PIPELINE_HPP
// A10 -- automatic facet composition + dependency-aware execution pipelines.
// dynamo.pipeline/v1. Header-only, C++20, stdlib-only, depends ONLY on the
// frozen <dynamo/semantic.hpp>. Generic (instruction 70): stages run through a
// std::function runner; facets integrate via VERSIONED CONTRACTS, so this file
// includes no other agent header. See contracts/A10-interface.md.
// NOTE: `requires` is a reserved C++20 keyword, so the certificate-requirement
// member is named `requires_cert` (populated from the JSON key 'requires').

#include <dynamo/semantic.hpp>
#include <algorithm>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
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
      std::vector<const Artifact*> matches;
      for (const auto& kv : avail)
        if (detail::sw(kv.second.id, s.requires_cert)) matches.push_back(&kv.second);
      if (matches.empty()) return fail("stage " + id + " requires certificate " + s.requires_cert + " but none is present; refused");
      const Artifact* chosen = nullptr; std::string reason;
      for (const Artifact* a : matches) {
        std::string w; if (detail::cert_ok(*a, w)) { chosen = a; break; } reason = w;
      }
      if (!chosen) return fail("stage " + id + " requires a VERIFIED, independently-checkable certificate " + s.requires_cert + "; refused (" + reason + ")");
      ih.push_back(chosen->hash);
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
  return detail::cert_ok(a, why);
}

}} // namespace dynamo::sem::a10
#endif // DYNAMO_PIPELINE_HPP
