// dynamo-bundle -- offline certificate-bundle tool.
//
//   dynamo-bundle export      --fixture PATH [--producer NAME] [--pipeline NAME]
//   dynamo-bundle export      --run PATH --out PATH [--producer NAME]
//   dynamo-bundle verify      BUNDLE [--json]
//   dynamo-bundle replay      BUNDLE [--json] [--no-reexec] [--no-trust]
//   dynamo-bundle invalidate  BUNDLE --edit NAME=PATH [--edit NAME=PATH ...] [--json]
//
// No engine, no solver and no network are consulted by any subcommand: verify
// audits the record, replay re-executes the recorded witnesses in-process, and
// invalidate recomputes provenance seals. `export --fixture` runs the built-in
// demonstration pipeline (the W08 fixture: ingest -> certify -> rewrite ->
// certify2 -> rewrite2) so the tool is exercisable without a project; it is a
// demo run, labelled as such, and is not an engine.
//
// Exit codes: 0 success/authorized, 1 refusal or usage error, 2 artifacts were
// invalidated, 3 the bundle is valid but not every obligation re-derived as
// proved (replay only).
#include <dynamo/bundle.hpp>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

namespace sem = dynamo::sem;
namespace strict = dynamo::sem::a10::strict;
namespace b = dynamo::sem::a10::bundle;
namespace json = dynamo::sem::json;
namespace fs = std::filesystem;

namespace {

constexpr int kExitOk = 0;
constexpr int kExitRefused = 1;
constexpr int kExitInvalidated = 2;
constexpr int kExitNotProved = 3;

void usage() {
  std::cout
      << "dynamo-bundle -- versioned multi-artifact certificate bundles\n"
      << "\n"
      << "  export --fixture PATH [--producer NAME] [--pipeline NAME]\n"
      << "  export --run PATH --out PATH [--producer NAME] [--pipeline NAME]\n"
      << "  verify BUNDLE [--json]\n"
      << "  replay BUNDLE [--json] [--no-reexec] [--no-trust]\n"
      << "  invalidate BUNDLE --edit NAME=PATH [--edit ...] [--json]\n"
      << "\n"
      << "exit: 0 ok/authorized, 1 refused, 2 invalidated, 3 valid but not proved\n";
}

int fail(const std::string &code, const std::string &detail) {
  std::cerr << "dynamo-bundle: error [" << code << "]: " << detail << "\n";
  return kExitRefused;
}

bool read_file(const std::string &path, std::string &out, std::string &why) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    why = "cannot open '" + path + "'";
    return false;
  }
  out.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  if (!in.eof() && in.fail()) {
    why = "cannot read '" + path + "'";
    return false;
  }
  return true;
}

// Publish privately, then rename: a reader never observes a half-written
// bundle, and a failed write leaves the destination untouched.
bool write_private_then_rename(const std::string &path, const std::string &text,
                               std::string &why) {
  const fs::path dst(path);
  const fs::path tmp = dst.string() + ".tmp";
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out) {
      why = "cannot open '" + tmp.string() + "'";
      return false;
    }
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.flush();
    if (!out) {
      why = "cannot write '" + tmp.string() + "'";
      std::error_code ec;
      fs::remove(tmp, ec);
      return false;
    }
  }
  std::error_code ec;
  fs::rename(tmp, dst, ec);
  if (ec) {
    why = "cannot rename '" + tmp.string() + "' to '" + path + "': " + ec.message();
    fs::remove(tmp, ec);
    return false;
  }
  return true;
}

// ---------------------------------------------------------------------------
// The built-in demonstration run. Same shape as host/tests/bundle_replay_test:
//   source --(ob1)--> target --(ob2)--> final, plus an unrelated `note`.
// ---------------------------------------------------------------------------
std::string program_payload(const sem::SemExpr &e) {
  json::J j = json::J::O();
  j.obj.emplace_back("semantics", json::J::S(sem::expr_to_sexp(e)));
  return json::write(j);
}

std::string facts_payload() {
  json::J j = json::J::O();
  json::J a = json::J::A();
  a.arr.push_back(json::J::S("independent"));
  j.obj.emplace_back("facts", std::move(a));
  return json::write(j);
}

std::string cert_payload(const std::string &obligation, const sem::SemExpr &lhs,
                         const sem::SemExpr &rhs) {
  strict::ReplayCertificate c;
  c.obligation = obligation;
  c.kind = "equivalence";
  c.domain = {8, {"x"}};
  c.lhs = sem::expr_to_sexp(lhs);
  c.rhs = sem::expr_to_sexp(rhs);
  c.source_hash = strict::semantics_hash(c.lhs);
  c.target_hash = strict::semantics_hash(c.rhs);
  c.rules = {"docs/17-bitvector-semantics"};
  return c.to_json();
}

const char *kFixturePipeline = R"({
  "protocol": "dynamo.pipeline-strict/v1",
  "version": "1.0.0",
  "name": "bundle-demo",
  "stages": [
    {"id": "ingest", "facet": "ingest", "needs": [], "produces": ["source", "note"],
     "input_types": {}, "output_types": {"source": "program", "note": "facts"}},
    {"id": "certify", "facet": "proof", "needs": ["source"], "produces": ["certificate"],
     "input_types": {"source": "program"}, "output_types": {"certificate": "certificate"}},
    {"id": "rewrite", "facet": "rewrite", "needs": ["source", "certificate"],
     "produces": ["target"],
     "input_types": {"source": "program", "certificate": "certificate"},
     "output_types": {"target": "program"},
     "certificate": "certificate", "obligation": "ob1"},
    {"id": "certify2", "facet": "proof", "needs": ["target"], "produces": ["certificate2"],
     "input_types": {"target": "program"}, "output_types": {"certificate2": "certificate"}},
    {"id": "rewrite2", "facet": "rewrite", "needs": ["target", "certificate2"],
     "produces": ["final"],
     "input_types": {"target": "program", "certificate2": "certificate"},
     "output_types": {"final": "program"},
     "certificate": "certificate2", "obligation": "ob2"}
  ],
  "obligations": [
    {"id": "ob1", "kind": "equivalence", "source": "source", "target": "target",
     "width": 8, "variables": ["x"]},
    {"id": "ob2", "kind": "equivalence", "source": "target", "target": "final",
     "width": 8, "variables": ["x"]}
  ]
})";

strict::StrictRun fixture_run() {
  const auto x = sem::e_var("x", 8);
  const auto one = sem::e_const(1, 8);
  const auto add_x_1 = sem::e_bin(sem::Op::Add, x, one);
  const auto add_1_x = sem::e_bin(sem::Op::Add, one, x);
  const std::map<std::string, std::string> payloads = {
      {"source", program_payload(add_x_1)},
      {"note", facts_payload()},
      {"certificate", cert_payload("ob1", add_x_1, add_1_x)},
      {"target", program_payload(add_1_x)},
      {"certificate2", cert_payload("ob2", add_1_x, add_x_1)},
      {"final", program_payload(add_x_1)},
  };
  const std::map<std::string, std::string> types = {
      {"source", "program"},          {"note", "facts"},
      {"certificate", "certificate"}, {"target", "program"},
      {"certificate2", "certificate"}, {"final", "program"}};
  strict::StrictRunner runner = [payloads, types](
                                    const strict::StrictStage &stage,
                                    const std::map<std::string, strict::StrictArtifact> &) {
    strict::StrictOutputs out;
    for (const auto &name : stage.produces) {
      sem::Artifact a;
      a.id = name;
      a.type = types.at(name);
      a.payload_json = payloads.at(name);
      out.by_name.emplace(name, a);
    }
    return out;
  };
  strict::StrictResolver resolver =
      [](const strict::StrictStage &stage,
         const std::map<std::string, strict::StrictArtifact> &available) {
        strict::StrictAcks acks;
        for (const auto &n : stage.needs)
          acks.emplace_back(n, available.at(n).provenance);
        return acks;
      };
  return strict::execute_strict_text(kFixturePipeline, runner, resolver);
}

json::J export_report(const b::Bundle &bundle, const std::string &path,
                      std::size_t bytes) {
  json::J j = json::J::O();
  j.obj.emplace_back("protocol", json::J::S(b::kReportProtocol));
  j.obj.emplace_back("operation", json::J::S("export"));
  j.obj.emplace_back("ok", json::J::B(true));
  j.obj.emplace_back("path", json::J::S(path));
  j.obj.emplace_back("bytes", json::J::I(static_cast<long long>(bytes)));
  j.obj.emplace_back("producer", json::J::S(bundle.producer_name));
  j.obj.emplace_back("pipeline", json::J::S(bundle.pipeline));
  j.obj.emplace_back("artifacts",
                     json::J::I(static_cast<long long>(bundle.artifacts.size())));
  j.obj.emplace_back("stages", json::J::I(static_cast<long long>(bundle.stages.size())));
  j.obj.emplace_back("outcomes", bundle.summary_json());
  return j;
}

void print_outcomes(const std::array<std::size_t, 7> &n) {
  bool first = true;
  for (b::Outcome o : b::kAllOutcomes) {
    if (n[b::outcome_index(o)] == 0) continue;
    std::cout << (first ? "" : " ") << b::to_string(o) << "="
              << n[b::outcome_index(o)];
    first = false;
  }
  if (first) std::cout << "none";
}

int cmd_export(int argc, char **argv) {
  std::string out_path, run_path, producer = b::kProducerName, pipeline = "bundle-demo";
  bool fixture = false, as_json = false;
  for (int i = 0; i < argc; ++i) {
    const std::string arg = argv[i];
    auto next = [&](const char *what) -> std::string {
      if (i + 1 >= argc) {
        fail("bundle.usage", std::string(what) + " needs a value");
        return std::string();
      }
      return argv[++i];
    };
    if (arg == "--fixture") {
      out_path = next("--fixture");
      fixture = true;
    } else if (arg == "--run") {
      run_path = next("--run");
    } else if (arg == "--out") {
      out_path = next("--out");
    } else if (arg == "--producer") {
      producer = next("--producer");
    } else if (arg == "--pipeline") {
      pipeline = next("--pipeline");
    } else if (arg == "--json") {
      as_json = true;
    } else {
      return fail("bundle.usage", "unknown option '" + arg + "'");
    }
  }
  (void)run_path;
  if (out_path.empty() || !fixture)
    return fail("bundle.usage",
                "export needs --fixture PATH (a recorded-run importer is not "
                "implemented; see docs/22-certificate-bundles.md)");

  b::ExportOptions opts;
  opts.producer_name = producer;
  opts.producer_version = b::kProducerVersion;
  opts.pipeline = pipeline;
  opts.inputs.push_back({"pipeline.json", "pipeline-document", kFixturePipeline});
  const b::ExportResult r = b::try_export_bundle(fixture_run(), opts);
  if (!r.ok) return fail(r.refusal.code, r.refusal.detail);

  const b::ImportResult audit = b::import_bundle(r.text);
  if (!audit.ok)
    return fail("bundle.self-audit",
                "the tool refused its own export: " + audit.refusal.code + ": " +
                    audit.refusal.detail);

  std::string why;
  if (!write_private_then_rename(out_path, r.text, why))
    return fail("bundle.write", why);
  if (as_json) {
    std::cout << b::detail::canonical(export_report(audit.bundle, out_path, r.text.size()))
              << "\n";
    return kExitOk;
  }
  std::cout << "exported " << r.text.size() << " bytes to " << out_path << "\n";
  std::cout << "artifacts=" << audit.bundle.artifacts.size()
            << " stages=" << audit.bundle.stages.size() << " outcomes=";
  print_outcomes(audit.bundle.summary());
  std::cout << "\n";
  return kExitOk;
}

int cmd_verify(int argc, char **argv) {
  std::string path;
  bool as_json = false;
  for (int i = 0; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--json") as_json = true;
    else if (arg.rfind("--", 0) == 0) return fail("bundle.usage", "unknown option '" + arg + "'");
    else if (path.empty()) path = arg;
    else return fail("bundle.usage", "verify takes one bundle path");
  }
  if (path.empty()) return fail("bundle.usage", "verify needs a bundle path");
  std::string text, why;
  if (!read_file(path, text, why)) return fail("bundle.read", why);
  const b::ImportResult ir = b::import_bundle(text);
  if (!ir.ok) {
    if (as_json) {
      json::J j = json::J::O();
      j.obj.emplace_back("protocol", json::J::S(b::kReportProtocol));
      j.obj.emplace_back("operation", json::J::S("verify"));
      j.obj.emplace_back("ok", json::J::B(false));
      j.obj.emplace_back("refusal", b::detail::refusal_json(ir.refusal));
      std::cout << b::detail::canonical(j) << "\n";
    }
    std::cerr << "dynamo-bundle: refused [" << ir.refusal.code << "]: "
              << ir.refusal.detail << "\n";
    return kExitRefused;
  }
  if (as_json) {
    json::J j = json::J::O();
    j.obj.emplace_back("protocol", json::J::S(b::kReportProtocol));
    j.obj.emplace_back("operation", json::J::S("verify"));
    j.obj.emplace_back("ok", json::J::B(true));
    j.obj.emplace_back("producer", json::J::S(ir.bundle.producer_name));
    j.obj.emplace_back("pipeline", json::J::S(ir.bundle.pipeline));
    j.obj.emplace_back("bytes", json::J::I(static_cast<long long>(text.size())));
    j.obj.emplace_back("artifacts",
                       json::J::I(static_cast<long long>(ir.bundle.artifacts.size())));
    j.obj.emplace_back("stages",
                       json::J::I(static_cast<long long>(ir.bundle.stages.size())));
    j.obj.emplace_back("outcomes", ir.bundle.summary_json());
    json::J st = json::J::A();
    for (const auto &s : ir.bundle.stages) {
      json::J e = json::J::O();
      e.obj.emplace_back("id", json::J::S(s.id));
      e.obj.emplace_back("obligation", json::J::S(s.obligation));
      e.obj.emplace_back("scheme", json::J::S(s.scheme));
      e.obj.emplace_back("outcome", json::J::S(std::string(b::to_string(s.recorded))));
      st.arr.push_back(std::move(e));
    }
    j.obj.emplace_back("stage_outcomes", std::move(st));
    std::cout << b::detail::canonical(j) << "\n";
  } else {
    std::cout << "verified: protocol=" << b::kProtocol
              << " producer=" << ir.bundle.producer_name
              << " pipeline=" << ir.bundle.pipeline
              << " artifacts=" << ir.bundle.artifacts.size()
              << " stages=" << ir.bundle.stages.size() << " outcomes=";
    print_outcomes(ir.bundle.summary());
    std::cout << "\n";
  }
  return kExitOk;
}

int cmd_replay(int argc, char **argv) {
  std::string path;
  bool as_json = false;
  b::ReplayOptions opts;
  for (int i = 0; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--json") as_json = true;
    else if (arg == "--no-reexec") opts.reexecute = false;
    else if (arg == "--no-trust") opts.accept_trust = false;
    else if (arg.rfind("--", 0) == 0) return fail("bundle.usage", "unknown option '" + arg + "'");
    else if (path.empty()) path = arg;
    else return fail("bundle.usage", "replay takes one bundle path");
  }
  if (path.empty()) return fail("bundle.usage", "replay needs a bundle path");
  std::string text, why;
  if (!read_file(path, text, why)) return fail("bundle.read", why);
  const b::ReplayReport rep = b::replay_bundle(text, opts);
  if (as_json) std::cout << rep.canonical() << "\n";
  else std::cout << rep.text();
  if (!rep.ok) {
    std::cerr << "dynamo-bundle: refused [" << rep.refusal.code << "]: "
              << rep.refusal.detail << "\n";
    return kExitRefused;
  }
  return rep.fully_proved ? kExitOk : kExitNotProved;
}

int cmd_invalidate(int argc, char **argv) {
  std::string path;
  bool as_json = false;
  std::vector<std::string> edit_args;
  for (int i = 0; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--json") as_json = true;
    else if (arg == "--edit") {
      if (i + 1 >= argc) return fail("bundle.usage", "--edit needs NAME=PATH");
      edit_args.push_back(argv[++i]);
    } else if (arg.rfind("--", 0) == 0)
      return fail("bundle.usage", "unknown option '" + arg + "'");
    else if (path.empty()) path = arg;
    else return fail("bundle.usage", "invalidate takes one bundle path");
  }
  if (path.empty()) return fail("bundle.usage", "invalidate needs a bundle path");
  std::string text, why;
  if (!read_file(path, text, why)) return fail("bundle.read", why);
  const b::ImportResult ir = b::import_bundle(text);
  if (!ir.ok) {
    std::cerr << "dynamo-bundle: refused [" << ir.refusal.code << "]: "
              << ir.refusal.detail << "\n";
    return kExitRefused;
  }
  std::vector<b::Edit> edits;
  for (const auto &spec : edit_args) {
    const auto eq = spec.find('=');
    if (eq == std::string::npos || eq == 0)
      return fail("bundle.usage", "--edit expects NAME=PATH, got '" + spec + "'");
    b::Edit e;
    e.name = spec.substr(0, eq);
    const std::string payload_path = spec.substr(eq + 1);
    if (!read_file(payload_path, e.payload, why)) return fail("bundle.read", why);
    edits.push_back(std::move(e));
  }
  if (edits.empty()) return fail("bundle.usage", "invalidate needs at least one --edit");
  const b::InvalidationReport rep = b::invalidate_bundle(ir.bundle, edits);
  if (as_json) std::cout << rep.canonical() << "\n";
  else std::cout << rep.text();
  if (!rep.ok) {
    std::cerr << "dynamo-bundle: refused [" << rep.refusal.code << "]: "
              << rep.refusal.detail << "\n";
    return kExitRefused;
  }
  return rep.invalidated.empty() ? kExitOk : kExitInvalidated;
}

} // namespace

int main(int argc, char **argv) {
  if (argc < 2) {
    usage();
    return kExitRefused;
  }
  const std::string cmd = argv[1];
  if (cmd == "--help" || cmd == "-h" || cmd == "help") {
    usage();
    return kExitOk;
  }
  if (cmd == "export") return cmd_export(argc - 2, argv + 2);
  if (cmd == "verify") return cmd_verify(argc - 2, argv + 2);
  if (cmd == "replay") return cmd_replay(argc - 2, argv + 2);
  if (cmd == "invalidate") return cmd_invalidate(argc - 2, argv + 2);
  usage();
  return fail("bundle.usage", "unknown subcommand '" + cmd + "'");
}
