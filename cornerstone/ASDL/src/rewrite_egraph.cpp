#include <asdl/rewrite.hpp>

// ASDL's rewrite term API is the only public dependency. EquinoxNG's optional
// DSLUtils integration is unrelated to this provider and is deliberately off.
#ifndef EQUINOXNG_DISABLE_DSLUTILS
#define EQUINOXNG_DISABLE_DSLUTILS
#endif
#include <EquinoxNG.hpp>

#include <limits>
#include <set>
#include <stdexcept>

namespace asdl::rewrite {
namespace {
namespace eq = equinoxng;
constexpr auto head_prefix = "head:";
constexpr auto empty_head = "empty-list";

// Distinguish literal atoms from headed lists even when their spellings are
// identical, and distinguish () from (""). All symbols/literals are strings;
// no lossy interpretation of integers or floating-point representations.
enum class Mode { concrete, lhs, rhs };
using Variables = std::set<std::string>;

void charge(std::size_t& left) {
    if (!left) throw std::runtime_error("ASDL e-graph term node budget exceeded");
    --left;
}
void check_depth(std::size_t depth, const Limits& limits) {
    if (depth > limits.depth) throw std::runtime_error("ASDL e-graph term depth budget exceeded");
}
void check_atom(const Term& term) {
    if (term.list || !term.children.empty())
        throw std::invalid_argument("ASDL e-graph requires fixed atom list heads");
}
bool variable(const std::string& atom) {
    return !atom.empty() && atom.front() == '?';
}

eq::Term encode(const Term& term, Mode mode, Variables& variables,
                const Limits& limits, std::size_t& left, std::size_t depth = 1) {
    check_depth(depth, limits);
    charge(left);
    if (!term.list) {
        check_atom(term);
        if (mode != Mode::concrete && variable(term.atom)) {
            if (term.atom.size() == 1) throw std::invalid_argument("empty ASDL e-graph variable");
            if (mode == Mode::lhs) variables.insert(term.atom);
            else if (!variables.contains(term.atom))
                throw std::invalid_argument("unbound ASDL e-graph replacement variable: " + term.atom);
            return eq::Term::var(term.atom);
        }
        return eq::Term::lit(eq::Literal(term.atom));
    }
    if (!term.atom.empty()) throw std::invalid_argument("ASDL e-graph list has atom payload");
    if (term.children.empty()) return eq::Term::op(empty_head);
    const auto& head = term.children.front();
    check_depth(depth + 1, limits);
    charge(left);
    check_atom(head);
    if (mode != Mode::concrete && variable(head.atom))
        throw std::invalid_argument("ASDL e-graph pattern head cannot be a variable");
    std::vector<eq::Term> children;
    if (term.children.size() - 1 > left)
        throw std::runtime_error("ASDL e-graph term node budget exceeded");
    children.reserve(term.children.size() - 1);
    for (std::size_t i = 1; i < term.children.size(); ++i)
        children.push_back(encode(term.children[i], mode, variables, limits, left, depth + 1));
    return eq::Term::op(std::string(head_prefix) + head.atom, std::move(children));
}

// Cost is exactly the number of ASDL Term objects after decoding (including
// list heads). The positive cost of a compound term avoids cyclic extraction.
struct Cost {
    using cost_type = std::size_t;
    cost_type literal_cost(const eq::Literal&) const noexcept { return 1; }
    cost_type symbol_cost(const eq::Symbol& symbol, std::size_t) const noexcept {
        return symbol.name == empty_head ? 1 : 2;
    }
};

Term decode(const eq::Term& term, const Limits& limits, std::size_t& left, std::size_t depth = 1) {
    check_depth(depth, limits);
    charge(left);
    if (term.is_lit()) return {std::get<std::string>(term.as_lit().value), {}, false};
    if (!term.is_node()) throw std::logic_error("unexpected variable in ASDL e-graph extraction");
    const auto& node = term.as_node();
    if (node.op.name == empty_head && node.children.empty()) return {{}, {}, true};
    if (!node.op.name.starts_with(head_prefix))
        throw std::logic_error("unknown ASDL e-graph operator");
    Term result{{}, {}, true};
    result.children.reserve(node.children.size() + 1);
    check_depth(depth + 1, limits);
    charge(left);
    result.children.push_back({node.op.name.substr(std::char_traits<char>::length(head_prefix)), {}, false});
    for (const auto& child : node.children)
        result.children.push_back(decode(child, limits, left, depth + 1));
    return result;
}

// Instantiate an EquinoxNG rule using actual e-classes rather than expanding
// concrete substitutions. A node observer bounds every unique enode insertion.
eq::EClassId instantiate(eq::EGraph& graph, const eq::Term& rhs, const eq::Subst& bindings) {
    if (rhs.is_var()) return graph.find(bindings.at(rhs.as_var().name));
    if (rhs.is_lit()) return graph.add_node(eq::ENode(rhs.as_lit()));
    const auto& node = rhs.as_node();
    std::vector<eq::EClassId> children;
    children.reserve(node.children.size());
    for (const auto& child : node.children) children.push_back(instantiate(graph, child, bindings));
    return graph.add_node(eq::ENode(node.op, std::move(children)));
}
} // namespace

Term egraph(const Term& root, const std::vector<Rule>& rules, Limits limits) {
    if (!limits.nodes || limits.nodes >= std::numeric_limits<std::uint32_t>::max() ||
        !limits.depth || limits.depth > 256)
        throw std::invalid_argument("invalid ASDL e-graph node/depth limits");
    std::size_t left = limits.nodes;
    Variables variables;
    auto initial = encode(root, Mode::concrete, variables, limits, left);
    // Validate the entire rule bank before touching the e-graph. The rule bank
    // and input term have independent node budgets, both using limits.nodes.
    left = limits.nodes;
    std::vector<eq::RewriteRule> bank;
    for (const auto& rule : rules) {
        variables.clear();
        auto lhs = encode(rule.pattern, Mode::lhs, variables, limits, left);
        auto rhs = encode(rule.replacement, Mode::rhs, variables, limits, left);
        bank.emplace_back("asdl_" + std::to_string(bank.size()), std::move(lhs), std::move(rhs));
    }
    if (bank.empty() || !limits.rounds) return root;

    eq::EGraph graph;
    std::size_t work = limits.steps;
    auto checkpoint = [&]() {
        if (!work) return true;
        --work;
        return false;
    };
    graph.set_interrupt(checkpoint);
    graph.set_observers([&](eq::ENodeId, eq::EClassId, const eq::ENode&) {
        if (graph.num_enodes() > limits.nodes) throw eq::NodeLimitExceeded{};
    }, [&](eq::EClassId, eq::EClassId, eq::EClassId,
           std::optional<eq::ENodeId>, std::optional<eq::ENodeId>) {
        if (checkpoint()) throw eq::OperationInterrupted{};
    });
    try {
        const auto start = graph.add(initial);
        for (std::size_t round = 0; round < limits.rounds; ++round) {
            const auto prior_nodes = graph.num_enodes();
            const auto prior_unions = graph.stats().unions_performed;
            for (const auto& rule : bank) {
                // Match over a fixed snapshot of classes; RHS nodes discovered
                // this round are not recursively rematched within this rule.
                // Rebuild after each rule to ensure congruence matching sees
                // all merges from previous rules. Stable numeric order gives
                // deterministic tie-breaking in EquinoxNG's extractor.
                const auto count = graph.num_classes();
                std::vector<std::pair<eq::EClassId, eq::Subst>> pending;
                for (std::uint32_t i = 0; i < count; ++i) {
                    if (checkpoint()) throw eq::OperationInterrupted{};
                    const eq::EClassId id{i};
                    if (graph.find(id) != id) continue;
                    auto matches = graph.match(rule.lhs, id);
                    for (auto& match : matches) {
                        if (checkpoint()) throw eq::OperationInterrupted{};
                        pending.emplace_back(id, std::move(match));
                    }
                }
                for (const auto& [id, match] : pending) {
                    if (checkpoint()) throw eq::OperationInterrupted{};
                    const auto rhs = instantiate(graph, rule.rhs, match);
                    graph.merge(id, rhs);
                }
                graph.rebuild();
            }
            if (graph.num_enodes() == prior_nodes && graph.stats().unions_performed == prior_unions) break;
        }
        // Bounded integral costs guard expansion of shared subexpressions.
        const auto best = graph.extract(start, Cost{}, limits.nodes);
        if (best.cost == std::numeric_limits<std::size_t>::max())
            throw std::runtime_error("no finite ASDL e-graph extraction under node budget");
        left = limits.nodes;
        return decode(best.term, limits, left);
    } catch (const eq::OperationInterrupted&) {
        throw std::runtime_error("ASDL e-graph work budget exceeded");
    } catch (const eq::NodeLimitExceeded&) {
        throw std::runtime_error("ASDL e-graph enode budget exceeded");
    }
}
} // namespace asdl::rewrite
