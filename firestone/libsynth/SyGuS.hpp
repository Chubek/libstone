#ifndef FIRESTONE_LIBSYNTH_SYGUS_HPP
#define FIRESTONE_LIBSYNTH_SYGUS_HPP
#include "InductiveSynth.hpp"
#include <charconv>
#include <locale>
#include <sstream>

namespace libstone::firestone::synth {

namespace detail {
inline std::string sygus_sort(Sort s) { return s == Sort::Int ? "Int" : "Bool"; }
inline std::string sygus_value(Value v) {
    auto s = value_text(v);
    return s.front() == '-' ? "(- " + s.substr(1) + ")" : s;
}
inline std::string sygus_input(std::size_t i) { return "x" + std::to_string(i); }
} // namespace detail

// SyGuS 2: integer operators here use mathematical Int. Imported candidates
// are checked with LibSynth's signed, checked arithmetic on supplied examples.
inline std::string export_sygus(const Grammar& g, HoleId root, std::span<const Example> rows) {
    validate_examples(g, root, rows);
    const auto analysis = detail::analyze_grammar(g, root, Expr::max_nodes, [] { return true; });
    if (analysis->rules[root].empty())
        throw std::invalid_argument("SyGuS start nonterminal has no productive rules within LibSynth's node limit");
    std::vector<HoleId> order{root};
    std::vector<bool> reached(g.holes().size());
    reached[root] = true;
    bool nonlinear = false;
    for (std::size_t i = 0; i < order.size(); ++i) {
        const auto h = order[i];
        for (auto index : analysis->rules[h]) {
            const auto& r = g.hole(h).rules[index];
            nonlinear |= !r.leaf && r.op == Op::Mul;
            for (auto h : r.operands)
                if (!reached[h]) { reached[h] = true; order.push_back(h); }
        }
    }
    std::ostringstream s;
    s.imbue(std::locale::classic());
    s << "(set-logic " << (nonlinear ? "NIA" : "LIA") << ")\n(synth-fun target (";
    for (std::size_t i = 0; i < g.signature().size(); ++i)
        s << (i ? " " : "") << '(' << detail::sygus_input(i) << ' ' << detail::sygus_sort(g.signature()[i]) << ')';
    s << ") " << detail::sygus_sort(g.hole(root).sort) << "\n  (";
    for (auto h : order) s << " (N" << h << ' ' << detail::sygus_sort(g.hole(h).sort) << ')';
    s << " )\n  (";
    for (auto h : order) {
        s << " (N" << h << ' ' << detail::sygus_sort(g.hole(h).sort) << " (";
        for (auto index : analysis->rules[h]) {
            const auto& r = g.hole(h).rules[index];
            s << ' ';
            if (r.leaf) {
                if (r.leaf->op() == Op::Input) s << detail::sygus_input(r.leaf->input_index());
                else s << detail::sygus_value(r.leaf->value());
            } else {
                s << '(' << spelling(r.op);
                for (auto k : r.operands) s << " N" << k;
                s << ')';
            }
        }
        s << " ))";
    }
    s << " ))\n";
    for (const auto& e : rows) {
        s << "(constraint (= ";
        if (e.inputs.empty()) s << "target";
        else {
            s << "(target";
            for (auto v : e.inputs) s << ' ' << detail::sygus_value(v);
            s << ')';
        }
        s << ' ' << detail::sygus_value(e.output) << "))\n";
    }
    return s.str() + "(check-synth)\n";
}

namespace detail {
class SygusReader {
    std::string_view text_;
    std::size_t pos_ = 0;
    static bool space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
public:
    explicit SygusReader(std::string_view input) : text_(input) {
        if (input.size() > 1024 * 1024) throw std::length_error("solver reply too large");
    }
    std::string_view token() {
        while (pos_ < text_.size()) {
            if (space(text_[pos_])) { ++pos_; continue; }
            if (text_[pos_] != ';') break;
            while (pos_ < text_.size() && text_[pos_] != '\n') ++pos_;
        }
        if (pos_ == text_.size()) return {};
        const auto start = pos_++;
        if (text_[start] == '(' || text_[start] == ')') return text_.substr(start, 1);
        while (pos_ < text_.size() && !space(text_[pos_]) && text_[pos_] != '(' &&
               text_[pos_] != ')' && text_[pos_] != ';') ++pos_;
        return text_.substr(start, pos_ - start);
    }
    std::string_view peek() { const auto p = pos_; auto t = token(); pos_ = p; return t; }
    void require(std::string_view expected) {
        if (token() != expected) throw std::invalid_argument("unexpected SyGuS reply token");
    }
    static bool numeral(std::string_view s) {
        return !s.empty() && std::all_of(s.begin(), s.end(), [](char c){ return c >= '0' && c <= '9'; });
    }
    static std::int64_t integer(std::string_view s) {
        std::int64_t value = 0;
        const auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
        if (ec != std::errc{} || p != s.data() + s.size())
            throw std::invalid_argument("invalid or out-of-range SyGuS numeral");
        return value;
    }
    Term term(const std::map<std::string_view, Term>& bindings, std::size_t depth,
              std::size_t& count) {
        if (depth > Expr::max_depth || count == Expr::max_nodes)
            throw std::length_error("solver term too large");
        ++count;
        const auto tok = token();
        if (tok == "true" || tok == "false") return Expr::literal(tok == "true");
        if (numeral(tok)) return Expr::literal(integer(tok));
        if (auto i = bindings.find(tok); i != bindings.end()) return i->second;
        if (tok != "(") throw std::invalid_argument("unsupported SyGuS term");
        const auto name = token();
        if (name == "-" && numeral(peek())) {
            auto number = token();
            if (peek() == ")") {
                require(")");
                return Expr::literal(integer("-" + std::string(number)));
            }
            // Binary subtraction with a numeral as the first operand.
            if (count == Expr::max_nodes || depth == Expr::max_depth)
                throw std::length_error("solver term too large");
            ++count;
            auto left = Expr::literal(integer(number));
            auto right = term(bindings, depth + 1, count);
            require(")");
            return Expr::apply(Op::Sub, {left, right});
        }
        for (auto op : {Op::Add, Op::Sub, Op::Mul, Op::Eq, Op::Lt, Op::Le, Op::Not, Op::And, Op::Or, Op::Ite}) {
            if (spelling(op) != name) continue;
            std::vector<Term> args;
            while (peek() != ")" && args.size() < Expr::max_arity)
                args.push_back(term(bindings, depth + 1, count));
            require(")");
            return Expr::apply(op, std::move(args));
        }
        throw std::invalid_argument("unsupported SyGuS operator");
    }
};
} // namespace detail

struct SygusResult { SearchStatus status; Term term; };

// Supports one target, a bare define-fun or the usual one-item result list.
// Rejects unsupported solver normalizations and verifies grammar membership.
inline SygusResult import_sygus(const Grammar& g, HoleId root, std::span<const Example> rows,
                                std::string_view reply) {
    validate_examples(g, root, rows);
    detail::SygusReader r(reply);
    auto first = r.token();
    if (first == "unknown" || first == "fail" || first == "infeasible") {
        r.require("");
        return {SearchStatus::Unknown, {}}; // No externally supplied refutation is checked.
    }
    if (first != "(") throw std::invalid_argument("expected SyGuS definition");
    const bool wrapped = r.peek() == "(";
    if (wrapped) r.require("(");
    r.require("define-fun"); r.require("target"); r.require("(");
    std::map<std::string_view, Term> bindings;
    for (std::size_t i = 0; i < g.signature().size(); ++i) {
        r.require("(");
        auto name = r.token();
        const auto ascii_letter = [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
        };
        if (name.empty() || !ascii_letter(name.front()) ||
            !std::all_of(name.begin(), name.end(), [&](char c){return ascii_letter(c) || (c >= '0' && c <= '9');}) ||
            name == "true" || name == "false" ||
            !bindings.emplace(name, Expr::input(i, g.signature()[i])).second)
            throw std::invalid_argument("unsupported or duplicate SyGuS parameter");
        r.require(detail::sygus_sort(g.signature()[i]));
        r.require(")");
    }
    r.require(")"); r.require(detail::sygus_sort(g.hole(root).sort));
    std::size_t count = 0;
    auto t = r.term(bindings, 1, count);
    r.require(")");
    if (wrapped) r.require(")");
    r.require("");
    if (!derives(g, root, t) || !agrees_all(t, rows))
        throw std::invalid_argument("solver candidate fails grammar membership or a checked example");
    return {SearchStatus::Found, std::move(t)};
}
} // namespace libstone::firestone::synth
#endif
