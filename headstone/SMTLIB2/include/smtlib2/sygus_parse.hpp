#pragma once
#include "sygus_types.hpp"
#include <algorithm>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace smtlib2::sygus::detail {

class SpecParser {
    using Names = std::unordered_set<std::string>;
    struct Operator {
        std::string_view name;
        std::size_t min, max; // zero max means variadic
        std::string_view profile; // empty means all profiles, Int means LIA/NIA
    };
    static constexpr Operator operators[] = {
        {"true", 0, 0, {}}, {"false", 0, 0, {}}, {"not", 1, 1, {}}, {"ite", 3, 3, {}},
        {"and", 2, 0, {}}, {"or", 2, 0, {}}, {"xor", 2, 0, {}}, {"=>", 2, 0, {}},
        {"=", 2, 0, {}}, {"distinct", 2, 0, {}},
        {"+", 2, 0, "Int"}, {"-", 1, 0, "Int"}, {"*", 2, 0, "Int"},
        {"div", 2, 0, "Int"}, {"mod", 2, 2, "Int"}, {"abs", 1, 1, "Int"},
        {"<", 2, 0, "Int"}, {"<=", 2, 0, "Int"}, {">", 2, 0, "Int"}, {">=", 2, 0, "Int"},
        {"bvnot", 1, 1, "BV"}, {"bvneg", 1, 1, "BV"},
        {"bvand", 2, 2, "BV"}, {"bvor", 2, 2, "BV"}, {"bvxor", 2, 2, "BV"},
        {"bvnand", 2, 2, "BV"}, {"bvnor", 2, 2, "BV"}, {"bvxnor", 2, 2, "BV"},
        {"bvadd", 2, 2, "BV"}, {"bvsub", 2, 2, "BV"}, {"bvmul", 2, 2, "BV"},
        {"bvshl", 2, 2, "BV"}, {"bvlshr", 2, 2, "BV"}, {"bvashr", 2, 2, "BV"},
        {"bvudiv", 2, 2, "BV"}, {"bvurem", 2, 2, "BV"}, {"bvsdiv", 2, 2, "BV"},
        {"bvsrem", 2, 2, "BV"}, {"bvsmod", 2, 2, "BV"}, {"bvcomp", 2, 2, "BV"},
        {"bvult", 2, 2, "BV"}, {"bvule", 2, 2, "BV"}, {"bvugt", 2, 2, "BV"}, {"bvuge", 2, 2, "BV"},
        {"bvslt", 2, 2, "BV"}, {"bvsle", 2, 2, "BV"}, {"bvsgt", 2, 2, "BV"}, {"bvsge", 2, 2, "BV"},
        {"concat", 2, 2, "BV"}
    };
    static constexpr std::string_view indexed_bv[] = {
        "extract", "zero_extend", "sign_extend", "repeat", "rotate_left", "rotate_right"
    };

    Spec spec_;
    Names universals_;
    std::unordered_map<std::string, std::size_t> helpers_;
    bool started_ = false, synthesized_ = false, checked_ = false, exited_ = false;

    [[noreturn]] static void syntax(const SExpr& e, const char* message) {
        throw Error(e.span, message, ErrorCategory::syntax);
    }
    [[noreturn]] static void semantic(const SExpr& e, const char* message) {
        throw Error(e.span, message, ErrorCategory::semantic);
    }
    [[noreturn]] static void unsupported(const SExpr& e, const char* message) {
        throw Error(e.span, message, ErrorCategory::unsupported);
    }
    static bool token(const SExpr& e, TokenKind kind) { return !e.is_list && e.kind == kind; }
    static bool word(const SExpr& e, std::string_view name) {
        return (token(e, TokenKind::atom) || token(e, TokenKind::reserved)) && e.atom == name;
    }
    static void shape(const SExpr& e, std::size_t size, const char* message) {
        if (!e.is_list || e.children.size() != size) syntax(e, message);
    }
    static void symbol(const SExpr& e) {
        if (token(e, TokenKind::quoted_symbol)) unsupported(e, "quoted SyGuS symbols are unsupported");
        if (!token(e, TokenKind::atom)) syntax(e, "expected a simple symbol");
    }
    static const Operator* builtin(std::string_view name) {
        for (const auto& op : operators) if (op.name == name) return &op;
        return nullptr;
    }
    static bool indexed_operator(std::string_view name) {
        for (const auto op : indexed_bv) if (op == name) return true;
        return false;
    }
    static void declaration(const SExpr& e) {
        symbol(e);
        if (builtin(e.atom) || indexed_operator(e.atom) || e.atom.front() == '@' || e.atom.front() == '.')
            semantic(e, "reserved SyGuS declaration name");
        for (std::string_view reserved : {"Bool", "Int", "BitVec", "Constant", "Variable", "synth-fun",
                                         "synth-inv", "declare-var", "constraint", "inv-constraint",
                                         "assume", "check-synth", "set-feature"})
            if (e.atom == reserved) semantic(e, "reserved SyGuS declaration name");
    }
    bool known_function(const std::string& name) const {
        return helpers_.count(name) || (synthesized_ && spec_.target.atom == name);
    }
    void global_name(const SExpr& name) const {
        declaration(name);
        if (known_function(name.atom) || universals_.count(name.atom))
            semantic(name, "duplicate SyGuS global name");
    }
    void local_name(const SExpr& name, const SExpr& function, Names& scope) const {
        declaration(name);
        if (name.atom == function.atom || known_function(name.atom) || !scope.insert(name.atom).second)
            semantic(name, "conflicting SyGuS local name");
    }
    static void width(const SExpr& e) {
        if (!token(e, TokenKind::numeral)) syntax(e, "expected a bit-vector width numeral");
        if (e.atom == "0") semantic(e, "bit-vector width must be positive");
    }
    // The validated sort key is either Bool, Int, or the canonical width numeral.
    std::string_view sort(const SExpr& e) const {
        if (!e.is_list) {
            symbol(e);
            if (e.atom == "Bool" || (e.atom == "Int" && spec_.logic != "BV")) return e.atom;
        } else {
            const auto& c = e.children;
            if (c.empty()) syntax(e, "empty sort");
            if (word(c[0], "_")) {
                if (c.size() < 3) syntax(e, "expected an indexed sort");
                symbol(c[1]);
                if (word(c[1], "BitVec")) {
                    shape(e, 3, "expected (_ BitVec width)");
                    width(c[2]);
                    if (spec_.logic == "BV") return c[2].atom;
                }
            } else {
                symbol(c[0]);
                if (c.size() == 1 || word(c[0], "BitVec") || word(c[0], "Int") || word(c[0], "Bool"))
                    syntax(e, "malformed sort application");
            }
        }
        unsupported(e, "sort outside the selected SyGuS profile");
    }
    Names parameters(const SExpr& e, const SExpr& function) const {
        if (!e.is_list) syntax(e, "expected a parameter list");
        Names scope;
        for (const auto& pair : e.children) {
            shape(pair, 2, "expected a (parameter sort) pair");
            local_name(pair.children[0], function, scope);
            sort(pair.children[1]);
        }
        return scope;
    }
    void named_term(const SExpr& name, const Names& locals, bool constraint, std::size_t argc) const {
        symbol(name);
        if (const auto* op = builtin(name.atom)) {
            if ((op->profile == "BV" && spec_.logic != "BV") || (op->profile == "Int" && spec_.logic == "BV"))
                unsupported(name, "operator outside the selected SyGuS profile");
            if (argc < op->min || (op->max && argc > op->max) || (!op->min && argc))
                semantic(name, "wrong number of arguments to SyGuS operator");
            return;
        }
        std::size_t arity = 0;
        if (const auto found = helpers_.find(name.atom); found != helpers_.end()) arity = found->second;
        else if (constraint && name.atom == spec_.target.atom) arity = spec_.parameters.children.size();
        else if (!locals.count(name.atom) && !(constraint && universals_.count(name.atom)))
            semantic(name, "SyGuS symbol is not in scope (or recursion is not allowed)");
        if (arity != argc) semantic(name, "wrong number of arguments to SyGuS symbol");
    }
    void indexed_term(const SExpr& e, bool application) const {
        const auto& c = e.children;
        if (c.empty()) syntax(e, "empty function identifier");
        if (word(c[0], "as")) unsupported(e, "qualified 'as' terms are unsupported");
        if (!word(c[0], "_") || c.size() < 3) syntax(e, "expected an indexed identifier");
        symbol(c[1]);
        const std::string_view name = c[1].atom;
        for (std::size_t i = 2; i < c.size(); ++i)
            if (!token(c[i], TokenKind::numeral) && !token(c[i], TokenKind::atom))
                syntax(c[i], "expected an identifier index");
        if (application && indexed_operator(name)) {
            shape(e, name == "extract" ? 4 : 3, "wrong number of bit-vector operator indices");
            for (std::size_t i = 2; i < c.size(); ++i)
                if (!token(c[i], TokenKind::numeral)) syntax(c[i], "expected a bit-vector operator index numeral");
        } else if (!application && name.size() > 2 && name.substr(0, 2) == "bv"
                   && name.substr(2).find_first_not_of("0123456789") == std::string_view::npos) {
            if (name.size() > 3 && name[2] == '0') syntax(c[1], "expected a canonical numeral after bv");
            shape(e, 3, "expected (_ bvN width)");
            width(c[2]);
        } else {
            unsupported(e, "unsupported SyGuS indexed identifier");
        }
        if (spec_.logic != "BV") unsupported(e, "bit-vector terms require the BV profile");
    }
    static bool integer_literal(const SExpr& e) {
        return token(e, TokenKind::numeral) ||
            (e.is_list && e.children.size() == 2 && word(e.children[0], "-") &&
             token(e.children[1], TokenKind::numeral));
    }
    void term(const SExpr& e, const Names& locals, bool constraint = false) const {
        if (!e.is_list) {
            if (token(e, TokenKind::numeral)) {
                if (spec_.logic == "BV") unsupported(e, "integer literals require LIA or NIA");
            } else if (token(e, TokenKind::binary) || token(e, TokenKind::hexadecimal)) {
                if (spec_.logic != "BV") unsupported(e, "bit-vector literals require BV");
            } else if (token(e, TokenKind::decimal) || token(e, TokenKind::string_literal)) {
                unsupported(e, "literal outside the selected SyGuS profile");
            } else {
                named_term(e, locals, constraint, 0);
            }
            return;
        }
        const auto& c = e.children;
        if (c.empty()) syntax(e, "empty term");
        const auto& head = c.front();
        if (word(head, "_")) { indexed_term(e, false); return; }
        if (word(head, "let") || word(head, "forall") || word(head, "exists") || word(head, "match")
            || word(head, "par") || word(head, "!") || word(head, "as"))
            unsupported(e, "binders, annotations and qualified 'as' terms are unsupported");
        if (word(head, "Constant") || word(head, "Variable"))
            unsupported(e, "SyGuS Constant and Variable templates are unsupported");
        if (c.size() == 1) syntax(e, "applications must have at least one argument");
        if (head.is_list) {
            indexed_term(head, true);
            if (c.size() != 2) semantic(head, "indexed bit-vector operators take one argument");
        } else {
            named_term(head, locals, constraint, c.size() - 1);
            if (word(head, "*") && spec_.logic == "LIA" &&
                (c.size() != 3 || (!integer_literal(c[1]) && !integer_literal(c[2]))))
                unsupported(e, "LIA multiplication requires a literal coefficient");
        }
        for (std::size_t i = 1; i < c.size(); ++i) term(c[i], locals, constraint);
    }
    void synth(SExpr& e) {
        auto& c = e.children;
        if (c.size() != 4 && c.size() != 6) syntax(e, "expected synth-fun with a two-list grammar");
        if (synthesized_) unsupported(e, "only one synth-fun is supported");
        global_name(c[1]);
        auto scope = parameters(c[2], c[1]);
        const auto result_sort = sort(c[3]);
        if (c.size() == 4) unsupported(e, "synth-fun requires an explicit SyGuS 2.1 grammar");
        if (!c[4].is_list || c[4].children.empty() || !c[5].is_list || c[5].children.empty())
            syntax(e, "expected nonempty nonterminal declarations and grouped rules");
        auto& decls = c[4].children;
        auto& groups = c[5].children;
        if (decls.size() != groups.size()) semantic(c[5], "expected one rule group per nonterminal");
        for (const auto& d : decls) {
            shape(d, 2, "expected a (nonterminal sort) pair");
            local_name(d.children[0], c[1], scope);
            sort(d.children[1]);
        }
        if (sort(decls.front().children[1]) != result_sort)
            semantic(decls.front().children[1], "start nonterminal sort must match the synth-fun result sort");
        spec_.grammar.reserve(decls.size());
        for (std::size_t i = 0; i < groups.size(); ++i) {
            auto& d = decls[i].children;
            shape(groups[i], 3, "expected a (nonterminal sort (production ...)) group");
            auto& g = groups[i].children;
            symbol(g[0]);
            if (g[0].atom != d[0].atom) semantic(g[0], "rule group does not match the nonterminal declaration order");
            if (sort(g[1]) != sort(d[1])) semantic(g[1], "inconsistent nonterminal sort");
            if (!g[2].is_list || g[2].children.empty()) syntax(g[2], "expected a nonempty production list");
            for (const auto& production : g[2].children) term(production, scope);
            spec_.grammar.push_back({std::move(d[0]), std::move(d[1]), std::move(g[2].children)});
        }
        spec_.target = std::move(c[1]);
        spec_.parameters = std::move(c[2]);
        spec_.result_sort = std::move(c[3]);
        synthesized_ = true;
    }
    void command(SExpr& e) {
        auto& c = e.children;
        if (!e.is_list || c.empty() || (!token(c.front(), TokenKind::atom) && !token(c.front(), TokenKind::reserved)))
            syntax(e, "expected a SyGuS command");
        const auto& head = c.front();
        if (checked_) {
            if (exited_ || !word(head, "exit")) syntax(e, "only a final exit may follow check-synth");
            shape(e, 1, "exit takes no arguments");
            exited_ = true;
        } else if (word(head, "set-option")) {
            shape(e, 3, "expected (set-option keyword value)");
            if (!token(c[1], TokenKind::keyword)) syntax(c[1], "expected an option keyword");
            if (c[1].atom != ":print-success") unsupported(c[1], "unsupported SyGuS option");
            if (!word(c[2], "true") && !word(c[2], "false")) syntax(c[2], "expected a Boolean option value");
            if (word(c[2], "true")) unsupported(c[2], "only :print-success false is supported");
            if (started_) semantic(e, "options must precede SyGuS declarations and constraints");
        } else if (word(head, "set-logic")) {
            shape(e, 2, "expected (set-logic logic)");
            symbol(c[1]);
            if (!spec_.logic.empty()) semantic(e, "duplicate set-logic");
            if (!(word(c[1], "BV") || word(c[1], "LIA") || word(c[1], "NIA")))
                unsupported(c[1], "expected SyGuS logic BV, LIA or NIA");
            spec_.logic = c[1].atom;
        } else {
            if (spec_.logic.empty()) semantic(e, "explicit set-logic must precede SyGuS commands");
            started_ = true;
            if (word(head, "define-fun")) {
                shape(e, 5, "expected (define-fun name parameters sort body)");
                if (synthesized_) unsupported(e, "helper definitions must precede synth-fun");
                global_name(c[1]);
                const auto scope = parameters(c[2], c[1]);
                sort(c[3]);
                term(c[4], scope);
                helpers_.emplace(c[1].atom, c[2].children.size());
                spec_.helpers.push_back(std::move(e));
            } else if (word(head, "declare-var")) {
                shape(e, 3, "expected (declare-var name sort)");
                global_name(c[1]);
                sort(c[2]);
                universals_.insert(c[1].atom);
                SExpr pair;
                pair.is_list = true;
                pair.span = {c[1].span.begin, c[2].span.end};
                pair.children.push_back(std::move(c[1]));
                pair.children.push_back(std::move(c[2]));
                spec_.variables.push_back(std::move(pair));
            } else if (word(head, "synth-fun")) {
                synth(e);
            } else if (word(head, "constraint")) {
                shape(e, 2, "expected (constraint term)");
                if (!synthesized_) semantic(e, "constraints must follow synth-fun");
                term(c[1], {}, true);
                spec_.constraints.push_back(std::move(c[1]));
            } else if (word(head, "check-synth")) {
                shape(e, 1, "check-synth takes no arguments");
                if (!synthesized_) semantic(e, "check-synth requires one synth-fun");
                checked_ = true;
            } else if (word(head, "exit")) {
                shape(e, 1, "exit takes no arguments");
                syntax(e, "exit must follow check-synth");
            } else {
                unsupported(head, "unsupported SyGuS command");
            }
        }
    }

public:
    Spec parse_script(std::string_view input, Limits limits) {
        // SExpr ownership and term validation both use recursive trees. Do not
        // let a caller's larger reader limit remove the stack-depth bound.
        limits.max_depth = std::min<std::size_t>(limits.max_depth, 512);
        auto commands = smtlib2::parse(input, limits);
        Position end;
        for (auto& e : commands) {
            end = e.span.end;
            command(e);
        }
        if (spec_.logic.empty()) throw Error({end, end}, "missing set-logic", ErrorCategory::semantic);
        if (!checked_) throw Error({end, end}, "missing final check-synth", ErrorCategory::syntax);
        return std::move(spec_);
    }
};

/// @implstring Parse one BV/LIA/NIA SyGuS script with explicit logic and one
/// target. The two mandatory grammar lists have the same nonterminals in the
/// same order, with the first as start. Prior helpers see their own formals and
/// earlier helpers. Grammar terms see helpers, target formals and all grammar
/// nonterminals. Only constraints see the target and prior universal variables;
/// universals may reuse a local name because those scopes never overlap.
/// Declarations and references use simple (unquoted) symbols. The only option
/// accepted is :print-success false, before declarations. A final exit is
/// optional. Sort declarations are checked here; term typing, width/value
/// checks and other theory restrictions belong to replay. Term syntax is
/// binder-free and preserves tokens, indexed heads and source spans. The reader
/// honors caller limits with an additional list-depth ceiling of 512.
inline Spec parse_spec(std::string_view input, smtlib2::Limits limits) {
    return SpecParser{}.parse_script(input, limits);
}

} // namespace smtlib2::sygus::detail
