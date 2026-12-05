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

#include <dynamo/bundle.hpp>
#include <dynamo/pipeline.hpp>
#include <dynamo/strict_operation.hpp>
#include <array>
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
namespace bundle = dynamo::sem::a10::bundle;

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

static constexpr std::size_t kMaxScheduleBytes = 1u << 20;
static constexpr std::size_t kMaxReportBytes = 16u << 20;

static std::string read_bounded(std::istream &file, std::size_t limit) {
    std::array<char, 8192> block;
    std::string text;
    while (file.read(block.data(), block.size()) || file.gcount()) {
        const auto count = static_cast<std::size_t>(file.gcount());
        if (count > limit - text.size()) throw std::runtime_error("file exceeds its byte limit");
        text.append(block.data(), count);
    }
    if (!file.eof()) throw std::runtime_error("file read failed");
    return text;
}

enum class Adapter {
    IngestModel, IngestOperation, AnalyzeAbstract, TransformRewrite, TransformSynthesis,
    TransformLowering, CertifyClaim, AuthorizeReplay
};

static const char *adapter_id(Adapter a) {
    switch (a) {
    case Adapter::IngestModel: return "ingest.model";
    case Adapter::IngestOperation: return "ingest.operation";
    case Adapter::AnalyzeAbstract: return "analyze.abstract";
    case Adapter::TransformRewrite: return "transform.rewrite";
    case Adapter::TransformSynthesis: return "transform.synthesis";
    case Adapter::TransformLowering: return "transform.lowering";
    case Adapter::CertifyClaim: return "certify.equivalence-claim";
    case Adapter::AuthorizeReplay: return "authorize.replay";
    }
    return "?";
}
static bool adapter_of(const std::string &s, Adapter &out) {
    if (s == "ingest.model") { out = Adapter::IngestModel; return true; }
    if (s == "ingest.operation") { out = Adapter::IngestOperation; return true; }
    if (s == "analyze.abstract") { out = Adapter::AnalyzeAbstract; return true; }
    if (s == "transform.rewrite") { out = Adapter::TransformRewrite; return true; }
    if (s == "transform.synthesis") { out = Adapter::TransformSynthesis; return true; }
    if (s == "transform.lowering") { out = Adapter::TransformLowering; return true; }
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
    case Adapter::IngestOperation:
        return "a02::ingest_semantic_model + strict::derive_operation_semantics";
    case Adapter::AnalyzeAbstract:
        return "a04::analyze";
    case Adapter::TransformRewrite:
        return "a05::apply over the project's dynamo.rewrites/v1 rules";
    case Adapter::TransformSynthesis:
        return "a07::synthesize_ext (verifier-gated search)";
    case Adapter::TransformLowering:
        return "a09::verify_lowering + a14::program_from_semantics";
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
    std::string lattice;                                    // analysis
    std::string target_model;                               // lowering
    std::size_t max_steps = 0;                              // transform
};

static bool proposes(Adapter a) {
    return a == Adapter::TransformRewrite || a == Adapter::TransformSynthesis ||
           a == Adapter::TransformLowering;
}

static const char *transformation_facet(Adapter a) {
    switch (a) {
    case Adapter::TransformRewrite: return "rewrite";
    case Adapter::TransformSynthesis: return "synthesis";
    case Adapter::TransformLowering: return "lowering";
    default: return "";
    }
}

struct Document {
    std::string path, text;
    strict::StrictPipeline pipeline;
    std::map<std::string, Binding> bindings;
};

// A proposal remains quarantined even when a legacy schedule calls its type
// "program". Derive the role from its producer, never from a type label chosen
// by the consumer.
static bool validate_adapter_edges(Document &doc, std::vector<std::string> &errors) {
    std::map<std::string, const strict::StrictStage *> producers;
    for (const auto &stage : doc.pipeline.stages)
        for (const auto &name : stage.produces) producers.emplace(name, &stage);

    for (const auto &stage : doc.pipeline.stages) {
        Binding &b = doc.bindings.at(stage.id);
        const auto fail = [&](const std::string &message) {
            errors.push_back("stage '" + stage.id + "' (" + adapter_id(b.adapter) +
                             "): " + message);
        };
        const auto input_is = [&](const std::string &name, const char *type) {
            const auto it = stage.input_types.find(name);
            return it != stage.input_types.end() && it->second == type;
        };
        const auto proposal_stage = [&](const std::string &name) -> const strict::StrictStage * {
            const auto it = producers.find(name);
            return it != producers.end() && proposes(doc.bindings.at(it->second->id).adapter)
                ? it->second : nullptr;
        };
        for (const auto &name : stage.needs) {
            if (proposal_stage(name) &&
                !(b.adapter == Adapter::CertifyClaim && name == b.proposal) &&
                !(b.adapter == Adapter::AuthorizeReplay && name == b.from))
                fail("input '" + name + "' is an unauthorized transformation proposal");
        }

        if (stage.produces.size() != 1) {
            fail("adapter requires exactly one output");
            continue;
        }
        const std::string &type = stage.output_types.at(stage.produces.front());
        const bool authorize = b.adapter == Adapter::AuthorizeReplay;
        if (stage.proof_required != authorize)
            fail("only authorize.replay may publish a proof-required stage output");

        if (b.adapter == Adapter::IngestModel || b.adapter == Adapter::IngestOperation) {
            if (!stage.needs.empty() || type != "program")
                fail("ingest requires no input and one program output");
        } else if (proposes(b.adapter) || b.adapter == Adapter::AnalyzeAbstract) {
            if (b.from.empty() && stage.needs.size() == 1) b.from = stage.needs.front();
            if (stage.needs.size() != 1 || !input_is(b.from, "program"))
                fail("requires exactly one program input named by params.from");
            if (b.adapter == Adapter::AnalyzeAbstract ? type != "facts" :
                type != "proposal" && !(b.adapter == Adapter::TransformRewrite && type == "program"))
                fail("incompatible artifact output type '" + type + "'");
        } else {
            const auto ob = doc.pipeline.obligations.find(authorize ? stage.obligation : b.obligation);
            if (ob == doc.pipeline.obligations.end()) {
                fail("unknown obligation");
                continue;
            }
            const auto &source = ob->second.source_artifact;
            if (!input_is(source, "program")) fail("obligation source must be a program input");
            const std::string &proposal = authorize ? b.from : b.proposal;
            const auto *maker = proposal_stage(proposal);
            if ((!input_is(proposal, "proposal") && !input_is(proposal, "program")) ||
                !maker || maker->needs != std::vector<std::string>{source})
                fail("must consume a transformation proposal made from the obligation source");
            if (authorize) {
                if (type != "program" || stage.needs.size() != 3 ||
                    !input_is(stage.certificate, "certificate"))
                    fail("requires the source, proposal and certificate, and a program output");
                if (maker && stage.facet != transformation_facet(doc.bindings.at(maker->id).adapter))
                    fail("authorization facet does not match the proposal's transformation");
                if (maker && (doc.bindings.at(maker->id).adapter == Adapter::TransformLowering) !=
                             (ob->second.kind == strict::kScalarLowering))
                    fail("scalar-operation-equivalence authorizes only a lowering proposal");
                const auto cert_maker = producers.find(stage.certificate);
                if (cert_maker == producers.end() ||
                    doc.bindings.at(cert_maker->second->id).adapter != Adapter::CertifyClaim ||
                    doc.bindings.at(cert_maker->second->id).obligation != stage.obligation ||
                    doc.bindings.at(cert_maker->second->id).proposal != proposal)
                    fail("certificate is not a claim for this proposal and obligation");
            } else if (type != "certificate" || stage.needs.size() != 2) {
                fail("requires exactly the source and proposal, and a certificate output");
            }
        }
    }
    return errors.empty();
}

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
        errors.push_back(where + ": no 'adapter'");
        return;
    }
    if (!adapter_of(name, b.adapter)) {
        errors.push_back(where + ": unknown adapter '" + name + "'");
        return;
    }
    if (const json::J *params = js.get("params")) {
        if (params->k != json::J::K::Obj) {
            errors.push_back(where + ": 'params' must be an object");
            return;
        }
        const auto location = where + " params";
        switch (b.adapter) {
        case Adapter::IngestModel:
        case Adapter::IngestOperation: keys_allowed(*params, {"operation", "bind"}, location, errors); break;
        case Adapter::AnalyzeAbstract: keys_allowed(*params, {"from", "lattice"}, location, errors); break;
        case Adapter::TransformRewrite: keys_allowed(*params, {"from", "max_steps"}, location, errors); break;
        case Adapter::TransformLowering: keys_allowed(*params, {"from", "to"}, location, errors); break;
        case Adapter::TransformSynthesis:
        case Adapter::AuthorizeReplay: keys_allowed(*params, {"from"}, location, errors); break;
        case Adapter::CertifyClaim: keys_allowed(*params, {"obligation", "target"}, location, errors); break;
        }
        for (const auto *key : {"operation", "from", "obligation", "target", "lattice", "to"}) {
            const auto *value = params->get(key);
            if (value && (value->k != json::J::K::Str || value->s.empty()))
                errors.push_back(location + ": '" + key + "' must be a non-empty string");
        }
        b.operation = params->str("operation");
        b.from = params->str("from");
        b.obligation = params->str("obligation");
        b.proposal = params->str("target");
        b.lattice = params->str("lattice");
        b.target_model = params->str("to");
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
    if ((b.adapter == Adapter::IngestModel || b.adapter == Adapter::IngestOperation) &&
        b.operation.empty())
        errors.push_back(where + ": ingest adapter requires 'params.operation'");
    if (b.adapter == Adapter::AnalyzeAbstract && b.lattice != "Constant" &&
        b.lattice != "Interval" && b.lattice != "KnownBits")
        errors.push_back(where + ": params.lattice must be Constant, Interval or KnownBits");
    if (b.adapter == Adapter::TransformLowering && b.target_model.empty())
        errors.push_back(where + ": adapter transform.lowering requires 'params.to'");
    if (b.adapter == Adapter::CertifyClaim) {
        if (b.obligation.empty())
            errors.push_back(where + ": adapter certify.equivalence-claim requires "
                                     "'params.obligation'");
        if (b.proposal.empty())
            errors.push_back(where + ": adapter certify.equivalence-claim requires "
                                     "'params.target' (the proposal artifact it binds)");
    }
    if (b.adapter == Adapter::AuthorizeReplay && b.from.empty())
        errors.push_back(where + ": adapter authorize.replay requires 'params.from' "
                                 "(the proposal artifact it republishes)");
}

// Reads and validates the schedule document. Returns false when the document
// must be refused; `errors` names every reason.
static bool parse_document(Document &doc, std::vector<std::string> &errors) {
    if (doc.text.size() > kMaxScheduleBytes) {
        errors.push_back("schedule exceeds its byte limit");
        return false;
    }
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
    return errors.empty() && validate_adapter_edges(doc, errors);
}

static bool read_document(const std::string &path, Document &doc,
                          std::vector<std::string> &errors) {
    std::ifstream file(path);
    if (!file) {
        errors.push_back("cannot read schedule '" + path + "'");
        return false;
    }
    doc.path = path;
    try {
        doc.text = read_bounded(file, kMaxScheduleBytes);
    } catch (const std::exception &error) {
        errors.push_back("cannot read schedule '" + path + "': " + error.what());
        return false;
    }
    return parse_document(doc, errors);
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
        case Adapter::IngestModel:
        case Adapter::IngestOperation: {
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
        case Adapter::AnalyzeAbstract:
            break;
        case Adapter::TransformSynthesis: {
            const auto *contract = env.contracts->find_synthesis(root);
            if (!contract) {
                errors.push_back(where + ": no usable dynamo.synthesis/v1 contract is declared");
                break;
            }
            SemExpr expr;
            std::string why;
            if (!parse_contract_expr(contract->source, expr, why))
                errors.push_back(where + ": malformed synthesis source: " + why);
            for (const auto &name : contract->instructions) {
                Op op;
                if (!synthesis_op_from_name(name, op))
                    errors.push_back(where + ": unsupported synthesis grammar instruction '" + name + "'");
            }
            if (!contract->max_candidates || !contract->max_instructions ||
                contract->max_instructions > env.opt.budget.max_depth)
                errors.push_back(where + ": synthesis bounds exceed the permitted search depth or are zero");
            break;
        }
        case Adapter::TransformLowering: {
            const auto *model = env.models->find(b.target_model);
            if (!model || !model->validation_ok)
                errors.push_back(where + ": no validated target model '" + b.target_model + "'");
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
            if (it->second.kind != "equivalence" && it->second.kind != "rewrite" &&
                it->second.kind != strict::kScalarLowering) {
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
    if (j.str("protocol") == strict::kStrictOperationProtocol)
        return strict::derive_operation_semantics(payload, out, why);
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

static json::J operation_application(const ModelEntry &model, const std::string &operation,
                                     const std::map<std::string, SemExpr> &bindings) {
    json::J arguments = O();
    for (const auto &[name, value] : bindings)
        arguments.obj.emplace_back(name, S(expr_to_sexp(value)));
    return jobject({{"protocol", S(strict::kStrictOperationProtocol)},
                    {"model", json::parse(model.model.to_json())},
                    {"operation", S(operation)}, {"bindings", std::move(arguments)}});
}

static const ModelEntry &program_model(const Environment &env, const json::J &program) {
    const auto *model = program.get("model");
    const bool application = program.str("protocol") == strict::kStrictOperationProtocol;
    const ModelEntry *entry = env.models->find(application && model ? model->str("name") :
                                              program.str("model"));
    if (!entry || !entry->validation_ok)
        throw std::runtime_error("program does not name a validated model");
    if (application && (!model || json::write(*model) != entry->model.to_json()))
        throw std::runtime_error("operation model does not match the catalog declaration");
    return *entry;
}

static SemExpr input_expression(const strict::StrictArtifact &input) {
    SemExpr expression;
    std::string why;
    if (!semantics_of(input.payload_json, expression, why))
        throw std::runtime_error("input artifact '" + input.id + "': " + why);
    if (!evidence_safe(expression))
        throw std::runtime_error("input artifact '" + input.id + "' is outside pure scalar scope");
    return expression;
}

static json::J analyze_program(const SemExpr &expression, const Binding &binding,
                               const Budget &budget) {
    // Analyze the actual bound term, rather than a sample of the declaration
    // that originated it. Free inputs are Top in the abstract environment.
    SemanticModel model("strict-analysis");
    OperationDecl operation;
    operation.name = "program";
    operation.semantics = expression;
    model.add_operation(std::move(operation));
    const auto kind = binding.lattice == "Constant" ? a04::LatticeKind::Constant :
                      binding.lattice == "Interval" ? a04::LatticeKind::Interval :
                                                      a04::LatticeKind::KnownBits;
    const auto result = a04::analyze(model, "program", {}, kind, budget);
    auto facts = O();
    for (const auto &[name, value] : result.facts) put(facts, name.c_str(), S(value));
    const char *status = "unknown";
    switch (result.status) {
    case AnalysisStatus::Complete: status = "complete"; break;
    case AnalysisStatus::Partial: status = "partial"; break;
    case AnalysisStatus::Unknown: break;
    case AnalysisStatus::Error: throw std::runtime_error("abstract analysis failed");
    }
    return jobject({{"protocol", S("dynamo.strict-facts/v1")},
                    {"lattice", S(binding.lattice)}, {"status", S(status)},
                    {"iterations", I(result.iterations)}, {"facts", std::move(facts)}});
}

static json::J synthesize_program(const Environment &env, const strict::StrictArtifact &input) {
    const SemExpr expression = input_expression(input);
    const auto program = json::parse(input.payload_json);
    const auto &model = program_model(env, program);
    const auto &contract = *env.contracts->find_synthesis(env.primary->project.root);
    SemExpr target;
    std::string why;
    std::vector<std::string> declared_inputs = contract.inputs;
    std::sort(declared_inputs.begin(), declared_inputs.end());
    if (!parse_contract_expr(contract.source, target, why) ||
        expr_to_sexp(target) != expr_to_sexp(expression) || contract.width != expression.width ||
        declared_inputs != free_variables(expression))
        throw std::runtime_error("synthesis contract does not match the consumed program's term and domain");

    ModelArtifact model_input;
    model_input.primary = model.name;
    a14::Artifact model_artifact;
    model_artifact.payload_json = json::write(model_input.to_j());
    ProgramArtifact program_input;
    program_input.expr = program_input.seed = expression;
    program_input.width = expression.width;
    program_input.variables = declared_inputs;
    a14::Artifact program_artifact;
    program_artifact.payload_json = json::write(program_input.to_j());
    // Producer-side candidate validation is useful, but independent strict
    // replay still has to authorize the exact proposal before it can be used.
    const auto result = run_synthesis(*env.primary, model_artifact, program_artifact, nullptr,
                                      *env.models, contract, env.opt);
    if (result.artifacts.empty() || !result.artifacts.front().candidate.independently_verified)
        throw std::runtime_error("synthesis produced no verified candidate: " + result.detail);
    const auto &candidate = result.artifacts.front().candidate;
    auto payload = program_json(expr_to_sexp(candidate.candidate), expression.width,
                                free_variables(candidate.candidate), "synthesis:" + contract.source_path,
                                engine_id(Adapter::TransformSynthesis));
    put(payload, "model", S(model.name));
    put(payload, "search", candidate.to_j());
    return payload;
}

static json::J lower_program(const Environment &env, const strict::StrictArtifact &input,
                             const Binding &binding) {
    input_expression(input);
    const auto program = json::parse(input.payload_json);
    if (program.str("protocol") != strict::kStrictOperationProtocol)
        throw std::runtime_error("lowering requires a concrete operation application");
    const auto &source = program_model(env, program);
    const auto &target = *env.models->find(binding.target_model);
    const auto *operation = source.model.find(program.str("operation"));
    const auto *bindings = program.get("bindings");
    if (!operation || !bindings || bindings->k != json::J::K::Obj)
        throw std::runtime_error("lowering requires a concrete operation application");
    const LoweringContractDecl *hop = nullptr;
    for (const auto &set : env.contracts->sets)
        for (const auto &lowering : set.lowerings)
            if (lowering.ok && lowering.contract.source == source.name &&
                lowering.contract.target == target.name) {
                if (hop) throw std::runtime_error("ambiguous lowering contracts for the selected hop");
                hop = &lowering;
            }
    if (!hop) throw std::runtime_error("no lowering contract for the consumed model and requested target");

    a09::LoweringContract pair = hop->contract;
    pair.mapping.clear();
    for (const auto &entry : hop->contract.mapping)
        if (std::get<0>(entry) == operation->name) pair.mapping.push_back(entry);
    if (pair.mapping.size() != 1)
        throw std::runtime_error("lowering contract must map the consumed operation exactly once");
    const auto *mapped = target.model.find(std::get<1>(pair.mapping.front()));
    if (!mapped || operation->operands.size() != mapped->operands.size() ||
        operation->results.size() != 1 || mapped->results.size() != 1 ||
        operation->results.front().type != mapped->results.front().type ||
        !operation->effects.pure() || !mapped->effects.pure())
        throw std::runtime_error("lowering requires compatible pure single-result signatures");

    std::map<std::string, SemExpr> target_args;
    for (const auto &operand : operation->operands) {
        const auto other = std::find_if(mapped->operands.begin(), mapped->operands.end(),
            [&](const Operand &candidate) { return candidate.name == operand.name; });
        if (other == mapped->operands.end() || operand.type != other->type)
            throw std::runtime_error("lowering operand correspondence must preserve name and type");
        target_args.emplace(other->name, sexp_to_expr(bindings->str(operand.name)));
    }

    ProgramArtifact target_program;
    std::string why;
    if (!program_from_semantics(target.model, mapped->name, target_args, target_program, why))
        throw std::runtime_error(why);

    const auto verified = a09::verify_lowering(source.model, target.model, pair, env.opt.budget);
    if (!verified.ok || !is_proof_grade(verified.verdict) || verified.certificates.size() != 1 ||
        !a09::recheck_certificate(verified.certificates.front()))
        throw std::runtime_error("lowering correspondence did not verify: " + verified.detail);
    auto payload = operation_application(target, mapped->name, target_args);
    SemExpr derived;
    if (!strict::derive_operation_semantics(json::write(payload), derived, why) ||
        expr_to_sexp(derived) != expr_to_sexp(target_program.expr))
        throw std::runtime_error("target operation application cannot be re-derived: " + why);
    return payload;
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
    case Adapter::IngestModel:
    case Adapter::IngestOperation: {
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
        if (b.adapter == Adapter::IngestOperation) {
            artifact.payload_json = json::write(operation_application(*entry, b.operation, subst));
            SemExpr derived;
            if (!strict::derive_operation_semantics(artifact.payload_json, derived, why))
                throw std::runtime_error(why);
        } else {
            auto payload = program_json(expr_to_sexp(prog.expr), prog.width, prog.variables,
                                        prog.origin, engine_id(b.adapter));
            put(payload, "model", S(entry->name));
            artifact.payload_json = json::write(payload);
        }
        break;
    }
    case Adapter::AnalyzeAbstract: {
        artifact.payload_json = json::write(
            analyze_program(input_expression(avail.at(b.from)), b, env.opt.budget));
        break;
    }
    case Adapter::TransformSynthesis: {
        artifact.payload_json = json::write(synthesize_program(env, avail.at(b.from)));
        break;
    }
    case Adapter::TransformLowering: {
        artifact.payload_json = json::write(lower_program(env, avail.at(b.from), b));
        break;
    }
    case Adapter::TransformRewrite: {
        const auto seed = avail.find(b.from);
        if (seed == avail.end())
            throw std::runtime_error("input artifact '" + b.from + "' is not available");
        const SemExpr current = input_expression(seed->second);
        std::string why;
        const RewriteContract *contract =
            env.contracts->find_rewrites(env.primary->project.root);
        if (!contract)
            throw std::runtime_error("no dynamo.rewrites/v1 contract is declared");
        std::vector<a05::RewriteRule> rules;
        if (!load_rules(*contract, rules, why))
            throw std::runtime_error(why);
        const auto program = json::parse(seed->second.payload_json);
        const auto &entry = program_model(env, program);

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
                    a05::apply(entry.model, cursor, rule, env.opt.budget);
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
        put(payload, "model", S(entry.name));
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
        const auto publisher = std::find_if(env.doc->pipeline.stages.begin(),
                                            env.doc->pipeline.stages.end(),
            [&](const auto &consumer) { return consumer.obligation == ob->second.id; });
        if (publisher == env.doc->pipeline.stages.end())
            throw std::runtime_error("obligation has no publishing stage");
        cert.binding = strict::proof_binding(env.doc->pipeline.binding_model, ob->second,
                                             publisher->id, src->second,
                                             publisher->output_types.at(ob->second.target_artifact),
                                             proposal->second.payload_json);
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
        if (proposal->second.type != "proposal" && proposal->second.type != artifact.type)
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
    bundle::ExportResult exported;
    if (run.ok) {
        bundle::ExportOptions options;
        options.pipeline = doc.pipeline.name;
        options.inputs.push_back({doc.path, "pipeline-document", doc.text});
        options.inputs.push_back({env.model_name, "canonical-model", doc.pipeline.binding_model});
        exported = bundle::try_export_bundle(run, options);
    }
    put(report, "ok", B(run.ok && exported.ok));
    put(report, "project", S(env.primary->project.name));
    put(report, "root", S(env.primary->project.root));
    put(report, "binding_model", S(doc.pipeline.binding_model));
    if (exported.ok) put(report, "bundle", S(exported.text));

    json::J schedule = O();
    put(schedule, "path", S(doc.path));
    put(schedule, "protocol", S(strict::kPipelineProtocol));
    put(schedule, "version", S(doc.pipeline.version.to_string()));
    put(schedule, "name", S(doc.pipeline.name));
    put(schedule, "stable_id",
        I((long long)stable_id(std::string("dynamo.schedule/v1|") + doc.text)));
    put(schedule, "document", S(doc.text));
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
        put(e, "quarantined", B(proposes(doc.bindings.at(a.producer).adapter)));
        put(e, "verified_flag", B(a.verified_flag));
        put(e, "certificate", I((long long)a.certificate));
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
        if (semantics_of(a.payload_json, expr, why))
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
    auto diagnostics = run.diagnostics;
    if (run.ok && !exported.ok)
        diagnostics.push_back(exported.refusal.code + ": " + exported.refusal.detail);
    put(report, "diagnostics", strings(diagnostics));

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
    a.certificate = static_cast<EntityId>(e.num("certificate", 0));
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
        try {
            root = json::parse(read_bounded(file, kMaxReportBytes));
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
    const std::string model = root.str("binding_model");

    // Stage graph and order.
    const auto *stage_arr = root.array("stages");
    const auto *recorded_schedule = root.get("schedule");
    Document replay_document;
    if (recorded_schedule) replay_document.text = recorded_schedule->str("document");
    if ((!model.empty() || !root.str("bundle").empty()) && replay_document.text.empty())
        errors.push_back("bound report records no schedule document");
    if (!replay_document.text.empty()) {
        if (!parse_document(replay_document, errors))
            errors.push_back("recorded schedule is not executable");
        else {
            const auto &planned = replay_document.pipeline.obligations;
            if (planned.size() != obligations.size())
                errors.push_back("recorded obligation set does not match the schedule document");
            for (const auto &[id, obligation] : planned) {
                const auto it = obligations.find(id);
                if (it == obligations.end() || it->second.kind != obligation.kind ||
                    it->second.source_artifact != obligation.source_artifact ||
                    it->second.target_artifact != obligation.target_artifact ||
                    it->second.domain.canonical() != obligation.domain.canonical())
                    errors.push_back("recorded obligation '" + id + "' differs from the schedule document");
            }
        }
        const auto id = stable_id(std::string("dynamo.schedule/v1|") + replay_document.text);
        if (static_cast<EntityId>(recorded_schedule->num("stable_id", 0)) != id)
            errors.push_back("recorded schedule fingerprint does not match its document");
        if (!stage_arr || stage_arr->size() != replay_document.pipeline.stages.size())
            errors.push_back("recorded stage set does not match the schedule document");
    }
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
            if (replay_document.text.empty() &&
                (js.str("adapter") == "analyze.abstract" || js.str("adapter") == "transform.synthesis" ||
                 js.str("adapter") == "transform.lowering" || js.str("adapter") == "ingest.operation" ||
                 js.str("facet") == "lowering"))
                errors.push_back("stage '" + id + "' requires a recorded schedule document");
            const auto planned = std::find_if(replay_document.pipeline.stages.begin(),
                                              replay_document.pipeline.stages.end(),
                [&](const auto &stage) { return stage.id == id; });
            const auto binding = replay_document.bindings.find(id);
            if (!replay_document.text.empty()) {
                const auto *needs = js.get("needs");
                const auto *produces = js.get("produces");
                if (planned == replay_document.pipeline.stages.end() ||
                    binding == replay_document.bindings.end() || !needs || !produces ||
                    json::write(strings(planned->needs)) != json::write(*needs) ||
                    json::write(strings(planned->produces)) != json::write(*produces) ||
                    planned->facet != js.str("facet") ||
                    adapter_id(binding->second.adapter) != js.str("adapter"))
                    errors.push_back("stage '" + id + "' does not match the recorded schedule");
            }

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
                    if (planned != replay_document.pipeline.stages.end() &&
                        (!planned->output_types.count(aid) ||
                         it->second.type != planned->output_types.at(aid) ||
                         it->second.proof_required != planned->proof_required ||
                         it->second.proof_authorized != planned->proof_required))
                        errors.push_back("stage '" + id + "' publishes an artifact outside its declared output types");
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
            if (verdict == "refused" || verdict == "not-run") {
                if (!published.empty() || execution_ok)
                    errors.push_back("stage '" + id + "' cannot publish after refusal");
                json::J o = O();
                put(o, "id", S(id));
                put(o, "verdict", S(verdict));
                put(o, "checked", S("not-published"));
                stage_out.arr.push_back(std::move(o));
                continue;
            }
            if (planned != replay_document.pipeline.stages.end() &&
                published != planned->produces)
                errors.push_back("stage '" + id + "' output set does not match its declaration");

            // Exact dependency edges: every consumed artifact must appear in the
            // published artifact's provenance under the same name and seal.
            std::vector<std::string> input_names;
            if (const auto *ins = js.array("inputs")) {
                for (const auto &i : *ins) {
                    const std::string name = i.str("name");
                    const std::string aid = i.str("artifact");
                    input_names.push_back(name);
                    if (name != aid)
                        errors.push_back("stage '" + id + "' input alias changes the dependency name");
                    const auto it = artifacts.find(aid);
                    if (it == artifacts.end()) {
                        errors.push_back("stage '" + id + "' input '" + name +
                                         "' names artifact '" + aid +
                                         "' which the artifact list does not record");
                        continue;
                    }
                    if (planned != replay_document.pipeline.stages.end() &&
                        (!planned->input_types.count(name) ||
                         planned->input_types.at(name) != it->second.type))
                        errors.push_back("stage '" + id + "' consumes an artifact outside its declared input types");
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
            if (planned != replay_document.pipeline.stages.end() && input_names != planned->needs)
                errors.push_back("stage '" + id + "' inputs do not match its declared dependencies");

            // The obligation, re-derived from the recorded payloads.
            const json::J *ob_json = js.get("obligation");
            const bool has_obligation =
                ob_json && ob_json->k == json::J::K::Obj && !ob_json->str("id").empty();
            if (planned != replay_document.pipeline.stages.end() &&
                ((has_obligation ? ob_json->str("id") : "") != planned->obligation ||
                 planned->proof_required != (verdict == "proved")))
                errors.push_back("stage '" + id + "' proof status does not match its declaration");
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
                                if (planned != replay_document.pipeline.stages.end() &&
                                    cert_id != planned->certificate)
                                    errors.push_back("stage '" + id + "' uses a different certificate than declared");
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
                                const auto rr = strict::replay_artifact_terms(
                                    ob->second, id, model, src->second, tgt->second, *cert);
                                if (binding != replay_document.bindings.end()) {
                                    const auto proposal = artifacts.find(binding->second.from);
                                    if (proposal == artifacts.end() || published !=
                                        std::vector<std::string>{tgt->first} ||
                                        proposal->second.payload_json != tgt->second.payload_json)
                                        errors.push_back("stage '" + id + "' did not publish its exact proposal");
                                }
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
                                    S(std::string(bundle::to_string(bundle::from_strict_result(rr)))));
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

    if (execution_ok && !model.empty()) {
        const auto text = root.str("bundle");
        const auto imported = bundle::import_bundle(text);
        if (!imported.ok) {
            errors.push_back("embedded proof bundle refused: " + imported.refusal.code +
                             ": " + imported.refusal.detail);
        } else {
            const auto &proof_bundle = imported.bundle;
            if (proof_bundle.binding_model != model || proof_bundle.artifacts.size() != artifacts.size())
                errors.push_back("embedded proof bundle covers a different run");
            for (const auto &artifact : proof_bundle.artifacts) {
                const auto it = artifacts.find(artifact.name);
                if (it == artifacts.end() || artifact.payload != it->second.payload_json ||
                    artifact.type != it->second.type || artifact.producer != it->second.producer ||
                    artifact.provenance != it->second.provenance)
                    errors.push_back("embedded proof bundle differs for artifact '" + artifact.name + "'");
            }
            const auto checked = bundle::replay_bundle(proof_bundle);
            if (!checked.ok)
                errors.push_back("embedded proof bundle did not replay: " + checked.refusal.code +
                                 ": " + checked.refusal.detail);
            else if (checked.obligations != checked.proved_obligations)
                errors.push_back("embedded proof bundle did not prove every obligation");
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
            if (const auto *model = models.find(env.model_name); model && model->validation_ok)
                doc.pipeline.binding_model = model->model.to_json();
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
