#pragma once
#include "sexpr.hpp"
#include <map>
#include <memory>
#include <stdexcept>
#include <set>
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
/// Handles from different arenas never compare equal or validate. The arena is
/// a building block, not an SMT-LIB term elaborator or theory solver: it does
/// not implement Core overloads, indexed operators, logic selection or binders.
class TypeEnvironment {
    struct Identity {};
    struct SortConstructor;
    struct SortNode;
    struct SymbolNode;
    struct TermNode;
    using Owner = std::shared_ptr<const Identity>;

public:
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
    };
    struct SymbolNode { std::string name; std::vector<Sort> domain; Sort range; };
    struct TermNode { Symbol symbol; std::vector<TermId> arguments; Sort sort; };
    struct Frame {
        std::map<std::string, std::shared_ptr<const SortConstructor>, std::less<>> sorts;
        std::map<std::string, Symbol, std::less<>> symbols;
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
        auto node = std::make_shared<const SortNode>(SortNode{std::move(constructor), arguments});
        sorts_.push_back(node);
        return Sort(owner_, std::move(node));
    }
    Symbol declare_symbol(std::string_view spelling, const std::vector<Sort>& domain, Sort range) {
        auto name = canonical(spelling);
        if (frames_.back().symbols.count(name)) throw std::invalid_argument("duplicate symbol: " + name);
        for (const auto& sort : domain) require_valid(sort);
        require_valid(range);
        auto node = std::make_shared<const SymbolNode>(SymbolNode{name, domain, std::move(range)});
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
        return TermId(owner_, std::make_shared<const TermNode>(TermNode{symbol, arguments, symbol.node_->range}));
    }
    Sort type_of(TermId term) const { require_valid(term); return term.node_->sort; }
    bool valid(const Sort& sort) const { return valid_sort(sort); }
    bool valid(const Symbol& symbol) const { return valid_symbol(symbol); }
    bool valid(const TermId& term) const { return valid_term(term); }

private:
    static std::string canonical(std::string_view spelling) {
        const auto tokens = lex(spelling);
        if (tokens.size() != 1 || tokens[0].text.size() != spelling.size() ||
            (tokens[0].kind != TokenKind::atom && tokens[0].kind != TokenKind::quoted_symbol))
            throw std::invalid_argument("expected one symbol spelling");
        const auto& text = tokens[0].text;
        return tokens[0].kind == TokenKind::quoted_symbol ? text.substr(1, text.size() - 2) : text;
    }
    void initialize() {
        frames_.emplace_back();
        frames_.back().sorts.emplace("Bool", std::make_shared<const SortConstructor>(SortConstructor{"Bool", 0}));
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
};
}
