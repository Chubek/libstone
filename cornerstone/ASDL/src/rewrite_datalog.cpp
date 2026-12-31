#include <asdl/rewrite.hpp>
#include "novostone/Datalog/Datalog.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <functional>
#include <map>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace asdl::rewrite {
namespace {
namespace dl = novostone::datalog;
using Id = std::int64_t;

[[noreturn]] void reject(const std::string& message) {
    throw std::invalid_argument("ASDL Datalog: " + message);
}

const std::string& atom(const Term& term) {
    if (term.list || !term.children.empty()) reject("expected atom");
    return term.atom;
}

bool is_form(const Term& term, std::string_view name) {
    return term.list && !term.children.empty() &&
           !term.children.front().list && term.children.front().atom == name;
}

void expect_list(const Term& term, std::size_t min_size) {
    if (!term.list || term.children.size() < min_size)
        reject("expected list with at least " + std::to_string(min_size) + " elements");
}

// Keep variable/constant distinctions unambiguous even if sfsexp exposes
// quoted and unquoted symbols through the same atom representation.
dl::Term dl_term(const Term& term) {
    if (is_form(term, "symbol") && term.children.size() == 2)
        return dl::Term::constant(atom(term.children[1]));
    if (is_form(term, "integer") && term.children.size() == 2) {
        const auto& text = atom(term.children[1]);
        Id n{};
        auto result = std::from_chars(text.data(), text.data() + text.size(), n);
        if (result.ec != std::errc{} || result.ptr != text.data() + text.size())
            reject("invalid signed 64-bit integer: " + text);
        return dl::Term::constant(n);
    }
    const auto& text = atom(term);
    if (text == "_") return dl::Term::any();
    if (!text.empty() && text[0] == '?') {
        if (text.size() == 1) reject("empty variable name");
        return dl::Term::var(text.substr(1));
    }
    std::size_t digits = (!text.empty() && text[0] == '-') ? 1 : 0;
    if (digits < text.size() &&
        std::all_of(text.begin() + static_cast<std::ptrdiff_t>(digits), text.end(),
                    [](unsigned char ch) { return ch >= '0' && ch <= '9'; })) {
        Id n{};
        auto result = std::from_chars(text.data(), text.data() + text.size(), n);
        if (result.ec != std::errc{} || result.ptr != text.data() + text.size())
            reject("integer outside signed 64-bit range: " + text);
        return dl::Term::constant(n);
    }
    return dl::Term::constant(text);
}

dl::Atom dl_atom(const Term& term, bool allow_negation) {
    expect_list(term, 1);
    if (is_form(term, "not")) {
        if (!allow_negation || term.children.size() != 2) reject("invalid negation");
        auto result = dl_atom(term.children[1], false);
        result.negated = true;
        return result;
    }
    if (term.children.size() > 257) reject("atom arity exceeds 256");
    dl::Atom result{atom(term.children.front()), {}, false};
    for (std::size_t i = 1; i < term.children.size(); ++i)
        result.terms.push_back(dl_term(term.children[i]));
    return result;
}

struct Environment {
    dl::Program program;
    dl::Facts facts;
    std::vector<const Term*> terms;
    std::vector<std::vector<Id>> children;
    std::size_t fact_count = 0;
    std::size_t fact_limit;
    Limits limits;

    explicit Environment(Limits requested)
        : fact_limit(requested.nodes * 8), limits(requested) {
        using T = dl::Type;
        program.declare("node", {T::Integer, T::Symbol});
        program.declare("atom", {T::Integer, T::Symbol});
        program.declare("child", {T::Integer, T::Integer, T::Integer});
        program.declare("head", {T::Integer, T::Symbol});
        program.declare("size", {T::Integer, T::Integer});
        program.declare("root", {T::Integer});
        program.declare("ast", {T::Integer, T::Symbol, T::Symbol, T::Symbol});
        program.declare("field", {T::Integer, T::Symbol, T::Integer});
        program.declare("integer", {T::Integer, T::Integer});
        program.declare("replace", {T::Integer, T::Integer}, true);
    }

    void add_fact(std::string name, dl::Tuple values) {
        program.validate_fact(name, values);
        auto& table = facts[std::move(name)];
        if (table.count(values)) return;
        if (fact_count >= fact_limit)
            throw dl::BudgetExceeded("ASDL Datalog fact budget exceeded");
        table.insert(std::move(values));
        ++fact_count;
    }

    Id export_term(const Term& term, std::size_t depth) {
        if (terms.size() >= limits.nodes || depth > limits.depth)
            throw dl::BudgetExceeded("ASDL Datalog input tree budget exceeded");
        if ((!term.list && !term.children.empty()) || (term.list && !term.atom.empty()))
            reject("malformed input term");
        const auto id = static_cast<Id>(terms.size());
        terms.push_back(&term);
        children.emplace_back();
        add_fact("node", {id, std::string(term.list ? "list" : "atom")});
        add_fact("size", {id, static_cast<Id>(term.children.size())});
        if (!term.list) {
            add_fact("atom", {id, term.atom});
        } else {
            if (!term.children.empty() && !term.children.front().list)
                add_fact("head", {id, term.children.front().atom});
            for (std::size_t i = 0; i < term.children.size(); ++i) {
                const auto child = export_term(term.children[i], depth + 1);
                children[static_cast<std::size_t>(id)].push_back(child);
                add_fact("child", {id, static_cast<Id>(i), child});
            }
        }
        // Optional relational views of the canonical typed-AST encoding.
        // Unrecognized generic terms still have the ordinary term facts.
        if (is_form(term, "node") && term.children.size() >= 4 &&
            !term.children[1].list && !term.children[2].list && !term.children[3].list) {
            const bool canonical = std::all_of(term.children.begin() + 4, term.children.end(),
                [](const Term& field) {
                    return is_form(field, "field") && field.children.size() == 3 &&
                           !field.children[1].list;
                });
            if (canonical) {
                add_fact("ast", {id, term.children[1].atom,
                                 term.children[2].atom, term.children[3].atom});
                for (std::size_t i = 4; i < term.children.size(); ++i) {
                    const auto field_id = children[static_cast<std::size_t>(id)][i];
                    const auto value_id = children[static_cast<std::size_t>(field_id)][2];
                    add_fact("field", {id, term.children[i].children[1].atom, value_id});
                }
            }
        }
        if (is_form(term, "int") && term.children.size() == 2 && !term.children[1].list) {
            const auto& text = term.children[1].atom;
            Id n{};
            auto result = std::from_chars(text.data(), text.data() + text.size(), n);
            if (result.ec == std::errc{} && result.ptr == text.data() + text.size())
                add_fact("integer", {id, n});
        }
        return id;
    }

    void load(const Term& source) {
        if (!is_form(source, "datalog")) reject("expected (datalog ...) program");
        if (source.children.size() - 1 > std::min<std::size_t>(limits.steps, 10000))
            throw dl::BudgetExceeded("ASDL Datalog statement budget exceeded");
        std::map<std::string, bool> declarations;
        // Declarations may follow their uses, just as in Novostone's text parser.
        for (std::size_t i = 1; i < source.children.size(); ++i) {
            const auto& statement = source.children[i];
            if (!is_form(statement, "decl") && !is_form(statement, "input")) continue;
            expect_list(statement, 2);
            if (statement.children.size() > 258) reject("relation arity exceeds 256");
            std::string name = atom(statement.children[1]);
            std::vector<dl::Type> columns;
            for (std::size_t j = 2; j < statement.children.size(); ++j) {
                const auto& ty = atom(statement.children[j]);
                if (ty == "integer") columns.push_back(dl::Type::Integer);
                else if (ty == "symbol") columns.push_back(dl::Type::Symbol);
                else reject("unknown Datalog type: " + ty);
            }
            bool derived = is_form(statement, "decl");
            program.declare(name, std::move(columns), derived);
            declarations.emplace(std::move(name), derived);
        }
        for (std::size_t i = 1; i < source.children.size(); ++i) {
            const auto& statement = source.children[i];
            if (is_form(statement, "decl") || is_form(statement, "input")) continue;
            if (is_form(statement, "fact")) {
                if (statement.children.size() != 2) reject("fact expects one atom");
                auto value = dl_atom(statement.children[1], false);
                auto found = declarations.find(value.relation);
                if (found == declarations.end() || found->second)
                    reject("fact must target explicitly declared input relation: " + value.relation);
                dl::Tuple row;
                for (auto& t : value.terms) {
                    if (t.kind != dl::Term::Kind::Constant) reject("fact requires constants");
                    row.push_back(std::move(t.value));
                }
                add_fact(std::move(value.relation), std::move(row));
            } else if (is_form(statement, "rule")) {
                expect_list(statement, 2);
                if (statement.children.size() > 258) reject("rule body exceeds 256 atoms");
                dl::Rule rule{dl_atom(statement.children[1], false), {}, {}};
                for (std::size_t j = 2; j < statement.children.size(); ++j) {
                    const auto& body = statement.children[j];
                    if (is_form(body, "@smt") || is_form(body, "@exists")) {
                        expect_list(body, 3);
                        dl::SmtGuard guard{print(body.children[1], limits), {},
                                           is_form(body, "@exists")};
                        for (std::size_t k = 2; k < body.children.size(); ++k)
                            guard.arguments.push_back(dl_term(body.children[k]));
                        rule.guards.push_back(std::move(guard));
                    } else {
                        rule.body.push_back(dl_atom(body, true));
                    }
                }
                program.validate_rule(rule);
                program.add(std::move(rule));
            } else {
                reject("expected decl, input, fact, or rule");
            }
        }
        program.validate();
    }

    Term apply(const dl::Relation& rows) const {
        auto check_id = [&](Id id) {
            if (id < 0 || static_cast<std::uint64_t>(id) >= terms.size())
                reject("rewrite refers to unknown term id");
        };
        std::map<Id, Id> replacements;
        for (const auto& row : rows) {
            const auto old_id = std::get<Id>(row[0]);
            const auto new_id = std::get<Id>(row[1]);
            check_id(old_id);
            check_id(new_id);
            // Identity is a proposal too: reject ambiguous rows even if one
            // destination happens to be the original term.
            auto [prev, inserted] = replacements.emplace(old_id, new_id);
            if (!inserted && prev->second != new_id)
                reject("conflicting replacements for term " + std::to_string(old_id));
        }

        // Every proposed substitution must be finite, including one hidden by
        // an ancestor replacement. Check the entire term-reference graph.
        std::vector<unsigned char> mark(terms.size());
        std::size_t traversal_work = 0;
        std::function<void(Id, std::size_t)> visit = [&](Id id, std::size_t depth) {
            if (depth > limits.depth || traversal_work >= limits.steps)
                throw dl::BudgetExceeded("ASDL Datalog replacement graph budget exceeded");
            ++traversal_work;
            auto& state = mark[static_cast<std::size_t>(id)];
            if (state == 1) reject("cyclic replacement graph");
            if (state == 2) return;
            state = 1;
            auto replacement = replacements.find(id);
            if (replacement != replacements.end() && replacement->second != id)
                visit(replacement->second, depth + 1);
            else
                for (auto child : children[static_cast<std::size_t>(id)])
                    visit(child, depth + 1);
            state = 2;
        };
        for (std::size_t i = 0; i < terms.size(); ++i)
            if (mark[i] == 0) visit(static_cast<Id>(i), 1);

        std::size_t output_nodes = 0, output_bytes = 0;
        std::function<Term(Id, std::size_t, std::size_t)> build =
            [&](Id id, std::size_t depth, std::size_t hops) -> Term {
            if (depth > limits.depth || hops > limits.depth ||
                traversal_work >= limits.steps)
                throw dl::BudgetExceeded("ASDL Datalog output work/depth budget exceeded");
            ++traversal_work;
            if (auto replacement = replacements.find(id);
                replacement != replacements.end() && replacement->second != id)
                return build(replacement->second, depth, hops + 1);
            if (output_nodes >= limits.nodes)
                throw dl::BudgetExceeded("ASDL Datalog output node budget exceeded");
            ++output_nodes;
            const auto index = static_cast<std::size_t>(id);
            const auto term_bytes = terms[index]->atom.size() + children[index].size() + 2;
            if (term_bytes > 8 * 1024 * 1024 - output_bytes)
                throw dl::BudgetExceeded("ASDL Datalog output byte budget exceeded");
            output_bytes += term_bytes;
            Term term{terms[index]->atom, {}, terms[index]->list};
            for (auto child : children[index])
                term.children.push_back(build(child, depth + 1, hops + 1));
            return term;
        };
        return build(0, 1, 1);
    }
};
} // namespace

Term datalog(const Term& root, std::string_view source, Limits limits) {
    if (limits.nodes == 0 || limits.nodes > 1000000 ||
        limits.depth == 0 || limits.depth > 256 || limits.steps == 0 ||
        limits.steps > 10000000 || limits.rounds == 0 || limits.rounds > 1000)
        reject("invalid node, depth, or step budget");
    if (source.size() > 1024 * 1024)
        throw dl::BudgetExceeded("ASDL Datalog source byte budget exceeded");
    (void)print(root, limits);
    Environment env(limits);
    env.load(parse(source, limits));
    env.add_fact("root", {env.export_term(root, 1)});
    const auto results = env.program.evaluate(
        env.facts, "replace", {env.fact_limit, limits.steps});
    if (results.statistics.rounds > limits.rounds)
        throw dl::BudgetExceeded("ASDL Datalog fixed-point round budget exceeded");
    auto remaining = limits.steps - results.work;
    if (results.rows.size() > remaining)
        throw dl::BudgetExceeded("ASDL Datalog replacement row budget exceeded");
    remaining -= results.rows.size();
    env.limits.steps = remaining;
    return env.apply(results.rows);
}

} // namespace asdl::rewrite
