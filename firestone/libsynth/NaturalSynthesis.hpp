#ifndef FIRESTONE_LIBSYNTH_NATURAL_SYNTHESIS_HPP
#define FIRESTONE_LIBSYNTH_NATURAL_SYNTHESIS_HPP
#include "InductiveSynth.hpp"
#include <charconv>
#include <set>

namespace libstone::firestone::synth {

struct NaturalProblem {
    Grammar grammar;
    HoleId root;
    std::vector<std::string> input_names;
    std::vector<Example> examples;
};

class NaturalSyntaxError : public std::invalid_argument {
    std::size_t line_;
public:
    NaturalSyntaxError(std::size_t line, std::string message)
        : std::invalid_argument("line " + std::to_string(line) + ": " + message), line_(line) {}
    std::size_t line() const noexcept { return line_; }
};

namespace detail {
inline std::string_view natural_trim(std::string_view x) {
    constexpr std::string_view ws = " \t\r";
    const auto first = x.find_first_not_of(ws);
    if (first == std::string_view::npos) return {};
    return x.substr(first, x.find_last_not_of(ws) - first + 1);
}
inline std::vector<std::string_view> natural_list(std::string_view x, std::size_t line) {
    std::vector<std::string_view> out;
    while (true) {
        const auto i = x.find(',');
        auto item = natural_trim(x.substr(0, i));
        if (item.empty()) throw NaturalSyntaxError(line, "empty list item");
        if (out.size() == 128) throw NaturalSyntaxError(line, "list has more than 128 items");
        out.push_back(item);
        if (i == std::string_view::npos) return out;
        x.remove_prefix(i + 1);
    }
}
inline Sort natural_sort(std::string_view s, std::size_t line) {
    if (s == "Int") return Sort::Int;
    if (s == "Bool") return Sort::Bool;
    throw NaturalSyntaxError(line, "expected Int or Bool");
}
inline Value natural_value(std::string_view s, std::size_t line) {
    if (s == "true" || s == "false") return s == "true";
    if (s.empty()) throw NaturalSyntaxError(line, "missing value");
    std::int64_t val = 0;
    auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), val);
    if (ec != std::errc{} || p != s.data() + s.size())
        throw NaturalSyntaxError(line, "expected a signed 64-bit integer or Boolean");
    return val;
}
inline Op natural_op(std::string_view s, std::size_t line) {
    using Pair = std::pair<std::string_view, Op>;
    for (auto [word, op] : {Pair{"add",Op::Add}, Pair{"subtract",Op::Sub}, Pair{"multiply",Op::Mul},
                          Pair{"equal",Op::Eq}, Pair{"less",Op::Lt}, Pair{"at most",Op::Le},
                          Pair{"not",Op::Not}, Pair{"and",Op::And}, Pair{"or",Op::Or}, Pair{"if",Op::Ite}})
        if (s == word) return op;
    throw NaturalSyntaxError(line, "unknown operator: " + std::string(s));
}
inline bool natural_name(std::string_view s) {
    const auto alpha = [](char c){ return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_'; };
    return !s.empty() && alpha(s.front()) && std::all_of(s.begin(),s.end(),[&](char c){
        return alpha(c) || (c >= '0' && c <= '9');
    });
}
} // namespace detail

// Deliberately controlled English, not a free-form NLP/LLM interface.
inline NaturalProblem parse_natural_problem(std::string_view text) {
    if (text.size() > 65536) throw NaturalSyntaxError(1, "spec exceeds 64 KiB");
    Signature sig;
    std::vector<std::string> names;
    std::optional<Sort> output;
    std::vector<Value> constants;
    std::vector<Op> ops;
    std::vector<Example> rows;
    bool got_inputs = false, got_constants = false, got_ops = false;
    std::size_t line = 0;
    while (!text.empty()) {
        ++line;
        const auto i = text.find('\n');
        auto sentence = detail::natural_trim(text.substr(0,i));
        text = i == std::string_view::npos ? std::string_view{} : text.substr(i+1);
        if (sentence.empty() || sentence.starts_with('#')) continue;
        if (!sentence.ends_with('.')) throw NaturalSyntaxError(line, "expected final period");
        sentence.remove_suffix(1);
        sentence = detail::natural_trim(sentence);
        if (sentence.starts_with("Given ")) {
            if (got_inputs || output || got_constants || got_ops || !rows.empty())
                throw NaturalSyntaxError(line, "Given must be the first directive");
            got_inputs = true;
            const auto body = detail::natural_trim(sentence.substr(6));
            if (body == "no inputs") continue;
            for (auto item : detail::natural_list(body,line)) {
                const auto sep = item.find_first_of(" \t");
                if (sep == std::string_view::npos) throw NaturalSyntaxError(line, "expected type and name");
                auto name = detail::natural_trim(item.substr(sep));
                if (!detail::natural_name(name) ||
                    std::find(names.begin(), names.end(), name) != names.end())
                    throw NaturalSyntaxError(line, "invalid or duplicate parameter name");
                sig.push_back(detail::natural_sort(item.substr(0,sep),line));
                names.emplace_back(name);
            }
        } else if (sentence.starts_with("Return ")) {
            if (!got_inputs || output) throw NaturalSyntaxError(line, "Return must follow Given and occur once");
            output = detail::natural_sort(detail::natural_trim(sentence.substr(7)),line);
        } else if (sentence.starts_with("Allow ")) {
            if (!output || got_ops || !rows.empty())
                throw NaturalSyntaxError(line, "Allow may occur once between Return and the examples");
            got_ops = true;
            auto body = detail::natural_trim(sentence.substr(6));
            if (body == "no operators") continue;
            std::set<Op> seen;
            for (auto item : detail::natural_list(body,line)) {
                auto op = detail::natural_op(item,line);
                if (!seen.insert(op).second) throw NaturalSyntaxError(line, "duplicate operator");
                ops.push_back(op);
            }
        } else if (sentence == "Use no constants" || sentence.starts_with("Use constants ")) {
            if (!output || got_constants || !rows.empty())
                throw NaturalSyntaxError(line, "Use constants may occur once between Return and the examples");
            got_constants = true;
            if (sentence == "Use no constants") continue;
            std::set<Value> seen;
            for (auto item : detail::natural_list(sentence.substr(14),line)) {
                auto v = detail::natural_value(item,line);
                if (!seen.insert(v).second) throw NaturalSyntaxError(line, "duplicate constant");
                constants.push_back(v);
            }
        } else if (sentence.starts_with("For ")) {
            if (!output) throw NaturalSyntaxError(line, "For requires Given and Return");
            const auto split = sentence.rfind(',');
            if (split == std::string_view::npos) throw NaturalSyntaxError(line, "expected comma followed by expect");
            auto expected = detail::natural_trim(sentence.substr(split + 1));
            const auto separator = expected.find_first_of(" \t");
            if (separator == std::string_view::npos || expected.substr(0, separator) != "expect")
                throw NaturalSyntaxError(line, "expected comma followed by expect");
            Inputs values;
            auto xs = detail::natural_trim(sentence.substr(4, split - 4));
            if (xs != "no inputs")
                for (auto item : detail::natural_list(xs,line)) values.push_back(detail::natural_value(item,line));
            auto v = detail::natural_value(detail::natural_trim(expected.substr(separator)), line);
            if (!conforms(values,sig) || sort_of(v) != *output)
                throw NaturalSyntaxError(line, "example does not match the declared signature");
            if (rows.size() == 1024) throw NaturalSyntaxError(line, "too many examples");
            rows.push_back({std::move(values),v});
        } else {
            throw NaturalSyntaxError(line, "expected Given, Return, Allow, Use constants or For");
        }
    }
    if (!got_inputs || !output || rows.empty())
        throw NaturalSyntaxError(line ? line : 1, "need Given, Return and at least one For example");

    Grammar g(sig);
    const auto integer = g.add_hole("Integer",Sort::Int), boolean = g.add_hole("Boolean",Sort::Bool);
    auto hole = [&](Sort s){ return s == Sort::Int ? integer : boolean; };
    for (std::size_t i = 0; i < sig.size(); ++i) g.add_leaf(hole(sig[i]), Expr::input(i,sig[i]));
    for (auto v : constants) g.add_leaf(hole(sort_of(v)), Expr::literal(v));
    for (auto op : ops) {
        if (op == Op::Ite) {
            g.add_rule(integer,op,{boolean,integer,integer});
            g.add_rule(boolean,op,{boolean,boolean,boolean});
        } else if (op == Op::Eq) {
            g.add_rule(boolean,op,{integer,integer});
            g.add_rule(boolean,op,{boolean,boolean});
        } else if (op == Op::Not) g.add_rule(boolean,op,{boolean});
        else if (op == Op::And || op == Op::Or) g.add_rule(boolean,op,{boolean,boolean});
        else if (op == Op::Lt || op == Op::Le) g.add_rule(boolean,op,{integer,integer});
        else g.add_rule(integer,op,{integer,integer});
    }
    return {std::move(g), hole(*output), std::move(names), std::move(rows)};
}

inline SearchResult synthesize_natural(std::string_view text, SearchBudget budget = {},
                                       Strategy strategy = Strategy::BottomUp) {
    auto p = parse_natural_problem(text);
    return synthesize_examples(p.grammar, p.root, p.examples, budget, strategy);
}

} // namespace libstone::firestone::synth
#endif
