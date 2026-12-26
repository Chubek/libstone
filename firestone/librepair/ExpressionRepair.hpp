#pragma once
#include "Common.hpp"
#include "../libsema/OverflowCheck.hpp"
#include <set>
#include <variant>

namespace firestone::repair {
using Scalar = std::variant<std::int64_t, bool>;
enum class ScalarType { Integer, Boolean };
inline ScalarType scalar_type(const Scalar& value) {
    return std::holds_alternative<std::int64_t>(value) ? ScalarType::Integer : ScalarType::Boolean;
}
struct ExpressionVariable { std::string name; ScalarType type; };
struct ExpressionExample { std::vector<Scalar> inputs; Scalar expected; };
struct ExpressionTask {
    std::vector<ExpressionVariable> variables;
    std::vector<ExpressionExample> examples;
    std::vector<Scalar> constants{std::int64_t{0}, std::int64_t{1}, false, true};
    std::vector<ir::Opcode> operators{ir::Opcode::Add, ir::Opcode::Sub, ir::Opcode::Mul, ir::Opcode::Neg,
        ir::Opcode::Lt, ir::Opcode::Le, ir::Opcode::Gt, ir::Opcode::Ge, ir::Opcode::Eq, ir::Opcode::Ne,
        ir::Opcode::And, ir::Opcode::Or, ir::Opcode::Not, ir::Opcode::Select};
    std::size_t maximum_nodes = 7;
    bool prune_observationally_equivalent = true;
};
struct Expression {
    std::string text;
    ScalarType type = ScalarType::Integer;
    std::size_t nodes = 0, depth = 0;
    std::vector<Scalar> observations;
};
inline bool identifier(std::string_view text) {
    auto letter = [](unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; };
    if (text.empty() || !letter(static_cast<unsigned char>(text.front())) || text == "true" || text == "false") return false;
    for (unsigned char c : text) if (!letter(c) && !(c >= '0' && c <= '9')) return false;
    return true;
}
inline std::string scalar_text(const Scalar& value) {
    if (auto integer = std::get_if<std::int64_t>(&value)) {
        if (*integer == std::numeric_limits<std::int64_t>::min()) return "(-9223372036854775807 - 1)";
        return std::to_string(*integer);
    }
    return std::get<bool>(value) ? "true" : "false";
}
namespace detail {
inline unsigned arity(ir::Opcode op) {
    using O = ir::Opcode;
    switch (op) {
    case O::Neg: case O::Not: return 1;
    case O::Select: return 3;
    case O::Add: case O::Sub: case O::Mul: case O::Div: case O::Mod: case O::Eq: case O::Ne:
    case O::Lt: case O::Le: case O::Gt: case O::Ge: case O::And: case O::Or: return 2;
    default: return 0;
    }
}
inline const char* spelling(ir::Opcode op) {
    using O = ir::Opcode;
    switch (op) {
    case O::Add: return "+"; case O::Sub: return "-"; case O::Mul: return "*"; case O::Div: return "/";
    case O::Mod: return "%"; case O::Eq: return "=="; case O::Ne: return "!="; case O::Lt: return "<";
    case O::Le: return "<="; case O::Gt: return ">"; case O::Ge: return ">="; case O::And: return "&&";
    case O::Or: return "||"; case O::Neg: return "-"; case O::Not: return "!"; default: return "";
    }
}
inline std::optional<Scalar> evaluate(ir::Opcode op, const Scalar& x, const Scalar* y, const Scalar* z) {
    using O = ir::Opcode;
    const auto* a = std::get_if<std::int64_t>(&x);
    const auto* b = y ? std::get_if<std::int64_t>(y) : nullptr;
    if (op == O::Select) {
        if (!y || !z || !std::holds_alternative<bool>(x) || y->index() != z->index()) return {};
        return std::get<bool>(x) ? *y : *z;
    }
    if (op == O::Not) {
        if (auto boolean = std::get_if<bool>(&x)) return Scalar{!*boolean};
        return {};
    }
    if (op == O::Neg) {
        if (!a) return {};
        auto checked = sema::checked_integer(op, *a);
        return checked ? std::optional<Scalar>{Scalar{*checked.value}} : std::nullopt;
    }
    if (!y || x.index() != y->index()) return {};
    if (op == O::Eq) return Scalar{x == *y};
    if (op == O::Ne) return Scalar{x != *y};
    if (op == O::And || op == O::Or) {
        if (!std::holds_alternative<bool>(x)) return {};
        auto first = std::get<bool>(x), second = std::get<bool>(*y);
        return Scalar{op == O::And ? first && second : first || second};
    }
    if (!a || !b) return {};
    switch (op) {
    case O::Lt: return Scalar{*a < *b}; case O::Le: return Scalar{*a <= *b};
    case O::Gt: return Scalar{*a > *b}; case O::Ge: return Scalar{*a >= *b};
    default: {
        auto checked = sema::checked_integer(op, *a, *b);
        return checked ? std::optional<Scalar>{Scalar{*checked.value}} : std::nullopt;
    }
    }
}
// Bottom-up, smallest-AST-first enumeration of typed, total-on-examples
// expressions. Integer arithmetic is checked signed i64; any example trap
// discards the expression. Observational pruning is optional; when enabled,
// retain only the cheapest expression for each sample vector AND depth
// (a deeper cheap expression must not hide a shallower usable one).
inline SearchReport<Expression> search_expressions(const ExpressionTask& task, SearchLimits limits,
                                                    std::string_view unchanged = {}) {
    if (task.examples.empty()) throw std::invalid_argument("expression repair needs examples");
    std::set<std::string> names;
    for (const auto& variable : task.variables)
        if (!identifier(variable.name) || !names.insert(variable.name).second) throw std::invalid_argument("invalid expression variable");
    const auto result_type = scalar_type(task.examples.front().expected);
    std::vector<Scalar> expected;
    for (const auto& example : task.examples) {
        if (example.inputs.size() != task.variables.size() || scalar_type(example.expected) != result_type)
            throw std::invalid_argument("inconsistent example signature");
        for (std::size_t i = 0; i < example.inputs.size(); ++i)
            if (scalar_type(example.inputs[i]) != task.variables[i].type) throw std::invalid_argument("inconsistent example input type");
        expected.push_back(example.expected);
    }
    std::set<ir::Opcode> ops;
    for (auto op : task.operators) {
        if (!detail::arity(op)) throw std::invalid_argument("unsupported expression operator");
        ops.insert(op);
    }
    SearchReport<Expression> out;
    const auto maximum_nodes = std::min(task.maximum_nodes, limits.maximum_cost);
    if (!limits.maximum_work || !limits.maximum_states || !limits.maximum_results) {
        out.status = SearchStatus::Limit; return out;
    }
    if (!maximum_nodes || !limits.maximum_depth) return out;
    std::vector<std::vector<Expression>> levels(2);
    std::set<std::tuple<ScalarType, std::size_t, std::vector<Scalar>, std::string>> observations;
    std::set<std::string> syntax;
    bool limited = false;
    auto charge = [&]() {
        auto consumed = consume(out.work, limits.maximum_work, saturated_add(task.examples.size(), 1));
        if (!consumed) limited = true;
        return consumed;
    };
    auto add = [&](Expression expression) {
        if (expression.depth > limits.maximum_depth) return;
        if (syntax.count(expression.text)) return;
        if (task.prune_observationally_equivalent) {
            // A subtree whose spelling occurs in the old source can make
            // its parent an exact no-op. Do not let it hide a different
            // spelling with the same observations.
            auto source_fragment = unchanged.find(expression.text) != std::string_view::npos ?
                                   expression.text : std::string{};
            if (!observations.emplace(expression.type, expression.depth, expression.observations,
                                      std::move(source_fragment)).second) return;
        }
        if (!consume(out.states, limits.maximum_states)) { limited = true; return; }
        syntax.insert(expression.text);
        const bool matches = expression.text != unchanged &&
                             expression.type == result_type && expression.observations == expected;
        if (matches) {
            if (out.results.size() >= limits.maximum_results) { limited = true; return; }
            out.results.push_back(expression);
        }
        levels[expression.nodes].push_back(std::move(expression));
    };
    for (std::size_t i = 0; i < task.variables.size() && !limited; ++i) {
        if (!charge()) break;
        Expression e{task.variables[i].name, task.variables[i].type, 1, 1, {}};
        for (const auto& example : task.examples) e.observations.push_back(example.inputs[i]);
        add(std::move(e));
    }
    for (const auto& constant : task.constants) {
        if (limited || !charge()) break;
        add({scalar_text(constant), scalar_type(constant), 1, 1, std::vector<Scalar>(expected.size(), constant)});
    }
    auto build = [&](ir::Opcode op, const Expression& a, const Expression* b, const Expression* c, std::size_t nodes) {
        if (limited || !charge()) return;
        auto depth = 1 + std::max({a.depth, b ? b->depth : 0u, c ? c->depth : 0u});
        if (depth > limits.maximum_depth) return;
        Expression e; e.nodes = nodes; e.depth = depth;
        if (c) e.text = "(" + a.text + " ? " + b->text + " : " + c->text + ")";
        else if (b) e.text = "(" + a.text + " " + detail::spelling(op) + " " + b->text + ")";
        else e.text = "(" + std::string(detail::spelling(op)) + "(" + a.text + "))";
        for (std::size_t i = 0; i < expected.size(); ++i) {
            auto value = detail::evaluate(op, a.observations[i], b ? &b->observations[i] : nullptr,
                                          c ? &c->observations[i] : nullptr);
            if (!value) return;
            e.observations.push_back(*value);
        }
        e.type = scalar_type(e.observations.front());
        add(std::move(e));
    };
    for (std::size_t n = 2; n <= maximum_nodes && !limited && out.results.empty(); ++n) {
        levels.emplace_back();
        // Bound bookkeeping even for grammars with no productive terms.
        if (!consume(out.work, limits.maximum_work)) { limited = true; break; }
        for (auto op : ops) {
            if (limited || !consume(out.work, limits.maximum_work)) { limited = true; break; }
            auto arity = detail::arity(op);
            if (arity == 1) {
                for (const auto& a : levels[n - 1]) { build(op, a, nullptr, nullptr, n); if (limited) break; }
            } else if (arity == 2) {
                for (std::size_t i = 1; i < n - 1 && !limited; ++i) {
                    if (!consume(out.work, limits.maximum_work)) { limited = true; break; }
                    if (levels[n - 1 - i].empty()) continue;
                    for (const auto& a : levels[i]) {
                        for (const auto& b : levels[n - 1 - i]) { build(op, a, &b, nullptr, n); if (limited) break; }
                        if (limited) break;
                    }
                }
            } else {
                for (std::size_t i = 1; i < n - 2 && !limited; ++i) {
                    for (std::size_t j = 1; j < n - 1 - i && !limited; ++j) {
                        if (!consume(out.work, limits.maximum_work)) { limited = true; break; }
                        if (levels[j].empty() || levels[n - 1 - i - j].empty()) continue;
                        for (const auto& a : levels[i]) {
                            for (const auto& b : levels[j]) {
                                for (const auto& c : levels[n - 1 - i - j]) { build(op, a, &b, &c, n); if (limited) break; }
                                if (limited) break;
                            }
                            if (limited) break;
                        }
                    }
                }
            }
        }
        if (n == maximum_nodes) break; // avoid overflow at size_t maximum
    }
    out.status = limited ? SearchStatus::Limit : out.results.empty() ? SearchStatus::Exhausted : SearchStatus::Found;
    return out;
}
} // namespace detail

inline SearchReport<Expression> synthesize_expression(const ExpressionTask& task, SearchLimits limits = {}) {
    return detail::search_expressions(task, limits);
}
struct ExpressionRepairTask { diag::SourceSpan span; ExpressionTask expression; };
using ExpressionTaskFactory = std::function<std::optional<ExpressionRepairTask>(const diag::SourceManager&, const diag::Diagnostic&)>;
inline diag::RepairProvider expression_provider(ExpressionTaskFactory factory, SearchLimits limits = {}) {
    if (!factory) throw std::invalid_argument("missing expression repair task factory");
    return [factory = std::move(factory), limits](const auto& sources, const auto& diagnostic, std::size_t remaining) {
        std::vector<diag::RepairCandidate> results;
        if (!remaining) return results;
        auto task = factory(sources, diagnostic);
        if (!task || !sources.valid(task->span)) return results;
        auto report = detail::search_expressions(task->expression, provider_limits(limits, remaining), sources.slice(task->span));
        for (auto& expression : report.results)
            results.push_back(make_candidate(sources, task->span, std::move(expression.text),
                "expression:" + std::to_string(results.size()), "example-directed expression replacement", expression.nodes));
        return results;
    };
}
} // namespace firestone::repair
