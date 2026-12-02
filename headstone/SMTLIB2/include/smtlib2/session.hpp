#pragma once
#include "ast.hpp"
#include "bv_solver.hpp"
#include "elaboration.hpp"
#include "incremental_sat.hpp"
#include "ints.hpp"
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
struct WideBVBinding { unsigned width; Integer value; };
struct WideBVModelResponse { std::map<std::string, WideBVBinding> bindings; };
struct WideBVValuesResponse { std::vector<std::pair<SExpr, WideBVBinding>> bindings; };
struct IntModelResponse { std::map<std::string, Integer> bindings; };
struct IntValuesResponse { std::vector<std::pair<SExpr, Integer>> bindings; };
using ResponsePayload = std::variant<std::monostate, CheckResult, ModelResponse, ValuesResponse,
                                     AssertionsResponse, UnsatAssumptionsResponse, OptionResponse,
                                     InfoResponse, EchoResponse, BVModelResponse, BVValuesResponse,
                                     AssignmentResponse, UnsatCoreResponse, ProofResponse,
                                     IntModelResponse, IntValuesResponse, WideBVModelResponse, WideBVValuesResponse>;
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
/// parameters are expanded into simultaneous lets in the BV tape model; QF_LIA
/// definitions and QF_BV recursion remain unsupported. `:named` annotations are
/// expanded as scoped nullary definitions in Boolean and QF_BV assertions,
/// nonrecursive definitions, and term queries. QF_LIA tracks assertion labels only.
/// The terms must be closed and their names fresh in the current signature.
/// Annotations are peeled for execution but kept in
/// `get-assertions`; their labels drive `get-assignment` and
/// `get-unsat-core`. `get-proof` emits a solver-specific CNF refutation only
/// when an independently checked certificate exists, including for QF_BV.
/// The checker verifies the emitted CNF, not its translation from source terms;
/// strict proof-producing checks cache a checked proof or report unknown.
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
/// datatypes are unsupported. By default channel options accept only `"stdout"`
/// and `"stderr"` respectively. `enable_file_output_channels` allows scripts to
/// select files opened in append mode; drivers use the supplied fallback
/// streams when no file is selected. Reset restores the default channels.
/// Direct execution returns responses and throws errors. General theories and full logic coverage are
/// unsupported. QF_LIA accepts conjunctions of affine comparisons over Int
/// constants with finite bounds inferred from single-variable comparisons. It
/// invokes a per-check BooleanTheoryPlugin on the conjunction. Unbounded
/// coordinates can contribute to a validated SAT witness; exhaustion of a
/// guessed box gives unknown unless inferred bounds contradict each other.
/// Other Boolean combinations are validated but incomplete and unsupported
/// arithmetic operators are rejected. SAT witnesses and finite-box UNSAT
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
/// own stricter error policy. `get-unsat-assumptions` echoes a sufficient subset
/// of the last unsat check's assumptions, including the empty list for
/// `check-sat`. Proof and core queries require an empty assumption list.
class Session {
public:
    explicit Session(std::size_t max_variables = BoolSolver::default_max_variables,
                     SatLimits limits = {}, LogicMode logic_mode = LogicMode::compatibility,
                     SyntaxMode syntax_mode = SyntaxMode::compatible)
        : max_variables_(max_variables), limits_(limits), logic_mode_(logic_mode),
          syntax_mode_(syntax_mode) {}
    explicit Session(LogicMode logic_mode)
        : Session(BoolSolver::default_max_variables, {}, logic_mode) {}
    explicit Session(SyntaxMode syntax_mode)
        : Session(BoolSolver::default_max_variables, {},
                  syntax_mode == SyntaxMode::smtlib26 ? LogicMode::require_explicit : LogicMode::compatibility,
                  syntax_mode) {}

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
            auto response = run(make_command(std::move(command), syntax_mode_));
            if (response) responses.push_back(std::move(*response));
        }
        return responses;
    }
    // Boolean solver result; QF_BV has a separate, non-projecting model API.
    const SolveResult& last_result() const noexcept { return last_.result; }
    const std::optional<bv_solver::Result>& last_bv_result() const noexcept { return last_.bv; }
    const std::optional<bv_solver::WideResult>& last_wide_bv_result() const noexcept { return last_.wide_bv; }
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
    };
    struct Frame {
        std::vector<std::string> names;
        std::vector<std::string> sort_names;
        std::vector<std::string> named_definitions;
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
    };
    struct BVDefinition {
        std::vector<std::pair<std::string, unsigned>> parameters; // canonical name, width (0 = Bool)
        unsigned result = 0;
        SExpr body; // prior definitions already expanded
    };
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
        std::size_t index = 0; // bit width or formal parameter position
    };
    struct SortDefinition {
        ResolvedSort result;
        std::size_t arity = 0;
    };
    static constexpr std::size_t max_sort_parameters = 128;
    using SortSubstitution = std::map<std::string, ResolvedSort>;

    ResolvedSort resolve_sort(const SyntaxArena& arena, SortSyntaxId id,
                              const SortSubstitution& params = {}, std::size_t depth = 0) const {
        const auto& sort = arena[id];
        if (depth >= 128)
            throw Error(sort.span, "sort expansion limit exceeded", ErrorCategory::resource_limit);
        const auto name = sort.identifier.symbol.name();
        const auto& indices = sort.identifier.indices;
        if (!indices.empty()) {
            if (!bv_logic_ || name != "BitVec" || !sort.arguments.empty() || indices.size() != 1
                || !std::holds_alternative<NumeralSyntax>(indices[0]))
                throw Error(sort.span, "indexed sort unsupported here", ErrorCategory::unsupported);
            const auto width = number(std::get<NumeralSyntax>(indices[0]));
            if (!width) throw Error(sort.span, "bit-vector width must be positive", ErrorCategory::semantic);
            if (width > bv_solver::wide_default_limits.max_width)
                throw Error(sort.span, "bit-vector width exceeds Session limit", ErrorCategory::unsupported);
            return {SortKind::bitvector, width};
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
        const auto body = found->second.result;
        auto result = body;
        for (std::size_t i = 0; i < sort.arguments.size(); ++i) {
            const auto arg = resolve_sort(arena, sort.arguments[i], params, depth + 1);
            if (body.kind == SortKind::parameter && body.index == i) result = arg;
        }
        return result;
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
        if (sort.kind == SortKind::bitvector) return static_cast<unsigned>(sort.index);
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
    SExpr normalize(const SExpr& term, const std::vector<std::string>& params = {}) const {
        try {
            return normalize_bool(term, environment_, params);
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
        }
        for (const auto& key : frame.sort_names) sorts_.erase(key);
        if (lia_logic_)
            for (const auto& name : frame.named_definitions) named_names_.erase(name);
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
    BVCheck solve_bv(const std::vector<SExpr>& terms) const {
        const bool wide_declaration = std::any_of(bv_environment_.begin(), bv_environment_.end(),
            [](const auto& entry) { return entry.second > 64; });
        if (!wide_declaration) {
            try { return bv_solver::check(bv_environment_, terms, max_variables_, limits_.max_work); }
            catch (const Error& e) {
                // A ground literal or intermediate result can require the wide tape
                // even when every declared input fits in a machine word.
                if (e.category() != ErrorCategory::unsupported) throw;
            }
        }
        return bv_solver::check_arbitrary(bv_environment_, terms,
            {bv_solver::wide_default_limits.max_width, max_variables_, limits_.max_work});
    }
    Reply check(std::vector<SExpr> literals = {}) {
        Reply checked_proof;
        const auto with_required_proof = [&](CheckResult result) {
            if (syntax_mode_ != SyntaxMode::smtlib26 || !options_.produce_proofs
                || !literals.empty() || result != CheckResult::unsat) return result;
            try { checked_proof = build_proof({}); }
            catch (const Error& e) {
                if (e.category() != ErrorCategory::unsupported && e.category() != ErrorCategory::resource_limit) throw;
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
            status = with_required_proof(status);
            auto response = check_reply(status);
            std::map<std::string, Integer> model;
            if (options_.produce_models && status != CheckResult::unsat)
                for (std::size_t i = 0; i < plugin.problem().names.size(); ++i)
                    model.emplace(plugin.problem().names[i],
                                  status == CheckResult::sat ? plugin.result().model[i] : Integer(0));
            executable = literals;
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
            auto solved = solve_bv(terms);
            const auto status = std::visit([&](auto& r) {
                const auto outcome = with_required_proof(r.status);
                if (outcome != r.status) r.reason = "proof limit";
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
            auto response = check_reply(CheckResult::unknown);
            last_.result = {CheckResult::unknown, {}};
            last_.assignment_model.clear();
            record_check(CheckResult::unknown, {});
            return response;
        }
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
            return std::visit([](const auto& r) { return r.status == CheckResult::unsat; }, solve_bv(terms));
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
        require_model(span, "get-model", options_.produce_models);
        if (lia_logic_) {
            IntModelResponse payload{last_.integers};
            std::string text = "(";
            for (const auto& entry : payload.bindings)
                text += "\n  (define-fun " + symbol_spelling(entry.first) + " () Int " + int_literal(entry.second) + ")";
            return Response{text + "\n)", ResponseKind::model, std::move(payload)};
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
            for (const auto& frame : frames_) assertions += frame.assertions.size();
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
            if (last_.wide_bv) value = "\"" + last_.wide_bv->reason + "\"";
            else value = last_.bv ? "\"" + last_.bv->reason + "\"" : "incomplete";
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
            require_user_name(key, param.symbol.span);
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
            validation[name] = BoolDefinition{params, source, true};
            std::optional<std::string> uncertified;
            try {
                (void)normalize_bool(source, validation, params);
            } catch (const UnsupportedBool& e) {
                if (e.category() != ErrorCategory::resource_limit)
                    throw Error(e.span(), e.what(), e.category());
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
        return name == "Bool" || name == "BitVec" || (lia_logic_ && name == "Int");
    }
    void add_sort(const SymbolSyntax& symbol, SortDefinition definition) {
        const auto key = symbol.name();
        require_user_name(key, symbol.span);
        if (reserved_sort(key) || sorts_.count(key))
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
            named_names_.clear();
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
            if (lia_logic_) named_names_.clear();
            Frame first = std::move(frames_.front());
            first.assertions.clear();
            if (lia_logic_) first.named_definitions.clear();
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
        if (lia_logic_ ? (ints::builtin(entry.name) || named_names_.count(entry.name)
                          || int_environment_.count(entry.name))
                       : bv_logic_ ? (bv_solver::builtin(entry.name) || bv_definitions_.count(entry.name)
                                      || bv_environment_.count(entry.name))
                                   : (is_bool_builtin(entry.name) || environment_.count(entry.name)))
            throw Error(use, ":named label is not fresh: " + entry.name, ErrorCategory::semantic);
        staged.insert(entry.name);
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
                auto body = normalize_bool(plain, env);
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
        if (!lia_logic_ && !options_.global_declarations) frames_.back().names.push_back(entry.name);
    }
    void add_inline_definitions(const SExpr& e, const std::set<std::string>& bound,
                                const std::set<std::string>& pending, std::set<std::string>& staged) {
        if (!e.is_list) {
            if (e.kind == TokenKind::atom || e.kind == TokenKind::quoted_symbol) {
                const auto name = bool_symbol(e);
                if (!lia_logic_ && pending.count(name) && !bound.count(name) && !staged.count(name))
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
    template <class Action>
    void with_inline_definitions(const SExpr& source, const std::vector<NamedTerm>& entries,
                                 const std::set<std::string>& bound, Action action) {
        if (entries.empty()) {
            action();
            return;
        }
        // Stage signature additions and roll them back if any label, or the
        // surrounding command, fails. Existing declarations are never replaced.
        std::set<std::string> pending;
        std::set<std::string> staged;
        for (const auto& entry : entries) {
            if (!pending.insert(entry.name).second)
                throw Error(entry.term.span, "duplicate :named label: " + entry.name,
                            ErrorCategory::semantic);
        }
        const auto prior_names = frames_.back().names.size();
        auto& labels = (options_.global_declarations && !lia_logic_
                        ? frames_.front() : frames_.back()).named_definitions;
        const auto prior_labels = labels.size();
        try {
            add_inline_definitions(source, bound, pending, staged);
            for (const auto& entry : entries) labels.push_back(entry.name);
            action();
        } catch (...) {
            for (const auto& name : staged) {
                environment_.erase(name);
                bv_definitions_.erase(name);
            }
            frames_.back().names.resize(prior_names);
            labels.resize(prior_labels);
            throw;
        }
    }
    Reply assignment(Span span) const {
        require_model(span, "get-assignment", options_.produce_assignments);
        if (lia_logic_)
            throw Error(span, "QF_LIA assignment queries are unsupported", ErrorCategory::unsupported);
        AssignmentResponse payload;
        std::string text = "(";
        const auto record = [&](const std::string& name) {
            bool value = false;
            if (bv_logic_) {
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
        return build_proof(span);
    }
    Reply build_proof(Span span) const {
        if (lia_logic_) {
            auto terms = assertion_terms();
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
        const auto certified = bv_logic_
            ? bv_solver::check_certified(bv_environment_, assertions,
                                         max_variables_, limits_.max_work, limits_.max_work,
                                         bv_solver::wide_default_limits.max_width)
            : BoolSolver(max_variables_, limits_)
                  .check_certified_ex(variables, assertions, limits_.max_work);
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
            case Kind::reset: case Kind::reset_assertions: case Kind::exit:
                break;
            default:
                throw Error(span, "set-logic is required before context commands",
                            ErrorCategory::semantic);
            }
        }
        for (const auto& term : command.arena.terms) {
            if (const auto* constant = std::get_if<ConstantSyntax>(&term.value)) {
                if (syntax_mode_ == SyntaxMode::smtlib26 && logic_ && logic_->name != "ALL"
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
            const auto& def = std::get<SortDefinitionSyntax>(value);
            SortDefinition stored;
            if (def.parameters.size() > max_sort_parameters)
                throw Error(span, "sort parameter limit exceeded", ErrorCategory::resource_limit);
            SortSubstitution params;
            for (const auto& parameter : def.parameters) {
                auto name = parameter.name();
                require_user_name(name, parameter.span);
                const ResolvedSort formal{SortKind::parameter, params.size()};
                if (reserved_sort(name) || !params.emplace(name, formal).second)
                    throw Error(parameter.span, "invalid or duplicate sort parameter: " + name,
                                ErrorCategory::semantic);
            }
            stored.arity = params.size();
            stored.result = resolve_sort(command.arena, def.sort, params);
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
                if (resolve_sort(command.arena, decl.result).kind != SortKind::integer)
                    throw Error(sort.span, "QF_LIA supports Int declarations only", ErrorCategory::unsupported);
                auto key = decl.symbol.name();
                require_user_name(key, decl.symbol.span);
                if (int_environment_.size() >= max_variables_)
                    throw Error(decl.symbol.span, "integer declaration limit exceeded", ErrorCategory::resource_limit);
                if (ints::builtin(key) || named_names_.count(key) || int_environment_.count(key))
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
                const auto w = bv_sort_width(command.arena, decl.result);
                auto key = decl.symbol.name();
                require_user_name(key, decl.symbol.span);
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
        case Kind::define_fun_rec: {
            const auto& definition = std::get<FunctionDefinitionSyntax>(value);
            const bool recursive = command.kind == Kind::define_fun_rec;
            if (lia_logic_ || (logic_ && !logic_->boolean_definitions && !bv_logic_))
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
                const auto term = strip_all_annotations(children[4]);
                if (bv_logic_) define_bv(definition, command.arena, term);
                else define(definition, command.arena, term, recursive);
            });
            break;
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
                    const auto parsed = ints::translate(int_environment_, {body});
                    if (parsed.budget_exhausted)
                        throw Error(body.span, "QF_LIA translation budget exhausted", ErrorCategory::resource_limit);
                    term = body;
                } else if (bv_logic_) {
                    term = inline_bv(body);
                    if (bv_width(term, bv_environment_) != 0)
                        throw Error(body.span, "assert requires a Boolean term",
                                    ErrorCategory::semantic);
                } else term = normalize(body);
                auto& assertions = frames_.back().assertions;
                assertions.push_back({std::move(children[1]), std::move(term), std::move(names)});
                try {
                    if (lia_logic_) {
                        auto labels = named_names_;
                        for (const auto& entry : named) labels.insert(entry.name);
                        named_names_.swap(labels);
                    } else if (named.empty() && solver_) solver_->assert_formula(assertions.back().term);
                } catch (...) {
                    assertions.pop_back();
                    throw;
                }
            });
            if (!named.empty() && !lia_logic_) {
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
            if (lia_logic_ && !entries.empty()) reject_named_annotations(terms, span);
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
            if (lia_logic_ && !entries.empty()) reject_named_annotations(terms, span);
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
    std::set<std::string> named_names_;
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
