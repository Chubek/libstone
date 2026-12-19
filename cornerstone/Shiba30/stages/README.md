# Optional CCAMR stages

These Lua stages implement parts of the [language-stage catalogue](../../../.aux/notes/lang-stages.md)
on Shiba30's built-in C23 syntax AST. Load individual scripts with
`--lua-stage PHASE FILE`. The default pipeline runs `analyze` before `transform`,
and runs `adapt` only for `linear` and `graph` output. Multiple stages in a
phase run in registration order.
The passes run within CCAMR's execution limits.

| Script | Phase | Result |
| --- | --- | --- |
| `verify.lua` | `analyze` | Checks the translation-unit root, child spans and selected C23 node shapes; fails with an AST ID and prepared-source byte offset. |
| `canonicalize.lua` | `transform` | Uses preferred spellings for selected type, storage/function, alignment and qualifier keywords. |
| `elaborate.lua` | `transform` | Writes the constant `1` into the implicit test slot of a `for` loop with no controlling expression. |
| `lower.lua` | `adapt` | Replaces the default IR with a postorder syntax IR with named child roles and no expression grouping nodes. |

### Verification

The verifier adds C23-specific checks to the host's tree and contract checks.
It requires sibling spans to be in source order without overlap and each child
span to be contained in its parent's span. It also checks selected expression
and statement arities and child roles, including a member name after `.` or
`->` and a test slot in a `for` loop. See `arities` and `child_kinds` in the
script for the exact coverage. A custom MuLL pipeline can call `Analyze()` after
`Transform()` to check rewritten syntax as well. Unknown ATX kinds get the
general span checks; use ATX labels distinct from built-in node kinds.

### AST transformations

Canonicalization changes only recognized spellings in `specifier`, `qualifier`
and `unary` nodes. For example, `_Bool`, `_Thread_local`, `_Alignas` and `_Alignof`
become `bool`, `thread_local`, `alignas` and `alignof`. Selected compiler keyword
aliases (such as `__restrict__`) follow the same rule. It preserves node IDs,
source ranges and child order; identifier and literal spellings are untouched.

Elaboration takes advantage of C23's rule that an omitted `for` controlling
expression is replaced by a nonzero constant. The parser already creates a
childless `for-test` node whose range covers the second semicolon. The stage
sets its `text` to `"1"`, the explicit integer constant used in that slot.
An explicit controlling expression keeps its expression child and empty slot
text. Both transformations are idempotent and preserve the CST.

### Syntax IR

The lowerer emits each retained node with its AST origin ID. The adapter
forwards each expression `group` to its lowered operand: the parser has
already encoded precedence and associativity in the tree, and the original
parentheses are still available in the AST and CST. The adapter preserves
declarator nesting and type operands.

`graph` includes directed edges from each parent instruction to its children.
For example, `expr.call` uses `callee` and one-based `argument.N` relations.
`statement.for` uses `init`, `test`, optional `step` and `body`, while
`statement.if` uses `condition`, `then` and optional `else`. The loop's `test`
edge points directly to its controlling expression. For an elaborated test
the adapter emits `literal.number` with text `"1"` and the test slot as origin;
an unelaborated omitted test emits `test.omitted`. Remaining
unmapped kinds use `syntax.KIND`, with positional `child.N` relations where
no specialized roles apply. `linear` contains the same postorder instructions
without edges. Traversal order records syntax structure; it does not prescribe
C evaluation order or define control flow.

These passes work on syntax. They do not resolve declarations or infer types,
and they do not promise an expression normal form or executable IR.

### Examples

From `cornerstone/Shiba30` with `shiba` on `PATH`:

```sh
printf '%s\n' '_Bool flag;' |
  shiba --lua-stage transform stages/canonicalize.lua

printf '%s\n' 'int f(int x) { for (;;) if (((x))) return x; }' |
  shiba --target graph \
    --lua-stage analyze stages/verify.lua \
    --lua-stage transform stages/elaborate.lua \
    --lua-stage adapt stages/lower.lua
```

In the second example the loop's `test` edge points to `literal.number` with
text `"1"`. The conditional's `condition` edge points directly to `expr.name`
with text `"x"`.
