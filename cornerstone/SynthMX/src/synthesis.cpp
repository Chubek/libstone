#include "synthesis.hpp"

#include <map>
#include <set>
#include <tuple>
#include <type_traits>

namespace smx
{
namespace
{
namespace synth = libstone::firestone::synth;
using Types = std::map<std::string, Type>;
using Head = std::variant<std::string_view, Value>;

std::string type_name(Type type)
{
    switch (type)
    {
    case Type::bytes: return "Bytes";
    case Type::count: return "Count";
    case Type::names: return "Names";
    case Type::flag: return "Flag";
    }
    throw std::logic_error("invalid SynthMX type");
}

Type literal_type(const Value& literal)
{
    return std::visit([](const auto& value)
    {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, Bytes>) return Type::bytes;
        if constexpr (std::is_same_v<T, Count>) return Type::count;
        if constexpr (std::is_same_v<T, Names>) return Type::names;
        if constexpr (std::is_same_v<T, bool>) return Type::flag;
    }, literal);
}

std::string mismatch(Type expected, Type actual)
{
    return ": expected " + type_name(expected) + ", got " + type_name(actual);
}

Head head(const Rule& rule)
{
    if (rule.literal)
        return *rule.literal;
    return rule.op->name;
}

void check_productivity(const Spec& spec)
{
    // A hole has a finite derivation once any one of its alternatives does.
    // Count each operand occurrence, including repeated uses of one hole.
    std::map<std::string_view, std::vector<std::size_t>> dependents;
    std::vector<std::size_t> remaining;
    std::set<std::string_view> productive;
    std::vector<std::string_view> ready;
    auto mark = [&](std::string_view hole)
    {
        if (productive.insert(hole).second)
            ready.push_back(hole);
    };
    for (const auto& rule : spec.rules)
    {
        for (const auto& operand : rule.operands)
            dependents[operand].push_back(remaining.size());
        remaining.push_back(rule.operands.size());
        if (rule.operands.empty())
            mark(rule.hole);
    }
    for (std::size_t i = 0; i < ready.size(); ++i)
    {
        const auto hole = ready[i];
        if (hole == spec.root)
            return;
        const auto it = dependents.find(hole);
        if (it != dependents.end())
            for (const auto rule : it->second)
                if (--remaining[rule] == 0)
                    mark(spec.rules[rule].hole);
    }
    error_at(spec.root_span, "unproductive synthesis root " + spec.root +
                             ": no finite derivation");
}

std::string_view effect_requirement(Effect effect, const Spec& spec)
{
    const bool has_directory = spec.cli ? spec.cli->directory.has_value()
                                         : spec.source == Source::directory;
    switch (effect)
    {
    case Effect::pure:
        return {};
    case Effect::stdin_read:
        if (spec.cli ? spec.cli->stdin_enabled : spec.source == Source::stdin_bytes)
            return {};
        return "requires input source stdin";
    case Effect::directory_read:
        if (has_directory)
            return {};
        return "requires a directory input";
    case Effect::option_read:
        if (spec.cli ? !spec.cli->all_options.empty() : has_directory)
            return {};
        return "requires an all option";
    case Effect::metadata:
    case Effect::traversal:
        if (!spec.capabilities.contains(effect))
            return effect == Effect::metadata ? "requires capability metadata"
                                              : "requires capability traversal";
        if (!spec.cli || !has_directory)
            return "requires a directory input declared in cli";
        return {};
    }
    throw std::logic_error("invalid SynthMX effect");
}

Types validate(const Spec& spec)
{
    Types types;
    using Alternative = std::tuple<std::string_view, Head, std::vector<std::string>>;
    std::map<Alternative, Span> alternatives;
    for (const auto& rule : spec.rules)
    {
        const auto [it, inserted] = types.emplace(rule.hole, rule.type);
        if (!inserted && it->second != rule.type)
            error_at(rule.type_span, "conflicting types for " + rule.hole +
                                     mismatch(it->second, rule.type));
        if (rule.literal)
        {
            if (rule.op || !rule.operands.empty())
                error_at(rule.rhs_span, "literal alternative cannot have an operation or operands");
            const auto actual = literal_type(*rule.literal);
            if (actual != rule.type)
                error_at(rule.rhs_span, "literal type mismatch" + mismatch(rule.type, actual));
        }
        else
        {
            if (!rule.op)
                error_at(rule.rhs_span, "expected an operation or literal");
            const std::string name(rule.op->name);
            if (rule.op->result != rule.type)
                error_at(rule.rhs_span, "operation result type mismatch for " + name +
                                        mismatch(rule.type, rule.op->result));
            const auto arity = rule.op->operands.size();
            if (arity != rule.operands.size())
                error_at(rule.rhs_span, "arity mismatch for " + name + ": expected " +
                                        std::to_string(arity) + " operands, got " +
                                        std::to_string(rule.operands.size()));
            const auto requirement = effect_requirement(rule.op->effect, spec);
            if (!requirement.empty())
                error_at(rule.rhs_span, "operation " + name + " " + std::string(requirement));
        }
        if (spec.structured)
        {
            const auto [previous, unique] = alternatives.try_emplace(
                Alternative{rule.hole, head(rule), rule.operands}, rule.rhs_span);
            if (!unique)
                error_at(rule.rhs_span, "duplicate alternative for " + rule.hole +
                                        " (first at " + std::to_string(previous->second.line) +
                                        ":" + std::to_string(previous->second.column) + ")");
        }
    }
    const auto root = types.find(spec.root);
    if (root == types.end())
        error_at(spec.root_span, "undefined synthesis root " + spec.root);
    if (root->second != Type::bytes)
        error_at(spec.root_span, "synthesis root type mismatch" +
                                 mismatch(Type::bytes, root->second));
    for (const auto& rule : spec.rules)
        for (std::size_t i = 0; i < rule.operands.size(); ++i)
        {
            const auto span = i < rule.operand_spans.size() ? rule.operand_spans[i] : rule.rhs_span;
            const auto arg = types.find(rule.operands[i]);
            if (arg == types.end())
                error_at(span, "undefined hole " + rule.operands[i]);
            if (arg->second != rule.op->operands[i])
                error_at(span, "operand type mismatch for " + rule.operands[i] +
                               mismatch(rule.op->operands[i], arg->second));
        }
    if (spec.structured)
        check_productivity(spec);
    return types;
}

Value evaluate(const Term& term, const Input& input)
{
    if (term->literal)
        return *term->literal;
    std::vector<Value> args;
    args.reserve(term->args.size());
    for (const auto& child : term->args)
        args.push_back(evaluate(child, input));
    return term->op->evaluate(input, args);
}

std::string bytes_expression(const Bytes& bytes, bool cpp)
{
    std::string out = cpp ? "smx::Bytes{\"" : "\"";
    for (const unsigned char byte : bytes)
    {
        if (byte == '"' || byte == '\\')
        {
            out += '\\';
            out += static_cast<char>(byte);
        }
        else if (byte >= 0x20 && byte <= 0x7e)
            out += static_cast<char>(byte);
        else if (cpp)
        {
            // Three octal digits keep adjacent digits from extending the escape.
            out += '\\';
            out += static_cast<char>('0' + (byte >> 6));
            out += static_cast<char>('0' + ((byte >> 3) & 7));
            out += static_cast<char>('0' + (byte & 7));
        }
        else
        {
            switch (byte)
            {
            case '\0': out += "\\0"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                constexpr std::string_view hex = "0123456789abcdef";
                out += "\\x";
                out += hex[byte >> 4];
                out += hex[byte & 15];
                break;
            }
        }
    }
    out += '"';
    if (cpp)
        out += ", " + std::to_string(bytes.size()) + '}';
    return out;
}

std::string literal_expression(const Value& literal, bool cpp)
{
    return std::visit([cpp](const auto& value) -> std::string
    {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, Bytes>)
            return bytes_expression(value, cpp);
        if constexpr (std::is_same_v<T, Count>)
        {
            const auto digits = std::to_string(value);
            return cpp ? "smx::Count{" + digits + "ULL}" : digits;
        }
        if constexpr (std::is_same_v<T, Names>)
        {
            std::string out = cpp ? "smx::Names{" : "[";
            for (std::size_t i = 0; i < value.size(); ++i)
            {
                if (i)
                    out += ", ";
                out += bytes_expression(value[i], cpp);
            }
            return out + (cpp ? '}' : ']');
        }
        if constexpr (std::is_same_v<T, bool>)
            return value ? "true" : "false";
    }, literal);
}
}

void check(const Spec& spec)
{
    validate(spec);
}

Bytes execute(const Term& term, const Input& input)
{
    return std::get<Bytes>(evaluate(term, input));
}

std::string cpp_bytes(const Bytes& bytes)
{
    return bytes_expression(bytes, true);
}

std::string expression(const Term& term, bool cpp)
{
    if (term->literal)
        return literal_expression(*term->literal, cpp);
    const auto& lowering = term->op->cpp;
    using enum CppOperation::Form;
    std::string out(cpp ? lowering.spelling : term->op->name);
    if (cpp && lowering.form == input_member)
        return out;
    out += '(';
    bool needs_separator = cpp && lowering.form == input_call;
    if (needs_separator)
        out += "in";
    for (const auto& arg : term->args)
    {
        if (needs_separator)
            out += ", ";
        out += expression(arg, cpp);
        needs_separator = true;
    }
    return out + ')';
}

Outcome<Term> solve(const Spec& spec)
{
    const auto types = validate(spec);
    auto type_of = [](const Term& term)
    {
        return term->literal ? literal_type(*term->literal) : term->op->result;
    };
    synth::grammar::Grammar<Term, Type, decltype(type_of), std::equal_to<Type>>
        grammar(type_of, {}, types.size());
    std::map<std::string, synth::grammar::HoleId> holes;
    for (const auto& [name, type] : types)
        holes.emplace(name, grammar.add_hole(type));

    using Key = std::pair<Head, std::vector<std::size_t>>;
    std::map<Key, std::size_t> identities;
    for (const auto& rule : spec.rules)
    {
        std::vector<synth::grammar::HoleId> operands;
        for (const auto& name : rule.operands)
            operands.push_back(holes.at(name));
        grammar.add_production(holes.at(rule.hole), std::move(operands),
            [&rule](const Term& term) -> std::optional<std::vector<Term>>
            {
                if (term->op == rule.op && term->literal == rule.literal)
                    return term->args;
                return std::nullopt;
            },
            [&rule, &identities](std::span<const Term> args)
            {
                Key key{head(rule), {}};
                std::size_t size = 1;
                for (const auto& arg : args)
                {
                    key.second.push_back(arg->id);
                    size += arg->size;
                }
                const auto it = identities.try_emplace(std::move(key), identities.size()).first;
                return std::make_shared<const Expr>(Expr{
                     rule.op, rule.literal, {args.begin(), args.end()}, it->second, size});
            });
    }
    // Each observed execution is bounded by the candidate node cap and
    // terminates using the finite input supplied by the scenario.
    auto accepts = [&](const Term& term)
    {
        const auto run = [&](const Input& input) { return execute(term, input); };
        for (const auto& scenario : spec.cases)
        {
            const auto actual = spec.cli
                ? simulate(*spec.cli, scenario.invocation.value(), run)
                : Result{run(scenario.input), {}, 0};
            if (actual != scenario.expected)
                return false;
        }
        return true;
    };
    return synth::grammar::synthesize(
        grammar, holes.at(spec.root), accepts,
        [](const Term& term) { return term->size; },
        synth::Budget::bounded(spec.steps, spec.candidates, 256, spec.work, 0),
        [](const Term& term) { return term->id; },
        [](const Term& left, const Term& right) { return left->id == right->id; },
        spec.depth);
}
}
