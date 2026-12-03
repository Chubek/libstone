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

#include <cstdlib>
#include <exception>
#include <iostream>
#include <map>
#include <string>
#include <vector>

namespace {

void usage(std::ostream &os) {
    os << "usage: dynamo-execute-project --root DIR [--aux DIR]... "
          "[--primary NAME] [--width N] [--cases N]\n"
          "       [--seed-op OP --bind NAME=VALUE]...\n";
}

} // namespace

int main(int argc, char **argv) {
    std::string root;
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
        if (a == "--root") {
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

        std::cout << rep.to_json() << "\n";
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
