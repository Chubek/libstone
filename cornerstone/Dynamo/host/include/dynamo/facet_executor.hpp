#ifndef DYNAMO_FACET_EXECUTOR_HPP
#define DYNAMO_FACET_EXECUTOR_HPP
// ===========================================================================
// W09 -- executable facet orchestration: production stage executors.
// Protocol: dynamo.facet-execution/v1   (see contracts/W09-interface.md)
//
// This header turns a DISCOVERED project (Dynamo.toml + referenced typed
// contracts + *.sem.json declarations) into an EXECUTED sequence of stages that
// each drive a real engine over the canonical SemanticModel:
//
//   ingest   a02::ingest_semantic_model          (real declaration ingest)
//   validate a01::validate_strict                (real structural validation)
//   analysis a04::analyze + normative sem::eval  (facts + ground agreement)
//   rewrite  a05::apply                          (proof-gated transformation)
//   proof    a06::prove_equivalence_ext           (solver / certificate gate)
//   synthesis a07::synthesize_ext                 (verifier-gated candidate)
//   lowering a09::verify_lowering + a09::lift     (Forge -> Mirth -> StackVM)
//
// Stage selection comes from the project's own `dynamo.pipeline/v1` contract
// (dependency order resolved with a10::parse_pipeline/topo_order/has_cycle), or
// -- when the project declares no pipeline -- from the typed contracts that are
// actually present. Artifacts are TYPED and serialized (dynamo.model/v1,
// dynamo.facts/v1, dynamo.program/v1, dynamo.proof/v1, dynamo.synthesis/v1,
// dynamo.lowering/v1); there are no synthetic `{}` payloads.
//
// TRUTH CONDITIONS (docs/17 section 10, W05 section 0, brief rule 3):
//   * A frozen `Certificate` is a METADATA record. It is never the proof.
//     Proof authority is the re-derivation this layer performs:
//       - a05::check_certificate re-runs the sound rewrite decision;
//       - a06::canonical_form equality is recomputed here, independently of
//         the verdict a06 reports (a mismatch is a refusal, not a pass);
//       - an a06 solver discharge counts only when the caller explicitly marks
//         the backend trusted (ExecutorOptions::solver_trusted) and the backend
//         answered with a raw check-sat token.
//   * Bounded/differential execution is EVIDENCE. It is recorded, labelled, and
//     can only ever refute (a counterexample); it never raises a verdict.
//   * Analysis facts are certified only as a GROUND claim (these inputs, this
//     recomputed value), never as a universal statement.
//   * No SMT-LIB2 text from a contract is parsed back into SemExpr: the typed
//     obligation re-derived from the executed transformation is what is
//     discharged (the contract text is carried as declared evidence).
//
// Header-only, C++20, standard library only. Additive: nothing here changes an
// existing signature or behaviour.
// ===========================================================================

#include <dynamo/semantic.hpp>
#include <dynamo/semantic_ext.hpp>
#include <dynamo/ccamr_profile.hpp>
#include <dynamo/abstract_analysis.hpp>
#include <dynamo/rewrite_engine.hpp>
#include <dynamo/proof_engine.hpp>
#include <dynamo/synthesis_engine.hpp>
#include <dynamo/lowering.hpp>
#include <dynamo/pipeline.hpp>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace dynamo {
namespace sem {
namespace a14 {

inline constexpr const char *kExecutionProtocol = "dynamo.facet-execution/v1";
inline constexpr const char *kModelArtifactProtocol = "dynamo.model/v1";
inline constexpr const char *kFactsArtifactProtocol = "dynamo.facts.v1";
inline constexpr const char *kProgramArtifactProtocol = "dynamo.program/v1";
inline constexpr const char *kProofArtifactProtocol = "dynamo.proof/v1";
inline constexpr const char *kSynthesisArtifactProtocol = "dynamo.synthesis/v1";
inline constexpr const char *kLoweringArtifactProtocol = "dynamo.lowering/v1";

// ---------------------------------------------------------------------------
// 0. Small deterministic helpers (no exceptions on the happy path)
// ---------------------------------------------------------------------------
inline bool starts_with(std::string_view s, std::string_view p) {
    return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}
inline std::string trim(std::string_view s) {
    std::size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return std::string(s.substr(b, e - b));
}
inline std::vector<std::string> split(std::string_view s, char sep) {
    std::vector<std::string> out;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= s.size(); ++i) {
        if (i == s.size() || s[i] == sep) {
            out.push_back(std::string(s.substr(start, i - start)));
            start = i + 1;
        }
    }
    return out;
}
inline std::optional<std::string> read_text_file(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return std::nullopt;
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}
// '*' and '?' glob over a single path component.
inline bool wildcard_match(std::string_view pat, std::string_view text) {
    std::size_t p = 0, t = 0, star = std::string_view::npos, mark = 0;
    while (t < text.size()) {
        if (p < pat.size() && (pat[p] == '?' || pat[p] == text[t])) { ++p; ++t; }
        else if (p < pat.size() && pat[p] == '*') { star = p++; mark = t; }
        else if (star != std::string_view::npos) { p = star + 1; t = ++mark; }
        else return false;
    }
    while (p < pat.size() && pat[p] == '*') ++p;
    return p == pat.size();
}
// Resolve a project-relative glob ("contracts/*.json") into sorted absolute-ish
// paths (root-prefixed). Bounded: only wildcards are expanded per component.
inline std::vector<std::string> glob_files(const std::string &root,
                                           const std::string &pattern) {
    namespace fs = std::filesystem;
    std::vector<std::string> out;
    const auto parts = split(pattern, '/');
    std::vector<fs::path> frontier{fs::path(root)};
    for (const auto &part : parts) {
        std::vector<fs::path> next;
        if (part.empty()) continue;
        for (const auto &base : frontier) {
            if (part.find('*') == std::string::npos && part.find('?') == std::string::npos) {
                next.push_back(base / part);
                continue;
            }
            std::error_code ec;
            if (!fs::is_directory(base, ec)) continue;
            for (fs::directory_iterator it(base, ec), end; !ec && it != end; it.increment(ec)) {
                if (wildcard_match(part, it->path().filename().string()))
                    next.push_back(it->path());
            }
        }
        frontier = std::move(next);
    }
    std::error_code ec;
    for (const auto &p : frontier)
        if (fs::is_regular_file(p, ec)) out.push_back(p.string());
    std::sort(out.begin(), out.end());
    return out;
}
inline std::string join_path(const std::string &root, const std::string &rel) {
    if (rel.empty()) return {};
    if (!rel.empty() && rel[0] == '/') return rel;
    if (root.empty()) return rel;
    return (std::filesystem::path(root) / rel).string();
}
inline json::J jstr_array(const std::vector<std::string> &v) {
    json::J a = json::J::A();
    for (const auto &s : v) a.arr.push_back(json::J::S(s));
    return a;
}
inline json::J jid(EntityId h) { return json::J::S(std::to_string(h)); }
inline json::J jobject(std::initializer_list<std::pair<std::string, json::J>> kv) {
    json::J o = json::J::O();
    for (const auto &p : kv) o.obj.emplace_back(p.first, p.second);
    return o;
}
inline std::string jwrite(const json::J &j) { return json::write(j); }
inline json::J jparse_or_string(const std::string &text) {
    try { return json::parse(text); } catch (...) { return json::J::S(text); }
}

// ---------------------------------------------------------------------------
// 1. Typed shell statuses
// ---------------------------------------------------------------------------
enum class StageStatus { Ok, Refused, Failed, Skipped };
inline const char *stage_status_name(StageStatus s) {
    switch (s) {
    case StageStatus::Ok: return "ok";
    case StageStatus::Refused: return "refused";
    case StageStatus::Failed: return "failed";
    case StageStatus::Skipped: return "skipped";
    }
    return "failed";
}
// Why a claim is believed. See contracts/W09-interface.md section 1.
enum class ProofBasis {
    None,               // undischarged
    Reflexivity,        // structurally identical terms
    SoundCanonicalization, // engine canonical forms equal (re-derived here)
    SolverUnsat,        // trusted external backend, raw `unsat` token
    GroundEvaluation,   // closed/ground fact recomputed from the semantics
    Refutation,         // sound counterexample (disproof, never a proof)
    BoundedEvidence,    // finite-domain execution: evidence only
    Unsupported,        // construct outside the engine's domain
    Unknown,            // timeout / budget / no backend
};
inline const char *basis_name(ProofBasis b) {
    switch (b) {
    case ProofBasis::None: return "none";
    case ProofBasis::Reflexivity: return "reflexivity";
    case ProofBasis::SoundCanonicalization: return "sound-canonicalization";
    case ProofBasis::SolverUnsat: return "solver-unsat";
    case ProofBasis::GroundEvaluation: return "ground-evaluation";
    case ProofBasis::Refutation: return "refutation";
    case ProofBasis::BoundedEvidence: return "bounded-evidence";
    case ProofBasis::Unsupported: return "unsupported";
    case ProofBasis::Unknown: return "unknown";
    }
    return "unknown";
}
inline bool basis_proof_grade(ProofBasis b) {
    return b == ProofBasis::Reflexivity || b == ProofBasis::SoundCanonicalization ||
           b == ProofBasis::SolverUnsat || b == ProofBasis::GroundEvaluation;
}
inline bool raw_check_sat_token(std::string_view s) {
    return s == "sat" || s == "unsat" || s == "unknown" || s == "timeout" ||
           s == "error";
}
// Contract protocol tags appear in both spellings across the worked projects
// (`dynamo.analysis/v1` and `dynamo.obligation.v1`); accept either.
inline bool protocol_is(std::string_view proto, std::string_view stem,
                        std::string_view ver = "v1") {
    return proto == std::string(stem) + "/" + std::string(ver) ||
           proto == std::string(stem) + "." + std::string(ver);
}

// ---------------------------------------------------------------------------
// 2. Dynamo.toml -- documented subset reader + project discovery
// ---------------------------------------------------------------------------
// Supported: `[section]` headers, `key = "string"`, `key = true|false|int`,
// `key = [ ... ]` (possibly multiline), dotted keys, `#` comments. Inline
// tables, dates, floats, `[[array-of-tables]]` and multi-line strings are
// reported as unsupported issues; a required key that cannot be read fails
// discovery closed. This is a SUBSET of `dynamo check` (no jsonschema bridge,
// no valijson data-plane validation): see W09-interface.md section 2.
struct DiscoveryIssue {
    std::string severity; // "error" | "warning" | "note"
    std::string where;
    std::string message;
};
struct TomlValue {
    enum class Kind { Missing, Str, Array, Bool, Int } kind = Kind::Missing;
    std::string s;
    std::vector<std::string> a;
    bool b = false;
    long long i = 0;
};
struct TomlTable {
    std::map<std::string, TomlValue> values;
    std::vector<DiscoveryIssue> issues;
    const TomlValue *get(const std::string &key) const {
        auto it = values.find(key);
        return it == values.end() ? nullptr : &it->second;
    }
    std::string str(const std::string &key, const std::string &d = "") const {
        const TomlValue *v = get(key);
        return (v && v->kind == TomlValue::Kind::Str) ? v->s : d;
    }
    bool boolean(const std::string &key, bool d = false) const {
        const TomlValue *v = get(key);
        return (v && v->kind == TomlValue::Kind::Bool) ? v->b : d;
    }
    std::vector<std::string> str_array(const std::string &key) const {
        const TomlValue *v = get(key);
        return (v && v->kind == TomlValue::Kind::Array) ? v->a : std::vector<std::string>{};
    }
};
inline std::string strip_toml_comment(std::string_view line) {
    bool in_str = false;
    std::string out;
    for (std::size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (in_str) {
            out += c;
            if (c == '\\' && i + 1 < line.size()) { out += line[++i]; continue; }
            if (c == '"') in_str = false;
            continue;
        }
        if (c == '"') { in_str = true; out += c; continue; }
        if (c == '#') break;
        out += c;
    }
    return out;
}
inline int toml_bracket_balance(std::string_view s) {
    int depth = 0;
    bool in_str = false;
    for (std::size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (in_str) {
            if (c == '\\') { ++i; continue; }
            if (c == '"') in_str = false;
            continue;
        }
        if (c == '"') in_str = true;
        else if (c == '[') ++depth;
        else if (c == ']') --depth;
    }
    return depth;
}
inline std::size_t find_outside_quotes(std::string_view s, char target) {
    bool in_str = false;
    for (std::size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (in_str) {
            if (c == '\\') { ++i; continue; }
            if (c == '"') in_str = false;
            continue;
        }
        if (c == '"') in_str = true;
        else if (c == target) return i;
    }
    return std::string_view::npos;
}
inline std::vector<std::string> split_outside_quotes(std::string_view s, char sep) {
    std::vector<std::string> out;
    bool in_str = false;
    std::size_t start = 0;
    for (std::size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (in_str) {
            if (c == '\\') { ++i; continue; }
            if (c == '"') in_str = false;
            continue;
        }
        if (c == '"') in_str = true;
        else if (c == sep) { out.push_back(std::string(s.substr(start, i - start))); start = i + 1; }
    }
    out.push_back(std::string(s.substr(start)));
    return out;
}
inline bool parse_toml_scalar(const std::string &raw, TomlValue &out, std::string &why) {
    const std::string v = trim(raw);
    if (v.empty()) { why = "empty value"; return false; }
    if (v[0] == '"') {
        if (v.size() < 2 || v.back() != '"') { why = "unterminated string"; return false; }
        std::string s;
        for (std::size_t i = 1; i + 1 < v.size(); ++i) {
            char c = v[i];
            if (c == '\\' && i + 2 < v.size()) {
                char e = v[++i];
                switch (e) {
                case 'n': s += '\n'; break;
                case 't': s += '\t'; break;
                case '"': s += '"'; break;
                case '\\': s += '\\'; break;
                default: s += e; break;
                }
                continue;
            }
            s += c;
        }
        out.kind = TomlValue::Kind::Str;
        out.s = std::move(s);
        return true;
    }
    if (v == "true" || v == "false") {
        out.kind = TomlValue::Kind::Bool;
        out.b = (v == "true");
        return true;
    }
    if (v[0] == '[') {
        if (v.back() != ']') { why = "unterminated array"; return false; }
        out.kind = TomlValue::Kind::Array;
        const std::string inner = trim(v.substr(1, v.size() - 2));
        if (inner.empty()) return true;
        for (const auto &piece : split_outside_quotes(inner, ',')) {
            const std::string t = trim(piece);
            if (t.empty()) continue;
            TomlValue e;
            if (!parse_toml_scalar(t, e, why)) return false;
            if (e.kind == TomlValue::Kind::Array) { why = "nested arrays are unsupported"; return false; }
            out.a.push_back(e.kind == TomlValue::Kind::Str ? e.s : std::to_string(e.i));
        }
        return true;
    }
    // integer (only form we accept)
    std::size_t i = 0;
    if (v[i] == '-' || v[i] == '+') ++i;
    bool digits = i < v.size();
    for (std::size_t j = i; j < v.size(); ++j)
        if (!std::isdigit(static_cast<unsigned char>(v[j]))) digits = false;
    if (digits) {
        out.kind = TomlValue::Kind::Int;
        out.i = std::stoll(v);
        return true;
    }
    why = "unsupported TOML value (only strings, integers, booleans and string/int arrays)";
    return false;
}
inline TomlTable parse_toml_subset(std::string_view text) {
    TomlTable t;
    std::string section;
    auto lines = split(text, '\n');
    for (std::size_t li = 0; li < lines.size(); ++li) {
        std::string line = trim(strip_toml_comment(lines[li]));
        if (line.empty()) continue;
        if (starts_with(line, "[[")) {
            t.issues.push_back({"warning", line, "array-of-tables is unsupported by this subset; ignored"});
            continue;
        }
        if (line.front() == '[' && line.back() == ']') {
            section = trim(std::string_view(line).substr(1, line.size() - 2));
            continue;
        }
        const std::size_t eq = find_outside_quotes(line, '=');
        if (eq == std::string::npos) {
            t.issues.push_back({"warning", line, "no '=' in TOML line; ignored"});
            continue;
        }
        const std::string key = trim(std::string_view(line).substr(0, eq));
        std::string raw = trim(std::string_view(line).substr(eq + 1));
        if (!raw.empty() && raw.front() == '[') {
            while (toml_bracket_balance(raw) > 0 && li + 1 < lines.size())
                raw += " " + trim(strip_toml_comment(lines[++li]));
        }
        TomlValue v;
        std::string why;
        if (!parse_toml_scalar(raw, v, why)) {
            t.issues.push_back({"warning", key, why});
            continue;
        }
        const std::string full = section.empty() ? key : section + "." + key;
        if (t.values.count(full))
            t.issues.push_back({"warning", full, "duplicate TOML key; last value wins"});
        t.values[full] = std::move(v);
    }
    return t;
}

struct ProjectDescriptor {
    std::string root;
    std::string schema;
    std::string name;
    std::string version;
    std::string kind;
    std::string ir_profile;
    std::string abi_header;
    std::string control_plane_entry;
    std::map<std::string, std::vector<std::string>> facet_paths;
    std::string data_plane_schemas;
    std::string data_plane_documents;
    bool benchmark_enabled = false;
    std::vector<std::string> semantic_models;     // *.sem.json (sorted)
    std::vector<std::string> contract_documents;  // contracts/*.json minus *.schema.json
    json::J to_j() const {
        json::J facets = json::J::O();
        for (const auto &kv : facet_paths) facets.obj.emplace_back(kv.first, jstr_array(kv.second));
        return jobject({{"root", json::J::S(root)},
                        {"schema", json::J::S(schema)},
                        {"name", json::J::S(name)},
                        {"version", json::J::S(version)},
                        {"kind", json::J::S(kind)},
                        {"ir_profile", json::J::S(ir_profile)},
                        {"abi_header", json::J::S(abi_header)},
                        {"control_plane_entry", json::J::S(control_plane_entry)},
                        {"facets", facets},
                        {"data_plane_schemas", json::J::S(data_plane_schemas)},
                        {"data_plane_documents", json::J::S(data_plane_documents)},
                        {"semantic_models", jstr_array(semantic_models)},
                        {"contract_documents", jstr_array(contract_documents)}});
    }
};
struct Discovery {
    bool ok = false;
    ProjectDescriptor project;
    std::vector<DiscoveryIssue> issues;
    bool has_error() const {
        for (const auto &i : issues)
            if (i.severity == "error") return true;
        return false;
    }
    std::string to_json() const {
        json::J arr = json::J::A();
        for (const auto &i : issues)
            arr.arr.push_back(jobject({{"severity", json::J::S(i.severity)},
                                       {"where", json::J::S(i.where)},
                                       {"message", json::J::S(i.message)}}));
        return jwrite(jobject({{"protocol", json::J::S(kExecutionProtocol)},
                               {"ok", json::J::B(ok)},
                               {"project", project.to_j()},
                               {"issues", arr}}));
    }
};

inline Discovery discover_project(const std::string &root_in) {
    namespace fs = std::filesystem;
    Discovery d;
    d.project.root = fs::absolute(fs::path(root_in)).string();
    const std::string root = d.project.root;
    auto err = [&](const std::string &where, const std::string &msg) {
        d.issues.push_back({"error", where, msg});
    };
    auto warn = [&](const std::string &where, const std::string &msg) {
        d.issues.push_back({"warning", where, msg});
    };
    std::error_code ec;
    if (!fs::is_directory(root, ec)) {
        err("root", "not a directory: " + root);
        d.ok = false;
        return d;
    }
    const std::string manifest = join_path(root, "Dynamo.toml");
    const auto text = read_text_file(manifest);
    if (!text) {
        err("Dynamo.toml", "not found in " + root);
        d.ok = false;
        return d;
    }
    const TomlTable t = parse_toml_subset(*text);
    for (const auto &i : t.issues) d.issues.push_back(i);

    d.project.schema = t.str("schema");
    d.project.name = t.str("name");
    d.project.version = t.str("version");
    d.project.kind = t.str("ir.kind");
    d.project.ir_profile = t.str("ir.profile");
    d.project.abi_header = t.str("abi.header");
    d.project.control_plane_entry = t.str("control_plane.entry");
    d.project.data_plane_schemas = t.str("data_plane.schemas");
    d.project.data_plane_documents = t.str("data_plane.documents");
    d.project.benchmark_enabled = t.boolean("benchmark.enabled", false);

    if (d.project.schema != "dynamo.ir/v1")
        err("schema", "expected \"dynamo.ir/v1\", found \"" + d.project.schema + "\"");
    if (d.project.name.empty()) err("name", "empty project name");
    if (d.project.kind.empty()) err("ir.kind", "missing");
    if (d.project.ir_profile.empty()) err("ir.profile", "missing");
    else if (!fs::is_regular_file(join_path(root, d.project.ir_profile), ec))
        err("ir.profile", "referenced file not found: " + d.project.ir_profile);
    if (d.project.abi_header.empty()) err("abi.header", "missing");
    else if (!fs::is_regular_file(join_path(root, d.project.abi_header), ec))
        err("abi.header", "referenced file not found: " + d.project.abi_header);
    if (d.project.control_plane_entry.empty()) err("control_plane.entry", "missing");
    else if (!fs::is_regular_file(join_path(root, d.project.control_plane_entry), ec))
        err("control_plane.entry", "referenced file not found: " + d.project.control_plane_entry);

    for (const char *kind : {"analysis", "rewrite", "proof", "synthesis"}) {
        const std::string key = std::string("facets.") + kind;
        if (!t.get(key)) {
            warn(key, "facet list not declared; the executor cannot select a "
                      + std::string(kind) + " facet for this project");
            d.project.facet_paths[kind] = {};
            continue;
        }
        auto list = t.str_array(key);
        for (const auto &rel : list)
            if (!fs::is_regular_file(join_path(root, rel), ec))
                err(key, "referenced file not found: " + rel);
        d.project.facet_paths[kind] = std::move(list);
    }
    for (const char *key : {"data_plane.schemas", "data_plane.documents"}) {
        const std::string pat = (std::string(key) == "data_plane.schemas")
                                    ? d.project.data_plane_schemas
                                    : d.project.data_plane_documents;
        if (pat.empty()) { warn(key, "glob not declared"); continue; }
        if (glob_files(root, pat).empty())
            err(key, "glob \"" + pat + "\" matches no files");
    }
    if (d.project.benchmark_enabled)
        d.issues.push_back({"note", "benchmark.enabled",
                            "benchmarking is opt-in only (docs/07); not run by the executor"});

    // Discovered semantic model declarations (project root, non-recursive).
    const std::string sem_glob = "*" + std::string(".") + "sem.json";
    for (const auto &p : glob_files(root, sem_glob)) d.project.semantic_models.push_back(p);
    if (d.project.semantic_models.empty())
        warn("*.sem.json", "no canonical semantic-model declaration found in the project root");

    // Discovered contract documents: data-plane documents that are JSON, plus a
    // contracts/ fallback. *.schema.json files are schema documents, not stages.
    std::set<std::string> docs;
    if (!d.project.data_plane_documents.empty())
        for (const auto &p : glob_files(root, d.project.data_plane_documents)) {
            if (p.size() > 5 && p.compare(p.size() - 5, 5, ".json") == 0 &&
                !(p.size() > 12 && p.compare(p.size() - 12, 12, ".schema.json") == 0))
                docs.insert(p);
        }
    if (docs.empty())
        for (const auto &p : glob_files(root, "contracts/*.json")) {
            if (!(p.size() > 12 && p.compare(p.size() - 12, 12, ".schema.json") == 0))
                docs.insert(p);
        }
    for (const auto &p : docs) {
        const auto body = read_text_file(p);
        if (!body) { err(p, "cannot read contract document"); continue; }
        try {
            const json::J j = json::parse(*body);
            if (j.k != json::J::K::Obj) { err(p, "contract document is not a JSON object"); continue; }
        } catch (const std::exception &ex) {
            err(p, std::string("malformed JSON contract document: ") + ex.what());
            continue;
        }
        d.project.contract_documents.push_back(p);
    }
    d.ok = !d.has_error();
    return d;
}

// ---------------------------------------------------------------------------
// 3. Typed contracts discovered in a project (data plane)
// ---------------------------------------------------------------------------
struct AnalysisContract {
    std::string protocol, domain, direction = "forward", solver = "worklist", source_path;
    std::vector<std::string> lattices;
    std::vector<std::pair<std::string, std::string>> transfers; // (op, declared rule)
    bool present = false, ok = false;
    std::string error;
};
inline AnalysisContract parse_analysis_contract(const json::J &j, const std::string &path) {
    AnalysisContract c;
    c.present = true;
    c.source_path = path;
    c.protocol = j.str("protocol");
    if (!protocol_is(c.protocol, "dynamo.analysis")) { c.error = "not dynamo.analysis/v1"; return c; }
    c.domain = j.str("domain");
    c.direction = j.str("direction", "forward");
    c.solver = j.str("solver", "worklist");
    if (const auto *a = j.array("lattices"))
        for (const auto &x : *a) if (x.k == json::J::K::Str) c.lattices.push_back(x.s);
    if (const auto *a = j.array("transfers"))
        for (const auto &x : *a)
            if (x.k == json::J::K::Obj) c.transfers.emplace_back(x.str("op"), x.str("rule"));
    if (c.lattices.empty()) { c.error = "no lattices declared"; return c; }
    if (c.transfers.empty()) { c.error = "no transfer functions declared"; return c; }
    for (const auto &op : c.transfers)
        if (op.first.empty()) { c.error = "transfer without an op"; return c; }
    if (c.direction != "forward") {
        c.error = "direction \"" + c.direction + "\" is unsupported (the executor drives "
                  "a04's forward fixpoint only); refusing";
        return c;
    }
    c.ok = true;
    return c;
}
struct RewriteRuleSpec {
    std::string name, pattern, replacement, guard = "true";
    std::string preserve = "type,definedness,effects";
};
struct RewriteContract {
    std::string protocol, source_path;
    std::vector<RewriteRuleSpec> rules;
    bool present = false, ok = false;
    std::string error;
};
inline RewriteContract parse_rewrite_contract(const json::J &j, const std::string &path) {
    RewriteContract c;
    c.present = true;
    c.source_path = path;
    c.protocol = j.str("protocol");
    if (!protocol_is(c.protocol, "dynamo.rewrites")) { c.error = "not dynamo.rewrites/v1"; return c; }
    if (const auto *a = j.array("rules"))
        for (const auto &x : *a) {
            if (x.k != json::J::K::Obj) continue;
            RewriteRuleSpec r;
            r.name = x.str("name");
            r.pattern = x.str("pattern");
            r.replacement = x.str("replacement");
            r.guard = x.str("guard", "true");
            r.preserve = x.str("preserve", "type,definedness,effects");
            if (r.name.empty() || r.pattern.empty() || r.replacement.empty()) {
                c.error = "rule with empty name/pattern/replacement";
                return c;
            }
            c.rules.push_back(std::move(r));
        }
    if (c.rules.empty()) { c.error = "no rewrite rules declared"; return c; }
    c.ok = true;
    return c;
}
struct ObligationContract {
    std::string protocol, id, kind, logic, expect = "unsat", smt, source_path;
    bool present = false, ok = false;
    std::string error;
};
inline ObligationContract parse_obligation_contract(const json::J &j, const std::string &path) {
    ObligationContract c;
    c.present = true;
    c.source_path = path;
    c.protocol = j.str("protocol");
    if (!protocol_is(c.protocol, "dynamo.obligation")) { c.error = "not dynamo.obligation/v1"; return c; }
    c.id = j.str("id");
    c.kind = j.str("kind");
    c.logic = j.str("logic");
    c.expect = j.str("expect", "unsat");
    c.smt = j.str("smt");
    if (c.id.empty()) { c.error = "obligation has no id"; return c; }
    if (c.kind.empty()) { c.error = "obligation has no kind"; return c; }
    if (c.expect != "unsat") {
        c.error = "expect \"" + c.expect + "\": a satisfiability witness is never an "
                  "equivalence proof; this stage refuses it";
        return c;
    }
    c.ok = true;
    return c;
}
struct SynthesisContract {
    std::string protocol, source_path, source;
    unsigned width = 32;
    std::vector<std::string> inputs, instructions;
    std::size_t max_instructions = 3, max_candidates = 1000;
    bool present = false, ok = false;
    std::string error;
};
inline SynthesisContract parse_synthesis_contract(const json::J &j, const std::string &path) {
    SynthesisContract c;
    c.present = true;
    c.source_path = path;
    c.protocol = j.str("protocol");
    if (!protocol_is(c.protocol, "dynamo.synthesis")) { c.error = "not dynamo.synthesis/v1"; return c; }
    c.width = static_cast<unsigned>(j.num("bit_width", j.num("width", 32)));
    c.source = j.str("source");
    if (const auto *a = j.array("inputs"))
        for (const auto &x : *a) if (x.k == json::J::K::Str) c.inputs.push_back(x.s);
    if (const auto *a = j.array("instructions"))
        for (const auto &x : *a) if (x.k == json::J::K::Str) c.instructions.push_back(x.s);
    if (const auto *b = j.get("bounds")) {
        c.max_instructions = static_cast<std::size_t>(b->num("max_instructions", 3));
        c.max_candidates = static_cast<std::size_t>(b->num("max_candidates", 1000));
    }
    if (c.source.empty()) { c.error = "no synthesis source/target expression"; return c; }
    if (c.instructions.empty()) { c.error = "no grammar instructions declared"; return c; }
    if (c.width == 0 || c.width > 64) { c.error = "unsupported bit_width"; return c; }
    c.ok = true;
    return c;
}
struct LoweringContractDecl {
    a09::LoweringContract contract;
    std::string source_path, source_rep, target_rep, description;
    bool ok = false;
    std::string error;
};
inline LoweringContractDecl parse_lowering_contract(const json::J &j, const std::string &path,
                                                    const std::string &text) {
    LoweringContractDecl d;
    d.source_path = path;
    d.source_rep = j.str("source_representation");
    d.target_rep = j.str("target_representation");
    d.description = j.str("description");
    d.contract = a09::parse_contract(text);
    if (d.contract.mapping.empty()) {
        d.error = "not a usable dynamo.lowering-contract/v1 document (no mapping pairs)";
        return d;
    }
    if (d.contract.source.empty() || d.contract.target.empty()) {
        d.error = "lowering contract without source/target model names";
        return d;
    }
    d.ok = true;
    return d;
}
struct PipelineContractDoc {
    std::string source_path;
    a10::Pipeline pipeline;
    bool present = false, ok = false;
    std::string error;
};
struct ProgramSeedDoc {
    bool present = false;
    std::string source_path, sexp;
    unsigned width = 0;
    std::string origin;
};

struct ContractSet {
    std::string root, name;
    AnalysisContract analysis;
    RewriteContract rewrites;
    ObligationContract obligation;
    SynthesisContract synthesis;
    std::vector<LoweringContractDecl> lowerings;
    PipelineContractDoc pipeline;
    ProgramSeedDoc program;
    std::vector<std::string> other_documents; // protocol ids that are data, not stages
};
struct ContractCatalog {
    std::vector<ContractSet> sets;
    const ContractSet *find_root(const std::string &root) const {
        for (const auto &s : sets) if (s.root == root) return &s;
        return nullptr;
    }
    // Primary set first, then every other discovered project (Forge spans 10/11/12).
    std::vector<const ContractSet *> ordered(const std::string &primary_root) const {
        std::vector<const ContractSet *> out;
        if (const ContractSet *p = find_root(primary_root)) out.push_back(p);
        for (const auto &s : sets) if (s.root != primary_root) out.push_back(&s);
        return out;
    }
    const AnalysisContract *find_analysis(const std::string &root) const {
        for (const ContractSet *s : ordered(root)) if (s->analysis.ok) return &s->analysis;
        return nullptr;
    }
    const RewriteContract *find_rewrites(const std::string &root) const {
        for (const ContractSet *s : ordered(root)) if (s->rewrites.ok) return &s->rewrites;
        return nullptr;
    }
    const ObligationContract *find_obligation(const std::string &root) const {
        for (const ContractSet *s : ordered(root)) if (s->obligation.ok) return &s->obligation;
        return nullptr;
    }
    const SynthesisContract *find_synthesis(const std::string &root) const {
        for (const ContractSet *s : ordered(root)) if (s->synthesis.ok) return &s->synthesis;
        return nullptr;
    }
    // All lowering contracts that chain the given model names, in chain order.
    std::vector<const LoweringContractDecl *> lowering_chain(
        const std::string &root, const std::set<std::string> &available_models) const {
        std::vector<const LoweringContractDecl *> pool;
        for (const ContractSet *s : ordered(root))
            for (const auto &d : s->lowerings)
                if (d.ok && available_models.count(d.contract.source) &&
                    available_models.count(d.contract.target))
                    pool.push_back(&d);
        std::vector<const LoweringContractDecl *> chain;
        std::string cursor;
        std::set<const LoweringContractDecl *> used;
        for (;;) {
            const LoweringContractDecl *next = nullptr;
            for (const LoweringContractDecl *d : pool) {
                if (used.count(d)) continue;
                if (cursor.empty() ? true : d->contract.source == cursor) { next = d; break; }
            }
            if (!next) break;
            chain.push_back(next);
            used.insert(next);
            cursor = next->contract.target;
        }
        return chain;
    }
};
inline ContractCatalog scan_contracts(const std::vector<Discovery> &projects) {
    ContractCatalog cat;
    for (const auto &d : projects) {
        if (!d.ok) continue;
        ContractSet set;
        set.root = d.project.root;
        set.name = d.project.name;
        for (const auto &path : d.project.contract_documents) {
            const auto text = read_text_file(path);
            if (!text) continue;
            json::J j;
            try { j = json::parse(*text); } catch (...) { continue; }
            const std::string proto = j.str("protocol");
            if (protocol_is(proto, "dynamo.analysis")) set.analysis = parse_analysis_contract(j, path);
            else if (protocol_is(proto, "dynamo.rewrites")) set.rewrites = parse_rewrite_contract(j, path);
            else if (protocol_is(proto, "dynamo.obligation")) set.obligation = parse_obligation_contract(j, path);
            else if (protocol_is(proto, "dynamo.synthesis")) set.synthesis = parse_synthesis_contract(j, path);
            else if (protocol_is(proto, "dynamo.lowering-contract"))
                set.lowerings.push_back(parse_lowering_contract(j, path, *text));
            else if (protocol_is(proto, "dynamo.pipeline")) {
                set.pipeline.present = true;
                set.pipeline.source_path = path;
                try {
                    set.pipeline.pipeline = a10::parse_pipeline(*text);
                    if (set.pipeline.pipeline.stages.empty())
                        set.pipeline.error = "pipeline declares no stages";
                    else set.pipeline.ok = true;
                } catch (const std::exception &ex) {
                    set.pipeline.error = std::string("malformed pipeline: ") + ex.what();
                }
            } else if (protocol_is(proto, "dynamo.pipeline-strict")) {
                set.other_documents.push_back(proto + " (a strict authorization schedule is "
                                                     "executed by `dynamo execute --schedule`, "
                                                     "not by the legacy facet executor)");
            } else if (protocol_is(proto, "dynamo.program")) {
                set.program.present = true;
                set.program.source_path = path;
                set.program.sexp = j.str("sexp");
                set.program.width = static_cast<unsigned>(j.num("width", 0));
                set.program.origin = j.str("origin", path);
            } else if (!proto.empty()) {
                set.other_documents.push_back(proto);
            }
        }
        cat.sets.push_back(std::move(set));
    }
    return cat;
}

// ---------------------------------------------------------------------------
// 3b. Contract expression surface syntax
// ---------------------------------------------------------------------------
// Typed contracts (dynamo.rewrites/v1 / dynamo.synthesis/v1 / dynamo.program/v1)
// write patterns in the canonical typed S-expression surface syntax, except that
// a BARE `$name` atom is a wildcard (it is not a `(Var w "$name")` node). The
// frozen SexpParser requires every argument to be a list, so this reader accepts
// the surface form and maps a bare `$name` to `(Var 0 "$name")`: width 0 is the
// documented "untyped wildcard" that a05::match accepts at any width.
struct ContractExprReader {
    std::string_view s;
    std::size_t p = 0;
    std::string err;
    explicit ContractExprReader(std::string_view text) : s(text) {}
    void ws() {
        while (p < s.size() && std::isspace(static_cast<unsigned char>(s[p]))) ++p;
    }
    char peek() { ws(); return p < s.size() ? s[p] : '\0'; }
    std::string atom() {
        ws();
        std::string a;
        if (p < s.size() && s[p] == '"') {
            ++p;
            while (p < s.size() && s[p] != '"') {
                if (s[p] == '\\' && p + 1 < s.size()) ++p;
                a += s[p++];
            }
            if (p < s.size()) ++p;
            return a;
        }
        while (p < s.size() && !std::isspace(static_cast<unsigned char>(s[p])) &&
               s[p] != '(' && s[p] != ')')
            a += s[p++];
        return a;
    }
    static bool number(const std::string &a, long long &out) {
        if (a.empty()) return false;
        std::size_t i = 0;
        if (a[i] == '-' || a[i] == '+') ++i;
        if (i >= a.size()) return false;
        for (std::size_t j = i; j < a.size(); ++j)
            if (!std::isdigit(static_cast<unsigned char>(a[j]))) return false;
        out = std::stoll(a);
        return true;
    }
    SemExpr node() {
        ws();
        if (peek() != '(') {
            const std::string a = atom();
            if (!a.empty() && (a[0] == '$' || a[0] == '@')) return e_var(a, 0);
            err = "bare atom \"" + a + "\" is not a wildcard or an expression";
            return e_undef(0);
        }
        ++p; // '('
        const std::string tag = atom();
        const auto op = op_from_name(tag);
        if (!op) { err = "unknown semantic tag \"" + tag + "\""; return e_undef(0); }
        SemExpr e;
        e.op = *op;
        const std::string wtext = atom();
        long long w = 0;
        if (!number(wtext, w) || w < 0 || w > 64) {
            err = "bad width \"" + wtext + "\" in (" + tag + " ...)";
            return e_undef(0);
        }
        e.width = static_cast<unsigned>(w);
        switch (e.op) {
        case Op::Const: {
            const std::string v = atom();
            long long imm = 0;
            if (!number(v, imm)) { err = "bad constant \"" + v + "\""; return e_undef(0); }
            e.imm = imm;
            break;
        }
        case Op::Var:
        case Op::StateRead:
            e.name = atom();
            break;
        case Op::Trap:
        case Op::Undef:
        case Op::Poison:
            break;
        case Op::StateWrite:
        case Op::Call:
            e.name = atom();
            while (peek() != ')' && peek() != '\0') e.args.push_back(node());
            break;
        default:
            while (peek() != ')' && peek() != '\0') e.args.push_back(node());
            break;
        }
        ws();
        if (p >= s.size() || s[p] != ')') { err = "missing ')' in (" + tag + " ...)"; return e_undef(0); }
        ++p;
        return e;
    }
};
inline bool parse_contract_expr(std::string_view text, SemExpr &out, std::string &why) {
    ContractExprReader r(text);
    out = r.node();
    if (!r.err.empty()) { why = r.err; return false; }
    r.ws();
    if (r.p != text.size()) { why = "trailing content in contract expression"; return false; }
    return true;
}

// ---------------------------------------------------------------------------
// 4. Model catalog: real ingest (a02) + real validation (a01)
// ---------------------------------------------------------------------------
struct ModelEntry {
    std::string name;
    std::string project_root;
    std::string source_path;
    SemanticModel model;
    EntityId canonical_hash = 0;
    std::size_t operation_count = 0;
    std::string ingest_engine = "a02::ingest_semantic_model";
    a02::ProfileStatus ingest_status = a02::ProfileStatus::Malformed;
    std::string ingest_detail;
    bool validation_ok = false;
    std::vector<std::string> validation_issues;
};
struct ModelCatalog {
    std::map<std::string, ModelEntry> entries;
    std::vector<std::string> diagnostics;

    const ModelEntry *find(const std::string &name) const {
        auto it = entries.find(name);
        return it == entries.end() ? nullptr : &it->second;
    }
    std::set<std::string> names() const {
        std::set<std::string> out;
        for (const auto &kv : entries) out.insert(kv.first);
        return out;
    }
    std::vector<std::string> names_for_project(const std::string &root) const {
        std::vector<std::string> out;
        for (const auto &kv : entries)
            if (kv.second.project_root == root) out.push_back(kv.first);
        return out;
    }
    // The model a project's ingest stage should resolve to.
    std::string primary_for(const ProjectDescriptor &p, const std::string &override_name) const {
        if (!override_name.empty() && find(override_name)) return override_name;
        const auto own = names_for_project(p.root);
        for (const auto &n : own)
            if (n == p.kind || n == p.name) return n;
        if (!own.empty()) return own.front();
        if (find(p.kind)) return p.kind;
        if (entries.size() == 1) return entries.begin()->first;
        return {};
    }
    bool add_file(const std::string &project_root, const std::string &path, const Budget &budget) {
        const auto text = read_text_file(path);
        if (!text) { diagnostics.push_back("cannot read semantic model: " + path); return false; }
        const a02::IngestResult ing = a02::ingest_semantic_model(*text, budget);
        if (ing.status != a02::ProfileStatus::Ok) {
            diagnostics.push_back("ingest rejected " + path + ": " +
                                  a02::to_string(ing.status) + " (" + ing.detail + ")");
            return false;
        }
        ModelEntry e;
        e.name = ing.model.name();
        e.project_root = project_root;
        e.source_path = path;
        e.model = ing.model;
        e.canonical_hash = ing.model.canonical_hash();
        e.operation_count = ing.model.size();
        e.ingest_status = ing.status;
        e.ingest_detail = ing.detail;
        const ValidationReport rep = a01::validate_strict(e.model);
        e.validation_ok = rep.ok();
        for (const auto &i : rep.issues)
            e.validation_issues.push_back(std::string(i.fatal ? "[error] " : "[warn] ") +
                                          i.where + ": " + i.message);
        auto it = entries.find(e.name);
        if (it != entries.end()) {
            if (it->second.canonical_hash != e.canonical_hash) {
                diagnostics.push_back("model name collision with different content: " + e.name +
                                      " (" + it->second.source_path + " vs " + path + ")");
                return false;
            }
            return true; // identical declaration already ingested
        }
        entries.emplace(e.name, std::move(e));
        return true;
    }
};
inline ModelCatalog load_models(const std::vector<Discovery> &projects, const Budget &budget) {
    ModelCatalog cat;
    for (const auto &d : projects) {
        if (!d.ok) continue;
        for (const auto &path : d.project.semantic_models)
            cat.add_file(d.project.root, path, budget);
    }
    return cat;
}

// ---------------------------------------------------------------------------
// 5. Typed artifacts
// ---------------------------------------------------------------------------
enum class ArtifactKind { Model, Facts, Certificate, Program, Candidate, Lowered };
inline const char *artifact_kind_name(ArtifactKind k) {
    switch (k) {
    case ArtifactKind::Model: return "model";
    case ArtifactKind::Facts: return "facts";
    case ArtifactKind::Certificate: return "certificate";
    case ArtifactKind::Program: return "program";
    case ArtifactKind::Candidate: return "candidate";
    case ArtifactKind::Lowered: return "lowered";
    }
    return "unknown";
}
inline const char *synthesis_status_name(SynthesisStatus s) {
    switch (s) {
    case SynthesisStatus::Found: return "found";
    case SynthesisStatus::Exhausted: return "exhausted";
    case SynthesisStatus::Unknown: return "unknown";
    case SynthesisStatus::Error: return "error";
    }
    return "unknown";
}
struct ModelArtifact {
    std::string protocol = kModelArtifactProtocol;
    std::string primary;
    struct Ref {
        std::string name, source_path, version;
        std::string canonical_hash; // decimal string (EntityId may exceed 2^63)
        std::size_t operation_count = 0;
        bool validation_ok = false;
        std::vector<std::string> validation_issues;
    };
    std::vector<Ref> models;
    json::J to_j() const {
        json::J arr = json::J::A();
        for (const auto &r : models)
            arr.arr.push_back(jobject({{"name", json::J::S(r.name)},
                                       {"source_path", json::J::S(r.source_path)},
                                       {"version", json::J::S(r.version)},
                                       {"canonical_hash", json::J::S(r.canonical_hash)},
                                       {"operation_count", json::J::I((long long)r.operation_count)},
                                       {"validation_ok", json::J::B(r.validation_ok)},
                                       {"validation_issues", jstr_array(r.validation_issues)}}));
        return jobject({{"protocol", json::J::S(protocol)},
                        {"primary", json::J::S(primary)},
                        {"models", arr}});
    }
    static ModelArtifact from_j(const json::J &j) {
        ModelArtifact a;
        a.protocol = j.str("protocol");
        a.primary = j.str("primary");
        if (const auto *arr = j.array("models"))
            for (const auto &x : *arr) {
                Ref r;
                r.name = x.str("name");
                r.source_path = x.str("source_path");
                r.version = x.str("version");
                r.canonical_hash = x.str("canonical_hash");
                r.operation_count = static_cast<std::size_t>(x.num("operation_count"));
                r.validation_ok = x.boolean("validation_ok");
                if (const auto *v = x.array("validation_issues"))
                    for (const auto &s : *v) if (s.k == json::J::K::Str) r.validation_issues.push_back(s.s);
                a.models.push_back(std::move(r));
            }
        return a;
    }
};
struct GroundPair {
    std::string op;
    std::vector<std::tuple<std::string, std::uint64_t, unsigned>> inputs; // name,bits,width
    std::string constant_fact; // a04 Constant-lattice result fact (decimal)
    std::uint64_t eval_bits = 0;
    unsigned eval_width = 0;
    bool eval_defined = false;
    bool eval_trapped = false;
    bool agrees = false;
    json::J to_j() const {
        json::J ins = json::J::A();
        for (const auto &i : inputs)
            ins.arr.push_back(jobject({{"name", json::J::S(std::get<0>(i))},
                                       {"bits", json::J::S(std::to_string(std::get<1>(i)))},
                                       {"width", json::J::I((long long)std::get<2>(i))}}));
        return jobject({{"op", json::J::S(op)},
                        {"inputs", ins},
                        {"constant_fact", json::J::S(constant_fact)},
                        {"eval_bits", json::J::S(std::to_string(eval_bits))},
                        {"eval_width", json::J::I((long long)eval_width)},
                        {"eval_defined", json::J::B(eval_defined)},
                        {"eval_trapped", json::J::B(eval_trapped)},
                        {"agrees", json::J::B(agrees)}});
    }
    static GroundPair from_j(const json::J &j) {
        GroundPair p;
        p.op = j.str("op");
        if (const auto *ins = j.array("inputs"))
            for (const auto &x : *ins) {
                std::uint64_t bits = 0;
                try { bits = std::stoull(x.str("bits", "0")); } catch (...) { bits = 0; }
                p.inputs.emplace_back(x.str("name"), bits,
                                      static_cast<unsigned>(x.num("width", 32)));
            }
        p.constant_fact = j.str("constant_fact");
        try { p.eval_bits = std::stoull(j.str("eval_bits", "0")); } catch (...) { p.eval_bits = 0; }
        p.eval_width = static_cast<unsigned>(j.num("eval_width"));
        p.eval_defined = j.boolean("eval_defined");
        p.eval_trapped = j.boolean("eval_trapped");
        p.agrees = j.boolean("agrees");
        return p;
    }
};
// Stable signature of the ground pairs: the certificate's target identity.
inline EntityId ground_signature(const std::vector<GroundPair> &pairs) {
    std::vector<std::string> rows;
    for (const auto &p : pairs) {
        std::string r = p.op;
        for (const auto &i : p.inputs)
            r += "|" + std::get<0>(i) + "=" + std::to_string(std::get<1>(i)) + "/" +
                 std::to_string(std::get<2>(i));
        r += "|fact=" + p.constant_fact + "|eval=" + std::to_string(p.eval_bits) + "/" +
             std::to_string(p.eval_width) + (p.eval_defined ? "d" : "u") + (p.agrees ? "=1" : "=0");
        rows.push_back(std::move(r));
    }
    std::sort(rows.begin(), rows.end());
    std::string all;
    for (const auto &r : rows) all += r + ";";
    return stable_id(all);
}
struct LatticeFacts {
    std::string lattice, status;
    std::size_t iterations = 0;
    std::vector<std::pair<std::string, std::string>> facts;
};
struct OpFacts {
    std::string op;
    std::vector<LatticeFacts> lattices;
};
struct FactArtifact {
    std::string protocol = kFactsArtifactProtocol;
    std::string model, model_hash, domain, direction, solver;
    std::vector<OpFacts> ops;
    std::vector<GroundPair> ground;
    bool ground_agreement = false;
    Certificate certificate;      // GroundEvaluation certificate (metadata envelope)
    bool certificate_checked = false;
    json::J to_j() const {
        json::J opsj = json::J::A();
        for (const auto &o : ops) {
            json::J lj = json::J::A();
            for (const auto &l : o.lattices) {
                json::J fj = json::J::O();
                for (const auto &kv : l.facts) fj.obj.emplace_back(kv.first, json::J::S(kv.second));
                lj.arr.push_back(jobject({{"lattice", json::J::S(l.lattice)},
                                          {"status", json::J::S(l.status)},
                                          {"iterations", json::J::I((long long)l.iterations)},
                                          {"facts", fj}}));
            }
            opsj.arr.push_back(jobject({{"op", json::J::S(o.op)}, {"lattices", lj}}));
        }
        json::J gj = json::J::A();
        for (const auto &g : ground) gj.arr.push_back(g.to_j());
        return jobject({{"protocol", json::J::S(protocol)},
                        {"model", json::J::S(model)},
                        {"model_hash", json::J::S(model_hash)},
                        {"domain", json::J::S(domain)},
                        {"direction", json::J::S(direction)},
                        {"solver", json::J::S(solver)},
                        {"ops", opsj},
                        {"ground", gj},
                        {"ground_agreement", json::J::B(ground_agreement)},
                        {"certificate", jparse_or_string(certificate.to_json())},
                        {"certificate_checked", json::J::B(certificate_checked)}});
    }
    static FactArtifact from_j(const json::J &j) {
        FactArtifact a;
        a.protocol = j.str("protocol");
        a.model = j.str("model");
        a.model_hash = j.str("model_hash");
        a.domain = j.str("domain");
        a.direction = j.str("direction");
        a.solver = j.str("solver");
        if (const auto *arr = j.array("ops"))
            for (const auto &o : *arr) {
                OpFacts f;
                f.op = o.str("op");
                if (const auto *ls = o.array("lattices"))
                    for (const auto &l : *ls) {
                        LatticeFacts lf;
                        lf.lattice = l.str("lattice");
                        lf.status = l.str("status");
                        lf.iterations = static_cast<std::size_t>(l.num("iterations"));
                        if (const auto *fj = l.get("facts"))
                            for (const auto &kv : fj->obj)
                                if (kv.second.k == json::J::K::Str)
                                    lf.facts.emplace_back(kv.first, kv.second.s);
                        f.lattices.push_back(std::move(lf));
                    }
                a.ops.push_back(std::move(f));
            }
        if (const auto *gs = j.array("ground"))
            for (const auto &g : *gs) a.ground.push_back(GroundPair::from_j(g));
        a.ground_agreement = j.boolean("ground_agreement");
        a.certificate_checked = j.boolean("certificate_checked");
        if (const auto *c = j.get("certificate"))
            if (c->k == json::J::K::Obj) a.certificate = Certificate::from_json(jwrite(*c));
        return a;
    }
};

// ---------------------------------------------------------------------------
// 6. Bounded (finite-domain) evidence -- EVIDENCE ONLY
// ---------------------------------------------------------------------------
struct EvidenceReport {
    std::string method = "finite-domain-differential";
    unsigned domain_width = 0;
    std::size_t variables = 0, cases_checked = 0, mismatches = 0,
                undefined_cases = 0, trapped_cases = 0;
    bool exhaustive = false, budget_exhausted = false;
    std::string first_counterexample;
    std::string note =
        "Finite-domain execution. This is EVIDENCE, not a universal proof: a "
        "mismatch refutes the claim, agreement over a sampled/limited domain "
        "never establishes it over the operation widths.";
    json::J to_j() const {
        return jobject({{"method", json::J::S(method)},
                        {"domain_width", json::J::I((long long)domain_width)},
                        {"variables", json::J::I((long long)variables)},
                        {"cases_checked", json::J::I((long long)cases_checked)},
                        {"exhaustive", json::J::B(exhaustive)},
                        {"mismatches", json::J::I((long long)mismatches)},
                        {"undefined_cases", json::J::I((long long)undefined_cases)},
                        {"trapped_cases", json::J::I((long long)trapped_cases)},
                        {"budget_exhausted", json::J::B(budget_exhausted)},
                        {"first_counterexample", json::J::S(first_counterexample)},
                        {"note", json::J::S(note)}});
    }
};
inline bool evidence_safe(const SemExpr &e) {
    switch (e.op) {
    case Op::Const: case Op::Var:
    case Op::Add: case Op::Sub: case Op::Mul: case Op::And: case Op::Or: case Op::Xor:
    case Op::Shl: case Op::LShr: case Op::AShr: case Op::Not: case Op::Neg:
    case Op::Eq: case Op::Ne: case Op::ULT: case Op::ULE: case Op::UGT: case Op::UGE:
    case Op::SLT: case Op::SLE: case Op::SGT: case Op::SGE:
    case Op::Select: case Op::Zext: case Op::Sext: case Op::Trunc: case Op::Bitcast:
        break;
    default:
        return false; // effects / traps / undefined / calls are not comparable
    }
    for (const auto &a : e.args)
        if (!evidence_safe(a)) return false;
    return true;
}
inline void collect_free_vars(const SemExpr &e, std::set<std::string> &out) {
    if (e.op == Op::Var) out.insert(e.name);
    for (const auto &a : e.args) collect_free_vars(a, out);
}
inline std::vector<std::string> free_variables(const SemExpr &e) {
    std::set<std::string> s;
    collect_free_vars(e, s);
    return std::vector<std::string>(s.begin(), s.end());
}
inline std::string hex_bits(std::uint64_t b, unsigned w) {
    std::ostringstream o;
    o << "0x" << std::hex << (w >= 64 ? b : (b & mask_of(w)));
    return o.str();
}
inline EvidenceReport bounded_differential(const SemExpr &lhs, const SemExpr &rhs,
                                           const std::vector<std::string> &vars,
                                           unsigned domain_width, std::size_t case_cap,
                                           const Budget &budget) {
    EvidenceReport r;
    if (domain_width == 0) domain_width = 4;
    if (domain_width > 32) domain_width = 32;
    r.domain_width = domain_width;
    r.variables = vars.size();
    if (!evidence_safe(lhs) || !evidence_safe(rhs)) {
        r.method = "refused-effectful";
        r.note = "Bounded evidence refused: a term contains effects, traps, "
                 "undefinedness or a call, so concrete evaluation is not a "
                 "meaningful equivalence witness.";
        return r;
    }
    const std::uint64_t domain = std::uint64_t{1} << domain_width;
    const std::size_t n = vars.empty() ? 1 : vars.size();
    std::size_t cases = case_cap;
    if (domain_width * n <= 20) {
        const std::size_t total = std::size_t{1} << (domain_width * n);
        r.exhaustive = total <= case_cap;
        cases = std::min(total, case_cap);
    }
    for (std::size_t i = 0; i < cases; ++i) {
        std::map<std::string, Value> env;
        if (r.exhaustive) {
            std::size_t x = i;
            for (std::size_t j = 0; j < vars.size(); ++j) {
                const std::uint64_t v = static_cast<std::uint64_t>(x % domain);
                x /= static_cast<std::size_t>(domain);
                env[vars[j]] = Value{v, 64};
            }
        } else {
            for (std::size_t j = 0; j < vars.size(); ++j) {
                const std::uint64_t mixed =
                    (static_cast<std::uint64_t>(i) * 0x9E3779B97F4A7C15ULL) ^
                    (static_cast<std::uint64_t>(j + 1) * 0xBF58476D1CE4E5B9ULL);
                env[vars[j]] = Value{mixed & mask_of(domain_width), 64};
            }
        }
        MachineState sl, sr;
        sl.max_steps = budget.max_steps;
        sr.max_steps = budget.max_steps;
        const EvalResult a = eval(lhs, env, sl, nullptr);
        const EvalResult b = eval(rhs, env, sr, nullptr);
        ++r.cases_checked;
        if (sl.budget_exhausted || sr.budget_exhausted) r.budget_exhausted = true;
        if (sl.trapped || sr.trapped) { ++r.trapped_cases; continue; }
        if (!a.defined || !b.defined) { ++r.undefined_cases; continue; }
        if (a.value.bits != b.value.bits || a.value.width != b.value.width) {
            ++r.mismatches;
            if (r.first_counterexample.empty()) {
                std::string c;
                for (const auto &kv : env)
                    c += (c.empty() ? "" : ",") + kv.first + "=" + hex_bits(kv.second.bits, domain_width);
                r.first_counterexample = c + ";lhs=" + hex_bits(a.value.bits, a.value.width) +
                                         ";rhs=" + hex_bits(b.value.bits, b.value.width);
            }
        }
    }
    return r;
}

// ---------------------------------------------------------------------------
// 7. Typed artifacts (program / proof / candidate / lowering)
// ---------------------------------------------------------------------------
struct RewriteStep {
    std::string rule;
    SemExpr before, after;
    Verdict engine_verdict = Verdict::Unknown;
    ProofBasis basis = ProofBasis::None;
    Certificate certificate;
    bool rechecked = false;
    std::string detail;
    json::J to_j() const {
        return jobject({{"rule", json::J::S(rule)},
                        {"before", json::J::S(expr_to_sexp(before))},
                        {"after", json::J::S(expr_to_sexp(after))},
                        {"engine_verdict", json::J::S(std::string(to_string(engine_verdict)))},
                        {"basis", json::J::S(basis_name(basis))},
                        {"rechecked", json::J::B(rechecked)},
                        {"detail", json::J::S(detail)},
                        {"certificate", jparse_or_string(certificate.to_json())}});
    }
    static RewriteStep from_j(const json::J &j) {
        RewriteStep s;
        s.rule = j.str("rule");
        try { s.before = sexp_to_expr(j.str("before")); } catch (...) {}
        try { s.after = sexp_to_expr(j.str("after")); } catch (...) {}
        s.engine_verdict = verdict_from_string(j.str("engine_verdict")).value_or(Verdict::Unknown);
        s.rechecked = j.boolean("rechecked");
        s.detail = j.str("detail");
        if (const auto *c = j.get("certificate"))
            if (c->k == json::J::K::Obj) {
                try { s.certificate = Certificate::from_json(jwrite(*c)); } catch (...) {}
            }
        // Basis is re-derived by recheck, never trusted from the payload.
        return s;
    }
};
struct ProgramArtifact {
    std::string protocol = kProgramArtifactProtocol;
    SemExpr expr;
    unsigned width = 0;
    std::vector<std::string> variables;
    std::string origin;
    SemExpr seed;
    bool transformed = false;
    std::vector<RewriteStep> steps;
    std::string rules_source;
    json::J to_j() const {
        json::J sj = json::J::A();
        for (const auto &s : steps) sj.arr.push_back(s.to_j());
        return jobject({{"protocol", json::J::S(protocol)},
                        {"sexp", json::J::S(expr_to_sexp(expr))},
                        {"seed", json::J::S(expr_to_sexp(seed))},
                        {"width", json::J::I((long long)width)},
                        {"variables", jstr_array(variables)},
                        {"origin", json::J::S(origin)},
                        {"transformed", json::J::B(transformed)},
                        {"rules_source", json::J::S(rules_source)},
                        {"steps", sj}});
    }
    static ProgramArtifact from_j(const json::J &j) {
        ProgramArtifact p;
        p.protocol = j.str("protocol");
        try { p.expr = sexp_to_expr(j.str("sexp")); } catch (...) {}
        try { p.seed = sexp_to_expr(j.str("seed")); } catch (...) { p.seed = p.expr; }
        p.width = static_cast<unsigned>(j.num("width"));
        if (const auto *v = j.array("variables"))
            for (const auto &x : *v) if (x.k == json::J::K::Str) p.variables.push_back(x.s);
        p.origin = j.str("origin");
        p.transformed = j.boolean("transformed");
        p.rules_source = j.str("rules_source");
        if (const auto *s = j.array("steps"))
            for (const auto &x : *s) p.steps.push_back(RewriteStep::from_j(x));
        return p;
    }
};
struct DischargeStep {
    std::string rule, obligation;
    SemExpr lhs, rhs;
    Verdict engine_verdict = Verdict::Unknown;
    std::string engine_solver;
    ProofBasis basis = ProofBasis::None;
    Certificate certificate;
    bool independent = false;
    std::string detail;
    json::J to_j() const {
        return jobject({{"rule", json::J::S(rule)},
                        {"obligation", json::J::S(obligation)},
                        {"lhs", json::J::S(expr_to_sexp(lhs))},
                        {"rhs", json::J::S(expr_to_sexp(rhs))},
                        {"engine_verdict", json::J::S(std::string(to_string(engine_verdict)))},
                        {"engine_solver", json::J::S(engine_solver)},
                        {"basis", json::J::S(basis_name(basis))},
                        {"independent_recheck", json::J::B(independent)},
                        {"detail", json::J::S(detail)},
                        {"certificate", jparse_or_string(certificate.to_json())}});
    }
    static DischargeStep from_j(const json::J &j) {
        DischargeStep s;
        s.rule = j.str("rule");
        s.obligation = j.str("obligation");
        try { s.lhs = sexp_to_expr(j.str("lhs")); } catch (...) {}
        try { s.rhs = sexp_to_expr(j.str("rhs")); } catch (...) {}
        s.engine_verdict = verdict_from_string(j.str("engine_verdict")).value_or(Verdict::Unknown);
        s.engine_solver = j.str("engine_solver");
        s.detail = j.str("detail");
        if (const auto *c = j.get("certificate"))
            if (c->k == json::J::K::Obj) {
                try { s.certificate = Certificate::from_json(jwrite(*c)); } catch (...) {}
            }
        return s;
    }
};
struct ProofArtifact {
    std::string protocol = kProofArtifactProtocol;
    std::string obligation_id, kind;
    std::string declared_logic, declared_expect, declared_smt_hash;
    std::string model, program_origin;
    SemExpr lhs, rhs; // composed: the program before -> after
    std::vector<DischargeStep> steps;
    Verdict verdict = Verdict::Unknown;
    ProofBasis basis = ProofBasis::None;
    std::string proof_scope = "none"; // "universal" | "ground" | "none"
    std::string engine = "a06::prove_equivalence_ext";
    std::string detail;
    EvidenceReport evidence;
    Certificate certificate;
    bool certificate_checked = false;
    bool solver_used = false;
    std::string solver_note;
    bool proof_grade() const {
        return basis_proof_grade(basis) &&
               (proof_scope == "universal" || proof_scope == "ground");
    }
    json::J to_j() const {
        json::J sj = json::J::A();
        for (const auto &s : steps) sj.arr.push_back(s.to_j());
        return jobject({{"protocol", json::J::S(protocol)},
                        {"obligation_id", json::J::S(obligation_id)},
                        {"kind", json::J::S(kind)},
                        {"declared_logic", json::J::S(declared_logic)},
                        {"declared_expect", json::J::S(declared_expect)},
                        {"declared_smt_hash", json::J::S(declared_smt_hash)},
                        {"model", json::J::S(model)},
                        {"program_origin", json::J::S(program_origin)},
                        {"lhs", json::J::S(expr_to_sexp(lhs))},
                        {"rhs", json::J::S(expr_to_sexp(rhs))},
                        {"steps", sj},
                        {"verdict", json::J::S(std::string(to_string(verdict)))},
                        {"basis", json::J::S(basis_name(basis))},
                        {"proof_scope", json::J::S(proof_scope)},
                        {"proof_grade", json::J::B(proof_grade())},
                        {"engine", json::J::S(engine)},
                        {"detail", json::J::S(detail)},
                        {"evidence", evidence.to_j()},
                        {"certificate", jparse_or_string(certificate.to_json())},
                        {"certificate_checked", json::J::B(certificate_checked)},
                        {"solver_used", json::J::B(solver_used)},
                        {"solver_note", json::J::S(solver_note)}});
    }
    static ProofArtifact from_j(const json::J &j) {
        ProofArtifact p;
        p.protocol = j.str("protocol");
        p.obligation_id = j.str("obligation_id");
        p.kind = j.str("kind");
        p.declared_logic = j.str("declared_logic");
        p.declared_expect = j.str("declared_expect");
        p.declared_smt_hash = j.str("declared_smt_hash");
        p.model = j.str("model");
        p.program_origin = j.str("program_origin");
        try { p.lhs = sexp_to_expr(j.str("lhs")); } catch (...) {}
        try { p.rhs = sexp_to_expr(j.str("rhs")); } catch (...) {}
        if (const auto *s = j.array("steps"))
            for (const auto &x : *s) p.steps.push_back(DischargeStep::from_j(x));
        p.verdict = verdict_from_string(j.str("verdict")).value_or(Verdict::Unknown);
        p.proof_scope = j.str("proof_scope", "none");
        p.engine = j.str("engine");
        p.detail = j.str("detail");
        p.certificate_checked = j.boolean("certificate_checked");
        p.solver_used = j.boolean("solver_used");
        p.solver_note = j.str("solver_note");
        if (const auto *c = j.get("certificate"))
            if (c->k == json::J::K::Obj) {
                try { p.certificate = Certificate::from_json(jwrite(*c)); } catch (...) {}
            }
        // basis is re-derived in recheck_proof_artifact (never trusted).
        return p;
    }
};
struct CandidateArtifact {
    std::string protocol = kSynthesisArtifactProtocol;
    std::string model, verifier_engine, verifier_basis, detail;
    SemExpr target, candidate;
    SynthesisStatus status = SynthesisStatus::Unknown;
    std::size_t explored = 0;
    Certificate certificate;
    bool independently_verified = false;
    json::J to_j() const {
        return jobject({{"protocol", json::J::S(protocol)},
                        {"model", json::J::S(model)},
                        {"target", json::J::S(expr_to_sexp(target))},
                        {"candidate", json::J::S(expr_to_sexp(candidate))},
                        {"status", json::J::S(std::string(synthesis_status_name(status)))},
                        {"explored", json::J::I((long long)explored)},
                        {"verifier_engine", json::J::S(verifier_engine)},
                        {"verifier_basis", json::J::S(verifier_basis)},
                        {"independently_verified", json::J::B(independently_verified)},
                        {"detail", json::J::S(detail)},
                        {"certificate", jparse_or_string(certificate.to_json())}});
    }
};
struct HopReport {
    std::string source, target, source_rep, target_rep, contract_path, detail;
    std::size_t pairs = 0, proved_pairs = 0;
    Verdict verdict = Verdict::Unknown;
    ProofBasis basis = ProofBasis::None;
    bool ok = false, certificates_checked = false;
    std::vector<Certificate> certificates;
    bool lift_ok = false;
    Verdict lift_verdict = Verdict::Unknown;
    std::string lift_detail;
    json::J to_j() const {
        json::J cj = json::J::A();
        for (const auto &c : certificates) cj.arr.push_back(jparse_or_string(c.to_json()));
        return jobject({{"source", json::J::S(source)},
                        {"target", json::J::S(target)},
                        {"source_representation", json::J::S(source_rep)},
                        {"target_representation", json::J::S(target_rep)},
                        {"contract_path", json::J::S(contract_path)},
                        {"pairs", json::J::I((long long)pairs)},
                        {"proved_pairs", json::J::I((long long)proved_pairs)},
                        {"verdict", json::J::S(std::string(to_string(verdict)))},
                        {"basis", json::J::S(basis_name(basis))},
                        {"ok", json::J::B(ok)},
                        {"certificates_checked", json::J::B(certificates_checked)},
                        {"certificates", cj},
                        {"lift_ok", json::J::B(lift_ok)},
                        {"lift_verdict", json::J::S(std::string(to_string(lift_verdict)))},
                        {"lift_detail", json::J::S(lift_detail)},
                        {"detail", json::J::S(detail)}});
    }
};
struct LoweringArtifact {
    std::string protocol = kLoweringArtifactProtocol;
    std::vector<HopReport> hops;
    std::string candidate_id, candidate_hash;
    bool verified = false;
    json::J to_j() const {
        json::J hj = json::J::A();
        for (const auto &h : hops) hj.arr.push_back(h.to_j());
        return jobject({{"protocol", json::J::S(protocol)},
                        {"hops", hj},
                        {"candidate_id", json::J::S(candidate_id)},
                        {"candidate_hash", json::J::S(candidate_hash)},
                        {"verified", json::J::B(verified)}});
    }
};

// ---------------------------------------------------------------------------
// 8. Artifact envelope, stage results, options, report
// ---------------------------------------------------------------------------
struct Artifact {
    ArtifactKind kind = ArtifactKind::Model;
    std::string id, type, payload_json, producer;
    EntityId content_hash = 0;
    std::vector<std::pair<std::string, EntityId>> inputs;
    // `verified` is true ONLY for an artifact whose claim this layer re-derived
    // (see the recheck_* helpers). A validated model or computed facts are NOT
    // marked verified: validation is not a proof.
    bool verified = false;
    ModelArtifact model;
    FactArtifact facts;
    ProgramArtifact program;
    ProofArtifact proof;
    CandidateArtifact candidate;
    LoweringArtifact lower;
    json::J to_j() const {
        json::J ins = json::J::A();
        for (const auto &kv : inputs)
            ins.arr.push_back(jobject({{"name", json::J::S(kv.first)},
                                       {"hash", jid(kv.second)}}));
        return jobject({{"protocol", json::J::S(kExecutionProtocol)},
                        {"id", json::J::S(id)},
                        {"kind", json::J::S(artifact_kind_name(kind))},
                        {"type", json::J::S(type)},
                        {"content_hash", jid(content_hash)},
                        {"producer", json::J::S(producer)},
                        {"verified", json::J::B(verified)},
                        {"inputs", ins},
                        {"payload", jparse_or_string(payload_json)}});
    }
    std::string to_json() const { return jwrite(to_j()); }
    // Interchange with the a10 pipeline artifact (W06 owns the authorization
    // gate; a10::execute's verified/prefix gate must not be used for proofs).
    sem::Artifact to_pipeline_artifact() const {
        sem::Artifact a;
        a.id = id;
        a.type = type;
        a.payload_json = payload_json;
        a.hash = content_hash;
        a.verified = verified;
        return a;
    }
};
inline Artifact make_artifact(ArtifactKind kind, std::string id, std::string type,
                              std::string payload, std::string producer,
                              std::vector<std::pair<std::string, EntityId>> inputs = {}) {
    Artifact a;
    a.kind = kind;
    a.id = std::move(id);
    a.type = std::move(type);
    a.payload_json = std::move(payload);
    a.producer = std::move(producer);
    a.inputs = std::move(inputs);
    a.content_hash = stable_id(a.type + "|" + a.payload_json);
    return a;
}
struct StageResult {
    StageStatus status = StageStatus::Failed;
    std::vector<Artifact> artifacts;
    std::string detail;
    std::vector<std::string> diagnostics;
    std::string gate_detail;
};
inline StageResult refused(std::string detail, std::vector<std::string> diagnostics = {}) {
    StageResult r;
    r.status = StageStatus::Refused;
    r.detail = std::move(detail);
    r.diagnostics = std::move(diagnostics);
    return r;
}
inline StageResult failed_stage(std::string detail,
                                std::vector<std::string> diagnostics = {}) {
    StageResult r;
    r.status = StageStatus::Failed;
    r.detail = std::move(detail);
    r.diagnostics = std::move(diagnostics);
    return r;
}
struct ExecutorOptions {
    Budget budget;
    // Optional external SMT backend. Its outcomes are only admissible as a
    // discharge when the caller EXPLICITLY acknowledges the trust boundary.
    a06::SolverFn solver;
    bool solver_trusted = false;
    std::size_t evidence_width = 4;   // finite-domain width for evidence only
    std::size_t evidence_cases = 256; // hard cap on evidence cases
    std::string primary_model;        // e.g. "forge" for a contract-only project
    ProgramArtifact seed_program;     // used by the rewrite stage
    bool have_seed_program = false;
    bool require_verified_transformations = true;
};
struct StageReport {
    std::string id, facet;
    StageStatus status = StageStatus::Failed;
    std::vector<std::string> needs, produces;
    std::string gate_prefix, gate_detail;
    std::string detail;
    std::vector<std::string> diagnostics;
    std::vector<std::string> artifact_ids;
    json::J to_j() const {
        return jobject({{"id", json::J::S(id)},
                        {"facet", json::J::S(facet)},
                        {"status", json::J::S(stage_status_name(status))},
                        {"needs", jstr_array(needs)},
                        {"produces", jstr_array(produces)},
                        {"gate_prefix", json::J::S(gate_prefix)},
                        {"gate_detail", json::J::S(gate_detail)},
                        {"detail", json::J::S(detail)},
                        {"diagnostics", jstr_array(diagnostics)},
                        {"artifacts", jstr_array(artifact_ids)}});
    }
};
struct ExecutionReport {
    bool ok = false;
    std::string protocol = kExecutionProtocol;
    std::string project, root, schedule_source;
    std::vector<StageReport> stages;
    std::map<std::string, Artifact> artifacts;
    std::vector<std::string> diagnostics;
    std::string to_json() const {
        json::J sj = json::J::A();
        for (const auto &s : stages) sj.arr.push_back(s.to_j());
        json::J aj = json::J::A();
        for (const auto &kv : artifacts) aj.arr.push_back(kv.second.to_j());
        return jwrite(jobject({{"protocol", json::J::S(protocol)},
                               {"ok", json::J::B(ok)},
                               {"project", json::J::S(project)},
                               {"root", json::J::S(root)},
                               {"schedule_source", json::J::S(schedule_source)},
                               {"stages", sj},
                               {"artifacts", aj},
                               {"diagnostics", jstr_array(diagnostics)}}));
    }
};

// ---------------------------------------------------------------------------
// 9. Programs derived from the model's authoritative semantics
// ---------------------------------------------------------------------------
inline SemExpr substitute_vars(const SemExpr &e, const std::map<std::string, SemExpr> &b) {
    if (e.op == Op::Var) {
        auto it = b.find(e.name);
        if (it != b.end()) return it->second;
        return e;
    }
    SemExpr out = e;
    out.args.clear();
    out.args.reserve(e.args.size());
    for (const auto &a : e.args) out.args.push_back(substitute_vars(a, b));
    return out;
}
// Instantiate the DECLARED semantics of `op` with typed operand bindings. The
// result is a real program: it is the operations's authoritative SemExpr, with
// the declared operands substituted. Nothing is invented here.
inline bool program_from_semantics(const SemanticModel &model, const std::string &op,
                                   const std::map<std::string, SemExpr> &bindings,
                                   ProgramArtifact &out, std::string &why) {
    const OperationDecl *decl = model.find(op);
    if (!decl) { why = "model \"" + model.name() + "\" has no operation \"" + op + "\""; return false; }
    if (decl->semantics.op == Op::Undef && decl->semantics.args.empty()) {
        why = "operation \"" + op + "\" declares no semantics to instantiate";
        return false;
    }
    for (const auto &operand : decl->operands) {
        auto it = bindings.find(operand.name);
        if (it == bindings.end()) {
            why = "missing binding for operand \"" + operand.name + "\" of \"" + op + "\"";
            return false;
        }
        if (it->second.width != operand.type.width) {
            why = "binding \"" + operand.name + "\" has width " +
                  std::to_string(it->second.width) + " but the declaration requires " +
                  std::to_string(operand.type.width);
            return false;
        }
    }
    out = ProgramArtifact{};
    out.expr = substitute_vars(decl->semantics, bindings);
    out.seed = out.expr;
    out.width = out.expr.width;
    out.variables = free_variables(out.expr);
    out.origin = "model:" + model.name() + "/op:" + op;
    return true;
}

// ---------------------------------------------------------------------------
// 10. Independent re-derivation of discharge bases
// ---------------------------------------------------------------------------
// The engine's verdict is an input, not the authority: reflexivity is decided
// from the terms, canonical equality is recomputed with a06::canonical_form,
// and a solver discharge is admitted only when a solver actually ran.
inline ProofBasis classify_equivalence(const SemExpr &lhs, const SemExpr &rhs,
                                       Verdict engine_verdict, bool solver_available,
                                       std::string *why) {
    auto say = [&](const std::string &s) { if (why) *why = s; };
    std::string sa, sb;
    try { sa = expr_to_sexp(lhs); sb = expr_to_sexp(rhs); }
    catch (const std::exception &ex) { say(std::string("term serialization failed: ") + ex.what());
        return ProofBasis::Unsupported; }
    if (sa == sb) {
        say("terms are structurally identical (reflexivity)");
        return ProofBasis::Reflexivity;
    }
    const SemExpr ca = a06::canonical_form(lhs);
    const SemExpr cb = a06::canonical_form(rhs);
    if (expr_to_sexp(ca) == expr_to_sexp(cb)) {
        say("sound canonical forms are equal (documented sound rules only)");
        return ProofBasis::SoundCanonicalization;
    }
    if (is_proof_grade(engine_verdict) && solver_available) {
        say("external solver discharge (trust acknowledged by the caller); the "
            "canonical forms differ, so the proof is the backend's");
        return ProofBasis::SolverUnsat;
    }
    if (engine_verdict == Verdict::Disproved) {
        say("engine reported a refutation (a counterexample is a sound disproof, not a proof)");
        return ProofBasis::Refutation;
    }
    say(is_proof_grade(engine_verdict)
            ? "engine reported a proof-grade verdict but no independent basis could "
              "be re-derived and no trusted solver ran: REFUSED"
            : "undischarged: canonical forms differ and no trusted solver is bound");
    return ProofBasis::Unknown;
}
inline bool recheck_rewrite_step(const RewriteStep &s, const Budget &budget,
                                 ProofBasis *basis, std::string *why) {
    if (!a05::check_certificate(s.certificate, s.before, s.after, budget)) {
        if (why) *why = "a05::check_certificate re-derivation FAILED";
        return false;
    }
    std::string sa, sb;
    try { sa = expr_to_sexp(s.before); sb = expr_to_sexp(s.after); }
    catch (...) { if (why) *why = "term serialization failed"; return false; }
    if (sa == sb) { if (basis) *basis = ProofBasis::Reflexivity; return true; }
    if (a05::canonical_sexp(s.before, budget) != a05::canonical_sexp(s.after, budget)) {
        if (why) *why = "rewrite step is not a canonical-form identity";
        return false;
    }
    if (basis) *basis = ProofBasis::SoundCanonicalization;
    return true;
}
inline EntityId analysis_source_hash(const ModelEntry &m) {
    return stable_id(std::string("analysis|") + m.name + "|" +
                     std::to_string(m.canonical_hash));
}
// Re-derive a `certificate:analysis` (GroundEvaluation) claim purely from its
// payload and the model. Used by the rewrite gate; never by a hash alone.
inline bool recheck_facts_artifact(const Artifact &a, const ModelCatalog &models,
                                   ProofBasis *basis, std::string *why) {
    FactArtifact f;
    try { f = FactArtifact::from_j(json::parse(a.payload_json)); }
    catch (const std::exception &ex) { if (why) *why = std::string("malformed facts payload: ") + ex.what(); return false; }
    const ModelEntry *m = models.find(f.model);
    if (!m) { if (why) *why = "facts reference an unknown model \"" + f.model + "\""; return false; }
    if (f.ground.empty()) { if (why) *why = "no ground pairs to re-check"; return false; }
    for (const auto &p : f.ground) {
        const OperationDecl *decl = m->model.find(p.op);
        if (!decl) { if (why) *why = "ground pair on unknown op \"" + p.op + "\""; return false; }
        std::map<std::string, Value> env;
        std::map<std::string, Value> in;
        for (const auto &i : p.inputs) {
            env[std::get<0>(i)] = Value{std::get<1>(i), std::get<2>(i)};
            in[std::get<0>(i)] = Value{std::get<1>(i), std::get<2>(i)};
        }
        const a04::AnalysisResult re =
            a04::analyze(m->model, p.op, in, a04::LatticeKind::Constant, Budget{});
        const std::string result_name = decl->results.empty() ? "r" : decl->results.front().name;
        auto it = re.facts.find(result_name);
        if (re.status != AnalysisStatus::Complete || it == re.facts.end() ||
            it->second != p.constant_fact) {
            if (why) *why = "re-analysis of \"" + p.op + "\" did not reproduce the recorded fact";
            return false;
        }
        MachineState st;
        const EvalResult ev = eval(decl->semantics, env, st, &m->model);
        if (ev.defined != p.eval_defined ||
            (ev.defined && (ev.value.bits != p.eval_bits || ev.value.width != p.eval_width))) {
            if (why) *why = "normative evaluation of \"" + p.op + "\" did not reproduce the recorded value";
            return false;
        }
    }
    if (!f.certificate.independently_checkable() || !f.certificate.is_proof()) {
        if (why) *why = "ground certificate is not integrity-consistent/proof-grade";
        return false;
    }
    if (f.certificate.source_hash != analysis_source_hash(*m) ||
        f.certificate.target_hash != ground_signature(f.ground)) {
        if (why) *why = "ground certificate is not bound to this model/fact signature";
        return false;
    }
    if (basis) *basis = ProofBasis::GroundEvaluation;
    return true;
}

// ---------------------------------------------------------------------------
// 11. Solver binding: explicit trust, never implicit
// ---------------------------------------------------------------------------
struct SolverBinding {
    a06::SolverFn fn;
    bool active = false;
    std::string note;
};
inline SolverBinding bind_solver(const ExecutorOptions &opt) {
    SolverBinding b;
    if (!opt.solver) {
        b.note = "no external solver bound (honest Unknown unless a sound fast path applies)";
        return b;
    }
    if (!opt.solver_trusted) {
        b.note = "solver supplied but NOT acknowledged as trusted; its outcomes are "
                 "discarded. a06::solver_token maps Verdict::Certified with a non-token "
                 "reason to `unsat`, so an unvetted hook could fabricate a proof.";
        b.fn = [](const std::string &) -> a06::SolverOutcome {
            return {Verdict::Unknown, "untrusted-backend-outcome-discarded"};
        };
        return b;
    }
    b.fn = opt.solver;
    b.active = true;
    b.note = "trusted external backend (external trust explicitly acknowledged by the caller)";
    return b;
}

// ---------------------------------------------------------------------------
// 12. Stage executors
// ---------------------------------------------------------------------------
inline StageResult run_ingest(const Discovery &d, const ModelCatalog &models,
                              const ExecutorOptions &opt,
                              const std::string &stage_id = "ingest",
                              const std::string &artifact_id = "model") {
    StageResult r;
    for (const auto &i : d.issues)
        if (i.severity == "error") r.diagnostics.push_back(i.where + ": " + i.message);
    if (!d.ok) {
        r.status = StageStatus::Refused;
        r.detail = "project discovery failed; ingest refused";
        return r;
    }
    ModelArtifact ma;
    ma.primary = models.primary_for(d.project, opt.primary_model);
    auto add_ref = [&](const ModelEntry &e) {
        ModelArtifact::Ref ref;
        ref.name = e.name;
        ref.source_path = e.source_path;
        ref.version = e.model.version().to_string();
        ref.canonical_hash = std::to_string(e.canonical_hash);
        ref.operation_count = e.operation_count;
        ref.validation_ok = e.validation_ok;
        ref.validation_issues = e.validation_issues;
        ma.models.push_back(std::move(ref));
    };
    for (const auto &name : models.names_for_project(d.project.root))
        if (const ModelEntry *e = models.find(name)) add_ref(*e);
    if (ma.primary.empty()) {
        r.status = StageStatus::Refused;
        r.detail = "no canonical semantic model resolves to this project; set "
                   "ExecutorOptions::primary_model or add a *.sem.json declaration";
        for (const auto &msg : models.diagnostics) r.diagnostics.push_back(msg);
        return r;
    }
    const ModelEntry *primary = models.find(ma.primary);
    if (!primary) { r.status = StageStatus::Refused; r.detail = "primary model disappeared"; return r; }
    bool listed = false;
    for (const auto &ref : ma.models) if (ref.name == ma.primary) listed = true;
    if (!listed) add_ref(*primary);
    const std::string payload = jwrite(ma.to_j());
    Artifact a = make_artifact(ArtifactKind::Model, artifact_id, "model/json", payload, stage_id);
    // A validated model is NOT verified: validation is structural, not a proof.
    a.verified = false;
    a.model = ma;
    r.artifacts.push_back(std::move(a));
    r.status = StageStatus::Ok;
    r.detail = "ingested " + std::to_string(ma.models.size()) + " declaration(s) via " +
               primary->ingest_engine + "; primary=\"" + ma.primary + "\", " +
               std::to_string(primary->operation_count) + " operations, validation " +
               (primary->validation_ok ? "ok" : "FAILED");
    if (!primary->validation_ok) {
        r.status = StageStatus::Failed;
        r.detail += " (structural validation failed)";
        for (const auto &msg : primary->validation_issues) r.diagnostics.push_back(msg);
    }
    for (const auto &msg : models.diagnostics) r.diagnostics.push_back(msg);
    return r;
}

inline StageResult run_validate(const Discovery &d, const Artifact &model_artifact,
                                const ModelCatalog &models,
                                const std::string &stage_id = "validate",
                                const std::string &artifact_id = "validation") {
    StageResult r;
    ModelArtifact ma;
    try { ma = ModelArtifact::from_j(json::parse(model_artifact.payload_json)); }
    catch (const std::exception &ex) {
        r.status = StageStatus::Refused;
        r.detail = std::string("malformed model artifact: ") + ex.what();
        return r;
    }
    (void)d;
    json::J arr = json::J::A();
    bool all_ok = true;
    for (const auto &ref : ma.models) {
        const ModelEntry *e = models.find(ref.name);
        if (!e) {
            all_ok = false;
            r.diagnostics.push_back("validated model \"" + ref.name + "\" is not in the catalog");
            arr.arr.push_back(jobject({{"name", json::J::S(ref.name)},
                                       {"validation_ok", json::J::B(false)},
                                       {"issues", jstr_array({"model not found in catalog"})}}));
            continue;
        }
        // Re-run the real validator; never trust the recorded flag.
        const ValidationReport rep = a01::validate_strict(e->model);
        std::vector<std::string> issues;
        for (const auto &i : rep.issues)
            issues.push_back(std::string(i.fatal ? "[error] " : "[warn] ") + i.where + ": " + i.message);
        all_ok = all_ok && rep.ok();
        arr.arr.push_back(jobject({{"name", json::J::S(ref.name)},
                                   {"validation_ok", json::J::B(rep.ok())},
                                   {"issues", jstr_array(issues)}}));
    }
    const json::J payload = jobject({{"protocol", json::J::S("dynamo.validation/v1")},
                                     {"models", arr},
                                     {"ok", json::J::B(all_ok)}});
    Artifact a = make_artifact(ArtifactKind::Model, artifact_id, "validation/json",
                               jwrite(payload), stage_id);
    a.verified = false;
    a.inputs.emplace_back(model_artifact.id, model_artifact.content_hash);
    r.artifacts.push_back(std::move(a));
    r.status = all_ok ? StageStatus::Ok : StageStatus::Failed;
    r.detail = all_ok ? "a01::validate_strict accepted every model in the artifact"
                      : "a01::validate_strict rejected at least one model";
    return r;
}

inline StageResult run_analysis(const Discovery &d, const Artifact &model_artifact,
                                const ModelCatalog &models, const AnalysisContract &contract,
                                const ExecutorOptions &opt,
                                const std::string &stage_id = "analysis",
                                const std::string &facts_id = "facts",
                                const std::string &certificate_id = "certificate:analysis") {
    StageResult r;
    if (!contract.ok) {
        r.status = StageStatus::Refused;
        r.detail = "analysis contract unusable: " + contract.error;
        return r;
    }
    ModelArtifact ma;
    try { ma = ModelArtifact::from_j(json::parse(model_artifact.payload_json)); }
    catch (const std::exception &ex) {
        r.status = StageStatus::Refused;
        r.detail = std::string("malformed model artifact: ") + ex.what();
        return r;
    }
    const ModelEntry *m = models.find(ma.primary);
    if (!m) { r.status = StageStatus::Refused; r.detail = "primary model not in catalog"; return r; }
    (void)d;

    FactArtifact fa;
    fa.model = m->name;
    fa.model_hash = std::to_string(m->canonical_hash);
    fa.domain = contract.domain;
    fa.direction = contract.direction;
    fa.solver = contract.solver;

    auto lattice_of = [](const std::string &name, a04::LatticeKind &out) {
        if (name == "Constant") { out = a04::LatticeKind::Constant; return true; }
        if (name == "Interval") { out = a04::LatticeKind::Interval; return true; }
        if (name == "KnownBits") { out = a04::LatticeKind::KnownBits; return true; }
        return false;
    };
    for (const auto &lname : contract.lattices) {
        a04::LatticeKind k = a04::LatticeKind::Constant;
        if (!lattice_of(lname, k)) {
            r.status = StageStatus::Refused;
            r.detail = "analysis lattice \"" + lname + "\" is not implemented by a04; refusing";
            return r;
        }
    }

    bool complete = true;
    for (const auto &t : contract.transfers) {
        const std::string &op_name = t.first;
        const OperationDecl *decl = m->model.find(op_name);
        if (!decl) {
            complete = false;
            r.diagnostics.push_back("analysis contract names operation \"" + op_name +
                                    "\" which the model does not declare");
            continue;
        }
        std::map<std::string, Value> inputs;
        OpFacts of;
        of.op = op_name;
        for (std::size_t i = 0; i < decl->operands.size(); ++i) {
            const unsigned w = decl->operands[i].type.width ? decl->operands[i].type.width : 32;
            inputs[decl->operands[i].name] =
                Value{(static_cast<std::uint64_t>(i) + 1) & mask_of(w), w};
        }
        for (const auto &lname : contract.lattices) {
            a04::LatticeKind k = a04::LatticeKind::Constant;
            if (!lattice_of(lname, k)) continue; // already refused above
            const a04::AnalysisResult an = a04::analyze(m->model, op_name, inputs, k, opt.budget);
            LatticeFacts lf;
            lf.lattice = lname;
            switch (an.status) {
            case AnalysisStatus::Complete: lf.status = "complete"; break;
            case AnalysisStatus::Partial: lf.status = "partial"; break;
            case AnalysisStatus::Unknown: lf.status = "unknown"; break;
            case AnalysisStatus::Error: lf.status = "error"; break;
            }
            lf.iterations = an.iterations;
            lf.facts.assign(an.facts.begin(), an.facts.end());
            of.lattices.push_back(std::move(lf));
        }
        fa.ops.push_back(std::move(of));

        // Ground agreement: the Constant fact must equal the normative value.
        GroundPair gp;
        gp.op = op_name;
        for (const auto &kv : inputs)
            gp.inputs.emplace_back(kv.first, kv.second.bits, kv.second.width);
        const a04::AnalysisResult an =
            a04::analyze(m->model, op_name, inputs, a04::LatticeKind::Constant, opt.budget);
        const std::string result_name = decl->results.empty() ? "r" : decl->results.front().name;
        auto it = an.facts.find(result_name);
        gp.constant_fact = (it == an.facts.end()) ? "" : it->second;
        MachineState st;
        st.max_steps = opt.budget.max_steps;
        const EvalResult ev = eval(decl->semantics, inputs, st, &m->model);
        gp.eval_defined = ev.defined;
        gp.eval_trapped = st.trapped;
        gp.eval_bits = ev.value.bits;
        gp.eval_width = ev.value.width;
        gp.agrees = an.status == AnalysisStatus::Complete && ev.defined && !st.trapped &&
                    gp.constant_fact == std::to_string(ev.value.bits & mask_of(ev.value.width));
        if (!gp.agrees) complete = false;
        fa.ground.push_back(std::move(gp));
    }
    fa.ground_agreement = complete && !fa.ground.empty();

    Certificate cert;
    cert.kind = "analysis";
    cert.subject = "ground-agreement:" + m->name;
    cert.source_hash = analysis_source_hash(*m);
    cert.target_hash = ground_signature(fa.ground);
    cert.verdict = fa.ground_agreement ? Verdict::Certified : Verdict::Unknown;
    cert.solver = "normative-evaluation+transfer-agreement";
    cert.rules = {"ground-eval", "transfer-agreement", "normative-evaluator"};
    if (fa.ground_agreement)
        cert.evidence = Certificate::compute_evidence(cert.source_hash, cert.target_hash,
                                                      cert.verdict, cert.subject, cert.rules);
    fa.certificate = cert;

    // Re-derive the ground claim from the serialized payload BEFORE publishing
    // the certificate: only a passing re-check can set verified.
    Artifact probe = make_artifact(ArtifactKind::Certificate, certificate_id, "certificate",
                                   jwrite(fa.to_j()), stage_id);
    ProofBasis gate_basis = ProofBasis::None;
    std::string gate_why;
    const bool gate_ok = fa.ground_agreement &&
                         recheck_facts_artifact(probe, models, &gate_basis, &gate_why);
    fa.certificate_checked = gate_ok;
    if (!gate_ok && !gate_why.empty()) r.diagnostics.push_back("ground re-check: " + gate_why);

    Artifact facts_a = make_artifact(ArtifactKind::Facts, facts_id, "facts/json",
                                     jwrite(fa.to_j()), stage_id);
    facts_a.facts = fa;
    facts_a.verified = false; // facts are a computation, not a proof
    facts_a.inputs.emplace_back(model_artifact.id, model_artifact.content_hash);

    Artifact cert_a = make_artifact(ArtifactKind::Certificate, certificate_id, "certificate",
                                    facts_a.payload_json, stage_id);
    cert_a.facts = fa;
    cert_a.inputs = facts_a.inputs;
    cert_a.verified = gate_ok;

    r.artifacts.push_back(std::move(facts_a));
    r.artifacts.push_back(std::move(cert_a));
    r.status = complete ? StageStatus::Ok : StageStatus::Failed;
    r.detail = complete
        ? "a04 produced constant/interval/known-bits facts for " +
              std::to_string(fa.ground.size()) + " declared transfer op(s); the "
              "Constant facts agree with the normative evaluator (GROUND claim only)"
        : "analysis did not agree with the normative evaluator for every declared op; "
          "no ground certificate was issued (fail-closed)";
    return r;
}

inline StageResult run_rewrite(const Discovery &d, const Artifact &model_artifact,
                               const Artifact &facts_artifact, const Artifact *gate_artifact,
                               const ModelCatalog &models, const RewriteContract &contract,
                               const ProgramArtifact &seed, const ExecutorOptions &opt,
                               const std::string &stage_id = "rewrite",
                               const std::string &artifact_id = "program") {
    StageResult r;
    (void)d;
    if (!contract.ok) {
        r.status = StageStatus::Refused;
        r.detail = "rewrite contract unusable: " + contract.error;
        return r;
    }
    ModelArtifact ma;
    FactArtifact fa;
    try {
        ma = ModelArtifact::from_j(json::parse(model_artifact.payload_json));
        fa = FactArtifact::from_j(json::parse(facts_artifact.payload_json));
    } catch (const std::exception &ex) {
        r.status = StageStatus::Refused;
        r.detail = std::string("malformed input artifact: ") + ex.what();
        return r;
    }
    const ModelEntry *m = models.find(ma.primary);
    if (!m) { r.status = StageStatus::Refused; r.detail = "primary model not in catalog"; return r; }
    if (fa.model != m->name || !fa.ground_agreement) {
        r.status = StageStatus::Refused;
        r.detail = "analysis artifact is not a ground-agreement certificate for \"" +
                   m->name + "\"; refusing an ungated transformation";
        return r;
    }
    if (gate_artifact) {
        ProofBasis gb = ProofBasis::None;
        std::string why;
        if (!gate_artifact->verified || !recheck_facts_artifact(*gate_artifact, models, &gb, &why)) {
            r.status = StageStatus::Refused;
            r.detail = "gate artifact \"" + gate_artifact->id +
                       "\" failed independent re-check: " + why;
            return r;
        }
        r.gate_detail = "gate \"" + gate_artifact->id +
                        "\" re-derived as ground-evaluation evidence";
    } else {
        r.gate_detail = "no certificate gate declared by the schedule";
    }
    if (!opt.have_seed_program) {
        r.status = StageStatus::Refused;
        r.detail = "no seed program: a rewrite stage needs a typed program artifact "
                   "(ExecutorOptions::seed_program or a dynamo.program/v1 document)";
        return r;
    }

    // Build the real a05 rules from the typed contract.
    std::vector<a05::RewriteRule> rules;
    for (const auto &spec : contract.rules) {
        a05::RewriteRule rule;
        rule.name = spec.name;
        rule.guard = spec.guard;
        rule.preserve = spec.preserve;
        std::string perr;
        if (!parse_contract_expr(spec.pattern, rule.pattern, perr) ||
            !parse_contract_expr(spec.replacement, rule.replacement, perr)) {
            r.diagnostics.push_back("rule \"" + spec.name + "\" failed to parse: " + perr);
            continue;
        }
        rules.push_back(std::move(rule));
    }
    if (rules.empty()) {
        r.status = StageStatus::Refused;
        r.detail = "rewrite contract declares no parseable rule";
        return r;
    }

    ProgramArtifact prog;
    prog.protocol = kProgramArtifactProtocol;
    prog.seed = seed.expr;
    prog.expr = seed.expr;
    prog.width = seed.width;
    prog.variables = seed.variables;
    prog.origin = seed.origin;
    prog.rules_source = contract.source_path;

    SemExpr current = seed.expr;
    std::size_t passes = 0;
    bool changed = true;
    while (changed && passes++ < opt.budget.max_depth && prog.steps.size() < opt.budget.max_steps) {
        changed = false;
        for (const auto &rule : rules) {
            if (prog.steps.size() >= opt.budget.max_steps) break;
            const a05::RewriteOutcome out = a05::apply(m->model, current, rule, opt.budget);
            if (out.status != RewriteStatus::Applied) {
                r.diagnostics.push_back("rule \"" + rule.name + "\" not applied: " + out.reason);
                continue;
            }
            RewriteStep step;
            step.rule = rule.name;
            step.before = out.before;
            step.after = out.after;
            step.engine_verdict = out.certificate.verdict;
            step.certificate = out.certificate;
            ProofBasis basis = ProofBasis::None;
            std::string why;
            step.rechecked = recheck_rewrite_step(step, opt.budget, &basis, &why);
            step.basis = step.rechecked ? basis : ProofBasis::Unknown;
            step.detail = step.rechecked
                              ? std::string("a05::check_certificate re-derived the equivalence (") +
                                    basis_name(basis) + ")"
                              : "REJECTED: " + why;
            if (!step.rechecked) {
                r.status = StageStatus::Failed;
                r.detail = "rewrite \"" + rule.name +
                           "\" was applied but failed independent re-check: " + why;
                return r;
            }
            prog.steps.push_back(step);
            current = out.after;
            changed = true;
        }
    }
    prog.expr = current;
    prog.transformed = !prog.steps.empty();
    prog.variables = free_variables(prog.expr);

    Artifact a = make_artifact(ArtifactKind::Program, artifact_id, "program/json",
                               jwrite(prog.to_j()), stage_id);
    a.program = prog;
    a.verified = prog.transformed;
    for (const auto &s : prog.steps) a.verified = a.verified && s.rechecked;
    a.inputs.emplace_back(model_artifact.id, model_artifact.content_hash);
    a.inputs.emplace_back(facts_artifact.id, facts_artifact.content_hash);
    if (gate_artifact) a.inputs.emplace_back(gate_artifact->id, gate_artifact->content_hash);
    r.artifacts.push_back(std::move(a));
    r.status = StageStatus::Ok;
    if (!prog.transformed) {
        r.detail = "no declared rule matched the seed program; the program is unchanged "
                   "and nothing was proved";
    } else {
        r.detail = "applied " + std::to_string(prog.steps.size()) +
                   " proof-gated rewrite step(s); every step re-derived by "
                   "a05::check_certificate; program " +
                   expr_to_sexp(prog.seed) + " -> " + expr_to_sexp(prog.expr);
    }
    return r;
}

inline StageResult run_proof(const Discovery &d, const Artifact &model_artifact,
                             const Artifact &program_artifact, const ModelCatalog &models,
                             const ObligationContract &obligation, const ExecutorOptions &opt,
                             const std::string &stage_id = "proof",
                             const std::string &artifact_id = "certificate") {
    StageResult r;
    (void)d;
    if (!obligation.ok) {
        r.status = StageStatus::Refused;
        r.detail = "obligation contract unusable: " + obligation.error;
        return r;
    }
    ModelArtifact ma;
    ProgramArtifact prog;
    try {
        ma = ModelArtifact::from_j(json::parse(model_artifact.payload_json));
        prog = ProgramArtifact::from_j(json::parse(program_artifact.payload_json));
    } catch (const std::exception &ex) {
        r.status = StageStatus::Refused;
        r.detail = std::string("malformed input artifact: ") + ex.what();
        return r;
    }
    const ModelEntry *m = models.find(ma.primary);
    if (!m) { r.status = StageStatus::Refused; r.detail = "primary model not in catalog"; return r; }
    if (prog.steps.empty()) {
        r.status = StageStatus::Refused;
        r.detail = "the program artifact records no rewrite step; there is no executed "
                   "transformation to discharge (an identity is not a proof of anything)";
        return r;
    }
    const SolverBinding solver = bind_solver(opt);

    ProofArtifact proof;
    proof.obligation_id = obligation.id;
    proof.kind = obligation.kind;
    proof.declared_logic = obligation.logic;
    proof.declared_expect = obligation.expect;
    proof.declared_smt_hash = obligation.smt.empty()
                                  ? ""
                                  : std::to_string(stable_id(obligation.smt));
    proof.model = m->name;
    proof.program_origin = prog.origin;
    proof.lhs = prog.seed;
    proof.rhs = prog.expr;
    proof.solver_used = solver.active;
    proof.solver_note = solver.note;

    bool all_grade = true;
    bool any_solver = false;
    bool any_refuted = false;
    std::vector<std::string> rules_seen;
    for (const auto &step : prog.steps) {
        DischargeStep ds;
        ds.rule = step.rule;
        ds.obligation = obligation.id + "#" + step.rule;
        ds.lhs = step.before;
        ds.rhs = step.after;
        a06::Obligation o;
        o.name = ds.obligation;
        o.lhs = ds.lhs;
        o.rhs = ds.rhs;
        o.expect = "unsat"; // negated-goal validity; enforced by the contract parse
        a06::DischargeConfig cfg;
        cfg.solver = solver.fn;
        cfg.budget = opt.budget;
        const a06::ProofOutcome out = a06::prove_equivalence_ext(ds.lhs, ds.rhs, cfg);
        ds.engine_verdict = out.verdict;
        ds.engine_solver = out.certificate.solver;
        ds.certificate = out.certificate;
        std::string why;
        ds.basis = classify_equivalence(ds.lhs, ds.rhs, out.verdict, solver.active, &why);
        ds.independent = basis_proof_grade(ds.basis) &&
                         out.certificate.independently_checkable();
        ds.detail = std::string("a06 verdict ") + std::string(to_string(out.verdict)) +
                    "; independent basis: " + basis_name(ds.basis) + " (" + why + ")";
        if (!ds.independent) {
            all_grade = false;
            r.diagnostics.push_back("step \"" + step.rule + "\" not discharged: " + why);
        }
        if (ds.basis == ProofBasis::SolverUnsat) any_solver = true;
        if (ds.basis == ProofBasis::Refutation) any_refuted = true;
        for (const auto &rule : out.certificate.rules) rules_seen.push_back(rule);
        proof.steps.push_back(std::move(ds));
    }
    proof.verdict = all_grade ? Verdict::Certified
                              : (any_refuted ? Verdict::Disproved : Verdict::Unknown);
    proof.basis = all_grade ? (any_solver ? ProofBasis::SolverUnsat
                                          : ProofBasis::SoundCanonicalization)
                            : (any_refuted ? ProofBasis::Refutation : ProofBasis::Unknown);
    proof.proof_scope = all_grade ? "universal" : "none";

    // Finite-domain evidence over the composed program: recorded, never a proof.
    proof.evidence = bounded_differential(prog.seed, prog.expr, free_variables(prog.seed),
                                          static_cast<unsigned>(opt.evidence_width),
                                          opt.evidence_cases, opt.budget);

    Certificate composed;
    composed.kind = "equivalence";
    composed.subject = "composed:" + obligation.id;
    composed.source_hash = stable_id(expr_to_sexp(prog.seed));
    composed.target_hash = stable_id(expr_to_sexp(prog.expr));
    composed.verdict = all_grade ? Verdict::Certified : Verdict::Unknown;
    composed.solver = "transitive-composition";
    composed.rules = rules_seen;
    composed.rules.push_back("transitivity");
    composed.rules.push_back("per-step-recheck");
    std::sort(composed.rules.begin(), composed.rules.end());
    composed.rules.erase(std::unique(composed.rules.begin(), composed.rules.end()),
                         composed.rules.end());
    if (all_grade)
        composed.evidence = Certificate::compute_evidence(composed.source_hash,
                                                          composed.target_hash,
                                                          composed.verdict,
                                                          composed.subject, composed.rules);
    proof.certificate = composed;
    proof.certificate_checked = all_grade && composed.independently_checkable();

    proof.detail =
        std::string("a06::prove_equivalence_ext discharged ") +
        std::to_string(proof.steps.size()) + " rewrite step(s); composition by " +
        "transitivity (the composed certificate is a metadata envelope: the authority " +
        "is each step's independent re-derivation). Solver: " + solver.note + ". " +
        "Finite-domain evidence: " + std::to_string(proof.evidence.cases_checked) +
        " case(s), " + std::to_string(proof.evidence.mismatches) + " mismatch(es), " +
        (proof.evidence.exhaustive ? "exhaustive over the declared evidence domain"
                                   : "sampled over the declared evidence domain") +
        " -- EVIDENCE ONLY, never the proof.";

    Artifact a = make_artifact(ArtifactKind::Certificate, artifact_id, "certificate",
                               jwrite(proof.to_j()), stage_id);
    a.proof = proof;
    a.verified = proof.proof_grade() && proof.certificate_checked;
    a.inputs.emplace_back(model_artifact.id, model_artifact.content_hash);
    a.inputs.emplace_back(program_artifact.id, program_artifact.content_hash);
    r.artifacts.push_back(std::move(a));
    r.status = StageStatus::Ok;
    r.detail = proof.proof_grade()
                   ? "obligation \"" + obligation.id + "\" discharged (" +
                         std::string(basis_name(proof.basis)) + ", universal scope)"
                   : "obligation \"" + obligation.id + "\" NOT discharged (" +
                         std::string(basis_name(proof.basis)) +
                         "); no proof-grade verdict is claimed";
    return r;
}

inline bool synthesis_op_from_name(const std::string &name, Op &out) {
    static const std::pair<const char *, Op> table[] = {
        {"add", Op::Add}, {"sub", Op::Sub}, {"mul", Op::Mul}, {"and", Op::And},
        {"or", Op::Or}, {"xor", Op::Xor}, {"shl", Op::Shl}, {"lshr", Op::LShr},
        {"ashr", Op::AShr}, {"neg", Op::Neg}, {"not", Op::Not}, {"select", Op::Select},
        {"udiv", Op::UDiv}, {"urem", Op::URem}, {"sdiv", Op::SDiv}, {"srem", Op::SRem},
    };
    for (const auto &p : table)
        if (name == p.first) { out = p.second; return true; }
    return false;
}
inline void collect_constants(const SemExpr &e, std::set<long long> &out) {
    if (e.op == Op::Const) out.insert(e.imm);
    for (const auto &a : e.args) collect_constants(a, out);
}
inline StageResult run_synthesis(const Discovery &d, const Artifact &model_artifact,
                                 const Artifact &program_artifact,
                                 const Artifact *proof_artifact, const ModelCatalog &models,
                                 const SynthesisContract &contract, const ExecutorOptions &opt,
                                 const std::string &stage_id = "synthesis",
                                 const std::string &artifact_id = "candidate") {
    StageResult r;
    (void)d;
    if (!contract.ok) {
        r.status = StageStatus::Refused;
        r.detail = "synthesis contract unusable: " + contract.error;
        return r;
    }
    ModelArtifact ma;
    ProgramArtifact prog;
    try {
        ma = ModelArtifact::from_j(json::parse(model_artifact.payload_json));
        prog = ProgramArtifact::from_j(json::parse(program_artifact.payload_json));
    } catch (const std::exception &ex) {
        r.status = StageStatus::Refused;
        r.detail = std::string("malformed input artifact: ") + ex.what();
        return r;
    }
    const ModelEntry *m = models.find(ma.primary);
    if (!m) { r.status = StageStatus::Refused; r.detail = "primary model not in catalog"; return r; }
    if (proof_artifact && !proof_artifact->verified) {
        r.status = StageStatus::Refused;
        r.detail = "the schedule requires a proof-grade certificate before synthesis, but "
                   "artifact \"" + proof_artifact->id + "\" is not verified";
        return r;
    }
    SemExpr target;
    {
        std::string perr;
        if (!parse_contract_expr(contract.source, target, perr)) {
            r.status = StageStatus::Refused;
            r.detail = "synthesis source expression did not parse: " + perr;
            return r;
        }
    }
    std::vector<Op> grammar;
    for (const auto &name : contract.instructions) {
        Op op;
        if (!synthesis_op_from_name(name, op)) {
            r.status = StageStatus::Refused;
            r.detail = "synthesis grammar instruction \"" + name +
                       "\" has no canonical Op mapping; refusing rather than silently "
                       "dropping a grammar production";
            return r;
        }
        grammar.push_back(op);
    }
    a07::SynthRequest req;
    req.target = target;
    req.grammar = grammar;
    std::set<long long> consts;
    collect_constants(target, consts);
    consts.insert(0);
    consts.insert(1);
    req.immediates.assign(consts.begin(), consts.end());
    req.width = contract.width;
    req.budget = opt.budget;
    req.budget.max_candidates = std::max<std::size_t>(
        1, std::min(opt.budget.max_candidates, contract.max_candidates));
    req.budget.max_depth = std::max<std::size_t>(1, contract.max_instructions);

    const SolverBinding solver = bind_solver(opt);
    std::size_t candidate_checks = 0;
    std::size_t candidate_proofs = 0;
    std::string last_basis = "none";
    std::string last_why;
    a07::SynthVerifier verifier =
        [&](const SemExpr &candidate, const SemExpr &tgt) -> Verdict {
        ++candidate_checks;
        if (!evidence_safe(candidate) || !evidence_safe(tgt)) return Verdict::Unknown;
        a06::DischargeConfig cfg;
        cfg.solver = solver.fn;
        cfg.budget = req.budget;
        const a06::ProofOutcome out = a06::prove_equivalence_ext(candidate, tgt, cfg);
        std::string why;
        const ProofBasis b = classify_equivalence(candidate, tgt, out.verdict, solver.active, &why);
        last_basis = basis_name(b);
        last_why = why;
        if (!basis_proof_grade(b)) return Verdict::Unknown;
        ++candidate_proofs;
        return out.verdict; // a07 adopts only proof-grade verdicts
    };

    const a07::SynthOutcome sy = a07::synthesize_ext(req, &m->model, verifier);

    CandidateArtifact ca;
    ca.model = m->name;
    ca.target = target;
    ca.candidate = sy.candidate;
    ca.status = sy.status;
    ca.explored = sy.explored;
    ca.certificate = sy.certificate;
    ca.verifier_engine = "a06::prove_equivalence_ext (via a07::synthesize_ext)";
    ca.verifier_basis = last_basis;
    ca.detail = sy.detail;
    if (sy.status == SynthesisStatus::Found) {
        const ProofBasis b =
            classify_equivalence(sy.candidate, target, sy.certificate.verdict, solver.active,
                                 &last_why);
        ca.independently_verified = a07::verify_synthesis_ext_certificate(sy, target) &&
                                    basis_proof_grade(b) &&
                                    sy.certificate.independently_checkable();
        ca.verifier_basis = basis_name(b);
        ca.detail += " Executor re-check: " + std::string(basis_name(b)) +
                     (ca.independently_verified ? " (verified)" : " (REJECTED)");
    } else {
        ca.independently_verified = false;
        ca.detail += " No candidate adopted; bounded search examined " +
                     std::to_string(sy.explored) + " candidate(s), " +
                     std::to_string(candidate_proofs) + "/" +
                     std::to_string(candidate_checks) +
                     " survived the proof-grade verifier gate.";
    }

    Artifact a = make_artifact(ArtifactKind::Candidate, artifact_id, "candidate/json",
                               jwrite(ca.to_j()), stage_id);
    a.candidate = ca;
    a.verified = ca.independently_verified;
    a.inputs.emplace_back(model_artifact.id, model_artifact.content_hash);
    a.inputs.emplace_back(program_artifact.id, program_artifact.content_hash);
    if (proof_artifact) a.inputs.emplace_back(proof_artifact->id, proof_artifact->content_hash);
    r.artifacts.push_back(std::move(a));
    r.status = StageStatus::Ok;
    r.detail = sy.status == SynthesisStatus::Found
                   ? "candidate " + expr_to_sexp(sy.candidate) + " adopted for target " +
                         expr_to_sexp(target) +
                         (ca.independently_verified ? " (independently re-verified)"
                                                    : " (REJECTED by the executor re-check)")
                   : std::string("no verified candidate (status ") +
                         synthesis_status_name(sy.status) + ")";
    return r;
}

inline StageResult run_lowering(const ProjectDescriptor &project, const ModelCatalog &models,
                                const std::vector<const LoweringContractDecl *> &chain,
                                const Artifact *candidate_artifact, const Budget &budget,
                                const std::string &stage_id = "lowering",
                                const std::string &artifact_id = "lowered") {
    StageResult r;
    (void)project;
    if (chain.empty()) {
        r.status = StageStatus::Refused;
        r.detail = "no usable dynamo.lowering-contract/v1 hop chains the available models";
        return r;
    }
    LoweringArtifact la;
    if (candidate_artifact) {
        la.candidate_id = candidate_artifact->id;
        la.candidate_hash = std::to_string(candidate_artifact->content_hash);
    }
    bool all_ok = true;
    for (const auto *decl : chain) {
        const LoweringContractDecl &dc = *decl;
        HopReport hop;
        hop.source = dc.contract.source;
        hop.target = dc.contract.target;
        hop.source_rep = dc.source_rep;
        hop.target_rep = dc.target_rep;
        hop.contract_path = dc.source_path;
        hop.pairs = dc.contract.mapping.size();
        const ModelEntry *src = models.find(hop.source);
        const ModelEntry *dst = models.find(hop.target);
        if (!src || !dst) {
            hop.detail = "contract names a model that is not in the catalog (" +
                         std::string(src ? "" : hop.source + " ") +
                         std::string(dst ? "" : hop.target) + ")";
            hop.basis = ProofBasis::Unsupported;
            all_ok = false;
            la.hops.push_back(std::move(hop));
            continue;
        }
        const a09::LoweringOutcome out =
            a09::verify_lowering(src->model, dst->model, dc.contract, budget);
        hop.verdict = out.verdict;
        hop.ok = out.ok && is_proof_grade(out.verdict);
        hop.detail = out.detail;
        hop.certificates = out.certificates;
        hop.certificates_checked = !out.certificates.empty();
        bool canonical_principle = true;
        for (const auto &c : out.certificates) {
            hop.certificates_checked = hop.certificates_checked && c.independently_checkable();
            if (c.solver != a09::kSolver && c.solver.find("canonical") == std::string::npos)
                canonical_principle = false;
        }
        hop.basis = (hop.ok && hop.certificates_checked && canonical_principle)
                        ? ProofBasis::SoundCanonicalization
                        : (hop.ok ? ProofBasis::Unknown : ProofBasis::None);
        hop.proved_pairs = hop.ok ? hop.pairs : 0;

        const a09::LiftOutcome lift_out = a09::lift(src->model, dst->model, dc.contract, budget);
        hop.lift_ok = lift_out.ok && is_proof_grade(lift_out.verdict);
        hop.lift_verdict = lift_out.verdict;
        hop.lift_detail = lift_out.detail;

        if (!hop.ok || !basis_proof_grade(hop.basis) || !hop.lift_ok) {
            all_ok = false;
            r.diagnostics.push_back("hop " + hop.source + " -> " + hop.target +
                                    " is not proof-grade (" +
                                    std::string(basis_name(hop.basis)) + ")");
        }
        la.hops.push_back(std::move(hop));
    }
    la.verified = all_ok && !la.hops.empty();
    Artifact a = make_artifact(ArtifactKind::Lowered, artifact_id, "lowered/json",
                               jwrite(la.to_j()), stage_id);
    a.lower = la;
    a.verified = la.verified;
    if (candidate_artifact) a.inputs.emplace_back(candidate_artifact->id, candidate_artifact->content_hash);
    r.artifacts.push_back(std::move(a));
    r.status = la.verified ? StageStatus::Ok : StageStatus::Failed;
    std::string path;
    for (const auto &h : la.hops) path += (path.empty() ? "" : " -> ") + h.source + "(" + h.source_rep + ")";
    if (!la.hops.empty()) path += " -> " + la.hops.back().target + "(" + la.hops.back().target_rep + ")";
    r.detail = (la.verified ? "proof-grade lowering chain: " : "lowering NOT proof-grade: ") + path;
    if (candidate_artifact)
        r.detail += "; synthesis candidate \"" + candidate_artifact->id +
                    "\" is recorded as an input fingerprint, but the a09 contracts verify "
                    "IR-level correspondences, not that program (W10 owns executable "
                    "program lowering)";
    return r;
}

inline bool recheck_proof_artifact(const Artifact &a, ProofBasis *basis, std::string *why) {
    ProofArtifact p;
    try { p = ProofArtifact::from_j(json::parse(a.payload_json)); }
    catch (const std::exception &ex) { if (why) *why = std::string("malformed proof payload: ") + ex.what(); return false; }
    if (p.steps.empty()) { if (why) *why = "proof artifact records no discharge steps"; return false; }
    bool any_solver = false;
    for (const auto &s : p.steps) {
        std::string local;
        ProofBasis b = classify_equivalence(s.lhs, s.rhs, s.engine_verdict, false, &local);
        if (b == ProofBasis::Unknown || b == ProofBasis::Refutation) {
            // A solver step is admitted only if a06 recorded a solver discharge
            // and the producing run had a trusted solver bound.
            if (is_proof_grade(s.engine_verdict) && p.solver_used &&
                s.certificate.solver == "headstone/SMTLIB2") {
                b = ProofBasis::SolverUnsat;
            } else {
                if (why) *why = "step \"" + s.rule + "\" has no re-derivable basis (" + local + ")";
                return false;
            }
        }
        if (!s.certificate.independently_checkable() || !s.certificate.is_proof()) {
            if (why) *why = "step \"" + s.rule + "\" certificate is not integrity-consistent/proof-grade";
            return false;
        }
        if (b == ProofBasis::SolverUnsat) any_solver = true;
    }
    if (!p.certificate.independently_checkable() || !p.certificate.is_proof()) {
        if (why) *why = "composed certificate is not integrity-consistent/proof-grade";
        return false;
    }
    if (p.certificate.source_hash != stable_id(expr_to_sexp(p.lhs)) ||
        p.certificate.target_hash != stable_id(expr_to_sexp(p.rhs))) {
        if (why) *why = "composed certificate is not bound to this program pair";
        return false;
    }
    if (basis) *basis = any_solver ? ProofBasis::SolverUnsat : ProofBasis::SoundCanonicalization;
    return true;
}

// ---------------------------------------------------------------------------
// 13. Stage selection and dependency-ordered execution
// ---------------------------------------------------------------------------
struct StageSpec {
    std::string id, facet;
    std::vector<std::string> needs, produces;
    std::string requires_cert;
};
struct Schedule {
    std::vector<StageSpec> stages;
    std::string source;
    std::vector<std::string> diagnostics;
};
inline std::string normalise_facet(std::string_view facet) {
    if (facet == "ingest") return "ingest";
    if (facet == "validate") return "validate";
    if (facet == "analysis" || facet == "analyze" || facet == "analyse") return "analysis";
    if (facet == "rewrite") return "rewrite";
    if (facet == "proof" || facet == "prove") return "proof";
    if (facet == "synthesis" || facet == "synthesize") return "synthesis";
    if (facet == "lowering" || facet == "lower") return "lowering";
    return {};
}
inline Schedule select_schedule(const Discovery &primary, const ContractCatalog &contracts,
                                const ModelCatalog &models, const ExecutorOptions &opt) {
    Schedule s;
    const ContractSet *own = contracts.find_root(primary.project.root);
    if (own && own->pipeline.ok) {
        s.source = own->pipeline.source_path;
        for (const auto &st : own->pipeline.pipeline.stages) {
            StageSpec spec;
            spec.id = st.id;
            spec.facet = normalise_facet(st.facet);
            spec.needs = st.needs;
            spec.produces = st.produces;
            spec.requires_cert = st.requires_cert;
            if (spec.facet.empty())
                s.diagnostics.push_back("stage \"" + spec.id + "\" declares facet \"" +
                                        st.facet + "\", which this executor does not implement");
            s.stages.push_back(std::move(spec));
        }
        return s;
    }
    // No pipeline document: derive the schedule from the typed contracts that
    // are actually present (data dependency order).
    s.source = "derived from discovered contracts (no dynamo.pipeline/v1 declared)";
    const bool has_models = !models.names_for_project(primary.project.root).empty() ||
                            (!opt.primary_model.empty() && models.find(opt.primary_model));
    if (!has_models) {
        s.diagnostics.push_back("no semantic model resolves to this project; nothing to execute");
        return s;
    }
    s.stages.push_back({"ingest", "ingest", {}, {"model"}, ""});
    s.stages.push_back({"validate", "validate", {"model"}, {"validation"}, ""});
    // Derived schedules describe THIS project: only its own contracts select
    // stages (auxiliary projects are used for shared models / lowering chains).
    // (`own` is the same project's ContractSet, already resolved above.)
    bool have_facts = false;
    if (own && own->analysis.ok) {
        s.stages.push_back({"analyze", "analysis", {"model"}, {"facts"}, ""});
        have_facts = true;
    }
    bool have_program = false;
    if (own && own->rewrites.ok) {
        std::vector<std::string> needs{"model"};
        if (have_facts) needs.push_back("facts");
        StageSpec spec{"rewrite", "rewrite", needs, {"program"},
                       have_facts ? "certificate:analysis" : ""};
        s.stages.push_back(std::move(spec));
        have_program = true;
    }
    bool have_proof = false;
    if (own && own->obligation.ok) {
        s.stages.push_back({"prove", "proof",
                            {have_program ? "program" : "model"}, {"certificate"}, ""});
        have_proof = true;
    }
    bool have_candidate = false;
    if (own && own->synthesis.ok) {
        std::vector<std::string> needs{have_program ? "program" : "model"};
        if (have_proof) needs.push_back("certificate");
        s.stages.push_back({"synthesize", "synthesis", needs, {"candidate"}, ""});
        have_candidate = true;
    }
    bool have_lowering = false;
    if (own)
        for (const auto &d : own->lowerings) if (d.ok) have_lowering = true;
    if (have_lowering) {
        // Always after validation: a lowering claim over unvalidated models is
        // not something this executor is willing to make.
        std::vector<std::string> needs{"model", "validation"};
        if (have_candidate) needs.push_back("candidate");
        s.stages.push_back({"lower", "lowering", needs, {"lowered"}, ""});
    }
    return s;
}
inline bool needs_verified_artifact(const Artifact &a) {
    switch (a.kind) {
    case ArtifactKind::Model:
    case ArtifactKind::Facts:
        return false; // a validated model / computed facts are inputs, not proofs
    default:
        return true;
    }
}
inline const Artifact *find_artifact(const std::map<std::string, Artifact> &avail,
                                     const std::string &name) {
    auto it = avail.find(name);
    return it == avail.end() ? nullptr : &it->second;
}

inline ExecutionReport execute_project(const Discovery &primary,
                                       const ContractCatalog &contracts,
                                       const ModelCatalog &models,
                                       const ExecutorOptions &opt) {
    ExecutionReport rep;
    rep.project = primary.project.name;
    rep.root = primary.project.root;
    ExecutorOptions eff = opt;
    if (eff.primary_model.empty()) {
        // A project that declares its OWN lowering contracts defines its entry IR
        // (12-forge-lowering starts at `forge`). A contract-only project does not
        // get a guess: it must name its model explicitly.
        const ContractSet *own = contracts.find_root(primary.project.root);
        bool owns_lowering = false;
        if (own)
            for (const auto &d : own->lowerings)
                if (d.ok && models.find(d.contract.source)) owns_lowering = true;
        if (owns_lowering) {
            const auto head = contracts.lowering_chain(primary.project.root, models.names());
            if (!head.empty()) eff.primary_model = head.front()->contract.source;
        }
    }
    if (!primary.ok) {
        for (const auto &i : primary.issues)
            if (i.severity == "error") rep.diagnostics.push_back(i.where + ": " + i.message);
        rep.diagnostics.push_back("project discovery failed; nothing executed");
        return rep;
    }
    Schedule sched = select_schedule(primary, contracts, models, eff);
    rep.schedule_source = sched.source;
    for (const auto &msg : sched.diagnostics) rep.diagnostics.push_back(msg);
    if (sched.stages.empty()) {
        rep.diagnostics.push_back("no stages selected; nothing executed");
        return rep;
    }

    a10::Pipeline p;
    p.name = primary.project.name;
    for (const auto &s : sched.stages) {
        a10::Stage st;
        st.id = s.id;
        st.facet = s.facet;
        st.needs = s.needs;
        st.produces = s.produces;
        st.requires_cert = s.requires_cert;
        p.stages.push_back(std::move(st));
    }
    if (a10::has_cycle(p)) {
        rep.diagnostics.push_back("stage schedule contains a dependency cycle; refused");
        return rep;
    }
    const auto order = a10::topo_order(p);
    std::map<std::string, const StageSpec *> by;
    for (const auto &s : sched.stages) by.emplace(s.id, &s);
    if (order.size() != sched.stages.size()) {
        rep.diagnostics.push_back("schedule resolution dropped stages (duplicate ids?); refused");
        return rep;
    }

    std::map<std::string, Artifact> avail;
    bool all_ok = true;
    for (const auto &id : order) {
        const StageSpec &spec = *by.at(id);
        StageReport sr;
        sr.id = spec.id;
        sr.facet = spec.facet;
        sr.needs = spec.needs;
        sr.produces = spec.produces;
        sr.gate_prefix = spec.requires_cert;

        // (1) dependency presence + verification policy
        bool deps_ok = true;
        for (const auto &n : spec.needs) {
            const Artifact *a = find_artifact(avail, n);
            if (!a) {
                deps_ok = false;
                sr.diagnostics.push_back("missing input artifact \"" + n + "\"");
                continue;
            }
            if (eff.require_verified_transformations && needs_verified_artifact(*a) && !a->verified) {
                deps_ok = false;
                sr.diagnostics.push_back("input artifact \"" + n +
                                         "\" is not verified; refusing to propagate it");
            }
        }
        if (!deps_ok) {
            sr.status = StageStatus::Refused;
            sr.detail = "dependency policy refused the stage (fail-closed)";
            rep.stages.push_back(std::move(sr));
            all_ok = false;
            continue;
        }

        // (2) certificate gate: re-derived, never a prefix/verified-only match
        const Artifact *gate = nullptr;
        if (!spec.requires_cert.empty()) {
            for (const auto &kv : avail)
                if (starts_with(kv.first, spec.requires_cert))
                    if (!gate || (kv.second.verified && !gate->verified)) gate = &kv.second;
            if (!gate) {
                sr.status = StageStatus::Refused;
                sr.gate_detail = "required certificate \"" + spec.requires_cert + "\" is absent";
                sr.detail = "certificate gate refused the stage";
                rep.stages.push_back(std::move(sr));
                all_ok = false;
                continue;
            }
            ProofBasis gb = ProofBasis::None;
            std::string why;
            bool gate_ok = gate->verified;
            if (gate_ok && gate->kind == ArtifactKind::Certificate)
                gate_ok = recheck_facts_artifact(*gate, models, &gb, &why) ||
                          recheck_proof_artifact(*gate, &gb, &why);
            else if (gate_ok)
                gate_ok = false, why = "gate artifact is not a certificate";
            if (!gate_ok) {
                sr.status = StageStatus::Refused;
                sr.gate_detail = "certificate \"" + gate->id + "\" failed independent re-check: " + why;
                sr.detail = "certificate gate refused the stage";
                rep.stages.push_back(std::move(sr));
                all_ok = false;
                continue;
            }
            sr.gate_detail = "certificate \"" + gate->id + "\" re-derived as " + basis_name(gb);
        }

        // (3) dispatch to the production executor
        const Artifact *model_a = find_artifact(avail, "model");
        if (!model_a) {
            for (const auto &kv : avail)
                if (kv.second.kind == ArtifactKind::Model) model_a = &kv.second;
        }
        const std::string produced =
            spec.produces.empty() ? spec.id : spec.produces.front();
        StageResult res;
        if (spec.facet == "ingest") {
            res = run_ingest(primary, models, eff, spec.id, produced);
        } else if (spec.facet == "validate") {
            if (!model_a) res = refused("no model artifact available");
            else res = run_validate(primary, *model_a, models, spec.id, produced);
        } else if (spec.facet == "analysis") {
            const AnalysisContract *c = contracts.find_analysis(primary.project.root);
            if (!model_a) res = refused("no model artifact available");
            else if (!c) res = refused("no dynamo.analysis/v1 contract is declared",
                                       {"the schedule requests analysis but neither the project "
                                        "nor an auxiliary project declares an analysis contract"});
            else res = run_analysis(primary, *model_a, models, *c, eff, spec.id, produced,
                                    "certificate:analysis");
        } else if (spec.facet == "rewrite") {
            const RewriteContract *c = contracts.find_rewrites(primary.project.root);
            const Artifact *facts_a = find_artifact(avail, "facts");
            if (!model_a || !facts_a)
                res = refused("rewrite requires model+facts artifacts");
            else if (!c) res = refused("no dynamo.rewrites/v1 contract is declared");
            else {
                const Artifact *gate_a = spec.requires_cert.empty()
                                             ? nullptr
                                             : find_artifact(avail, spec.requires_cert);
                ProgramArtifact seed = eff.seed_program;
                bool have_seed = eff.have_seed_program;
                if (!have_seed) {
                    if (const ContractSet *own = contracts.find_root(primary.project.root)) {
                        if (own->program.present) {
                            seed = ProgramArtifact{};
                            std::string perr;
                            if (parse_contract_expr(own->program.sexp, seed.expr, perr)) {
                                seed.seed = seed.expr;
                            }
                            seed.width = own->program.width ? own->program.width : seed.expr.width;
                            seed.variables = free_variables(seed.expr);
                            seed.origin = own->program.origin;
                            have_seed = !seed.expr.args.empty() || seed.expr.op != Op::Undef;
                        }
                    }
                }
                ExecutorOptions local = eff;
                local.have_seed_program = have_seed;
                local.seed_program = seed;
                res = run_rewrite(primary, *model_a, *facts_a, gate_a, models, *c,
                                  local.seed_program, local, spec.id, produced);
            }
        } else if (spec.facet == "proof") {
            const ObligationContract *c = contracts.find_obligation(primary.project.root);
            const Artifact *prog_a = find_artifact(avail, "program");
            if (!model_a || !prog_a)
                res = refused("proof requires model+program artifacts");
            else if (!c) res = refused("no dynamo.obligation/v1 contract is declared");
            else res = run_proof(primary, *model_a, *prog_a, models, *c, eff, spec.id, produced);
        } else if (spec.facet == "synthesis") {
            const SynthesisContract *c = contracts.find_synthesis(primary.project.root);
            const Artifact *prog_a = find_artifact(avail, "program");
            const Artifact *proof_a = find_artifact(avail, "certificate");
            if (!model_a || !prog_a)
                res = refused("synthesis requires model+program artifacts");
            else if (!c) res = refused("no dynamo.synthesis/v1 contract is declared");
            else res = run_synthesis(primary, *model_a, *prog_a, proof_a, models, *c, eff,
                                     spec.id, produced);
        } else if (spec.facet == "lowering") {
            const auto chain = contracts.lowering_chain(primary.project.root, models.names());
            const Artifact *cand_a = find_artifact(avail, "candidate");
            res = run_lowering(primary.project, models, chain, cand_a, eff.budget, spec.id, produced);
        } else {
            res = refused("unsupported facet \"" + spec.facet + "\"",
                          {"this executor implements ingest/validate/analysis/rewrite/proof/"
                           "synthesis/lowering only"});
        }

        sr.status = res.status;
        sr.detail = res.detail;
        if (!res.gate_detail.empty()) sr.gate_detail = res.gate_detail;
        sr.diagnostics.insert(sr.diagnostics.end(), res.diagnostics.begin(), res.diagnostics.end());
        for (const auto &a : res.artifacts) {
            sr.artifact_ids.push_back(a.id);
            avail[a.id] = a;
        }
        for (std::size_t i = 0; i < spec.produces.size() && i < res.artifacts.size(); ++i)
            avail[spec.produces[i]] = res.artifacts[i];
        if (res.status != StageStatus::Ok) all_ok = false;
        rep.stages.push_back(std::move(sr));
    }
    rep.artifacts = std::move(avail);
    rep.ok = all_ok;
    for (const auto &s : rep.stages)
        if (s.status != StageStatus::Ok)
            rep.diagnostics.push_back("stage \"" + s.id + "\" " + stage_status_name(s.status) +
                                      ": " + s.detail);
    return rep;
}

// Marker appended to the end of this file by the build-out below.
// [[W09-CONTINUE]]

} // namespace a14
} // namespace sem
} // namespace dynamo
#endif // DYNAMO_FACET_EXECUTOR_HPP
