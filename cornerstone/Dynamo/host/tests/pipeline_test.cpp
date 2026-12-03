#include <dynamo/pipeline.hpp>
#include <fstream>
#include <sstream>
#include <iostream>
#include <string>
#include <map>
#include <vector>

using namespace dynamo::sem;
using namespace dynamo::sem::a10;

static int g_fail = 0;
static void check(bool c, const std::string& m) {
  std::cout << (c ? "PASS: " : "FAIL: ") << m << std::endl;
  if (!c) ++g_fail;
}

// Read the published example pipeline. Relative path works from $DYN (cwd of
// the compile command); the __FILE__-derived path is a robust fallback.
static std::string read_example() {
  std::string path = "examples/09-wave-dialect/contracts/pipeline.json";
  std::ifstream f(path);
  if (!f) {
    std::string b = __FILE__;
    std::size_t pos = b.find("/host/tests/");
    if (pos != std::string::npos) b = b.substr(0, pos);
    path = b + "/examples/09-wave-dialect/contracts/pipeline.json";
    f.open(path);
  }
  std::stringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

// A generic facet runner: one verified Artifact per stage; the payload is a
// deterministic function of the consumed inputs (realistic + testable).
static Artifact simple_runner(const Stage& s, const std::map<std::string,Artifact>& avail) {
  Artifact a;
  a.id = s.produces.empty() ? s.id : s.produces[0];
  a.type = s.facet;
  std::string p = s.id;
  for (const auto& n : s.needs) {
    auto it = avail.find(n);
    if (it != avail.end()) p += "+" + it->second.payload_json;
  }
  a.payload_json = p;
  a.verified = true;
  return a;
}

static Pipeline happy_pipeline() {
  Pipeline p;
  p.name = "happy";
  // Execution mechanics (order, artifacts, determinism, invalidation). This
  // fixture intentionally declares no required certificate: proof-required
  // stages are refused by the legacy executor (defect F-1) and authorized only
  // through a10::strict::execute_strict, covered by
  // pipeline_authorization_test.
  p.stages = {
    Stage{"ingest","ingest",{},{"model"},""},
    Stage{"analyze","analysis",{"model"},{"facts"},""},
    Stage{"prove","proof",{"facts"},{"certificate:x"},""},
    Stage{"rewrite","rewrite",{"model","facts"},{"program"},""},
    Stage{"lower","lowering",{"program"},{"lowered"},""}
  };
  return p;
}

static Pipeline cert_pipeline() {
  Pipeline p;
  p.name = "cert";
  p.stages = {
    Stage{"ingest","ingest",{},{"model"},""},
    Stage{"prove","proof",{"model"},{"certificate:ok"},""},
    Stage{"rewrite","rewrite",{"model"},{"program"},"certificate:ok"}
  };
  return p;
}

static std::string make_cert_json(Verdict v, bool tamper, const std::string& proto) {
  Certificate c;
  c.kind = "rewrite";
  c.subject = "x";
  c.source_hash = 7;
  c.target_hash = 9;
  c.verdict = v;
  c.solver = "reflexivity";
  c.rules = {"sound-norm"};
  c.evidence = Certificate::compute_evidence(
      c.source_hash, c.target_hash, c.verdict, c.subject, c.rules);
  c.protocol = proto;
  if (tamper) c.evidence = "0";
  return c.to_json();
}

static std::function<Artifact(const Stage&, const std::map<std::string,Artifact>&)>
cert_runner(const std::string& payload) {
  return [payload](const Stage& s, const std::map<std::string,Artifact>& avail) -> Artifact {
    if (s.id == "prove") {
      Artifact a;
      a.id = "certificate:ok";
      a.type = "certificate";
      a.payload_json = payload;
      a.verified = true;
      return a;
    }
    return simple_runner(s, avail);
  };
}

static Artifact unver_runner(const Stage& s, const std::map<std::string,Artifact>& avail) {
  if (s.id == "prove") {
    Artifact a;
    a.id = "certificate:z";
    a.type = "certificate";
    a.payload_json = "simple";
    a.verified = false;
    return a;
  }
  return simple_runner(s, avail);
}

static std::string hash_digest(const PipelineRun& r) {
  std::string s;
  for (const auto& kv : r.artifacts)
    s += kv.first + "=" + std::to_string(kv.second.hash) + ";";
  return s;
}
int main() {
  // (A) published example pipeline: parse / topo_order / has_cycle
  {
    std::string text = read_example();
    check(!text.empty(), "example pipeline.json is readable");
    if (!text.empty()) {
      Pipeline p = parse_pipeline(text);
      check(p.name == "wave-demo", "example pipeline name is wave-demo");
      check(p.stages.size() == 6, "example pipeline has 6 stages");
      check(!has_cycle(p), "example pipeline has_cycle == false");
      std::vector<std::string> expected = {"ingest","analyze","rewrite","prove","synthesize","lower"};
      auto o1 = topo_order(p);
      auto o2 = topo_order(p);
      check(o1 == expected, "example topo_order respects needs (ingest before analyze, etc.)");
      check(o1 == o2, "example topo_order is deterministic");
      bool found_req = false;
      for (const auto& s : p.stages)
        if (s.id == "rewrite" && s.requires_cert == "certificate:analysis") found_req = true;
      check(found_req, "example rewrite declares requires=certificate:analysis");
      std::cout << "example topo_order:";
      for (const auto& x : o1) std::cout << " " << x;
      std::cout << std::endl;
    }
  }

  // (B) happy path execute
  Pipeline hp = happy_pipeline();
  PipelineRun r1 = execute(hp, simple_runner);
  check(r1.ok, "happy path execute ok == true");
  std::vector<std::string> hp_order = {"ingest","analyze","prove","rewrite","lower"};
  check(r1.order == hp_order, "happy path order correct");
  bool all_present = true;
  for (const auto& n : {"model","facts","certificate:x","program","lowered"})
    if (!r1.artifacts.count(n)) all_present = false;
  check(all_present && r1.artifacts.size() == 5, "happy path artifacts present");
  std::cout << "execute order:";
  for (const auto& x : r1.order) std::cout << " " << x;
  std::cout << std::endl;
  for (const auto& kv : r1.artifacts)
    std::cout << "  artifact " << kv.first << " hash=" << kv.second.hash
              << " verified=" << kv.second.verified << std::endl;

  // (C) determinism: same (pipeline, runner) -> same order and artifacts
  PipelineRun r1b = execute(hp, simple_runner);
  check(r1.order == r1b.order && hash_digest(r1) == hash_digest(r1b),
        "deterministic: identical order and artifact hashes");

  // (D) invalidation: changed upstream input invalidates downstream hashes
  auto runner2 = [](const Stage& s, const std::map<std::string,Artifact>& avail) -> Artifact {
    Artifact a = simple_runner(s, avail);
    if (s.id == "ingest") a.payload_json = "CHANGED-INPUT";
    return a;
  };
  PipelineRun r2 = execute(hp, runner2);
  check(r2.ok, "invalidation rerun ok == true");
  EntityId h1 = r1.artifacts.at("lowered").hash;
  EntityId h2 = r2.artifacts.at("lowered").hash;
  std::cout << "lowered hash (original)=" << h1 << " (changed-input)=" << h2 << std::endl;
  check(h1 != h2, "changed input invalidates downstream (lowered hash changed)");

  // (E) cycle: detected and refused
  {
    Pipeline p; p.name = "cycle";
    p.stages = {
      Stage{"a","x",{"y"},{"x"},""},
      Stage{"b","x",{"x"},{"y"},""}
    };
    check(has_cycle(p), "cycle pipeline has_cycle == true");
    check(topo_order(p).empty(), "topo_order returns empty for cyclic pipeline");
    PipelineRun r = execute(p, simple_runner);
    check(!r.ok, "execute refuses cyclic pipeline (ok == false)");
    bool cycle_diag = false;
    for (const auto& d : r.diagnostics)
      if (d.find("cycle") != std::string::npos) cycle_diag = true;
    check(cycle_diag, "execute emits a cycle diagnostic");
  }

  // (F) missing needs artifact refused
  {
    Pipeline p; p.name = "missing";
    p.stages = { Stage{"only","analysis",{"ghost"},{"facts"},""} };
    check(!execute(p, simple_runner).ok, "stage with missing needs artifact is refused");
  }

  // (G) requires certificate missing -> refused
  {
    Pipeline p; p.name = "nocert";
    p.stages = {
      Stage{"ingest","ingest",{},{"model"},""},
      Stage{"rewrite","rewrite",{"model"},{"program"},"certificate:z"}
    };
    PipelineRun r = execute(p, simple_runner);
    check(!r.ok, "requires with missing certificate is refused");
  }

  // (H) requires certificate verified==false -> refused; no unverified transformation propagates
  {
    Pipeline p; p.name = "unver";
    p.stages = {
      Stage{"ingest","ingest",{},{"model"},""},
      Stage{"prove","proof",{"model"},{"certificate:z"},""},
      Stage{"rewrite","rewrite",{"model"},{"program"},"certificate:z"}
    };
    PipelineRun r = execute(p, unver_runner);
    check(!r.ok, "requires with verified==false certificate is refused");
    check(!r.artifacts.count("program"),
          "no unverified transformation propagates (program not produced)");
  }

  // (I) legacy authorization can never establish a proof (defect F-1).
  // A matching self-hash, a matching protocol and a proof-grade verdict are all
  // producer-controlled metadata; none is an independently checked discharge.
  // Every such pipeline is refused and directed to the strict executor, whose
  // acceptance is covered by pipeline_authorization_test.
  {
    PipelineRun r = execute(cert_pipeline(),
                            cert_runner(make_cert_json(Verdict::Proved, false, "dynamo.certificate/v1")));
    check(!r.ok, "legacy execute refuses a self-hashed 'proved' certificate (F-1)");
    check(!r.authorization_established,
          "legacy run never reports authorization as established");
    check(!r.artifacts.count("program"),
          "refused legacy authorization produces no transform artifact");
    check(!execute(cert_pipeline(), cert_runner(make_cert_json(Verdict::Proved, true, "dynamo.certificate/v1"))).ok,
          "tampered certificate (bad evidence) is refused");
    check(!execute(cert_pipeline(), cert_runner(make_cert_json(Verdict::Proved, false, "dynamo.certificate/v2"))).ok,
          "incompatible certificate contract is refused");
    check(!execute(cert_pipeline(), cert_runner(make_cert_json(Verdict::Unknown, false, "dynamo.certificate/v1"))).ok,
          "non-proof-grade certificate verdict is refused");
  }

  std::cout << (g_fail == 0 ? "ALL PASS" : "SOME CHECKS FAILED") << std::endl;
  return g_fail == 0 ? 0 : 1;
}
