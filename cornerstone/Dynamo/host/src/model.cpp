#include "model.hpp"
#include "model_fields.hpp"
#include "facet_callback.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <set>
#include <stdexcept>
#include <utility>

namespace dynamo {
namespace model_detail {

StackVmProfile parse_stack_vm(const Project &, const ParsedCcamr &);
RegisterVmProfile parse_register_vm(const Project &, const ParsedCcamr &);

void Location::error(ccamr::Span span, const std::string &message) const {
    throw std::runtime_error(std::string(path.empty() ? "<source>" : path) + ":" +
                             std::to_string(span.begin.line) + ":" +
                             std::to_string(span.begin.column) + ": " + message);
}

const Value &Location::expect(const Value &value, Kind kind, std::string_view field) const {
    if (value.kind != kind)
        error(value.span, "invalid type for '" + std::string(field) + "'");
    return value;
}

std::string Location::text(const Value &value, std::string_view field) const {
    expect(value, Kind::string, field);
    if (value.text.empty() || value.text.find('\0') != std::string_view::npos)
        error(value.span, "'" + std::string(field) + "' must be nonempty text without NUL");
    return std::string(value.text);
}

Record::Record(Location location, const Value &table, std::string_view label) : loc(location), value(table) {
    loc.expect(value, Kind::table, label);
    std::set<std::string_view> names;
    for (const auto &field : value.fields) {
        const auto *key = field.key;
        while (key && key->kind() == ccamr::ExprKind::paren)
            key = key->get<ccamr::ParenExpr>()->inner.get();
        if (field.kind == ccamr::TableFieldKind::array || (key && !key->get<ccamr::StringLit>()))
            loc.error(field.span, "'" + std::string(label) + "' requires literal named fields");
        if (!names.insert(field.name).second)
            loc.error(field.span, "duplicate field '" + field.name + "'");
    }
}

void Record::allow(std::initializer_list<std::string_view> keys) const {
    for (const auto &field : value.fields) {
        if (std::find(keys.begin(), keys.end(), field.name) == keys.end())
            loc.error(field.span, "unknown field '" + field.name + "'");
    }
}

const Value *Record::find(std::string_view name) const {
    for (const auto &field : value.fields) {
        if (field.name == name)
            return &field.value;
    }
    return nullptr;
}

const Value &Record::require(std::string_view name) const {
    if (const auto *field = find(name))
        return *field;
    loc.error(value.span, "missing required field '" + std::string(name) + "'");
}

std::string Record::text(std::string_view name) const { return loc.text(require(name), name); }

std::optional<std::string> Record::optional_text(std::string_view name) const {
    if (const auto *field = find(name))
        return loc.text(*field, name);
    return std::nullopt;
}

const std::vector<CcamrField> &array(Location loc, const Value &value, std::string_view label) {
    loc.expect(value, Kind::table, label);
    for (const auto &field : value.fields) {
        if (field.kind != ccamr::TableFieldKind::array)
            loc.error(field.span, "'" + std::string(label) + "' requires an array");
    }
    return value.fields;
}

std::vector<std::string> strings(Location loc, const Value &value, std::string_view label) {
    std::vector<std::string> items;
    std::set<std::string> seen;
    for (const auto &entry : array(loc, value, label)) {
        auto item = loc.text(entry.value, label);
        if (!seen.insert(item).second)
            loc.error(entry.span, "duplicate '" + std::string(label) + "' entry '" + item + "'");
        items.push_back(std::move(item));
    }
    return items;
}

std::string type_name(Location loc, const Value &value, std::string_view label) {
    if (value.kind == Kind::term)
        return std::string(value.text);
    return loc.text(value, label);
}

} // namespace model_detail
namespace {

using namespace model_detail;

bool project_identifier(std::string_view name) {
    if (name.empty() || name.front() < 'a' || name.front() > 'z')
        return false;
    return name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") == std::string_view::npos;
}

void validate_terms(Location loc, const ParsedCcamr &parsed) {
    std::set<std::string_view> names;
    for (const auto &term : parsed.terms) {
        if (term.name.find('\0') != std::string::npos)
            loc.error(term.span, "typing term name must not contain NUL");
        if (!names.insert(term.name).second)
            loc.error(term.span, "duplicate typing term '" + term.name + "'");
    }
}

SourceRange source_range(ccamr::Span span) {
    return {{span.begin.offset, span.begin.line, span.begin.column},
            {span.end.offset, span.end.line, span.end.column}};
}

// Check spelling collisions without rewriting the preserved directive data.
std::string directive_key(std::string_view text) {
    std::string key;
    for (char c : text) {
        if (c != '_')
            key += c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    }
    return key;
}

std::vector<ProfileDirective> directives(Location loc, const ParsedCcamr &parsed) {
    using Identity = std::pair<std::string, std::string>;
    std::map<Identity, Identity> identities;
    std::vector<ProfileDirective> result;
    for (const auto &raw : parsed.ast.directives) {
        const auto key = directive_key(raw.name);
        const Identity exact{raw.name, raw.target};
        const auto [it, inserted] = identities.emplace(
            Identity{key, raw.target.empty() ? "" : "#" + directive_key(raw.target)}, exact);
        if (!inserted && it->second != exact)
            loc.error(raw.span, "directive normalization collision: '" + raw.name +
                                "#" + raw.target + "' conflicts with '" + it->second.first +
                                "#" + it->second.second + "'");
        if (key == "dynamocallback" && raw.name != "dynamo_callback")
            loc.error(raw.span, "reserved directive spelling is 'dynamo_callback'");
        result.push_back({raw.name, raw.target.empty() ? std::nullopt
                                                       : std::optional{raw.target},
                          raw.params, source_range(raw.span),
                          raw.has_statement ? std::optional{source_range(raw.statement_span)}
                                            : std::nullopt});
    }
    return result;
}

TreeProfile normalize_tree(const Record &control) {
    const auto loc = control.loc;
    control.allow({"name", "kind", "expr", "width", "operators", "invariants"});
    TreeProfile tree;
    tree.expr_type = type_name(loc, control.require("expr"), "expr");
    tree.width_type = type_name(loc, control.require("width"), "width");
    if (const auto *invariants = control.find("invariants"))
        tree.invariants = strings(loc, *invariants, "invariants");

    const auto &operators = control.require("operators");
    std::set<std::string> names;
    for (const auto &entry : array(loc, operators, "operators")) {
        const Record fields(loc, entry.value, "operator");
        fields.allow({"name", "arity", "type", "traits"});
        const auto &arity = loc.expect(fields.require("arity"), Kind::integer, "arity");
        if (!std::in_range<std::size_t>(arity.integer))
            loc.error(arity.span, "'arity' must be a nonnegative integer representable as size_t");
        TreeOperator op{fields.text("name"), static_cast<std::size_t>(arity.integer),
                        type_name(loc, fields.require("type"), "type"), {}};
        if (!names.insert(op.name).second)
            loc.error(fields.require("name").span, "duplicate operator '" + op.name + "'");
        if (const auto *traits = fields.find("traits"))
            op.traits = strings(loc, *traits, "traits");
        tree.operators.push_back(std::move(op));
    }
    if (tree.operators.empty())
        loc.error(operators.span, "'operators' must declare at least one operator");
    return tree;
}

IrModel normalize_control(const Project &project) {
    const Location loc{project.control.path};
    if (!project_identifier(project.name) || !project_identifier(project.kind))
        loc.error({}, "project name and IR kind must match [a-z][a-z0-9_-]*");

    auto parsed = ingest_ccamr(project.control.text, project.control.path);
    validate_terms(loc, parsed);
    const Record control(loc, parsed.profile, "control profile");
    IrModel model;
    model.directives = directives(loc, parsed);
    for (const auto &directive : parsed.ast.directives) {
        if (directive.name == "dynamo_callback")
            loc.error(directive.span, "dynamo_callback belongs to a facet profile");
    }
    model.name = control.text("name");
    model.kind = control.text("kind");
    if (model.name != project.name)
        loc.error(control.require("name").span, "control profile name does not match project name '" + project.name + "'");
    if (model.kind != project.kind)
        loc.error(control.require("kind").span, "control profile kind does not match project kind '" + project.kind + "'");
    if (model.kind == "stack_vm" || model.kind == "register_vm") {
        if (model.kind == "stack_vm")
            model.stack_vm = parse_stack_vm(project, parsed);
        else
            model.register_vm = parse_register_vm(project, parsed);
        model.serialized_ast = std::move(parsed.serialized_ast);
        return model;
    }
    if (model.kind == "linear") {
        control.allow({"name", "kind", "operations", "operands", "evaluation", "next"});
    } else if (model.kind == "graphical") {
        control.allow({"name", "kind", "node", "edge", "kinds", "invariants", "effects"});
        auto &graph = model.graphical.emplace();
        if (const auto *node = control.find("node"))
            graph.node_type = type_name(loc, *node, "node");
        if (const auto *edge = control.find("edge"))
            graph.edge_type = type_name(loc, *edge, "edge");
        if (const auto *kinds = control.find("kinds"))
            graph.kinds = strings(loc, *kinds, "kinds");
        if (const auto *invariants = control.find("invariants"))
            graph.invariants = strings(loc, *invariants, "invariants");
        if (const auto *effects = control.find("effects"))
            graph.effects = strings(loc, *effects, "effects");
    } else if (model.kind == "tree") {
        model.tree = normalize_tree(control);
    } else {
        loc.error(control.require("kind").span, "unsupported control profile kind '" +
                  model.kind + "' (expected 'linear', 'graphical', 'tree', 'stack_vm' or 'register_vm')");
    }

    model.evaluation = control.optional_text("evaluation");
    model.next = control.optional_text("next");
    if (const auto *operands = control.find("operands")) {
        const Record types(loc, *operands, "operand types");
        for (const auto &field : types.value.fields) {
            if (field.name.empty() || field.name.find('\0') != std::string::npos)
                loc.error(field.span, "invalid operand type name");
            model.operand_types.push_back({field.name, type_name(loc, field.value, field.name),
                                           field.value.kind == Kind::term});
        }
    }

    if (const auto *operations = control.find("operations")) {
        std::set<std::string> names;
        for (const auto &entry : array(loc, *operations, "operations")) {
            const Record fields(loc, entry.value, "operation");
            fields.allow({"name", "operands", "result"});
            Operation op;
            op.name = fields.text("name");
            if (!names.insert(op.name).second)
                loc.error(fields.require("name").span, "duplicate operation '" + op.name + "'");
            op.operands = strings(loc, fields.require("operands"), "operands");
            if (const auto *result = fields.find("result"); result && result->kind != Kind::nil)
                op.result = type_name(loc, *result, "result");
            model.operations.push_back(std::move(op));
        }
        if (model.operations.empty())
            loc.error(operations->span, "'operations' must declare at least one operation");
    } else if (model.kind == "linear") {
        loc.error(control.value.span, "missing required field 'operations'");
    }

    model.serialized_ast = std::move(parsed.serialized_ast);
    return model;
}

// Rule patterns and replacements are literal data. Callback fields are
// checked separately and can hold only an opaque function declaration.
ProfileValue literal(Location loc, const Value &value) {
    switch (value.kind) {
    case Kind::nil: return std::monostate{};
    case Kind::boolean: return value.boolean;
    case Kind::integer: return value.integer;
    case Kind::floating:
        if (!std::isfinite(value.floating))
            loc.error(value.span, "profile number must be finite");
        return value.floating;
    case Kind::string: return std::string(value.text);
    case Kind::table: {
        std::vector<ProfileField> items;
        const bool list = !value.fields.empty() && value.fields.front().kind == ccamr::TableFieldKind::array;
        if (list) {
            for (const auto &field : array(loc, value, "profile data"))
                items.push_back({std::nullopt, literal(loc, field.value)});
        } else {
            const Record fields(loc, value, "profile data");
            for (const auto &field : fields.value.fields)
                items.push_back({field.name, literal(loc, field.value)});
        }
        return items;
    }
    default: loc.error(value.span, "expected literal facet profile data");
    }
}

void counts(Location loc, const Value &value, std::string_view label) {
    const Record counts(loc, value, label);
    if (counts.value.fields.empty())
        loc.error(value.span, "'" + std::string(label) + "' requires at least one limit");
    for (const auto &entry : counts.value.fields) {
        if (loc.expect(entry.value, Kind::integer, entry.name).integer <= 0)
            loc.error(entry.span, "'" + entry.name + "' must be positive");
    }
}

void optional_texts(const Record &profile, std::initializer_list<std::string_view> names) {
    for (const auto name : names)
        profile.optional_text(name);
}

void optional_lists(const Record &profile, std::initializer_list<std::string_view> names) {
    for (const auto name : names) {
        if (const auto *list = profile.find(name))
            strings(profile.loc, *list, name);
    }
}

void validate_analysis(const Record &profile) {
    const auto loc = profile.loc;
    profile.allow({"facet", "name", "ir", "form", "domain", "domains", "direction",
                   "solver", "transfer", "join", "invariant", "recover", "limits"});
    const auto domain = profile.optional_text("domain");
    const auto *domains = profile.find("domains");
    if (domain.has_value() == (domains != nullptr) ||
        (domains && strings(loc, *domains, "domains").empty()))
        loc.error(profile.value.span, "analysis requires 'domain' or nonempty 'domains'");

    const auto &transfer = profile.require("transfer");
    if (transfer.kind != Kind::function) {
        const Record transfers(loc, transfer, "transfer");
        for (const auto &entry : transfers.value.fields)
            loc.text(entry.value, entry.name);
    }
    if (const auto *join = profile.find("join"))
        loc.expect(*join, Kind::function, "join");
    if (const auto *limits = profile.find("limits"))
        counts(loc, *limits, "limits");
    optional_texts(profile, {"direction", "solver", "invariant"});
    optional_lists(profile, {"recover"});
}

void validate_rewrite(const Record &profile) {
    const auto loc = profile.loc;
    profile.allow({"facet", "name", "ir", "form", "rules", "preservation", "verify",
                   "transactional", "engine", "limits", "extraction", "verification"});
    const auto &rules = profile.require("rules");
    std::set<std::string> names;
    for (const auto &entry : array(loc, rules, "rules")) {
        if (entry.value.kind == Kind::string) {
            loc.text(entry.value, "rule");
            continue;
        }
        const Record rule(loc, entry.value, "rule");
        rule.allow({"name", "pattern", "match", "replace", "precondition"});
        auto name = rule.text("name");
        if (!names.insert(name).second)
            loc.error(rule.require("name").span, "duplicate rewrite rule '" + name + "'");
        const auto *pattern = rule.find("pattern");
        const auto *match = rule.find("match");
        if ((pattern != nullptr) == (match != nullptr))
            loc.error(entry.span, "rewrite rule requires exactly one of 'pattern' or 'match'");
        loc.expect(pattern ? *pattern : *match, Kind::table, "pattern");
        const auto &replacement = rule.require("replace");
        if (replacement.kind != Kind::nil)
            loc.expect(replacement, Kind::table, "replace");
        rule.text("precondition");
    }
    if (rules.fields.empty())
        loc.error(rules.span, "'rules' must declare at least one rewrite rule");
    optional_lists(profile, {"preservation"});
    optional_texts(profile, {"verify", "engine", "extraction", "verification"});
    if (const auto *transactional = profile.find("transactional"))
        loc.expect(*transactional, Kind::boolean, "transactional");
    if (const auto *limits = profile.find("limits"))
        counts(loc, *limits, "limits");
}

void validate_proof(const Record &profile) {
    const auto loc = profile.loc;
    profile.allow({"facet", "name", "ir", "form", "obligation", "obligations", "script", "verdicts",
                   "on_timeout", "certificate", "checker", "accept_only", "export"});

    if (const auto *obligations = profile.find("obligations")) {
        if (profile.find("obligation") || profile.find("script") || obligations->fields.empty())
            loc.error(obligations->span, "use either a nonempty 'obligations' array or 'obligation' and 'script'");
        for (const auto &entry : array(loc, *obligations, "obligations")) {
            const Record obligation(loc, entry.value, "obligation");
            obligation.allow({"kind", "source", "candidate", "script", "assumptions"});
            for (const auto name : {"kind", "source", "candidate", "script"})
                obligation.text(name);
            optional_lists(obligation, {"assumptions"});
        }
    } else {
        profile.text("obligation");
        profile.text("script");
    }
    const std::set<std::string> verdicts{"proved", "disproved", "unknown", "trusted assumption"};
    for (const auto name : {"verdicts", "accept_only"}) {
        if (const auto *list = profile.find(name)) {
            for (const auto &verdict : strings(loc, *list, name)) {
                if (!verdicts.count(verdict))
                    loc.error(list->span, "invalid proof verdict label '" + verdict + "'");
            }
        }
    }
    if (const auto timeout = profile.optional_text("on_timeout"); timeout && *timeout != "unknown")
        loc.error(profile.require("on_timeout").span, "proof timeout must be classified as 'unknown'");
    optional_texts(profile, {"certificate", "checker"});
    optional_lists(profile, {"export"});
}

void validate_synthesis(const Record &profile) {
    profile.allow({"facet", "name", "ir", "form", "algorithm", "grammar", "bounds",
                   "objective", "equivalence", "preserve", "counterexample"});
    profile.text("algorithm");
    profile.text("grammar");
    counts(profile.loc, profile.require("bounds"), "bounds");
    optional_lists(profile, {"objective", "preserve"});
    optional_texts(profile, {"equivalence", "counterexample"});
}

FacetCallbackType callback_type(Location loc, const Value &value) {
    const auto type = loc.text(value, "callback type");
    if (type == "boolean") return FacetCallbackType::boolean;
    if (type == "integer") return FacetCallbackType::integer;
    if (type == "string") return FacetCallbackType::string;
    loc.error(value.span, "unknown callback type '" + type + "'");
}

FacetCallbackSchema callback_schema(Location loc, const Value &value) {
    const Record schema(loc, value, "callback schema");
    if (value.fields.size() > facet_callback_max_fields)
        loc.error(value.span, "callback schema has too many fields");
    FacetCallbackSchema types;
    for (const auto &field : schema.value.fields) {
        if (field.name.empty() || field.name.size() > 64 || field.name.find('\0') != std::string::npos)
            loc.error(field.span, "invalid callback field name");
        types.emplace(field.name, callback_type(loc, field.value));
    }
    return types;
}

std::shared_ptr<const detail::FacetCallback> normalize_callback(const Record &profile,
                                                                ParsedCcamr &parsed) {
    const auto loc = profile.loc;
    const auto *declaration = profile.find("callback");
    const ccamr::Directive *binding = nullptr;
    for (const auto &directive : parsed.ast.directives) {
        if (directive.name != "dynamo_callback") continue;
        if (binding)
            loc.error(directive.span, "duplicate dynamo_callback binding");
        binding = &directive;
    }
    if (!binding && !declaration) return {};
    if (!binding || !declaration)
        loc.error(profile.value.span, "callback field and dynamo_callback directive must be declared together");
    if (binding->target.empty() || binding->target.size() > 64 ||
        binding->params.size() != 1 || binding->params.front() != "v1")
        loc.error(binding->span, "expected '{!dynamo_callback#Name:(v1)}'");
    if (binding->span.end.offset > profile.value.span.begin.offset)
        loc.error(binding->span, "dynamo_callback directive must precede the facet table");
    profile.allow({"facet", "name", "ir", "form", "callback"});
    const Record callback(loc, *declaration, "callback");
    callback.allow({"inputs", "imports", "output", "entry"});
    const auto &entry = loc.expect(callback.require("entry"), Kind::function, "entry");
    const auto *expression = entry.expression;
    while (const auto *paren = expression->get<ccamr::ParenExpr>())
        expression = paren->inner.get();
    FacetCallbackSignature signature{binding->target, callback_schema(loc, callback.require("inputs")), {},
                                     callback_type(loc, callback.require("output")), source_range(entry.span)};
    if (const auto *imports = callback.find("imports"))
        signature.imports = callback_schema(loc, *imports);
    const auto &function = *expression->get<ccamr::FunctionExpr>()->function;
    if (function.vararg || function.return_type_hint ||
        function.params.size() != (signature.imports.empty() ? 1u : 2u) ||
        function.params[0].name != "input" || function.params[0].type_hint ||
        (function.params.size() == 2 && (function.params[1].name != "imports" || function.params[1].type_hint)))
        loc.error(function.params_span, "expected untyped parameters 'input' or 'input, imports' as declared");
    return std::make_shared<detail::FacetCallback>(
        detail::FacetCallback{std::move(signature), std::move(parsed.ast), expression});
}

FacetDescriptor normalize_facet(const IrModel &model, const FacetSource &input) {
    const Location loc{input.source.path};
    auto parsed = ingest_ccamr(input.source.text, input.source.path);
    validate_terms(loc, parsed);
    const Record profile(loc, parsed.profile, "facet profile");
    FacetDescriptor descriptor;
    descriptor.kind = profile.text("facet");
    descriptor.ir = profile.text("ir");
    descriptor.form = profile.text("form");
    descriptor.source_path = input.source.path;
    if (descriptor.kind != input.kind)
        loc.error(profile.require("facet").span, "declared facet does not match requested kind '" + input.kind + "'");
    if (descriptor.ir != model.name)
        loc.error(profile.require("ir").span, "facet IR does not match control profile name '" + model.name + "'");
    if (descriptor.form != model.kind)
        loc.error(profile.require("form").span, "facet form does not match control profile kind '" + model.kind + "'");
    if (const auto name = profile.optional_text("name")) {
        descriptor.name = *name;
    } else {
        const std::string_view path = input.source.path;
        const auto slash = path.find_last_of("/\\");
        auto base = path.substr(slash == std::string_view::npos ? 0 : slash + 1);
        if (base.size() >= 4 && base.substr(base.size() - 4) == ".lua")
            base.remove_suffix(4);
        if (base.empty() || base.find('\0') != std::string_view::npos)
            loc.error(parsed.profile.span, "facet requires a name or source basename");
        descriptor.name = std::string(base);
    }

    descriptor.directives = directives(loc, parsed);
    if (descriptor.kind != "analysis" && descriptor.kind != "rewrite" &&
        descriptor.kind != "proof" && descriptor.kind != "synthesis")
        loc.error(profile.require("facet").span, "unsupported facet kind '" + descriptor.kind + "'");
    descriptor.callback = normalize_callback(profile, parsed);
    descriptor.serialized_ast = std::move(parsed.serialized_ast);
    if (descriptor.callback)
        return descriptor;

    if (descriptor.kind == "analysis")
        validate_analysis(profile);
    else if (descriptor.kind == "rewrite")
        validate_rewrite(profile);
    else if (descriptor.kind == "proof")
        validate_proof(profile);
    else if (descriptor.kind == "synthesis")
        validate_synthesis(profile);

    for (const auto &field : profile.value.fields) {
        if (field.name == "name" || field.name == "facet" || field.name == "ir" || field.name == "form")
            continue;
        const auto &value = field.value;
        if (descriptor.kind == "analysis" && (field.name == "transfer" || field.name == "join") &&
            value.kind == Kind::function) {
            const auto &begin = value.span.begin;
            descriptor.payload.push_back({field.name, FunctionDeclaration{begin.line, begin.column}});
        } else {
            descriptor.payload.push_back({field.name, literal(loc, value)});
        }
    }
    return descriptor;
}

} // namespace

IrModel normalize(const Project &project) {
    const Location loc{project.control.path};
    if (project.facets.size() > ccamr_max_facet_sources)
        loc.error({}, "CCAMR facet source count limit exceeded");
    std::size_t remaining = ccamr_max_project_source_bytes;
    const auto check_source = [&](const Source &source) {
        if (source.text.size() > ccamr_max_source_bytes || source.text.size() > remaining)
            Location{source.path}.error({}, "CCAMR source byte limit exceeded");
        remaining -= source.text.size();
    };
    check_source(project.control);
    for (const auto &facet : project.facets)
        check_source(facet.source);
    auto model = normalize_control(project);
    std::set<std::pair<std::string, std::string>> names;
    for (const auto &facet : project.facets) {
        auto descriptor = normalize_facet(model, facet);
        if (!names.emplace(descriptor.kind, descriptor.name).second)
            Location{facet.source.path}.error({}, "duplicate " + descriptor.kind +
                                                    " facet name '" + descriptor.name + "'");
        model.facets.push_back(std::move(descriptor));
    }
    return model;
}

} // namespace dynamo
