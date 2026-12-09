#ifndef FIRESTONE_LIBSYNTH_SYGUS_HPP
#define FIRESTONE_LIBSYNTH_SYGUS_HPP
#include "SymbolicRefinement.hpp"
#include <bit>
#include <charconv>
#include <locale>
#include <sstream>

namespace libstone::firestone::synth {

enum class SygusSemantics { Checked, MathematicalInt };

namespace detail {
inline bool checked(SygusSemantics semantics) {
    switch (semantics) {
    case SygusSemantics::Checked: return true;
    case SygusSemantics::MathematicalInt: return false;
    }
    throw std::invalid_argument("invalid SyGuS semantics");
}
inline std::string sygus_sort(Sort s, bool packed) {
    if (packed) return s == Sort::Int ? "(_ BitVec 65)" : "(_ BitVec 2)";
    return s == Sort::Int ? "Int" : "Bool";
}
inline std::string checked_op_name(Op op, Sort flavor) {
    switch (op) {
    case Op::Add: return "ls_add";
    case Op::Sub: return "ls_sub";
    case Op::Mul: return "ls_mul";
    case Op::Eq: return flavor == Sort::Int ? "ls_int_eq" : "ls_bool_eq";
    case Op::Lt: return "ls_lt";
    case Op::Le: return "ls_le";
    case Op::Not: return "ls_not";
    case Op::And: return "ls_and";
    case Op::Or: return "ls_or";
    case Op::Ite: return flavor == Sort::Int ? "ls_int_ite" : "ls_bool_ite";
    default: throw std::invalid_argument("invalid SyGuS operator");
    }
}
inline Sort checked_op_flavor(Op op, std::span<const Sort> args) {
    return op == Op::Ite ? args[1] : args[0];
}
inline std::string checked_op_definition(Op op, std::span<const Sort> sorts, Sort result) {
    auto def = "(define-fun " + checked_op_name(op, checked_op_flavor(op, sorts)) + " (";
    std::vector<SmtTerm> args;
    for (std::size_t i = 0; i < sorts.size(); ++i) {
        const auto name = "a" + std::to_string(i);
        const auto integer = sorts[i] == Sort::Int;
        def += (i ? " (" : "(") + name + " " + sygus_sort(sorts[i], true) + ")";
        const auto val = smt_call(integer ? "(_ extract 63 0)" : "(_ extract 0 0)", {name});
        const auto tag = smt_call(integer ? "(_ extract 64 64)" : "(_ extract 1 1)", {name});
        args.push_back({integer ? val : smt_call("=", {val, "#b1"}), smt_call("=", {tag, "#b1"})});
    }
    auto term = encode_smt_operation(op, args, [](const std::string& value) { return value; });
    const auto tag = smt_call("ite", {term.defined, "#b1", "#b0"});
    const auto val = result == Sort::Int ? term.value : smt_call("ite", {term.value, "#b1", "#b0"});
    return def + ") " + sygus_sort(result, true) + " " + smt_call("concat", {tag, val}) + ")\n";
}
inline std::string sygus_value(Value v, bool packed) {
    if (packed) {
        if (const auto* b = std::get_if<bool>(&v)) return *b ? "#b11" : "#b10";
        auto bits = static_cast<std::uint64_t>(std::get<std::int64_t>(v));
        std::string literal = "#b1";
        for (int i = 63; i >= 0; --i) literal += ((bits >> i) & 1) ? '1' : '0';
        return literal;
    }
    auto s = value_text(v);
    return s.front() == '-' ? "(- " + s.substr(1) + ")" : s;
}
inline std::string sygus_input(std::size_t i) { return "x" + std::to_string(i); }
} // namespace detail

// The default encodes the definedness bit with every value (BV65 / BV2).
// MathematicalInt is an explicit legacy wire mode, not equivalent to evaluation.
inline std::string export_sygus(const Grammar& g, HoleId root, std::span<const Example> rows,
                                SygusSemantics semantics = SygusSemantics::Checked) {
    const auto packed = detail::checked(semantics);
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
    s << "(set-logic " << (packed ? "BV" : nonlinear ? "NIA" : "LIA") << ")\n";
    if (packed) {
        std::unordered_set<std::string> seen;
        for (auto h : order) for (auto i : analysis->rules[h]) {
            const auto& r = g.hole(h).rules[i];
            if (r.leaf) continue;
            Signature args;
            for (auto k : r.operands) args.push_back(g.hole(k).sort);
            if (seen.insert(detail::checked_op_name(r.op, detail::checked_op_flavor(r.op, args))).second)
                s << detail::checked_op_definition(r.op, args, g.hole(h).sort);
        }
    }
    s << "(synth-fun target (";
    for (std::size_t i = 0; i < g.signature().size(); ++i)
        s << (i ? " " : "") << '(' << detail::sygus_input(i) << ' ' << detail::sygus_sort(g.signature()[i], packed) << ')';
    s << ") " << detail::sygus_sort(g.hole(root).sort, packed) << "\n  (";
    for (auto h : order) s << " (N" << h << ' ' << detail::sygus_sort(g.hole(h).sort, packed) << ')';
    s << " )\n  (";
    for (auto h : order) {
        s << " (N" << h << ' ' << detail::sygus_sort(g.hole(h).sort, packed) << " (";
        for (auto index : analysis->rules[h]) {
            const auto& r = g.hole(h).rules[index];
            s << ' ';
            if (r.leaf) {
                if (r.leaf->op() == Op::Input) s << detail::sygus_input(r.leaf->input_index());
                else s << detail::sygus_value(r.leaf->value(), packed);
            } else {
                s << '(';
                if (packed) {
                    const auto k = r.op == Op::Ite ? 1u : 0u;
                    s << detail::checked_op_name(r.op, g.hole(r.operands[k]).sort);
                } else s << spelling(r.op);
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
            for (auto v : e.inputs) s << ' ' << detail::sygus_value(v, packed);
            s << ')';
        }
        s << ' ' << detail::sygus_value(e.output, packed) << "))\n";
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
    void require_sort(Sort sort, bool packed) {
        if (!packed) { require(sygus_sort(sort, false)); return; }
        require("("); require("_"); require("BitVec");
        require(sort == Sort::Int ? "65" : "2"); require(")");
    }
    static Term binary_value(std::string_view b) {
        if ((b.size() != 2 && b.size() != 65) || b.front() != '1' ||
            !std::all_of(b.begin(), b.end(), [](char c) { return c == '0' || c == '1'; }))
            throw std::invalid_argument("invalid or undefined packed SyGuS literal");
        if (b.size() == 2) return Expr::literal(b[1] == '1');
        std::uint64_t bits = 0;
        for (char c : b.substr(1)) bits = (bits << 1) | static_cast<unsigned>(c - '0');
        return Expr::literal(std::bit_cast<std::int64_t>(bits));
    }
    static Term indexed_value(std::string_view numeral, std::string_view width) {
        if (!numeral.starts_with("bv")) throw std::invalid_argument("invalid SyGuS bit-vector numeral");
        numeral.remove_prefix(2);
        if (width == "2" && (numeral == "2" || numeral == "3"))
            return Expr::literal(numeral == "3");
        // Checked integers encode an unsigned integer in [2^64,2^65-1].
        if (width != "65" || !SygusReader::numeral(numeral) || numeral.size() != 20 ||
            numeral < "18446744073709551616" || numeral > "36893488147419103231")
            throw std::invalid_argument("invalid or undefined packed SyGuS literal");
        std::uint64_t bits = 0;
        for (char c : numeral) bits = bits * 10 + static_cast<unsigned>(c - '0');
        return Expr::literal(std::bit_cast<std::int64_t>(bits));
    }
    Term term(const std::map<std::string_view, Term>& bindings, std::size_t depth,
              std::size_t& count, bool packed) {
        if (depth > Expr::max_depth || count == Expr::max_nodes)
            throw std::length_error("solver term too large");
        ++count;
        const auto tok = token();
        if (!packed && (tok == "true" || tok == "false")) return Expr::literal(tok == "true");
        if (!packed && numeral(tok)) return Expr::literal(integer(tok));
        if (auto i = bindings.find(tok); i != bindings.end()) return i->second;
        if (packed && tok.starts_with("#b")) return binary_value(tok.substr(2));
        if (tok != "(") throw std::invalid_argument("unsupported SyGuS term");
        const auto name = token();
        if (packed && name == "_") {
            const auto literal = token();
            const auto width = token();
            require(")");
            return indexed_value(literal, width);
        }
        if (!packed && name == "-" && numeral(peek())) {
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
            auto right = term(bindings, depth + 1, count, packed);
            require(")");
            return Expr::apply(Op::Sub, {left, right});
        }
        for (auto op : {Op::Add, Op::Sub, Op::Mul, Op::Eq, Op::Lt, Op::Le, Op::Not, Op::And, Op::Or, Op::Ite}) {
            if (packed) {
                if (checked_op_name(op, Sort::Int) != name && checked_op_name(op, Sort::Bool) != name)
                    continue;
            } else if (spelling(op) != name) continue;
            std::vector<Term> args;
            while (peek() != ")" && args.size() < Expr::max_arity)
                args.push_back(term(bindings, depth + 1, count, packed));
            require(")");
            if (packed) {
                Signature sorts;
                for (const auto& arg : args) sorts.push_back(arg->sort());
                if (!result_sort(op, sorts) || checked_op_name(op, checked_op_flavor(op, sorts)) != name)
                    throw std::invalid_argument("ill-typed packed SyGuS operator");
            }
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
                                std::string_view reply, SygusSemantics semantics = SygusSemantics::Checked) {
    const auto packed = detail::checked(semantics);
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
        r.require_sort(g.signature()[i], packed);
        r.require(")");
    }
    r.require(")"); r.require_sort(g.hole(root).sort, packed);
    std::size_t count = 0;
    auto t = r.term(bindings, 1, count, packed);
    r.require(")");
    if (wrapped) r.require(")");
    r.require("");
    if (!derives(g, root, t) || !agrees_all(t, rows))
        throw std::invalid_argument("solver candidate fails grammar membership or a checked example");
    return {SearchStatus::Found, std::move(t)};
}
} // namespace libstone::firestone::synth
#endif
