// Executable host for examples/13-strict-pipeline/pipeline.json.
// The stage outputs are deliberately small examples, not a general IR runner.
#include <dynamo/pipeline.hpp>

#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace sem = dynamo::sem;
namespace strict = dynamo::sem::a10::strict;

enum class Mode { Valid, Missing, Forged, WrongTarget };

static std::string payload(const sem::SemExpr &expr) {
    auto j = sem::json::J::O();
    j.obj.emplace_back("semantics", sem::json::J::S(sem::expr_to_sexp(expr)));
    return sem::json::write(j);
}

static strict::StrictRun run(const std::string &document, Mode mode) {
    const auto source = sem::e_bin(sem::Op::Add, sem::e_var("x", 8),
                                   sem::e_const(1, 8));
    const auto target = sem::e_bin(sem::Op::Add, sem::e_const(1, 8),
                                   sem::e_var("x", 8));
    const auto wrong = sem::e_bin(sem::Op::Add, sem::e_var("x", 8),
                                  sem::e_const(2, 8));

    strict::StrictRunner runner = [=](const strict::StrictStage &stage,
                                      const std::map<std::string, strict::StrictArtifact> &) {
        strict::StrictOutputs out;
        sem::Artifact a;
        a.verified = true; // An untrusted producer claim, not authorization.
        if (stage.id == "ingest") {
            a.id = "source"; a.type = "program"; a.payload_json = payload(source);
        } else if (stage.id == "certify") {
            if (mode == Mode::Missing) return out;
            strict::ReplayCertificate cert;
            cert.obligation = "commute";
            cert.kind = "equivalence";
            cert.domain = {8, {"x"}};
            cert.lhs = sem::expr_to_sexp(source);
            // Forgery is internally self-consistent, but asserts x+1 == x+2.
            cert.rhs = sem::expr_to_sexp(mode == Mode::Forged ? wrong : target);
            cert.source_hash = strict::semantics_hash(cert.lhs);
            cert.target_hash = strict::semantics_hash(cert.rhs);
            cert.rules = {"docs/17-bitvector-semantics"};
            a.id = "certificate"; a.type = "certificate";
            a.payload_json = cert.to_json();
        } else if (stage.id == "rewrite") {
            a.id = "target"; a.type = "program";
            a.payload_json = payload(mode == Mode::WrongTarget || mode == Mode::Forged
                                         ? wrong : target);
        } else {
            throw std::runtime_error("unknown stage: " + stage.id);
        }
        out.by_name.emplace(a.id, a);
        return out;
    };
    strict::StrictResolver resolver = [](const strict::StrictStage &stage,
                                         const std::map<std::string, strict::StrictArtifact> &available) {
        strict::StrictAcks acks;
        for (const auto &name : stage.needs)
            acks.emplace_back(name, available.at(name).provenance);
        return acks;
    };
    return strict::execute_strict_text(document, runner, resolver);
}

static bool diagnostic_contains(const strict::StrictRun &run, const std::string &text) {
    for (const auto &d : run.diagnostics)
        if (d.find(text) != std::string::npos) return true;
    return false;
}

int main(int argc, char **argv) {
    const std::string path = argc > 1 ? argv[1] : "examples/13-strict-pipeline/pipeline.json";
    std::ifstream input(path);
    if (!input) {
        std::cerr << "cannot open pipeline: " << path << '\n';
        return 1;
    }
    const std::string document((std::istreambuf_iterator<char>(input)), {});
    unsigned failures = 0;
    auto check = [&](bool ok, const char *description) {
        std::cout << (ok ? "PASS: " : "FAIL: ") << description << '\n';
        if (!ok) ++failures;
    };
    const auto good = run(document, Mode::Valid);
    if (!good.ok)
        for (const auto &d : good.diagnostics) std::cerr << d << '\n';
    check(good.ok, "strict document executes");
    check(good.order == std::vector<std::string>{"ingest", "certify", "rewrite"},
          "stages execute in dependency order");
    check(good.replayed.count("rewrite") == 1 &&
              good.replayed.at("rewrite").canonical() == "w8:x,",
          "8-bit obligation is replayed");
    check(good.artifacts.count("target") && good.artifacts.at("target").proof_required &&
              good.artifacts.at("target").proof_authorized &&
              good.artifacts.at("target").consistent(),
          "only replay authorizes the target and seals provenance");
    const auto missing = run(document, Mode::Missing);
    check(!missing.ok && !missing.artifacts.count("target") &&
              diagnostic_contains(missing, "did not produce declared artifact certificate"),
          "missing certificate is refused without publishing target");
    const auto forged = run(document, Mode::Forged);
    check(!forged.ok && !forged.artifacts.count("target") &&
              diagnostic_contains(forged, "transformation NOT authorized"),
          "self-hashed false proof is refused without publishing target");
    const auto mismatch = run(document, Mode::WrongTarget);
    check(!mismatch.ok && !mismatch.artifacts.count("target") &&
              diagnostic_contains(mismatch, "transformation NOT authorized"),
          "valid proof for a different target is refused");
    return failures ? 1 : 0;
}
