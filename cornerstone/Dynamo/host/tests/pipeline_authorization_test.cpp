// W06 -- fail-closed pipeline authorization (corrective round).
//
// Covers: malformed protocol / missing version / unsupported version, wrong
// artifact type, mismatched obligation, forged or self-hashed certificates,
// `verified==true` without replay, replay-bound acceptance, explicit dependency
// resolution, deterministic invalidation -- and the legacy-path defect (F-1).
//
// Build:  g++ -std=c++20 -O1 -Wall -Wextra -I host/include
//             host/tests/pipeline_authorization_test.cpp -o /tmp/pa_test && /tmp/pa_test
#include <dynamo/pipeline.hpp>

#include <iostream>
#include <map>
#include <string>
#include <utility>
#include <vector>

using namespace dynamo::sem;
using namespace dynamo::sem::a10;

static int g_fail = 0;
static int g_pass = 0;
static void check(bool c, const std::string &m) {
  std::cout << (c ? "PASS: " : "FAIL: ") << m << std::endl;
  if (c) ++g_pass; else ++g_fail;
}
static bool has_diag(const strict::StrictRun &r, const std::string &needle) {
  for (const auto &d : r.diagnostics)
    if (d.find(needle) != std::string::npos) return true;
  return false;
}
static std::string first_diag(const strict::StrictRun &r) {
  return r.diagnostics.empty() ? std::string("<none>") : r.diagnostics.front();
}

// ---------------------------------------------------------------- json sugar
static json::J S(const std::string &s) { return json::J::S(s); }
static json::J I(long long i) { return json::J::I(i); }
static json::J O() { return json::J::O(); }
static json::J A() { return json::J::A(); }
static json::J str_map(std::initializer_list<std::pair<std::string, std::string>> xs) {
  json::J o = O();
  for (const auto &kv : xs) o.obj.emplace_back(kv.first, S(kv.second));
  return o;
}
static json::J str_arr(const std::vector<std::string> &xs) {
  json::J a = A();
  for (const auto &x : xs) a.arr.push_back(S(x));
  return a;
}
static json::J stage_j(const std::string &id, const std::string &facet,
                       const std::vector<std::string> &needs,
                       const std::vector<std::string> &produces,
                       std::initializer_list<std::pair<std::string, std::string>> it,
                       std::initializer_list<std::pair<std::string, std::string>> ot,
                       const std::string &cert = "", const std::string &ob = "") {
  json::J s = O();
  s.obj.emplace_back("id", S(id));
  s.obj.emplace_back("facet", S(facet));
  s.obj.emplace_back("needs", str_arr(needs));
  s.obj.emplace_back("produces", str_arr(produces));
  s.obj.emplace_back("input_types", str_map(it));
  s.obj.emplace_back("output_types", str_map(ot));
  if (!cert.empty()) s.obj.emplace_back("certificate", S(cert));
  if (!ob.empty()) s.obj.emplace_back("obligation", S(ob));
  return s;
}

// ---------------------------------------------------------------- fixture
struct Fixture {
  strict::Domain dom;
  SemExpr src, tgt, bad;
  strict::Obligation ob;
  Fixture()
      : dom{8, {"x"}},
        src(e_bin(Op::Add, e_var("x", 8), e_const(1, 8))),
        tgt(e_bin(Op::Add, e_const(1, 8), e_var("x", 8))),
        bad(e_bin(Op::Add, e_var("x", 8), e_const(2, 8))) {
    ob.id = "ob-equiv";
    ob.kind = "equivalence";
    ob.source_artifact = "model";
    ob.target_artifact = "program";
    ob.domain = dom;
  }
  // A fully self-consistent replay certificate for (lhs, rhs). NOTE: the test
  // constructs it, i.e. it is producer-controlled untrusted input -- only
  // replay can authorize it.
  std::string cert(const SemExpr &lhs, const SemExpr &rhs) const {
    strict::ReplayCertificate c;
    c.obligation = ob.id;
    c.kind = ob.kind;
    c.domain = ob.domain;
    c.lhs = expr_to_sexp(lhs);
    c.rhs = expr_to_sexp(rhs);
    c.source_hash = strict::semantics_hash(c.lhs);
    c.target_hash = strict::semantics_hash(c.rhs);
    c.verdict = Verdict::Proved;
    c.solver = "exhaustive-bitvector";
    c.rules = {"docs/17-bitvector-semantics"};
    return c.to_json();
  }
};

static std::string payload(const SemExpr &e, const std::string &extra_key = "",
                           const std::string &extra_val = "") {
  json::J o = O();
  o.obj.emplace_back("semantics", S(expr_to_sexp(e)));
  if (!extra_key.empty()) o.obj.emplace_back(extra_key, S(extra_val));
  return json::write(o);
}

static json::J base_doc() {
  json::J d = O();
  d.obj.emplace_back("protocol", S(strict::kPipelineProtocol));
  d.obj.emplace_back("version", S("1.0.0"));
  d.obj.emplace_back("name", S("w06-strict"));
  json::J stages = A();
  stages.arr.push_back(stage_j("ingest", "ingest", {}, {"model"}, {},
                               {{"model", "program"}}));
  stages.arr.push_back(stage_j("certify", "proof", {"model"}, {"cert"},
                               {{"model", "program"}}, {{"cert", "certificate"}}));
  stages.arr.push_back(stage_j("transform", "rewrite", {"model", "cert"}, {"program"},
                               {{"model", "program"}, {"cert", "certificate"}},
                               {{"program", "program"}}, "cert", "ob-equiv"));
  d.obj.emplace_back("stages", std::move(stages));
  json::J obs = A();
  json::J o = O();
  o.obj.emplace_back("id", S("ob-equiv"));
  o.obj.emplace_back("kind", S("equivalence"));
  o.obj.emplace_back("source", S("model"));
  o.obj.emplace_back("target", S("program"));
  o.obj.emplace_back("width", I(8));
  o.obj.emplace_back("variables", str_arr({"x"}));
  obs.arr.push_back(std::move(o));
  d.obj.emplace_back("obligations", std::move(obs));
  return d;
}

// Re-locate a stage / obligation inside a document so a test can mutate one field.
static json::J *find_stage(json::J &doc, const std::string &id) {
  if (auto *arr = const_cast<json::J *>(doc.get("stages")))
    for (auto &s : arr->arr)
      if (s.str("id") == id) return &s;
  return nullptr;
}
static json::J *find_obligation(json::J &doc, const std::string &id) {
  if (auto *arr = const_cast<json::J *>(doc.get("obligations")))
    for (auto &s : arr->arr)
      if (s.str("id") == id) return &s;
  return nullptr;
}
static void set_str(json::J &o, const std::string &k, const std::string &v) {
  if (auto *p = const_cast<json::J *>(o.get(k))) { p->k = json::J::K::Str; p->s = v; return; }
  o.obj.emplace_back(k, S(v));
}
static void del_key(json::J &o, const std::string &k) {
  for (std::size_t i = 0; i < o.obj.size(); ++i)
    if (o.obj[i].first == k) { o.obj.erase(o.obj.begin() + (long)i); return; }
}

// ---------------------------------------------------------------- runner
struct Params {
  std::string src_payload, tgt_payload, cert_payload;
  bool verified = true;             // producer self-report: must never matter
  std::string ingest_type = "program";
  std::string cert_type = "certificate";
  std::string tgt_type = "program";
};

static strict::StrictRunner make_runner(const Params &p) {
  return [p](const strict::StrictStage &s,
             const std::map<std::string, strict::StrictArtifact> &) {
    strict::StrictOutputs out;
    Artifact a;
    a.verified = p.verified;
    if (s.id == "ingest") {
      a.id = "model"; a.type = p.ingest_type; a.payload_json = p.src_payload;
      out.by_name["model"] = a;
    } else if (s.id == "certify") {
      a.id = "cert"; a.type = p.cert_type; a.payload_json = p.cert_payload;
      out.by_name["cert"] = a;
    } else {
      a.id = "program"; a.type = p.tgt_type; a.payload_json = p.tgt_payload;
      out.by_name["program"] = a;
    }
    return out;
  };
}
static strict::StrictAcks ack_all(const strict::StrictStage &s,
                                  const std::map<std::string, strict::StrictArtifact> &av) {
  strict::StrictAcks a;
  for (const auto &n : s.needs) a.emplace_back(n, av.at(n).provenance);
  return a;
}

static strict::StrictRun run_text(const std::string &text, const Params &p,
                                 strict::StrictResolver resolver = ack_all) {
  return strict::execute_strict_text(text, make_runner(p), std::move(resolver));
}
static strict::StrictRun run_doc(const json::J &doc, const Params &p,
                                 strict::StrictResolver resolver = ack_all) {
  return run_text(json::write(doc), p, std::move(resolver));
}

// ---------------------------------------------------------------- mutations
static void set_arr(json::J &o, const std::string &k, const std::vector<std::string> &v) {
  json::J a = str_arr(v);
  for (auto &p : o.obj)
    if (p.first == k) { p.second = a; return; }
  o.obj.emplace_back(k, std::move(a));
}
static void set_int(json::J &o, const std::string &k, long long v) {
  if (auto *p = const_cast<json::J *>(o.get(k))) { p->k = json::J::K::Int; p->i = v; return; }
  o.obj.emplace_back(k, I(v));
}
static json::J &sub(json::J &o, const std::string &k) {
  return *const_cast<json::J *>(o.get(k));
}
static bool has(const std::vector<std::string> &v, const std::string &x) {
  for (const auto &e : v) if (e == x) return true;
  return false;
}

int main() {
  Fixture f;
  Params ok;
  ok.src_payload = payload(f.src);
  ok.tgt_payload = payload(f.tgt);
  ok.cert_payload = f.cert(f.src, f.tgt);

  for (unsigned width : {16u, 32u, 64u}) {
    Fixture wide;
    wide.ob.domain = {width, {"x", "y"}};
    auto doc = base_doc();
    auto &ob = *find_obligation(doc, "ob-equiv");
    set_int(ob, "width", width);
    set_arr(ob, "variables", {"x", "y"});
    auto accepts = [&](const SemExpr &lhs, const SemExpr &rhs) {
      Params request;
      request.src_payload = payload(lhs);
      request.tgt_payload = payload(rhs);
      request.cert_payload = wide.cert(lhs, rhs);
      return run_doc(doc, request).ok;
    };
    auto x = e_var("x", width), y = e_var("y", width);
    auto sum = e_bin(Op::Add, x, y);
    auto two = e_const(2, width);
    auto twice = e_bin(Op::Mul, two, sum);
    auto negative = e_bin(Op::Mul, x, e_const(-1, width));
    check(accepts(e_bin(Op::Add, negative, x), e_const(0, width)), "modular wrap");
    auto mul = [](const SemExpr &a, const SemExpr &b) { return e_bin(Op::Mul, a, b); };
    auto squares = e_bin(Op::Sub, mul(x, x), mul(y, y));
    check(accepts(mul(sum, e_bin(Op::Sub, x, y)), squares), "difference of squares");
    check(!accepts(mul(sum, sum), squares), "incorrect square refused");
    check(accepts(mul(negative, y), mul(y, negative)), "signed polynomial factor");
    auto power = x;
    for (unsigned i = 1; i < 16; ++i) power = mul(power, x);
    check(accepts(power, power), "degree sixteen accepted");
    power = mul(power, x);
    check(!accepts(power, power), "degree seventeen refused");
    auto hidden = e_bin(Op::Mul, e_const(0, width), e_bin(Op::And, x, y));
    check(!accepts(hidden, e_const(0, width)), "zero cannot hide unsupported subtree");
    check(accepts(twice, e_bin(Op::Add, sum, sum)), "wide distribution");
    check(accepts(e_bin(Op::Sub, sum, y), x), "wide cancellation");
    check(!accepts(twice, sum), "wrong coefficient refused");
    check(!accepts(e_bin(Op::Mul, x, y), sum), "product differs from sum");
    check(!accepts(e_bin(Op::Add, x, e_const(0, 8)), x), "mixed width refused");
  }

  {
    strict::Domain domain{32, {"a", "b", "c", "d"}};
    strict::auth::PolynomialReplay replay{domain};
    auto base = e_const(1, 32);
    for (const auto &name : domain.variables)
      base = e_bin(Op::Add, base, e_var(name, 32));
    auto power = base;
    for (unsigned i = 1; i < 9; ++i) power = e_bin(Op::Mul, power, base);
    strict::auth::Polynomial out;
    check(!replay.expand(power, out) && replay.error == "polynomial term limit exceeded",
          "dense four-variable expansion refused");
    strict::auth::PolynomialReplay limited{domain, 3};
    strict::auth::Polynomial first, second;
    check(limited.expand(e_const(1, 32), first) &&
          !limited.expand(e_const(1, 32), second), "both sides share work budget");
  }

  check(strict::Domain{8, {"x,y"}} != strict::Domain{8, {"x", "y"}},
        "different variable sets cannot match through a delimiter in a variable name");
  {
    auto doc = base_doc();
    auto &transform = *find_stage(doc, "transform");
    set_arr(transform, "produces", {"program", "unproved"});
    sub(transform, "output_types").obj.emplace_back("unproved", S("program"));
    const auto run = run_doc(doc, ok);
    check(!run.ok && run.artifacts.empty() && has_diag(run, "only the target"),
          "one obligation cannot authorize an additional output");
  }
  {
    auto doc = base_doc();
    auto &stages = sub(doc, "stages").arr;
    stages.erase(stages.begin() + 1); // Native verification needs no certificate producer.
    set_str(sub(stages.front(), "output_types"), "model", strict::kNativeBodyType);
    auto &transform = stages.back();
    set_arr(transform, "needs", {"model"});
    del_key(sub(transform, "input_types"), "cert");
    set_str(sub(transform, "input_types"), "model", strict::kNativeBodyType);
    set_str(sub(transform, "output_types"), "program", strict::kNativeBodyType);
    del_key(transform, "certificate");
    auto &ob = *find_obligation(doc, f.ob.id);
    set_str(ob, "kind", strict::kNativeEquivalence);
    set_int(ob, "width", 32);
    set_arr(ob, "variables", {"x", "y"});

    Params native;
    native.ingest_type = native.tgt_type = strict::kNativeBodyType;
    native.src_payload = R"("89f801f0c3")"; // mov eax, edi; add eax, esi; ret
    native.tgt_payload = R"("89f001f8c3")"; // mov eax, esi; add eax, edi; ret
    native.verified = false;
    const auto valid = run_doc(doc, native);
    const auto target = valid.artifacts.find("program");
    check(valid.ok && target != valid.artifacts.end() && target->second.proof_authorized &&
              target->second.payload_json == native.tgt_payload &&
              valid.replayed.empty() && target->second.certificate == 0,
          "native proof checks and publishes the exact bytes without a producer verdict");

    native.verified = true;
    native.tgt_payload = R"("89f829f0c3")"; // subtract instead of add
    const auto different = run_doc(doc, native);
    check(!different.ok && !different.artifacts.count("program") &&
              has_diag(different, "different affine functions"),
          "different native body is refused even when the producer calls it verified");

    native.tgt_payload = R"("90c3")";
    const auto unsupported = run_doc(doc, native);
    check(!unsupported.ok && !unsupported.artifacts.count("program") &&
              has_diag(unsupported, "unsupported instruction encoding"),
          "unsupported native body fails closed");

    native.tgt_payload = payload(f.src, "body", "89f801f0c3");
    const auto declared = run_doc(doc, native);
    check(!declared.ok && !declared.artifacts.count("program") &&
              has_diag(declared, "canonical native body"),
          "declared semantics cannot stand in for native body bytes");

    set_str(ob, "kind", "equivalence");
    set_int(ob, "width", 8);
    set_arr(ob, "variables", {"x"});
    const auto wrong_kind = run_doc(doc, native);
    check(!wrong_kind.ok && wrong_kind.artifacts.empty() &&
              has_diag(wrong_kind, "require a native equivalence obligation"),
          "native body types cannot be authorized by SemExpr replay");
  }

  // =====================================================================
  // A. Baseline: a replay-bound certificate authorizes the transformation.
  // =====================================================================
  {
    strict::StrictRun r = run_doc(base_doc(), ok);
    check(r.ok, "A1 valid replay-bound pipeline is accepted");
    if (!r.ok) std::cout << "    diag: " << first_diag(r) << std::endl;
    check(r.order == (std::vector<std::string>{"ingest", "certify", "transform"}),
          "A2 deterministic topological order");
    check(r.artifacts.count("program") == 1 &&
              r.artifacts.at("program").proof_required &&
              r.artifacts.at("program").proof_authorized,
          "A3 transformation artifact is proof-required AND proof-authorized");
    check(r.artifacts.count("model") == 1 && !r.artifacts.at("model").proof_required,
          "A4 non-proof artifact is not marked proof-required");
    check(r.artifacts.count("program") &&
              r.artifacts.at("program").verified_flag,
          "A5 producer 'verified' flag is recorded (and was not needed)");
    check(r.replayed.count("transform") == 1 &&
              r.replayed.at("transform").canonical() == "w8:x,",
          "A6 exactly the obligation domain was discharged");
    check(r.artifacts.count("program") &&
              r.artifacts.at("program").provenance != 0 &&
              r.artifacts.at("program").consistent(),
          "A7 published provenance recomputes");
  }

  // =====================================================================
  // B-H. Document-level refusals: protocol / version / structure.
  // =====================================================================
  {
    strict::StrictRun r = run_text("{ this is not json", ok);
    check(!r.ok && has_diag(r, "malformed pipeline JSON"), "B1 malformed JSON refused");

    json::J d = base_doc();
    del_key(d, "protocol");
    r = run_doc(d, ok);
    check(!r.ok && has_diag(r, "protocol' is missing"), "B2 missing protocol refused");

    d = base_doc();
    set_str(d, "protocol", "dynamo.pipeline/v1");
    r = run_doc(d, ok);
    check(!r.ok && has_diag(r, "unsupported pipeline protocol"),
          "B3 wrong protocol refused");

    d = base_doc();
    del_key(d, "version");
    r = run_doc(d, ok);
    check(!r.ok && has_diag(r, "version' is missing"), "B4 missing version refused");

    d = base_doc();
    set_str(d, "version", "1.0");
    r = run_doc(d, ok);
    check(!r.ok && has_diag(r, "malformed pipeline version"),
          "B5 malformed version refused");

    d = base_doc();
    set_str(d, "version", "2.0.0");
    r = run_doc(d, ok);
    check(!r.ok && has_diag(r, "unsupported pipeline version"),
          "B6 unsupported version refused");

    d = base_doc();
    set_str(d, "version", "1.0.0-beta");
    r = run_doc(d, ok);
    check(!r.ok && has_diag(r, "malformed pipeline version"),
          "B7 version with trailing garbage refused");

    d = base_doc();
    set_str(d, "name", "");
    r = run_doc(d, ok);
    check(!r.ok && has_diag(r, "name' is empty"), "B8 missing name refused");

    d = base_doc();
    set_str(*find_stage(d, "transform"), "input_types", "program");
    r = run_doc(d, ok);
    check(!r.ok && has_diag(r, "input_types' must be an object"),
          "B9 non-object type map refused");
  }

  // =====================================================================
  // C. Typed dependencies: untyped / cross-stage type mismatch.
  // =====================================================================
  {
    json::J d = base_doc();
    del_key(sub(*find_stage(d, "transform"), "input_types"), "cert");
    strict::StrictRun r = run_doc(d, ok);
    check(!r.ok && has_diag(r, "untyped"), "C1 untyped dependency refused");

    d = base_doc();
    set_str(sub(*find_stage(d, "transform"), "input_types"), "model", "facts");
    r = run_doc(d, ok);
    check(!r.ok && has_diag(r, "type mismatch"),
          "C2 producer/consumer type disagreement refused");

    d = base_doc();
    del_key(sub(*find_stage(d, "transform"), "output_types"), "program");
    r = run_doc(d, ok);
    check(!r.ok && has_diag(r, "untyped"), "C3 untyped output refused");

    d = base_doc();
    set_str(sub(*find_stage(d, "certify"), "output_types"), "cert", "program");
    r = run_doc(d, ok);
    check(!r.ok, "C4 certificate artifact typed as non-certificate refused");
  }

  // =====================================================================
  // D. Ambiguity / ordering / obligation consistency.
  // =====================================================================
  {
    json::J d = base_doc();
    sub(d, "stages").arr.push_back(
        stage_j("dup", "analysis", {"model"}, {"program"}, {{"model", "program"}},
                {{"program", "program"}}));
    strict::StrictRun r = run_doc(d, ok);
    check(!r.ok && has_diag(r, "multiple producers"),
          "D1 ambiguous (multi-producer) provenance refused");

    d = base_doc();
    set_str(*find_obligation(d, "ob-equiv"), "target", "other");
    r = run_doc(d, ok);
    check(!r.ok && has_diag(r, "does not produce its target"),
          "D2 mismatched obligation target refused");

    d = base_doc();
    set_str(*find_obligation(d, "ob-equiv"), "source", "cert");
    r = run_doc(d, ok);
    check(!r.ok, "D3 obligation source that is a certificate refused");

    d = base_doc();
    set_str(*find_stage(d, "transform"), "obligation", "ob-unknown");
    r = run_doc(d, ok);
    check(!r.ok && has_diag(r, "unknown obligation"), "D4 unknown obligation refused");

    d = base_doc();
    del_key(*find_stage(d, "transform"), "certificate");
    r = run_doc(d, ok);
    check(!r.ok && has_diag(r, "no certificate artifact"),
          "D5 obligation without certificate artifact refused");

    d = base_doc();
    json::J *st = find_stage(d, "transform");
    st->obj.emplace_back("proof_required", json::J::B(false));
    strict::StrictParse pr = strict::parse_strict_pipeline(json::write(d));
    check(pr.ok && pr.pipeline.stages.size() == 3 &&
              pr.pipeline.stages.back().proof_required,
          "D6 a document cannot exempt a proof-facet stage from proof_required");
    Params p = ok;
    p.cert_payload = "{\"protocol\":\"dynamo.pipeline-replay/v1\"}";
    r = run_doc(d, p);
    check(!r.ok && has_diag(r, "version"),
          "D6b exempted stage still requires a replayable certificate");

    d = base_doc();
    set_int(*find_obligation(d, "ob-equiv"), "width", 8);
    set_arr(*find_obligation(d, "ob-equiv"), "variables", {"x", "y", "z"});
    r = run_doc(d, ok);
    check(!r.ok && has_diag(r, "domain"),
          "D7 enlarged obligation domain refused");

    d = base_doc();
    set_arr(*find_stage(d, "ingest"), "needs", {"program"});
    sub(*find_stage(d, "ingest"), "input_types").obj.emplace_back("program", S("program"));
    r = run_doc(d, ok);
    check(!r.ok && has_diag(r, "cycle"), "D8 dependency cycle refused");

    d = base_doc();
    sub(d, "stages").arr.push_back(
        stage_j("transform", "rewrite", {"model", "cert"}, {"program"},
                {{"model", "program"}, {"cert", "certificate"}},
                {{"program", "program"}}, "cert", "ob-equiv"));
    r = run_doc(d, ok);
    check(!r.ok && has_diag(r, "duplicate stage id"), "D9 duplicate stage id refused");
  }

  // =====================================================================
  // E. Certificate refusals: forgery, self-hash, mismatch, unsupported.
  // =====================================================================
  {
    // E1: legacy `dynamo.certificate/v1` self-hashed evidence (defect F-1 form).
    Certificate lc;
    lc.kind = "equivalence";
    lc.subject = "w06";
    lc.source_hash = strict::semantics_hash(expr_to_sexp(f.src));
    lc.target_hash = strict::semantics_hash(expr_to_sexp(f.tgt));
    lc.verdict = Verdict::Proved;
    lc.solver = "reflexivity";
    lc.rules = {"sound-norm"};
    lc.evidence = Certificate::compute_evidence(lc.source_hash, lc.target_hash,
                                                lc.verdict, lc.subject, lc.rules);
    Params p = ok;
    p.cert_payload = lc.to_json();
    strict::StrictRun r = run_doc(base_doc(), p);
    check(!r.ok && has_diag(r, "unsupported certificate protocol"),
          "E1 self-hashed legacy certificate refused");
    check(!r.artifacts.count("program"),
          "E2 refused transformation publishes no output");

    // E3: a counterexample witness with a perfectly consistent evidence digest.
    p = ok;
    p.tgt_payload = payload(f.bad);
    p.cert_payload = f.cert(f.src, f.bad); // forged: claims proved, x+1 vs x+2
    r = run_doc(base_doc(), p);
    check(!r.ok && has_diag(r, "counterexample"),
          "E3 forged 'proved' certificate caught by replay");

    // E4: verified==true plus a non-replayable payload.
    p = ok;
    p.cert_payload = "{\"protocol\":\"dynamo.certificate/v1\",\"verified\":true}";
    r = run_doc(base_doc(), p);
    check(!r.ok, "E4 verified==true with no replayable witness refused");

    p = ok;
    p.cert_payload = "{\"note\":\"trust me\"}";
    r = run_doc(base_doc(), p);
    check(!r.ok && has_diag(r, "protocol"), "E5 certificate without protocol refused");

    // E6: non-proof-grade verdict.
    json::J cj = json::parse(ok.cert_payload);
    set_str(cj, "verdict", "unknown");
    p = ok; p.cert_payload = json::write(cj);
    r = run_doc(base_doc(), p);
    check(!r.ok && has_diag(r, "not proof-grade"), "E6 non-proof-grade verdict refused");

    // E7: domain mismatch (narrower domain must not authorize a wider one).
    cj = json::parse(ok.cert_payload);
    set_int(sub(cj, "domain"), "width", 4);
    p = ok; p.cert_payload = json::write(cj);
    r = run_doc(base_doc(), p);
    check(!r.ok && has_diag(r, "does not exactly cover"),
          "E7 certificate domain narrower than obligation refused");

    // E8: obligation id mismatch.
    cj = json::parse(ok.cert_payload);
    set_str(cj, "obligation", "ob-other");
    p = ok; p.cert_payload = json::write(cj);
    r = run_doc(base_doc(), p);
    check(!r.ok && has_diag(r, "obligation mismatch"),
          "E8 certificate bound to a different obligation refused");

    // E9: obligation kind mismatch.
    cj = json::parse(ok.cert_payload);
    set_str(cj, "kind", "refinement");
    p = ok; p.cert_payload = json::write(cj);
    r = run_doc(base_doc(), p);
    check(!r.ok && has_diag(r, "kind mismatch"), "E9 obligation kind mismatch refused");

    // E10: unsupported replay scheme ("trust me").
    cj = json::parse(ok.cert_payload);
    set_str(sub(cj, "replay"), "scheme", "trust-me");
    p = ok; p.cert_payload = json::write(cj);
    r = run_doc(base_doc(), p);
    check(!r.ok && has_diag(r, "unsupported replay scheme"),
          "E10 unsupported replay scheme refused");

    // E11: no evidence digest.
    cj = json::parse(ok.cert_payload);
    del_key(cj, "evidence");
    p = ok; p.cert_payload = json::write(cj);
    r = run_doc(base_doc(), p);
    check(!r.ok && has_diag(r, "evidence"), "E11 certificate without evidence refused");

    // E12: witness hashes do not match the artifacts.
    cj = json::parse(ok.cert_payload);
    set_int(cj, "source_hash", 12345);
    p = ok; p.cert_payload = json::write(cj);
    r = run_doc(base_doc(), p);
    check(!r.ok && has_diag(r, "do not match the artifacts"),
          "E12 certificate hashes not bound to the artifacts refused");

    // E13: hashes claim the real source term but the witness is a different
    // term -- the certificate is inconsistent with itself.
    cj = json::parse(ok.cert_payload);
    set_str(sub(cj, "replay"), "lhs", expr_to_sexp(f.bad));
    p = ok; p.cert_payload = json::write(cj);
    r = run_doc(base_doc(), p);
    check(!r.ok && has_diag(r, "not the source artifact's declared semantics"),
          "E13 certificate witness unrelated to the source artifact refused");
  }

  // =====================================================================
  // F. Semantics binding: no semantics, undeclared variable, effectful term.
  // =====================================================================
  {
    Params p = ok;
    p.src_payload = "{\"model\":\"m\"}";
    strict::StrictRun r = run_doc(base_doc(), p);
    check(!r.ok && has_diag(r, "declares no formal 'semantics'"),
          "F1 artifact without declared semantics refused");

    SemExpr sy = e_bin(Op::Add, e_var("y", 8), e_const(1, 8));
    SemExpr ty = e_bin(Op::Add, e_const(1, 8), e_var("y", 8));
    p = ok;
    p.src_payload = payload(sy);
    p.tgt_payload = payload(ty);
    p.cert_payload = f.cert(sy, ty);
    r = run_doc(base_doc(), p);
    check(!r.ok && has_diag(r, "not declared in the domain"),
          "F2 unknown free variable in witness refused");

    SemExpr eff = e_load(8, e_const(0, 8));
    p = ok;
    p.src_payload = payload(eff);
    p.tgt_payload = payload(eff);
    p.cert_payload = f.cert(eff, eff);
    r = run_doc(base_doc(), p);
    check(!r.ok && has_diag(r, "unsupported effectful"),
          "F3 effectful witness refused (no silent proof)");

    // width mismatch between artifact semantics and obligation domain
    SemExpr w16 = e_bin(Op::Add, e_var("x", 16), e_const(1, 16));
    p = ok;
    p.src_payload = payload(w16);
    p.tgt_payload = payload(w16);
    p.cert_payload = f.cert(w16, w16);
    r = run_doc(base_doc(), p);
    check(!r.ok && has_diag(r, "does not match obligation"),
          "F4 artifact semantics width outside the obligation domain refused");
  }

  // =====================================================================
  // G. Explicit dependency resolution / ACK.
  // =====================================================================
  {
    auto ack_none = [](const strict::StrictStage &,
                       const std::map<std::string, strict::StrictArtifact> &) {
      return strict::StrictAcks{};
    };
    auto ack_wrong_prov = [](const strict::StrictStage &s,
                             const std::map<std::string, strict::StrictArtifact> &av) {
      strict::StrictAcks a;
      for (const auto &n : s.needs) a.emplace_back(n, av.at(n).provenance);
      if (!a.empty()) a.back().second = 0;
      return a;
    };
    auto ack_dup = [](const strict::StrictStage &s,
                      const std::map<std::string, strict::StrictArtifact> &av) {
      strict::StrictAcks a;
      for (const auto &n : s.needs) a.emplace_back(n, av.at(n).provenance);
      if (!s.needs.empty())
        a.emplace_back(s.needs.front(), av.at(s.needs.front()).provenance);
      return a;
    };
    auto ack_extra = [](const strict::StrictStage &s,
                        const std::map<std::string, strict::StrictArtifact> &av) {
      strict::StrictAcks a;
      for (const auto &n : s.needs) a.emplace_back(n, av.at(n).provenance);
      a.emplace_back("ghost", 0);
      return a;
    };

    strict::StrictRun r = run_doc(base_doc(), ok, ack_none);
    check(!r.ok && has_diag(r, "resolution mismatch"),
          "G1 stage that acks no dependencies refused");

    r = run_doc(base_doc(), ok, ack_wrong_prov);
    check(!r.ok && has_diag(r, "stale/ambiguous dependency"),
          "G2 ack with a stale provenance refused");

    r = run_doc(base_doc(), ok, ack_dup);
    check(!r.ok && has_diag(r, "resolution mismatch"),
          "G3 duplicate ack refused");

    r = run_doc(base_doc(), ok, ack_extra);
    check(!r.ok && has_diag(r, "resolution mismatch"),
          "G4 ack of an undeclared dependency refused");

    r = run_doc(base_doc(), ok, nullptr);
    check(!r.ok && has_diag(r, "no explicit dependency resolution"),
          "G5 missing resolver hook refused");

    strict::StrictParse pr = strict::parse_strict_pipeline(json::write(base_doc()));
    strict::StrictRun rr = strict::execute_strict(pr.pipeline, nullptr, ack_all);
    check(!rr.ok && has_diag(rr, "no stage runner"), "G6 missing runner refused");
  }

  // =====================================================================
  // H. Runner contract: wrong types, undeclared outputs, hand-built structs.
  // =====================================================================
  {
    Params p = ok;
    p.tgt_type = "facts";
    strict::StrictRun r = run_doc(base_doc(), p);
    check(!r.ok && has_diag(r, "wrong artifact type"),
          "H1 wrong output artifact type refused");

    auto extra_runner = [](const strict::StrictStage &s,
                           const std::map<std::string, strict::StrictArtifact> &) {
      strict::StrictOutputs out;
      Artifact a;
      a.type = s.produces.empty() ? "program" : "program";
      a.payload_json = "{\"semantics\":\"(Const 8 0)\"}";
      for (const auto &n : s.produces) { a.id = n; out.by_name[n] = a; }
      a.id = "ghost"; a.type = "program"; out.by_name["ghost"] = a;
      return out;
    };
    r = strict::execute_strict_text(json::write(base_doc()), extra_runner, ack_all);
    check(!r.ok && has_diag(r, "undeclared artifact"),
          "H2 undeclared produced artifact refused");

    // A hand-built StrictPipeline bypasses parse; it is re-validated.
    strict::StrictPipeline bp;
    bp.name = "hand-built";
    strict::StrictStage st;
    st.id = "ingest";
    st.facet = "ingest";
    st.produces = {"model"};
    bp.stages.push_back(st);
    strict::StrictRun hb = strict::execute_strict(bp, make_runner(ok), ack_all);
    check(!hb.ok && has_diag(hb, "untyped"),
          "H3 hand-built pipeline is re-validated and refused");
  }

  // =====================================================================
  // I. Determinism and deterministic invalidation.
  // =====================================================================
  {
    strict::StrictRun r1 = run_doc(base_doc(), ok);
    strict::StrictRun r1b = run_doc(base_doc(), ok);
    check(r1.ok && r1b.ok && r1.fingerprint() == r1b.fingerprint(),
          "I1 identical runs produce identical provenance fingerprints");

    Params p2 = ok;
    p2.src_payload = payload(f.src, "note", "v2"); // metadata change, same semantics
    strict::StrictRun r2 = run_doc(base_doc(), p2);
    strict::Invalidation iv = strict::compare_runs(r1, r2);
    check(r2.ok && has(iv.changed, "model") && has(iv.changed, "cert") &&
              has(iv.changed, "program"),
          "I2 changed input deterministically invalidates all descendants");
    check(r2.artifacts.at("cert").content_hash ==
              r1.artifacts.at("cert").content_hash,
          "I3 unchanged payload keeps its content hash while provenance moves");

    Params p3 = ok;
    json::J cj = json::parse(ok.cert_payload);
    set_str(cj, "solver", "exhaustive-bitvector-b");
    p3.cert_payload = json::write(cj);
    strict::StrictRun r3 = run_doc(base_doc(), p3);
    strict::Invalidation iv3 = strict::compare_runs(r1, r3);
    check(r3.ok && has(iv3.changed, "cert") && has(iv3.changed, "program") &&
              has(iv3.unchanged, "model"),
          "I4 changed certificate invalidates the artifact it authorized");

    check(!r1.artifacts.at("program").proof_authorized == false,
          "I5 positive control: authorized artifact flag is true");
  }

  // =====================================================================
  // J. DEFECT F-1: the legacy public path accepts non-proofs.
  //    These assertions DOCUMENT unsafe legacy behaviour that three frozen
  //    tests assert, so it cannot be changed from W06's files. The strict path
  //    is the fail-closed replacement; the legacy run states the truth.
  // =====================================================================
  {
    Pipeline lp;
    lp.name = "legacy";
    lp.stages = {
        Stage{"ingest", "ingest", {}, {"model"}, ""},
        Stage{"prove", "proof", {"model"}, {"certificate:ok"}, ""},
        Stage{"rewrite", "rewrite", {"model"}, {"program"}, "certificate:ok"},
    };
    auto runner = [](const Stage &s, const std::map<std::string, Artifact> &) {
      Artifact a;
      a.id = s.produces.empty() ? s.id : s.produces[0];
      a.type = s.id == "prove" ? "certificate" : "fact";
      a.payload_json = "{\"verified\":true}"; // not a replayable witness
      a.verified = true;
      return a;
    };
    PipelineRun lr = execute(lp, runner);
    check(!lr.ok, "J1 legacy execute() refuses verified==true as authorization (F-1 fixed)");
    check(!lr.authorization_established,
          "J2 legacy run reports authorization_established == false");
    check(has_diag([&] { strict::StrictRun s; for (auto &d : lr.diagnostics) s.diagnostics.push_back(d); return s; }(),
                   "defect F-1"),
          "J3 legacy run emits an explicit F-1 (not-a-proof) diagnostic");

    Artifact selfhash;
    selfhash.verified = true;
    selfhash.type = "certificate";
    selfhash.payload_json = [&] {
      Certificate c;
      c.kind = "equivalence";
      c.subject = "x";
      c.source_hash = 7;
      c.target_hash = 9;
      c.verdict = Verdict::Proved;
      c.solver = "reflexivity";
      c.rules = {"r"};
      c.evidence = Certificate::compute_evidence(c.source_hash, c.target_hash,
                                                 c.verdict, c.subject, c.rules);
      return c.to_json();
    }();
    std::string why;
    check(!certificate_ok(selfhash, why),
          "J4 legacy certificate_ok() refuses a self-hashed certificate (F-1 fixed)");
    check(why.find("F-1") != std::string::npos,
          "J4b the refusal names the fail-closed reason");

    Params p = ok;
    p.cert_payload = selfhash.payload_json;
    strict::StrictRun r = run_doc(base_doc(), p);
    check(!r.ok, "J5 the strict path refuses exactly that certificate");
  }

  std::cout << "\n==== PIPELINE AUTHORIZATION: PASS=" << g_pass
            << " FAIL=" << g_fail << " ====" << std::endl;
  return g_fail == 0 ? 0 : 1;
}
