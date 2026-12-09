// Compile-time Armory services for the s7-hosted qsynth compiler.
#include "../Armory.hpp"
#include "s7.h"
#include <functional>

namespace {
using namespace armory;
std::string arg(s7_pointer args, int n) {
    while (n--) args = s7_cdr(args);
    return s7_string(s7_car(args));
}

SExpr rewrite_tree(const SExpr& term, const std::vector<ERewriteRule>& rules) {
    auto current = term;
    if (!current.is_atom)
        for (auto& child : current.items) child = rewrite_tree(child, rules);
    for (const auto& rule : rules) {
        SExprBindings bindings;
        if (match_sexpr(rule.lhs, current, bindings))
            return substitute_sexpr(rule.rhs, bindings);
    }
    return current;
}

std::string dispatch(const std::string& op, const std::vector<std::string>& a) {
    if (op == "parse") return parse_sexpr(a[0]).dump();
    if (op == "match") {
        SExprBindings bindings;
        if (!match_sexpr(parse_sexpr(a[0]), parse_sexpr(a[1]), bindings)) return "#f";
        std::vector<std::pair<std::string, SExpr>> sorted(bindings.begin(), bindings.end());
        std::sort(sorted.begin(), sorted.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
        std::string out = "(";
        for (const auto& [name, value] : sorted) out += "(" + name + " " + value.dump() + ")";
        return out + ")";
    }
    if (op == "rewrite") {
        auto term = parse_sexpr(a[0]);
        auto rules = sexpr_rules(a[1]);
        // One bottom-up pass, no unbounded fixed-point iteration.
        return rewrite_tree(term, rules).dump();
    }
    if (op == "select") {
        auto db = isa::load(a[0]);
        EGraph graph;
        auto root = graph.add(parse_sexpr(a[2]));
        auto inputs = parse_sexpr(a[3]);
        auto tiles = parse_sexpr(a[4]);
        if (inputs.is_atom || tiles.is_atom) throw std::invalid_argument("inputs and tiles must be lists");
        std::vector<EClassId> ids;
        for (const auto& input : inputs.items) ids.push_back(graph.add(input));
        std::vector<isa::SelectionRule> rules;
        for (const auto& tile : tiles.items) {
            if (tile.is_atom || tile.items.size() != 4 || !tile.items[1].is_atom ||
                tile.items[2].is_atom || !tile.items[3].is_atom)
                throw std::invalid_argument("tile must be (pattern operation (variables...) cost)");
            std::vector<std::string> variables;
            for (const auto& v : tile.items[2].items) {
                if (!v.is_atom || v.quoted) throw std::invalid_argument("tile variable must be an atom");
                variables.push_back(v.text);
            }
            const auto& text = tile.items[3].text;
            size_t cost = 0;
            auto parsed = std::from_chars(text.data(), text.data() + text.size(), cost);
            if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size())
                throw std::invalid_argument("invalid tile cost");
            rules.push_back({tile.items[0].dump(), tile.items[1].text, variables, cost});
        }
        auto report = graph.saturate(sexpr_rules(a[5]));
        const char* stop = report.stop == SaturationStop::Saturated ? "saturated" :
            report.stop == SaturationStop::IterationLimit ? "iteration-limit" :
            report.stop == SaturationStop::NodeLimit ? "node-limit" : "match-limit";
        auto plan = isa::selectInstructions(db, graph, root, a[1], ids, rules);
        std::string out = std::string("(") + stop + " " + std::to_string(plan.cost) + " " + std::to_string(plan.root) + " (";
        for (auto id : ids) out += std::to_string(graph.find(id)) + " ";
        out += ") (";
        for (const auto& ins : plan.instructions) {
            out += "(" + std::to_string(ins.result) + " " + db.operations[ins.operation].name + " (";
            for (auto id : ins.sources) out += std::to_string(id) + " ";
            out += "))";
        }
        return out + "))";
    }
    if (op == "saturate") {
        EGraph graph;
        auto root = graph.add(parse_sexpr(a[0]));
        auto report = graph.saturate(sexpr_rules(a[1]));
        const char* stop = report.stop == SaturationStop::Saturated ? "saturated" :
            report.stop == SaturationStop::IterationLimit ? "iteration-limit" :
            report.stop == SaturationStop::NodeLimit ? "node-limit" : "match-limit";
        return std::string("(") + stop + " " + graph.extract(root).dump() + ")";
    }
    throw std::invalid_argument("unknown Armory operation");
}

s7_pointer call(s7_scheme* sc, s7_pointer args, const char* op, int count) {
    auto cursor = args;
    for (int i = 0; i < count; ++i) {
        auto value = s7_car(cursor);
        if (!s7_is_string(value)) return s7_wrong_type_arg_error(sc, op, i + 1, value, "a string");
        cursor = s7_cdr(cursor);
    }
    // Keep exceptions inside C++; return an error object instead of longjmp
    // across active C++ stack frames.
    std::string result;
    bool ok = true;
    try {
        std::vector<std::string> values;
        for (int i = 0; i < count; ++i) values.push_back(arg(args, i));
        result = dispatch(op, values);
    } catch (const std::exception& e) { ok = false; result = e.what(); }
    // A tagged pair lets Scheme raise errors after C++ has returned.
    return s7_cons(sc, s7_make_boolean(sc, ok), s7_make_string(sc, result.c_str()));
}
s7_pointer parse(s7_scheme* s, s7_pointer a) { return call(s,a,"parse",1); }
s7_pointer match(s7_scheme* s, s7_pointer a) { return call(s,a,"match",2); }
s7_pointer rewrite(s7_scheme* s, s7_pointer a) { return call(s,a,"rewrite",2); }
s7_pointer saturate(s7_scheme* s, s7_pointer a) { return call(s,a,"saturate",2); }
s7_pointer select(s7_scheme* s, s7_pointer a) { return call(s,a,"select",6); }
}

extern "C" void qs_register_armory(s7_scheme* s) {
    s7_define_function(s,"%armory-parse",parse,1,0,false,"Parse one Armory S-expression.");
    s7_define_function(s,"%armory-match",match,2,0,false,"Match Armory S-expressions.");
    s7_define_function(s,"%armory-rewrite",rewrite,2,0,false,"Rewrite one bottom-up pass.");
    s7_define_function(s,"%armory-saturate",saturate,2,0,false,"Bounded equality saturation.");
    s7_define_function(s,"%armory-select",select,6,0,false,"Select instructions from a term.");
}
