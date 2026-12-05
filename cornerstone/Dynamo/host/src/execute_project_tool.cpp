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
#include <filesystem>
#include <fstream>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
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

// ---------------------------------------------------------------------------
// Strict project schedules.
//
// A user-authored `dynamo.pipeline-strict/v1` document is read from disk,
// validated by `a10::strict::parse_strict_pipeline` (graph, typing, proof
// contract, version) plus the adapter catalogue below (which engine executes
// each stage), executed through `a10::strict::execute_strict`, and reported as
// `dynamo.facet-execution/v2`. `--replay` re-checks such a report in a fresh
// process without running any engine.
// ---------------------------------------------------------------------------
namespace strictrun {

using namespace dynamo::sem;
using namespace dynamo::sem::a14;
namespace strict = dynamo::sem::a10::strict;

static const char *kReportProtocol = "dynamo.facet-execution/v2";
static const char *kReplayProtocol = "dynamo.facet-execution-replay/v1";
static const char *kProgramProtocol = "dynamo.strict-program/v1";

static json::J S(const std::string &s) { return json::J::S(s); }
static json::J I(long long i) { return json::J::I(i); }
static json::J B(bool b) { return json::J::B(b); }
static json::J O() { return json::J::O(); }
static json::J A() { return json::J::A(); }
static json::J strings(const std::vector<std::string> &xs) {
    json::J a = A();
    for (const auto &x : xs) a.arr.push_back(S(x));
    return a;
}
static void put(json::J &o, const char *k, json::J v) {
    o.obj.emplace_back(k, std::move(v));
}
static std::string join(const std::vector<std::string> &v) {
    std::string r;
    for (const auto &x : v) r += (r.empty() ? "" : ", ") + x;
    return r;
}

enum class Adapter { IngestModel, TransformRewrite, CertifyClaim, AuthorizeReplay };

static const char *adapter_id(Adapter a) {
    switch (a) {
    case Adapter::IngestModel: return "ingest.model";
    case Adapter::TransformRewrite: return "transform.rewrite";
    case Adapter::CertifyClaim: return "certify.equivalence-claim";
    case Adapter::AuthorizeReplay: return "authorize.replay";
    }
    return "?";
}
static bool adapter_of(const std::string &s, Adapter &out) {
    if (s == "ingest.model") { out = Adapter::IngestModel; return true; }
    if (s == "transform.rewrite") { out = Adapter::TransformRewrite; return true; }
    if (s == "certify.equivalence-claim") { out = Adapter::CertifyClaim; return true; }
    if (s == "authorize.replay") { out = Adapter::AuthorizeReplay; return true; }
    return false;
}
// The engine each adapter binds to. Recorded in the report so a reader can see
// which real component produced each artifact.
static const char *engine_id(Adapter a) {
    switch (a) {
    case Adapter::IngestModel:
        return "a02::ingest_semantic_model + a14::program_from_semantics";
    case Adapter::TransformRewrite:
        return "a05::apply over the project's dynamo.rewrites/v1 rules";
    case Adapter::CertifyClaim:
        return "a10::strict::ReplayCertificate (claim construction, not a discharge)";
    case Adapter::AuthorizeReplay:
        return "a10::strict::auth::replay (executor-side discharge)";
    }
    return "?";
}

struct Binding {
    Adapter adapter = Adapter::IngestModel;
    std::string operation;                                  // ingest.model
    std::vector<std::pair<std::string, std::string>> operands; // ingest.model
    std::string from;                                       // transform/authorize
    std::string obligation;                                 // certify
    std::string proposal;                                   // certify
    std::size_t max_steps = 0;                              // transform
};

struct Document {
    std::string path, text;
    strict::StrictPipeline pipeline;
    std::map<std::string, Binding> bindings;
};

static bool keys_allowed(const json::J &o, std::initializer_list<const char *> allowed,
                         const std::string &where, std::vector<std::string> &errors) {
    bool ok = true;
    for (const auto &kv : o.obj) {
        bool found = false;
        for (const char *k : allowed)
            if (kv.first == k) found = true;
        if (!found) {
            errors.push_back(where + ": unknown key '" + kv.first + "'");
            ok = false;
        }
    }
    return ok;
}

// Reads one stage's `adapter` and `params`, and enforces the closed parameter
// surface of that adapter. Every mistake is collected, never thrown, so a bad
// document is diagnosed completely before anything runs.
static void read_adapter(const json::J &js, const std::string &where, Binding &b,
                         std::vector<std::string> &errors) {
    const std::string name = js.str("adapter");
    if (name.empty()) {
        errors.push_back(where + ": no 'adapter'; the driver executes only adapters "
                                 "it can name (ingest.model, transform.rewrite, "
                                 "certify.equivalence-claim, authorize.replay)");
        return;
    }
    if (!adapter_of(name, b.adapter)) {
        errors.push_back(where + ": unknown adapter '" + name +
                         "' (known: ingest.model, transform.rewrite, "
                         "certify.equivalence-claim, authorize.replay)");
        return;
    }
    bool has_from = false, has_ob = false, has_target = false, has_op = false;
    if (const json::J *params = js.get("params")) {
        if (params->k != json::J::K::Obj) {
            errors.push_back(where + ": 'params' must be an object");
            return;
        }
        keys_allowed(*params, {"operation", "bind", "from", "obligation", "target",
                               "max_steps"}, where + " params", errors);
        b.operation = params->str("operation");
        b.from = params->str("from");
        b.obligation = params->str("obligation");
        b.proposal = params->str("target");
        has_op = !b.operation.empty();
        has_from = !b.from.empty();
        has_ob = !b.obligation.empty();
        has_target = !b.proposal.empty();
        if (const json::J *bind = params->get("bind")) {
            if (bind->k != json::J::K::Obj) {
                errors.push_back(where + ": 'params.bind' must be an object");
            } else {
                for (const auto &kv : bind->obj) {
                    if (kv.second.k != json::J::K::Str || kv.second.s.empty()) {
                        errors.push_back(where + ": 'params.bind." + kv.first +
                                         "' must be a non-empty string");
                        continue;
                    }
                    b.operands.emplace_back(kv.first, kv.second.s);
                }
            }
        }
        if (const json::J *ms = params->get("max_steps")) {
            if (ms->k != json::J::K::Int || ms->i < 1 || ms->i > 1000)
                errors.push_back(where + ": 'params.max_steps' must be an integer in [1,1000]");
            else
                b.max_steps = static_cast<std::size_t>(ms->i);
        }
    }
    if (b.adapter == Adapter::IngestModel && !has_op)
        errors.push_back(where + ": adapter ingest.model requires 'params.operation'");
    if (b.adapter == Adapter::TransformRewrite && (has_op || has_ob || has_target))
        errors.push_back(where + ": adapter transform.rewrite accepts only "
                                 "'params.from' and 'params.max_steps'");
    if (b.adapter == Adapter::CertifyClaim) {
        if (!has_ob)
            errors.push_back(where + ": adapter certify.equivalence-claim requires "
                                     "'params.obligation'");
        if (!has_target)
            errors.push_back(where + ": adapter certify.equivalence-claim requires "
                                     "'params.target' (the proposal artifact it binds)");
        if (has_op || has_from)
            errors.push_back(where + ": adapter certify.equivalence-claim accepts only "
                                     "'params.obligation' and 'params.target'");
    }
    if (b.adapter == Adapter::AuthorizeReplay) {
        if (!has_from)
            errors.push_back(where + ": adapter authorize.replay requires 'params.from' "
                                     "(the proposal artifact it republishes)");
        if (has_op || has_ob || has_target)
            errors.push_back(where + ": adapter authorize.replay accepts only 'params.from'");
    }
}

// Reads and validates the schedule document. Returns false when the document
// must be refused; `errors` names every reason.
static bool read_document(const std::string &path, Document &doc,
                          std::vector<std::string> &errors) {
    std::ifstream file(path);
    if (!file) {
        errors.push_back("cannot read schedule '" + path + "'");
        return false;
    }
    doc.path = path;
    doc.text.assign(std::istreambuf_iterator<char>(file), {});

    json::J root;
    try {
        root = json::parse(doc.text);
    } catch (const std::exception &e) {
        errors.push_back(std::string("malformed schedule JSON: ") + e.what());
        return false;
    } catch (...) {
        errors.push_back("malformed schedule JSON");
        return false;
    }
    if (root.k != json::J::K::Obj) {
        errors.push_back("schedule document is not a JSON object");
        return false;
    }
    keys_allowed(root, {"protocol", "version", "name", "description", "stages",
                        "obligations"}, "schedule", errors);

    if (const std::vector<json::J> *stages = root.array("stages")) {
        for (const auto &js : *stages) {
            if (js.k != json::J::K::Obj) {
                errors.push_back("stage entry is not a JSON object");
                continue;
            }
            const std::string id = js.str("id");
            const std::string where = "stage '" + id + "'";
            keys_allowed(js, {"id", "facet", "adapter", "needs", "produces",
                              "input_types", "output_types", "certificate",
                              "obligation", "proof_required", "params"},
                         where, errors);
            Binding b;
            read_adapter(js, where, b, errors);
            if (!id.empty()) doc.bindings[id] = b;
        }
    } else {
        errors.push_back("schedule 'stages' is missing or not an array");
    }
    if (const std::vector<json::J> *obs = root.array("obligations")) {
        for (const auto &jo : *obs) {
            if (jo.k != json::J::K::Obj) {
                errors.push_back("obligation entry is not a JSON object");
                continue;
            }
            keys_allowed(jo, {"id", "kind", "source", "target", "width", "variables"},
                         "obligation '" + jo.str("id") + "'", errors);
        }
    } else {
        errors.push_back("schedule 'obligations' is missing or not an array");
    }

    // The graph/typing/proof contract. Runs on the text, exactly as
    // a10::strict::execute_strict would, but before any adapter is bound.
    const strict::StrictParse pr = strict::parse_strict_pipeline(doc.text);
    if (!pr.ok) {
        for (const auto &e : pr.errors) errors.push_back("schedule refused: " + e);
    } else {
        doc.pipeline = pr.pipeline;
        for (const auto &s : doc.pipeline.stages)
            if (!doc.bindings.count(s.id))
                errors.push_back("stage '" + s.id + "' has no adapter; refusing an "
                                 "unexecutable stage");
        for (const auto &kv : doc.bindings) {
            bool declared = false;
            for (const auto &s : doc.pipeline.stages)
                if (s.id == kv.first) declared = true;
            if (!declared)
                errors.push_back("adapter bound to undeclared stage '" + kv.first + "'");
        }
    }
    return errors.empty();
}

// Everything the runner needs, resolved once before execution.
struct Environment {
    const Discovery *primary = nullptr;
    const ModelCatalog *models = nullptr;
    const ContractCatalog *contracts = nullptr;
    ExecutorOptions opt;
    const Document *doc = nullptr;
    std::string model_name;
};

// Adapts a contract binding value to a typed operand: a fully numeric value
// becomes a constant at the operand width, anything else a free variable.
static bool binding_expr(const std::string &value, unsigned width, SemExpr &out) {
    const std::size_t first = value.find_first_not_of("+-0123456789abcdefABCDEFxX");
    if (!value.empty() && first == std::string::npos) {
        try {
            std::size_t used = 0;
            const long long n = std::stoll(value, &used, 0);
            if (used == value.size()) {
                out = e_const(n, width);
                return true;
            }
        } catch (...) {
        }
    }
    out = e_var(value, width);
    return true;
}

// Builds the a05 rule set from the project's dynamo.rewrites/v1 contract.
static bool load_rules(const RewriteContract &contract,
                       std::vector<a05::RewriteRule> &rules, std::string &why) {
    if (!contract.ok) {
        why = "rewrite contract unusable: " + contract.error;
        return false;
    }
    for (const auto &spec : contract.rules) {
        a05::RewriteRule rule;
        rule.name = spec.name;
        rule.guard = spec.guard;
        rule.preserve = spec.preserve;
        std::string perr;
        if (!parse_contract_expr(spec.pattern, rule.pattern, perr) ||
            !parse_contract_expr(spec.replacement, rule.replacement, perr)) {
            why = "rule '" + spec.name + "' failed to parse: " + perr;
            return false;
        }
        rules.push_back(std::move(rule));
    }
    if (rules.empty()) {
        why = "rewrite contract declares no parseable rule";
        return false;
    }
    return true;
}

// Availability of every adapter and of the engine it needs. This is the
// "missing adapters/engines" diagnosis: it runs on the document, the model
// catalog and the contract catalog before the first stage runs.
static bool preflight(const Environment &env, std::vector<std::string> &errors) {
    const auto &root = env.primary->project.root;
    for (const auto &stage : env.doc->pipeline.stages) {
        const Binding &b = env.doc->bindings.at(stage.id);
        const std::string where = "stage '" + stage.id + "' (" + adapter_id(b.adapter) + ")";
        switch (b.adapter) {
        case Adapter::IngestModel: {
            const ModelEntry *entry = env.models->find(env.model_name);
            if (!entry) {
                errors.push_back(where + ": no canonical semantic model resolves to this "
                                         "project; a declared *.sem.json is required");
                break;
            }
            if (!entry->validation_ok) {
                errors.push_back(where + ": model '" + entry->name +
                                 "' failed structural validation");
                break;
            }
            const OperationDecl *decl = entry->model.find(b.operation);
            if (!decl) {
                errors.push_back(where + ": model '" + entry->name +
                                 "' declares no operation '" + b.operation + "'");
                break;
            }
            std::set<std::string> declared, bound;
            for (const auto &operand : decl->operands) declared.insert(operand.name);
            for (const auto &kv : b.operands) {
                if (!declared.count(kv.first)) {
                    errors.push_back(where + ": 'params.bind." + kv.first +
                                     "' is not an operand of '" + b.operation + "'");
                    break;
                }
                bound.insert(kv.first);
            }
            for (const auto &name : declared)
                if (!bound.count(name))
                    errors.push_back(where + ": operand '" + name + "' of '" +
                                     b.operation + "' is unbound");
            break;
        }
        case Adapter::TransformRewrite: {
            const RewriteContract *contract = env.contracts->find_rewrites(root);
            if (!contract) {
                errors.push_back(where + ": no dynamo.rewrites/v1 contract is declared; "
                                         "the rewrite engine has no rules to apply");
                break;
            }
            std::vector<a05::RewriteRule> rules;
            std::string why;
            if (!load_rules(*contract, rules, why))
                errors.push_back(where + ": " + why);
            break;
        }
        case Adapter::CertifyClaim:
        case Adapter::AuthorizeReplay: {
            const std::string ob_id = b.adapter == Adapter::CertifyClaim
                                          ? b.obligation
                                          : stage.obligation;
            const auto it = env.doc->pipeline.obligations.find(ob_id);
            if (it == env.doc->pipeline.obligations.end()) {
                errors.push_back(where + ": unknown obligation '" + ob_id + "'");
                break;
            }
            std::string why;
            if (!it->second.domain.well_formed(why)) {
                errors.push_back(where + ": obligation '" + ob_id + "': " + why);
                break;
            }
            if (it->second.kind != "equivalence" && it->second.kind != "rewrite") {
                errors.push_back(where + ": obligation '" + ob_id + "' kind '" +
                                 it->second.kind +
                                 "' is not replayable (only bit-vector equivalence is)");
                break;
            }
            if (b.adapter == Adapter::CertifyClaim) {
                bool src_ok = false, tgt_ok = false;
                for (const auto &n : stage.needs) {
                    if (n == it->second.source_artifact) src_ok = true;
                    if (n == b.proposal) tgt_ok = true;
                }
                if (!src_ok)
                    errors.push_back(where + ": it does not consume the obligation source '" +
                                     it->second.source_artifact + "'");
                if (!tgt_ok)
                    errors.push_back(where + ": 'params.target' '" + b.proposal +
                                     "' is not a declared input of the stage");
            } else {
                bool ok = false;
                for (const auto &n : stage.needs)
                    if (n == b.from) ok = true;
                if (!ok)
                    errors.push_back(where + ": 'params.from' '" + b.from +
                                     "' is not a declared input of the stage");
                if (stage.certificate.empty())
                    errors.push_back(where + ": the authorize stage declares no certificate "
                                             "artifact (a proof stage cannot be exempt)");
            }
            break;
        }
        }
    }
    return errors.empty();
}

// Reads the formal semantics an artifact DECLARES in its payload. A payload
// without one can never be bound to a proof obligation.
static bool semantics_of(const std::string &payload, SemExpr &out, std::string &why) {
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
    const std::string term = j.str("semantics");
    if (term.empty()) {
        why = "payload declares no 'semantics' term";
        return false;
    }
    try {
        out = sexp_to_expr(term);
    } catch (const std::exception &e) {
        why = std::string("payload 'semantics' is not a semantic term: ") + e.what();
        return false;
    } catch (...) {
        why = "payload 'semantics' is not a semantic term";
        return false;
    }
    return true;
}

static json::J program_json(const std::string &semantics, unsigned width,
                            const std::vector<std::string> &variables,
                            const std::string &origin, const std::string &engine) {
    json::J j = O();
    put(j, "protocol", S(kProgramProtocol));
    put(j, "semantics", S(semantics));
    put(j, "width", I(width));
    put(j, "variables", strings(variables));
    put(j, "origin", S(origin));
    put(j, "generator", S(engine));
    return j;
}

// The stage runner. Every adapter is a real engine call over the artifacts the
// stage declared it consumes; nothing is keyed on a stage id.
static strict::StrictOutputs run_adapter(
    const Environment &env, const strict::StrictStage &stage,
    const std::map<std::string, strict::StrictArtifact> &avail) {
    const Binding &b = env.doc->bindings.at(stage.id);
    if (stage.produces.empty())
        throw std::runtime_error("stage declares no output");
    const std::string produced = stage.produces.front();
    const auto ot = stage.output_types.find(produced);
    if (ot == stage.output_types.end())
        throw std::runtime_error("stage output '" + produced + "' has no declared type");
    dynamo::sem::Artifact artifact;
    artifact.id = produced;
    artifact.type = ot->second;

    switch (b.adapter) {
    case Adapter::IngestModel: {
        const ModelEntry *entry = env.models->find(env.model_name);
        if (!entry)
            throw std::runtime_error("no canonical semantic model resolves to this project");
        const OperationDecl *decl = entry->model.find(b.operation);
        if (!decl)
            throw std::runtime_error("model '" + entry->name + "' has no operation '" +
                                     b.operation + "'");
        std::map<std::string, SemExpr> subst;
        for (const auto &operand : decl->operands) {
            auto it = b.operands.begin();
            for (; it != b.operands.end(); ++it)
                if (it->first == operand.name) break;
            if (it == b.operands.end())
                throw std::runtime_error("operand '" + operand.name + "' is unbound");
            SemExpr e;
            binding_expr(it->second, operand.type.width, e);
            subst[operand.name] = e;
        }
        ProgramArtifact prog;
        std::string why;
        if (!program_from_semantics(entry->model, b.operation, subst, prog, why))
            throw std::runtime_error(why);
        json::J payload = program_json(expr_to_sexp(prog.expr), prog.width, prog.variables,
                                       prog.origin, engine_id(b.adapter));
        put(payload, "model", S(entry->name));
        put(payload, "operation", S(b.operation));
        artifact.payload_json = json::write(payload);
        break;
    }
    case Adapter::TransformRewrite: {
        const auto seed = avail.find(b.from);
        if (seed == avail.end())
            throw std::runtime_error("input artifact '" + b.from + "' is not available");
        SemExpr current;
        std::string why;
        if (!semantics_of(seed->second.payload_json, current, why))
            throw std::runtime_error("input artifact '" + b.from + "': " + why);
        const RewriteContract *contract =
            env.contracts->find_rewrites(env.primary->project.root);
        if (!contract)
            throw std::runtime_error("no dynamo.rewrites/v1 contract is declared");
        std::vector<a05::RewriteRule> rules;
        if (!load_rules(*contract, rules, why))
            throw std::runtime_error(why);
        const ModelEntry *entry = env.models->find(env.model_name);
        if (!entry)
            throw std::runtime_error("no canonical semantic model resolves to this project");

        const std::size_t limit = b.max_steps ? b.max_steps : env.opt.budget.max_steps;
        SemExpr cursor = current;
        json::J steps = A();
        std::size_t applied = 0, passes = 0;
        bool changed = true;
        while (changed && passes++ < env.opt.budget.max_depth) {
            changed = false;
            for (const auto &rule : rules) {
                if (applied >= limit) break;
                const a05::RewriteOutcome outcome =
                    a05::apply(entry->model, cursor, rule, env.opt.budget);
                if (outcome.status != RewriteStatus::Applied) continue;
                json::J step = O();
                put(step, "rule", S(rule.name));
                put(step, "before", S(expr_to_sexp(outcome.before)));
                put(step, "after", S(expr_to_sexp(outcome.after)));
                put(step, "engine", S("a05::apply"));
                put(step, "adopted", S(outcome.reason));
                steps.arr.push_back(std::move(step));
                cursor = outcome.after;
                ++applied;
                changed = true;
            }
        }
        if (!applied)
            throw std::runtime_error("no declared rule applied; refusing to publish a "
                                     "transformation that did not happen");
        json::J payload = program_json(expr_to_sexp(cursor), cursor.width,
                                       free_variables(cursor), "rewrite:" + contract->source_path,
                                       engine_id(b.adapter));
        put(payload, "source_semantics", S(expr_to_sexp(current)));
        put(payload, "rules_source", S(contract->source_path));
        put(payload, "steps", std::move(steps));
        artifact.payload_json = json::write(payload);
        break;
    }
    case Adapter::CertifyClaim: {
        const auto ob = env.doc->pipeline.obligations.find(b.obligation);
        if (ob == env.doc->pipeline.obligations.end())
            throw std::runtime_error("unknown obligation '" + b.obligation + "'");
        const auto src = avail.find(ob->second.source_artifact);
        if (src == avail.end())
            throw std::runtime_error("obligation source '" + ob->second.source_artifact +
                                     "' is not available");
        const auto proposal = avail.find(b.proposal);
        if (proposal == avail.end())
            throw std::runtime_error("proposal artifact '" + b.proposal + "' is not available");
        SemExpr lhs, rhs;
        std::string why;
        if (!semantics_of(src->second.payload_json, lhs, why))
            throw std::runtime_error("source artifact: " + why);
        if (!semantics_of(proposal->second.payload_json, rhs, why))
            throw std::runtime_error("proposal artifact: " + why);
        if (lhs.width != ob->second.domain.width || rhs.width != ob->second.domain.width)
            throw std::runtime_error("artifact semantics width (" + std::to_string(lhs.width) +
                                     "->" + std::to_string(rhs.width) +
                                     ") does not match obligation '" + ob->second.id +
                                     "' domain width " +
                                     std::to_string(ob->second.domain.width));
        strict::ReplayCertificate cert;
        cert.obligation = ob->second.id;
        cert.kind = ob->second.kind;
        cert.domain = ob->second.domain;
        cert.lhs = expr_to_sexp(lhs);
        cert.rhs = expr_to_sexp(rhs);
        cert.source_hash = strict::semantics_hash(cert.lhs);
        cert.target_hash = strict::semantics_hash(cert.rhs);
        cert.solver = "constructed-claim";
        // A producer claim. auth::replay re-executes the witness and never reads
        // this field, so it cannot discharge anything by itself.
        cert.verdict = Verdict::Proved;
        cert.rules = {"docs/17-bitvector-semantics"};
        artifact.payload_json = cert.to_json();
        break;
    }
    case Adapter::AuthorizeReplay: {
        const auto proposal = avail.find(b.from);
        if (proposal == avail.end())
            throw std::runtime_error("proposal artifact '" + b.from + "' is not available");
        if (proposal->second.type != artifact.type)
            throw std::runtime_error("proposal artifact '" + b.from + "' has type '" +
                                     proposal->second.type + "' but the stage publishes '" +
                                     artifact.type + "'");
        artifact.payload_json = proposal->second.payload_json;
        break;
    }
    }

    strict::StrictOutputs out;
    out.by_name.emplace(artifact.id, std::move(artifact));
    return out;
}

static strict::StrictAcks resolve_adapter(
    const strict::StrictStage &stage,
    const std::map<std::string, strict::StrictArtifact> &avail) {
    strict::StrictAcks acks;
    for (const auto &name : stage.needs) {
        const auto it = avail.find(name);
        if (it == avail.end())
            throw std::runtime_error("resolved input '" + name + "' is not available");
        acks.emplace_back(name, it->second.provenance);
    }
    return acks;
}

// The last executor diagnostic about one stage, or an empty string.
static std::string stage_detail(const strict::StrictRun &run, const std::string &id) {
    const std::string prefix = "stage " + id + " ";
    std::string found;
    for (const auto &d : run.diagnostics)
        if (d.compare(0, prefix.size(), prefix) == 0 && d.size() > prefix.size())
            found = d.substr(prefix.size());
    return found;
}

static std::string certificate_scheme(const std::string &payload) {
    try {
        const json::J j = json::parse(payload);
        const json::J *replay = j.get("replay");
        if (replay && replay->k == json::J::K::Obj) return replay->str("scheme");
    } catch (...) {
    }
    return "";
}

// dynamo.facet-execution/v2: one record per stage with the exact artifacts it
// consumed and published, the obligation it discharged, the evidence scheme,
// the verdict and the producer binding, plus every published artifact with its
// payload, declared semantics, content hash and provenance seal -- enough to
// re-check the obligations without re-running an engine.
static std::string build_report(const Environment &env, const strict::StrictRun &run) {
    const Document &doc = *env.doc;
    json::J report = O();
    put(report, "protocol", S(kReportProtocol));
    put(report, "mode", S("strict-schedule"));
    put(report, "ok", B(run.ok));
    put(report, "project", S(env.primary->project.name));
    put(report, "root", S(env.primary->project.root));

    json::J schedule = O();
    put(schedule, "path", S(doc.path));
    put(schedule, "protocol", S(strict::kPipelineProtocol));
    put(schedule, "version", S(doc.pipeline.version.to_string()));
    put(schedule, "name", S(doc.pipeline.name));
    put(schedule, "stable_id",
        I((long long)stable_id(std::string("dynamo.schedule/v1|") + doc.text)));
    put(schedule, "order", strings(run.order));
    put(report, "schedule", std::move(schedule));

    // Which stages published everything they declared.
    std::map<std::string, bool> complete;
    std::string refused_id;
    for (const auto &id : run.order) {
        const strict::StrictStage *stage = nullptr;
        for (const auto &s : doc.pipeline.stages)
            if (s.id == id) stage = &s;
        bool ok = stage != nullptr;
        if (ok)
            for (const auto &n : stage->produces)
                if (!run.artifacts.count(n)) ok = false;
        complete[id] = ok;
        if (!ok && refused_id.empty()) refused_id = id;
    }

    json::J stages = A();
    for (std::size_t i = 0; i < run.order.size(); ++i) {
        const std::string &id = run.order[i];
        const strict::StrictStage *found = nullptr;
        for (const auto &s : doc.pipeline.stages)
            if (s.id == id) found = &s;
        if (!found) continue;
        const strict::StrictStage &s = *found;
        const Binding &b = doc.bindings.at(s.id);

        std::string verdict;
        if (!complete[s.id])
            verdict = refused_id == s.id ? "refused" : "not-run";
        else
            verdict = s.proof_required ? "proved" : "not-required";

        json::J sr = O();
        put(sr, "id", S(s.id));
        put(sr, "facet", S(s.facet));
        put(sr, "adapter", S(adapter_id(b.adapter)));
        put(sr, "order", I((long long)i));
        put(sr, "needs", strings(s.needs));
        put(sr, "produces", strings(s.produces));

        json::J inputs = A();
        for (const auto &n : s.needs) {
            json::J e = O();
            put(e, "name", S(n));
            const auto it = run.artifacts.find(n);
            put(e, "artifact", S(it == run.artifacts.end() ? std::string() : it->second.id));
            put(e, "type", S(it == run.artifacts.end() ? std::string() : it->second.type));
            put(e, "content_hash",
                I(it == run.artifacts.end() ? 0 : (long long)it->second.content_hash));
            put(e, "provenance",
                I(it == run.artifacts.end() ? 0 : (long long)it->second.provenance));
            inputs.arr.push_back(std::move(e));
        }
        put(sr, "inputs", std::move(inputs));

        json::J outputs = A();
        for (const auto &n : s.produces) {
            const auto it = run.artifacts.find(n);
            if (it == run.artifacts.end()) continue; // refused: nothing published
            json::J e = O();
            put(e, "id", S(n));
            put(e, "type", S(it->second.type));
            put(e, "content_hash", I((long long)it->second.content_hash));
            put(e, "provenance", I((long long)it->second.provenance));
            put(e, "proof_authorized", B(it->second.proof_authorized));
            outputs.arr.push_back(std::move(e));
        }
        put(sr, "outputs", std::move(outputs));

        json::J certificate = json::J();
        const auto cit = s.certificate.empty() ? run.artifacts.end()
                                               : run.artifacts.find(s.certificate);
        if (cit != run.artifacts.end()) {
            certificate = O();
            put(certificate, "artifact", S(cit->second.id));
            put(certificate, "content_hash", I((long long)cit->second.content_hash));
            put(certificate, "provenance", I((long long)cit->second.provenance));
        }
        put(sr, "certificate", std::move(certificate));

        json::J obligation = json::J();
        const auto oit = s.obligation.empty()
                             ? doc.pipeline.obligations.end()
                             : doc.pipeline.obligations.find(s.obligation);
        if (oit != doc.pipeline.obligations.end()) {
            obligation = O();
            put(obligation, "id", S(oit->second.id));
            put(obligation, "kind", S(oit->second.kind));
            put(obligation, "source", S(oit->second.source_artifact));
            put(obligation, "target", S(oit->second.target_artifact));
            put(obligation, "width", I((long long)oit->second.domain.width));
            put(obligation, "variables", strings(oit->second.domain.variables));
        }
        put(sr, "obligation", std::move(obligation));

        json::J evidence = O();
        std::string scheme, domain;
        if (oit != doc.pipeline.obligations.end()) domain = oit->second.domain.canonical();
        if (cit != run.artifacts.end()) scheme = certificate_scheme(cit->second.payload_json);
        put(evidence, "scheme", S(scheme));
        put(evidence, "domain", S(domain));
        put(evidence, "authorized",
            B(cit != run.artifacts.end() && complete[s.id] && s.proof_required));
        put(evidence, "detail", S(stage_detail(run, s.id)));
        put(evidence, "replayable", B(s.proof_required && cit != run.artifacts.end()));
        put(sr, "evidence", std::move(evidence));

        put(sr, "verdict", S(verdict));
        json::J producer = O();
        put(producer, "stage", S(s.id));
        put(producer, "engine", S(engine_id(b.adapter)));
        put(sr, "producer", std::move(producer));
        stages.arr.push_back(std::move(sr));
    }
    put(report, "stages", std::move(stages));

    json::J artifacts = A();
    for (const auto &kv : run.artifacts) {
        const strict::StrictArtifact &a = kv.second;
        json::J e = O();
        put(e, "id", S(a.id));
        put(e, "type", S(a.type));
        put(e, "producer", S(a.producer));
        put(e, "content_hash", I((long long)a.content_hash));
        put(e, "provenance", I((long long)a.provenance));
        put(e, "proof_required", B(a.proof_required));
        put(e, "proof_authorized", B(a.proof_authorized));
        put(e, "verified_flag", B(a.verified_flag));
        json::J ins = A();
        for (const auto &in : a.inputs) {
            json::J x = O();
            put(x, "name", S(in.first));
            put(x, "provenance", I((long long)in.second));
            ins.arr.push_back(std::move(x));
        }
        put(e, "inputs", std::move(ins));
        put(e, "payload", S(a.payload_json));
        SemExpr expr;
        std::string why;
        if (strict::artifact_semantics(a, expr, why))
            put(e, "semantics", S(expr_to_sexp(expr)));
        else
            put(e, "semantics", json::J());
        artifacts.arr.push_back(std::move(e));
    }
    put(report, "artifacts", std::move(artifacts));

    json::J obligations = A();
    for (const auto &kv : doc.pipeline.obligations) {
        json::J o = O();
        put(o, "id", S(kv.second.id));
        put(o, "kind", S(kv.second.kind));
        put(o, "source", S(kv.second.source_artifact));
        put(o, "target", S(kv.second.target_artifact));
        put(o, "width", I((long long)kv.second.domain.width));
        put(o, "variables", strings(kv.second.domain.variables));
        put(o, "domain", S(kv.second.domain.canonical()));
        obligations.arr.push_back(std::move(o));
    }
    put(report, "obligations", std::move(obligations));
    put(report, "diagnostics", strings(run.diagnostics));

    const std::string digest = std::to_string(stable_id(json::write(report)));
    put(report, "digest", S(digest));
    return json::write(report);
}

// Executes the document and returns the v2 report. The document is the only
// schedule input: stages are matched by facet through the adapter catalogue,
// never by a known example id.
static std::string run_schedule(const Document &doc, const Environment &env) {
    const strict::StrictRun run = strict::execute_strict(
        doc.pipeline,
        [&](const strict::StrictStage &stage,
            const std::map<std::string, strict::StrictArtifact> &avail) {
            return run_adapter(env, stage, avail);
        },
        [](const strict::StrictStage &stage,
           const std::map<std::string, strict::StrictArtifact> &avail) {
            return resolve_adapter(stage, avail);
        });
    return build_report(env, run);
}

// ---------------------------------------------------------------------------
// Independent replay of a recorded report, in a fresh process.
//
// Re-derived here: every artifact's content hash and provenance seal, the
// dependency graph and its order, the producer binding of every published
// artifact, and -- for every proof-required stage -- the obligation itself,
// from the recorded payloads and certificate, by re-executing the witness over
// the declared finite domain.
//
// Merely re-read: the payloads of non-proof stages. Replay does not re-run
// ingest, rewrite or any other engine, so it cannot re-derive those payloads;
// it can only show that they are the exact bytes the seals cover. A producer
// claim ("verified") is never read as a discharge.
// ---------------------------------------------------------------------------
struct ReplaySummary {
    json::J report;
    bool ok = false;
};

static bool artifact_record(const json::J &e, strict::StrictArtifact &a, std::string &why) {
    a.id = e.str("id");
    a.type = e.str("type");
    a.producer = e.str("producer");
    a.payload_json = e.str("payload");
    a.content_hash = static_cast<EntityId>(e.num("content_hash", 0));
    a.provenance = static_cast<EntityId>(e.num("provenance", 0));
    a.proof_required = e.boolean("proof_required");
    a.proof_authorized = e.boolean("proof_authorized");
    a.verified_flag = e.boolean("verified_flag");
    if (a.id.empty()) {
        why = "artifact record without an id";
        return false;
    }
    if (a.payload_json.empty()) {
        why = "artifact '" + a.id + "' records no payload";
        return false;
    }
    if (const auto *ins = e.array("inputs"))
        for (const auto &x : *ins) {
            if (x.k != json::J::K::Obj) {
                why = "artifact '" + a.id + "' has a malformed input record";
                return false;
            }
            a.inputs.emplace_back(x.str("name"),
                                  static_cast<EntityId>(x.num("provenance", 0)));
        }
    return true;
}

static bool report_obligations(const json::J &root,
                               std::map<std::string, strict::Obligation> &out,
                               std::vector<std::string> &errors) {
    const auto *arr = root.array("obligations");
    if (!arr) {
        errors.push_back("report records no obligation list");
        return false;
    }
    for (const auto &o : *arr) {
        if (o.k != json::J::K::Obj) {
            errors.push_back("obligation record is not an object");
            continue;
        }
        strict::Obligation ob;
        ob.id = o.str("id");
        ob.kind = o.str("kind");
        ob.source_artifact = o.str("source");
        ob.target_artifact = o.str("target");
        ob.domain.width = static_cast<unsigned>(o.num("width", 0));
        if (const auto *vars = o.array("variables"))
            for (const auto &v : *vars)
                if (v.k == json::J::K::Str) ob.domain.variables.push_back(v.s);
        std::string why;
        if (ob.id.empty()) {
            errors.push_back("obligation record without an id");
            continue;
        }
        if (!ob.domain.well_formed(why))
            errors.push_back("obligation '" + ob.id + "': " + why);
        if (out.count(ob.id)) errors.push_back("duplicate obligation id '" + ob.id + "'");
        out[ob.id] = std::move(ob);
    }
    return errors.empty();
}

static ReplaySummary replay_recorded(const std::string &path) {
    ReplaySummary summary;
    std::vector<std::string> errors;
    json::J root;
    {
        std::ifstream file(path);
        if (!file) {
            errors.push_back("cannot read report '" + path + "'");
            summary.report = O();
            put(summary.report, "protocol", S(kReplayProtocol));
            put(summary.report, "ok", B(false));
            put(summary.report, "source_report", S(path));
            put(summary.report, "diagnostics", strings(errors));
            return summary;
        }
        const std::string text((std::istreambuf_iterator<char>(file)), {});
        try {
            root = json::parse(text);
        } catch (const std::exception &e) {
            errors.push_back(std::string("malformed report JSON: ") + e.what());
        } catch (...) {
            errors.push_back("malformed report JSON");
        }
    }
    if (root.k != json::J::K::Obj) {
        if (errors.empty()) errors.push_back("report is not a JSON object");
        summary.report = O();
        put(summary.report, "protocol", S(kReplayProtocol));
        put(summary.report, "ok", B(false));
        put(summary.report, "source_report", S(path));
        put(summary.report, "diagnostics", strings(errors));
        return summary;
    }

    if (root.str("protocol") != kReportProtocol)
        errors.push_back("unsupported report protocol '" + root.str("protocol") +
                         "' (expected " + std::string(kReportProtocol) + ")");
    if (root.str("mode") != "strict-schedule")
        errors.push_back("report mode is '" + root.str("mode") +
                         "', not 'strict-schedule'");
    const bool execution_ok = root.boolean("ok");

    // The report's own trailing checksum, over everything before it. This is an
    // integrity checksum, not a signature: it detects alteration, it does not
    // authenticate a producer. Proofs are re-derived below regardless.
    json::J without = root;
    std::string recorded_digest;
    if (!without.obj.empty() && without.obj.back().first == "digest" &&
        without.obj.back().second.k == json::J::K::Str) {
        recorded_digest = without.obj.back().second.s;
        without.obj.pop_back();
    }
    if (recorded_digest.empty()) {
        errors.push_back("report carries no trailing 'digest'");
    } else {
        const std::string want = std::to_string(stable_id(json::write(without)));
        if (want != recorded_digest)
            errors.push_back("report digest does not match its own contents (the recorded "
                             "report was altered or truncated)");
    }

    // Artifacts and their seals.
    std::map<std::string, strict::StrictArtifact> artifacts;
    if (const auto *arr = root.array("artifacts")) {
        for (const auto &e : *arr) {
            if (e.k != json::J::K::Obj) {
                errors.push_back("artifact record is not an object");
                continue;
            }
            strict::StrictArtifact a;
            std::string why;
            if (!artifact_record(e, a, why)) {
                errors.push_back(why);
                continue;
            }
            if (artifacts.count(a.id)) {
                errors.push_back("duplicate artifact id '" + a.id + "'");
                continue;
            }
            if (!a.consistent())
                errors.push_back("artifact '" + a.id + "' fails content-hash/provenance "
                                 "recomputation (payload, inputs or seal altered)");
            artifacts[a.id] = std::move(a);
        }
    } else {
        errors.push_back("report records no artifact list");
    }

    std::map<std::string, strict::Obligation> obligations;
    report_obligations(root, obligations, errors);

    // Stage graph and order.
    const auto *stage_arr = root.array("stages");
    if (!stage_arr) {
        errors.push_back("report records no stage list");
    } else {
        std::vector<strict::StrictStage> shape;
        std::map<std::string, std::size_t> index;
        for (std::size_t i = 0; i < stage_arr->size(); ++i) {
            const json::J &js = (*stage_arr)[i];
            if (js.k != json::J::K::Obj) {
                errors.push_back("stage record is not an object");
                continue;
            }
            strict::StrictStage s;
            s.id = js.str("id");
            s.facet = js.str("facet");
            if (const auto *n = js.array("needs"))
                for (const auto &x : *n)
                    if (x.k == json::J::K::Str) s.needs.push_back(x.s);
            if (const auto *p = js.array("produces"))
                for (const auto &x : *p)
                    if (x.k == json::J::K::Str) s.produces.push_back(x.s);
            if (s.id.empty()) {
                errors.push_back("stage record without an id");
                continue;
            }
            if (index.count(s.id)) errors.push_back("duplicate stage id '" + s.id + "'");
            index[s.id] = i;
            shape.push_back(std::move(s));
        }

        std::map<std::string, std::string> producer;
        for (const auto &s : shape)
            for (const auto &p : s.produces) {
                if (producer.count(p))
                    errors.push_back("artifact '" + p + "' is published by both '" +
                                     producer[p] + "' and '" + s.id +
                                     "' (producer binding ambiguous)");
                producer[p] = s.id;
            }
        for (const auto &s : shape)
            for (const auto &n : s.needs)
                if (!producer.count(n))
                    errors.push_back("stage '" + s.id + "' consumes '" + n +
                                     "' which no recorded stage publishes");
        std::vector<std::string> order;
        if (!strict::detail::topo(shape, order))
            errors.push_back("recorded stage graph has a dependency cycle");
        std::vector<std::string> recorded_order;
        if (const json::J *sch = root.get("schedule"))
            if (const auto *o = sch->array("order"))
                for (const auto &x : *o)
                    if (x.k == json::J::K::Str) recorded_order.push_back(x.s);
        if (!order.empty() && !recorded_order.empty() && order != recorded_order)
            errors.push_back("recorded stage order is not the dependency order of the "
                             "recorded graph");
    }

    json::J stage_out = A();
    json::J obligation_out = A();
    if (stage_arr) {
        for (const auto &js : *stage_arr) {
            const std::string id = js.str("id");
            const std::string verdict = js.str("verdict");
            std::string checked = "re-read";

            // The artifact this stage published (at most one for a proof stage;
            // several for a fan-out stage, all bound to this producer).
            std::vector<std::string> published;
            if (const auto *outs = js.array("outputs")) {
                for (const auto &o : *outs) {
                    const std::string aid = o.str("id");
                    const auto it = artifacts.find(aid);
                    if (it == artifacts.end()) {
                        errors.push_back("stage '" + id + "' publishes '" + aid +
                                         "' which the artifact list does not record");
                        continue;
                    }
                    if (it->second.producer != id)
                        errors.push_back("artifact '" + aid + "' is recorded as produced by '" +
                                         it->second.producer + "' but stage '" + id +
                                         "' claims to publish it (producer binding broken)");
                    if (static_cast<EntityId>(o.num("content_hash", 0)) != it->second.content_hash)
                        errors.push_back("stage '" + id + "' records content hash " +
                                         std::to_string(o.num("content_hash", 0)) +
                                         " for '" + aid + "' but the artifact is sealed at " +
                                         std::to_string(it->second.content_hash));
                    if (static_cast<EntityId>(o.num("provenance", 0)) != it->second.provenance)
                        errors.push_back("stage '" + id + "' records provenance " +
                                         std::to_string(o.num("provenance", 0)) +
                                         " for '" + aid + "' but the artifact is sealed at " +
                                         std::to_string(it->second.provenance));
                    published.push_back(aid);
                }
            }

            // Exact dependency edges: every consumed artifact must appear in the
            // published artifact's provenance under the same name and seal.
            if (const auto *ins = js.array("inputs")) {
                for (const auto &i : *ins) {
                    const std::string name = i.str("name");
                    const std::string aid = i.str("artifact");
                    const auto it = artifacts.find(aid);
                    if (it == artifacts.end()) {
                        errors.push_back("stage '" + id + "' input '" + name +
                                         "' names artifact '" + aid +
                                         "' which the artifact list does not record");
                        continue;
                    }
                    const auto prov = static_cast<EntityId>(i.num("provenance", 0));
                    if (prov != it->second.provenance)
                        errors.push_back("stage '" + id + "' input '" + name +
                                         "' records provenance " + std::to_string(prov) +
                                         " but artifact '" + aid + "' is sealed at " +
                                         std::to_string(it->second.provenance) +
                                         " (dependency edge altered)");
                    for (const auto &out : published) {
                        const auto &oa = artifacts.at(out);
                        bool edge = false;
                        for (const auto &in : oa.inputs)
                            if (in.first == name && in.second == it->second.provenance)
                                edge = true;
                        if (!edge)
                            errors.push_back("stage '" + id + "' input '" + name +
                                             "' is absent from the provenance of '" + out +
                                             "' (dependency edge altered)");
                    }
                }
            }

            // The obligation, re-derived from the recorded payloads.
            const json::J *ob_json = js.get("obligation");
            const bool has_obligation =
                ob_json && ob_json->k == json::J::K::Obj && !ob_json->str("id").empty();
            if (has_obligation) {
                const std::string ob_id = ob_json->str("id");
                const auto ob = obligations.find(ob_id);
                if (ob == obligations.end()) {
                    errors.push_back("stage '" + id + "' names obligation '" + ob_id +
                                     "' which the report does not declare");
                } else if (verdict != "proved") {
                    errors.push_back("stage '" + id + "' declares obligation '" + ob_id +
                                     "' but is recorded as '" + verdict +
                                     "' (a proof-required stage is proved or refused)");
                } else {
                    const auto src = artifacts.find(ob->second.source_artifact);
                    const auto tgt = artifacts.find(ob->second.target_artifact);
                    if (src == artifacts.end() || tgt == artifacts.end()) {
                        errors.push_back("obligation '" + ob_id + "' names an artifact the "
                                         "report does not record");
                    } else {
                        SemExpr lhs, rhs;
                        std::string why;
                        const bool lhs_ok = semantics_of(src->second.payload_json, lhs, why);
                        const bool rhs_ok = semantics_of(tgt->second.payload_json, rhs, why);
                        if (!lhs_ok || !rhs_ok) {
                            errors.push_back("obligation '" + ob_id +
                                             "': recorded payload declares no usable "
                                             "semantics (" + why + ")");
                        } else {
                            // The certificate edge.
                            const json::J *cert_json = js.get("certificate");
                            std::string cert_id, cert_why;
                            const strict::StrictArtifact *cert = nullptr;
                            if (!cert_json || cert_json->k != json::J::K::Obj ||
                                cert_json->str("artifact").empty()) {
                                cert_why = "the stage records no certificate artifact";
                            } else {
                                cert_id = cert_json->str("artifact");
                                const auto it = artifacts.find(cert_id);
                                if (it == artifacts.end()) {
                                    cert_why = "certificate artifact '" + cert_id +
                                               "' is not recorded";
                                } else if (it->second.type != "certificate") {
                                    cert_why = "artifact '" + cert_id +
                                               "' is not typed 'certificate'";
                                } else {
                                    cert = &it->second;
                                    for (const auto &out : published) {
                                        bool edge = false;
                                        for (const auto &in : artifacts.at(out).inputs)
                                            if (in.first == "@certificate" &&
                                                in.second == cert->provenance)
                                                edge = true;
                                        if (!edge)
                                            errors.push_back(
                                                "stage '" + id + "' certificate '" + cert_id +
                                                "' is absent from the provenance of '" + out +
                                                "' (certificate edge altered)");
                                    }
                                }
                            }
                            if (!cert) {
                                errors.push_back("stage '" + id + "' obligation '" + ob_id +
                                                 "' cannot be re-derived: " + cert_why);
                            } else {
                                strict::ReplayRequest rq;
                                rq.certificate_json = cert->payload_json;
                                rq.obligation_id = ob->second.id;
                                rq.kind = ob->second.kind;
                                rq.source_semantics = expr_to_sexp(lhs);
                                rq.target_semantics = expr_to_sexp(rhs);
                                rq.source_hash = strict::semantics_hash(rq.source_semantics);
                                rq.target_hash = strict::semantics_hash(rq.target_semantics);
                                rq.domain = ob->second.domain;
                                const strict::ReplayResult rr = strict::auth::replay(rq);
                                checked = "re-derived";
                                json::J o = O();
                                put(o, "id", S(ob_id));
                                put(o, "stage", S(id));
                                put(o, "kind", S(ob->second.kind));
                                put(o, "domain", S(ob->second.domain.canonical()));
                                put(o, "source", S(ob->second.source_artifact));
                                put(o, "target", S(ob->second.target_artifact));
                                put(o, "certificate", S(cert_id));
                                put(o, "scheme", S(certificate_scheme(cert->payload_json)));
                                put(o, "assignments", I((long long)rr.assignments));
                                put(o, "detail", S(rr.reason));
                                put(o, "verdict",
                                    S(rr.status == strict::ReplayStatus::Verified
                                          ? "proved"
                                          : (rr.status == strict::ReplayStatus::Unsupported
                                                 ? "unsupported"
                                                 : "disproved")));
                                obligation_out.arr.push_back(std::move(o));
                                if (!rr.verified())
                                    errors.push_back("obligation '" + ob_id + "' did not "
                                                     "re-derive: " + rr.reason);
                            }
                        }
                    }
                }
            } else if (verdict == "proved") {
                errors.push_back("stage '" + id + "' is recorded as proved but declares no "
                                 "obligation (nothing to discharge)");
            } else if (verdict != "not-required" && verdict != "refused" &&
                       verdict != "not-run") {
                errors.push_back("stage '" + id + "' has an unknown verdict '" + verdict + "'");
            }

            json::J o = O();
            put(o, "id", S(id));
            put(o, "verdict", S(verdict));
            put(o, "checked", S(checked));
            stage_out.arr.push_back(std::move(o));
        }
    }

    summary.ok = errors.empty();
    summary.report = O();
    put(summary.report, "protocol", S(kReplayProtocol));
    put(summary.report, "ok", B(summary.ok));
    put(summary.report, "source_report", S(path));
    put(summary.report, "execution_ok", B(execution_ok));
    put(summary.report, "stages", std::move(stage_out));
    put(summary.report, "obligations", std::move(obligation_out));
    put(summary.report, "diagnostics", strings(errors));
    return summary;
}

// A structured refusal report: the same v2 protocol, nothing executed, every
// reason listed. Emitted whenever a document is refused before execution.
static std::string refusal_report(const Discovery &primary, const std::string &path,
                                  const std::vector<std::string> &errors) {
    json::J report = O();
    put(report, "protocol", S(kReportProtocol));
    put(report, "mode", S("strict-schedule"));
    put(report, "ok", B(false));
    put(report, "project", S(primary.project.name));
    put(report, "root", S(primary.project.root));
    put(report, "schedule", [&] {
        json::J s = O();
        put(s, "path", S(path));
        put(s, "order", A());
        return s;
    }());
    put(report, "stages", A());
    put(report, "artifacts", A());
    put(report, "obligations", A());
    put(report, "diagnostics", strings(errors));
    const std::string digest = std::to_string(stable_id(json::write(report)));
    put(report, "digest", S(digest));
    return json::write(report);
}

// Discovers strict schedules the project DECLARES: every JSON document in the
// project's data-plane document set whose protocol is dynamo.pipeline-strict/v1.
static std::vector<std::string> declared_schedules(const Discovery &primary) {
    std::vector<std::string> found;
    for (const auto &path : primary.project.contract_documents) {
        const auto text = read_text_file(path);
        if (!text) continue;
        try {
            const json::J j = json::parse(*text);
            if (j.k == json::J::K::Obj && j.str("protocol") == strict::kPipelineProtocol)
                found.push_back(path);
        } catch (...) {
        }
    }
    return found;
}

// [[strictrun-append]]
} // namespace strictrun

void usage(std::ostream &os) {
    os << "usage: dynamo-execute-project --root DIR [--aux DIR]... "
          "[--primary NAME] [--width N] [--cases N]\n"
          "       [--seed-op OP --bind NAME=VALUE]...\n"
          "       [--schedule FILE] [--replay FILE] [--strict] [--certificate FILE]\n";
}

} // namespace

int main(int argc, char **argv) {
    bool legacy_replay = false;
    std::string root, certificate, schedule_path, replay_path;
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
            legacy_replay = true;
        } else if (a == "--schedule") {
            if (!schedule_path.empty()) {
                std::cerr << "dynamo-execute-project: --schedule given twice\n";
                return 2;
            }
            schedule_path = need("--schedule");
            if (schedule_path.empty()) return 2;
        } else if (a == "--replay") {
            if (!replay_path.empty()) {
                std::cerr << "dynamo-execute-project: --replay given twice\n";
                return 2;
            }
            replay_path = need("--replay");
            if (replay_path.empty()) return 2;
        } else if (a == "--certificate") {
            legacy_replay = true;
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
    if (root.empty() && replay_path.empty()) {
        usage(std::cerr);
        return 2;
    }
    if (!replay_path.empty() && (!schedule_path.empty() || legacy_replay)) {
        std::cerr << "dynamo-execute-project: --replay is exclusive with --schedule "
                     "and --strict\n";
        return 2;
    }

    // Replay of a recorded report: no project, no engine, no discovery.
    if (!replay_path.empty()) {
        const strictrun::ReplaySummary summary =
            strictrun::replay_recorded(replay_path);
        std::cout << dynamo::sem::json::write(summary.report) << "\n";
        if (!summary.ok) {
            std::cerr << "dynamo-execute-project: report replay refused\n";
            for (const auto &d : summary.report.array("diagnostics") ? *summary.report.array("diagnostics")
                                                                    : std::vector<dynamo::sem::json::J>{})
                if (d.k == dynamo::sem::json::J::K::Str)
                    std::cerr << "  " << d.s << "\n";
            return 1;
        }
        return 0;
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

        // Strict-schedule precedence: an explicit --schedule wins; otherwise the
        // single strict document the project DECLARES is used; several declared
        // documents are ambiguous and refused (never silently picked); --strict
        // keeps the legacy single-certificate path; none of these is the legacy
        // dynamo.pipeline/v1 or contract-derived path, unchanged.
        if (schedule_path.empty() && !legacy_replay) {
            const std::vector<std::string> declared =
                strictrun::declared_schedules(primary);
            if (declared.size() > 1) {
                std::vector<std::string> errors;
                errors.push_back("the project declares " + std::to_string(declared.size()) +
                                 " strict schedules (" + strictrun::join(declared) +
                                 "); refusing to choose one -- pass --schedule FILE");
                std::cout << strictrun::refusal_report(primary, "", errors) << "\n";
                for (const auto &e : errors) std::cerr << "  " << e << "\n";
                return 1;
            }
            if (declared.size() == 1) schedule_path = declared.front();
        }

        if (!schedule_path.empty()) {
            std::error_code ec;
            const std::string absolute =
                std::filesystem::absolute(schedule_path, ec).string();
            strictrun::Document doc;
            std::vector<std::string> errors;
            if (!strictrun::read_document(ec ? schedule_path : absolute, doc, errors)) {
                std::cout << strictrun::refusal_report(primary, absolute, errors) << "\n";
                std::cerr << "dynamo-execute-project: schedule refused ("
                          << errors.size() << " diagnostic(s)); nothing executed\n";
                for (const auto &e : errors) std::cerr << "  " << e << "\n";
                return 1;
            }
            strictrun::Environment env;
            env.primary = &primary;
            env.models = &models;
            env.contracts = &contracts;
            env.opt = opt;
            env.doc = &doc;
            env.model_name = models.primary_for(primary.project, opt.primary_model);
            std::vector<std::string> preflight_errors;
            if (!strictrun::preflight(env, preflight_errors)) {
                std::cout << strictrun::refusal_report(primary, absolute, preflight_errors)
                          << "\n";
                std::cerr << "dynamo-execute-project: schedule refused before execution ("
                          << preflight_errors.size() << " diagnostic(s))\n";
                for (const auto &e : preflight_errors) std::cerr << "  " << e << "\n";
                return 1;
            }
            const std::string report = strictrun::run_schedule(doc, env);
            std::cout << report << "\n";
            bool ok = false;
            try {
                ok = json::parse(report).boolean("ok");
            } catch (...) {
            }
            if (!ok) {
                std::cerr << "dynamo-execute-project: strict schedule did not complete; "
                             "see the report\n";
                return 1;
            }
            return 0;
        }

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

        std::cout << (legacy_replay ? publication::check(rep, certificate) : rep.to_json()) << "\n";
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
