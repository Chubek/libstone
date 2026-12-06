// Rule engine: macro rewriting, bottom-up tree covering, and emission.
//
// The covering algorithm is a memoized post-order dynamic program over the
// input tree.  A tile's pattern is a literal tree with three kinds of leaves:
//
//   * `$name`             binds any subtree; that subtree must itself be
//                         covered by other tiles and its cost is added;
//   * an integer or
//     `(const $k)`        must coincide with a constant in the tree and is
//                         folded into the tile (no extra cost);
//   * any other operator  must match structurally and is folded as well.
//
// A tree node that is a bare identifier (an operand such as a register name)
// is implicitly coverable at cost zero, because operands are assumed to be
// available already.  Integer leaves are *not* free: materializing a constant
// is a real instruction, so the model requires an explicit `(const $k)` rule.
#include "Selection.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace sleighsel {
namespace {

std::string lowerAscii(const std::string &text) {
    std::string out = text;
    for (char &character : out) {
        character = static_cast<char>(
            std::tolower(static_cast<unsigned char>(character)));
    }
    return out;
}

std::string trimmed(const std::string &text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end &&
           std::isspace(static_cast<unsigned char>(text[begin])) != 0) {
        ++begin;
    }
    while (end > begin &&
           std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }
    return text.substr(begin, end - begin);
}

std::string plainName(const std::string &name) {
    if (!name.empty() && name[0] == ':') {
        return name.substr(1);
    }
    return name;
}

bool isSeqNode(const NodePtr &node) {
    if (!node || node->kind != NodeKind::Op) {
        return false;
    }
    const std::string name = normalizeOp(node->text);
    return name == "seq" || name == "sequence";
}

bool isNoneNode(const NodePtr &node) {
    return node && node->kind == NodeKind::Op && node->kids.empty() &&
           lowerAscii(plainName(node->text)) == "none";
}

// A bare identifier leaf is a value already living somewhere; `(const N)` and
// integer leaves must be materialized into a register.
bool isFreeLeaf(const NodePtr &node) {
    if (!node) {
        return false;
    }
    if (node->kind == NodeKind::Str) {
        return true;
    }
    if (node->kind == NodeKind::Op) {
        return node->kids.empty();
    }
    return false;
}

struct Bindings {
    std::vector<std::pair<std::string, NodePtr>> items;

    const NodePtr *find(const std::string &name) const {
        for (const auto &entry : items) {
            if (entry.first == name) {
                return &entry.second;
            }
        }
        return nullptr;
    }

    bool bind(const std::string &name, const NodePtr &node) {
        const NodePtr *existing = find(name);
        if (existing) {
            return sameTree(*existing, node);
        }
        items.emplace_back(name, node);
        return true;
    }
};

// ---------------------------------------------------------------------------
// Constant and predicate evaluation
// ---------------------------------------------------------------------------

bool evalInt(const NodePtr &expr, const Bindings &bindings, long long &value) {
    if (!expr) {
        return false;
    }
    if (expr->kind == NodeKind::Int) {
        value = expr->value;
        return true;
    }
    if (expr->kind == NodeKind::Var) {
        const NodePtr *bound = bindings.find(expr->text);
        return bound && isConstantNode(*bound, value);
    }
    if (expr->kind == NodeKind::Op) {
        return isConstantNode(expr, value);
    }
    return false;
}

bool evalPredicate(const NodePtr &expr, const Bindings &bindings, bool &result,
                   std::string &error) {
    if (!expr || expr->kind != NodeKind::Op) {
        error = "where predicate must be a list such as (signed $k 12)";
        return false;
    }
    const std::string name = lowerAscii(plainName(expr->text));
    const std::vector<NodePtr> &kids = expr->kids;

    if (name == "signed" || name == "unsigned") {
        if (kids.size() != 2) {
            error = "(" + name + " VALUE WIDTH) expects two operands";
            return false;
        }
        long long width = 0;
        if (!evalInt(kids[1], bindings, width) || width < 1 || width > 64) {
            error = name + ": width must be a constant in 1..64";
            return false;
        }
        long long value = 0;
        if (!evalInt(kids[0], bindings, value)) {
            // A non-constant operand cannot satisfy a range test.
            result = false;
            return true;
        }
        if (name == "signed") {
            if (width >= 64) {
                result = true;
            } else {
                const long long limit = 1LL << (width - 1);
                result = value >= -limit && value <= limit - 1;
            }
        } else if (width >= 63) {
            result = value >= 0;
        } else {
            const long long limit = 1LL << width;
            result = value >= 0 && value < limit;
        }
        return true;
    }
    if (name == "const") {
        if (kids.size() != 1) {
            error = "(const VALUE) expects one operand";
            return false;
        }
        long long ignored = 0;
        result = evalInt(kids[0], bindings, ignored);
        return true;
    }
    if (name == "not" || name == "!") {
        if (kids.size() != 1) {
            error = "(not P) expects one operand";
            return false;
        }
        bool inner = false;
        if (!evalPredicate(kids[0], bindings, inner, error)) {
            return false;
        }
        result = !inner;
        return true;
    }
    if (name == "and" || name == "&" || name == "or" || name == "|") {
        if (kids.size() < 2) {
            error = "(" + name + " ...) expects at least two operands";
            return false;
        }
        const bool conjunction = name == "and" || name == "&";
        for (const NodePtr &kid : kids) {
            bool inner = false;
            if (!evalPredicate(kid, bindings, inner, error)) {
                return false;
            }
            if (conjunction && !inner) {
                result = false;
                return true;
            }
            if (!conjunction && inner) {
                result = true;
                return true;
            }
        }
        result = conjunction;
        return true;
    }
    if (name == "<" || name == "<=" || name == ">" || name == ">=" ||
        name == "==" || name == "=" || name == "!=") {
        if (kids.size() != 2) {
            error = "(" + name + " A B) expects two operands";
            return false;
        }
        long long left = 0;
        long long right = 0;
        if (!evalInt(kids[0], bindings, left) ||
            !evalInt(kids[1], bindings, right)) {
            result = false;
            return true;
        }
        if (name == "<") {
            result = left < right;
        } else if (name == "<=") {
            result = left <= right;
        } else if (name == ">") {
            result = left > right;
        } else if (name == ">=") {
            result = left >= right;
        } else if (name == "!=") {
            result = left != right;
        } else {
            result = left == right;
        }
        return true;
    }
    error = "unknown where predicate '" + expr->text + "'";
    return false;
}

// ---------------------------------------------------------------------------
// Pattern matching
// ---------------------------------------------------------------------------

struct SolveState;

using CoverFn = bool (*)(void *, const NodePtr &, long long &, std::string &);

// `cover` is null during macro rewriting: variables then bind without requiring
// that the matched subtree has a tile of its own.
bool matchNode(const NodePtr &pattern, const NodePtr &node, Bindings &bindings,
               long long &cost, std::string &reason, CoverFn cover,
               void *context) {
    if (!pattern || !node) {
        reason = "missing node";
        return false;
    }
    switch (pattern->kind) {
    case NodeKind::Var:
        if (!bindings.bind(pattern->text, node)) {
            reason = "$" + pattern->text + " is already bound to a different subtree";
            return false;
        }
        if (cover && !cover(context, node, cost, reason)) {
            return false;
        }
        return true;
    case NodeKind::Int: {
        long long value = 0;
        if (!isConstantNode(node, value) || value != pattern->value) {
            reason = "expected constant " + std::to_string(pattern->value) +
                     ", found " + printNode(node);
            return false;
        }
        return true;
    }
    case NodeKind::Str:
        if (node->kind != NodeKind::Str || node->text != pattern->text) {
            reason = "expected string \"" + pattern->text + "\", found " +
                     printNode(node);
            return false;
        }
        return true;
    case NodeKind::Op:
        break;
    }

    if (pattern->text == "@key") {
        reason = "'key=value' attributes are not allowed inside a pattern";
        return false;
    }
    if (normalizeOp(pattern->text) == "const" && pattern->kids.size() == 1) {
        const NodePtr &argument = pattern->kids[0];
        if (argument->kind == NodeKind::Var) {
            long long value = 0;
            if (!isConstantNode(node, value)) {
                reason = "expected a constant for $" + argument->text +
                         ", found " + printNode(node);
                return false;
            }
            const NodePtr canonical =
                node->kind == NodeKind::Int ? node : makeInt(value);
            if (!bindings.bind(argument->text, canonical)) {
                reason = "$" + argument->text +
                         " is already bound to a different constant";
                return false;
            }
            return true;
        }
        long long expected = 0;
        if (!evalInt(argument, bindings, expected)) {
            reason = "(const ...) needs an integer or a bound variable";
            return false;
        }
        long long value = 0;
        if (!isConstantNode(node, value) || value != expected) {
            reason = "expected constant " + std::to_string(expected) +
                     ", found " + printNode(node);
            return false;
        }
        return true;
    }
    if (pattern->kids.empty()) {
        if (node->kind == NodeKind::Op && node->kids.empty() &&
            normalizeOp(node->text) == normalizeOp(pattern->text)) {
            return true;
        }
        if (node->kind == NodeKind::Str && node->text == pattern->text) {
            return true;
        }
        reason = "expected '" + pattern->text + "', found " + printNode(node);
        return false;
    }
    if (node->kind != NodeKind::Op) {
        reason = "expected (" + pattern->text + " ...), found " +
                 printNode(node);
        return false;
    }
    if (normalizeOp(node->text) != normalizeOp(pattern->text)) {
        reason = "expected (" + pattern->text + " ...), found " +
                 printNode(node);
        return false;
    }
    if (node->kids.size() != pattern->kids.size()) {
        reason = "(" + pattern->text + ") expects " +
                 std::to_string(pattern->kids.size()) + " operand(s), found " +
                 std::to_string(node->kids.size());
        return false;
    }
    for (std::size_t index = 0; index < pattern->kids.size(); ++index) {
        if (!matchNode(pattern->kids[index], node->kids[index], bindings, cost,
                       reason, cover, context)) {
            return false;
        }
    }
    return true;
}

struct SolveState {
    bool visiting = false;
    bool visited = false;
    bool solved = false;
    long long cost = 0;
    const Rule *rule = nullptr; // null with solved=true means an implicit leaf
    std::vector<std::pair<const Rule *, std::string>> failures;
};

bool cheaper(long long cost, const Rule &candidate, const SolveState &state) {
    if (!state.solved) {
        return true;
    }
    if (!state.rule) {
        return false; // implicit operand leaf wins ties
    }
    if (cost != state.cost) {
        return cost < state.cost;
    }
    if (candidate.name != state.rule->name) {
        return candidate.name < state.rule->name;
    }
    return candidate.order < state.rule->order;
}

// ---------------------------------------------------------------------------
// Macro rewriting
// ---------------------------------------------------------------------------

class MacroExpander {
public:
    MacroExpander(const std::vector<Macro> &macros,
                  const SelectionOptions &options)
        : macros_(macros), options_(options) {}

    NodePtr expand(const NodePtr &node, std::string &error) {
        return expandAt(node, 0, error);
    }

    std::size_t rewrites = 0;
    std::vector<std::string> notes;

private:
    std::size_t budget() const {
        const std::size_t scaled =
            static_cast<std::size_t>(options_.macroLimit) * 64;
        return scaled < 4096 ? 4096 : scaled;
    }

    NodePtr expandAt(const NodePtr &node, int depth, std::string &error) {
        if (!error.empty() || !node) {
            return node;
        }
        if (depth > options_.macroDepth) {
            error = "macro expansion exceeded the depth limit of " +
                    std::to_string(options_.macroDepth) + " at " +
                    printNode(node);
            return node;
        }
        NodePtr current = node;
        if (!node->kids.empty()) {
            std::vector<NodePtr> kids;
            kids.reserve(node->kids.size());
            for (const NodePtr &kid : node->kids) {
                kids.push_back(expandAt(kid, depth + 1, error));
                if (!error.empty()) {
                    return node;
                }
            }
            current = makeOp(node->text, kids);
        }
        if (macros_.empty()) {
            return current;
        }

        // Rewrite at this node only.  Each replacement's children are expanded
        // before the next root match, so the loop always moves towards a normal
        // form and cycles are visible as repeated root signatures.
        std::set<std::string> seen;
        seen.insert(printNode(current));
        int rewritesHere = 0;
        while (true) {
            const Macro *chosen = nullptr;
            Bindings chosenBindings;
            for (const Macro &macro : macros_) {
                Bindings candidate;
                long long cost = 0;
                std::string reason;
                if (matchNode(macro.pattern, current, candidate, cost, reason,
                              nullptr, nullptr)) {
                    chosen = &macro;
                    chosenBindings = candidate;
                    break;
                }
            }
            if (!chosen) {
                break;
            }
            if (++total_ > budget()) {
                error = "macro expansion budget of " +
                        std::to_string(budget()) +
                        " rewrites exceeded (possible cycle) at " +
                        printNode(current);
                return current;
            }
            NodePtr next =
                substitute(chosen->replacement, chosenBindings.items);
            if (next && !next->kids.empty()) {
                std::vector<NodePtr> kids;
                kids.reserve(next->kids.size());
                for (const NodePtr &kid : next->kids) {
                    kids.push_back(expandAt(kid, depth + 1, error));
                    if (!error.empty()) {
                        return next;
                    }
                }
                next = makeOp(next->text, kids);
            }
            if (sameTree(next, current)) {
                notes.push_back("macro " + chosen->name +
                                " made no progress at " + printNode(current));
                break;
            }
            if (!seen.insert(printNode(next)).second) {
                notes.push_back("macro cycle detected at " + printNode(next));
                break;
            }
            current = next;
            ++rewrites;
            if (++rewritesHere >= options_.macroLimit) {
                error = "macro expansion limit of " +
                        std::to_string(options_.macroLimit) +
                        " rewrites reached at " + printNode(current);
                return current;
            }
        }
        return current;
    }

    const std::vector<Macro> &macros_;
    const SelectionOptions &options_;
    std::size_t total_ = 0;
};

NodePtr expandMacros(const NodePtr &node, const std::vector<Macro> &macros,
                     const SelectionOptions &options, std::string &error,
                     std::size_t *rewrites,
                     std::vector<std::string> *notes) {
    if (macros.empty()) {
        return node;
    }
    MacroExpander expander(macros, options);
    NodePtr result = expander.expand(node, error);
    if (rewrites) {
        *rewrites = expander.rewrites;
    }
    if (notes) {
        *notes = expander.notes;
    }
    return result;
}

// ---------------------------------------------------------------------------
// Engine
// ---------------------------------------------------------------------------

class Engine {
public:
    explicit Engine(const RuleSet &ruleSet)
        : options_(ruleSet.options), macros_(ruleSet.macros),
          source_(ruleSet.rules) {}

    bool run(const NodePtr &tree, const NodePtr &destination,
             const std::string &treeText, SelectionResult &out,
             std::string &error);

    bool cover(const NodePtr &node, long long &cost, std::string &reason);

private:
    static bool coverThunk(void *context, const NodePtr &node, long long &cost,
                           std::string &reason) {
        return static_cast<Engine *>(context)->cover(node, cost, reason);
    }

    bool prepare(std::string &error);
    const SolveState &solve(const NodePtr &node);
    bool whereAll(const Rule &rule, const Bindings &bindings,
                  std::string &reason);
    void emit(const NodePtr &node, std::set<const Node *> &done,
              std::vector<EmitEntry> &out, std::string &error);
    std::string renderTemplate(const std::string &text,
                               const Bindings &bindings, const Rule &rule,
                               std::string &error);
    std::string placeholder(const std::string &name, const Bindings &bindings,
                            const Rule &rule, std::string &error);
    std::string synthesize(const NodePtr &instruction,
                           const Bindings &bindings);
    std::string renderOperand(const NodePtr &node,
                              const Bindings &bindings);
    void collectVars(const NodePtr &pattern, std::vector<std::string> &out);
    std::string describeFailure(const NodePtr &root);

    const SelectionOptions &options_;
    std::vector<Macro> macros_;
    std::vector<Rule> source_;
    std::vector<Rule> rules_;
    std::map<const Node *, SolveState> states_;
    NodePtr destination_;
};

bool Engine::prepare(std::string &error) {
    rules_ = source_;
    if (macros_.empty()) {
        return true;
    }
    for (Rule &rule : rules_) {
        if (!rule.pattern) {
            error = "rule '" + rule.name + "' has no match pattern";
            return false;
        }
        rule.pattern =
            expandMacros(rule.pattern, macros_, options_, error, nullptr,
                         nullptr);
        if (!error.empty()) {
            error = "rule '" + rule.name + "': " + error;
            return false;
        }
    }
    return true;
}

const SolveState &Engine::solve(const NodePtr &node) {
    auto existing = states_.find(node.get());
    if (existing != states_.end() && existing->second.visited) {
        return existing->second;
    }
    if (existing != states_.end() && existing->second.visiting) {
        // A rule that recursively needs its own root cannot cover it.
        return existing->second;
    }
    SolveState &state = states_[node.get()];
    state.visiting = true;
    state.failures.clear();

    if (isFreeLeaf(node)) {
        state.solved = true;
        state.cost = 0;
        state.rule = nullptr;
        state.visiting = false;
        state.visited = true;
        return state;
    }

    for (const Rule &rule : rules_) {
        Bindings bindings;
        long long cost = rule.cost;
        std::string reason;
        if (!matchNode(rule.pattern, node, bindings, cost, reason,
                       &Engine::coverThunk, this)) {
            state.failures.emplace_back(&rule, reason);
            continue;
        }
        std::string whereReason;
        if (!whereAll(rule, bindings, whereReason)) {
            state.failures.emplace_back(&rule, "where: " + whereReason);
            continue;
        }
        if (cheaper(cost, rule, state)) {
            state.solved = true;
            state.cost = cost;
            state.rule = &rule;
        }
    }

    state.visiting = false;
    state.visited = true;
    return state;
}

bool Engine::cover(const NodePtr &node, long long &cost, std::string &reason) {
    const SolveState &state = solve(node);
    if (!state.solved) {
        reason = "no rule covers " + printNode(node);
        return false;
    }
    cost += state.cost;
    return true;
}

bool Engine::whereAll(const Rule &rule, const Bindings &bindings,
                      std::string &reason) {
    for (const NodePtr &predicate : rule.where) {
        bool result = false;
        std::string error;
        if (!evalPredicate(predicate, bindings, result, error)) {
            reason = error + " in rule '" + rule.name + "'";
            return false;
        }
        if (!result) {
            reason = "predicate " + printNode(predicate) + " is false";
            return false;
        }
    }
    return true;
}

void Engine::collectVars(const NodePtr &pattern,
                         std::vector<std::string> &out) {
    if (!pattern) {
        return;
    }
    if (pattern->kind == NodeKind::Var) {
        if (std::find(out.begin(), out.end(), pattern->text) == out.end()) {
            out.push_back(pattern->text);
        }
        return;
    }
    // `(const $k)` is folded into the tile: the constant is encoded in the
    // instruction, so it must not be materialized by another tile.
    if (pattern->kind == NodeKind::Op && pattern->kids.size() == 1 &&
        normalizeOp(pattern->text) == "const") {
        return;
    }
    for (const NodePtr &kid : pattern->kids) {
        collectVars(kid, out);
    }
}

std::string Engine::renderOperand(const NodePtr &node,
                                  const Bindings &bindings) {
    if (!node) {
        return "";
    }
    if (node->kind == NodeKind::Var) {
        const NodePtr *bound = bindings.find(node->text);
        if (bound) {
            return renderOperand(*bound, bindings);
        }
        return "$" + node->text;
    }
    if (node->kind == NodeKind::Str) {
        return node->text;
    }
    if (node->kind == NodeKind::Int) {
        return std::to_string(node->value);
    }
    if (node->kids.empty()) {
        return plainName(node->text);
    }
    return printNode(node);
}

std::string Engine::synthesize(const NodePtr &instruction,
                               const Bindings &bindings) {
    if (!instruction) {
        return "";
    }
    if (instruction->kind != NodeKind::Op) {
        return renderOperand(instruction, bindings);
    }
    std::string out = plainName(instruction->text);
    if (instruction->kids.empty()) {
        return out;
    }
    out += ' ';
    for (std::size_t index = 0; index < instruction->kids.size(); ++index) {
        if (index != 0) {
            out += ", ";
        }
        out += renderOperand(instruction->kids[index], bindings);
    }
    return out;
}

std::string Engine::placeholder(const std::string &name,
                                const Bindings &bindings, const Rule &rule,
                                std::string &error) {
    const NodePtr *bound = bindings.find(name);
    if (bound) {
        return renderOperand(*bound, bindings);
    }
    if (destination_) {
        if (name == rule.destinationVar || name == "dst" || name == "dest") {
            return renderOperand(destination_, bindings);
        }
    }
    if (rule.lenientPlaceholders) {
        return name;
    }
    error = "assembly placeholder {" + name + "} is not bound by rule '" +
            rule.name + "'";
    return "";
}

std::string Engine::renderTemplate(const std::string &text,
                                   const Bindings &bindings, const Rule &rule,
                                   std::string &error) {
    std::string out;
    for (std::size_t index = 0; index < text.size(); ++index) {
        const char character = text[index];
        if (character == '{' && index + 1 < text.size() &&
            text[index + 1] == '{') {
            out += '{';
            ++index;
            continue;
        }
        if (character == '}' && index + 1 < text.size() &&
            text[index + 1] == '}') {
            out += '}';
            ++index;
            continue;
        }
        if (character != '{') {
            out += character;
            continue;
        }
        const std::size_t close = text.find('}', index + 1);
        if (close == std::string::npos) {
            error = "unterminated '{' in assembly template of rule '" +
                    rule.name + "'";
            return "";
        }
        const std::string name =
            trimmed(text.substr(index + 1, close - index - 1));
        index = close;
        if (name.empty()) {
            error = "empty '{}' placeholder in rule '" + rule.name + "'";
            return "";
        }
        out += placeholder(name, bindings, rule, error);
        if (!error.empty()) {
            return "";
        }
    }
    return out;
}

void Engine::emit(const NodePtr &node, std::set<const Node *> &done,
                  std::vector<EmitEntry> &out, std::string &error) {
    if (!error.empty() || !node || done.count(node.get()) != 0) {
        return;
    }
    const SolveState &state = solve(node);
    if (!state.solved) {
        error = "internal error: emitting an uncovered node " + printNode(node);
        return;
    }
    if (!state.rule) {
        done.insert(node.get()); // implicit operand leaf: no instruction
        return;
    }
    const Rule &rule = *state.rule;
    done.insert(node.get());

    Bindings bindings;
    long long cost = rule.cost;
    std::string reason;
    if (!matchNode(rule.pattern, node, bindings, cost, reason,
                   &Engine::coverThunk, this)) {
        error = "internal error: re-matching rule '" + rule.name +
                "' failed: " + reason;
        return;
    }

    std::vector<std::string> variables;
    collectVars(rule.pattern, variables);
    for (const std::string &name : variables) {
        const NodePtr *value = bindings.find(name);
        if (value && *value && (*value).get() != node.get()) {
            emit(*value, done, out, error);
            if (!error.empty()) {
                return;
            }
        }
    }

    if (isNoneNode(rule.emit)) {
        return;
    }
    std::vector<NodePtr> instructions;
    if (isSeqNode(rule.emit)) {
        instructions = rule.emit->kids;
    } else {
        instructions.push_back(rule.emit);
    }
    for (const NodePtr &instruction : instructions) {
        EmitEntry entry;
        entry.rule = rule.name;
        entry.table = rule.table;
        entry.pattern = printNode(rule.pattern);
        entry.cost = rule.cost;
        if (instruction && instruction->kind == NodeKind::Op) {
            entry.constructor = plainName(instruction->text);
        } else {
            entry.constructor = renderOperand(instruction, bindings);
        }
        if (rule.assembly.empty()) {
            entry.assembly = synthesize(instruction, bindings);
        } else {
            entry.assembly =
                renderTemplate(rule.assembly, bindings, rule, error);
            if (!error.empty()) {
                return;
            }
        }
        out.push_back(entry);
    }
}

std::string Engine::describeFailure(const NodePtr &root) {
    struct Hit {
        NodePtr node;
        std::string path;
        int depth = -1;
    };
    Hit deepest;
    std::vector<std::tuple<NodePtr, std::string, int>> stack;
    stack.emplace_back(root, std::string("root"), 0);
    while (!stack.empty()) {
        auto [node, path, depth] = stack.back();
        stack.pop_back();
        if (!node) {
            continue;
        }
        auto state = states_.find(node.get());
        const bool solved = state != states_.end() && state->second.solved;
        if (!solved && depth > deepest.depth) {
            deepest.node = node;
            deepest.path = path;
            deepest.depth = depth;
        }
        if (node->kind == NodeKind::Op && node->kids.size() == 1 &&
            normalizeOp(node->text) == "const") {
            continue; // report `(const N)` as one unit, not its literal
        }
        for (std::size_t index = node->kids.size(); index > 0; --index) {
            stack.emplace_back(node->kids[index - 1],
                               path + ".args[" + std::to_string(index - 1) +
                                   "]",
                               depth + 1);
        }
    }

    std::string message = "no selection for " + printNode(root) +
                          " at root; candidates:";
    auto rootState = states_.find(root.get());
    if (rootState == states_.end() || rootState->second.failures.empty()) {
        message += "\n  (no rule was tried)";
    } else {
        for (const auto &failure : rootState->second.failures) {
            message += "\n  " + failure.first->name + ": " + failure.second;
        }
    }
    if (deepest.node && deepest.node.get() != root.get()) {
        message += "\n  deepest uncovered node: " + printNode(deepest.node) +
                   " at " + deepest.path;
    }
    return message;
}

bool Engine::run(const NodePtr &tree, const NodePtr &destination,
                 const std::string &treeText, SelectionResult &out,
                 std::string &error) {
    destination_ = destination;
    out = SelectionResult();
    if (!prepare(error)) {
        return false;
    }
    if (rules_.empty()) {
        error = "no selection rules are defined";
        return false;
    }

    NodePtr expanded = expandMacros(tree, macros_, options_, error,
                                    &out.macroRewrites, &out.macroNotes);
    if (!error.empty()) {
        return false;
    }

    const SolveState &rootState = solve(expanded);
    if (!rootState.solved) {
        error = describeFailure(expanded);
        return false;
    }

    std::set<const Node *> done;
    std::vector<EmitEntry> instructions;
    emit(expanded, done, instructions, error);
    if (!error.empty()) {
        return false;
    }

    out.tree = treeText;
    out.expanded = printNode(expanded);
    if (destination) {
        out.destination = printNode(destination);
    }
    out.cost = rootState.cost;
    out.instructions = instructions;
    out.emitted.clear();
    for (const EmitEntry &entry : instructions) {
        if (entry.assembly.empty()) {
            continue;
        }
        if (!out.emitted.empty()) {
            out.emitted += '\n';
        }
        out.emitted += entry.assembly;
    }
    return true;
}

} // namespace

bool selectTree(const NodePtr &tree, const std::string &treeText,
                const RuleSet &ruleSet, SelectionResult &out,
                std::string &error) {
    if (!tree) {
        error = "missing selection tree";
        return false;
    }
    NodePtr root = tree;
    NodePtr destination;
    if (tree->kind == NodeKind::Op && normalizeOp(tree->text) == "assign") {
        if (tree->kids.size() != 2) {
            error = "assign expects (assign DEST EXPR), found " + printNode(tree);
            return false;
        }
        destination = tree->kids[0];
        root = tree->kids[1];
    }
    Engine engine(ruleSet);
    return engine.run(root, destination, treeText, out, error);
}

JsonValue selectionJson(const SelectionResult &result) {
    JsonValue root = JsonValue::objectValue();
    root.add("format", JsonValue::stringValue("llsynth-sleigh-selection"));
    root.add("version", JsonValue::numberValue(1));
    root.add("tree", JsonValue::stringValue(result.tree));
    root.add("expanded", JsonValue::stringValue(result.expanded));
    if (!result.destination.empty()) {
        root.add("destination", JsonValue::stringValue(result.destination));
    }
    root.add("cost", JsonValue::numberValue(result.cost));

    JsonValue instructions = JsonValue::arrayValue();
    for (const EmitEntry &entry : result.instructions) {
        JsonValue item = JsonValue::objectValue();
        item.add("rule", JsonValue::stringValue(entry.rule));
        item.add("constructor", JsonValue::stringValue(entry.constructor));
        item.add("assembly", JsonValue::stringValue(entry.assembly));
        item.add("table", JsonValue::stringValue(entry.table));
        item.add("cost", JsonValue::numberValue(entry.cost));
        item.add("pattern", JsonValue::stringValue(entry.pattern));
        instructions.push(item);
    }
    root.add("instructions", instructions);
    root.add("emitted", JsonValue::stringValue(result.emitted));

    JsonValue macros = JsonValue::objectValue();
    macros.add("rewrites",
               JsonValue::numberValue(static_cast<long long>(
                   result.macroRewrites)));
    JsonValue notes = JsonValue::arrayValue();
    for (const std::string &note : result.macroNotes) {
        notes.push(JsonValue::stringValue(note));
    }
    macros.add("notes", notes);
    root.add("macros", macros);
    return root;
}

} // namespace sleighsel
