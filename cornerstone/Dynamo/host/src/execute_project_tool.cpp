// Public driver surface for whole-project facet execution.
//
// This tool is the executable entry point for `dynamo execute`: it discovers a
// Dynamo project, loads the models and contracts it references, and runs the
// selected analysis/rewrite/proof/synthesis/lowering stages through the real
// engines. It prints one deterministic JSON report (dynamo.facet-execution/v1)
// and exits non-zero when the execution does not complete.
//
// Honest scope: the report distinguishes proof-grade results (sound
// canonicalization, re-derived certificates or a trusted external discharge)
// from finite-domain/differential EVIDENCE and from ground evaluation. Nothing
// here turns bounded execution or a self-reported verdict into a proof.

#include <dynamo/facet_executor.hpp>

#include <dynamo/pipeline.hpp>
#include <fstream>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <map>
#include <string>
#include <vector>

namespace {

namespace publication {
using namespace dynamo::sem;
namespace strict = a10::strict;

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

static json::J schedule(const strict::Domain &domain) {
  json::J d = O();
  d.obj.emplace_back("protocol", S(strict::kPipelineProtocol));
  d.obj.emplace_back("version", S("1.0.0"));
  d.obj.emplace_back("name", S("project-replay"));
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
  o.obj.emplace_back("width", I(domain.width));
  o.obj.emplace_back("variables", str_arr(domain.variables));
  obs.arr.push_back(std::move(o));
  d.obj.emplace_back("obligations", std::move(obs));
  return d;
}


std::string check_pair(const SemExpr &lhs, const SemExpr &rhs, const std::string *external) {
    std::set<std::string> vars;
    strict::auth::collect_vars(lhs, vars);
    strict::auth::collect_vars(rhs, vars);
    strict::Domain dom{lhs.width, {vars.begin(), vars.end()}};
    strict::ReplayCertificate c;
    c.obligation = "ob-equiv";
    c.kind = "equivalence";
    c.domain = dom;
    c.lhs = expr_to_sexp(lhs);
    c.rhs = expr_to_sexp(rhs);
    c.source_hash = strict::semantics_hash(c.lhs);
    c.target_hash = strict::semantics_hash(c.rhs);
    c.verdict = Verdict::Proved;
    c.solver = "independent-replay";
    c.rules = {"docs/17-bitvector-semantics"};

    auto runner = [&](const strict::StrictStage &stage, const auto &) {
        Artifact a;
        a.id = stage.produces.front();
        a.type = a.id == "cert" ? "certificate" : "program";
        if (a.id == "cert")
            a.payload_json = external ? *external : c.to_json();
        else
            a.payload_json = json::write(str_map({{"semantics", a.id == "model" ? c.lhs : c.rhs}}));
        strict::StrictOutputs out;
        out.by_name[a.id] = a;
        return out;
    };
    auto resolve = [](const strict::StrictStage &stage, const auto &available) {
        strict::StrictAcks acks;
        for (const auto &name : stage.needs)
            acks.emplace_back(name, available.at(name).provenance);
        return acks;
    };
    auto run = strict::execute_strict_text(json::write(schedule(dom)), runner, resolve);
    if (!run.ok || !run.replayed.count("transform"))
        throw std::runtime_error(run.diagnostics.empty() ? "missing replay" : run.diagnostics.front());
    return external ? *external : c.to_json();
}

std::string check(const a14::ExecutionReport &report, const std::string &path) {
    if (!report.ok) throw std::runtime_error("project execution failed");
    std::string certificate;
    if (!path.empty()) {
        std::ifstream file(path);
        if (!file) throw std::runtime_error("cannot read replay certificate");
        certificate.assign(std::istreambuf_iterator<char>(file), {});
    }
    unsigned programs = 0;
    auto proofs = O();
    for (const auto &[name, a] : report.artifacts) {
        if (a.kind == a14::ArtifactKind::Program) {
            ++programs;
            proofs.obj.emplace_back(name, json::parse(check_pair(a.program.seed, a.program.expr,
                path.empty() ? nullptr : &certificate)));
        } else if (a.kind == a14::ArtifactKind::Candidate) {
            proofs.obj.emplace_back(name, json::parse(check_pair(
                a.candidate.target, a.candidate.candidate, nullptr)));
        } else if (a.kind == a14::ArtifactKind::Lowered && !a.lower.verified) {
            throw std::runtime_error("unchecked lowering");
        }
    }
    if (!programs || (!path.empty() && programs != 1))
        throw std::runtime_error("missing or ambiguous rewrite program");
    auto result = json::parse(report.to_json());
    result.obj.emplace_back("strict_replay", std::move(proofs));
    return json::write(result);
}
}

void usage(std::ostream &os) {
    os << "usage: dynamo-execute-project --root DIR [--aux DIR]... "
          "[--primary NAME] [--width N] [--cases N]\n"
          "       [--seed-op OP --bind NAME=VALUE]...\n";
}

} // namespace

int main(int argc, char **argv) {
    bool replay = false;
    std::string root, certificate;
    std::vector<std::string> aux;
    std::string seed_op;
    std::map<std::string, std::string> bindings;
    dynamo::sem::a14::ExecutorOptions opt;

    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto need = [&](const char *what) -> const char * {
            if (i + 1 >= argc) {
                std::cerr << "dynamo-execute-project: " << what << " requires a value\n";
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "--strict") {
            replay = true;
        } else if (a == "--certificate") {
            replay = true;
            if (!certificate.empty()) return 2;
            certificate = need("--certificate");
            if (certificate.empty()) return 2;
        } else if (a == "--root") {
            root = need("--root");
        } else if (a == "--aux") {
            aux.emplace_back(need("--aux"));
        } else if (a == "--primary") {
            opt.primary_model = need("--primary");
        } else if (a == "--width") {
            opt.evidence_width = static_cast<std::size_t>(std::stoul(need("--width")));
        } else if (a == "--cases") {
            opt.evidence_cases = static_cast<std::size_t>(std::stoul(need("--cases")));
        } else if (a == "--seed-op") {
            seed_op = need("--seed-op");
        } else if (a == "--bind") {
            const std::string kv = need("--bind");
            const auto eq = kv.find('=');
            if (eq == std::string::npos || eq == 0) {
                std::cerr << "dynamo-execute-project: --bind expects NAME=VALUE\n";
                return 2;
            }
            bindings[kv.substr(0, eq)] = kv.substr(eq + 1);
        } else if (a == "-h" || a == "--help") {
            usage(std::cout);
            return 0;
        } else {
            std::cerr << "dynamo-execute-project: unknown argument '" << a << "'\n";
            usage(std::cerr);
            return 2;
        }
    }
    if (root.empty()) {
        usage(std::cerr);
        return 2;
    }

    try {
        using namespace dynamo::sem;
        using namespace dynamo::sem::a14;

        const Discovery primary = discover_project(root);
        std::vector<Discovery> projects;
        projects.push_back(primary);
        for (const auto &a : aux) projects.push_back(discover_project(a));

        const ModelCatalog models = load_models(projects, opt.budget);
        const ContractCatalog contracts = scan_contracts(projects);

        // Optional seed program, instantiated from the model's DECLARED
        // semantics. Numeric bindings become constants at the operand width;
        // non-numeric bindings become free variables of that width.
        if (!seed_op.empty()) {
            const std::string model_name =
                models.primary_for(primary.project, opt.primary_model);
            const ModelEntry *entry = models.find(model_name);
            if (!entry) {
                std::cerr << "dynamo-execute-project: no model named '" << model_name
                          << "' for --seed-op\n";
                return 1;
            }
            const OperationDecl *decl = entry->model.find(seed_op);
            if (!decl) {
                std::cerr << "dynamo-execute-project: model '" << model_name
                          << "' has no operation '" << seed_op << "'\n";
                return 1;
            }
            std::map<std::string, SemExpr> subst;
            for (const auto &operand : decl->operands) {
                auto it = bindings.find(operand.name);
                if (it == bindings.end()) {
                    std::cerr << "dynamo-execute-project: missing --bind " << operand.name
                              << "=" << operand.name << " for --seed-op " << seed_op << "\n";
                    return 1;
                }
                const std::string &v = it->second;
                bool numeric = !v.empty() &&
                               v.find_first_not_of("+-0123456789abcdefABCDEFxX") ==
                                   std::string::npos;
                if (numeric) {
                    long long n = 0;
                    try {
                        std::size_t used = 0;
                        n = std::stoll(v, &used, 0);
                        if (used != v.size()) numeric = false;
                    } catch (...) {
                        numeric = false;
                    }
                    if (numeric) {
                        subst[operand.name] = e_const(n, operand.type.width);
                        continue;
                    }
                }
                subst[operand.name] = e_var(v, operand.type.width);
            }
            std::string why;
            if (!program_from_semantics(entry->model, seed_op, subst, opt.seed_program, why)) {
                std::cerr << "dynamo-execute-project: cannot build seed program: " << why << "\n";
                return 1;
            }
            opt.have_seed_program = true;
        }

        const ExecutionReport rep = execute_project(primary, contracts, models, opt);

        std::cout << (replay ? publication::check(rep, certificate) : rep.to_json()) << "\n";
        if (!rep.ok) {
            std::cerr << "dynamo-execute-project: execution did not complete ("
                      << rep.diagnostics.size() << " diagnostic(s)); see the report\n";
            return 1;
        }
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "dynamo-execute-project: " << e.what() << "\n";
        return 1;
    } catch (...) {
        std::cerr << "dynamo-execute-project: unknown failure\n";
        return 1;
    }
}
