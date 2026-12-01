#pragma once
#include "sexpr.hpp"
#include <cstddef>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace smtlib2 {
/// @implstring This independent, per-instance type arena represents nominal
/// sorts, function declarations and immutable, typed application IDs. Sort
/// constructors have explicit arity; declarations have exact signatures.
/// Quoted and unquoted symbol spellings share an identity. Inner scopes may
/// shadow declarations and sort constructors. IDs referring to popped scopes
/// (including their dependants) are rejected, even after redeclaration or reset.
/// Handles from different arenas never compare equal or validate. It remains an
/// additive building block, not an SMT-LIB term elaborator or theory solver.
///
/// Implemented here (all per-instance; no global mutable state):
///  - Hash-consing of applications. `apply` interns each application by the
///    identity of its resolved symbol plus the identities of its arguments;
///    structurally identical applications return the same TermId. The table is
///    per-instance, is mutated only from a const `apply`, and grows
///    monotonically until `reset` (stale entries are rejected by content-based
///    validity checks, never silently revived). No pointer-address reuse is
///    relied upon: keys use monotonic integral IDs.
///  - Overloaded Core operators via `resolve` / `apply_core`: `=`, `distinct`,
///    `ite`, `and`, `or`, `xor`, `=>`, `not`, `+`, `*`, `-`, `<`, `<=`, `>`,
///    `>=`. Signatures are sort-dependent: the boolean connectives require Bool
///    operands (and yield Bool); `=`/`distinct` require a common operand sort
///    and yield Bool; `ite` requires a Bool condition plus equal-sort branches
///    and yields that branch sort; `+`/`*`/`-`/relational operators require a
///    common numeric sort (a nullary sort declared as `Int` or `Real`) and
///    yield that sort for `+`/`*`/`-`, Bool for the relational forms.
///  - Indexed sorts/operators. `indexed_sort("BitVec", {n})` (n >= 1) yields
///    the `(_ BitVec n)` sort, interned per width. `apply_core("extract",
///    {operand}, {i, j})` implements `(_ extract i j)` on a BitVec operand of
///    width m with j <= i < m, yielding `(_ BitVec (i - j + 1))`. Non-indexed
///    operators reject indices; bad arity, bad sorts, unknown operator names,
///    malformed indices and out-of-range extracts throw. `resolve` interns
///    resolved operator symbols keyed by (name, argument-sort identities,
///    indices) so repeated resolution yields one Symbol, which is what makes
///    overloaded applications hash-cons correctly.
///  - Binder/quantifier-aware scoped handles. `push_binder` / `bind` /
///    `pop_binder` open a `forall` / `exists` / `let` scope whose bound
///    variables are nullary scoped symbols. Their handles, and any terms built
///    from them, become stale once the binder frame or any enclosing frame is
///    popped, after `reset`, or after redeclaration (stale handles are never
///    revived). `bind` requires the innermost frame to be a binder frame.
///
/// NOT implemented (no conformance claim): this is a typed-ID building block,
/// not a term elaborator, parser, logic selector, theory solver or quantifier
/// engine. It does NOT build quantified/let *term bodies*, check solver-side
/// semantics, validate logic fragments, or define the SMT-LIB Core theory
/// beyond the signatures above. It does NOT implement other indexed operators
/// (`bv2nat`, `int2bv`, `(_ bvN w)`, `sign_extend`, `zero_extend`, `repeat`,
/// `rotate_*`) or other theories (Arrays, FP, Strings, datatypes, or Reals
/// beyond a nominal `Real` sort). Binders track scope/staleness only; they do
/// not interpret bodies. Resolved operators are kept separate from the lexical
/// `declare_symbol` / `lookup` table (they are reached through `resolve`). All
/// state (interning tables, counters) is per-instance; the header is C++17
/// header-only, ODR-safe, and deterministic.
class TypeEnvironment {
    struct Identity {};
    struct SortConstructor;
    struct SortNode;
    struct SymbolNode;
    struct TermNode;
    using Owner = std::shared_ptr<const Identity>;

public:
    /// Kind of a binder scope opened by `push_binder`.
    enum class BinderKind { forall_, exists_, let_ };

    class Sort {
        friend class TypeEnvironment;
        Sort(Owner owner, std::shared_ptr<const SortNode> node)
            : owner_(std::move(owner)), node_(std::move(node)) {}
        Owner owner_;
        std::shared_ptr<const SortNode> node_;
    public:
        Sort() = default;
        friend bool operator==(const Sort& a, const Sort& b) noexcept {
            return a.owner_ == b.owner_ && a.node_ == b.node_;
        }
        friend bool operator!=(const Sort& a, const Sort& b) noexcept { return !(a == b); }
    };
    class Symbol {
        friend class TypeEnvironment;
        Symbol(Owner owner, std::shared_ptr<const SymbolNode> node)
            : owner_(std::move(owner)), node_(std::move(node)) {}
        Owner owner_;
        std::shared_ptr<const SymbolNode> node_;
    public:
        Symbol() = default;
        friend bool operator==(const Symbol& a, const Symbol& b) noexcept {
            return a.owner_ == b.owner_ && a.node_ == b.node_;
        }
        friend bool operator!=(const Symbol& a, const Symbol& b) noexcept { return !(a == b); }
    };
    class TermId {
        friend class TypeEnvironment;
        TermId(Owner owner, std::shared_ptr<const TermNode> node)
            : owner_(std::move(owner)), node_(std::move(node)) {}
        Owner owner_;
        std::shared_ptr<const TermNode> node_;
    public:
        TermId() = default;
        friend bool operator==(const TermId& a, const TermId& b) noexcept {
            return a.owner_ == b.owner_ && a.node_ == b.node_;
        }
        friend bool operator!=(const TermId& a, const TermId& b) noexcept { return !(a == b); }
    };

private:
    struct SortConstructor { std::string name; std::size_t arity; };
    struct SortNode {
        std::shared_ptr<const SortConstructor> constructor;
        std::vector<Sort> arguments;
        std::vector<std::size_t> indices = {}; // numeric indices for indexed sorts
        std::size_t id = 0;                   // stable, monotonic per-instance ID
    };
    struct SymbolNode {
        std::string name;
        std::vector<Sort> domain;
        Sort range;
        std::size_t id = 0;
    };
    struct TermNode {
        Symbol symbol;
        std::vector<TermId> arguments;
        Sort sort;
        std::size_t id = 0;
    };
    struct Frame {
        std::map<std::string, std::shared_ptr<const SortConstructor>, std::less<>> sorts;
        std::map<std::string, Symbol, std::less<>> symbols;
        int binder = -1; // -1 => ordinary scope; otherwise a BinderKind value
    };
    // Structural key for a hash-consed application: resolved-symbol identity
    // plus the (already canonicalized) identities of its arguments.
    struct AppKey {
        std::size_t symbol_id;
        std::vector<std::size_t> arg_ids;
        bool operator<(const AppKey& o) const {
            if (symbol_id != o.symbol_id) return symbol_id < o.symbol_id;
            return arg_ids < o.arg_ids;
        }
    };
    // Structural key for a resolved (overloaded/indexed) operator symbol.
    struct ResolveKey {
        std::string op;
        std::vector<std::size_t> sort_ids;
        std::vector<std::size_t> indices;
        bool operator<(const ResolveKey& o) const {
            if (op != o.op) return op < o.op;
            if (sort_ids != o.sort_ids) return sort_ids < o.sort_ids;
            return indices < o.indices;
        }
    };

public:
    TypeEnvironment() { initialize(); }
    TypeEnvironment(const TypeEnvironment&) = delete;
    TypeEnvironment& operator=(const TypeEnvironment&) = delete;
    TypeEnvironment(TypeEnvironment&&) = delete;
    TypeEnvironment& operator=(TypeEnvironment&&) = delete;

    void push() { frames_.emplace_back(); }
    void pop() {
        if (frames_.size() == 1) throw std::logic_error("cannot pop the root type scope");
        frames_.pop_back();
        for (auto it = sorts_.begin(); it != sorts_.end();) {
            if (!valid_sort(Sort(owner_, *it))) it = sorts_.erase(it);
            else ++it;
        }
    }
    void reset() {
        TypeEnvironment fresh;
        owner_.swap(fresh.owner_);
        frames_.swap(fresh.frames_);
        sorts_.swap(fresh.sorts_);
        applications_.swap(fresh.applications_);
        resolved_.swap(fresh.resolved_);
        indexed_sorts_.swap(fresh.indexed_sorts_);
        std::swap(next_sort_id_, fresh.next_sort_id_);
        std::swap(next_symbol_id_, fresh.next_symbol_id_);
        std::swap(next_term_id_, fresh.next_term_id_);
    }

    void declare_sort(std::string_view spelling, std::size_t arity) {
        auto name = canonical(spelling);
        if (name == "Bool" || frames_.back().sorts.count(name))
            throw std::invalid_argument("duplicate or reserved sort: " + name);
        auto constructor = std::make_shared<const SortConstructor>(SortConstructor{name, arity});
        frames_.back().sorts.emplace(std::move(name), std::move(constructor));
    }
    Sort sort(std::string_view spelling, const std::vector<Sort>& arguments = {}) {
        const auto name = canonical(spelling);
        std::shared_ptr<const SortConstructor> constructor;
        for (auto frame = frames_.rbegin(); frame != frames_.rend(); ++frame) {
            const auto found = frame->sorts.find(name);
            if (found != frame->sorts.end()) { constructor = found->second; break; }
        }
        if (!constructor) throw std::invalid_argument("unknown sort: " + name);
        if (arguments.size() != constructor->arity) throw std::invalid_argument("wrong sort arity: " + name);
        for (const auto& argument : arguments) require_valid(argument);
        for (const auto& existing : sorts_)
            if (existing->constructor == constructor && existing->arguments == arguments)
                return Sort(owner_, existing);
        auto node = std::make_shared<const SortNode>(SortNode{std::move(constructor), arguments, {}, next_sort_id_++});
        sorts_.push_back(node);
        return Sort(owner_, std::move(node));
    }
    Symbol declare_symbol(std::string_view spelling, const std::vector<Sort>& domain, Sort range) {
        auto name = canonical(spelling);
        if (frames_.back().symbols.count(name)) throw std::invalid_argument("duplicate symbol: " + name);
        for (const auto& sort : domain) require_valid(sort);
        require_valid(range);
        auto node = std::make_shared<const SymbolNode>(SymbolNode{name, domain, std::move(range), next_symbol_id_++});
        Symbol result(owner_, std::move(node));
        frames_.back().symbols.emplace(std::move(name), result);
        return result;
    }
    Symbol lookup(std::string_view spelling) const {
        const auto name = canonical(spelling);
        for (auto frame = frames_.rbegin(); frame != frames_.rend(); ++frame) {
            const auto found = frame->symbols.find(name);
            if (found != frame->symbols.end()) return found->second;
        }
        throw std::invalid_argument("unknown symbol: " + name);
    }
    TermId apply(Symbol symbol, const std::vector<TermId>& arguments = {}) const {
        require_valid(symbol);
        if (symbol.node_->domain.size() != arguments.size()) throw std::invalid_argument("wrong function arity");
        for (std::size_t i = 0; i < arguments.size(); ++i) {
            require_valid(arguments[i]);
            if (arguments[i].node_->sort != symbol.node_->domain[i])
                throw std::invalid_argument("function argument sort mismatch");
        }
        AppKey key{symbol.node_->id, {}};
        key.arg_ids.reserve(arguments.size());
        for (const auto& argument : arguments) key.arg_ids.push_back(argument.node_->id);
        auto found = applications_.find(key);
        if (found != applications_.end()) return TermId(owner_, found->second);
        auto node = std::make_shared<const TermNode>(TermNode{symbol, arguments, symbol.node_->range, next_term_id_++});
        applications_.emplace(std::move(key), node);
        return TermId(owner_, std::move(node));
    }
    Sort type_of(TermId term) const { require_valid(term); return term.node_->sort; }
    bool valid(const Sort& sort) const { return valid_sort(sort); }
    bool valid(const Symbol& symbol) const { return valid_symbol(symbol); }
    bool valid(const TermId& term) const { return valid_term(term); }

    // ----- Overloaded / indexed operator resolution -----

    /// Produce (or reuse) the `(_ BitVec n)` sort for n >= 1, interned per width.
    Sort indexed_sort(std::string_view name, const std::vector<std::size_t>& indices) {
        const auto opname = canonical(name);
        if (opname != "BitVec")
            throw std::invalid_argument("unsupported indexed sort: " + opname);
        if (indices.size() != 1)
            throw std::invalid_argument("(_ BitVec n) requires exactly one index");
        const std::size_t width = indices[0];
        if (width == 0)
            throw std::invalid_argument("(_ BitVec n) requires n >= 1");
        const std::string key = "BitVec:" + std::to_string(width);
        const auto found = indexed_sorts_.find(key);
        if (found != indexed_sorts_.end()) return Sort(owner_, found->second);
        auto constructor = bitvec_constructor();
        auto node = std::make_shared<const SortNode>(SortNode{constructor, {}, indices, next_sort_id_++});
        indexed_sorts_.emplace(key, node);
        return Sort(owner_, std::move(node));
    }

    /// Resolve a (possibly overloaded or indexed) Core operator to a concrete
    /// Symbol whose domain is exactly `argument_sorts` and whose range is
    /// derived by the operator's sort-dependent rule. Identical resolutions are
    /// interned and return the same Symbol.
    Symbol resolve(std::string_view op, const std::vector<Sort>& argument_sorts,
                   const std::vector<std::size_t>& indices = {}) {
        const auto opname = canonical(op);
        for (const auto& s : argument_sorts) require_valid(s);
        ResolveKey key{opname, {}, indices};
        key.sort_ids.reserve(argument_sorts.size());
        for (const auto& s : argument_sorts) key.sort_ids.push_back(s.node_->id);
        const auto found = resolved_.find(key);
        if (found != resolved_.end()) return found->second;
        Sort range = compute_range(opname, argument_sorts, indices);
        std::string label = opname;
        for (const auto& s : argument_sorts) label += " " + sort_repr(s);
        for (const auto idx : indices) label += " " + std::to_string(idx);
        auto node = std::make_shared<const SymbolNode>(
            SymbolNode{std::move(label), argument_sorts, std::move(range), next_symbol_id_++});
        Symbol result(owner_, node);
        resolved_.emplace(std::move(key), result);
        return result;
    }

    /// Convenience: derive argument sorts from `arguments`, resolve the operator
    /// (with optional indices), and return the hash-consed application.
    TermId apply_core(std::string_view op, const std::vector<TermId>& arguments,
                      const std::vector<std::size_t>& indices = {}) {
        std::vector<Sort> sorts;
        sorts.reserve(arguments.size());
        for (const auto& argument : arguments) {
            require_valid(argument);
            sorts.push_back(argument.node_->sort);
        }
        Symbol symbol = resolve(op, sorts, indices);
        return apply(symbol, arguments);
    }

    // ----- Binder / quantifier-aware scoped handles -----

    /// Open a binder scope (a new frame tagged with `kind`).
    void push_binder(BinderKind kind) {
        push();
        frames_.back().binder = static_cast<int>(kind);
    }
    /// Declare a bound variable (a nullary scoped symbol) in the innermost
    /// binder frame. Its range sort must be valid.
    Symbol bind(std::string_view spelling, Sort range) {
        if (!has_binder()) throw std::invalid_argument("bind requires an innermost binder scope");
        require_valid(range);
        return declare_symbol(spelling, {}, std::move(range));
    }
    /// Close the innermost binder frame, making its handles stale.
    void pop_binder() {
        if (!has_binder()) throw std::logic_error("not currently in a binder scope");
        pop();
    }
    /// Number of currently open binder frames.
    std::size_t binder_depth() const {
        std::size_t count = 0;
        for (const auto& frame : frames_) if (frame.binder >= 0) ++count;
        return count;
    }
    /// Whether the innermost frame is a binder frame.
    bool has_binder() const { return !frames_.empty() && frames_.back().binder >= 0; }
    /// Kind of the innermost binder frame; throws if there is none.
    BinderKind binder_kind() const {
        if (!has_binder()) throw std::logic_error("no active binder scope");
        return static_cast<BinderKind>(frames_.back().binder);
    }

private:
    static std::string canonical(std::string_view spelling) {
        const auto tokens = lex(spelling);
        if (tokens.size() != 1 || tokens[0].text.size() != spelling.size() ||
            (tokens[0].kind != TokenKind::atom && tokens[0].kind != TokenKind::quoted_symbol))
            throw std::invalid_argument("expected one symbol spelling");
        const auto& text = tokens[0].text;
        return tokens[0].kind == TokenKind::quoted_symbol ? text.substr(1, text.size() - 2) : text;
    }
    static constexpr const char* bitvec_ctor_name() noexcept { return "(_ BitVec)"; }
    void initialize() {
        frames_.emplace_back();
        frames_.back().sorts.emplace("Bool", std::make_shared<const SortConstructor>(SortConstructor{"Bool", 0}));
    }
    // Return (and lazily register) the single built-in sort constructor used for
    // every `(_ BitVec n)` sort. It lives in the root frame, so it is always
    // active; indexed sorts themselves are interned in `indexed_sorts_`.
    std::shared_ptr<const SortConstructor> bitvec_constructor() {
        auto& root = frames_.front();
        const auto found = root.sorts.find(bitvec_ctor_name());
        if (found != root.sorts.end()) return found->second;
        auto constructor = std::make_shared<const SortConstructor>(
            SortConstructor{bitvec_ctor_name(), 0});
        root.sorts.emplace(bitvec_ctor_name(), constructor);
        return constructor;
    }
    bool is_bool(const Sort& s) const {
        return s.node_ && s.node_->constructor->name == "Bool"
            && s.node_->arguments.empty() && s.node_->indices.empty();
    }
    bool is_numeric(const Sort& s) const {
        if (!s.node_ || !s.node_->arguments.empty() || !s.node_->indices.empty()) return false;
        const auto& name = s.node_->constructor->name;
        return name == "Int" || name == "Real";
    }
    bool bitvec_width(const Sort& s, std::size_t& width) const {
        if (s.node_ && s.node_->constructor->name == bitvec_ctor_name()
            && s.node_->indices.size() == 1) {
            width = s.node_->indices[0];
            return true;
        }
        return false;
    }
    static bool all_same(const std::vector<Sort>& values) {
        for (std::size_t i = 1; i < values.size(); ++i)
            if (values[i] != values[0]) return false;
        return true;
    }
    std::string sort_repr(const Sort& s) const {
        if (!s.node_) return "<invalid>";
        std::size_t width = 0;
        if (bitvec_width(s, width)) return "(_ BitVec " + std::to_string(width) + ")";
        std::string out = s.node_->constructor->name;
        if (!s.node_->arguments.empty()) {
            out += "(";
            for (std::size_t i = 0; i < s.node_->arguments.size(); ++i) {
                if (i) out += ",";
                out += sort_repr(s.node_->arguments[i]);
            }
            out += ")";
        }
        return out;
    }
    Sort bool_sort() { return sort("Bool"); }
    Sort compute_range(const std::string& op, const std::vector<Sort>& args,
                       const std::vector<std::size_t>& indices) {
        const std::size_t n = args.size();
        auto reject_indices = [&]() {
            if (!indices.empty()) throw std::invalid_argument("operator " + op + " is not indexed");
        };
        if (op == "=" || op == "distinct") {
            reject_indices();
            if (n < 2 || !all_same(args))
                throw std::invalid_argument(op + " requires >= 2 equal-sort operands");
            return bool_sort();
        }
        if (op == "ite") {
            reject_indices();
            if (n != 3 || !is_bool(args[0]) || args[1] != args[2])
                throw std::invalid_argument("ite requires a Bool condition and equal-sort branches");
            return args[1];
        }
        if (op == "and" || op == "or" || op == "xor" || op == "=>" || op == "not") {
            reject_indices();
            const std::size_t min_args = (op == "not") ? 1 : 2;
            if (n < min_args)
                throw std::invalid_argument(op + " has too few operands");
            for (const auto& a : args)
                if (!is_bool(a)) throw std::invalid_argument(op + " requires Bool operands");
            return bool_sort();
        }
        if (op == "+" || op == "*" || op == "-") {
            reject_indices();
            const std::size_t min_args = (op == "-") ? 1 : 2;
            if (n < min_args || !all_same(args) || !is_numeric(args[0]))
                throw std::invalid_argument(op + " requires equal-sort Int/Real operands");
            return args[0];
        }
        if (op == "<" || op == "<=" || op == ">" || op == ">=") {
            reject_indices();
            if (n < 2 || !all_same(args) || !is_numeric(args[0]))
                throw std::invalid_argument(op + " requires equal-sort Int/Real operands");
            return bool_sort();
        }
        if (op == "extract") {
            if (n != 1) throw std::invalid_argument("extract requires exactly one operand");
            std::size_t m = 0;
            if (!bitvec_width(args[0], m))
                throw std::invalid_argument("extract operand must be a BitVec sort");
            if (indices.size() != 2)
                throw std::invalid_argument("extract requires two indices i j");
            const std::size_t i = indices[0], j = indices[1];
            if (j > i || i >= m)
                throw std::invalid_argument("extract indices out of range");
            return indexed_sort("BitVec", {i - j + 1});
        }
        throw std::invalid_argument("unknown or unsupported Core operator: " + op);
    }
    bool active(const std::shared_ptr<const SortConstructor>& constructor) const {
        for (const auto& frame : frames_)
            for (const auto& entry : frame.sorts)
                if (entry.second == constructor) return true;
        return false;
    }
    bool valid_sort(const Sort& sort) const {
        if (sort.owner_ != owner_ || !sort.node_) return false;
        std::vector<std::shared_ptr<const SortNode>> pending{sort.node_};
        std::set<const SortNode*> visited;
        while (!pending.empty()) {
            auto node = std::move(pending.back());
            pending.pop_back();
            if (!visited.insert(node.get()).second) continue;
            if (!active(node->constructor)) return false;
            for (const auto& arg : node->arguments) {
                if (arg.owner_ != owner_ || !arg.node_) return false;
                pending.push_back(arg.node_);
            }
        }
        return true;
    }
    bool valid_symbol(const Symbol& symbol) const {
        if (symbol.owner_ != owner_ || !symbol.node_) return false;
        bool found = false;
        for (const auto& frame : frames_)
            for (const auto& entry : frame.symbols)
                if (entry.second == symbol) found = true;
        if (!found)
            for (const auto& entry : resolved_)
                if (entry.second == symbol) { found = true; break; }
        if (!found || !valid_sort(symbol.node_->range)) return false;
        for (const auto& arg : symbol.node_->domain) if (!valid_sort(arg)) return false;
        return true;
    }
    bool valid_term(const TermId& term) const {
        if (term.owner_ != owner_ || !term.node_) return false;
        std::vector<std::shared_ptr<const TermNode>> pending{term.node_};
        std::set<const TermNode*> visited;
        while (!pending.empty()) {
            auto node = std::move(pending.back());
            pending.pop_back();
            if (!visited.insert(node.get()).second) continue;
            if (!valid_symbol(node->symbol) || !valid_sort(node->sort)) return false;
            for (const auto& arg : node->arguments) {
                if (arg.owner_ != owner_ || !arg.node_) return false;
                pending.push_back(arg.node_);
            }
        }
        return true;
    }
    template<class T> void require_valid(const T& value) const {
        if (!valid(value)) throw std::invalid_argument("foreign or stale type handle");
    }
    Owner owner_ = std::make_shared<const Identity>();
    std::vector<Frame> frames_;
    std::vector<std::shared_ptr<const SortNode>> sorts_;
    // Hash-consing / resolution state (all per-instance).
    mutable std::map<AppKey, std::shared_ptr<const TermNode>> applications_;
    std::map<ResolveKey, Symbol> resolved_;
    std::map<std::string, std::shared_ptr<const SortNode>> indexed_sorts_;
    std::size_t next_sort_id_ = 0;
    std::size_t next_symbol_id_ = 0;
    mutable std::size_t next_term_id_ = 0;
};
}
