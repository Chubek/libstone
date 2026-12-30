#pragma once
#include "ast.hpp"
#include "bv_solver.hpp"
#include "certificate.hpp"
#include "deep_lia.hpp"
#include "diagnostic.hpp"
#include "elaboration.hpp"
#include "incremental_sat.hpp"
#include "logic.hpp"
#include <algorithm>
#include <array>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace smtlib2 {
namespace sygus::detail { class Verifier; }

// The extended bound is for the iterative LIA reader only. An explicit Limits
// argument still sets an upper bound, including when it is below 512.
inline Limits session_reader_limits() noexcept {
    Limits limits;
    limits.max_depth = 4096;
    return limits;
}

enum class FileOutputPolicy { profile_default, streams_only, allow_files };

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
struct ProofResponse {
    std::string proof;
    bool independently_checked = false; // checks the refutation, not the source translation
    std::optional<CnfRefutation> cnf = {}; // present for a propositional refutation
};
struct BVBinding { unsigned width; std::uint64_t value; }; // width 0 denotes Bool
struct BVModelResponse { std::map<std::string, BVBinding> bindings; };
struct BVValuesResponse { std::vector<std::pair<SExpr, BVBinding>> bindings; };
struct WideBVBinding { unsigned width; Integer value; };
struct WideBVModelResponse { std::map<std::string, WideBVBinding> bindings; };
struct WideBVValuesResponse { std::vector<std::pair<SExpr, WideBVBinding>> bindings; };
struct IntModelResponse { std::map<std::string, Integer> bindings; };
struct IntValuesResponse { std::vector<std::pair<SExpr, Integer>> bindings; };
// Width -1 denotes Int, 0 Bool, and a positive width denotes (_ BitVec width).
struct ScalarValue { int width = 0; Integer value{}; };
struct ScalarValuesResponse { std::vector<std::pair<SExpr, ScalarValue>> bindings; };
struct ScalarModelResponse { std::map<std::string, ScalarValue> bindings; };
using ResponsePayload = std::variant<std::monostate, CheckResult, ModelResponse, ValuesResponse,
                                     AssertionsResponse, UnsatAssumptionsResponse, OptionResponse,
                                     InfoResponse, EchoResponse, BVModelResponse, BVValuesResponse,
                                     AssignmentResponse, UnsatCoreResponse, ProofResponse,
                                     IntModelResponse, IntValuesResponse, WideBVModelResponse, WideBVValuesResponse,
                                     ScalarValuesResponse, ScalarModelResponse>;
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
/// assumption and core queries use bounded deletion rechecks. Exhaustion can
/// leave a larger sufficient subset. Replies are
/// gated by the individual options `:produce-models`, `:produce-assertions`,
/// `:produce-assignments`, `:produce-unsat-assumptions`, `:produce-unsat-cores`
/// and `:produce-proofs`; model and value queries require `:produce-models true`
/// and a current sat or unknown check. After unknown, the fallback model
/// interprets declared symbols but is not a satisfying witness.
/// `get-assignment` is gated by `:produce-assignments` alone and keeps a private
/// model for that query even when model production is false. The seven standard
/// info flags are answered; `:assertion-stack-levels` reports the current
/// push/pop depth. The implementation-specific `:smt-lib-version` and `:status`
/// answers are retained. Production, interactive and random-seed options can be
/// set only in start mode (before `set-logic`; in compatibility mode before the
/// first check command); `:global-declarations` must also precede declarations;
/// `:verbosity`, channels and `:print-success` can be set later. `reset`
/// restores defaults, clears declarations, logic, names and the stack;
/// `reset-assertions` keeps options and global declarations. In strict mode
/// it clears all local declarations; compatibility mode retains the first level.
/// `:interactive-mode` is an alias for `:produce-assertions`, while
/// `:verbosity` and `:random-seed` accept numerals. The
/// constructor's `max_variables` bounds Boolean declarations and, for QF_BV,
/// the number of referenced bits. Boolean model responses
/// print user-declared constants; the typed payload also exposes normalized
/// nonrecursive definitions with free constants replaced by their values.
/// Nonrecursive QF_BV definitions with Bool and 1..4096-bit
/// parameters are expanded into simultaneous lets in the BV tape model. QF_LIA
/// and ALL support nonrecursive definitions over their executable scalar sorts.
/// `:named` annotations introduce scoped nullary definitions in assertions,
/// nonrecursive definitions and term queries.
/// The terms must be closed and their names fresh in the current signature.
/// Annotations are peeled for execution but kept in
/// `get-assertions`; their labels drive `get-assignment` and
/// `get-unsat-core`. `get-proof` emits a solver-specific CNF refutation only
/// when an independently checked certificate exists, including for QF_BV.
/// CNF proofs replay the active normalized assertions (or the conflicting ALL
/// component) through the same encoder; small BV checks use enumeration, so
/// their proof uses a separate bit-blast of the same compiled terms. The checker
/// verifies the emitted CNF, not the correctness of its source translation.
/// Strict proof-producing checks cache a checked proof or report unknown.
/// `last_unknown_diagnostic` is present only for a current unknown result;
/// `:reason-unknown` renders its wire value. Failed commands leave it intact.
/// `logic_registry` describes
/// the accepted executable fragments; their type checkers reject all other
/// sorts and terms. Omitted logic uses the legacy unchecked Boolean default;
/// `LogicMode::require_explicit` requires set-logic before context commands.
/// One Boolean recursive definition is supported. If bounded unfolding cannot
/// establish a total interpretation, checks return unknown and no model is
/// reported. Exhausted unfolding in a term raises resource_limit.
/// Sort declarations are nominal and capped at arity 128. Sort aliases may
/// project a parameter or name a sort of the selected fragment. QF_BV
/// identifiers may be qualified by their result sort. QF_BV sort declarations and
/// datatypes are unsupported. Strict sessions allow both append-mode file
/// channels. FileOutputPolicy::streams_only disables file creation even with
/// strict syntax. Compatibility sessions default to streams only; drivers use the supplied fallback
/// streams when no file is selected. Reset restores the default channels.
/// Direct execution returns responses and throws errors. General theories and full logic coverage are
/// unsupported. QF_LIA accepts conjunctions of affine comparisons over Int
/// constants with finite bounds inferred from single-variable comparisons. It
/// uses the same finite-box solver and checkers as the LIA plugin. Unbounded
/// coordinates can contribute to a validated SAT witness; exhaustion of a
/// guessed box gives unknown unless inferred bounds contradict each other.
/// A bounded witness-only fallback splits top-level disjunctive assertions;
/// it replays a candidate against all original assertions and never proves
/// UNSAT from branch exhaustion. Other Boolean combinations are incomplete and unsupported
/// arithmetic operators are rejected. SAT witnesses and finite-box UNSAT
/// certificates are independently checked; source translation is trusted.
/// QF_LIA proof output describes the independently checked finite-box problem
/// and enumeration witnesses; it does not certify source translation or bound
/// derivation. ALL combines Bool, Int and BV constraints with source validation
/// of the joint model; the component searches are incomplete.
/// Unsupported commands and options raise a categorized Error rather than fabricating a
/// response. A standalone Session reports `:error-behavior` as
/// continued-execution: execute throws on errors, and the caller may catch the
/// exception and call execute again, including after a parsing or resource Error.
/// Earlier successful commands in a batch remain effective; no remaining batch
/// commands run after a failure. Commands after `exit`, a pop beyond the base
/// level, and phase/precondition violations are semantic errors. `exit` is
/// terminal. A protocol driver may override the reported value to describe its
/// own stricter error policy. `get-unsat-assumptions` echoes a sufficient subset
/// of the last unsat check's assumptions, including the empty list for
/// `check-sat`. Proof and core queries require an empty assumption list.
class Session {
public:
    explicit Session(std::size_t max_variables = BoolSolver::default_max_variables,
                     SatLimits limits = {}, LogicMode logic_mode = LogicMode::compatibility,
                     SyntaxMode syntax_mode = SyntaxMode::compatible,
                     FileOutputPolicy files = FileOutputPolicy::profile_default)
        : max_variables_(max_variables), limits_(limits), logic_mode_(logic_mode),
          syntax_mode_(syntax_mode), file_output_channels_(files == FileOutputPolicy::allow_files ||
              (files == FileOutputPolicy::profile_default && syntax_mode == SyntaxMode::smtlib26)) {}
    explicit Session(LogicMode logic_mode)
        : Session(BoolSolver::default_max_variables, {}, logic_mode) {}
    explicit Session(SyntaxMode syntax_mode, FileOutputPolicy files = FileOutputPolicy::profile_default)
        : Session(BoolSolver::default_max_variables, {},
                  syntax_mode == SyntaxMode::smtlib26 ? LogicMode::require_explicit : LogicMode::compatibility,
                  syntax_mode, files) {}

    // A null pointer means compatibility execution without an explicit logic.
    const LogicCapabilities* selected_logic() const noexcept { return logic_; }
    LogicMode logic_mode() const noexcept { return logic_mode_; }
    SyntaxMode syntax_mode() const noexcept { return syntax_mode_; }
    // Enable only when the script is allowed to create and append to files.
    void enable_file_output_channels() noexcept { file_output_channels_ = true; }
    std::ostream& regular_output(std::ostream& fallback) noexcept {
        return regular_channel_.file ? *regular_channel_.file : fallback;
    }
    std::ostream& diagnostic_output(std::ostream& fallback) noexcept {
        return diagnostic_channel_.file ? *diagnostic_channel_.file : fallback;
    }

    std::size_t reader_depth(Limits limits) const noexcept {
        return std::min(limits.max_depth, deep_lia_enabled() ? session_reader_limits().max_depth : Limits{}.max_depth);
    }
    std::vector<Response> execute(std::string_view source, Limits limits = session_reader_limits()) {
        // Check concrete structure before dispatch, as parse() does. Keep large
        // trees flat: only shallow commands ever acquire recursive ownership.
        auto tokens = lex(source, limits);
        struct Range { std::size_t begin, end, depth; };
        std::vector<Range> commands;
        std::size_t begin = 0, depth = 0, peak = 0;
        for (std::size_t i = 0; i < tokens.size(); ++i) {
            if (tokens[i].kind == TokenKind::lparen) {
                if (++depth > std::min(limits.max_depth, session_reader_limits().max_depth))
                    throw Error(tokens[i].span, "nesting limit exceeded", ErrorCategory::resource_limit);
                peak = std::max(peak, depth);
            } else if (tokens[i].kind == TokenKind::rparen) {
                if (!depth) throw Error(tokens[i].span, "unexpected ')'", ErrorCategory::syntax);
                --depth;
            }
            if (!depth) { commands.push_back({begin, i + 1, peak}); begin = i + 1; peak = 0; }
        }
        if (depth) throw Error(tokens[begin].span, "unclosed '('", ErrorCategory::syntax);
        std::vector<Response> responses;
        for (const auto& range : commands) {
            const auto span = tokens[range.begin].span;
            if (exited()) throw Error(span, "command after exit", ErrorCategory::semantic);
            if (responses.size() == responses.capacity()) {
                const auto room = responses.max_size() - responses.size();
                if (!room) throw std::length_error("too many SMT-LIB responses");
                responses.reserve(responses.size() + std::min(room, std::max(responses.size(), std::size_t{1})));
            }
            Reply response;
            if (range.depth > Limits{}.max_depth) {
                if (!deep_lia_enabled()) throw Error(span, "nesting limit exceeded", ErrorCategory::resource_limit);
                detail::DeepLiaReader(tokens, range.begin, range.end, profile_constants_).validate();
                response = success(options_.print_success);
                ++frames_.back().deep_assertions;
                changed_context();
            } else {
                auto roots = detail::parse_tokens(tokens.begin() + range.begin, tokens.begin() + range.end, limits);
                response = run(make_command(std::move(roots.front()), syntax_mode_));
            }
            if (response) responses.push_back(std::move(*response));
        }
        return responses;
    }
    // Boolean solver result; QF_BV has a separate, non-projecting model API.
    const SolveResult& last_result() const noexcept { return last_.result; }
    const std::optional<bv_solver::Result>& last_bv_result() const noexcept { return last_.bv; }
    const std::optional<bv_solver::WideResult>& last_wide_bv_result() const noexcept { return last_.wide_bv; }
    const std::optional<UnknownDiagnostic>& last_unknown_diagnostic() const noexcept {
        return last_.unknown;
    }
    bool exited() const noexcept { return phase_ == Phase::exited; }
    std::size_t encoded_assertion_count() const noexcept {
        return solver_ ? solver_->encoded_assertion_count() : 0;
    }

private:
    friend class sygus::detail::Verifier;
    enum class Phase { configuring, active, exited };
    struct NamedTerm { std::string name; SExpr term; };
    struct Assertion {
        SExpr source;                    // as asserted, including annotations
        SExpr term;                      // executable: normalized (Bool) or peeled (BV)
        std::vector<std::string> names;  // top-level :named labels
    };
    struct Frame {
        std::vector<std::string> names;
        std::vector<std::string> sort_names;
        std::vector<std::string> named_definitions;
        std::vector<Assertion> assertions;
        std::size_t deep_assertions = 0;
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
    };
    struct BVDefinition {
        std::vector<std::pair<std::string, unsigned>> parameters; // canonical name, width (0 = Bool)
        unsigned result = 0;
        SExpr body; // prior definitions already expanded
    };
    enum class ProofComponent { none, boolean, bitvector, arithmetic };
    struct LastCheck {
        SolveResult result;
        BoolModel assignment_model;                 // kept even when :produce-models is false
        bv_solver::WideModel bv_assignment_model;
        std::vector<SExpr> assumptions;
        std::vector<SExpr> proof_assumptions; // normalized assumptions of the last Boolean check
        bool current = false;
        std::optional<bv_solver::Result> bv;
        std::optional<bv_solver::WideResult> wide_bv;
        std::optional<Response> proof;
        ProofComponent proof_component = ProofComponent::none;
        std::optional<UnknownDiagnostic> unknown;
        std::map<std::string, Integer> integers;
        CheckResult status() const noexcept { return wide_bv ? wide_bv->status : bv ? bv->status : result.status; }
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
    static void require_user_name(std::string_view name, Span span) {
        if (!name.empty() && (name.front() == '.' || name.front() == '@')
            && std::all_of(name.begin(), name.end(), detail::lex_symbol_char))
            throw Error(span, "symbol prefix is reserved: " + std::string(name),
                        ErrorCategory::semantic);
    }
    static std::string int_literal(const Integer& value) {
        return value < 0 ? "(- " + (-value).to_string() + ")" : value.to_string();
    }
    enum class SortKind { nominal, boolean, integer, bitvector, parameter };
    struct ResolvedSort {
        SortKind kind = SortKind::nominal;
        std::size_t index = 0; // formal parameter position
        Integer width{};
        std::string constructor{};
        std::vector<ResolvedSort> arguments{};
        std::size_t nodes = 1;
        std::size_t depth = 1;
        friend bool operator==(const ResolvedSort& a, const ResolvedSort& b) {
            return a.kind == b.kind && a.index == b.index && a.width == b.width
                && a.constructor == b.constructor && a.arguments == b.arguments;
        }
        friend bool operator!=(const ResolvedSort& a, const ResolvedSort& b) { return !(a == b); }
    };
    struct SortDefinition {
        std::optional<ResolvedSort> alias;
        std::size_t arity = 0;
    };
    static constexpr std::size_t max_sort_parameters = 128;
    using SortSubstitution = std::map<std::string, ResolvedSort>;

    static ResolvedSort bitvector_sort(Integer width) {
        return {SortKind::bitvector, 0, std::move(width)};
    }
    static unsigned executable_bv_width(const ResolvedSort& sort, Span span) {
        if (sort.width > bv_solver::wide_default_limits.max_width)
            throw Error(span, "bit-vector width exceeds Session limit", ErrorCategory::unsupported);
        return static_cast<unsigned>(std::stoul(sort.width.to_string()));
    }
    static ResolvedSort nominal_sort(const std::string& name, std::vector<ResolvedSort> args, Span span) {
        ResolvedSort result{SortKind::nominal, 0, {}, name, std::move(args)};
        for (const auto& arg : result.arguments) {
            if (arg.nodes > 4096 - result.nodes || arg.depth >= 128)
                throw Error(span, "sort expansion limit exceeded", ErrorCategory::resource_limit);
            result.nodes += arg.nodes;
            result.depth = std::max(result.depth, arg.depth + 1);
        }
        return result;
    }
    static ResolvedSort instantiate_sort(const ResolvedSort& body, const std::vector<ResolvedSort>& args,
                                         Span span, std::size_t& budget, std::size_t depth) {
        if (!budget || depth >= 128)
            throw Error(span, "sort expansion limit exceeded", ErrorCategory::resource_limit);
        if (body.kind == SortKind::parameter) {
            const auto& arg = args[body.index];
            if (arg.nodes > budget)
                throw Error(span, "sort expansion limit exceeded", ErrorCategory::resource_limit);
            budget -= arg.nodes;
            return arg;
        }
        --budget;
        if (body.arguments.empty()) return body;
        std::vector<ResolvedSort> replaced;
        for (const auto& arg : body.arguments)
            replaced.push_back(instantiate_sort(arg, args, span, budget, depth + 1));
        return nominal_sort(body.constructor, std::move(replaced), span);
    }
    ResolvedSort resolve_sort(const SyntaxArena& arena, SortSyntaxId id,
                              const SortSubstitution& params = {}, std::size_t depth = 0,
                              bool legacy_width_limit = true) const {
        const auto& sort = arena[id];
        if (depth >= 128)
            throw Error(sort.span, "sort expansion limit exceeded", ErrorCategory::resource_limit);
        const auto name = sort.identifier.symbol.name();
        const auto& indices = sort.identifier.indices;
        if (!indices.empty()) {
            if (!bv_logic_ || name != "BitVec")
                throw Error(sort.span, "undeclared indexed sort: " + name,
                            syntax_mode_ == SyntaxMode::smtlib26 ? ErrorCategory::semantic : ErrorCategory::unsupported);
            if (!sort.arguments.empty() || indices.size() != 1 || !std::holds_alternative<NumeralSyntax>(indices[0]))
                throw Error(sort.span, "BitVec requires one numeral index and no sort arguments", ErrorCategory::semantic);
            const auto& index = std::get<NumeralSyntax>(indices[0]);
            if (index.spelling == "0")
                throw Error(sort.span, "bit-vector width must be positive", ErrorCategory::semantic);
            auto result = bitvector_sort(parse_numeral(index.spelling));
            if (legacy_width_limit && syntax_mode_ != SyntaxMode::smtlib26) executable_bv_width(result, sort.span);
            return result;
        }
        const auto parameter = params.find(name);
        if (parameter != params.end()) {
            if (!sort.arguments.empty())
                throw Error(sort.span, "sort parameter takes no arguments", ErrorCategory::semantic);
            return parameter->second;
        }
        if (name == "Bool" || (lia_logic_ && name == "Int")) {
            if (!sort.arguments.empty())
                throw Error(sort.span, name + " takes no sort arguments", ErrorCategory::semantic);
            return {name == "Bool" ? SortKind::boolean : SortKind::integer};
        }
        const auto found = sorts_.find(name);
        if (found == sorts_.end())
            throw Error(sort.span, "unknown sort: " + name, ErrorCategory::semantic);
        if (sort.arguments.size() != found->second.arity)
            throw Error(sort.span, "wrong sort arity: " + name, ErrorCategory::semantic);
        std::vector<ResolvedSort> args;
        for (auto arg : sort.arguments)
            args.push_back(resolve_sort(arena, arg, params, depth + 1, legacy_width_limit));
        if (!found->second.alias) return nominal_sort(name, std::move(args), sort.span);
        std::size_t budget = 4096;
        return instantiate_sort(*found->second.alias, args, sort.span, budget, depth);
    }
    void require_bool_sort(const SyntaxArena& arena, SortSyntaxId id) const {
        if (resolve_sort(arena, id).kind != SortKind::boolean)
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
        last_.bv.reset();
        last_.wide_bv.reset();
        last_.proof.reset();
        last_.proof_component = ProofComponent::none;
        last_.unknown.reset();
        last_.assignment_model.clear();
        last_.bv_assignment_model.clear();
        last_.integers.clear();
    }
    bool deep_lia_enabled() const noexcept {
        // This bounded reader cannot retain a recursive AssertionsResponse or
        // expand definitions/labels. Decline those profiles before any mutation.
        return syntax_mode_ == SyntaxMode::smtlib26 && lia_logic_ && !bv_logic_
            && !options_.produce_assertions && profile_definitions_.empty();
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
    struct OutputChannel {
        std::string spelling;
        std::string path;
        std::unique_ptr<std::ofstream> file;

        OutputChannel() = default;
        OutputChannel(std::string spelling, std::string path)
            : spelling(std::move(spelling)), path(std::move(path)),
              file(std::make_unique<std::ofstream>(this->path, std::ios::binary | std::ios::app)) {}
        OutputChannel(const OutputChannel& other) : spelling(other.spelling), path(other.path) {
            if (other.file) {
                file = std::make_unique<std::ofstream>(path, std::ios::binary | std::ios::app);
                if (!*file) throw std::ios_base::failure("cannot reopen copied output channel");
            }
        }
        OutputChannel(OutputChannel&&) noexcept = default;
        OutputChannel& operator=(OutputChannel next) noexcept {
            spelling.swap(next.spelling);
            path.swap(next.path);
            file.swap(next.file);
            return *this;
        }
    };
    OutputChannel& output_channel(std::string_view keyword) noexcept {
        return keyword == ":regular-output-channel" ? regular_channel_ : diagnostic_channel_;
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
    unsigned bv_sort_width(const SyntaxArena& arena, SortSyntaxId id) const {
        const auto sort = resolve_sort(arena, id);
        if (sort.kind == SortKind::boolean) return 0;
        if (sort.kind == SortKind::bitvector) return executable_bv_width(sort, arena[id].span);
        throw Error(arena[id].span, "expected Bool or bit-vector sort", ErrorCategory::unsupported);
    }
    static unsigned bv_width(const SExpr& term, const bv_solver::Environment& env) {
        try { return bv_solver::width_arbitrary(term, env); }
        catch (const Error& e) {
            if (e.category() == ErrorCategory::unspecified)
                throw Error(e.span(), e.what(), ErrorCategory::semantic);
            throw;
        }
    }
    static Integer bv_value(const SExpr& term, const bv_solver::Environment& env,
                                  const bv_solver::WideModel& model) {
        try { return bv_solver::value_arbitrary(term, env, model); }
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
            binding.children.push_back(token(TokenKind::atom, definition.parameters[i].first, span));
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
    using BVLocals = std::map<std::string, std::string>;
    static std::string bv_local(std::size_t depth, std::size_t index) {
        // A NUL cannot occur in a lexer-produced symbol, so expansion cannot
        // capture a free user symbol at either the definition or call site.
        return '\0' + std::to_string(depth) + ':' + std::to_string(index);
    }
    // Nonrecursive definitions become simultaneous lets in the BV tape model.
    // Rename local binders before inserting previously expanded definitions.
    SExpr inline_bv(const SExpr& e, const BVLocals& locals,
                    const bv_solver::Environment& typing, Span use, std::size_t depth = 0) const {
        if (depth > 256)
            throw Error(e.span, "BV definition expansion limit exceeded",
                        ErrorCategory::resource_limit);
        if (!e.is_list) {
            if (e.kind == TokenKind::atom || e.kind == TokenKind::quoted_symbol) {
                const auto key = bool_symbol(e);
                const auto local = locals.find(key);
                if (local != locals.end())
                    return token(TokenKind::atom, local->second, e.span);
                const auto found = bv_definitions_.find(key);
                if (found != bv_definitions_.end() && found->second.parameters.empty())
                    return found->second.body;
            }
            return e;
        }
        if (e.children.empty()) return e;
        if (form(e, "_")) return e; // indices belong to the identifier, not the term-variable scope
        if (annotation(e)) return inline_bv(e.children[1], locals, typing, use, depth + 1);
        const bool qualified_constant = form(e, "as");
        if (qualified_constant || form(e.children.front(), "as")) {
            const auto& qualifier = qualified_constant ? e : e.children.front();
            const auto& parts = ast_detail::tuple(qualifier, 3);
            const auto sort = make_sort(parts[2]);
            const auto expected = bv_sort_width(sort.arena, sort.root);
            SExpr term = qualified_constant ? parts[1] : e;
            if (!qualified_constant) term.children.front() = parts[1];
            auto expanded = inline_bv(term, locals, typing, use, depth + 1);
            if (bv_width(expanded, typing) != expected)
                throw Error(qualifier.span, "qualified identifier has the wrong result sort",
                            ErrorCategory::semantic);
            return expanded;
        }
        if (form(e, "forall") || form(e, "exists") || form(e, "match")
            || form(e, "par"))
            throw Error(e.span, "unsupported QF_BV term form in a definition",
                        ErrorCategory::unsupported);
        if (form(e, "let")) {
            if (e.children.size() != 3 || !e.children[1].is_list)
                throw Error(e.span, "expected (let ((symbol term) ...) term)",
                            ErrorCategory::syntax);
            auto nested = locals;
            auto nested_typing = typing;
            std::set<std::string> added;
            auto out = e;
            for (auto& binding : out.children[1].children) {
                if (!binding.is_list || binding.children.size() != 2)
                    throw Error(binding.span, "expected (symbol term) binding",
                                ErrorCategory::syntax);
                const auto key = bool_symbol(binding.children[0]);
                if (bv_solver::builtin(key) || !added.insert(key).second)
                    throw Error(binding.children[0].span, "invalid or duplicate let binding: "
                                + std::string(key), ErrorCategory::semantic);
                const auto renamed = bv_local(depth + 1, added.size());
                nested[key] = renamed;
                binding.children[0] = token(TokenKind::atom, renamed, binding.children[0].span);
                binding.children[1] = inline_bv(binding.children[1], locals, typing, use, depth + 1);
                nested_typing[renamed] = bv_width(binding.children[1], typing);
            }
            out.children[2] = inline_bv(e.children[2], nested, nested_typing, use, depth + 1);
            return out;
        }
        const auto& head = e.children.front();
        if (!head.is_list && (head.kind == TokenKind::atom || head.kind == TokenKind::quoted_symbol)) {
            const auto key = bool_symbol(head);
            if (locals.count(key))
                throw Error(head.span, "cannot apply a bound variable", ErrorCategory::semantic);
            const auto found = bv_definitions_.find(key);
            if (found != bv_definitions_.end()) {
                if (e.children.size() - 1 != found->second.parameters.size())
                    throw Error(e.span, "wrong arity for " + std::string(key),
                                ErrorCategory::semantic);
                std::vector<SExpr> arguments;
                for (std::size_t i = 1; i < e.children.size(); ++i) {
                    auto argument = inline_bv(e.children[i], locals, typing, use, depth + 1);
                    if (bv_width(argument, typing) != found->second.parameters[i - 1].second)
                        throw Error(e.children[i].span, "wrong argument sort for " + key,
                                    ErrorCategory::semantic);
                    arguments.push_back(std::move(argument));
                }
                return bv_application(found->second, arguments, use);
            }
            if (syntax_mode_ == SyntaxMode::smtlib26 && !bv_solver::builtin(key))
                throw Error(head.span, typing.count(key) ? "constant used as a function: " + key
                                                         : "undeclared QF_BV function: " + key,
                            ErrorCategory::semantic);
        }
        SExpr out = e;
        for (std::size_t i = 0; i < e.children.size(); ++i) {
            if (i == 0 && head.is_list) { out.children[i] = head; continue; }
            out.children[i] = inline_bv(e.children[i], locals, typing, use, depth + 1);
        }
        if (!head.is_list && (head.kind == TokenKind::atom || head.kind == TokenKind::quoted_symbol)) {
            const auto key = bool_symbol(head);
            if (key == "bvnand" || key == "bvnor" || key == "bvxnor") {
                if (out.children.size() != 3)
                    throw Error(e.span, key + " requires two operands", ErrorCategory::semantic);
                out.children[0] = token(TokenKind::atom, key == "bvnand" ? "bvand" :
                                        key == "bvnor" ? "bvor" : "bvxor", head.span);
                SExpr negated;
                negated.is_list = true;
                negated.span = e.span;
                negated.children.push_back(token(TokenKind::atom, "bvnot", head.span));
                negated.children.push_back(std::move(out));
                return negated;
            }
            if (out.children.size() > 3 && (key == "bvand" || key == "bvor" || key == "bvxor"
                                             || key == "bvadd" || key == "bvmul")) {
                // These five operations are associative at a fixed width. Balance
                // their binary expansion to keep flat input within the tape depth limit.
                while (out.children.size() > 3) {
                    std::vector<SExpr> next{head};
                    for (std::size_t i = 1; i < out.children.size(); i += 2) {
                        if (i + 1 == out.children.size()) next.push_back(std::move(out.children[i]));
                        else {
                            SExpr pair;
                            pair.is_list = true;
                            pair.span = e.span;
                            pair.children.push_back(head);
                            pair.children.push_back(std::move(out.children[i]));
                            pair.children.push_back(std::move(out.children[i + 1]));
                            next.push_back(std::move(pair));
                        }
                    }
                    out.children = std::move(next);
                }
            }
        }
        return out;
    }
    SExpr inline_bv(const SExpr& e) const { return inline_bv(e, {}, bv_environment_, e.span); }
    void define_bv(const FunctionDefinitionSyntax& definition, const SyntaxArena& arena,
                   const SExpr& source) {
        const auto& signature = definition.signature;
        auto name = signature.symbol.name();
        require_user_name(name, signature.symbol.span);
        if (bv_solver::builtin(name) || bv_environment_.count(name)
            || bv_definitions_.count(name) || environment_.count(name)
            || int_environment_.count(name))
            throw Error(signature.symbol.span, "symbol already declared: " + signature.symbol.spelling,
                        ErrorCategory::semantic);
        BVDefinition stored;
        stored.result = bv_sort_width(arena, signature.result);
        auto typing = bv_environment_;
        BVLocals locals;
        for (const auto& parameter : signature.parameters) {
            auto key = parameter.symbol.name();
            require_user_name(key, parameter.symbol.span);
            const auto renamed = bv_local(0, stored.parameters.size());
            if (bv_solver::builtin(key) || !locals.emplace(key, renamed).second)
                throw Error(parameter.symbol.span, "invalid or duplicate definition parameter: " + key,
                            ErrorCategory::semantic);
            const auto width = bv_sort_width(arena, parameter.sort);
            stored.parameters.emplace_back(renamed, width);
            typing[renamed] = width;
        }
        stored.body = inline_bv(strip_all_annotations(source), locals, typing, source.span);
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
        if (keyword == ":interactive-mode") return &Options::produce_assertions;
        throw Error(span, "unsupported option: " + std::string(keyword), ErrorCategory::unsupported);
    }
    SExpr boolean_qualifiers(SExpr term) const {
        if (form(term, "as")) {
            const auto sort = make_sort(term.children[2]);
            if (resolve_sort(sort.arena, sort.root).kind != SortKind::boolean)
                throw Error(term.span, "Boolean identifier qualified with a different sort", ErrorCategory::semantic);
            return std::move(term.children[1]);
        }
        for (auto& child : term.children) child = boolean_qualifiers(std::move(child));
        return term;
    }
    SExpr normalize(const SExpr& term, const std::vector<std::string>& params = {}) const {
        try {
            return normalize_bool(boolean_qualifiers(term), environment_, params);
        } catch (const UnsupportedBool& e) {
            throw Error(e.span(), e.what(), e.category());
        }
    }
    std::string new_name(const SymbolSyntax& name) const {
        auto key = name.name();
        require_user_name(key, name.span);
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
            if (uncertified_recursive_ == key) uncertified_recursive_.reset();
            environment_.erase(key);
            bv_definitions_.erase(key);
            bv_environment_.erase(key);
            int_environment_.erase(key);
            profile_constants_.erase(key);
            profile_definitions_.erase(key);
        }
        for (const auto& key : frame.sort_names) sorts_.erase(key);

    }
    void require_model(Span span, const char* query, bool enabled) const {
        if (!enabled)
            throw Error(span, std::string(query) + " requires "
                        + (std::string_view(query) == "get-assignment"
                           ? ":produce-assignments true" : ":produce-models true"),
                        ErrorCategory::semantic);
        if (!last_.current || last_.status() == CheckResult::unsat)
            throw Error(span, std::string(query) + " requires a current sat or unknown result",
                        ErrorCategory::semantic);
        if (uncertified_recursive_)
            throw Error(span, "no model is available for this recursive definition", ErrorCategory::unsupported);
    }
    using BVCheck = std::variant<bv_solver::Result, bv_solver::WideResult>;
    BVCheck solve_bv(const std::vector<SExpr>& terms, const bv_solver::Environment& env) const {
        const bool wide_declaration = std::any_of(env.begin(), env.end(),
            [](const auto& entry) { return entry.second > 64; });
        if (!wide_declaration) {
            try { return bv_solver::check(env, terms, max_variables_, limits_.max_work, limits_); }
            catch (const Error& e) {
                // A ground literal or intermediate result can require the wide tape
                // even when every declared input fits in a machine word.
                if (e.category() != ErrorCategory::unsupported) throw;
            }
        }
        return bv_solver::check_arbitrary(env, terms,
            {bv_solver::wide_default_limits.max_width, max_variables_, limits_.max_work}, limits_);
    }
    UnknownDiagnostic bv_unknown(const std::string& reason, bool wire_string) const {
        // Compatibility adapter for the current BV API, which only supplies
        // text. Do not guess a limit for an unrecognized backend reason.
        UnknownDiagnostic diagnostic(UnknownCategory::incomplete, UnknownBudget::none, {}, reason);
        if (reason == "BV search bit limit")
            diagnostic = UnknownDiagnostic(UnknownCategory::resource_limit, UnknownBudget::referenced_bits,
                                           max_variables_, reason);
        else if (reason == "BV work limit")
            diagnostic = UnknownDiagnostic(UnknownCategory::resource_limit, UnknownBudget::bv_work, limits_.max_work, reason);
        else if (reason == "BV gate limit")
            diagnostic = UnknownDiagnostic(UnknownCategory::resource_limit, UnknownBudget::bv_gates, limits_.max_bv_gates, reason);
        else if (reason == "BV CNF variable limit")
            diagnostic = UnknownDiagnostic(UnknownCategory::resource_limit, UnknownBudget::cnf_variables, limits_.max_cnf_variables, reason);
        else if (reason == "BV CNF literal limit")
            diagnostic = UnknownDiagnostic(UnknownCategory::resource_limit, UnknownBudget::cnf_literals, limits_.max_cnf_literals, reason);
        else if (reason == "BV depth limit")
            diagnostic = UnknownDiagnostic(UnknownCategory::resource_limit, UnknownBudget::bv_depth, {}, reason);
        else if (reason == "BV expression limit exceeded")
            diagnostic = UnknownDiagnostic(UnknownCategory::resource_limit, UnknownBudget::bv_expression, {}, reason);
        else if (reason == "invalid BV witness")
            diagnostic.category = UnknownCategory::validation_failed;
        if (wire_string) {
            diagnostic.wire_reason = '"';
            for (const auto c : reason) {
                diagnostic.wire_reason += c;
                if (c == '"') diagnostic.wire_reason += c;
            }
            diagnostic.wire_reason += '"';
        }
        return diagnostic;
    }
    // QF_LIA and ALL share the same sorted terms in assertions and model queries.
    // A positive width is a bit-vector, zero is Bool, and -1 is Int.
    struct ProfileTerm {
        SExpr term;
        ScalarValue scalar;
        bool uses_int = false;
        bool uses_bv = false;
        std::size_t nodes = 1;
    };
    // A null local marks an enclosing binder forbidden in a closed :named term.
    using ProfileLocals = std::map<std::string, std::shared_ptr<const ProfileTerm>>;
    using ProfileModel = std::map<std::string, Integer>;
    struct ProfileDefinition {
        std::vector<std::pair<std::string, int>> parameters;
        SExpr body;
        int result = 0;
    };
    bool profile_builtin(const std::string& name) const {
        return ints::builtin(name) || (bv_logic_ && bv_solver::builtin(name));
    }
    void fresh_profile_name(const std::string& key, Span span) const {
        require_user_name(key, span);
        if (profile_builtin(key) || profile_constants_.count(key) || profile_definitions_.count(key))
            throw Error(span, "symbol already declared or reserved: " + key, ErrorCategory::semantic);
    }
    int profile_sort(const ResolvedSort& sort, Span span) const {
        if (sort.kind == SortKind::integer) return -1;
        if (sort.kind == SortKind::boolean) return 0;
        if (sort.kind == SortKind::bitvector) return static_cast<int>(executable_bv_width(sort, span));
        throw Error(span, "uninterpreted sort values are unsupported", ErrorCategory::unsupported);
    }
    static std::string scalar_sort(int width) {
        if (width < 0) return "Int";
        return width ? "(_ BitVec " + std::to_string(width) + ")" : "Bool";
    }
    static std::string scalar_text(const ScalarValue& v) {
        return v.width < 0 ? int_literal(v.value) : bv_solver::literal_arbitrary(v.width, v.value);
    }
    ProfileTerm profile_term(const SExpr& source, const ProfileModel& model = {},
                             const ProfileLocals& locals = {}) const {
        std::size_t budget = 100000;
        return elaborate_profile(source, model, locals, budget, 0);
    }
    ProfileTerm elaborate_profile(const SExpr& e, const ProfileModel& model, const ProfileLocals& locals,
                                  std::size_t& budget, unsigned depth) const {
        if (!budget || depth > 256)
            throw Error(e.span, "term expansion limit exceeded", ErrorCategory::resource_limit);
        --budget;
        auto visit = [&](const SExpr& child, const ProfileLocals& scope) {
            return elaborate_profile(child, model, scope, budget, depth + 1);
        };
        if (annotation(e)) return visit(e.children[1], locals);
        if (form(e, "let")) {
            auto nested = locals;
            std::set<std::string> seen;
            for (const auto& binding : e.children[1].children) {
                auto name = bool_symbol(binding.children[0]);
                if (profile_builtin(name) || !seen.insert(name).second)
                    throw Error(binding.span, "reserved or duplicate let binding", ErrorCategory::semantic);
                nested[name] = std::make_shared<ProfileTerm>(visit(binding.children[1], locals));
            }
            return visit(e.children[2], nested);
        }
        if (form(e, "as") || (e.is_list && !e.children.empty() && form(e.children[0], "as"))) {
            const bool bare = form(e, "as");
            const auto& q = bare ? e : e.children.front();
            auto term = bare ? q.children[1] : e;
            if (!bare) term.children.front() = q.children[1];
            auto result = visit(term, locals);
            const auto sort = make_sort(q.children[2]);
            if (result.scalar.width != profile_sort(resolve_sort(sort.arena, sort.root), q.span))
                throw Error(q.span, "qualified identifier has the wrong result sort", ErrorCategory::semantic);
            return result;
        }
        if (form(e, "forall") || form(e, "exists") || form(e, "match"))
            throw Error(e.span, "unsupported term form", ErrorCategory::unsupported);
        if (!e.is_list && e.kind == TokenKind::numeral)
            return {e, {-1, parse_numeral(e.atom)}, true};
        if (form(e, "_") || (!e.is_list && (e.kind == TokenKind::binary || e.kind == TokenKind::hexadecimal))) {
            if (!bv_logic_) throw Error(e.span, "bit-vector outside selected logic", ErrorCategory::semantic);
            return {e, {static_cast<int>(bv_width(e, {})), bv_value(e, {}, {})}, false, true};
        }
        if (!e.is_list && e.kind != TokenKind::atom && e.kind != TokenKind::quoted_symbol)
            throw Error(e.span, "literal outside selected scalar logic", ErrorCategory::semantic);
        const auto& head = e.is_list ? e.children.at(0) : e;
        const auto name = ints::op(head);
        const auto local = head.is_list ? locals.end() : locals.find(name);
        if (local != locals.end()) {
            if (e.is_list || !local->second)
                throw Error(e.span, "invalid bound variable reference: " + name, ErrorCategory::semantic);
            if (budget < local->second->nodes)
                throw Error(e.span, "term expansion limit exceeded", ErrorCategory::resource_limit);
            budget -= local->second->nodes;
            return *local->second;
        }
        const auto constant = head.is_list ? profile_constants_.end() : profile_constants_.find(name);
        if (constant != profile_constants_.end()) {
            if (e.is_list) throw Error(e.span, "constant applied to arguments", ErrorCategory::semantic);
            const auto found = model.find(name);
            int w = constant->second;
            return {e, {w, found == model.end() ? Integer(0) : found->second}, w < 0, w > 0};
        }
        if (!e.is_list && (name == "true" || name == "false")) return {e, {0, name == "true"}};
        auto definition = head.is_list ? profile_definitions_.end() : profile_definitions_.find(name);
        if (definition != profile_definitions_.end()) {
            const auto& def = definition->second;
            if ((e.is_list ? e.children.size() - 1 : 0) != def.parameters.size())
                throw Error(e.span, "wrong definition arity: " + name, ErrorCategory::semantic);
            ProfileLocals parameters;
            for (std::size_t i = 0; i < def.parameters.size(); ++i) {
                auto arg = visit(e.children[i + 1], locals);
                if (arg.scalar.width != def.parameters[i].second)
                    throw Error(e.span, "wrong definition argument sort", ErrorCategory::semantic);
                parameters.emplace(def.parameters[i].first, std::make_shared<ProfileTerm>(std::move(arg)));
            }
            return visit(def.body, parameters);
        }
        if (!e.is_list || (!head.is_list && !profile_builtin(name)))
            throw Error(e.span, "undeclared symbol or wrong rank: " + name, ErrorCategory::semantic);
        ProfileTerm out;
        out.term.is_list = true;
        out.term.span = e.span;
        out.term.children.push_back(head);
        std::vector<ScalarValue> args;
        for (std::size_t i = 1; i < e.children.size(); ++i) {
            auto arg = visit(e.children[i], locals);
            out.nodes += arg.nodes;
            out.uses_int |= arg.uses_int;
            out.uses_bv |= arg.uses_bv;
            args.push_back(std::move(arg.scalar));
            out.term.children.push_back(std::move(arg.term));
        }
        out.scalar = evaluate_scalar(out.term, args);
        return out;
    }
    // The SyGuS source replay supplies a nonzero magnitude cap to opt into
    // exact nonlinear Int arithmetic. Ordinary Session calls remain linear.
    ScalarValue evaluate_scalar(const SExpr& e, const std::vector<ScalarValue>& args,
                                std::size_t exact_integer_bits = 0, bool sort_only = false) const {
        const auto& head = e.children.front();
        const auto name = ints::op(head);
        auto require = [&](bool ok) {
            if (!ok) throw Error(e.span, "wrong sort or arity for " + name, ErrorCategory::semantic);
        };
        auto all = [&](int width) {
            return std::all_of(args.begin(), args.end(), [&](const auto& v) { return v.width == width; });
        };
        const auto n = args.size();
        require(n > 0);
        if (form(head, "_") && head.children.size() >= 2 && named(head.children[1], "divisible")) {
            require(n == 1 && all(-1) && head.children.size() == 3 && head.children[2].kind == TokenKind::numeral);
            Integer divisor = parse_numeral(head.children[2].atom);
            require(divisor > 0);
            return {0, args[0].value % divisor == 0};
        }
        if (name == "ite") {
            require(n == 3 && args[0].width == 0 && args[1].width == args[2].width);
            return args[args[0].value != 0 ? 1 : 2];
        } else if (name == "=" || name == "distinct") {
            require(n >= 2 && all(args[0].width));
            bool eq = true;
            std::set<Integer> seen;
            for (const auto& a : args) {
                if (name == "=") eq &= a.value == args[0].value;
                else eq &= seen.insert(a.value).second;
            }
            return {0, eq};
        } else if (is_bool_builtin(name)) {
            require(all(0) && (name == "not" ? n == 1 : n >= 2) && name != "true" && name != "false");
            bool b = args.back().value != 0;
            if (name == "not") b = !b;
            for (auto i = n - 1; i > 0; --i) {
                const bool a = args[i - 1].value != 0;
                if (name == "and") b = a && b;
                else if (name == "or") b = a || b;
                else if (name == "xor") b = a != b;
                else b = !a || b;
            }
            return {0, b};
        } else if (name == "+" || name == "-" || name == "*") {
            require(all(-1) && (name == "-" || n >= 2));
            if (name == "*" && !exact_integer_bits &&
                !(n == 2 && (ints::integer_literal(e.children[1]) || ints::integer_literal(e.children[2]))))
                throw Error(e.span, "only multiplication by an integer coefficient is supported", syntax_mode_ == SyntaxMode::smtlib26 && !bv_logic_ ? ErrorCategory::semantic : ErrorCategory::unsupported);
            Integer v = args.front().value;
            if (n == 1) v = -v;
            for (std::size_t i = 1; i < n; ++i) {
                if (name == "-") v -= args[i].value;
                else if (name == "+") v += args[i].value;
                else v *= args[i].value;
                // Operands are already bounded; even a rejected product has
                // at most twice the cap's bit count.
                if (exact_integer_bits && v.bit_length() > exact_integer_bits)
                    throw Error(e.span, "SyGuS Integer magnitude limit", ErrorCategory::resource_limit);
            }
            return {-1, std::move(v)};
        } else if (name == "<" || name == "<=" || name == ">" || name == ">=") {
            require(n >= 2 && all(-1));
            bool b = true;
            for (std::size_t i = 1; i < n; ++i) {
                const auto& a = args[i - 1].value;
                const auto& c = args[i].value;
                b &= name == "<" ? a < c : name == "<=" ? a <= c : name == ">" ? a > c : a >= c;
            }
            return {0, b};
        } else if (bv_logic_ && !ints::builtin(name)) {
            SExpr concrete = e;
            for (std::size_t i = 0; i < n; ++i) {
                require(args[i].width >= 0);
                concrete.children[i + 1] = token(args[i].width ? TokenKind::binary : TokenKind::atom,
                                                scalar_text(args[i]), e.span);
            }
            concrete = inline_bv(concrete);
            const auto width = static_cast<int>(bv_width(concrete, {}));
            return {width, sort_only ? Integer{} : bv_value(concrete, {}, {})};
        } else throw Error(e.span, "operator outside executable arithmetic: " + name,
                           syntax_mode_ == SyntaxMode::smtlib26 && !bv_logic_ ? ErrorCategory::semantic : ErrorCategory::unsupported);
    }
    // Encode Bool declarations in the integer adapter as the predicate p = 1.
    // All other integer values represent false; there are no spurious witnesses.
    SExpr arithmetic_input(const SExpr& term) const {
        if (!term.is_list) {
            if (term.kind != TokenKind::atom && term.kind != TokenKind::quoted_symbol) return term;
            auto c = profile_constants_.find(ints::op(term));
            if (c == profile_constants_.end() || c->second != 0) return term;
            SExpr predicate;
            predicate.is_list = true;
            predicate.span = term.span;
            predicate.children = {token(TokenKind::atom, "=", term.span), term,
                                  token(TokenKind::numeral, "1", term.span)};
            return predicate;
        }
        auto out = term;
        for (std::size_t i = 1; i < out.children.size(); ++i)
            out.children[i] = arithmetic_input(term.children[i]);
        return out;
    }
    ints::Problem profile_arithmetic(const std::vector<SExpr>& terms) const {
        std::vector<SExpr> lowered;
        for (const auto& term : terms) lowered.push_back(arithmetic_input(term));
        try { return ints::translate(int_environment_, lowered, limits_.max_work); }
        catch (const Error& e) {
            // Inputs were already sorted. E.g. an Int-valued ite or equality
            // on Bool is legal even when the conjunction adapter cannot lower it.
            if (e.category() != ErrorCategory::semantic && e.category() != ErrorCategory::unsupported) throw;
            ints::Problem incomplete;
            incomplete.complete = false;
            return incomplete;
        }
    }
    struct ProfileParts {
        std::vector<SExpr> arithmetic, bitvectors;
        bv_solver::Environment bv_inputs;
    };
    ProfileParts profile_parts(const std::vector<SExpr>& terms) const {
        ProfileParts parts;
        std::vector<const SExpr*> pending;
        for (const auto& t : terms) pending.push_back(&t);
        while (!pending.empty()) {
            const auto& t = *pending.back();
            pending.pop_back();
            if (bv_logic_ && form(t, "and")) {
                for (std::size_t i = 1; i < t.children.size(); ++i) pending.push_back(&t.children[i]);
                continue;
            }
            const auto typed = profile_term(t);
            if (bv_logic_ && !typed.uses_int) parts.bitvectors.push_back(inline_bv(t));
            else if (!typed.uses_bv) parts.arithmetic.push_back(t);
        }
        // Do not overwrite an arithmetic witness for a Bool variable that
        // never occurs in the BV component with the BV solver's default.
        for (const auto& t : parts.bitvectors) pending.push_back(&t);
        while (!pending.empty()) {
            const auto& t = *pending.back();
            pending.pop_back();
            if (!t.is_list) {
                const auto found = bv_environment_.find(ints::op(t));
                if (found != bv_environment_.end()) parts.bv_inputs.insert(*found);
            } else if (!form(t, "_")) {
                for (std::size_t i = 1; i < t.children.size(); ++i) pending.push_back(&t.children[i]);
            }
        }
        return parts;
    }
    UnknownDiagnostic lia_limit(std::string reason) const {
        return UnknownDiagnostic(UnknownCategory::resource_limit, UnknownBudget::lia_work,
                                 limits_.max_work, std::move(reason));
    }
    CheckResult solve_profile(const std::vector<SExpr>& terms, ProfileModel& model,
                              ProofComponent& component, std::optional<UnknownDiagnostic>& unknown) const {
        for (const auto& c : profile_constants_) model.emplace(c.first, 0);
        try {
            const auto initial = solve_profile_terms(terms, model, component, unknown);
            if (initial != CheckResult::unknown) return initial;

            // This is a witness-only fallback, not an UNSAT proof rule. Bound
            // both the number of pending branches and the number of solver
            // invocations independently of the size of the input disjunction.
            const auto branch_limit = std::min<std::size_t>(limits_.max_work, 64);
            std::vector<std::vector<SExpr>> pending;
            pending.push_back(terms);
            std::size_t generated = 1, checked = 0;
            while (!pending.empty() && checked < branch_limit) {
                auto branch = std::move(pending.back());
                pending.pop_back();
                std::size_t split = branch.size();
                for (std::size_t i = 0; i < branch.size(); ++i)
                    if (form(branch[i], "or") && branch[i].children.size() >= 3) {
                        split = i;
                        break;
                    }
                if (split != branch.size()) {
                    const auto& disjunction = branch[split];
                    const auto alternatives = disjunction.children.size() - 1;
                    if (alternatives > branch_limit - generated) {
                        unknown.emplace(UnknownCategory::resource_limit, UnknownBudget::lia_work,
                                        branch_limit, "scalar disjunction branch limit");
                        break;
                    }
                    for (std::size_t i = 1; i < disjunction.children.size(); ++i) {
                        auto next = branch;
                        next[split] = disjunction.children[i];
                        pending.push_back(std::move(next));
                    }
                    generated += alternatives;
                    continue;
                }
                // Avoid rerunning the original conjunction when no split exists.
                if (generated == 1) break;
                ++checked;
                ProfileModel candidate;
                for (const auto& c : profile_constants_) candidate.emplace(c.first, 0);
                ProofComponent ignored = ProofComponent::none;
                std::optional<UnknownDiagnostic> branch_unknown;
                if (solve_profile_terms(branch, candidate, ignored, branch_unknown) != CheckResult::sat)
                    continue;
                bool valid = true;
                for (const auto& term : terms)
                    if (profile_term(term, candidate).scalar.value == 0) { valid = false; break; }
                if (valid) {
                    model = std::move(candidate);
                    unknown.reset();
                    return CheckResult::sat;
                }
            }
            return CheckResult::unknown;
        }
        catch (const Error& e) {
            if (e.category() != ErrorCategory::resource_limit) throw;
            unknown.emplace(UnknownCategory::resource_limit, UnknownBudget::term_expansion,
                            std::nullopt, e.what());
            return CheckResult::unknown;
        }
    }
    CheckResult solve_profile_terms(const std::vector<SExpr>& terms, ProfileModel& model,
                                    ProofComponent& component, std::optional<UnknownDiagnostic>& unknown) const {
        const auto parts = profile_parts(terms);
        if (!parts.arithmetic.empty()) {
            const auto problem = profile_arithmetic(parts.arithmetic);
            if (problem.budget_exhausted) unknown = lia_limit("LIA translation work limit");
            else if (!problem.complete)
                unknown.emplace(UnknownCategory::unsupported, UnknownBudget::none, std::nullopt,
                                "outside the LIA conjunction fragment");
            else {
                const auto solved = solve_lia(problem.box, limits_.max_work);
                if (solved.status == CheckResult::unsat) {
                    if (problem.guessed_bounds && !problem.contradictory_bounds)
                        unknown.emplace(UnknownCategory::incomplete, UnknownBudget::none, std::nullopt,
                                        "LIA search exhausted only a guessed box");
                    else if (check_lia_certificate(problem.box, solved.certificate, limits_.max_work)) {
                        component = ProofComponent::arithmetic;
                        return CheckResult::unsat;
                    } else unknown = lia_limit("LIA certificate check work limit");
                } else if (solved.status == CheckResult::unknown) unknown = lia_limit("LIA search work limit");
                else if (!check_lia_model(problem.box, solved.model, limits_.max_work))
                    unknown = lia_limit("LIA model check work limit");
                else {
                    for (std::size_t i = 0; i < problem.names.size(); ++i) {
                        const auto& name = problem.names[i];
                        const auto& value = solved.model[i];
                        model[name] = profile_constants_.at(name) == 0 ? Integer(value == 1) : value;
                    }
                }
            }
        }
        if (!parts.bitvectors.empty()) {
            auto solved = solve_bv(parts.bitvectors, parts.bv_inputs);
            const auto status = std::visit([](const auto& r) { return r.status; }, solved);
            if (status == CheckResult::unsat) {
                component = ProofComponent::bitvector;
                return status;
            }
            if (status == CheckResult::unknown && !unknown)
                unknown = std::visit([&](const auto& r) { return bv_unknown(r.reason, false); }, solved);
            if (auto* r = std::get_if<bv_solver::Result>(&solved)) {
                for (const auto& binding : r->model) model[binding.first] = Integer(std::to_string(binding.second));
            } else {
                for (const auto& binding : std::get<bv_solver::WideResult>(solved).model)
                    model[binding.first] = binding.second;
            }
        }
        // Independent components can share Bool symbols. Never claim SAT for
        // incompatible witnesses; also check every cross-theory residual.
        if (unknown) return CheckResult::unknown;
        for (const auto& term : terms) {
            if (profile_term(term, model).scalar.value != 0) continue;
            unknown.emplace(bv_logic_ ? UnknownCategory::incomplete : UnknownCategory::validation_failed,
                            UnknownBudget::none, std::nullopt, "no validated joint source witness");
            return CheckResult::unknown;
        }
        return CheckResult::sat;
    }
    Reply check(std::vector<SExpr> literals = {}) {
        Reply checked_proof;
        ProofComponent component = ProofComponent::none;
        std::optional<UnknownDiagnostic> unknown;
        const auto with_required_proof = [&](CheckResult result) {
            if (syntax_mode_ != SyntaxMode::smtlib26 || !options_.produce_proofs
                || !literals.empty() || result != CheckResult::unsat) return result;
            try { checked_proof = build_proof({}, component, &unknown); }
            catch (const Error& e) {
                if (e.category() != ErrorCategory::unsupported && e.category() != ErrorCategory::resource_limit) throw;
                if (!unknown) unknown.emplace(e.category() == ErrorCategory::unsupported
                    ? UnknownCategory::unsupported : UnknownCategory::resource_limit,
                    e.category() == ErrorCategory::unsupported ? UnknownBudget::none : UnknownBudget::proof_work,
                    std::nullopt, e.what());
                return CheckResult::unknown;
            }
            return result;
        };
        const auto record_check = [&](CheckResult status, std::vector<SExpr> proof_terms) noexcept {
            if (!options_.produce_unsat_assumptions || status != CheckResult::unsat) literals.clear();
            last_.assumptions = std::move(literals);
            last_.proof_assumptions = std::move(proof_terms);
            last_.current = true;
            last_.proof = std::move(checked_proof);
            last_.proof_component = status == CheckResult::unsat ? component : ProofComponent::none;
            if (status == CheckResult::unknown) last_.unknown = std::move(unknown);
            else last_.unknown.reset();
            phase_ = Phase::active;
            start_mode_ = false;
        };
        const auto check_reply = [](CheckResult status) -> Reply {
            return Response{to_string(status), ResponseKind::check_result, status};
        };
        std::vector<SExpr> executable;
        if (lia_logic_) {
            auto terms = assertion_terms();
            for (const auto& literal : literals) {
                auto typed = profile_term(literal);
                if (typed.scalar.width != 0) throw Error(literal.span, "expected Boolean assumption", ErrorCategory::semantic);
                executable.push_back(std::move(typed.term));
            }
            terms.insert(terms.end(), executable.begin(), executable.end());
            ProfileModel model;
            auto status = solve_profile(terms, model, component, unknown);
            // Checked deep assertions were not lowered. An independent conflict
            // suffices, but a model of only the remaining assertions does not.
            if (status == CheckResult::sat && std::any_of(frames_.begin(), frames_.end(),
                    [](const Frame& f) { return f.deep_assertions != 0; })) {
                status = CheckResult::unknown;
                unknown.emplace(UnknownCategory::unsupported, UnknownBudget::none, std::nullopt,
                                "deep LIA assertions are not solved");
            }
            status = with_required_proof(status);
            if (!options_.produce_models && !options_.produce_assignments) model.clear();
            auto response = check_reply(status);
            last_.result = {status, {}};
            last_.assignment_model.clear();
            last_.bv_assignment_model.clear();
            last_.integers = std::move(model);
            last_.bv.reset();
            record_check(status, std::move(executable));
            return response;
        }
        if (bv_logic_) {
            for (const auto& literal : literals) {
                auto expanded = inline_bv(strip_all_annotations(literal));
                if (bv_width(expanded, bv_environment_) != 0)
                    throw Error(literal.span, "check-sat-assuming requires Boolean terms",
                                ErrorCategory::semantic);
                executable.push_back(std::move(expanded));
            }
            auto terms = executable;
            for (const auto& f : frames_)
                for (const auto& a : f.assertions) terms.push_back(a.term);
            auto solved = solve_bv(terms, bv_environment_);
            const auto status = std::visit([&](auto& r) {
                if (r.status == CheckResult::unsat) component = ProofComponent::bitvector;
                if (r.status == CheckResult::unknown) unknown = bv_unknown(r.reason, true);
                const auto outcome = with_required_proof(r.status);
                if (outcome != r.status) {
                    r.reason = unknown->category == UnknownCategory::resource_limit
                        ? "proof limit" : unknown->backend_reason;
                    unknown->wire_reason = bv_unknown(r.reason, true).wire_reason;
                }
                r.status = outcome;
                return outcome;
            }, solved);
            bv_solver::WideModel query_model;
            if (options_.produce_assignments || options_.produce_models) {
                if (const auto* narrow = std::get_if<bv_solver::Result>(&solved)) {
                    for (const auto& entry : narrow->model)
                        query_model.emplace(entry.first, Integer(std::to_string(entry.second)));
                } else query_model = std::get<bv_solver::WideResult>(solved).model;
                if (status == CheckResult::unknown)
                    for (const auto& entry : bv_environment_) query_model.emplace(entry.first, 0);
            }
            if (!options_.produce_models) std::visit([](auto& r) { r.model.clear(); }, solved);
            auto response = check_reply(status);
            last_.bv.reset();
            last_.wide_bv.reset();
            if (auto* narrow = std::get_if<bv_solver::Result>(&solved)) last_.bv = std::move(*narrow);
            else last_.wide_bv = std::move(std::get<bv_solver::WideResult>(solved));
            last_.bv_assignment_model = std::move(query_model);
            record_check(status, std::move(executable));
            return response;
        }
        std::vector<SExpr> terms;
        for (const auto& literal : literals)
            executable.push_back(normalize(strip_all_annotations(literal)));
        if (uncertified_recursive_) {
            unknown.emplace(UnknownCategory::resource_limit, UnknownBudget::term_expansion,
                            std::nullopt, "recursive unfolding limit");
            auto response = check_reply(CheckResult::unknown);
            last_.result = {CheckResult::unknown, {}};
            last_.assignment_model.clear();
            record_check(CheckResult::unknown, {});
            return response;
        }
        terms = executable;
        std::optional<IncrementalBoolSolver> fresh;
        if (!solver_) {
            fresh.emplace(boolean_variables(), limits_, max_variables_);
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
        auto& solver = fresh ? *fresh : *solver_;
        auto solved = solver.check(terms);
        if (solved.status == CheckResult::unsat) component = ProofComponent::boolean;
        if (solved.status == CheckResult::unknown) {
            std::size_t active = 0;
            for (const auto& frame : frames_) active += frame.assertions.size();
            // The incremental API does not expose a sublimit or distinguish
            // assumption encoding, search, and witness checking failures.
            const auto variables = static_cast<std::size_t>(std::count_if(environment_.begin(), environment_.end(),
                [](const auto& entry) { return !entry.second.body && entry.second.parameters.empty(); }));
            if (variables > max_variables_)
                unknown.emplace(UnknownCategory::resource_limit, UnknownBudget::boolean_variables, max_variables_);
            else unknown.emplace(UnknownCategory::resource_limit,
                solver.encoded_assertion_count() < active || variables > limits_.max_cnf_variables
                    ? UnknownBudget::boolean_encoding : UnknownBudget::boolean_check);
        }
        const auto status = solved.status = with_required_proof(solved.status);
        BoolModel query_model;
        if (status == CheckResult::sat && (options_.produce_assignments || options_.produce_models))
            query_model = solved.model;
        else if (status == CheckResult::unknown && (options_.produce_assignments || options_.produce_models))
            for (const auto& entry : environment_)
                if (!entry.second.body) query_model.emplace(entry.first, false);
        if (!options_.produce_models) solved.model.clear();
        if (fresh) solver_.emplace(std::move(*fresh));
        last_.result = std::move(solved);
        last_.assignment_model = std::move(query_model);
        record_check(status, std::move(executable));
        return std::move(replies[status == CheckResult::sat ? 0 : status == CheckResult::unsat ? 1 : 2]);
    }
    static constexpr std::size_t max_core_rechecks = 64;

    std::vector<std::string> boolean_variables() const {
        std::vector<std::string> variables;
        for (const auto& entry : environment_)
            if (!entry.second.body && entry.second.parameters.empty()) variables.push_back(entry.first);
        return variables;
    }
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
            ProfileModel model;
            ProofComponent component = ProofComponent::none;
            std::optional<UnknownDiagnostic> unknown;
            return solve_profile(terms, model, component, unknown) == CheckResult::unsat;
        }
        if (bv_logic_)
            return std::visit([](const auto& r) { return r.status == CheckResult::unsat; }, solve_bv(terms, bv_environment_));
        return BoolSolver(max_variables_, limits_).check(boolean_variables(), terms).status == CheckResult::unsat;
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
        require_model(span, "get-model", options_.produce_models);
        if (lia_logic_) {
            ScalarModelResponse mixed;
            std::string text = "(";
            bool only_int = true;
            for (const auto& entry : last_.integers) {
                ScalarValue v{profile_constants_.at(entry.first), entry.second};
                only_int &= v.width == -1;
                text += "\n  (define-fun " + symbol_spelling(entry.first) + " () " + scalar_sort(v.width) + " " + scalar_text(v) + ")";
                mixed.bindings.emplace(entry.first, std::move(v));
            }
            text += "\n)";
            if (only_int) return Response{text, ResponseKind::model, IntModelResponse{last_.integers}};
            return Response{text, ResponseKind::model, std::move(mixed)};
        }
        std::string text = "(";
        if (bv_logic_) {
            WideBVModelResponse payload;
            for (const auto& entry : last_.bv_assignment_model) {
                const auto w = bv_environment_.at(entry.first);
                payload.bindings.emplace(entry.first, WideBVBinding{w, entry.second});
                text += "\n  (define-fun " + symbol_spelling(entry.first) + " () "
                     + (w ? "(_ BitVec " + std::to_string(w) + ")" : "Bool") + " "
                     + bv_solver::literal_arbitrary(w, entry.second) + ")";
            }
            if (std::none_of(payload.bindings.begin(), payload.bindings.end(),
                             [](const auto& p) { return p.second.width > 64; })) {
                BVModelResponse narrow;
                for (const auto& p : payload.bindings)
                    narrow.bindings.emplace(p.first, BVBinding{p.second.width, std::stoull(p.second.value.to_string())});
                return Response{text + "\n)", ResponseKind::model, std::move(narrow)};
            }
            return Response{text + "\n)", ResponseKind::model, std::move(payload)};
        }
        ModelResponse payload{last_.assignment_model, {}};
        for (const auto& entry : payload.bindings)
            text += "\n  (define-fun " + symbol_spelling(entry.first)
                 + " () Bool " + print_bool(entry.second) + ")";
        for (const auto& entry : environment_) {
            if (!entry.second.body || entry.second.recursive) continue;
            auto body = model_definition_body(*entry.second.body, payload.bindings);
            payload.definitions.push_back({entry.first, entry.second.parameters, std::move(body)});
        }
        text += "\n)";
        return Response{std::move(text), ResponseKind::model, std::move(payload)};
    }
    Reply values(const SExpr& terms) const {
        if (lia_logic_) {
            ScalarValuesResponse mixed;
            std::string text = "(";
            bool only_int = true;
            for (const auto& term : terms.children) {
                auto v = profile_term(term, last_.integers).scalar;
                only_int &= v.width == -1;
                if (!mixed.bindings.empty()) text += ' ';
                text += "(" + print(term) + " " + scalar_text(v) + ")";
                mixed.bindings.emplace_back(term, std::move(v));
            }
            if (only_int) {
                IntValuesResponse payload;
                for (auto& pair : mixed.bindings) payload.bindings.emplace_back(std::move(pair.first), std::move(pair.second.value));
                return Response{text + ')', ResponseKind::values, std::move(payload)};
            }
            return Response{text + ')', ResponseKind::values, std::move(mixed)};
        }
        if (bv_logic_) {
            WideBVValuesResponse payload;
            std::string text = "(";
            for (const auto& term : terms.children) {
                const auto expanded = inline_bv(strip_all_annotations(term));
                const auto w = bv_width(expanded, bv_environment_);
                const auto v = bv_value(expanded, bv_environment_, last_.bv_assignment_model);
                if (!payload.bindings.empty()) text += ' ';
                text += "(" + print(term) + " " + bv_solver::literal_arbitrary(w, v) + ")";
                payload.bindings.emplace_back(term, WideBVBinding{w, v});
            }
            if (std::none_of(payload.bindings.begin(), payload.bindings.end(),
                             [](const auto& p) { return p.second.width > 64; })) {
                BVValuesResponse narrow;
                for (auto& p : payload.bindings)
                    narrow.bindings.emplace_back(std::move(p.first), BVBinding{p.second.width, std::stoull(p.second.value.to_string())});
                return Response{text + ')', ResponseKind::values, std::move(narrow)};
            }
            return Response{text + ')', ResponseKind::values, std::move(payload)};
        }
        ValuesResponse payload;
        std::string text = "(";
        for (const auto& term : terms.children) {
            const auto normalized = normalize(strip_all_annotations(term));
            bool value = false;
            if (!BoolSolver::evaluate(normalized, last_.assignment_model, value))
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
            if (!last_.current)
                throw Error(key.span, "all-statistics requires a current check result",
                            ErrorCategory::semantic);
            std::size_t assertions = 0;
            for (const auto& frame : frames_) assertions += frame.assertions.size() + frame.deep_assertions;
            value = std::to_string(assertions);
            return Response{"(:assertion-count " + value + ")", ResponseKind::info,
                            InfoResponse{":assertion-count", value}};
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
            value = last_.unknown->wire_reason;
        } else throw Error(key.span, "unsupported info keyword: " + key.spelling,
                           ErrorCategory::unsupported);
        return Response{"(" + key.spelling + " " + value + ")", ResponseKind::info,
                        InfoResponse{key.spelling, std::move(value)}};
    }
    void set_info(const AttributeSyntax& info) {
        const auto& value = info.value;
        const auto span = value ? value->span : info.span;
        if (info.keyword == ":smt-lib-version") {
            if (!value || !ast_detail::token(*value, TokenKind::decimal))
                throw Error(span, "expected decimal for :smt-lib-version", ErrorCategory::semantic);
            if (syntax_mode_ != SyntaxMode::smtlib26 && (value->atom.compare(0, 3, "2.6") != 0
                || value->atom.find_first_not_of('0', 3) != std::string::npos))
                throw Error(span, "only SMT-LIB 2.6 is supported", ErrorCategory::semantic);
        } else if (syntax_mode_ == SyntaxMode::smtlib26 && info.keyword == ":source") {
            if (!value || (!ast_detail::token(*value, TokenKind::string_literal)
                           && !ast_detail::token(*value, TokenKind::quoted_symbol)))
                throw Error(span, "expected string or quoted symbol for :source", ErrorCategory::semantic);
        } else if (syntax_mode_ == SyntaxMode::smtlib26 && info.keyword == ":license") {
            if (!value || !ast_detail::token(*value, TokenKind::string_literal))
                throw Error(span, "expected string for :license", ErrorCategory::semantic);
        } else if (syntax_mode_ == SyntaxMode::smtlib26 && info.keyword == ":category") {
            if (!value || !ast_detail::token(*value, TokenKind::string_literal)
                || (value->atom != "\"crafted\"" && value->atom != "\"random\"" && value->atom != "\"industrial\""))
                throw Error(span, "unknown benchmark category", ErrorCategory::semantic);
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
            auto reply = success(options_.print_success);
            auto& channel = output_channel(attribute.keyword);
            if (value->atom == channel_default(attribute.keyword)) {
                channel = {};
                return reply;
            }
            if (!file_output_channels_)
                throw Error(value->span, "output channel redirection is not supported",
                            ErrorCategory::unsupported);
            std::string path;
            for (std::size_t i = 1; i + 1 < value->atom.size(); ++i) {
                if (value->atom[i] == '\0')
                    throw Error(value->span, "output channel filename contains NUL", ErrorCategory::semantic);
                path += value->atom[i];
                if (value->atom[i] == '"') ++i;
            }
            OutputChannel selected{value->atom, std::move(path)};
            if (!*selected.file)
                throw Error(value->span, "cannot open output channel", ErrorCategory::semantic);
            channel = std::move(selected);
            return reply;
        }
        if (numeric_option(attribute.keyword)) {
            if (attribute.keyword == ":random-seed" && !start_mode_)
                throw Error(key_span, "random-seed must be set in start mode",
                            ErrorCategory::semantic);
            if (!value || value->is_list || value->kind != TokenKind::numeral)
                throw Error(value ? value->span : key_span, "expected numeral option value",
                            ErrorCategory::syntax);
            auto reply = success(options_.print_success);
            numeric_options_.insert_or_assign(attribute.keyword, std::string(value->atom));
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
    void define(const FunctionDefinitionSyntax& definition, const SyntaxArena& arena, SExpr source,
                bool recursive = false) {
        const auto& signature = definition.signature;
        auto name = new_name(signature.symbol);
        require_bool_sort(arena, signature.result);
        std::vector<std::string> params;
        std::set<std::string> seen;
        for (const auto& param : signature.parameters) {
            require_bool_sort(arena, param.sort);
            auto key = param.symbol.name();
            require_user_name(key, param.symbol.span);
            bool_elaboration::require_bindable(key, param.symbol.span);
            if (!seen.insert(key).second)
                throw Error(param.symbol.span, "duplicate function parameter",
                            ErrorCategory::semantic);
            params.push_back(std::move(key));
        }
        source = boolean_qualifiers(std::move(source));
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
            validation[name] = BoolDefinition{params, source, true};
            std::optional<std::string> uncertified;
            try {
                (void)normalize_bool(source, validation, params);
            } catch (const UnsupportedBool& e) {
                if (e.category() != ErrorCategory::resource_limit)
                    throw Error(e.span(), e.what(), e.category());
                if (syntax_mode_ == SyntaxMode::smtlib26 && (options_.produce_assignments || options_.produce_models))
                    throw Error(source.span, "recursive interpretation unavailable for model queries", ErrorCategory::unsupported);
                uncertified = name;
            }
            declare(std::move(name), BoolDefinition{std::move(params), source, true});
            uncertified_recursive_ = std::move(uncertified);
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
    bool reserved_sort(std::string_view name) const {
        return name == "Bool" || (lia_logic_ && name == "Int");
    }
    void fresh_sort_name(const SymbolSyntax& symbol) const {
        const auto key = symbol.name();
        require_user_name(key, symbol.span);
        if (reserved_sort(key) || sorts_.count(key))
            throw Error(symbol.span, "sort already declared: " + key, ErrorCategory::semantic);
    }
    void fresh_function_name(const SymbolSyntax& symbol) const {
        const auto key = symbol.name();
        if (lia_logic_) fresh_profile_name(key, symbol.span);
        else if (bv_logic_) {
            require_user_name(key, symbol.span);
            if (bv_solver::builtin(key) || bv_environment_.count(key) || bv_definitions_.count(key))
                throw Error(symbol.span, "symbol already declared: " + key, ErrorCategory::semantic);
        } else new_name(symbol);
    }
    struct FunctionRank {
        std::vector<ResolvedSort> arguments;
        ResolvedSort result;
    };
    bool theory_function(const std::string& name) const {
        return is_bool_builtin(name) || (lia_logic_ && ints::builtin(name))
            || (bv_logic_ && bv_solver::builtin(name));
    }
    FunctionRank validate_definition_signature(const FunctionSignatureSyntax& sig, const SyntaxArena& arena) const {
        fresh_function_name(sig.symbol);
        FunctionRank rank;
        std::set<std::string> parameters;
        for (const auto& param : sig.parameters) {
            const auto name = param.symbol.name();
            require_user_name(name, param.symbol.span);
            if (theory_function(name) || !parameters.insert(name).second)
                throw Error(param.symbol.span, "reserved or duplicate parameter", ErrorCategory::semantic);
            rank.arguments.push_back(resolve_sort(arena, param.sort, {}, 0, false));
        }
        rank.result = resolve_sort(arena, sig.result, {}, 0, false);
        return rank;
    }
    static ResolvedSort stored_scalar_sort(int width) {
        if (width > 0) return bitvector_sort(width);
        return {width < 0 ? SortKind::integer : SortKind::boolean};
    }
    std::optional<FunctionRank> existing_rank(const std::string& name) const {
        if (lia_logic_) {
            if (auto c = profile_constants_.find(name); c != profile_constants_.end())
                return FunctionRank{{}, stored_scalar_sort(c->second)};
            if (auto f = profile_definitions_.find(name); f != profile_definitions_.end()) {
                FunctionRank rank{{}, stored_scalar_sort(f->second.result)};
                for (const auto& p : f->second.parameters) rank.arguments.push_back(stored_scalar_sort(p.second));
                return rank;
            }
        } else if (bv_logic_) {
            if (auto c = bv_environment_.find(name); c != bv_environment_.end())
                return FunctionRank{{}, stored_scalar_sort(static_cast<int>(c->second))};
            if (auto f = bv_definitions_.find(name); f != bv_definitions_.end()) {
                FunctionRank rank{{}, stored_scalar_sort(static_cast<int>(f->second.result))};
                for (const auto& p : f->second.parameters)
                    rank.arguments.push_back(stored_scalar_sort(static_cast<int>(p.second)));
                return rank;
            }
        } else if (auto f = environment_.find(name); f != environment_.end()) {
            const ResolvedSort boolean{SortKind::boolean};
            return FunctionRank{std::vector<ResolvedSort>(f->second.parameters.size(), boolean), boolean};
        }
        return {};
    }
    // Checks ranks only. No evaluation, unfolding, placeholder declarations,
    // or backend width limits are needed to determine a term's sort.
    class DefinitionValidator {
        using Locals = std::map<std::string, std::optional<ResolvedSort>>;
        const Session& session_;
        const SyntaxArena& arena_;
        std::map<std::string, FunctionRank> recursive_;
        std::map<std::string, ResolvedSort> labels_;
        std::size_t budget_ = 100000;
        const ResolvedSort boolean_{SortKind::boolean};
        const ResolvedSort integer_{SortKind::integer};

        static void require(bool valid, Span span, const char* message) {
            if (!valid) throw Error(span, message, ErrorCategory::semantic);
        }
        static Integer numeral_index(const IndexSyntax& index, Span span) {
            const auto* numeral = std::get_if<NumeralSyntax>(&index);
            require(numeral != nullptr, span, "expected numeral index");
            return parse_numeral(numeral->spelling);
        }
        ResolvedSort indexed(const IdentifierSyntax& id, const std::vector<ResolvedSort>& a) const {
            const auto name = id.symbol.name();
            const auto& indices = id.indices;
            if (session_.lia_logic_ && name == "divisible") {
                require(indices.size() == 1 && a.size() == 1 && a[0] == integer_,
                        id.span, "wrong rank for divisible");
                require(numeral_index(indices[0], id.span) > 0, id.span, "divisor index must be positive");
                return boolean_;
            }
            if (session_.bv_logic_) {
                if (const auto* op = bv_solver::detail::lookup_indexed(name)) {
                    require(indices.size() == op->indices && a.size() == 1 && a[0].kind == SortKind::bitvector,
                            id.span, "wrong rank for indexed bit-vector operator");
                    const auto i = numeral_index(indices[0], id.span);
                    const auto& width = a[0].width;
                    using Op = bv_solver::detail::Op;
                    switch (op->op) {
                    case Op::extract: {
                        const auto j = numeral_index(indices[1], id.span);
                        require(j <= i && i < width, id.span, "extract indices are out of range");
                        return bitvector_sort(i - j + 1);
                    }
                    case Op::zext: case Op::sext: return bitvector_sort(width + i);
                    case Op::repeat:
                        require(i > 0, id.span, "repeat count must be positive");
                        return bitvector_sort(width * i);
                    default: return a[0]; // rotate preserves width
                    }
                }
                if (name.size() > 2 && name.compare(0, 2, "bv") == 0
                    && name.find_first_not_of("0123456789", 2) == std::string::npos) {
                    require(indices.size() == 1 && a.empty() && (name.size() == 3 || name[2] != '0'),
                            id.span, "wrong rank for bit-vector numeral");
                    auto width = numeral_index(indices[0], id.span);
                    require(width > 0, id.span, "bit-vector width must be positive");
                    // A decimal digit accounts for fewer than four bits.
                    if (Integer(name.size() - 2) * 4 > width) {
                        Integer value;
                        for (auto digit = name.begin() + 2; digit != name.end(); ++digit) {
                            value = value * 10 + (*digit - '0');
                            require(Integer(value.bit_length()) <= width, id.span, "bit-vector numeral does not fit its width");
                        }
                    }
                    return bitvector_sort(std::move(width));
                }
            }
            throw Error(id.span, "undeclared indexed identifier: " + name, ErrorCategory::semantic);
        }
        ResolvedSort builtin(const std::string& name, const std::vector<ResolvedSort>& a, Span span) const {
            const auto n = a.size();
            auto check = [&](bool ok) {
                if (!ok) throw Error(span, "wrong sort or arity for " + name, ErrorCategory::semantic);
            };
            auto all = [&](const ResolvedSort& sort) {
                return std::all_of(a.begin(), a.end(), [&](const auto& x) { return x == sort; });
            };
            if (name == "true" || name == "false") { check(n == 0); return boolean_; }
            if (name == "=" || name == "distinct") { check(n >= 2 && all(a.front())); return boolean_; }
            if (name == "ite") { check(n == 3 && a[0] == boolean_ && a[1] == a[2]); return a[1]; }
            if (is_bool_builtin(name)) {
                check((name == "not" ? n == 1 : n >= 2) && all(boolean_));
                return boolean_;
            }
            if (session_.lia_logic_ && ints::builtin(name)) {
                const bool comparison = name == "<" || name == "<=" || name == ">" || name == ">=";
                check(all(integer_) && (name == "-" ? n >= 1 : name == "abs" ? n == 1 : name == "mod" ? n == 2 : n >= 2));
                if (!session_.bv_logic_)
                    check(name != "div" && name != "mod" && name != "abs");
                return comparison ? boolean_ : integer_;
            }
            const auto* bv = bv_solver::detail::lookup(name);
            const bool associative = name == "bvand" || name == "bvor" || name == "bvxor"
                || name == "bvadd" || name == "bvmul";
            check(bv ? n >= bv->min_args && (associative || n <= bv->max_args) : n == 2);
            for (const auto& arg : a) check(arg.kind == SortKind::bitvector);
            if (name == "concat") return bitvector_sort(a[0].width + a[1].width);
            check(all(a.front()));
            if (bv && bv->rule == bv_solver::detail::Rule::bv_compare) return boolean_;
            if (name == "bvcomp") return bitvector_sort(1);
            return a.front();
        }
        ResolvedSort reference(const QualifiedIdentifierSyntax& id, const std::vector<ResolvedSort>& args,
                               const Locals& locals, bool recursive_visible) const {
            ResolvedSort result;
            const auto name = id.identifier.symbol.name();
            if (!id.identifier.indices.empty()) result = indexed(id.identifier, args);
            else if (auto local = locals.find(name); local != locals.end()) {
                require(local->second.has_value(), id.span, ":named term must be closed");
                require(args.empty(), id.span, "bound variable is not a function");
                result = *local->second;
            } else if (session_.theory_function(name)) result = builtin(name, args, id.span);
            else if (auto label = labels_.find(name); label != labels_.end()) {
                require(args.empty(), id.span, ":named label is not a function");
                result = label->second;
            } else {
                const auto recursive = recursive_.find(name);
                auto existing = session_.existing_rank(name);
                const auto* rank = recursive_visible && recursive != recursive_.end()
                    ? &recursive->second : existing ? &*existing : nullptr;
                if (!rank) throw Error(id.span, "undeclared function: " + name, ErrorCategory::semantic);
                require(rank->arguments == args, id.span, "wrong function argument sorts or arity");
                result = rank->result;
            }
            if (id.sort)
                require(session_.resolve_sort(arena_, *id.sort, {}, 0, false) == result,
                        id.span, "qualified identifier has the wrong result sort");
            return result;
        }
        ResolvedSort term(TermSyntaxId id, const Locals& locals, bool recursive_visible, unsigned depth) {
            const auto& node = arena_[id];
            if (!budget_ || depth >= Limits{}.max_depth)
                throw Error(node.span, "definition validation limit exceeded", ErrorCategory::resource_limit);
            --budget_;
            auto visit = [&](TermSyntaxId child) { return term(child, locals, recursive_visible, depth + 1); };
            if (const auto* value = std::get_if<ConstantSyntax>(&node.value)) {
                if (session_.lia_logic_ && value->kind == TokenKind::numeral) return integer_;
                if (session_.bv_logic_ && (value->kind == TokenKind::binary || value->kind == TokenKind::hexadecimal))
                    return bitvector_sort(Integer(value->spelling.size() - 2)
                                          * (value->kind == TokenKind::binary ? 1 : 4));
                throw Error(node.span, "literal is not in the selected logic", ErrorCategory::semantic);
            }
            if (const auto* ref = std::get_if<QualifiedIdentifierSyntax>(&node.value))
                return reference(*ref, {}, locals, recursive_visible);
            if (const auto* app = std::get_if<ApplicationSyntax>(&node.value)) {
                std::vector<ResolvedSort> args;
                for (auto arg : app->arguments) args.push_back(visit(arg));
                return reference(app->function, args, locals, recursive_visible);
            }
            if (const auto* let = std::get_if<LetSyntax>(&node.value)) {
                Locals nested = locals;
                std::set<std::string> seen;
                for (const auto& binding : let->bindings) {
                    const auto name = binding.symbol.name();
                    require(!session_.theory_function(name) && seen.insert(name).second,
                            binding.span, "reserved or duplicate let binding");
                    nested.insert_or_assign(name, visit(binding.value));
                }
                return term(let->body, nested, recursive_visible, depth + 1);
            }
            if (const auto* q = std::get_if<QuantifierSyntax>(&node.value)) {
                Locals nested = locals;
                for (const auto& binder : q->variables) {
                    const auto name = binder.symbol.name();
                    require(!session_.theory_function(name), binder.span, "reserved quantified variable");
                    nested.insert_or_assign(name, session_.resolve_sort(arena_, binder.sort, {}, 0, false));
                }
                require(term(q->body, nested, recursive_visible, depth + 1) == boolean_,
                        node.span, "quantifier body must have sort Bool");
                return boolean_;
            }
            if (const auto* annotation = std::get_if<AnnotationSyntax>(&node.value)) {
                if (std::none_of(annotation->attributes.begin(), annotation->attributes.end(),
                                 [](const auto& attr) { return attr.keyword == ":named"; }))
                    return visit(annotation->term);
                Locals forbidden;
                for (const auto& local : locals) forbidden.emplace(local.first, std::nullopt);
                auto sort = term(annotation->term, forbidden, false, depth + 1);
                for (const auto& attr : annotation->attributes) {
                    if (attr.keyword != ":named") continue;
                    if (!attr.value || attr.value->is_list ||
                        (attr.value->kind != TokenKind::atom && attr.value->kind != TokenKind::quoted_symbol))
                        throw Error(attr.span, ":named requires a symbol", ErrorCategory::syntax);
                    const auto name = bool_symbol(*attr.value);
                    Session::require_user_name(name, attr.span);
                    require(!session_.theory_function(name) && !session_.existing_rank(name)
                            && !recursive_.count(name) && labels_.emplace(name, sort).second,
                            attr.span, ":named label is not fresh");
                }
                return sort;
            }
            throw Error(node.span, "match requires a datatype sort in the current signature", ErrorCategory::semantic);
        }
    public:
        DefinitionValidator(const Session& session, const SyntaxArena& arena) : session_(session), arena_(arena) {}
        void add_recursive(const FunctionSignatureSyntax& sig) {
            auto rank = session_.validate_definition_signature(sig, arena_);
            require(recursive_.emplace(sig.symbol.name(), std::move(rank)).second,
                    sig.span, "duplicate recursive function");
        }
        void body(const FunctionSignatureSyntax& sig, TermSyntaxId root, bool recursive) {
            const auto rank = recursive ? recursive_.at(sig.symbol.name())
                : session_.validate_definition_signature(sig, arena_);
            Locals locals;
            for (std::size_t i = 0; i < sig.parameters.size(); ++i)
                locals.emplace(sig.parameters[i].symbol.name(), rank.arguments[i]);
            require(term(root, locals, recursive, 0) == rank.result, arena_[root].span,
                    "wrong definition result sort");
            if (!recursive) require(!labels_.count(sig.symbol.name()), sig.span, "function conflicts with :named label");
        }
        bool has_labels() const noexcept { return !labels_.empty(); }
    };
    void validate_datatypes(const CommandSyntax& command) const {
        std::map<std::string, std::size_t> group;
        std::vector<const DatatypeSyntax*> types;
        auto add = [&](const SymbolSyntax& name, const DatatypeSyntax& datatype) {
            fresh_sort_name(name);
            if (!group.emplace(name.name(), types.size()).second)
                throw Error(name.span, "duplicate datatype name", ErrorCategory::semantic);
            types.push_back(&datatype);
        };
        if (const auto* single = std::get_if<DatatypeDeclarationSyntax>(&command.value)) {
            add(single->symbol, single->datatype);
        } else {
            const auto& decl = std::get<DatatypeDeclarationsSyntax>(command.value);
            for (std::size_t i = 0; i < decl.sorts.size(); ++i) {
                if (decl.sorts[i].arity.spelling != std::to_string(decl.datatypes[i].parameters.size()))
                    throw Error(decl.sorts[i].span, "wrong datatype parameter count", ErrorCategory::semantic);
                add(decl.sorts[i].symbol, decl.datatypes[i]);
            }
        }
        std::set<std::string> functions;
        auto introduce = [&](const SymbolSyntax& symbol) {
            fresh_function_name(symbol);
            if (!functions.insert(symbol.name()).second)
                throw Error(symbol.span, "duplicate constructor or selector", ErrorCategory::semantic);
        };
        // Each productive sort discharges its incoming selector edges once.
        // A constructor becomes usable when all its fields are inhabited.
        std::vector<std::vector<std::size_t>> uses(types.size());
        std::vector<std::size_t> owner, missing, ready;
        for (std::size_t i = 0; i < types.size(); ++i) {
            SortSubstitution params;
            for (const auto& p : types[i]->parameters) {
                require_user_name(p.name(), p.span);
                if (!params.emplace(p.name(), ResolvedSort{SortKind::parameter}).second)
                    throw Error(p.span, "duplicate datatype parameter", ErrorCategory::semantic);
            }
            for (const auto& ctor : types[i]->constructors) {
                introduce(ctor.symbol);
                const auto c = owner.size();
                owner.push_back(i);
                missing.push_back(0);
                for (const auto& field : ctor.selectors) {
                    introduce(field.symbol);
                    const auto& sort = command.arena[field.sort];
                    const auto key = sort.identifier.symbol.name();
                    auto ref = group.find(key);
                    if (ref == group.end() || params.count(key) || !sort.identifier.indices.empty()) {
                        // A group member below an external head is not in scope here.
                        resolve_sort(command.arena, field.sort, params, 0, false);
                    } else {
                        if (sort.arguments.size() != types[ref->second]->parameters.size())
                            throw Error(sort.span, "wrong datatype sort arity", ErrorCategory::semantic);
                        for (auto arg : sort.arguments) resolve_sort(command.arena, arg, params, 0, false);
                        uses[ref->second].push_back(c);
                        ++missing[c];
                    }
                }
                if (missing[c] == 0) ready.push_back(i);
            }
        }
        std::vector<bool> inhabited(types.size());
        while (!ready.empty()) {
            const auto i = ready.back();
            ready.pop_back();
            if (inhabited[i]) continue;
            inhabited[i] = true;
            for (auto c : uses[i]) if (--missing[c] == 0) ready.push_back(owner[c]);
        }
        for (std::size_t i = 0; i < types.size(); ++i)
            if (!inhabited[i]) throw Error(types[i]->span, "datatype is not well founded", ErrorCategory::semantic);
    }
    void add_sort(const SymbolSyntax& symbol, SortDefinition definition) {
        fresh_sort_name(symbol);
        const auto key = symbol.name();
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
        if (n == 0) {
            if (syntax_mode_ == SyntaxMode::smtlib26) changed_context();
            return;
        }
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
            profile_constants_.clear();
            profile_definitions_.clear();
            sorts_.clear();
            status_.reset();
            numeric_options_.clear();
            uncertified_recursive_.reset();
            declarations_made_ = false;
            phase_ = Phase::configuring;
            start_mode_ = true;
        } else {
            if (syntax_mode_ == SyntaxMode::smtlib26 && !options_.global_declarations) {
                for (const auto& frame : frames_) drop_names(frame);
                frames_.resize(1);
                frames_.front() = {};
                invalidate();
                return;
            }
            // Popped levels lose their declarations; the first level cannot be
            // popped, so its declarations survive reset-assertions. Only its
            // assertions are removed.
            for (std::size_t i = 1; i < frames_.size(); ++i) drop_names(frames_[i]);
            Frame first = std::move(frames_.front());
            first.assertions.clear();
            first.deep_assertions = 0;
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
            || last_.status() != CheckResult::unsat)
            throw Error(span, "get-unsat-assumptions requires enabled production and a current unsat result",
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
    static void reject_named_annotations(const SExpr& e, Span span) {
        std::vector<NamedTerm> entries;
        collect_named(e, entries);
        if (!entries.empty())
            throw Error(span, ":named annotations are unsupported in this command",
                        ErrorCategory::unsupported);
    }
    void add_inline_definition(const NamedTerm& entry, const std::set<std::string>& bound,
                               std::set<std::string>& staged) {
        const auto& plain = entry.term;
        const auto use = plain.span;
        require_user_name(entry.name, use);
        if (lia_logic_ ? (profile_builtin(entry.name) || profile_constants_.count(entry.name)
                          || profile_definitions_.count(entry.name))
                       : bv_logic_ ? (bv_solver::builtin(entry.name) || bv_definitions_.count(entry.name)
                                      || bv_environment_.count(entry.name))
                                   : (is_bool_builtin(entry.name) || environment_.count(entry.name)))
            throw Error(use, ":named label is not fresh: " + entry.name, ErrorCategory::semantic);
        staged.insert(entry.name);
        if (lia_logic_) {
            ProfileLocals forbidden;
            for (const auto& name : bound) forbidden.emplace(name, nullptr);
            auto typed = profile_term(plain, {}, forbidden);
            profile_definitions_.emplace(entry.name, ProfileDefinition{{}, std::move(typed.term), typed.scalar.width});
        } else if (bv_logic_) {
            auto env = bv_environment_;
            for (const auto& name : bound) env.erase(name);
            try {
                BVLocals forbidden;
                for (const auto& name : bound) forbidden.emplace(name, name);
                auto body = inline_bv(plain, forbidden, env, use);
                const auto width = bv_width(body, env);
                bv_definitions_.emplace(entry.name, BVDefinition{{}, width, std::move(body)});
            } catch (const Error& e) {
                if (e.category() == ErrorCategory::semantic)
                    throw Error(e.span(), ":named term must be closed and well-sorted: "
                                + std::string(e.what()), ErrorCategory::semantic);
                throw;
            }
        } else {
            auto env = environment_;
            for (const auto& name : bound) env.erase(name);
            try {
                auto body = normalize_bool(boolean_qualifiers(plain), env);
                environment_.emplace(entry.name, BoolDefinition{{}, std::move(body)});
            }
            catch (const UnsupportedBool& e) { throw Error(e.span(), e.what(), e.category()); }
            catch (const Error& e) {
                if (e.category() == ErrorCategory::semantic)
                    throw Error(e.span(), ":named term must be closed and well-sorted: "
                                + std::string(e.what()), ErrorCategory::semantic);
                throw;
            }
        }
        if (!options_.global_declarations) frames_.back().names.push_back(entry.name);
    }
    void add_inline_definitions(const SExpr& e, const std::set<std::string>& bound,
                                const std::set<std::string>& pending, std::set<std::string>& staged) {
        if (!e.is_list) {
            if (e.kind == TokenKind::atom || e.kind == TokenKind::quoted_symbol) {
                const auto name = bool_symbol(e);
                if (pending.count(name) && !bound.count(name) && !staged.count(name))
                    throw Error(e.span, ":named label used before its definition: " + name,
                                ErrorCategory::semantic);
            }
            return;
        }
        if (annotation(e)) {
            add_inline_definitions(e.children[1], bound, pending, staged);
            for (std::size_t i = 2; i < e.children.size(); ++i) {
                const auto& key = e.children[i];
                if (!key.is_list && key.kind == TokenKind::keyword && key.atom == ":named")
                    add_inline_definition({named_value(e.children, i), strip_all_annotations(e.children[1])},
                                          bound, staged);
            }
            return;
        }
        // A symbol used as an index (or as the name in an indexed identifier)
        // does not refer to an unindexed :named definition of the same spelling.
        if (form(e, "_")) return;
        if (form(e, "as") && e.children.size() == 3) {
            // Only the identifier can reference an inline term definition.
            add_inline_definitions(e.children[1], bound, pending, staged);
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
                    add_inline_definitions(binding.children[1], bound, pending, staged);
            add_inline_definitions(e.children[2], nested, pending, staged);
            return;
        }
        if ((form(e, "forall") || form(e, "exists")) && e.children.size() == 3
            && e.children[1].is_list) {
            auto nested = bound;
            for (const auto& variable : e.children[1].children)
                if (variable.is_list && !variable.children.empty())
                    nested.insert(std::string(bool_elaboration::symbol_view(
                        variable.children[0], variable.children[0].span)));
            add_inline_definitions(e.children[2], nested, pending, staged);
            return;
        }
        for (const auto& child : e.children)
            add_inline_definitions(child, bound, pending, staged);
    }
    static std::set<std::string> inline_definition_names(const std::vector<NamedTerm>& entries) {
        std::set<std::string> pending;
        for (const auto& entry : entries) {
            if (!pending.insert(entry.name).second)
                throw Error(entry.term.span, "duplicate :named label: " + entry.name,
                            ErrorCategory::semantic);
        }
        return pending;
    }
    void discard_inline_definitions(const std::set<std::string>& staged, std::size_t prior_names) {
        for (const auto& name : staged) {
            environment_.erase(name);
            bv_definitions_.erase(name);
            profile_definitions_.erase(name);
        }
        frames_.back().names.resize(prior_names);
    }
    template <class Action>
    void with_inline_definitions(const SExpr& source, const std::vector<NamedTerm>& entries,
                                 const std::set<std::string>& bound, Action action) {
        if (entries.empty()) {
            action();
            return;
        }
        // Stage signature additions and roll them back if any label, or the
        // surrounding command, fails. Existing declarations are never replaced.
        const auto pending = inline_definition_names(entries);
        std::set<std::string> staged;
        const auto prior_names = frames_.back().names.size();
        auto& labels = (options_.global_declarations
                        ? frames_.front() : frames_.back()).named_definitions;
        const auto prior_labels = labels.size();
        try {
            add_inline_definitions(source, bound, pending, staged);
            for (const auto& entry : entries) labels.push_back(entry.name);
            action();
        } catch (...) {
            discard_inline_definitions(staged, prior_names);
            labels.resize(prior_labels);
            throw;
        }
    }
    Reply assignment(Span span) const {
        require_model(span, "get-assignment", options_.produce_assignments);
        AssignmentResponse payload;
        std::string text = "(";
        const auto record = [&](const std::string& name) {
            bool value = false;
            if (lia_logic_) {
                const auto v = profile_term(profile_definitions_.at(name).body, last_.integers).scalar;
                if (v.width != 0) return;
                value = v.value != 0;
            } else if (bv_logic_) {
                const auto& definition = bv_definitions_.at(name);
                if (definition.result != 0) return;
                value = bv_value(definition.body, bv_environment_, last_.bv_assignment_model) != 0;
            } else if (!BoolSolver::evaluate(*environment_.at(name).body,
                                             last_.assignment_model, value)) {
                throw Error(span, "cannot evaluate named term in the current model",
                            ErrorCategory::semantic);
            }
            if (!payload.bindings.empty()) text += ' ';
            text += "(" + symbol_spelling(name) + " " + print_bool(value) + ")";
            payload.bindings.emplace_back(name, value);
        };
        for (const auto& frame : frames_)
            for (const auto& name : frame.named_definitions) record(name);
        text += ")";
        return Response{std::move(text), ResponseKind::assignment, std::move(payload)};
    }
    Reply unsat_core(Span span) const {
        if (!options_.produce_unsat_cores || !last_.current
            || last_.status() != CheckResult::unsat)
            throw Error(span, "get-unsat-core requires :produce-unsat-cores and a current unsat result",
                        ErrorCategory::semantic);
        if (!last_.proof_assumptions.empty())
            throw Error(span, "get-unsat-core requires a check with no assumptions", ErrorCategory::semantic);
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
            if (unsat_with(trial, {})) candidates.erase(candidates.begin() + k);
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
        if (!last_.proof_assumptions.empty())
            throw Error(span, "get-proof requires a check with no assumptions", ErrorCategory::semantic);
        if (last_.proof) return last_.proof;
        return build_proof(span, last_.proof_component);
    }
    Reply build_proof(Span span, ProofComponent component,
                      std::optional<UnknownDiagnostic>* unknown = nullptr) const {
        if (component == ProofComponent::none)
            throw Error(span, "no conflicting component is available for proof replay", ErrorCategory::unsupported);
        const auto assertions = assertion_terms();
        const auto parts = lia_logic_ ? profile_parts(assertions) : ProfileParts{};
        if (component == ProofComponent::arithmetic) {
            const auto problem = profile_arithmetic(parts.arithmetic);
            if (problem.contradictory_bounds)
                throw Error(span, "contradictory bound derivation proof is unavailable", ErrorCategory::unsupported);
            const auto& p = problem.box;
            const auto solved = solve_lia(p, limits_.max_work);
            if (!problem.complete || problem.guessed_bounds || solved.status != CheckResult::unsat ||
                !check_lia_certificate(p, solved.certificate, limits_.max_work))
                throw Error(span, "no independently checkable QF_LIA refutation is available", ErrorCategory::unsupported);
            std::string text = "(proof (lia-enumeration (bounds";
            for (const auto& bound : p.bounds)
                text += " (" + int_literal(bound.lower) + " " + int_literal(bound.upper) + ")";
            text += ") (constraints";
            for (const auto& c : p.constraints) {
                const char* relation = "eq";
                switch (c.relation) {
                case LiaRelation::le: relation = "le"; break;
                case LiaRelation::ge: relation = "ge"; break;
                case LiaRelation::ne: relation = "ne"; break;
                case LiaRelation::eq: break;
                }
                text += " (" + std::string(relation) + " (";
                for (std::size_t i = 0; i < c.coefficients.size(); ++i) {
                    if (i) text += ' ';
                    text += int_literal(c.coefficients[i]);
                }
                text += ") " + int_literal(c.constant) + ")";
            }
            text += ") (violated";
            for (auto index : solved.certificate.violated) text += " " + std::to_string(index);
            text += ")))";
            return Response{text, ResponseKind::proof, ProofResponse{text, true}};
        }
        auto certified = component == ProofComponent::bitvector
            ? bv_solver::check_certified(lia_logic_ ? parts.bv_inputs : bv_environment_,
                                         lia_logic_ ? parts.bitvectors : assertions,
                                         max_variables_, limits_.max_work, limits_.max_work,
                                         bv_solver::wide_default_limits.max_width, limits_)
            : BoolSolver(max_variables_, limits_)
                  .check_certified_ex(boolean_variables(), assertions, limits_.max_work);
        if (certified.result.status != CheckResult::unsat || !certified.certificate ||
            !check_unsat_certificate(certified.variables, certified.clauses,
                                     *certified.certificate, limits_.max_work)) {
            if (unknown) {
                if (certified.result.status == CheckResult::sat)
                    unknown->emplace(UnknownCategory::validation_failed, UnknownBudget::none,
                                     std::nullopt, "proof replay found SAT");
                else
                    // This API does not separate proof generation work from
                    // re-encoding/search/checker limits during proof replay.
                    unknown->emplace(UnknownCategory::resource_limit, UnknownBudget::proof_work,
                                     std::nullopt, "no checked refutation within proof replay limits");
            }
            throw Error(span, "no independently checkable UNSAT proof is available",
                        ErrorCategory::unsupported);
        }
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
        ProofResponse payload{text, true, CnfRefutation{certified.variables, std::move(certified.clauses),
                                                       std::move(*certified.certificate)}};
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
            case Kind::reset: case Kind::reset_assertions: case Kind::exit:
                break;
            default:
                throw Error(span, "set-logic is required before context commands",
                            ErrorCategory::semantic);
            }
        }
        if (syntax_mode_ == SyntaxMode::smtlib26 && lia_logic_ && !bv_logic_) {
            ints::validate_qf_lia_products(command, [&](const std::string& name) {
                const auto decl = profile_constants_.find(name);
                return decl != profile_constants_.end() && decl->second == -1;
            });
        }
        const bool definition_command = command.kind == Kind::define_fun || command.kind == Kind::define_fun_rec
            || command.kind == Kind::define_funs_rec;
        for (const auto& term : command.arena.terms) {
            // User declarations introduce simple identifiers only. Distinguish an
            // undeclared indexed symbol from a requested, unsupported command.
            if (syntax_mode_ == SyntaxMode::smtlib26 && !definition_command) {
                const auto* id = std::get_if<QualifiedIdentifierSyntax>(&term.value);
                if (const auto* app = std::get_if<ApplicationSyntax>(&term.value)) id = &app->function;
                if (id && !id->identifier.indices.empty()) {
                    const auto name = id->identifier.symbol.name();
                    const bool bv_literal = name.size() > 2 && name.compare(0, 2, "bv") == 0
                        && name.find_first_not_of("0123456789", 2) == std::string::npos;
                    if (!(bv_logic_ && (bv_literal || bv_solver::detail::lookup_indexed(name)))
                        && !(lia_logic_ && name == "divisible"))
                        throw Error(term.span, "undeclared indexed identifier: " + name, ErrorCategory::semantic);
                    if (bv_logic_ && bv_literal) {
                        const auto& indices = id->identifier.indices;
                        if (indices.size() != 1 || !std::holds_alternative<NumeralSyntax>(indices.front())
                            || (name.size() > 3 && name[2] == '0'))
                            throw Error(term.span, "expected a bit-vector numeral and one width", ErrorCategory::semantic);
                        const auto width = number(std::get<NumeralSyntax>(indices.front()));
                        if (width <= bv_solver::wide_default_limits.max_width
                            && (name.size() - 2 > width / 4)) {
                            Integer value;
                            for (auto digit = name.begin() + 2; digit != name.end(); ++digit) {
                                value = value * Integer(10) + Integer(*digit - '0');
                                if (value.bit_length() > width)
                                    throw Error(term.span, "bit-vector numeral does not fit its width", ErrorCategory::semantic);
                            }
                        }
                    }
                }
            }
            if (const auto* constant = std::get_if<ConstantSyntax>(&term.value)) {
                if (syntax_mode_ == SyntaxMode::smtlib26 && logic_
                    && !(lia_logic_ && constant->kind == TokenKind::numeral)
                    && !(bv_logic_ && (constant->kind == TokenKind::binary || constant->kind == TokenKind::hexadecimal)))
                    throw Error(term.span, "literal is not in the selected logic", ErrorCategory::semantic);
            } else if (const auto* application = std::get_if<ApplicationSyntax>(&term.value)) {
                if (syntax_mode_ == SyntaxMode::smtlib26 && application->arguments.size() < 2
                    && application->function.identifier.indices.empty()
                    && bool_elaboration::nullary_identity(application->function.identifier.symbol.name()))
                    throw Error(term.span, "Core connective requires at least two arguments",
                                ErrorCategory::semantic);
            } else if (const auto* id = std::get_if<QualifiedIdentifierSyntax>(&term.value)) {
                if (syntax_mode_ == SyntaxMode::smtlib26 && id->identifier.indices.empty()
                    && bool_elaboration::nullary_identity(id->identifier.symbol.name()))
                    throw Error(term.span, "Core connective requires operands", ErrorCategory::semantic);
            } else if (const auto* let = std::get_if<LetSyntax>(&term.value)) {
                for (const auto& binding : let->bindings)
                    require_user_name(binding.symbol.name(), binding.symbol.span);
            } else if (const auto* quantifier = std::get_if<QuantifierSyntax>(&term.value)) {
                if (syntax_mode_ == SyntaxMode::smtlib26 && logic_ && logic_->name != "ALL")
                    throw Error(term.span, "quantifier in a quantifier-free logic", ErrorCategory::semantic);
                for (const auto& binder : quantifier->variables)
                    require_user_name(binder.symbol.name(), binder.symbol.span);
            } else if (const auto* match = std::get_if<MatchSyntax>(&term.value)) {
                if (syntax_mode_ == SyntaxMode::smtlib26)
                    throw Error(term.span, "match requires a datatype sort in the current signature",
                                ErrorCategory::semantic);
                for (const auto& branch : match->cases)
                    for (const auto& binder : branch.pattern.variables)
                        require_user_name(binder.name(), binder.span);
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
            lia_logic_ = name == "QF_LIA" || name == "ALL";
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
                const auto& channel = output_channel(key.spelling);
                const std::string text = channel.file ? channel.spelling : channel_default(key.spelling);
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
            if (syntax_mode_ == SyntaxMode::smtlib26) fresh_sort_name(std::get<SortDeclarationSyntax>(value).symbol);
            if ((bv_logic_ || lia_logic_) && logic_->name != "ALL")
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
            const auto& def = std::get<SortDefinitionSyntax>(value);
            SortDefinition stored;
            if (def.parameters.size() > max_sort_parameters)
                throw Error(span, "sort parameter limit exceeded", ErrorCategory::resource_limit);
            SortSubstitution params;
            for (const auto& parameter : def.parameters) {
                auto name = parameter.name();
                require_user_name(name, parameter.span);
                const ResolvedSort formal{SortKind::parameter, params.size()};
                if (!params.emplace(name, formal).second)
                    throw Error(parameter.span, "invalid or duplicate sort parameter: " + name,
                                ErrorCategory::semantic);
            }
            stored.arity = params.size();
            stored.alias = resolve_sort(command.arena, def.sort, params);
            add_sort(def.symbol, std::move(stored));
            break;
        }
        case Kind::declare_datatype:
        case Kind::declare_datatypes:
            if (syntax_mode_ == SyntaxMode::smtlib26) validate_datatypes(command);
            throw Error(span, "datatype theory is unsupported", ErrorCategory::unsupported);
        case Kind::declare_const:
        case Kind::declare_fun: {
            const auto& decl = std::get<FunctionDeclarationSyntax>(value);
            fresh_function_name(decl.symbol);
            if (!decl.parameters.empty()) {
                for (auto sort : decl.parameters) resolve_sort(command.arena, sort, {}, 0, false);
                resolve_sort(command.arena, decl.result, {}, 0, false);
                throw Error(children[2].span, "only nullary uninterpreted functions are supported", ErrorCategory::unsupported);
            }
            if (lia_logic_) {
                const int w = profile_sort(resolve_sort(command.arena, decl.result), span);
                auto key = decl.symbol.name();
                if (profile_constants_.size() >= max_variables_)
                    throw Error(decl.symbol.span, "declaration limit exceeded", ErrorCategory::resource_limit);
                try {
                    profile_constants_.emplace(key, w);
                    if (w <= 0) int_environment_.insert(key);
                    if (w >= 0) bv_environment_.emplace(key, static_cast<unsigned>(w));
                    if (!options_.global_declarations) frames_.back().names.push_back(key);
                } catch (...) {
                    profile_constants_.erase(key);
                    int_environment_.erase(key);
                    bv_environment_.erase(key);
                    throw;
                }
                declarations_made_ = true;
                changed_context();
                break;
            }
            if (bv_logic_) {
                const auto w = bv_sort_width(command.arena, decl.result);
                auto key = decl.symbol.name();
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
            declare(decl.symbol.name(), {});
            break;
        }
        case Kind::define_fun:
        case Kind::define_fun_rec: {
            const auto& definition = std::get<FunctionDefinitionSyntax>(value);
            const bool recursive = command.kind == Kind::define_fun_rec;
            if (syntax_mode_ == SyntaxMode::smtlib26) {
                DefinitionValidator validator(*this, command.arena);
                if (recursive) validator.add_recursive(definition.signature);
                validator.body(definition.signature, definition.body, recursive);
                if (recursive && validator.has_labels())
                    throw Error(span, ":named annotations in recursive definitions are not executable",
                                ErrorCategory::unsupported);
            }
            if ((lia_logic_ && recursive) || (!lia_logic_ && logic_ && !logic_->boolean_definitions && !bv_logic_))
                throw Error(span, "define-fun unsupported in this logic's executable fragment",
                            ErrorCategory::unsupported);
            if (recursive) {
                if (bv_logic_)
                    throw Error(span, "recursive definitions are unsupported in QF_BV",
                                ErrorCategory::unsupported);
                reject_named_annotations(children[4], span);
            }
            std::vector<NamedTerm> entries;
            collect_named(children[4], entries);
            std::set<std::string> bound;
            for (const auto& parameter : definition.signature.parameters)
                bound.insert(parameter.symbol.name());
            with_inline_definitions(children[4], entries, bound, [&] {
                auto term = strip_all_annotations(children[4]);
                if (lia_logic_) {
                    const auto& sig = definition.signature;
                    auto name = sig.symbol.name();
                    fresh_profile_name(name, sig.symbol.span);
                    ProfileLocals locals;
                    ProfileDefinition stored;
                    for (const auto& param : sig.parameters) {
                        auto key = param.symbol.name();
                        require_user_name(key, param.symbol.span);
                        int w = profile_sort(resolve_sort(command.arena, param.sort), param.symbol.span);
                        ProfileTerm formal{token(TokenKind::atom, key, param.symbol.span), {w, 0}, w < 0, w > 0};
                        if (profile_builtin(key) || !locals.emplace(key, std::make_shared<ProfileTerm>(std::move(formal))).second)
                            throw Error(param.symbol.span, "reserved or duplicate parameter", ErrorCategory::semantic);
                        stored.parameters.emplace_back(key, w);
                    }
                    stored.result = profile_sort(resolve_sort(command.arena, sig.result), span);
                    if (profile_term(term, {}, locals).scalar.width != stored.result)
                        throw Error(span, "wrong definition result sort", ErrorCategory::semantic);
                    stored.body = term;
                    profile_definitions_.emplace(name, std::move(stored));
                    try { if (!options_.global_declarations) frames_.back().names.push_back(name); }
                    catch (...) { profile_definitions_.erase(name); throw; }
                    declarations_made_ = true;
                    changed_context();
                } else if (bv_logic_) define_bv(definition, command.arena, term);
                else define(definition, command.arena, std::move(term), recursive);
            });
            break;
        }
        case Kind::define_funs_rec: {
            if (syntax_mode_ == SyntaxMode::smtlib26) {
                DefinitionValidator validator(*this, command.arena);
                const auto& group = std::get<RecursiveDefinitionsSyntax>(value);
                for (const auto& sig : group.signatures) validator.add_recursive(sig);
                for (std::size_t i = 0; i < group.signatures.size(); ++i)
                    validator.body(group.signatures[i], group.bodies[i], true);
            }
            throw Error(span, "mutually recursive definitions are unsupported", ErrorCategory::unsupported);
        }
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
            with_inline_definitions(original, named, {}, [&] {
                const auto body = strip_all_annotations(original);
                SExpr term;
                if (lia_logic_) {
                    auto typed = profile_term(body);
                    if (typed.scalar.width != 0) throw Error(span, "assert requires Bool", ErrorCategory::semantic);
                    term = std::move(typed.term);
                } else if (bv_logic_) {
                    term = inline_bv(body);
                    if (bv_width(term, bv_environment_) != 0)
                        throw Error(body.span, "assert requires a Boolean term",
                                    ErrorCategory::semantic);
                } else term = normalize(body);
                auto& assertions = frames_.back().assertions;
                assertions.push_back({std::move(children[1]), std::move(term), std::move(names)});
                try {
                    if (named.empty() && solver_) solver_->assert_formula(assertions.back().term);
                } catch (...) {
                    assertions.pop_back();
                    throw;
                }
            });
            if (!named.empty()) {
                declarations_made_ = true;
                solver_.reset();
            }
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
            if (command.kind == Kind::reset) {
                regular_channel_ = {};
                diagnostic_channel_ = {};
            }
            break;
        case Kind::check_sat: return check();
        case Kind::check_sat_assuming: {
            if (syntax_mode_ == SyntaxMode::smtlib26) {
                for (const auto& literal : children[1].children) {
                    // Strict syntax admits a symbol or (not symbol), but the
                    // theory constants true/false are not user declarations.
                    const auto& symbol = literal.is_list ? literal.children[1] : literal;
                    if (named(symbol, "true") || named(symbol, "false"))
                        throw Error(symbol.span, "assumption must name a user Boolean constant",
                                    ErrorCategory::semantic);
                }
            }
            const auto& terms = children[1];
            std::vector<NamedTerm> entries;
            collect_named(terms, entries);
            with_inline_definitions(terms, entries, {},
                                    [&] { reply = check(terms.children); });
            return reply;
        }
        case Kind::get_model: return model(span);
        case Kind::get_value: {
            require_model(span, "get-value", options_.produce_models);
            const auto& terms = children[1];
            std::vector<NamedTerm> entries;
            collect_named(terms, entries);
            with_inline_definitions(terms, entries, {},
                                    [&] { reply = values(terms); });
            return reply;
        }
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
    std::map<std::string, int> profile_constants_;
    std::map<std::string, ProfileDefinition> profile_definitions_;
    bv_solver::Environment bv_environment_;
    ints::Environment int_environment_;
    bool bv_logic_ = false;
    bool lia_logic_ = false;
    std::size_t max_variables_;
    SatLimits limits_;
    LogicMode logic_mode_;
    SyntaxMode syntax_mode_;
    const LogicCapabilities* logic_ = nullptr;
    std::optional<IncrementalBoolSolver> solver_;
    Options options_;
    bool file_output_channels_ = false;
    OutputChannel regular_channel_, diagnostic_channel_;
    std::map<std::string, std::string> numeric_options_;
    std::optional<std::string> status_;
    std::optional<std::string> uncertified_recursive_;
    LastCheck last_;
    bool declarations_made_ = false;   // gates :global-declarations
    bool start_mode_ = true;           // gates mode:start options
    Phase phase_ = Phase::configuring;
};
}
