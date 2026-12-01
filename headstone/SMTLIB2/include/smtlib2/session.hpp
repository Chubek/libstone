#pragma once
#include "ast.hpp"
#include "bv_solver.hpp"
#include "elaboration.hpp"
#include "incremental_sat.hpp"
#include "ints.hpp"
#include "logic.hpp"
#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace smtlib2 {
namespace detail {
inline Limits session_input_limits(Limits limits) noexcept {
    // Concrete parsing is iterative, but typed syntax and elaboration recurse.
    limits.max_depth = std::min(limits.max_depth, Limits{}.max_depth);
    return limits;
}
}

enum class ResponseKind {
    success, check_result, model, values, assertions, unsat_assumptions, option, info, echo,
    assignment, unsat_core, proof
};
struct BoolModelDefinition {
    std::string name;
    std::vector<std::string> parameters;
    SExpr body;
};
struct ModelResponse { BoolModel bindings; std::vector<BoolModelDefinition> definitions; };
struct ValueBinding { SExpr term; bool value; };
struct ValuesResponse { std::vector<ValueBinding> bindings; };
struct AssertionsResponse { std::vector<SExpr> assertions; };
struct UnsatAssumptionsResponse { std::vector<SExpr> assumptions; };
struct OptionResponse { std::string keyword; bool value; std::string text; };
struct InfoResponse { std::string keyword; std::string value; };
struct EchoResponse { std::string value; };
struct AssignmentResponse { std::vector<std::pair<std::string, bool>> bindings; };
struct UnsatCoreResponse { std::vector<std::string> names; };
struct ProofResponse { std::string proof; bool independently_checked = false; };
struct BVBinding { unsigned width; std::uint64_t value; }; // width 0 denotes Bool
struct BVModelResponse { std::map<std::string, BVBinding> bindings; };
struct BVValuesResponse { std::vector<std::pair<SExpr, BVBinding>> bindings; };
struct IntModelResponse { std::map<std::string, Integer> bindings; };
struct IntValuesResponse { std::vector<std::pair<SExpr, Integer>> bindings; };
using ResponsePayload = std::variant<std::monostate, CheckResult, ModelResponse, ValuesResponse,
                                     AssertionsResponse, UnsatAssumptionsResponse, OptionResponse,
                                     InfoResponse, EchoResponse, BVModelResponse, BVValuesResponse,
                                     AssignmentResponse, UnsatCoreResponse, ProofResponse,
                                     IntModelResponse, IntValuesResponse>;
struct Response {
    std::string text;
    ResponseKind kind = ResponseKind::success;
    ResponsePayload payload;
};

/// State machine for Boolean commands and explicitly selected QF_BV/QF_LIA subsets.
/// Boolean checks retain assertion encodings across checks and assertion-only
/// scope changes; declaration changes discard the cache. Unsupported commands,
/// sorts, and invalid terms throw without changing the current context/result.
/// Legacy defaults allow implicit logic selection; model production defaults to false.
/// @implstring The concrete input is parsed as a batch before dispatch; each
/// command is then syntax-checked and executed in order. `check-sat-assuming`
/// accepts arbitrary Boolean terms, not just propositional literals. Unsat
/// assumption and core queries are reduced by bounded deletion rechecks, so
/// the returned sets are locally minimal, not globally minimal. Replies are
/// gated by the individual options `:produce-models`, `:produce-assertions`,
/// `:produce-assignments`, `:produce-unsat-assumptions`, `:produce-unsat-cores`
/// and `:produce-proofs`; model and value queries require `:produce-models true`
/// and a current sat result, otherwise they raise a semantic error.
/// `get-assignment` is gated by `:produce-assignments` alone and keeps a private
/// model for that query even when model production is false. The seven standard
/// info flags are answered; `:assertion-stack-levels` reports the current
/// push/pop depth. The implementation-specific `:smt-lib-version` and `:status`
/// answers are retained. Production, interactive and random-seed options can be
/// set only in start mode (before `set-logic`; in compatibility mode before the
/// first check command); `:global-declarations` must also precede declarations;
/// `:verbosity`, channels and `:print-success` can be set later. `reset`
/// restores defaults, clears declarations, logic, names and the stack;
/// `reset-assertions` keeps options and first-level declarations, but removes
/// declarations from popped levels unless `:global-declarations` is true.
/// `:interactive-mode` is recorded and reported but
/// gates nothing, while `:verbosity` and `:random-seed` accept numerals. The
/// constructor's `max_variables` bounds Boolean declarations and, for QF_BV,
/// the number of referenced bits (also capped at 64). Boolean model responses include declared constants and normalized
/// defined functions, with free constants replaced by their values to avoid
/// parameter capture. Nonrecursive QF_BV definitions with Bool and 1..64-bit
/// parameters are expanded into simultaneous lets in the BV tape model; QF_LIA
/// definitions and QF_BV recursion remain unsupported. `:named` annotations are
/// accepted only in assertions, must be closed terms of any supported sort, and
/// use names that are fresh in the current signature and unique among active
/// named terms; names from popped or reset scopes may be reused. They are
/// peeled for execution but kept in
/// `get-assertions`; their labels drive `get-assignment` and
/// `get-unsat-core`. `get-proof` emits a solver-specific CNF refutation only
/// when an independently checked certificate exists, including for QF_BV.
/// The checker verifies the emitted CNF, not its translation from source terms;
/// exhausted certificate generation or checking makes get-proof unsupported.
/// `logic_registry` describes
/// the accepted executable fragments; their type checkers reject all other
/// sorts and terms. Omitted logic uses the legacy unchecked Boolean default;
/// `LogicMode::require_explicit` requires set-logic before context commands.
/// Boolean recursive definitions unfold up to 32 calls; exhausted unfolding
/// raises resource_limit; only one recursive definition is supported, model
/// rendering and subsequent definitions are unsupported while it is active.
/// Sort declarations are nominal and capped at arity 128; aliases can resolve
/// to Bool, but no non-Boolean theory is enabled. QF_BV sort declarations and
/// datatypes are unsupported. Output channels accept only their default names: `"stdout"` for regular
/// responses and `"stderr"` for diagnostics. Other strings are unsupported;
/// the library never opens files or redirects process streams. Direct execution
/// returns responses and throws errors; a protocol driver maps both defaults to
/// its caller-supplied output stream. Channels can be set at any time and reset
/// restores their defaults. General theories and full logic coverage are
/// unsupported. QF_LIA accepts conjunctions of affine comparisons over Int
/// constants with syntactically inferred unit-coefficient finite bounds. It
/// invokes a per-check BooleanTheoryPlugin on the conjunction; other Boolean
/// combinations are validated but incomplete, unsupported arithmetic operators
/// are rejected, and incomplete boxes and exhausted checks return unknown. SAT witnesses and finite-box UNSAT
/// certificates are independently checked; source translation is trusted.
/// QF_LIA proof output describes the independently checked finite-box problem
/// and enumeration witnesses; it does not certify source translation or bound
/// derivation. Named assignment queries are unsupported.
/// Unsupported commands and options raise a categorized Error rather than fabricating a
/// response. A standalone Session reports `:error-behavior` as
/// continued-execution: execute throws on errors, and the caller may catch the
/// exception and call execute again, including after a parsing or resource Error.
/// Earlier successful commands in a batch remain effective; no remaining batch
/// commands run after a failure. Commands after `exit`, a pop beyond the base
/// level, and phase/precondition violations are semantic errors. `exit` is
/// terminal. A protocol driver may override the reported value to describe its
/// own stricter error policy. `get-unsat-assumptions` requires the immediately
/// preceding check to have been check-sat-assuming; a locally minimal subset
/// of the original assumption terms is echoed.
class Session {
public:
    explicit Session(std::size_t max_variables = BoolSolver::default_max_variables,
                     SatLimits limits = {}, LogicMode logic_mode = LogicMode::compatibility)
        : max_variables_(max_variables), limits_(limits), logic_mode_(logic_mode) {}
    explicit Session(LogicMode logic_mode)
        : Session(BoolSolver::default_max_variables, {}, logic_mode) {}

    // A null pointer means compatibility execution without an explicit logic.
    const LogicCapabilities* selected_logic() const noexcept { return logic_; }
    LogicMode logic_mode() const noexcept { return logic_mode_; }

    std::vector<Response> execute(std::string_view source, Limits limits = {}) {
        auto commands = parse(source, detail::session_input_limits(limits));
        std::vector<Response> responses;
        for (auto& command : commands) {
            if (exited()) throw Error(command.span, "command after exit", ErrorCategory::semantic);
            // Allocate before dispatch so recording a reply cannot fail after
            // a command commits. Grow only when previously emitted replies fill
            // the buffer, not in proportion to the number of commands parsed.
            if (responses.size() == responses.capacity()) {
                const auto room = responses.max_size() - responses.size();
                if (!room) throw std::length_error("too many SMT-LIB responses");
                responses.reserve(responses.size() + std::min(room, std::max(responses.size(), std::size_t{1})));
            }
            auto response = run(make_command(std::move(command)));
            if (response) responses.push_back(std::move(*response));
        }
        return responses;
    }
    // Boolean solver result; QF_BV has a separate, non-projecting model API.
    const SolveResult& last_result() const noexcept { return last_.result; }
    const std::optional<bv_solver::Result>& last_bv_result() const noexcept { return last_.bv; }
    bool exited() const noexcept { return phase_ == Phase::exited; }
    std::size_t encoded_assertion_count() const noexcept {
        return solver_ ? solver_->encoded_assertion_count() : 0;
    }

private:
    enum class Phase { configuring, active, exited };
    struct NamedTerm { std::string name; SExpr term; };
    struct Assertion {
        SExpr source;                    // as asserted, including annotations
        SExpr term;                      // executable: normalized (Bool) or peeled (BV)
        std::vector<std::string> names;  // top-level :named labels
        std::vector<NamedTerm> named;    // every named subterm
    };
    struct Frame {
        std::vector<std::string> names;
        std::vector<std::string> sort_names;
        std::vector<Assertion> assertions;
    };
    struct Options {
        bool print_success = false;
        bool produce_models = false;
        bool produce_assertions = false;
        bool produce_unsat_assumptions = false;
        bool produce_assignments = false;
        bool produce_unsat_cores = false;
        bool produce_proofs = false;
        bool global_declarations = false;
        bool interactive_mode = false;
    };
    struct BVDefinition {
        std::vector<std::pair<std::string, unsigned>> parameters; // canonical name, width (0 = Bool)
        unsigned result = 0;
        SExpr body; // prior definitions already expanded
    };
    struct LastCheck {
        SolveResult result;
        BoolModel assignment_model;                 // kept even when :produce-models is false
        bv_solver::Model bv_assignment_model;
        std::vector<SExpr> assumptions;
        std::vector<SExpr> proof_assumptions; // normalized assumptions of the last Boolean check
        bool current = false;
        bool assuming = false;
        std::optional<bv_solver::Result> bv;
        std::map<std::string, Integer> integers;
        CheckResult status() const noexcept { return bv ? bv->status : result.status; }
    };
    using Reply = std::optional<Response>;

    static bool named(const SExpr& e, std::string_view text) {
        return !e.is_list && (e.kind == TokenKind::atom || e.kind == TokenKind::quoted_symbol)
            && bool_elaboration::symbol_view(e, e.span) == text;
    }
    // The `!` annotation operator is a reserved word. A quoted |!| is an
    // ordinary symbol and must not be mistaken for one. `(! term)` is a
    // documented extension: the SMT-LIB 2.6 grammar requires attribute+.
    static bool annotation(const SExpr& e) {
        return e.is_list && !e.children.empty() && !e.children.front().is_list
            && e.children.front().kind == TokenKind::reserved
            && e.children.front().atom == "!" && e.children.size() >= 2;
    }
    static std::string named_value(const std::vector<SExpr>& xs, std::size_t& i) {
        const auto& key = xs[i];
        if (++i >= xs.size())
            throw Error(key.span, ":named requires a symbol", ErrorCategory::syntax);
        const auto& value = xs[i];
        if (value.is_list || (value.kind != TokenKind::atom && value.kind != TokenKind::quoted_symbol))
            throw Error(value.span, ":named requires a symbol", ErrorCategory::syntax);
        return std::string(bool_elaboration::symbol_view(value, value.span));
    }
    // Remove annotations anywhere in a term. Annotations are metadata, not
    // semantic operators; the executable term must contain none of them.
    static SExpr strip_all_annotations(const SExpr& e) {
        if (!e.is_list) return e;
        if (annotation(e)) return strip_all_annotations(e.children[1]);
        SExpr result = e;
        for (auto& child : result.children) child = strip_all_annotations(child);
        return result;
    }
    // Collect :named labels attached directly to the assertion. The SMT-LIB
    // unsat core is a subset of these names.
    static void annotation_names(const SExpr& e, std::vector<std::string>& out) {
        // Hold a pointer into the caller-owned tree. Copying a child into its
        // own parent would alias the destination's vector during operator=.
        const SExpr* current = &e;
        while (annotation(*current)) {
            for (std::size_t i = 2; i < current->children.size(); ++i) {
                const auto& key = current->children[i];
                if (!key.is_list && key.kind == TokenKind::keyword && key.atom == ":named")
                    out.push_back(named_value(current->children, i));
            }
            current = &current->children[1];
        }
    }
    // Collect every :named subterm. `get-assignment` reports named Boolean
    // terms; a name may annotate any subexpression, not only a whole assertion.
    static void collect_named(const SExpr& e, std::vector<NamedTerm>& out) {
        if (!e.is_list) return;
        if (annotation(e)) {
            for (std::size_t i = 2; i < e.children.size(); ++i) {
                const auto& key = e.children[i];
                if (!key.is_list && key.kind == TokenKind::keyword && key.atom == ":named")
                    out.push_back({named_value(e.children, i),
                                   strip_all_annotations(e.children[1])});
            }
            collect_named(e.children[1], out);
            return;
        }
        for (const auto& child : e.children) collect_named(child, out);
    }
    static const char* print_bool(bool value) { return value ? "true" : "false"; }
    static std::string int_literal(const Integer& value) {
        return value < 0 ? "(- " + (-value).to_string() + ")" : value.to_string();
    }
    struct SortDefinition {
        std::vector<std::string> parameters;
        std::optional<std::size_t> projection;
        bool concrete_bool = false;
        std::size_t arity = 0;
    };
    static constexpr std::size_t max_sort_parameters = 128;
    using SortSubstitution = std::map<std::string, bool>;

    bool bool_sort(const SyntaxArena& arena, SortSyntaxId id,
                   const SortSubstitution& params = {}, std::size_t depth = 0) const {
        const auto& sort = arena[id];
        if (depth >= 128)
            throw Error(sort.span, "sort expansion limit exceeded", ErrorCategory::resource_limit);
        if (!sort.identifier.indices.empty())
            throw Error(sort.span, "indexed sort unsupported here", ErrorCategory::unsupported);
        const auto name = sort.identifier.symbol.name();
        const auto parameter = params.find(name);
        if (parameter != params.end()) {
            if (!sort.arguments.empty())
                throw Error(sort.span, "sort parameter takes no arguments", ErrorCategory::semantic);
            return parameter->second;
        }
        if (name == "Bool") {
            if (!sort.arguments.empty())
                throw Error(sort.span, "Bool takes no sort arguments", ErrorCategory::semantic);
            return true;
        }
        const auto found = sorts_.find(name);
        if (found == sorts_.end())
            throw Error(sort.span, "unknown sort: " + name, ErrorCategory::semantic);
        if (sort.arguments.size() != found->second.arity)
            throw Error(sort.span, "wrong sort arity: " + name, ErrorCategory::semantic);
        SortSubstitution arguments;
        for (std::size_t i = 0; i < sort.arguments.size(); ++i) {
            const bool arg = bool_sort(arena, sort.arguments[i], params, depth + 1);
            if (found->second.projection) arguments.emplace(found->second.parameters[i], arg);
        }
        if (found->second.projection)
            return arguments.at(found->second.parameters[*found->second.projection]);
        return found->second.concrete_bool;
    }
    void require_bool_sort(const SyntaxArena& arena, SortSyntaxId id) const {
        if (!bool_sort(arena, id))
            throw Error(arena[id].span, "only Bool sorts are executable in this fragment",
                        ErrorCategory::unsupported);
    }
    static std::size_t number(const NumeralSyntax& e) {
        std::size_t n = 0;
        for (char c : e.spelling) {
            const auto digit = std::size_t(c - '0');
            if (n > (std::numeric_limits<std::size_t>::max() - digit) / 10)
                throw Error(e.span, "numeral exceeds supported range", ErrorCategory::resource_limit);
            n = n * 10 + digit;
        }
        return n;
    }
    static std::string symbol_spelling(const std::string& key) {
        // A canonical name may be a reserved word or contain characters not
        // admitted in an unquoted symbol. Only emit a bare token if it is legal.
        const auto legal = [&](const std::string& spelling, TokenKind kind) {
            try {
                const auto tokens = lex(spelling);
                return tokens.size() == 1 && tokens[0].kind == kind && tokens[0].text == spelling;
            } catch (const Error&) {
                return false;
            }
        };
        if (legal(key, TokenKind::atom)) return key;
        const auto quoted = "|" + key + "|";
        // A name that no quoted symbol can spell is not representable on the
        // wire; parsed names never contain '|', '\\', or a control byte.
        if (legal(quoted, TokenKind::quoted_symbol)) return quoted;
        throw std::invalid_argument("symbol cannot be spelled in SMT-LIB: " + key);
    }
    static std::string print_list(const std::vector<SExpr>& list) {
        std::string text = "(";
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (i) text += ' ';
            text += print(list[i]);
        }
        return text + ')';
    }
    static std::string string_contents(const std::string& spelling) {
        std::string value;
        for (std::size_t i = 1; i + 1 < spelling.size(); ++i) {
            value += spelling[i];
            if (spelling[i] == '"') ++i;
        }
        return value;
    }
    static Reply success(bool enabled) {
        if (enabled) return Response{"success", ResponseKind::success, {}};
        return {};
    }
    void invalidate() noexcept {
        last_.result.status = CheckResult::unknown;
        last_.result.model.clear();
        last_.assumptions.clear();
        last_.proof_assumptions.clear();
        last_.current = false;
        last_.assuming = false;
        last_.bv.reset();
        last_.assignment_model.clear();
        last_.bv_assignment_model.clear();
        last_.integers.clear();
    }
    void changed_context() noexcept {
        phase_ = Phase::active;
        invalidate();
    }
    static bool numeric_option(std::string_view keyword) noexcept {
        return keyword == ":verbosity" || keyword == ":random-seed";
    }
    // SMT-LIB 2.6 restricts these options to start mode, which ends at
    // set-logic (or at the first check in compatibility mode without a logic).
    static bool check_gated_option(std::string_view keyword) noexcept {
        return keyword == ":produce-models" || keyword == ":produce-assertions"
            || keyword == ":produce-unsat-assumptions" || keyword == ":produce-assignments"
            || keyword == ":produce-unsat-cores" || keyword == ":produce-proofs"
            || keyword == ":interactive-mode" || keyword == ":global-declarations";
    }
    static bool channel_option(std::string_view keyword) noexcept {
        return keyword == ":regular-output-channel" || keyword == ":diagnostic-output-channel";
    }
    static const char* channel_default(std::string_view keyword) noexcept {
        return keyword == ":regular-output-channel" ? "\"stdout\"" : "\"stderr\"";
    }
    static bool word(const SExpr& e, std::string_view text) {
        return !e.is_list && (e.kind == TokenKind::atom || e.kind == TokenKind::reserved)
            && e.atom == text;
    }
    static bool form(const SExpr& e, std::string_view text) {
        return e.is_list && !e.children.empty() && word(e.children.front(), text);
    }
    static SExpr token(TokenKind kind, std::string text, Span span) {
        SExpr out;
        out.kind = kind;
        out.atom = std::move(text);
        out.span = span;
        return out;
    }
    static SExpr symbol_token(const std::string& key, Span span) {
        auto spelling = symbol_spelling(key);
        return token(spelling.size() >= 2 && spelling.front() == '|'
                         ? TokenKind::quoted_symbol : TokenKind::atom,
                     std::move(spelling), span);
    }
    unsigned bv_sort_width(const SyntaxArena& arena, SortSyntaxId id) const {
        const auto& sort = arena[id];
        const auto name = sort.identifier.symbol.name();
        if (!sort.arguments.empty())
            throw Error(sort.span, "define-fun supports only Bool and bit-vector sorts",
                        ErrorCategory::unsupported);
        if (name == "Bool" && sort.identifier.indices.empty()) return 0;
        if (name == "BitVec" && sort.identifier.indices.size() == 1
            && std::holds_alternative<NumeralSyntax>(sort.identifier.indices[0])) {
            const auto n = number(std::get<NumeralSyntax>(sort.identifier.indices[0]));
            if (!n)
                throw Error(sort.span, "bit-vector width must be positive", ErrorCategory::semantic);
            if (n > 64)
                throw Error(sort.span, "supported bit-vector widths are 1..64",
                            ErrorCategory::unsupported);
            return static_cast<unsigned>(n);
        }
        throw Error(sort.span, "define-fun supports Bool and (_ BitVec n), 1 <= n <= 64, only",
                    ErrorCategory::unsupported);
    }
    static unsigned bv_width(const SExpr& term, const bv_solver::Environment& env) {
        try { return bv_solver::width(term, env); }
        catch (const Error& e) {
            if (e.category() == ErrorCategory::unspecified)
                throw Error(e.span(), e.what(), ErrorCategory::semantic);
            throw;
        }
    }
    static std::uint64_t bv_value(const SExpr& term, const bv_solver::Environment& env,
                                  const bv_solver::Model& model) {
        try { return bv_solver::value(term, env, model); }
        catch (const Error& e) {
            if (e.category() == ErrorCategory::unspecified)
                throw Error(e.span(), e.what(), ErrorCategory::semantic);
            throw;
        }
    }
    static SExpr bv_application(const BVDefinition& definition,
                                const std::vector<SExpr>& arguments, Span span) {
        if (definition.parameters.empty()) return definition.body;
        SExpr bindings;
        bindings.is_list = true;
        bindings.span = span;
        for (std::size_t i = 0; i < definition.parameters.size(); ++i) {
            SExpr binding;
            binding.is_list = true;
            binding.span = span;
            binding.children.push_back(symbol_token(definition.parameters[i].first, span));
            binding.children.push_back(arguments[i]);
            bindings.children.push_back(std::move(binding));
        }
        SExpr out;
        out.is_list = true;
        out.span = span;
        out.children.push_back(token(TokenKind::reserved, "let", span));
        out.children.push_back(std::move(bindings));
        out.children.push_back(definition.body);
        return out;
    }
    // Nonrecursive definitions become simultaneous lets in the BV tape model.
    // Locally bound names shadow definition names; RHSs see the outer scope.
    SExpr inline_bv(const SExpr& e, const std::set<std::string>& shadowed,
                    Span use, std::size_t depth = 0) const {
        if (depth > 256)
            throw Error(e.span, "BV definition expansion limit exceeded",
                        ErrorCategory::resource_limit);
        if (!e.is_list) {
            if (e.kind == TokenKind::atom || e.kind == TokenKind::quoted_symbol) {
                const auto key = bool_elaboration::symbol_view(e, e.span);
                const auto found = bv_definitions_.find(std::string(key));
                if (found != bv_definitions_.end() && !shadowed.count(std::string(key))
                    && found->second.parameters.empty())
                    return found->second.body;
            }
            return e;
        }
        if (e.children.empty()) return e;
        if (annotation(e)) return inline_bv(e.children[1], shadowed, use, depth + 1);
        if (form(e, "forall") || form(e, "exists") || form(e, "match")
            || form(e, "par") || form(e, "as"))
            throw Error(e.span, "unsupported QF_BV term form in a definition",
                        ErrorCategory::unsupported);
        if (form(e, "let")) {
            if (e.children.size() != 3 || !e.children[1].is_list)
                throw Error(e.span, "expected (let ((symbol term) ...) term)",
                            ErrorCategory::syntax);
            auto nested = shadowed;
            std::set<std::string> added;
            for (const auto& binding : e.children[1].children) {
                if (!binding.is_list || binding.children.empty())
                    throw Error(binding.span, "expected (symbol term) binding",
                                ErrorCategory::syntax);
                const auto key = bool_elaboration::symbol_view(binding.children[0], binding.children[0].span);
                if (bv_solver::builtin(key) || !added.insert(std::string(key)).second)
                    throw Error(binding.children[0].span, "invalid or duplicate let binding: "
                                + std::string(key), ErrorCategory::semantic);
                nested.insert(std::string(key));
            }
            SExpr out = e;
            for (auto& binding : out.children[1].children)
                binding.children[1] = inline_bv(binding.children[1], shadowed, use, depth + 1);
            out.children[2] = inline_bv(e.children[2], nested, use, depth + 1);
            return out;
        }
        const auto& head = e.children.front();
        if (!head.is_list && (head.kind == TokenKind::atom || head.kind == TokenKind::quoted_symbol)) {
            const auto key = bool_elaboration::symbol_view(head, head.span);
            const auto found = bv_definitions_.find(std::string(key));
            if (found != bv_definitions_.end() && !shadowed.count(std::string(key))) {
                if (e.children.size() - 1 != found->second.parameters.size())
                    throw Error(e.span, "wrong arity for " + std::string(key),
                                ErrorCategory::semantic);
                std::vector<SExpr> arguments;
                for (std::size_t i = 1; i < e.children.size(); ++i)
                    arguments.push_back(inline_bv(e.children[i], shadowed, use, depth + 1));
                return bv_application(found->second, arguments, use);
            }
        }
        SExpr out = e;
        for (std::size_t i = 0; i < e.children.size(); ++i) {
            if (i == 0 && head.is_list) { out.children[i] = head; continue; }
            out.children[i] = inline_bv(e.children[i], shadowed, use, depth + 1);
        }
        return out;
    }
    void define_bv(const FunctionDefinitionSyntax& definition, const SyntaxArena& arena,
                   const SExpr& source) {
        const auto& signature = definition.signature;
        auto name = signature.symbol.name();
        if (bv_solver::builtin(name) || bv_environment_.count(name)
            || bv_definitions_.count(name) || environment_.count(name)
            || int_environment_.count(name))
            throw Error(signature.symbol.span, "symbol already declared: " + signature.symbol.spelling,
                        ErrorCategory::semantic);
        BVDefinition stored;
        stored.result = bv_sort_width(arena, signature.result);
        auto typing = bv_environment_;
        std::set<std::string> seen;
        for (const auto& parameter : signature.parameters) {
            auto key = parameter.symbol.name();
            if (bv_solver::builtin(key) || !seen.insert(key).second)
                throw Error(parameter.symbol.span, "invalid or duplicate definition parameter: " + key,
                            ErrorCategory::semantic);
            const auto width = bv_sort_width(arena, parameter.sort);
            stored.parameters.emplace_back(key, width);
            typing[key] = width;
        }
        stored.body = inline_bv(strip_all_annotations(source), {}, source.span);
        if (bv_width(stored.body, typing) != stored.result)
            throw Error(source.span, "define-fun body has the wrong sort", ErrorCategory::semantic);
        if (options_.global_declarations) {
            bv_definitions_.emplace(std::move(name), std::move(stored));
        } else {
            auto& names = frames_.back().names;
            names.push_back(name);
            try { bv_definitions_.emplace(std::move(name), std::move(stored)); }
            catch (...) { names.pop_back(); throw; }
        }
        declarations_made_ = true;
        solver_.reset();
        changed_context();
    }
    static bool Options::* option(std::string_view keyword, Span span) {
        if (keyword == ":print-success") return &Options::print_success;
        if (keyword == ":produce-models") return &Options::produce_models;
        if (keyword == ":produce-assertions") return &Options::produce_assertions;
        if (keyword == ":produce-unsat-assumptions") return &Options::produce_unsat_assumptions;
        if (keyword == ":produce-assignments") return &Options::produce_assignments;
        if (keyword == ":produce-unsat-cores") return &Options::produce_unsat_cores;
        if (keyword == ":produce-proofs") return &Options::produce_proofs;
        if (keyword == ":global-declarations") return &Options::global_declarations;
        // Incremental interaction is accepted and reported, but it does not
        // enable the queries that :produce-assertions and the other production
        // options gate individually.
        if (keyword == ":interactive-mode") return &Options::interactive_mode;
        throw Error(span, "unsupported option: " + std::string(keyword), ErrorCategory::unsupported);
    }
    SExpr normalize(const SExpr& term, const std::vector<std::string>& params = {}) const {
        try {
            return normalize_bool(term, environment_, params);
        } catch (const UnsupportedBool& e) {
            throw Error(e.span(), e.what(), e.category());
        }
    }
    std::string new_name(const SymbolSyntax& name) const {
        auto key = name.name();
        if (is_bool_builtin(key) || environment_.count(key))
            throw Error(name.span, "symbol already declared: " + name.spelling,
                        ErrorCategory::semantic);
        return key;
    }
    void declare(std::string key, BoolDefinition definition) {
        if (options_.global_declarations) {
            environment_.emplace(std::move(key), std::move(definition));
        } else {
            auto& names = frames_.back().names;
            names.push_back(key);
            try {
                environment_.emplace(std::move(key), std::move(definition));
            } catch (...) {
                names.pop_back();
                throw;
            }
        }
        declarations_made_ = true;
        solver_.reset();
        changed_context();
    }
    void drop_names(const Frame& frame) {
        if (!frame.names.empty()) solver_.reset();
        for (const auto& key : frame.names) {
            environment_.erase(key);
            bv_definitions_.erase(key);
            bv_environment_.erase(key);
            int_environment_.erase(key);
        }
        for (const auto& key : frame.sort_names) sorts_.erase(key);
        // Named labels have the same scoping as the declarations produced by
        // their inline definitions: pop/reset-assertions makes them reusable.
        for (const auto& assertion : frame.assertions)
            for (const auto& entry : assertion.named) named_names_.erase(entry.name);
    }
    void require_sat(Span span, const char* query) const {
        if (!options_.produce_models)
            throw Error(span, std::string(query) + " requires :produce-models true",
                        ErrorCategory::semantic);
        if (!last_.current || last_.status() != CheckResult::sat)
            throw Error(span, std::string(query) + " requires a current sat result",
                        ErrorCategory::semantic);
    }
    Reply check(std::vector<SExpr> literals = {}, bool assuming = false) {
        const auto record_check = [&](CheckResult status, std::vector<SExpr> proof_terms) noexcept {
            if (!options_.produce_unsat_assumptions || status != CheckResult::unsat) literals.clear();
            last_.assumptions = std::move(literals);
            last_.proof_assumptions = std::move(proof_terms);
            last_.current = true;
            last_.assuming = assuming;
            phase_ = Phase::active;
            start_mode_ = false;
        };
        const auto check_reply = [](CheckResult status) -> Reply {
            return Response{to_string(status), ResponseKind::check_result, status};
        };
        std::vector<SExpr> executable;
        if (lia_logic_) {
            auto terms = assertion_terms();
            terms.insert(terms.end(), literals.begin(), literals.end());
            auto problem = ints::translate(int_environment_, terms, limits_.max_work);
            ints::Plugin plugin(std::move(problem), limits_.max_work);
            plugin.assign(1, 0);
            std::vector<int> explanation;
            const auto checked = plugin.check(explanation);
            auto status = CheckResult::unknown;
            if (checked == TheoryCheck::consistent && plugin.construct_model()) status = CheckResult::sat;
            else if (checked == TheoryCheck::conflict && explanation == std::vector<int>{-1}) status = CheckResult::unsat;
            auto response = check_reply(status);
            std::map<std::string, Integer> model;
            if (status == CheckResult::sat && options_.produce_models)
                for (std::size_t i = 0; i < plugin.problem().names.size(); ++i)
                    model.emplace(plugin.problem().names[i], plugin.result().model[i]);
            last_.result = {status, {}};
            last_.assignment_model.clear();
            last_.bv_assignment_model.clear();
            last_.integers = std::move(model);
            last_.bv.reset();
            executable = literals;
            record_check(status, std::move(executable));
            return response;
        }
        if (bv_logic_) {
            for (const auto& literal : literals) {
                auto expanded = inline_bv(strip_all_annotations(literal), {}, literal.span);
                if (bv_width(expanded, bv_environment_) != 0)
                    throw Error(literal.span, "check-sat-assuming requires Boolean terms",
                                ErrorCategory::semantic);
                executable.push_back(std::move(expanded));
            }
            auto terms = executable;
            for (const auto& f : frames_)
                for (const auto& a : f.assertions) terms.push_back(a.term);
            auto solved = bv_solver::check(bv_environment_, terms,
                                           std::min<std::size_t>(64, max_variables_), limits_.max_work);
            const auto status = solved.status;
            if (status == CheckResult::sat && options_.produce_assignments)
                last_.bv_assignment_model = solved.model;
            else last_.bv_assignment_model.clear();
            if (!options_.produce_models) solved.model.clear();
            auto response = check_reply(status);
            last_.bv = std::move(solved);
            record_check(status, std::move(executable));
            return response;
        }
        std::vector<SExpr> terms;
        for (const auto& literal : literals) executable.push_back(normalize(literal));
        terms = executable;
        std::optional<IncrementalBoolSolver> fresh;
        if (!solver_) {
            std::vector<std::string> variables;
            for (const auto& entry : environment_)
                if (!entry.second.body && entry.second.parameters.empty()) variables.push_back(entry.first);
            fresh.emplace(variables, limits_, max_variables_);
            for (std::size_t i = 0; i < frames_.size(); ++i) {
                if (i) fresh->push();
                for (const auto& a : frames_[i].assertions) fresh->assert_formula(a.term);
            }
        }
        // An existing solver can grow its active encoding on success. Prepare
        // all possible replies before the check so rendering cannot interrupt
        // the commit after that encoding becomes visible.
        std::array<Reply, 3> replies{check_reply(CheckResult::sat), check_reply(CheckResult::unsat),
                                     check_reply(CheckResult::unknown)};
        auto solved = (fresh ? *fresh : *solver_).check(terms);
        const auto status = solved.status;
        if (status == CheckResult::sat && options_.produce_assignments)
            last_.assignment_model = solved.model;
        else last_.assignment_model.clear();
        if (!options_.produce_models) solved.model.clear();
        if (fresh) solver_.emplace(std::move(*fresh));
        last_.result = std::move(solved);
        record_check(status, std::move(executable));
        return std::move(replies[status == CheckResult::sat ? 0 : status == CheckResult::unsat ? 1 : 2]);
    }
    static constexpr std::size_t max_core_rechecks = 64;

    std::vector<SExpr> assertion_terms() const {
        std::vector<SExpr> out;
        for (const auto& frame : frames_)
            for (const auto& assertion : frame.assertions) out.push_back(assertion.term);
        return out;
    }
    // Re-run the current assertions and a chosen assumption subset without
    // changing session state. Used only to reduce unsat sets.
    bool unsat_with(const std::vector<SExpr>& assertions,
                    const std::vector<SExpr>& assumptions) const {
        std::vector<SExpr> terms = assertions;
        terms.insert(terms.end(), assumptions.begin(), assumptions.end());
        if (lia_logic_) {
            ints::Plugin plugin(ints::translate(int_environment_, terms, limits_.max_work), limits_.max_work);
            plugin.assign(1, 0);
            std::vector<int> explanation;
            return plugin.check(explanation) == TheoryCheck::conflict && explanation == std::vector<int>{-1};
        }
        if (bv_logic_)
            return bv_solver::check(bv_environment_, terms,
                                    std::min<std::size_t>(64, max_variables_), limits_.max_work).status
                   == CheckResult::unsat;
        std::vector<std::string> variables;
        for (const auto& entry : environment_)
            if (!entry.second.body && entry.second.parameters.empty()) variables.push_back(entry.first);
        return BoolSolver(max_variables_, limits_).check(variables, terms).status == CheckResult::unsat;
    }
    static SExpr model_definition_body(const SExpr& term, const BoolModel& bindings) {
        auto result = term;
        if (result.is_list) {
            for (std::size_t i = 1; i < result.children.size(); ++i)
                result.children[i] = model_definition_body(result.children[i], bindings);
        } else if (result.kind == TokenKind::lparen) {
            result.kind = TokenKind::atom;
            result.atom = symbol_spelling(result.atom);
        } else {
            const auto key = bool_elaboration::symbol_view(result, result.span);
            const auto found = bindings.find(std::string(key));
            if (found != bindings.end()) {
                result.kind = TokenKind::atom;
                result.atom = print_bool(found->second);
            }
        }
        return result;
    }
    Reply model(Span span) const {
        require_sat(span, "get-model");
        if (lia_logic_) {
            IntModelResponse payload{last_.integers};
            std::string text = "(";
            for (const auto& entry : payload.bindings)
                text += "\n  (define-fun " + symbol_spelling(entry.first) + " () Int " + int_literal(entry.second) + ")";
            return Response{text + "\n)", ResponseKind::model, std::move(payload)};
        }
        std::string text = "(";
        if (last_.bv) {
            BVModelResponse payload;
            for (const auto& entry : last_.bv->model) {
                const auto w = bv_environment_.at(entry.first);
                payload.bindings.emplace(entry.first, BVBinding{w, entry.second});
                text += "\n  (define-fun " + symbol_spelling(entry.first) + " () "
                     + (w ? "(_ BitVec " + std::to_string(w) + ")" : "Bool") + " "
                     + bv_solver::literal(w, entry.second) + ")";
            }
            return Response{text + "\n)", ResponseKind::model, std::move(payload)};
        }
        ModelResponse payload{last_.result.model, {}};
        for (const auto& entry : payload.bindings)
            text += "\n  (define-fun " + symbol_spelling(entry.first)
                 + " () Bool " + print_bool(entry.second) + ")";
        for (const auto& entry : environment_) {
            if (!entry.second.body) continue;
            if (entry.second.recursive)
                throw Error(span, "model for recursive definitions is unsupported",
                            ErrorCategory::unsupported);
            auto body = model_definition_body(*entry.second.body, payload.bindings);
            text += "\n  (define-fun " + symbol_spelling(entry.first) + " (";
            for (std::size_t i = 0; i < entry.second.parameters.size(); ++i) {
                if (i) text += ' ';
                text += "(" + symbol_spelling(entry.second.parameters[i]) + " Bool)";
            }
            text += ") Bool " + print(body) + ")";
            payload.definitions.push_back({entry.first, entry.second.parameters, std::move(body)});
        }
        text += "\n)";
        return Response{std::move(text), ResponseKind::model, std::move(payload)};
    }
    Reply values(const SExpr& terms) const {
        require_sat(terms.span, "get-value");
        if (lia_logic_) {
            IntValuesResponse payload;
            std::string text = "(";
            std::vector<std::string> names(int_environment_.begin(), int_environment_.end());
            for (const auto& term : terms.children) {
                const auto a = ints::expression(term, names);
                Integer value = a.constant;
                for (std::size_t i = 0; i < names.size(); ++i)
                    value += a.coefficients[i] * last_.integers.at(names[i]);
                if (!payload.bindings.empty()) text += ' ';
                text += "(" + print(term) + " " + int_literal(value) + ")";
                payload.bindings.emplace_back(term, std::move(value));
            }
            return Response{text + ')', ResponseKind::values, std::move(payload)};
        }
        if (last_.bv) {
            BVValuesResponse payload;
            std::string text = "(";
            for (const auto& term : terms.children) {
                const auto expanded = inline_bv(strip_all_annotations(term), {}, term.span);
                const auto w = bv_width(expanded, bv_environment_);
                const auto v = bv_value(expanded, bv_environment_, last_.bv->model);
                if (!payload.bindings.empty()) text += ' ';
                text += "(" + print(term) + " " + bv_solver::literal(w, v) + ")";
                payload.bindings.emplace_back(term, BVBinding{w, v});
            }
            return Response{text + ')', ResponseKind::values, std::move(payload)};
        }
        ValuesResponse payload;
        std::string text = "(";
        for (const auto& term : terms.children) {
            const auto normalized = normalize(term);
            bool value = false;
            if (!BoolSolver::evaluate(normalized, last_.result.model, value))
                throw Error(term.span, "cannot evaluate term in model", ErrorCategory::semantic);
            if (!payload.bindings.empty()) text += ' ';
            text += "(" + print(term) + " " + print_bool(value) + ")";
            payload.bindings.push_back({term, value});
        }
        return Response{text + ')', ResponseKind::values, std::move(payload)};
    }
    Reply get_info(const KeywordSyntax& key) const {
        std::string value;
        if (key.spelling == ":name") value = "\"SMTLIB2\"";
        else if (key.spelling == ":version") value = "\"0.1.0\"";
        else if (key.spelling == ":authors") value = "\"Libstone\"";
        else if (key.spelling == ":error-behavior") value = "continued-execution";
        else if (key.spelling == ":smt-lib-version") value = "2.6";
        else if (key.spelling == ":all-statistics") {
            if (!last_.current || (last_.status() != CheckResult::sat
                                   && last_.status() != CheckResult::unsat))
                throw Error(key.span, "all-statistics requires a sat or unsat check result",
                            ErrorCategory::semantic);
            value = "()";
        }
        else if (key.spelling == ":assertion-stack-levels")
            value = std::to_string(frames_.size() - 1);
        else if (key.spelling == ":status") {
            if (!status_)
                throw Error(key.span, "status was not set with set-info", ErrorCategory::semantic);
            value = *status_;
        } else if (key.spelling == ":reason-unknown") {
            if (!last_.current || last_.status() != CheckResult::unknown)
                throw Error(key.span, "reason-unknown requires a current unknown result",
                            ErrorCategory::semantic);
            value = last_.bv ? "\"" + last_.bv->reason + "\"" : "incomplete";
        } else throw Error(key.span, "unsupported info keyword: " + key.spelling,
                           ErrorCategory::unsupported);
        return Response{"(" + key.spelling + " " + value + ")", ResponseKind::info,
                        InfoResponse{key.spelling, std::move(value)}};
    }
    void set_info(const AttributeSyntax& info) {
        const auto& value = info.value;
        const auto span = value ? value->span : info.span;
        if (info.keyword == ":smt-lib-version") {
            if (!value || value->is_list || value->kind != TokenKind::decimal
                || value->atom.compare(0, 3, "2.6") != 0
                || value->atom.find_first_not_of('0', 3) != std::string::npos)
                throw Error(span, "only SMT-LIB 2.6 is supported", ErrorCategory::semantic);
        } else if (info.keyword == ":status") {
            if (!value || (!named(*value, "sat") && !named(*value, "unsat") && !named(*value, "unknown")))
                throw Error(span, "expected status sat, unsat, or unknown", ErrorCategory::syntax);
            status_ = std::string(bool_elaboration::symbol_view(*value, value->span));
        }
        // SMT-LIB metadata does not change the assertion context or a result.
    }
    Reply set_option(const AttributeSyntax& attribute, Span key_span) {
        const auto& value = attribute.value;
        // An unsupported standard option is rejected explicitly; its default
        // is still reported by get-option.
        if (attribute.keyword == ":reproducible-resource-limit")
            throw Error(key_span, "unsupported option: " + std::string(attribute.keyword),
                        ErrorCategory::unsupported);
        if (channel_option(attribute.keyword)) {
            if (!value || value->is_list || value->kind != TokenKind::string_literal)
                throw Error(value ? value->span : key_span, "expected string output channel",
                            ErrorCategory::syntax);
            if (value->atom != channel_default(attribute.keyword))
                throw Error(value->span, "output channel redirection is not supported",
                            ErrorCategory::unsupported);
            // The only accepted value is the stored default; neither the session
            // nor its driver owns a destination for an arbitrary channel name.
            return success(options_.print_success);
        }
        if (numeric_option(attribute.keyword)) {
            if (attribute.keyword == ":random-seed" && !start_mode_)
                throw Error(key_span, "random-seed must be set in start mode",
                            ErrorCategory::semantic);
            if (!value || value->is_list || value->kind != TokenKind::numeral)
                throw Error(value ? value->span : key_span, "expected numeral option value",
                            ErrorCategory::syntax);
            (void)number(NumeralSyntax{value->atom, value->span});
            auto reply = success(options_.print_success);
            numeric_options_[attribute.keyword] = value->atom;
            return reply;
        }
        const auto member = option(attribute.keyword, key_span);
        if (member == &Options::global_declarations
            && (declarations_made_ || !start_mode_))
            throw Error(key_span, "global-declarations must be set in start mode before declarations",
                        ErrorCategory::semantic);
        if (member != &Options::global_declarations && member != &Options::print_success
            && check_gated_option(attribute.keyword) && !start_mode_)
            throw Error(key_span, "option must be set in start mode",
                        ErrorCategory::semantic);
        if (!value || value->is_list || value->kind != TokenKind::atom
            || (value->atom != "true" && value->atom != "false"))
            throw Error(value ? value->span : key_span, "expected Boolean option value", ErrorCategory::syntax);
        const bool enabled = value->atom == "true";
        auto reply = success(member == &Options::print_success ? enabled : options_.print_success);
        options_.*member = enabled;
        return reply;
    }
    void define(const FunctionDefinitionSyntax& definition, const SyntaxArena& arena, const SExpr& source,
                bool recursive = false) {
        const auto& signature = definition.signature;
        auto name = new_name(signature.symbol);
        require_bool_sort(arena, signature.result);
        std::vector<std::string> params;
        std::set<std::string> seen;
        for (const auto& param : signature.parameters) {
            require_bool_sort(arena, param.sort);
            auto key = param.symbol.name();
            bool_elaboration::require_bindable(key, param.symbol.span);
            if (!seen.insert(key).second)
                throw Error(param.symbol.span, "duplicate function parameter",
                            ErrorCategory::semantic);
            params.push_back(std::move(key));
        }
        if (recursive) {
            // Validate every branch against a temporary self signature. The
            // self application is a placeholder only during validation.
            auto validation = environment_;
            for (const auto& entry : validation)
                if (entry.second.recursive)
                    throw Error(source.span, "multiple recursive definitions are unsupported",
                                ErrorCategory::unsupported);
            validation.emplace(name, BoolDefinition{params, {}, false});
            try {
                // A temporary normalized false body validates recursive calls
                // without unfolding, while preserving all argument checks.
                validation[name].body = parse("false").front();
                normalize_bool(source, validation, params);
            } catch (const UnsupportedBool& e) {
                throw Error(e.span(), e.what(), e.category());
            }
            declare(std::move(name), BoolDefinition{std::move(params), source, true});
        } else {
            // Store a normalized snapshot as before; it cannot safely refer to
            // a recursive body whose expansion depends on future arguments.
            for (const auto& entry : environment_)
                if (entry.second.recursive)
                    throw Error(source.span, "nonrecursive definitions after recursive definitions are unsupported",
                                ErrorCategory::unsupported);
            auto body = normalize(source, params);
            declare(std::move(name), BoolDefinition{std::move(params), std::move(body)});
        }
    }
    void add_sort(const SymbolSyntax& symbol, SortDefinition definition) {
        const auto key = symbol.name();
        if (key == "Bool" || key == "BitVec" || sorts_.count(key))
            throw Error(symbol.span, "sort already declared: " + key, ErrorCategory::semantic);
        auto inserted = sorts_.emplace(key, std::move(definition));
        try {
            if (!options_.global_declarations) frames_.back().sort_names.push_back(key);
        } catch (...) {
            sorts_.erase(inserted.first);
            throw;
        }
        declarations_made_ = true;
        changed_context();
    }
    void scopes(const NumeralSyntax& count, bool push) {
        const auto n = number(count);
        if (n == 0) return;
        if (push) {
            constexpr std::size_t max_frames = 1025; // includes the base frame
            if (n > max_frames - frames_.size())
                throw Error(count.span, "scope limit exceeded", ErrorCategory::resource_limit);
            frames_.resize(frames_.size() + n);
            try {
                if (solver_) solver_->push_scopes(n);
            } catch (...) {
                frames_.resize(frames_.size() - n);
                throw;
            }
        } else {
            if (n >= frames_.size())
                throw Error(count.span, "pop exceeds assertion stack level",
                            ErrorCategory::semantic);
            // Session and solver scopes are pushed together, so a short pop is
            // an internal inconsistency rather than an input error. Check it
            // before any of this scope's state is discarded.
            if (solver_ && !solver_->pop(n))
                throw std::logic_error("Boolean scope depth diverged");
            const auto end = frames_.size() - n;
            for (auto i = end; i < frames_.size(); ++i) drop_names(frames_[i]);
            frames_.resize(end);
        }
        changed_context();
    }
    void reset(bool full) {
        solver_.reset();
        if (full) {
            bv_logic_ = false;
            lia_logic_ = false;
            int_environment_.clear();
            logic_ = nullptr;
            bv_environment_.clear();
            options_ = {};
            environment_.clear();
            bv_definitions_.clear();
            named_names_.clear();
            sorts_.clear();
            status_.reset();
            numeric_options_.clear();
            declarations_made_ = false;
            phase_ = Phase::configuring;
            start_mode_ = true;
        } else {
            // Popped levels lose their declarations; the first level cannot be
            // popped, so its declarations survive reset-assertions. Only its
            // assertions and their named labels are removed.
            for (std::size_t i = 1; i < frames_.size(); ++i) drop_names(frames_[i]);
            for (const auto& assertion : frames_.front().assertions)
                for (const auto& entry : assertion.named) named_names_.erase(entry.name);
            Frame first = std::move(frames_.front());
            first.assertions.clear();
            frames_.resize(1);
            frames_.front() = std::move(first);
        }
        if (full) {
            frames_.resize(1);
            frames_.front() = {};
        }
        invalidate();
    }
    Reply assertions(Span span) const {
        if (!options_.produce_assertions)
            throw Error(span, "get-assertions requires :produce-assertions",
                        ErrorCategory::semantic);
        AssertionsResponse payload;
        for (const auto& f : frames_)
            for (const auto& a : f.assertions) payload.assertions.push_back(a.source);
        return Response{print_list(payload.assertions), ResponseKind::assertions, std::move(payload)};
    }
    Reply unsat_assumptions(Span span) const {
        if (!options_.produce_unsat_assumptions || !last_.current
            || last_.status() != CheckResult::unsat || !last_.assuming)
            throw Error(span, "get-unsat-assumptions requires enabled production and a current unsat assumption check",
                        ErrorCategory::semantic);
        const auto base = assertion_terms();
        std::vector<std::size_t> indices;
        for (std::size_t i = 0; i < last_.proof_assumptions.size(); ++i) indices.push_back(i);
        std::size_t budget = max_core_rechecks;
        for (std::size_t k = 0; k < indices.size() && budget;) {
            --budget;
            std::vector<SExpr> trial;
            for (std::size_t j = 0; j < indices.size(); ++j)
                if (j != k) trial.push_back(last_.proof_assumptions[indices[j]]);
            if (unsat_with(base, trial)) indices.erase(indices.begin() + k);
            else ++k;
        }
        std::vector<SExpr> reduced;
        for (const auto index : indices) reduced.push_back(last_.assumptions[index]);
        return Response{print_list(reduced), ResponseKind::unsat_assumptions,
                        UnsatAssumptionsResponse{reduced}};
    }
    // SMT-LIB 2.6 allows :named on any closed subterm in a command argument;
    // this implementation expands named terms only in assertions. Other
    // positions are rejected explicitly rather than silently ignored.
    static void reject_named_annotations(const SExpr& e, Span span) {
        if (!e.is_list) return;
        for (const auto& child : e.children) {
            if (!child.is_list && child.kind == TokenKind::keyword && child.atom == ":named")
                throw Error(span, ":named annotations outside assertions are unsupported",
                            ErrorCategory::unsupported);
            reject_named_annotations(child, span);
        }
    }
    void require_closed_named(const SExpr& term, const std::set<std::string>& bound,
                              Span use) const {
        // A :named term may have any supported sort; only closed Boolean labels
        // are reported by get-assignment. The elaboration below proves closure
        // and well-sortedness with bound names removed from the signature.
        const auto plain = strip_all_annotations(term);
        if (lia_logic_) {
            auto env = int_environment_;
            for (const auto& name : bound) env.erase(name);
            try {
                const auto parsed = ints::translate(env, {plain}, limits_.max_work);
                if (parsed.budget_exhausted)
                    throw Error(use, "QF_LIA translation budget exhausted",
                                ErrorCategory::resource_limit);
            } catch (const Error& e) {
                if (e.category() == ErrorCategory::semantic)
                    throw Error(e.span(), ":named term is not a closed QF_LIA formula: "
                                + std::string(e.what()), ErrorCategory::unsupported);
                throw;
            }
        } else if (bv_logic_) {
            auto env = bv_environment_;
            for (const auto& name : bound) env.erase(name);
            try {
                (void)bv_width(inline_bv(plain, bound, use), env);
            } catch (const Error& e) {
                if (e.category() == ErrorCategory::semantic)
                    throw Error(e.span(), ":named term must be closed and well-sorted: "
                                + std::string(e.what()), ErrorCategory::semantic);
                throw;
            }
        } else {
            auto env = environment_;
            for (const auto& name : bound) env.erase(name);
            try { (void)normalize_bool(plain, env); }
            catch (const UnsupportedBool& e) { throw Error(e.span(), e.what(), e.category()); }
            catch (const Error& e) {
                if (e.category() == ErrorCategory::semantic)
                    throw Error(e.span(), ":named term must be closed and well-sorted: "
                                + std::string(e.what()), ErrorCategory::semantic);
                throw;
            }
        }
    }
    void validate_named_terms(const SExpr& e, const std::set<std::string>& bound,
                              Span use) const {
        if (!e.is_list) return;
        if (annotation(e)) {
            bool has_named = false;
            for (std::size_t i = 2; i < e.children.size(); ++i)
                if (!e.children[i].is_list && e.children[i].kind == TokenKind::keyword
                    && e.children[i].atom == ":named") has_named = true;
            if (has_named) require_closed_named(e.children[1], bound, use);
            validate_named_terms(e.children[1], bound, use);
            return;
        }
        if (form(e, "let") && e.children.size() == 3 && e.children[1].is_list) {
            auto nested = bound;
            for (const auto& binding : e.children[1].children)
                if (binding.is_list && !binding.children.empty())
                    nested.insert(std::string(bool_elaboration::symbol_view(
                        binding.children[0], binding.children[0].span)));
            for (const auto& binding : e.children[1].children)
                if (binding.is_list && binding.children.size() == 2)
                    validate_named_terms(binding.children[1], bound, use);
            validate_named_terms(e.children[2], nested, use);
            return;
        }
        if ((form(e, "forall") || form(e, "exists")) && e.children.size() == 3
            && e.children[1].is_list) {
            auto nested = bound;
            for (const auto& variable : e.children[1].children)
                if (variable.is_list && !variable.children.empty())
                    nested.insert(std::string(bool_elaboration::symbol_view(
                        variable.children[0], variable.children[0].span)));
            validate_named_terms(e.children[2], nested, use);
            return;
        }
        for (const auto& child : e.children) validate_named_terms(child, bound, use);
    }
    void require_unique_names(const std::vector<NamedTerm>& incoming, Span span) const {
        auto seen = named_names_;
        for (const auto& entry : incoming) {
            if (!seen.insert(entry.name).second)
                throw Error(span, "duplicate :named label: " + entry.name,
                            ErrorCategory::semantic);
            const auto& name = entry.name;
            if (bv_solver::builtin(name) || environment_.count(name)
                || bv_environment_.count(name) || int_environment_.count(name)
                || bv_definitions_.count(name) || sorts_.count(name))
                throw Error(span, ":named label is not fresh: " + name,
                            ErrorCategory::semantic);
        }
    }
    void commit_named_names(const std::vector<NamedTerm>& incoming) {
        std::vector<std::string> added;
        try {
            for (const auto& entry : incoming)
                if (named_names_.insert(entry.name).second) added.push_back(entry.name);
        } catch (...) {
            for (const auto& name : added) named_names_.erase(name);
            throw;
        }
    }
    Reply assignment(Span span) const {
        if (!options_.produce_assignments || !last_.current
            || last_.status() != CheckResult::sat)
            throw Error(span, "get-assignment requires :produce-assignments and a current sat result",
                        ErrorCategory::semantic);
        if (lia_logic_)
            throw Error(span, "QF_LIA assignment queries are unsupported", ErrorCategory::unsupported);
        AssignmentResponse payload;
        std::string text = "(";
        for (const auto& frame : frames_)
            for (const auto& assertion : frame.assertions)
                for (const auto& entry : assertion.named) {
                    bool value = false;
                    if (last_.bv) {
                        const auto expanded = inline_bv(entry.term, {}, entry.term.span);
                        if (bv_width(expanded, bv_environment_) != 0) continue;
                        value = bv_value(expanded, bv_environment_, last_.bv_assignment_model) != 0;
                    } else {
                        const auto normalized = normalize(entry.term);
                        if (!BoolSolver::evaluate(normalized, last_.assignment_model, value))
                            throw Error(span, "cannot evaluate named term in the current model",
                                        ErrorCategory::semantic);
                    }
                    if (!payload.bindings.empty()) text += ' ';
                    text += "(" + symbol_spelling(entry.name) + " " + print_bool(value) + ")";
                    payload.bindings.emplace_back(entry.name, value);
                }
        text += ")";
        return Response{std::move(text), ResponseKind::assignment, std::move(payload)};
    }
    Reply unsat_core(Span span) const {
        if (!options_.produce_unsat_cores || !last_.current
            || last_.status() != CheckResult::unsat)
            throw Error(span, "get-unsat-core requires :produce-unsat-cores and a current unsat result",
                        ErrorCategory::semantic);
        std::vector<SExpr> all;
        std::vector<const Assertion*> ordered;
        std::vector<std::size_t> candidates;
        for (const auto& frame : frames_)
            for (const auto& assertion : frame.assertions) {
                all.push_back(assertion.term);
                ordered.push_back(&assertion);
                if (!assertion.names.empty()) candidates.push_back(all.size() - 1);
            }
        std::vector<unsigned char> keep(all.size(), 1);
        std::size_t budget = max_core_rechecks;
        for (std::size_t k = 0; k < candidates.size() && budget;) {
            --budget;
            const auto position = candidates[k];
            keep[position] = 0;
            std::vector<SExpr> trial;
            for (std::size_t i = 0; i < all.size(); ++i)
                if (keep[i]) trial.push_back(all[i]);
            if (unsat_with(trial, last_.proof_assumptions)) candidates.erase(candidates.begin() + k);
            else { keep[position] = 1; ++k; }
        }
        UnsatCoreResponse payload;
        std::string text = "(";
        for (std::size_t i = 0; i < all.size(); ++i)
            if (keep[i]) for (const auto& name : ordered[i]->names) {
                if (!payload.names.empty()) text += ' ';
                text += symbol_spelling(name);
                payload.names.push_back(name);
            }
        text += ")";
        return Response{std::move(text), ResponseKind::unsat_core, std::move(payload)};
    }
    Reply proof(Span span) const {
        if (!options_.produce_proofs || !last_.current
            || last_.status() != CheckResult::unsat)
            throw Error(span, "get-proof requires :produce-proofs and a current unsat result",
                        ErrorCategory::semantic);
        if (lia_logic_) {
            auto terms = assertion_terms();
            terms.insert(terms.end(), last_.proof_assumptions.begin(), last_.proof_assumptions.end());
            ints::Plugin plugin(ints::translate(int_environment_, terms, limits_.max_work), limits_.max_work);
            plugin.assign(1, 0);
            std::vector<int> explanation;
            if (plugin.check(explanation) != TheoryCheck::conflict || explanation != std::vector<int>{-1})
                throw Error(span, "no independently checkable QF_LIA refutation is available", ErrorCategory::unsupported);
            if (plugin.problem().contradictory_bounds)
                throw Error(span, "contradictory bound derivation proof is unavailable", ErrorCategory::unsupported);
            const auto& p = plugin.problem().box;
            std::string text = "(proof (lia-enumeration (bounds";
            for (const auto& bound : p.bounds)
                text += " (" + int_literal(bound.lower) + " " + int_literal(bound.upper) + ")";
            text += ") (constraints";
            for (const auto& c : p.constraints) {
                text += " (" + std::string(c.relation == LiaRelation::le ? "le" : c.relation == LiaRelation::ge ? "ge" : "eq") + " (";
                for (std::size_t i = 0; i < c.coefficients.size(); ++i) {
                    if (i) text += ' ';
                    text += int_literal(c.coefficients[i]);
                }
                text += ") " + int_literal(c.constant) + ")";
            }
            text += ") (violated";
            for (auto index : plugin.result().certificate.violated) text += " " + std::to_string(index);
            text += ")))";
            return Response{text, ResponseKind::proof, ProofResponse{text, true}};
        }
        std::vector<std::string> variables;
        for (const auto& entry : environment_)
            if (!entry.second.body && entry.second.parameters.empty()) variables.push_back(entry.first);
        std::vector<SExpr> assertions;
        for (const auto& frame : frames_)
            for (const auto& assertion : frame.assertions) assertions.push_back(assertion.term);
        for (const auto& assumption : last_.proof_assumptions) assertions.push_back(assumption);
        const auto certified = last_.bv
            ? bv_solver::check_certified(bv_environment_, assertions,
                                         std::min<std::size_t>(64, max_variables_),
                                         limits_.max_work, limits_.max_work)
            : BoolSolver(max_variables_, limits_)
                  .check_certified(variables, assertions, limits_.max_work);
        if (certified.result.status != CheckResult::unsat || !certified.certificate
            || !check_unsat_certificate(certified.variables, certified.clauses,
                                        *certified.certificate, limits_.max_work))
            throw Error(span, "no independently checkable UNSAT proof is available",
                        ErrorCategory::unsupported);
        // Solver-specific, self-contained refutation. Each clause is a list of
        // (variable sign) pairs; the preorder tree uses 0 for a conflict leaf
        // and a positive variable ID for a decision. A consumer can rebuild
        // the CNF and validate it with check_unsat_certificate.
        std::string text = "(proof (cnf-refutation (variables "
                         + std::to_string(certified.variables) + ") (clauses";
        for (const auto& clause : certified.clauses) {
            text += " (";
            for (std::size_t i = 0; i < clause.size(); ++i) {
                if (i) text += ' ';
                const auto lit = clause[i];
                const auto var = lit < 0 ? -static_cast<long long>(lit) : lit;
                text += "(" + std::to_string(var) + " " + (lit > 0 ? "true" : "false") + ")";
            }
            text += ")";
        }
        text += ") (preorder";
        for (const auto node : certified.certificate->preorder)
            text += " " + std::to_string(node);
        text += ")))";
        ProofResponse payload{text, true};
        return Response{std::move(text), ResponseKind::proof, std::move(payload)};
    }
    Reply run(CommandSyntax command) {
        using Kind = CommandKind;
        const auto span = command.syntax.span;
        auto& children = command.syntax.children;
        const auto& value = command.value;
        // Prepare the success response before any context update. Full reset
        // uses the pre-reset option; set-option computes its own response.
        auto reply = success(options_.print_success);
        if (logic_mode_ == LogicMode::require_explicit && !logic_) {
            // Configuration, introspection and termination remain available.
            switch (command.kind) {
            case Kind::set_logic: case Kind::set_option: case Kind::get_option:
            case Kind::set_info: case Kind::get_info: case Kind::echo:
            case Kind::reset: case Kind::exit:
                break;
            default:
                throw Error(span, "set-logic is required before context commands",
                            ErrorCategory::semantic);
            }
        }
        switch (command.kind) {
        case Kind::set_logic: {
            const auto& symbol = std::get<SymbolSyntax>(value);
            if (logic_)
                throw Error(span, "logic has already been set", ErrorCategory::semantic);
            if (phase_ != Phase::configuring)
                throw Error(span, "set-logic must precede context commands",
                            ErrorCategory::semantic);
            const auto name = symbol.name();
            const auto* selected = name == "QF_LIA" ? &lia_logic_capabilities : find_logic(name);
            if (!selected)
                throw Error(symbol.span, "unsupported logic: " + name, ErrorCategory::unsupported);
            logic_ = selected;
            bv_logic_ = selected->bitvector_sort;
            lia_logic_ = name == "QF_LIA";
            phase_ = Phase::active;
            start_mode_ = false;
            break;
        }
        case Kind::set_option: return set_option(std::get<AttributeSyntax>(value), children[1].span);
        case Kind::get_option: {
            const auto& key = std::get<KeywordSyntax>(value);
            if (key.spelling == ":reproducible-resource-limit")
                return Response{"0", ResponseKind::option,
                                OptionResponse{key.spelling, false, "0"}};
            if (channel_option(key.spelling)) {
                const std::string text = channel_default(key.spelling);
                return Response{text, ResponseKind::option, OptionResponse{key.spelling, false, text}};
            }
            if (numeric_option(key.spelling)) {
                const auto found = numeric_options_.find(key.spelling);
                const std::string text = found == numeric_options_.end() ? "0" : found->second;
                return Response{text, ResponseKind::option, OptionResponse{key.spelling, false, text}};
            }
            const bool enabled = options_.*option(key.spelling, key.span);
            return Response{print_bool(enabled), ResponseKind::option,
                            OptionResponse{key.spelling, enabled, print_bool(enabled)}};
        }
        case Kind::set_info:
            set_info(std::get<AttributeSyntax>(value));
            break;
        case Kind::get_info: return get_info(std::get<KeywordSyntax>(value));
        case Kind::echo: {
            const auto& spelling = std::get<ConstantSyntax>(value).spelling;
            return Response{spelling, ResponseKind::echo, EchoResponse{string_contents(spelling)}};
        }
        case Kind::declare_sort: {
            if (bv_logic_ || lia_logic_)
                throw Error(span, "sort declarations unsupported in this logic", ErrorCategory::unsupported);
            const auto& decl = std::get<SortDeclarationSyntax>(value);
            SortDefinition declared;
            declared.arity = number(decl.arity);
            if (declared.arity > max_sort_parameters)
                throw Error(decl.arity.span, "sort arity limit exceeded", ErrorCategory::resource_limit);
            add_sort(decl.symbol, std::move(declared));
            break;
        }
        case Kind::define_sort: {
            if (bv_logic_ || lia_logic_)
                throw Error(span, "sort definitions unsupported in this logic", ErrorCategory::unsupported);
            const auto& def = std::get<SortDefinitionSyntax>(value);
            SortDefinition stored;
            if (def.parameters.size() > max_sort_parameters)
                throw Error(span, "sort parameter limit exceeded", ErrorCategory::resource_limit);
            SortSubstitution params;
            for (const auto& parameter : def.parameters) {
                auto name = parameter.name();
                if (name == "Bool" || name == "BitVec" || !params.emplace(name, false).second)
                    throw Error(parameter.span, "invalid or duplicate sort parameter: " + name,
                                ErrorCategory::semantic);
                stored.parameters.push_back(std::move(name));
            }
            stored.arity = stored.parameters.size();
            // Validate the entire alias before publishing it. Parameter values
            // stand for abstract, non-Bool sorts during this check.
            const bool baseline = bool_sort(command.arena, def.sort, params);
            // In the supported sort language an alias is either one of its
            // parameters, Bool, or an uninterpreted sort application. Capture
            // that projection now, so later pop/redeclaration cannot change it.
            std::optional<std::size_t> projection;
            if (!baseline) {
                for (std::size_t i = 0; i < stored.parameters.size(); ++i) {
                    auto trial = params;
                    trial[stored.parameters[i]] = true;
                    if (bool_sort(command.arena, def.sort, trial)) {
                        if (projection)
                            throw Error(span, "unsupported sort alias dependency", ErrorCategory::unsupported);
                        projection = i;
                    }
                }
            }
            stored.projection = projection;
            stored.concrete_bool = baseline;
            add_sort(def.symbol, std::move(stored));
            break;
        }
        case Kind::declare_datatype:
        case Kind::declare_datatypes:
            throw Error(span, "datatype theory is unsupported", ErrorCategory::unsupported);
        case Kind::declare_const:
        case Kind::declare_fun: {
            const auto& decl = std::get<FunctionDeclarationSyntax>(value);
            if (!decl.parameters.empty())
                throw Error(children[2].span, "only nullary uninterpreted functions are supported",
                            ErrorCategory::unsupported);
            if (lia_logic_) {
                const auto& sort = command.arena[decl.result];
                if (sort.identifier.symbol.name() != "Int" || !sort.identifier.indices.empty() || !sort.arguments.empty())
                    throw Error(sort.span, "QF_LIA supports Int declarations only", ErrorCategory::unsupported);
                auto key = decl.symbol.name();
                if (int_environment_.size() >= max_variables_)
                    throw Error(decl.symbol.span, "integer declaration limit exceeded", ErrorCategory::resource_limit);
                if (is_bool_builtin(key) || key == "+" || key == "-" || key == "<" || key == ">" ||
                    key == "<=" || key == ">=" || int_environment_.count(key))
                    throw Error(decl.symbol.span, "symbol already declared or reserved: " + key, ErrorCategory::semantic);
                auto inserted = int_environment_.insert(key);
                try {
                    if (!options_.global_declarations) frames_.back().names.push_back(key);
                } catch (...) { int_environment_.erase(inserted.first); throw; }
                declarations_made_ = true;
                changed_context();
                break;
            }
            if (bv_logic_) {
                const auto& sort = command.arena[decl.result];
                unsigned w = 0;
                const auto& indices = sort.identifier.indices;
                if (sort.identifier.symbol.name() == "BitVec" && sort.arguments.empty()
                    && indices.size() == 1 && std::holds_alternative<NumeralSyntax>(indices[0])) {
                    const auto n = number(std::get<NumeralSyntax>(indices[0]));
                    if (!n) throw Error(sort.span, "bit-vector width must be positive", ErrorCategory::semantic);
                    if (n > 64) throw Error(sort.span, "supported bit-vector widths are 1..64",
                                            ErrorCategory::unsupported);
                    w = static_cast<unsigned>(n);
                } else require_bool_sort(command.arena, decl.result);
                auto key = decl.symbol.name();
                if (bv_solver::builtin(key) || bv_environment_.count(key)
                    || bv_definitions_.count(key) || environment_.count(key))
                    throw Error(decl.symbol.span, "symbol already declared: " + key,
                                ErrorCategory::semantic);
                auto inserted = bv_environment_.emplace(key, w);
                try {
                    if (!options_.global_declarations) frames_.back().names.push_back(std::move(key));
                } catch (...) {
                    bv_environment_.erase(inserted.first);
                    throw;
                }
                declarations_made_ = true;
                changed_context();
                break;
            }
            require_bool_sort(command.arena, decl.result);
            declare(new_name(decl.symbol), {});
            break;
        }
        case Kind::define_fun:
        case Kind::define_fun_rec:
            reject_named_annotations(children[4], span);
            if (bv_logic_) {
                if (command.kind == Kind::define_fun_rec)
                    throw Error(span, "recursive definitions are unsupported in QF_BV",
                                ErrorCategory::unsupported);
                define_bv(std::get<FunctionDefinitionSyntax>(value), command.arena, children[4]);
                break;
            }
            if (lia_logic_ || (logic_ && !logic_->boolean_definitions))
                throw Error(span, "define-fun unsupported in this logic's executable fragment",
                            ErrorCategory::unsupported);
            define(std::get<FunctionDefinitionSyntax>(value), command.arena, children[4],
                   command.kind == Kind::define_fun_rec);
            break;
        case Kind::assert_: {
            // Validate the whole assertion before committing any state. The
            // source keeps its annotations for get-assertions; the executable
            // term has them peeled, and :named labels drive the core and
            // assignment queries.
            const SExpr original = children[1];
            std::vector<std::string> names;
            std::vector<NamedTerm> named;
            annotation_names(original, names);
            collect_named(original, named);
            require_unique_names(named, original.span);
            validate_named_terms(original, {}, original.span);
            const auto body = strip_all_annotations(original);
            SExpr term;
            if (lia_logic_) {
                const auto parsed = ints::translate(int_environment_, {body});
                if (parsed.budget_exhausted)
                    throw Error(body.span, "QF_LIA translation budget exhausted", ErrorCategory::resource_limit);
                term = body;
            } else if (bv_logic_) {
                term = inline_bv(body, {}, body.span);
                if (bv_width(term, bv_environment_) != 0)
                    throw Error(body.span, "assert requires a Boolean term",
                                ErrorCategory::semantic);
            } else term = normalize(body);
            Assertion assertion{std::move(children[1]), std::move(term),
                                std::move(names), named};
            frames_.back().assertions.push_back(std::move(assertion));
            try {
                if (solver_) solver_->assert_formula(frames_.back().assertions.back().term);
            } catch (...) {
                frames_.back().assertions.pop_back();
                throw;
            }
            commit_named_names(named);
            changed_context();
            break;
        }
        case Kind::push:
        case Kind::pop:
            scopes(std::get<NumeralSyntax>(value), command.kind == Kind::push);
            break;
        case Kind::reset_assertions:
        case Kind::reset:
            reset(command.kind == Kind::reset);
            break;
        case Kind::check_sat: return check();
        case Kind::check_sat_assuming:
            reject_named_annotations(children[1], span);
            return check(std::move(children[1].children), true);
        case Kind::get_model: return model(span);
        case Kind::get_value:
            reject_named_annotations(children[1], span);
            return values(children[1]);
        case Kind::get_assertions: return assertions(span);
        case Kind::get_unsat_assumptions: return unsat_assumptions(span);
        case Kind::get_assignment: return assignment(span);
        case Kind::get_unsat_core: return unsat_core(span);
        case Kind::get_proof: return proof(span);
        case Kind::exit:
            reset(true);
            phase_ = Phase::exited;
            break;
        default:
            throw Error(children[0].span, "unsupported command: " + children[0].atom,
                        ErrorCategory::unsupported);
        }
        return reply;
    }

    std::vector<Frame> frames_{1};
    BoolEnvironment environment_;
    std::map<std::string, SortDefinition> sorts_;
    std::map<std::string, BVDefinition> bv_definitions_;
    std::set<std::string> named_names_;
    bv_solver::Environment bv_environment_;
    ints::Environment int_environment_;
    bool bv_logic_ = false;
    bool lia_logic_ = false;
    std::size_t max_variables_;
    SatLimits limits_;
    LogicMode logic_mode_;
    const LogicCapabilities* logic_ = nullptr;
    std::optional<IncrementalBoolSolver> solver_;
    Options options_;
    std::map<std::string, std::string> numeric_options_;
    std::optional<std::string> status_;
    LastCheck last_;
    bool declarations_made_ = false;   // gates :global-declarations
    bool start_mode_ = true;           // gates mode:start options
    Phase phase_ = Phase::configuring;
};
}
