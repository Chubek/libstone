#include "synthesis.hpp"

#include <map>

namespace smx
{
namespace
{
namespace synth = libstone::firestone::synth;
using Types = std::map<std::string, Type>;

[[noreturn]] void error(const Rule& rule, std::string message)
{
    throw std::runtime_error("line " + std::to_string(rule.line) + ": " + message);
}

Types validate(const Spec& spec)
{
    Types types;
    for (const auto& rule : spec.rules)
    {
        const auto [it, inserted] = types.emplace(rule.hole, rule.type);
        if (!inserted && it->second != rule.type)
            error(rule, "conflicting types for " + rule.hole);
        if (rule.op->result != rule.type || rule.op->operands.size() != rule.operands.size())
            error(rule, "operation result type or arity mismatch");
        if ((rule.op->name == "stdin" && spec.source != Source::stdin_bytes) ||
            ((rule.op->name == "entries" || rule.op->name == "all") &&
             spec.source != Source::directory))
            error(rule, "operation requires a different input source");
    }
    const auto root = types.find(spec.root);
    if (root == types.end() || root->second != Type::bytes)
        throw std::runtime_error("synthesis root must name a Bytes rule");
    for (const auto& rule : spec.rules)
        for (std::size_t i = 0; i < rule.operands.size(); ++i)
        {
            const auto arg = types.find(rule.operands[i]);
            if (arg == types.end())
                error(rule, "undefined hole " + rule.operands[i]);
            if (arg->second != rule.op->operands[i])
                error(rule, "operand type mismatch for " + rule.operands[i]);
        }
    return types;
}

Value evaluate(const Term& term, const Input& input)
{
    std::vector<Value> args;
    args.reserve(term->args.size());
    for (const auto& child : term->args)
        args.push_back(evaluate(child, input));
    return term->op->evaluate(input, args);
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

std::string expression(const Term& term, bool cpp)
{
    std::string out(cpp ? term->op->cpp : term->op->name);
    if (cpp && term->op->cpp.starts_with("in."))
        return out;
    out += '(';
    for (std::size_t i = 0; i < term->args.size(); ++i)
    {
        if (i)
            out += ", ";
        out += expression(term->args[i], cpp);
    }
    return out + ')';
}

Outcome<Term> solve(const Spec& spec)
{
    const auto types = validate(spec);
    auto type_of = [](const Term& term) { return term->op->result; };
    synth::grammar::Grammar<Term, Type, decltype(type_of), std::equal_to<Type>>
        grammar(type_of, {}, types.size());
    std::map<std::string, synth::grammar::HoleId> holes;
    for (const auto& [name, type] : types)
        holes.emplace(name, grammar.add_hole(type));

    using Key = std::pair<std::string_view, std::vector<std::size_t>>;
    std::map<Key, std::size_t> identities;
    for (const auto& rule : spec.rules)
    {
        std::vector<synth::grammar::HoleId> operands;
        for (const auto& name : rule.operands)
            operands.push_back(holes.at(name));
        const auto* op = rule.op;
        grammar.add_production(holes.at(rule.hole), std::move(operands),
            [op](const Term& term) -> std::optional<std::vector<Term>>
            {
                if (term->op == op)
                    return term->args;
                return std::nullopt;
            },
            [op, &identities](std::span<const Term> args)
            {
                Key key{op->name, {}};
                std::size_t size = 1;
                for (const auto& arg : args)
                {
                    key.second.push_back(arg->id);
                    size += arg->size;
                }
                const auto it = identities.try_emplace(std::move(key), identities.size()).first;
                return std::make_shared<const Expr>(Expr{
                    op, {args.begin(), args.end()}, it->second, size});
            });
    }
    // Each observed execution is bounded by the candidate node cap and
    // terminates using the finite input supplied by the scenario.
    auto accepts = [&](const Term& term)
    {
        for (const auto& scenario : spec.cases)
            if (execute(term, scenario.input) != scenario.stdout_bytes)
                return false;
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
