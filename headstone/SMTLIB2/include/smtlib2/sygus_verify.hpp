#pragma once
#include "session.hpp"
#include "sygus_types.hpp"
#include <cstdint>

namespace smtlib2::sygus::detail {
/// @implstring Preflight checks every source body and grammar alternative with
/// typed stand-ins. It checks applications against previously checked signatures,
/// not by expanding definitions or interpreting the stand-in values as examples.
/// Replay uses exact Session scalar operations on the original helper/candidate
/// bodies. It neither samples nor treats a solver result as evidence. Only a
/// false constraint at a concrete valuation can reject a candidate with `false`.
/// Universal Int, term quantifiers, Int div/mod/abs and theories outside the
/// scalar evaluator are unsupported. Bool/BV valuations are exhaustive up to
/// min(max_universal_bits, 16); replay bounds Int magnitudes to 4096 bits and
/// shares the search work budget. This is not a grammar membership check;
/// enumeration supplies that invariant. Spec and Budget must outlive the verifier.
class Verifier {
    static constexpr unsigned max_depth = 256;
    static constexpr std::size_t max_integer_bits = 4096;
    static constexpr std::size_t hard_universal_bits = 16;
    static constexpr unsigned max_bv_width =
        static_cast<unsigned>(bv_solver::wide_default_limits.max_width);

    using Parameters = std::vector<std::pair<std::string, int>>;
    struct Definition {
        Parameters parameters;
        int result;
        const SExpr* body;
    };
    struct Scope {
        std::map<std::string, ScalarValue> values;
        const Scope* parent = nullptr;
    };
    const Spec& spec_;
    Budget& budget_;
    Session session_;
    std::map<std::string, Definition> helpers_;
    Parameters variables_;
    std::string target_name_;
    Definition target_;
    std::size_t universal_bits_ = 0;

    static void require(bool ok, const SExpr& e, const char* message) {
        if (!ok) throw Error(e.span, message, ErrorCategory::semantic);
    }
    void spend(const SExpr& e, std::size_t units = 1) const {
        if (!budget_.spend(units))
            throw Error(e.span, "SyGuS verification work limit", ErrorCategory::resource_limit);
    }
    void touch(const SExpr& e) const { spend(e, 1 + e.atom.size() / 16); }
    static bool form(const SExpr& e, std::string_view word) {
        return Session::form(e, word);
    }
    static std::string symbol(const SExpr& e) { return bool_symbol(e); }
    std::string binding_name(const SExpr& e) const {
        touch(e);
        auto name = symbol(e);
        Session::require_user_name(name, e.span);
        require(!session_.profile_builtin(name), e, "reserved SyGuS binding name");
        return name;
    }
    unsigned bv_width(const SExpr& index) const {
        touch(index);
        if (!index.is_list && index.kind == TokenKind::numeral && index.atom.size() > 4)
            throw Error(index.span, "SyGuS bit-vector width limit", ErrorCategory::unsupported);
        const auto width = bv_solver::detail::index_numeral(index);
        require(width != 0, index, "bit-vector width must be positive");
        if (width > max_bv_width)
            throw Error(index.span, "SyGuS bit-vector width limit", ErrorCategory::unsupported);
        return width;
    }
    int sort(const SExpr& e) const {
        touch(e);
        if (Session::named(e, "Bool")) return 0;
        if (Session::named(e, "Int")) return -1;
        if (form(e, "_") && e.children.size() == 3 && Session::named(e.children[1], "BitVec")) {
            touch(e.children[0]);
            touch(e.children[1]);
            return static_cast<int>(bv_width(e.children[2]));
        }
        throw Error(e.span, "sort outside SyGuS scalar fragment", ErrorCategory::unsupported);
    }
    Parameters parameters(const SExpr& list) const {
        touch(list);
        require(list.is_list, list, "expected SyGuS parameter list");
        Parameters out;
        std::set<std::string> seen;
        for (const auto& pair : list.children) {
            touch(pair);
            require(pair.is_list && pair.children.size() == 2, pair, "expected (symbol sort)");
            auto name = binding_name(pair.children[0]);
            require(seen.insert(name).second, pair, "duplicate SyGuS parameter");
            out.emplace_back(std::move(name), sort(pair.children[1]));
        }
        return out;
    }
    static Scope stand_ins(const Parameters& params) {
        Scope locals;
        for (const auto& p : params) locals.values.emplace(p.first, ScalarValue{p.second, {}});
        return locals;
    }
    Integer numeral(std::string_view digits, const SExpr& e) const {
        // Bound conversion before allocating a large Integer, including indices
        // for divisible and decimal BV literals. The reader already lexed numerals.
        if (digits.size() > 1234)
            throw Error(e.span, "SyGuS Integer magnitude limit", ErrorCategory::resource_limit);
        spend(e, (1 + digits.size() / 16) * (1 + digits.size() / 16));
        auto value = parse_numeral(digits);
        if (value.bit_length() > max_integer_bits)
            throw Error(e.span, "SyGuS Integer magnitude limit", ErrorCategory::resource_limit);
        return value;
    }
    static std::size_t words(std::size_t bits) { return 1 + bits / 32; }
    ScalarValue lookup(const ScalarValue& v, const SExpr& e) const {
        spend(e, words(v.value.bit_length()));
        return v;
    }
    ScalarValue term(const SExpr& e, const Scope& locals, const Definition* target,
                     bool checking, unsigned depth) const {
        if (depth > max_depth)
            throw Error(e.span, "SyGuS verification depth limit", ErrorCategory::resource_limit);
        touch(e);
        if (!e.is_list) {
            if (e.kind == TokenKind::numeral) {
                auto value = numeral(e.atom, e);
                return {-1, checking ? Integer{} : std::move(value)};
            }
            if (e.kind == TokenKind::binary || e.kind == TokenKind::hexadecimal) {
                const auto digits = e.atom.size();
                // Bound the shifting/copying work of constructing the literal.
                if (digits <= max_bv_width + 2)
                    spend(e, (1 + digits / 32) * (1 + digits / 32));
                auto leaf = bv_solver::detail::leaf(e, {}, max_bv_width);
                return {static_cast<int>(leaf.width), checking ? Integer{} : std::move(leaf.wide_data)};
            }
            return application(e, e, 0, locals, target, checking, depth);
        }
        require(!e.children.empty(), e, "empty SyGuS term");
        if (form(e, "let")) {
            require(e.children.size() == 3 && e.children[1].is_list, e, "malformed SyGuS let");
            Scope nested;
            nested.parent = &locals;
            touch(e.children[0]);
            touch(e.children[1]);
            for (const auto& b : e.children[1].children) {
                touch(b);
                require(b.is_list && b.children.size() == 2, b, "malformed SyGuS let binding");
                auto name = binding_name(b.children[0]);
                auto value = term(b.children[1], locals, target, checking, depth + 1);
                require(nested.values.emplace(std::move(name), std::move(value)).second, b,
                        "duplicate SyGuS let binding");
            }
            return term(e.children[2], nested, target, checking, depth + 1);
        }
        if (form(e, "_") || form(e, "as"))
            return application(e, e, 0, locals, target, checking, depth);
        if (form(e, "forall") || form(e, "exists") || form(e, "match") || form(e, "!"))
            throw Error(e.span, "unsupported SyGuS term form", ErrorCategory::unsupported);
        require(e.children.size() >= 2, e, "empty SyGuS application");
        return application(e, e.children.front(), 1, locals, target, checking, depth);
    }
    ScalarValue application(const SExpr& e, const SExpr& id, std::size_t first,
                            const Scope& locals, const Definition* target,
                            bool checking, unsigned depth) const {
        if (&id != &e) touch(id);
        const auto arity = first ? e.children.size() - first : 0;
        if (form(id, "as")) {
            require(id.children.size() == 3, id, "malformed SyGuS sort qualifier");
            // Qualified identifiers cannot nest or introduce a new application.
            require(!id.children[1].is_list || form(id.children[1], "_"), id,
                    "expected identifier in SyGuS sort qualifier");
            touch(id.children[0]);
            const auto width = sort(id.children[2]);
            auto value = application(e, id.children[1], first, locals, target, checking, depth);
            require(value.width == width, id, "SyGuS qualified identifier sort mismatch");
            return value;
        }
        const auto operand = [&](std::size_t i) {
            return term(e.children[first + i], locals, target, checking, depth + 1);
        };
        bool bv = false;
        std::string name;
        if (id.is_list) {
            require(form(id, "_") && id.children.size() >= 3, id, "expected indexed SyGuS identifier");
            touch(id.children[0]);
            touch(id.children[1]);
            name = symbol(id.children[1]);
            if (name.size() > 2 && name.compare(0, 2, "bv") == 0 &&
                std::all_of(name.begin() + 2, name.end(), [](char c) { return c >= '0' && c <= '9'; })) {
                require(!first && id.children.size() == 3, id, "malformed decimal BV literal");
                const auto width = bv_width(id.children[2]);
                auto value = numeral(std::string_view(name).substr(2), id);
                require(value.bit_length() <= width, id, "decimal BV literal does not fit its width");
                return {static_cast<int>(width), checking ? Integer{} : std::move(value)};
            }
            const auto* indexed = bv_solver::detail::lookup_indexed(name);
            if (!indexed && name != "divisible")
                throw Error(id.span, "unsupported indexed SyGuS operator: " + name, ErrorCategory::unsupported);
            require(arity == 1 && id.children.size() == (indexed ? indexed->indices + 2 : 3), id,
                    "wrong arity or index count in SyGuS application");
            for (std::size_t i = 2; i < id.children.size(); ++i) {
                const auto& index = id.children[i];
                touch(index);
                require(!index.is_list && index.kind == TokenKind::numeral, index, "expected numeral index");
                if (!indexed) numeral(index.atom, index); // bound Session's conversion too
            }
            bv = indexed != nullptr;
        } else {
            name = symbol(id);
            for (auto scope = &locals; scope; scope = scope->parent) {
                spend(id);
                const auto local = scope->values.find(name);
                if (local != scope->values.end()) {
                    require(!first, e, "SyGuS variable used as a function");
                    return lookup(local->second, e);
                }
            }
            if (name == "true" || name == "false") {
                require(!first, e, "Boolean literal used as a function");
                return {0, !checking && name == "true"};
            }
            const auto helper = helpers_.find(name);
            const auto* definition = target && name == target_name_ ? target
                : helper == helpers_.end() ? nullptr : &helper->second;
            if (definition) {
                require(arity == definition->parameters.size(), e, "wrong SyGuS function arity");
                Scope bindings;
                for (std::size_t i = 0; i < arity; ++i) {
                    auto arg = operand(i);
                    const auto& p = definition->parameters[i];
                    require(arg.width == p.second, e.children[first + i], "wrong SyGuS function argument sort");
                    if (!checking) bindings.values.emplace(p.first, std::move(arg));
                }
                if (checking) return {definition->result, {}};
                // No dynamic capture of caller locals or of declare-var bindings.
                return term(*definition->body, bindings, nullptr, false, depth + 1);
            }
            bv = bv_solver::builtin(name) && !ints::builtin(name);
            require(first && session_.profile_builtin(name), e, "undeclared SyGuS symbol or wrong rank");
        }

        // Give the scalar engine only a head and operand spans, not copies of
        // the source subtrees. Their typed values have already been evaluated.
        SExpr scalar_app;
        scalar_app.is_list = true;
        scalar_app.span = e.span;
        scalar_app.children.push_back(id);
        std::vector<ScalarValue> args;
        std::size_t bits = 0;
        for (std::size_t i = 0; i < arity; ++i) {
            auto arg = operand(i);
            const auto arg_bits = arg.width > 0 ? static_cast<std::size_t>(arg.width) : arg.value.bit_length();
            spend(e, words(arg_bits));
            if (name == "*" && !id.is_list) {
                spend(e, words(bits) * words(arg_bits));
                bits = std::min(max_integer_bits, bits + arg_bits);
            } else {
                bits = std::max(bits, arg_bits);
                if (!id.is_list && (name == "+" || name == "-")) spend(e, words(bits));
            }
            args.push_back(std::move(arg));
            SExpr placeholder;
            placeholder.span = e.children[first + i].span;
            scalar_app.children.push_back(std::move(placeholder));
        }
        if (bv || (id.is_list && name == "divisible")) spend(e, words(bits) * words(bits));
        auto value = session_.evaluate_scalar(scalar_app, args, max_integer_bits, checking);
        if (value.width > 0) spend(e, words(value.width) * words(value.width));
        if (checking) value.value = {};
        return value;
    }
    Definition definition(const SExpr& command, std::string& name) const {
        touch(command);
        require(form(command, "define-fun") && command.children.size() == 5, command,
                "expected SyGuS define-fun");
        touch(command.children[0]);
        name = binding_name(command.children[1]);
        return {parameters(command.children[2]), sort(command.children[3]), &command.children[4]};
    }
    void check_body(const Definition& def) const {
        require(term(*def.body, stand_ins(def.parameters), nullptr, true, 0).width == def.result,
                *def.body, "SyGuS definition result sort mismatch");
    }

public:
    Verifier(const Spec& spec, const SearchLimits& limits, Budget& budget)
        : spec_(spec), budget_(budget), target_{{}, 0, nullptr} {
        // Use the combined scalar signature; Spec parsing owns logic selection.
        session_.bv_logic_ = true;
        target_name_ = binding_name(spec.target);
        target_ = {parameters(spec.parameters), sort(spec.result_sort), nullptr};
        for (const auto& helper : spec.helpers) {
            std::string name;
            auto def = definition(helper, name);
            require(name != target_name_ && !helpers_.count(name), helper, "duplicate SyGuS function name");
            check_body(def);
            helpers_.emplace(std::move(name), std::move(def));
        }
        auto grammar_scope = stand_ins(target_.parameters);
        std::vector<int> sorts;
        for (const auto& nt : spec.grammar) {
            auto name = binding_name(nt.name);
            const int width = sort(nt.sort);
            require(grammar_scope.values.emplace(std::move(name), ScalarValue{width, {}}).second,
                    nt.name, "duplicate SyGuS grammar binding");
            sorts.push_back(width);
        }
        require(!sorts.empty() && sorts.front() == target_.result, spec.result_sort,
                "SyGuS start sort does not match target result");
        for (std::size_t i = 0; i < sorts.size(); ++i)
            for (const auto& production : spec.grammar[i].productions)
                require(term(production, grammar_scope, nullptr, true, 0).width == sorts[i],
                        production, "SyGuS production sort mismatch");

        Scope universals;
        for (const auto& var : spec.variables) {
            touch(var);
            require(var.is_list && var.children.size() == 2, var, "expected SyGuS (symbol sort)");
            auto name = binding_name(var.children[0]);
            const auto width = sort(var.children[1]);
            require(name != target_name_ && !helpers_.count(name) &&
                    universals.values.emplace(name, ScalarValue{width, {}}).second, var,
                    "duplicate SyGuS universal variable");
            variables_.emplace_back(std::move(name), width);
        }
        for (const auto& constraint : spec.constraints)
            require(term(constraint, universals, &target_, true, 0).width == 0, constraint,
                    "SyGuS constraint must have sort Bool");
        const auto cap = std::min(hard_universal_bits, limits.max_universal_bits);
        for (std::size_t i = 0; i < variables_.size(); ++i) {
            const int width = variables_[i].second;
            const auto span = spec.variables[i].span;
            if (width < 0)
                throw Error(span, "universal Int SyGuS verification is unsupported", ErrorCategory::unsupported);
            universal_bits_ += width ? static_cast<std::size_t>(width) : 1;
            if (universal_bits_ > cap)
                throw Error(span, "SyGuS universal bit limit", ErrorCategory::resource_limit);
        }
    }

    bool operator()(const SExpr& candidate) const {
        try {
            std::string name;
            const auto def = definition(candidate, name);
            require(name == target_name_ && def.result == target_.result &&
                    def.parameters.size() == target_.parameters.size(), candidate,
                    "candidate does not match SyGuS target signature");
            for (std::size_t i = 0; i < def.parameters.size(); ++i)
                require(def.parameters[i].second == target_.parameters[i].second, candidate,
                        "candidate does not match SyGuS target parameter sort");
            check_body(def);
            auto assignment = stand_ins(variables_);
            const auto count = std::uint32_t{1} << universal_bits_;
            for (std::uint32_t bits = 0; bits < count; ++bits) {
                spend(candidate);
                unsigned offset = 0;
                for (const auto& var : variables_) {
                    spend(candidate);
                    const auto width = static_cast<unsigned>(std::max(1, var.second));
                    assignment.values.at(var.first).value =
                        Integer((bits >> offset) & ((std::uint32_t{1} << width) - 1));
                    offset += width;
                }
                for (const auto& constraint : spec_.constraints) {
                    const auto value = term(constraint, assignment, &def, false, 0);
                    require(value.width == 0, constraint, "SyGuS replay did not yield Bool");
                    if (value.value == 0) return false;
                }
            }
            return true;
        } catch (const Error& e) {
            if (e.category() == ErrorCategory::resource_limit || e.category() == ErrorCategory::unsupported)
                throw;
            throw Error(e.span(), e.what(), ErrorCategory::unsupported);
        }
    }
};
} // namespace smtlib2::sygus::detail
