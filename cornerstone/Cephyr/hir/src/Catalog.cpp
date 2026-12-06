#include <cephyr/hir/Catalog.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_set>

namespace cephyr::hir {
namespace {

using Json = nlohmann::json;

Location at_file(std::string_view file, unsigned line = 0)
{
    return Location{std::string(file), line, 0};
}

bool require_object(const Json &value, cephyr::Diagnostics &diagnostics, std::string_view file,
                    std::string_view what)
{
    if (!value.is_object()) {
        diagnostics.error("hir.catalog.shape", std::string(what) + " must be an object",
                          at_file(file));
        return false;
    }
    return true;
}

bool parse_unsigned(const Json &value, unsigned &out, cephyr::Diagnostics &diagnostics,
                    std::string_view file, std::string_view key, unsigned fallback = 0)
{
    if (value.is_number_unsigned()) {
        out = value.get<unsigned>();
        return true;
    }
    if (value.is_number_integer()) {
        const int number = value.get<int>();
        if (number < 0) {
            diagnostics.error("hir.catalog.range",
                              "field '" + std::string(key) + "' must not be negative",
                              at_file(file));
            return false;
        }
        out = static_cast<unsigned>(number);
        return true;
    }
    if (value.is_null()) {
        out = fallback;
        return true;
    }
    diagnostics.error("hir.catalog.type",
                      "field '" + std::string(key) + "' must be an integer", at_file(file));
    return false;
}

bool parse_guard(const Json &value, Guard &guard, cephyr::Diagnostics &diagnostics,
                 std::string_view file)
{
    if (!require_object(value, diagnostics, file, "guard"))
        return false;
    if (!value.contains("kind") || !value["kind"].is_string()) {
        diagnostics.error("hir.catalog.guard", "guard requires a string 'kind'", at_file(file));
        return false;
    }
    const std::string kind = value["kind"].get<std::string>();
    if (kind == "is-constant")
        guard.kind = GuardKind::IsConstant;
    else if (kind == "is-zero")
        guard.kind = GuardKind::IsZero;
    else if (kind == "is-one")
        guard.kind = GuardKind::IsOne;
    else if (kind == "is-all-ones")
        guard.kind = GuardKind::IsAllOnes;
    else if (kind == "is-pow2")
        guard.kind = GuardKind::IsPowerOfTwo;
    else if (kind == "is-nonzero")
        guard.kind = GuardKind::IsNonZero;
    else if (kind == "same")
        guard.kind = GuardKind::SameValue;
    else if (kind == "fits-unsigned")
        guard.kind = GuardKind::FitsUnsigned;
    else if (kind == "fits-signed")
        guard.kind = GuardKind::FitsSigned;
    else if (kind == "type-bits-at-most")
        guard.kind = GuardKind::TypeBitsAtMost;
    else if (kind == "type-bits-at-least")
        guard.kind = GuardKind::TypeBitsAtLeast;
    else if (kind == "same-type")
        guard.kind = GuardKind::SameType;
    else {
        diagnostics.error("hir.catalog.guard", "unknown guard kind '" + kind + "'", at_file(file));
        return false;
    }
    if (value.contains("var")) {
        if (!value["var"].is_string()) {
            diagnostics.error("hir.catalog.guard", "guard 'var' must be a string", at_file(file));
            return false;
        }
        guard.var = value["var"].get<std::string>();
    }
    if (value.contains("other")) {
        if (!value["other"].is_string()) {
            diagnostics.error("hir.catalog.guard", "guard 'other' must be a string", at_file(file));
            return false;
        }
        guard.other = value["other"].get<std::string>();
    }
    if (value.contains("bits")) {
        if (!parse_unsigned(value["bits"], guard.bits, diagnostics, file, "bits"))
            return false;
    }
    if (guard.kind == GuardKind::SameValue && (guard.var.empty() || guard.other.empty())) {
        diagnostics.error("hir.catalog.guard", "same guard requires 'var' and 'other'", at_file(file));
        return false;
    }
    if (guard.kind != GuardKind::TypeBitsAtMost && guard.kind != GuardKind::TypeBitsAtLeast &&
        guard.var.empty()) {
        diagnostics.error("hir.catalog.guard", "guard requires a 'var'", at_file(file));
        return false;
    }
    return true;
}

bool parse_pattern(const Json &value, Pattern &pattern, cephyr::Diagnostics &diagnostics,
                   std::string_view file, bool replacement)
{
    if (!require_object(value, diagnostics, file, "pattern"))
        return false;
    unsigned forms = 0;
    if (value.contains("bind")) {
        ++forms;
        if (!value["bind"].is_string()) {
            diagnostics.error("hir.catalog.pattern", "'bind' must be a string", at_file(file));
            return false;
        }
        pattern.kind = Pattern::Kind::Bind;
        pattern.binding = value["bind"].get<std::string>();
        if (pattern.binding.empty() || pattern.binding.front() != '$') {
            diagnostics.error("hir.catalog.pattern",
                              "pattern variables must start with '$', got '" +
                                  pattern.binding + "'",
                              at_file(file));
            return false;
        }
    }
    if (value.contains("int")) {
        ++forms;
        pattern.kind = Pattern::Kind::Integer;
        if (!value["int"].is_number_integer() && !value["int"].is_number_unsigned()) {
            diagnostics.error("hir.catalog.pattern", "'int' must be an integer", at_file(file));
            return false;
        }
        pattern.integer = value["int"].get<std::int64_t>();
    }
    if (value.contains("op")) {
        ++forms;
        pattern.kind = Pattern::Kind::Op;
        if (!value["op"].is_string()) {
            diagnostics.error("hir.catalog.pattern", "'op' must be a string", at_file(file));
            return false;
        }
        pattern.op = parse_op(value["op"].get<std::string>());
        if (pattern.op == Op::Invalid) {
            diagnostics.error("hir.catalog.opcode",
                              "unknown opcode '" + value["op"].get<std::string>() + "'",
                              at_file(file));
            return false;
        }
        if (!value.contains("args") || !value["args"].is_array()) {
            diagnostics.error("hir.catalog.pattern", "'op' requires an 'args' array", at_file(file));
            return false;
        }
        for (const auto &arg : value["args"]) {
            Pattern child;
            if (!parse_pattern(arg, child, diagnostics, file, replacement))
                return false;
            pattern.args.push_back(std::move(child));
        }
        if (pattern.args.size() != op_arity(pattern.op) && pattern.op != Op::Call) {
            diagnostics.error("hir.catalog.arity",
                              std::string("opcode '") + op_name(pattern.op) + "' expects " +
                                  std::to_string(op_arity(pattern.op)) + " arguments, got " +
                                  std::to_string(pattern.args.size()),
                              at_file(file));
            return false;
        }
    }
    if (value.contains("any")) {
        ++forms;
        if (!value["any"].is_boolean() || !value["any"].get<bool>()) {
            diagnostics.error("hir.catalog.pattern", "'any' must be true", at_file(file));
            return false;
        }
        pattern.kind = Pattern::Kind::Any;
    }
    if (value.contains("log2")) {
        ++forms;
        pattern.kind = Pattern::Kind::Log2;
        pattern.binding = value["log2"].get<std::string>();
    }
    if (value.contains("mask")) {
        ++forms;
        pattern.kind = Pattern::Kind::Mask;
        pattern.binding = value["mask"].get<std::string>();
    }
    if (value.contains("all_ones")) {
        ++forms;
        pattern.kind = Pattern::Kind::AllOnes;
    }
    if (value.contains("neg")) {
        ++forms;
        pattern.kind = Pattern::Kind::Neg;
        pattern.binding = value["neg"].get<std::string>();
    }
    if (value.contains("fold")) {
        ++forms;
        pattern.kind = Pattern::Kind::Fold;
        if (!value["fold"].is_string()) {
            diagnostics.error("hir.catalog.pattern", "'fold' must be an opcode string", at_file(file));
            return false;
        }
        pattern.fold_op = parse_op(value["fold"].get<std::string>());
        if (pattern.fold_op == Op::Invalid) {
            diagnostics.error("hir.catalog.opcode",
                              "unknown fold opcode '" + value["fold"].get<std::string>() + "'",
                              at_file(file));
            return false;
        }
        if (!value.contains("args") || !value["args"].is_array()) {
            diagnostics.error("hir.catalog.pattern", "'fold' requires an 'args' array", at_file(file));
            return false;
        }
        for (const auto &arg : value["args"]) {
            Pattern child;
            if (!parse_pattern(arg, child, diagnostics, file, replacement))
                return false;
            pattern.args.push_back(std::move(child));
        }
    }
    if (forms != 1) {
        diagnostics.error("hir.catalog.pattern",
                          "pattern must have exactly one of bind/int/op/any/log2/mask/all_ones/neg/fold",
                          at_file(file));
        return false;
    }
    if (replacement && pattern.kind == Pattern::Kind::Any) {
        diagnostics.error("hir.catalog.pattern", "wildcards are not allowed in a replacement",
                          at_file(file));
        return false;
    }
    return true;
}

void collect_bindings(const Pattern &pattern, std::unordered_set<std::string> &bindings)
{
    if (pattern.kind == Pattern::Kind::Bind)
        bindings.insert(pattern.binding);
    for (const auto &child : pattern.args)
        collect_bindings(child, bindings);
}

bool validate_replacement(const Pattern &pattern, const std::unordered_set<std::string> &bindings,
                          cephyr::Diagnostics &diagnostics, std::string_view file,
                          std::string_view rule_name)
{
    const auto require = [&](const std::string &name) {
        if (name.empty() || !bindings.count(name)) {
            diagnostics.error("hir.catalog.unbound",
                              "rule '" + std::string(rule_name) + "' replacement uses unbound '" +
                                  name + "'",
                              at_file(file));
            return false;
        }
        return true;
    };
    switch (pattern.kind) {
    case Pattern::Kind::Bind:
        return require(pattern.binding);
    case Pattern::Kind::Log2:
    case Pattern::Kind::Mask:
    case Pattern::Kind::Neg:
        return require(pattern.binding);
    case Pattern::Kind::Op:
    case Pattern::Kind::Fold:
        for (const auto &child : pattern.args) {
            if (!validate_replacement(child, bindings, diagnostics, file, rule_name))
                return false;
        }
        return true;
    case Pattern::Kind::Integer:
    case Pattern::Kind::AllOnes:
        return true;
    case Pattern::Kind::Any:
        diagnostics.error("hir.catalog.pattern", "wildcard in replacement", at_file(file));
        return false;
    }
    return true;
}

bool validate_guard(const Guard &guard, const std::unordered_set<std::string> &bindings,
                    cephyr::Diagnostics &diagnostics, std::string_view file,
                    std::string_view rule_name)
{
    if (!guard.var.empty() && !bindings.count(guard.var)) {
        diagnostics.error("hir.catalog.guard",
                          "rule '" + std::string(rule_name) + "' guard references unbound '" +
                              guard.var + "'",
                          at_file(file));
        return false;
    }
    if (!guard.other.empty() && !bindings.count(guard.other)) {
        diagnostics.error("hir.catalog.guard",
                          "rule '" + std::string(rule_name) + "' guard references unbound '" +
                              guard.other + "'",
                          at_file(file));
        return false;
    }
    return true;
}

bool parse_schedule(const Json &value, ScheduleConfig &schedule, cephyr::Diagnostics &diagnostics,
                    std::string_view file)
{
    if (value.is_null())
        return true;
    if (!require_object(value, diagnostics, file, "schedule"))
        return false;
    if (value.contains("enabled") && value["enabled"].is_boolean())
        schedule.enabled = value["enabled"].get<bool>();
    if (value.contains("window") && !parse_unsigned(value["window"], schedule.window, diagnostics,
                                                    file, "window", schedule.window))
        return false;
    const auto read = [&](const char *key, unsigned &target) {
        if (value.contains(key))
            return parse_unsigned(value[key], target, diagnostics, file, key, target);
        return true;
    };
    return read("alu_latency", schedule.alu_latency) &&
           read("mul_latency", schedule.mul_latency) &&
           read("div_latency", schedule.div_latency) &&
           read("load_latency", schedule.load_latency) &&
           read("store_latency", schedule.store_latency) &&
           read("branch_latency", schedule.branch_latency) &&
           read("call_latency", schedule.call_latency) &&
           read("alu_ports", schedule.alu_ports) &&
           read("mul_ports", schedule.mul_ports) &&
           read("div_ports", schedule.div_ports) &&
           read("load_ports", schedule.load_ports) &&
           read("store_ports", schedule.store_ports) &&
           read("branch_ports", schedule.branch_ports) &&
           read("call_ports", schedule.call_ports);
}

bool parse_pass(const Json &document, RewritePass &pass, cephyr::Diagnostics &diagnostics,
                std::string_view file)
{
    if (!document.contains("id") || !document["id"].is_string() ||
        !document.contains("summary") || !document["summary"].is_string() ||
        !document.contains("rules") || !document["rules"].is_array()) {
        diagnostics.error("hir.catalog.shape",
                          "rewrite pass requires string id, summary and an array rules",
                          at_file(file));
        return false;
    }
    pass.id = document["id"].get<std::string>();
    pass.summary = document["summary"].get<std::string>();
    if (document.contains("phase"))
        pass.phase = document["phase"].get<std::string>();
    if (document.contains("min_opt") &&
        !parse_unsigned(document["min_opt"], pass.min_opt, diagnostics, file, "min_opt"))
        return false;
    if (pass.phase != "canonicalize" && pass.phase != "algebraic" && pass.phase != "strength" &&
        pass.phase != "simplify-cfg" && pass.phase != "cleanup" && pass.phase != "legalize") {
        diagnostics.error("hir.catalog.phase", "unknown rewrite phase '" + pass.phase + "'",
                          at_file(file));
        return false;
    }
    if (pass.min_opt > 3) {
        diagnostics.error("hir.catalog.range", "min_opt must be in 0..3", at_file(file));
        return false;
    }
    std::unordered_set<std::string> rule_names;
    for (const auto &entry : document["rules"]) {
        if (!require_object(entry, diagnostics, file, "rule"))
            return false;
        Rule rule;
        if (!entry.contains("name") || !entry["name"].is_string() ||
            !entry.contains("match") || !entry.contains("replace")) {
            diagnostics.error("hir.catalog.shape",
                              "rule requires name, match and replace", at_file(file));
            return false;
        }
        rule.name = entry["name"].get<std::string>();
        if (entry.contains("summary"))
            rule.summary = entry["summary"].get<std::string>();
        if (!rule_names.insert(rule.name).second) {
            diagnostics.error("hir.catalog.duplicate-rule",
                              "duplicate rule '" + rule.name + "' in pass '" + pass.id + "'",
                              at_file(file));
            return false;
        }
        if (!parse_pattern(entry["match"], rule.match, diagnostics, file, false) ||
            !parse_pattern(entry["replace"], rule.replace, diagnostics, file, true))
            return false;
        std::unordered_set<std::string> bindings;
        collect_bindings(rule.match, bindings);
        if (bindings.empty()) {
            diagnostics.error("hir.catalog.pattern",
                              "rule '" + rule.name + "' binds no variables", at_file(file));
            return false;
        }
        if (entry.contains("where")) {
            if (!entry["where"].is_array()) {
                diagnostics.error("hir.catalog.guard", "'where' must be an array", at_file(file));
                return false;
            }
            for (const auto &guard_json : entry["where"]) {
                Guard guard;
                if (!parse_guard(guard_json, guard, diagnostics, file))
                    return false;
                if (!validate_guard(guard, bindings, diagnostics, file, rule.name))
                    return false;
                rule.guards.push_back(std::move(guard));
            }
        }
        if (!validate_replacement(rule.replace, bindings, diagnostics, file, rule.name))
            return false;
        pass.rules.push_back(std::move(rule));
    }
    if (pass.rules.empty()) {
        diagnostics.error("hir.catalog.empty", "pass '" + pass.id + "' has no rules", at_file(file));
        return false;
    }
    return true;
}

bool parse_analysis(const Json &document, AnalysisSpec &analysis, cephyr::Diagnostics &diagnostics,
                    std::string_view file)
{
    if (!document.contains("id") || !document["id"].is_string() ||
        !document.contains("summary") || !document["summary"].is_string() ||
        !document.contains("kind") || !document["kind"].is_string()) {
        diagnostics.error("hir.catalog.shape",
                          "analysis requires string id, summary and kind", at_file(file));
        return false;
    }
    analysis.id = document["id"].get<std::string>();
    analysis.summary = document["summary"].get<std::string>();
    const std::string kind = document["kind"].get<std::string>();
    const auto parsed = parse_analysis_kind(kind);
    if (!parsed) {
        diagnostics.error("hir.catalog.kind", "unknown analysis kind '" + kind + "'", at_file(file));
        return false;
    }
    analysis.kind = *parsed;
    return true;
}

bool parse_lowering(const Json &document, LoweringStage &stage, cephyr::Diagnostics &diagnostics,
                    std::string_view file)
{
    for (const char *key : {"id", "summary", "kind", "input", "output"}) {
        if (!document.contains(key) || !document[key].is_string()) {
            diagnostics.error("hir.catalog.shape",
                              std::string("lowering requires string '") + key + "'", at_file(file));
            return false;
        }
    }
    stage.id = document["id"].get<std::string>();
    stage.summary = document["summary"].get<std::string>();
    stage.kind = document["kind"].get<std::string>();
    stage.input = document["input"].get<std::string>();
    stage.output = document["output"].get<std::string>();
    if (document.contains("schedule") &&
        !parse_schedule(document["schedule"], stage.schedule, diagnostics, file))
        return false;
    return true;
}

} // namespace

const RewritePass *Catalog::find_pass(std::string_view id) const
{
    for (const auto &pass : passes) {
        if (pass.id == id)
            return &pass;
    }
    return nullptr;
}

const AnalysisSpec *Catalog::find_analysis(std::string_view id) const
{
    for (const auto &analysis : analyses) {
        if (analysis.id == id)
            return &analysis;
    }
    return nullptr;
}

const LoweringStage *Catalog::find_lowering(std::string_view id) const
{
    for (const auto &lowering : lowerings) {
        if (lowering.id == id)
            return &lowering;
    }
    return nullptr;
}

bool load_document(std::string_view text, std::string_view filename, std::string_view expected_id,
                   Catalog &catalog, cephyr::Diagnostics &diagnostics)
{
    Json document;
    try {
        document = Json::parse(text.begin(), text.end());
    } catch (const Json::exception &error) {
        diagnostics.error("hir.catalog.parse",
                          "failed to parse catalog: " + std::string(error.what()), at_file(filename));
        return false;
    }
    if (!require_object(document, diagnostics, filename, "catalog"))
        return false;
    if (!document.contains("version") || !document["version"].is_number_integer() ||
        document["version"].get<int>() != 1) {
        diagnostics.error("hir.catalog.version", "catalog version must be 1", at_file(filename));
        return false;
    }
    if (!document.contains("id") || !document["id"].is_string()) {
        diagnostics.error("hir.catalog.shape", "catalog requires a string id", at_file(filename));
        return false;
    }
    const std::string id = document["id"].get<std::string>();
    if (!expected_id.empty() && id != expected_id) {
        diagnostics.error("hir.catalog.id",
                          "catalog id '" + id + "' does not match file name '" +
                              std::string(expected_id) + "'",
                          at_file(filename));
        return false;
    }

    if (document.contains("rules")) {
        RewritePass pass;
        if (!parse_pass(document, pass, diagnostics, filename))
            return false;
        if (pass.id != id) {
            diagnostics.error("hir.catalog.id", "pass id does not match catalog id", at_file(filename));
            return false;
        }
        if (catalog.find_pass(pass.id) || catalog.find_analysis(pass.id) ||
            catalog.find_lowering(pass.id)) {
            diagnostics.error("hir.catalog.duplicate-id", "duplicate catalog id '" + id + "'",
                              at_file(filename));
            return false;
        }
        catalog.passes.push_back(std::move(pass));
        return true;
    }
    if (document.contains("kind") && document["kind"].is_string() &&
        !document.contains("input")) {
        AnalysisSpec analysis;
        if (!parse_analysis(document, analysis, diagnostics, filename))
            return false;
        if (catalog.find_pass(analysis.id) || catalog.find_analysis(analysis.id) ||
            catalog.find_lowering(analysis.id)) {
            diagnostics.error("hir.catalog.duplicate-id", "duplicate catalog id '" + id + "'",
                              at_file(filename));
            return false;
        }
        catalog.analyses.push_back(std::move(analysis));
        return true;
    }
    if (document.contains("kind") && document["kind"].is_string() && document.contains("input")) {
        LoweringStage stage;
        if (!parse_lowering(document, stage, diagnostics, filename))
            return false;
        if (catalog.find_pass(stage.id) || catalog.find_analysis(stage.id) ||
            catalog.find_lowering(stage.id)) {
            diagnostics.error("hir.catalog.duplicate-id", "duplicate catalog id '" + id + "'",
                              at_file(filename));
            return false;
        }
        catalog.lowerings.push_back(std::move(stage));
        return true;
    }
    diagnostics.error("hir.catalog.kind",
                      "catalog is neither a rewrite pass, analysis nor lowering stage",
                      at_file(filename));
    return false;
}

bool load_catalog(const std::string &directory, Catalog &catalog, cephyr::Diagnostics &diagnostics)
{
    namespace fs = std::filesystem;
    std::error_code error;
    if (!fs::is_directory(directory, error)) {
        diagnostics.error("hir.catalog.directory",
                          "HIR catalog directory '" + directory + "' does not exist",
                          Location{directory, 0, 0});
        return false;
    }
    std::vector<fs::path> files;
    for (const auto &entry : fs::directory_iterator(directory, error)) {
        if (error)
            break;
        const auto &path = entry.path();
        const std::string extension = path.extension().string();
        if (extension == ".hirpass" || extension == ".hiranalyze" || extension == ".hirlower")
            files.push_back(path);
    }
    if (error) {
        diagnostics.error("hir.catalog.directory",
                          "failed to enumerate HIR catalog: " + error.message(),
                          Location{directory, 0, 0});
        return false;
    }
    std::sort(files.begin(), files.end());
    // Deterministic order: canonicalize -> algebraic -> strength -> simplify-cfg
    // -> cleanup -> legalize is applied by the pipeline, not by file order.
    for (const auto &path : files) {
        std::ifstream input(path, std::ios::binary);
        if (!input) {
            diagnostics.error("hir.catalog.read", "failed to read '" + path.string() + "'",
                              Location{path.string(), 0, 0});
            return false;
        }
        std::ostringstream buffer;
        buffer << input.rdbuf();
        const std::string text = buffer.str();
        // The fingerprint must cover rule bodies, not just ids and names, so a
        // cache entry is invalidated when a pattern or replacement changes.
        std::uint64_t content = hash_bytes(catalog.content_hash);
        content ^= hash_bytes(text) + 0x9e3779b97f4a7c15ull + (content << 6) + (content >> 2);
        catalog.content_hash = std::to_string(content);
        if (!load_document(text, path.string(), path.stem().string(), catalog, diagnostics))
            return false;
    }
    if (catalog.passes.empty() || catalog.analyses.empty() || catalog.lowerings.empty()) {
        diagnostics.error("hir.catalog.incomplete",
                          "HIR catalog must contain rewrites, analyses and lowering stages",
                          Location{directory, 0, 0});
        return false;
    }
    return true;
}

std::vector<const RewritePass *> select_passes(const Catalog &catalog, unsigned opt,
                                               const std::vector<std::string> &only)
{
    std::vector<const RewritePass *> selected;
    if (!only.empty()) {
        for (const auto &id : only) {
            if (const auto *pass = catalog.find_pass(id))
                selected.push_back(pass);
        }
        return selected;
    }
    for (const auto &pass : catalog.passes) {
        if (pass.min_opt <= opt)
            selected.push_back(&pass);
    }
    return selected;
}

std::string catalog_fingerprint(const Catalog &catalog)
{
    if (!catalog.content_hash.empty())
        return catalog.content_hash;
    std::string text;
    for (const auto &pass : catalog.passes) {
        text += pass.id;
        text += ':';
        text += std::to_string(pass.min_opt);
        for (const auto &rule : pass.rules) {
            text += rule.name;
            text += ';';
        }
    }
    for (const auto &analysis : catalog.analyses) {
        text += analysis.id;
        text += analysis_kind_name(analysis.kind);
    }
    for (const auto &lowering : catalog.lowerings) {
        text += lowering.id;
        text += lowering.kind;
    }
    return std::to_string(hash_bytes(text));
}

} // namespace cephyr::hir
