// Minimal S-expression model shared by the SleighSelect tree, rule, and macro
// readers.
//
// The grammar deliberately has no JSON dependency: a tree, a rule set, and a
// macro set are all ordinary S-expressions.  Keyword attributes use `key=value`
// at the top level of a rule/macro form, which the parser records as an
// internal `@key` node; pattern matching rejects such nodes so a mis-placed
// attribute is a diagnostic instead of silently matching something.
#ifndef LLSYNTH_SLEIGHSELECT_SEXPR_HPP
#define LLSYNTH_SLEIGHSELECT_SEXPR_HPP

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace sleighsel {

enum class NodeKind { Op, Var, Int, Str };

struct Node;
using NodePtr = std::shared_ptr<const Node>;

struct Node {
    NodeKind kind = NodeKind::Op;
    std::string text;   // operator name, variable name (no '$'), or string value
    long long value = 0;
    std::vector<NodePtr> kids;
};

NodePtr makeOp(const std::string &name,
               const std::vector<NodePtr> &kids = std::vector<NodePtr>());
NodePtr makeVar(const std::string &name);
NodePtr makeInt(long long value);
NodePtr makeStr(const std::string &value);

const char *nodeKindName(NodeKind kind);

// Canonical, re-readable S-expression rendering.
std::string printNode(const NodePtr &node);

// Structural equality.  Operator names compare after normalizeOp().
bool sameTree(const NodePtr &left, const NodePtr &right);

// Operator aliases shared by patterns, trees, and derived p-code so `add`,
// `+`, and `:+` all denote the same node.  Emitted names are never normalized.
std::string normalizeOp(const std::string &name);

// `(const N)` / `(const $k)` / a bare integer.
bool isConstantNode(const NodePtr &node, long long &value);

struct ParseResult {
    bool ok = false;
    std::vector<NodePtr> forms;
    std::string error;
};

// Parse zero or more top-level forms.  Blank input yields an empty form list.
ParseResult parseSexpr(const std::string &text);

// Substitute `$name` nodes.  Unbound names are left as variables.
NodePtr substitute(
    const NodePtr &node,
    const std::vector<std::pair<std::string, NodePtr>> &bindings);

} // namespace sleighsel

#endif // LLSYNTH_SLEIGHSELECT_SEXPR_HPP
