#include "semantic.hpp"
#include "tokens.hpp"
#include "wetstone/dataflow-analysis/SCCP.hpp"
#include "wetstone/path-analysis/Ctrlflow.hpp"
#include "firestone/libsema/ReturnPathCheck.hpp"

namespace {
namespace ir = wetstone::ir;
using ir::BlockId;
using ir::Opcode;
using ir::Operand;
using ir::invalid_block;

constexpr unsigned maxDepth = 256;
// Wetstone's Function looks up blocks by scanning the block vector.
constexpr size_t maxBlocks = 1024;
constexpr size_t maxIterations = 256;

std::optional<bool> literalTruth(const Node &node) {
    if (!node.children.empty()) return std::nullopt;
    if (node.kind == "constant") {
        if (node.text == "true") return true;
        if (node.text == "false" || node.text == "nullptr") return false;
    }
    if (node.kind != "number") return std::nullopt;

    // Only the truth value of an integer literal matters; don't narrow it to a
    // Wetstone integer or interpret C arithmetic using the host's type widths.
    string_view digits = node.text;
    string_view alphabet = "0123456789'";
    if (digits.starts_with("0x") || digits.starts_with("0X")) {
        digits.remove_prefix(2);
        alphabet = "0123456789abcdefABCDEF'";
    } else if (digits.starts_with("0b") || digits.starts_with("0B")) {
        digits.remove_prefix(2);
        alphabet = "01'";
    } else if (digits.starts_with("0")) {
        alphabet = "01234567'";
    }
    size_t end = digits.find_first_not_of(alphabet);
    auto suffix = end == string_view::npos ? string_view{} : digits.substr(end);
    if (suffix.starts_with("u") || suffix.starts_with("U")) suffix.remove_prefix(1);
    else if (suffix.ends_with("u") || suffix.ends_with("U")) suffix.remove_suffix(1);
    if (!one(suffix, {"", "l", "L", "ll", "LL", "wb", "WB"})) return std::nullopt;
    digits = digits.substr(0, end);
    if (digits.empty()) return std::nullopt;
    return digits.find_first_not_of("0'") != string_view::npos;
}

// This CFG models structured control flow and ordinary named jumps. Operations in
// declarations and expressions can complete normally, and calls are opaque:
// their side effects, nonreturn, and correlations between tests are unmodeled.
// Unknown statement extensions and exhausted budgets skip the function.
class Flow {
  public:
    Flow(const Tree &tree, const SemanticFacts &facts) : tree(tree), facts(facts) {}

    bool reachesEnd(sh_id body) {
        auto end = block();
        returnBlock = block();
        emit(returnBlock, Opcode::Return);
        cfg.entry = statement(body, end, {}, 0);
        if (cfg.entry == invalid_block) return false;
        if (std::any_of(labels.begin(), labels.end(), [](const auto &entry) {
                return !entry.second.defined;
            }))
            return false;

        // Continuation-first lowering creates blocks roughly in reverse
        // execution order. Make forward propagation cheaper for Wetstone.
        std::reverse(cfg.blocks.begin(), cfg.blocks.end());
        if (!wetstone::path::reachable(cfg).contains(end)) return false;
        const auto flow = wetstone::df::sccp(cfg, maxIterations);
        if (!flow.converged || !flow.executable.contains(end)) return false;
        // Lower only feasible SCCP edges into Firestone's structural return
        // checker. Opaque branch edges remain possible. The synthetic end is
        // intentionally unterminated; the real return block has Return.
        firestone::ir::ControlFlowGraph reachability;
        std::map<BlockId, firestone::ir::BlockId> blocks;
        for (auto id : flow.executable) blocks[id] = reachability.create_block();
        reachability.set_entry(blocks.at(cfg.entry));
        for (auto id : flow.executable) {
            if (id == end) continue;
            if (id == returnBlock) { reachability.return_value(blocks.at(id)); continue; }
            vector<firestone::ir::BlockId> targets;
            for (const auto &[from, to] : flow.edges)
                if (from == id) targets.push_back(blocks.at(to));
            if (targets.size() == 1) reachability.jump(blocks.at(id), targets[0]);
            else if (targets.size() == 2) reachability.branch(blocks.at(id), firestone::ir::Operand::constant(0, firestone::ir::Type::boolean()), targets[0], targets[1]);
        }
        for (const auto &diagnostic : firestone::sema::check_return_paths(reachability))
            if (diagnostic.node == blocks.at(end)) return true;
        return false;
    }

  private:
    struct Selection {
        vector<std::pair<sh_id, BlockId>> cases;
        std::pair<sh_id, BlockId> fallback{SH_NONE, invalid_block};
    };
    struct Targets {
        BlockId exit = invalid_block;
        BlockId test = invalid_block;
        Selection *selection = nullptr;
    };
    struct Label {
        BlockId block = invalid_block;
        bool defined = false;
    };

    const Tree &tree;
    const SemanticFacts &facts;
    ir::Function cfg;
    std::map<string, Label> labels;
    BlockId returnBlock = invalid_block;
    ir::ValueId nextValue = 0;

    BlockId block() {
        if (cfg.blocks.size() == maxBlocks) return invalid_block;
        auto id = static_cast<BlockId>(cfg.blocks.size());
        cfg.blocks.push_back({id, {}});
        return id;
    }

    Label &namedLabel(string_view name) {
        auto [it, inserted] = labels.try_emplace(identifier_key(name));
        if (inserted) it->second.block = block();
        return it->second;
    }

    void emit(BlockId at, Opcode opcode, vector<Operand> arguments = {},
              vector<BlockId> targets = {}, std::optional<ir::ValueId> result = std::nullopt) {
        cfg.blocks[at].instructions.push_back(
            {opcode, result, std::move(arguments), std::move(targets), {}, {}, 0});
    }

    bool test(sh_id id, BlockId at, BlockId yes, BlockId no, unsigned depth) {
        if (depth == maxDepth || id >= tree.nodes.size()) return false;
        const auto &node = tree.nodes[id];
        const auto &children = node.children;
        if (auto found = facts.constantTruth.find(id); found != facts.constantTruth.end()) {
            emit(at, Opcode::Branch, {Operand::constant(found->second)}, {yes, no});
            return true;
        }
        if (children.size() == 1) {
            if (node.kind == "group") return test(children[0], at, yes, no, depth + 1);
            if (node.kind == "unary" && node.text == "!")
                return test(children[0], at, no, yes, depth + 1);
        }
        if (node.kind == "binary" && children.size() == 2 && one(node.text, {"&&", "||"})) {
            auto rhs = block();
            if (rhs == invalid_block) return false;
            auto andOp = node.text == "&&";
            return test(children[0], at, andOp ? rhs : yes, andOp ? no : rhs, depth + 1) &&
                   test(children[1], rhs, yes, no, depth + 1);
        }
        if (auto truth = literalTruth(node)) {
            emit(at, Opcode::Branch, {Operand::constant(*truth)}, {yes, no});
        } else
            opaqueBranch(at, yes, no);
        return true;
    }

    void opaqueBranch(BlockId at, BlockId yes, BlockId no) {
        auto input = nextValue++;
        emit(at, Opcode::Input, {}, {}, input);
        emit(at, Opcode::Branch, {Operand::ref(input)}, {yes, no});
    }

    BlockId dispatch(sh_id id, BlockId next, const Selection &selection) {
        const auto &[fallbackId, fallback] = selection.fallback;
        if (auto match = facts.switchTargets.find(id); match != facts.switchTargets.end()) {
            if (match->second == SH_NONE) return next;
            if (match->second == fallbackId) return fallback;
            for (auto [label, target] : selection.cases)
                if (match->second == label) return target;
            return invalid_block;
        }
        // The unknown selector can choose any case, or the default/no-match
        // path. Wetstone's binary branches encode this finite set of edges.
        auto entry = fallback == invalid_block ? next : fallback;
        std::set<BlockId> destinations{entry};
        for (const auto &arm : selection.cases) {
            auto target = arm.second;
            // Stacked cases and cases with identical continuations can share
            // one dispatch edge without spending additional CFG blocks.
            if (!destinations.insert(target).second) continue;
            auto choice = block();
            if (choice == invalid_block) return invalid_block;
            opaqueBranch(choice, target, entry);
            entry = choice;
        }
        return entry;
    }

    BlockId statement(sh_id id, BlockId next, Targets targets, unsigned depth) {
        if (depth == maxDepth || id >= tree.nodes.size() || next == invalid_block)
            return invalid_block;
        const auto &node = tree.nodes[id];
        const auto &kind = node.kind;
        const auto &children = node.children;
        if (kind == "compound") {
            for (auto it = children.rbegin(); it != children.rend(); ++it) {
                next = statement(*it, next, targets, depth + 1);
                if (next == invalid_block) break;
            }
            return next;
        }
        if (kind == "attributed" && children.size() >= 2)
            return statement(children.back(), next, targets, depth + 1);
        if (kind == "goto" && children.size() == 1 && children[0] < tree.nodes.size()) {
            const auto &target = tree.nodes[children[0]];
            if (target.kind == "name" && target.children.empty() && !target.text.empty())
                return namedLabel(target.text).block;
            return invalid_block;
        }
        if (kind == "label" && one(node.text, {"case", "default"})) {
            auto *selection = targets.selection;
            size_t operandCount = node.text == "case" ? 1 : 0;
            if (!selection || children.size() < operandCount ||
                children.size() > operandCount + 1)
                return invalid_block;
            auto target = children.size() == operandCount
                              ? next : statement(children.back(), next, targets, depth + 1);
            if (target == invalid_block) return invalid_block;
            if (node.text == "case")
                selection->cases.emplace_back(id, target);
            else
                selection->fallback = {id, target};
            return target;
        }
        if (kind == "label" && children.size() <= 1 && !node.text.empty()) {
            // Jumps and lexical fallthrough share a block, allocated on first
            // encounter so either textual jump direction works in one pass.
            auto &label = namedLabel(node.text);
            if (label.block == invalid_block || label.defined) return invalid_block;
            label.defined = true;
            // A block-item label has no child; elsewhere it wraps a statement.
            auto target = children.empty() ? next : statement(children.front(), next, targets, depth + 1);
            if (target == invalid_block) return invalid_block;
            emit(label.block, Opcode::Jump, {}, {target});
            return label.block;
        }
        if (kind == "return" && children.size() <= 1) return returnBlock;
        if (kind == "break" && children.empty()) return targets.exit;
        if (kind == "continue" && children.empty()) return targets.test;
        if (one(kind, {"declaration", "typedef", "empty-declaration", "static-assert",
                       "expression-statement"}))
            return next;
        if (kind == "if" && (children.size() == 2 || children.size() == 3)) {
            auto at = block();
            if (at == invalid_block) return invalid_block;
            auto yes = statement(children[1], next, targets, depth + 1);
            auto no = children.size() == 3 ? statement(children[2], next, targets, depth + 1) : next;
            if (yes != invalid_block && no != invalid_block &&
                test(children[0], at, yes, no, depth + 1))
                return at;
            return invalid_block;
        }
        if (kind == "switch" && children.size() == 2) {
            Selection selection;
            // Lower even statements preceding the first case: a named goto
            // can still reach them. Ordinary switch entry is dispatch only.
            if (statement(children[1], next, {next, targets.test, &selection}, depth + 1) ==
                invalid_block)
                return invalid_block;
            return dispatch(id, next, selection);
        }
        if ((kind == "while" || kind == "do") && children.size() == 2) {
            auto head = block();
            if (head == invalid_block) return invalid_block;
            bool postTest = kind == "do";
            auto body = statement(children[postTest ? 0 : 1], head,
                                  {next, head, targets.selection}, depth + 1);
            if (body != invalid_block && test(children[postTest ? 1 : 0], head, body, next, depth + 1))
                return postTest ? body : head;
            return invalid_block;
        }
        if (kind == "for" && (children.size() == 3 || children.size() == 4)) {
            if (children[0] >= tree.nodes.size() || children[1] >= tree.nodes.size())
                return invalid_block;
            const auto &init = tree.nodes[children[0]];
            const auto &condition = tree.nodes[children[1]];
            if (!one(init.kind, {"for-init", "declaration"}) || condition.kind != "for-test" ||
                condition.children.size() > 1)
                return invalid_block;

            auto head = block();
            if (head == invalid_block) return invalid_block;
            // The initializer and increment have no modeled effects; continue
            // reaches the next condition evaluation through the opaque increment.
            auto body = statement(children.back(), head, {next, head, targets.selection}, depth + 1);
            if (body == invalid_block) return invalid_block;
            if (condition.children.empty()) emit(head, Opcode::Jump, {}, {body});
            else if (!test(condition.children.front(), head, body, next, depth + 1))
                return invalid_block;
            return head;
        }
        return invalid_block;
    }
};
} // namespace

void sh_semantic_flow(const Tree &tree, const SemanticReport &report, const SemanticFacts &facts) {
    if (tree.root >= tree.nodes.size()) return;
    const auto &root = tree.nodes[tree.root];
    if (root.kind != "translation-unit") return;
    for (auto id : root.children) {
        if (id >= tree.nodes.size()) continue;
        const auto &function = tree.nodes[id];
        // Hosted main has an implicit return of zero (C23 5.1.2.3.4).
        if (!facts.valueReturning.contains(id) || identifier_key(function.text) == "main" ||
            function.children.empty())
            continue;
        auto body = function.children.back();
        if (body >= tree.nodes.size() || tree.nodes[body].kind != "compound")
            continue;
        // Falling off the body is undefined only if the caller uses the value
        // (C23 6.9.2p13), so this is a possible-path warning.
        if (Flow(tree, facts).reachesEnd(body))
            report(id, "control may reach end of non-void function '" + function.text + "'");
    }
}
