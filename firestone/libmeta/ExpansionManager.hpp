#pragma once

#include "Common.hpp"
#include "Nested.hpp"

#include <cstddef>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>

namespace firestone::meta {

struct ExpansionLimits {
    std::size_t max_expansions = 1024; // Callback invocations, including declines.
    std::size_t max_depth = 256;       // Root depth is zero; quotes count structurally.
    std::size_t max_nodes = 100000;    // Cumulative input and replacement nodes.
};

class ExpansionManager {
public:
    void define(std::string name, Macro macro, Stage stage = 0) {
        if (name.empty()) throw std::invalid_argument("empty macro name");
        if (!macro) throw std::invalid_argument("empty macro callback");
        auto definition = std::make_shared<const Macro>(std::move(macro));
        definitions_[stage].insert_or_assign(std::move(name), std::move(definition));
    }

    // Remove one stage without disturbing an active expansion's snapshot.
    std::size_t clear_stage(Stage stage = 0) {
        auto it = definitions_.find(stage);
        if (it == definitions_.end()) return 0;
        const auto count = it->second.size();
        definitions_.erase(it);
        return count;
    }

    bool undefine(const std::string& name, Stage stage = 0) {
        const auto definitions = definitions_.find(stage);
        if (definitions == definitions_.end()) return false;
        const bool erased = definitions->second.erase(name) != 0;
        if (definitions->second.empty()) definitions_.erase(definitions);
        return erased;
    }

    bool contains(const std::string& name, Stage stage = 0) const {
        const auto definitions = definitions_.find(stage);
        return definitions != definitions_.end()
            && definitions->second.find(name) != definitions->second.end();
    }

    // Definitions are snapshotted for the requested stage. Callbacks may edit
    // the registry, but cannot reenter expand() on this manager on this thread.
    // Concurrent registry mutations require external synchronization.
    // Quotes are opaque. Both input and replacements reject unquote/splice
    // outside a quote, including in arguments a callback might discard.
    Syntax expand(const Syntax& syntax, Stage stage = 0, ExpansionLimits limits = {}) const {
        ActiveExpansion active(this);
        Budget budget(limits);
        budget.check(syntax, 0);

        Syntax result = syntax;
        const auto definitions = definitions_.find(stage);
        if (definitions != definitions_.end()) {
            const Definitions snapshot = definitions->second;
            detail::Nested::original(result);
            expand_node(result, snapshot, stage, budget, 0);
        }
        detail::Nested::clear(result);
        return result;
    }

private:
    using Definitions = std::unordered_map<std::string, std::shared_ptr<const Macro>>;

    class ActiveExpansion {
    public:
        explicit ActiveExpansion(const ExpansionManager* manager)
            : manager_(manager), previous_(current_) {
            for (auto frame = previous_; frame; frame = frame->previous_) {
                if (frame->manager_ == manager)
                    throw std::logic_error("recursive expansion on the same manager");
            }
            current_ = this;
        }

        ~ActiveExpansion() { current_ = previous_; }

        ActiveExpansion(const ActiveExpansion&) = delete;
        ActiveExpansion& operator=(const ActiveExpansion&) = delete;

    private:
        const ExpansionManager* manager_;
        ActiveExpansion* previous_;
        inline static thread_local ActiveExpansion* current_ = nullptr;
    };

    class Budget {
    public:
        explicit Budget(ExpansionLimits limits) : remaining_(limits) {}

        void check(const Syntax& syntax, std::size_t depth) {
            check_nodes(syntax, depth, false);
            validate_syntax(syntax);
        }

        void invoke() {
            if (remaining_.max_expansions == 0)
                throw std::length_error("macro expansion callback limit exceeded");
            --remaining_.max_expansions;
        }

    private:
        void check_nodes(const Syntax& syntax, std::size_t depth, bool quoted) {
            if (remaining_.max_nodes == 0)
                throw std::length_error("macro expansion node limit exceeded");
            --remaining_.max_nodes;
            if (depth == remaining_.max_depth && !syntax.children.empty())
                throw std::length_error("macro expansion depth limit exceeded");

            if (!quoted && (syntax.kind == SyntaxKind::unquote || syntax.kind == SyntaxKind::splice))
                throw std::invalid_argument("unquote or splice outside quote");
            quoted = quoted || syntax.kind == SyntaxKind::quote;
            for (const auto& child : syntax.children) check_nodes(child, depth + 1, quoted);
        }

        ExpansionLimits remaining_;
    };

    static void expand_node(Syntax& syntax, const Definitions& definitions, Stage stage,
                            Budget& budget, std::size_t depth) {
        // Rescan at the same structural depth; long chains don't consume stack.
        while (syntax.scope == 0
               && (syntax.kind == SyntaxKind::identifier || syntax.kind == SyntaxKind::form)) {
            const auto definition = definitions.find(syntax.text);
            if (definition == definitions.end() || detail::Nested::hidden(syntax).contains(syntax.text))
                break;

            budget.invoke();
            ExpansionContext context{stage};
            auto replacement = (*definition->second)(syntax, context);
            if (!replacement) break;

            budget.check(*replacement, depth);
            detail::Nested::replacement(*replacement, syntax);
            syntax = std::move(*replacement);
        }

        // A declined call keeps its head, and its arguments are still expanded.
        if (syntax.kind != SyntaxKind::form) return;
        for (auto& child : syntax.children) expand_node(child, definitions, stage, budget, depth + 1);
    }

    std::unordered_map<Stage, Definitions> definitions_;
};

} // namespace firestone::meta
