#ifndef MLVM_EXTCC_EMISSION_HPP
#define MLVM_EXTCC_EMISSION_HPP

#include "dependency_graph.hpp"
#include <charconv>
#include <limits>

namespace mlvm::ilkern::detail::records {

inline bool c_letter(char ch)
{
    return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == '_';
}

inline bool c_identifier(std::string_view value)
{
    if (value.empty() || !c_letter(value.front()))
        return false;
    for (auto ch : value.substr(1))
        if (!c_letter(ch) && !(ch >= '0' && ch <= '9'))
            return false;
    return true;
}

inline void append_source(std::string &output, std::string_view part)
{
    constexpr size_t limit = 1024 * 1024;
    if (part.size() > limit - output.size())
        throw std::invalid_argument("extension emission exceeds the source size limit");
    output += part;
}

inline std::string c_operand(Node operand)
{
    const auto kind = name(get(operand, "kind"), "emission operand kind");
    const auto *value = get(operand, "value");
    if (kind == "identifier") {
        const auto identifier = name(value, "C identifier");
        if (!c_identifier(identifier))
            throw std::invalid_argument("invalid C identifier operand");
        return std::string(identifier);
    }
    if (kind == "integer") {
        const auto number = require(value, MLVM_K_INTEGER, "integer emission operand")->as.integer;
        if (number == std::numeric_limits<long long>::min())
            return "(-9223372036854775807LL - 1LL)";
        return "(" + std::to_string(number) + "LL)";
    }
    if (kind != "string")
        throw std::invalid_argument("unsupported C template operand kind");
    std::string output = "\"";
    for (const unsigned char ch : text(require(value, MLVM_K_STRING, "string emission operand"))) {
        if (ch >= 32 && ch <= 126 && ch != '\\' && ch != '"' && ch != '?') {
            const char ascii = static_cast<char>(ch);
            append_source(output, std::string_view(&ascii, 1));
        } else {
            const char escaped[] = {'\\', static_cast<char>('0' + (ch >> 6)),
                                    static_cast<char>('0' + ((ch >> 3) & 7)),
                                    static_cast<char>('0' + (ch & 7))};
            append_source(output, std::string_view(escaped, 4));
        }
    }
    output += '"';
    return output;
}

inline std::string expand_template(std::string_view source, std::span<const std::string> arguments, size_t arity)
{
    std::string output;
    while (!source.empty()) {
        const auto offset = source.find('$');
        append_source(output, source.substr(0, offset));
        if (offset == std::string_view::npos)
            break;
        source.remove_prefix(offset + 1);
        if (source.starts_with('$')) {
            append_source(output, "$");
            source.remove_prefix(1);
            continue;
        }
        const auto close = source.find('}');
        if (!source.starts_with('{') || close == std::string_view::npos || close < 2)
            throw std::invalid_argument("invalid template placeholder");
        const auto digits = source.substr(1, close - 1);
        size_t index = 0;
        const auto position = std::from_chars(digits.data(), digits.data() + digits.size(), index);
        if (position.ec != std::errc{} || position.ptr != digits.data() + digits.size() || index >= arity)
            throw std::invalid_argument("template placeholder is outside the operand list");
        if (!arguments.empty())
            append_source(output, arguments[index]);
        source.remove_prefix(close + 1);
    }
    return output;
}

using EmissionKey = std::pair<std::string_view, std::string_view>;

inline EmissionKey emission_key(Node value)
{
    return {name(get(value, "extension"), "emitting extension"), name(get(value, "kind"), "emitted node kind")};
}

struct EmissionRule {
    size_t arity;
    std::string_view emission;
    std::set<std::string_view> required_features;
};

inline std::map<EmissionKey, EmissionRule> build_emission_rules(Node input)
{
    std::map<EmissionKey, EmissionRule> rules;
    for (auto entry : sequence(input, "emission rules", 256)) {
        const auto arity = nonnegative(get(entry, "arity"), "template arity");
        if (arity > 32)
            throw std::invalid_argument("emission rule arity exceeds 32");
        EmissionRule rule{static_cast<size_t>(arity), name(get(entry, "template"), "C template"), {}};
        expand_template(rule.emission, {}, rule.arity);
        if (const auto *features = get(entry, "requires"))
            for (auto feature : sequence(features, "required target features", 64))
                rule.required_features.insert(name(feature, "target feature"));
        if (!rules.emplace(emission_key(entry), std::move(rule)).second)
            throw std::invalid_argument("duplicate extension emission rule");
    }
    return rules;
}

inline void require_c_target(Node source)
{
    const auto target = name(get(get(source, "target_spec"), "name"), "target name");
    if (target != "c")
        throw Unavailable("extension source emission currently supports only C");
}

inline Value emit_preamble(Node source)
{
    std::string output;
    const auto *guard = get(source, "guard");
    const auto guard_name = guard ? name(guard, "C include guard") : std::string_view{};
    if (guard && !c_identifier(guard_name))
        throw std::invalid_argument("invalid C include guard");
    if (guard) {
        append_source(output, "#ifndef ");
        append_source(output, guard_name);
        append_source(output, "\n#define ");
        append_source(output, guard_name);
        append_source(output, "\n");
    }
    for (auto header : sequence(get(source, "headers"), "C headers")) {
        const auto path = name(get(header, "path"), "C header path");
        const auto *local_value = get(header, "local");
        const bool local = local_value && flag(local_value, "local header");
        for (auto ch : path)
            if (!c_letter(ch) && !(ch >= '0' && ch <= '9') && ch != '/' && ch != '.' && ch != '-')
                throw std::invalid_argument("invalid C header path");
        append_source(output, local ? "#include \"" : "#include <");
        append_source(output, path);
        append_source(output, local ? "\"\n" : ">\n");
    }
    auto result = wrap("source", string(output));
    if (guard)
        put(result.get(), "suffix", string("#endif\n"));
    return result;
}

inline Value emit_runtime(Node source)
{
    const DependencyGraph graph(source, "units");
    graph.require_acyclic();
    const auto *roots = get(source, "required");
    std::set<size_t> selected;
    if (roots)
        for (auto root : sequence(roots, "required runtime units"))
            selected.insert(graph.lookup(name(root, "runtime unit id")));
    for (auto layer = graph.layers.rbegin(); roots && layer != graph.layers.rend(); ++layer) {
        for (auto provider : *layer)
            for (auto dependent : graph.successors[provider])
                if (selected.contains(dependent))
                    selected.insert(provider);
    }
    std::string output;
    auto units = array();
    for (const auto &layer : graph.layers) {
        for (auto position : layer) {
            if (roots && !selected.contains(position))
                continue;
            append_source(output, name(get(graph.declarations[position], "source"), "runtime C source"));
            append_source(output, "\n");
            push(units.get(), string(graph.names[position]));
        }
    }
    auto result = wrap("units", std::move(units));
    put(result.get(), "source", string(output));
    return result;
}

inline Value optimize_emission_ir(Node source)
{
    const auto *input = require(get(source, "module"), MLVM_K_OBJECT, "generated IL module");
    sequence(get(input, "functions"), "generated IL functions");
    auto active = clone(input);
    auto report = array();
    for (auto entry : sequence(get(source, "passes"), "emission optimization passes", 32)) {
        const auto pass = name(entry, "optimization pass");
        std::string_view kernel;
        if (pass == "fold_constants")
            kernel = "ilkern.opt.constant_sccp";
        else if (pass == "eliminate_dead_code" || pass == "propagate_copies")
            kernel = "ilkern.opt.dead_code";
        else
            throw Unavailable("unsupported extension emission IR pass: " + std::string(pass));
        auto payload = wrap("data", std::move(active));
        auto transformed = optimization(kernel, pass, payload.get(), nullptr);
        if (!transformed)
            throw Unavailable("extension emission IR pass is unavailable: " + std::string(pass));
        active = clone(require(get(transformed.get(), "module"), MLVM_K_OBJECT, "optimized IL module"));
        push(report.get(), string(pass));
    }
    auto result = wrap("module", std::move(active));
    put(result.get(), "passes", std::move(report));
    return result;
}

inline Value emission_operations(std::string_view operation, Node source)
{
    if (operation != "register_emission_rule" && operation != "dispatch_extension_emit" &&
        operation != "lower_to_target" && operation != "compose_emission_order" &&
        operation != "emit_header_preamble" && operation != "emit_extension_runtime" &&
        operation != "validate_target_constraints" && operation != "optimize_extension_code")
        return {};
    require_c_target(source);
    if (operation == "register_emission_rule") {
        auto registry = clone(get(source, "rules"));
        push(registry.get(), clone(require(get(source, "rule"), MLVM_K_OBJECT, "emission rule")));
        build_emission_rules(registry.get());
        return wrap("rules", std::move(registry));
    }
    if (operation == "compose_emission_order")
        return wrap("order", DependencyGraph(source, "units").order());
    if (operation == "emit_header_preamble")
        return emit_preamble(source);
    if (operation == "emit_extension_runtime")
        return emit_runtime(source);
    if (operation == "optimize_extension_code")
        return optimize_emission_ir(source);
    const auto rules = build_emission_rules(get(source, "rules"));
    const auto *declared_features = get(get(source, "target_spec"), "features");
    std::set<std::string_view> features;
    if (declared_features)
        for (auto feature : sequence(declared_features, "target features", 64))
            features.insert(name(feature, "target feature"));
    const auto *node = get(source, "node");
    const auto nodes = operation == "dispatch_extension_emit" || (operation == "validate_target_constraints" && node) ?
        std::span(&node, size_t{1}) : sequence(get(source, "nodes"), "emission nodes");
    auto diagnostics = array();
    std::string output;
    for (size_t position = 0; position < nodes.size(); ++position) {
        const auto key = emission_key(nodes[position]);
        const auto rule = rules.find(key);
        if (rule == rules.end())
            throw std::invalid_argument("no emission rule for node kind: " + std::string(key.second));
        for (auto feature : rule->second.required_features) {
            if (features.contains(feature))
                continue;
            if (operation != "validate_target_constraints")
                throw std::invalid_argument("extension emission requires target feature: " + std::string(feature));
            auto diagnostic = wrap("missing_feature", string(feature));
            put(diagnostic.get(), "node", integer(position));
            push(diagnostics.get(), std::move(diagnostic));
        }
        const auto operands = sequence(get(nodes[position], "operands"), "emission operands", 32);
        if (operands.size() != rule->second.arity)
            throw std::invalid_argument("emission operand count does not match the rule");
        std::vector<std::string> rendered;
        for (auto operand : operands)
            rendered.push_back(c_operand(operand));
        if (operation != "validate_target_constraints") {
            append_source(output, expand_template(rule->second.emission, rendered, rendered.size()));
            append_source(output, "\n");
        }
    }
    if (operation == "validate_target_constraints") {
        auto result = wrap("valid", boolean(diagnostics->as.array.len == 0));
        put(result.get(), "diagnostics", std::move(diagnostics));
        return result;
    }
    return wrap("source", string(output));
}

} // namespace mlvm::ilkern::detail::records

#endif
