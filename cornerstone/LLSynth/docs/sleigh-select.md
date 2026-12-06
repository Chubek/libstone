# Instruction selection with `std.SleighSelect`

`std.SleighSelect` turns a typed expression tree into a sequence of SLEIGH
instructions. It reads a Ghidra SLEIGH specification (through
[`std.Sleigh`](sleigh.md)), derives candidate selection rules from constructor
p-code, expands selection macros, covers the tree with the cheapest rules by
bottom-up dynamic programming (BURS), and emits the chosen instruction
sequence with its cost.

It selects **instruction sequences**. It does not allocate registers, schedule
instructions, or execute p-code. A tile that consumes a computed operand
renders that operand as its S-expression (there is no temporary register
allocator); string placeholders for the destination come from the tree's
`assign` wrapper.

```text
.language "SleighSelectDemo"
.import std.SleighSelect as SELECT
.skip /[\r\n]+/
.token TREE: String = /[^\r\n]+/
.rule Start
'syntax: tree:TREE EOF
'semantics:
let result = SELECT:select("", "", "", "", $tree,
    "(rules (rule add-imm cost=1 match=(add $x (const $k)) emit=(ADDI $x $k) assembly=\"addi {x}, {k}\"))");
print(result);
return result;
.end
```

## API

All calls take and return `String`. A failed call returns the empty string and
records a diagnostic; the wrapper then raises `!Select` with the message
prefixed by `SLEIGH selection: `. Use `llsynth_sleigh_error()` from C or
`SELECT:version()` for the companion version (`1.0.0`).

| Call | Result |
| --- | --- |
| `SELECT:select(specSource, filename, includePaths, defines, tree, rules)` | Select instructions for `tree`; derive rules from `specSource` when `rules` is empty. |
| `SELECT:selectFile(path, includePaths, defines, tree, rules)` | As above, reading the specification from `path`. |
| `SELECT:deriveRules(path, includePaths, defines)` | Return candidate rules derived from the specification as JSON, with a `skipped` list. |
| `SELECT:version()` | Companion version string. |

`includePaths` is a colon- or newline-separated list of directories and
`defines` is a newline-separated list of `NAME=VALUE` entries, exactly as for
`std.Sleigh`. `filename` participates in include resolution and diagnostics;
pass `""` for inline text.

**Rule precedence.** If `rules` is non-empty, it is used as given and the
specification is not consulted. If it is empty, blank, `derive`, or
`(derive)`, rules are derived from the specification. When `selectFile` is
used with empty rules the specification must exist; `select` needs a
non-empty `specSource`.

## S-expression grammar

Everything is an S-expression. `;` starts a comment. Strings use `"..."` with
`\n`, `\r`, `\t`, `\"`, `\\`, and `\0` escapes. Integers are decimal, `0x`,
`0b`, or `0o` with an optional sign. Symbols are any other atom. A leading `:`
on an operator is ignored, and these aliases denote the same operator:
`add`/`+`, `sub`/`-`, `mul`/`*`, `div`/`/`, `rem`/`%`, `and`/`&`, `or`/`|`,
`xor`/`^`, `not`/`~`, `shl`/`<<`, `shr`/`>>`, `eq`/`==`, `ne`/`!=`,
`lt`/`<`, `le`/`<=`, `gt`/`>`, `ge`/`>=`, plus `+%`, `-%`, `*%` for modular
forms. Names are compared case-insensitively for matching; emitted names are
never rewritten.

### Trees

```text
(add (load (add base (const 4))) (const 3))
(assign dst (add (add dst (const 1)) (const 2)))
```

* `(op arg ...)` is an operator node.
* `$name` in a *rule* is a pattern variable; in a tree it is a literal value.
* `123` and `(const 123)` are the same constant.
* A bare symbol (`dst`, `x1`) is an identifier leaf.
* A tree is a single top-level form. If it is `(assign DEST EXPR)`, the
  destination is bound for assembly placeholders (`{dst}`, `{dest}`, and the
  derived rule's destination operand name) and `EXPR` is covered. `assign` is
  only recognised at the root.

### Rules

```text
(rules
  (rule add-rr  cost=1 match=(add $a $b) emit=(ADD $a $b) assembly="add {a}, {b}")
  (rule add-imm cost=1 match=(add $x (const $k)) emit=(ADDI $x $k)
        assembly="addi {x}, {k}" where=(signed $k 12))
  (rule load    cost=3 match=(load (add $b (const $k))) emit=(LW $b $k)
        assembly="lw {b}, {k}" where=(unsigned $k 12)))
```

A rule is `(rule NAME key=value ...)`. Keys:

| Key | Meaning |
| --- | --- |
| `match` | Match pattern (required). `macro=` and `expand=` are aliases. |
| `cost` | Non-negative integer tile cost, default `1`. |
| `emit` | Instruction node, or `(seq INST ...)` for several instructions, or `none` for a rule that only consumes a subtree. Default `none`. |
| `assembly` | Output template. `{name}` substitutes a pattern variable, `{dst}`/`{dest}` the `assign` destination, `{{`/`}}` emit literal braces. Empty means "synthesize from the emit node". |
| `where` | Predicate, repeatable; all must hold. |
| `table` | Optional SLEIGH table name copied into the output. |
| `dest` | Placeholder name that receives the `assign` destination. |
| `lenient` | When true, an unbound placeholder renders as its own name instead of failing. |
| `encoding-bits` | Informational encoded size; `cost` is not derived from it. |

`(rule ...)` forms may also appear at the top level, as may a bare list of
them. Unknown keys are errors.

### Macros

```text
(macros
  (macro inc (inc $x) (add $x (const 1)))
  (macro scale2 (scale $x $n) (shl $x $n)))
```

Macros are rewrite aliases applied before selection. Both
`(macro NAME PATTERN REPLACEMENT)` and `(macro NAME match=(...) replace=(...))`
are accepted. Expansion is bottom-up and deterministic: the first macro in
declaration order that matches a node is applied, its children are expanded,
and the loop repeats. A rewrite that produces the previous tree (or a tree
already seen at that node) stops with a `macro cycle detected` note. A node
that keeps rewriting fails with a limit diagnostic: at most `macro-limit`
rewrites per node (default 64), at most `macro-depth` nested expansions
(default 512), and a global budget of `max(4096, macro-limit * 64)` rewrites.

Rule `match` patterns are macro-expanded too, so a rule may be written in
terms of an alias. A macro invoked in a tree is thus expanded both directly
and inside patterns.

### Options

```text
(options macro-limit=64 macro-depth=512 max-rules=100000)
```

`max-rules` bounds the parsed rule count.

### `where` predicates

| Predicate | Meaning |
| --- | --- |
| `(signed V N)` | `V` is a constant in `[-2^(N-1), 2^(N-1)-1]`; `N` in `1..64`. |
| `(unsigned V N)` | `V` is a constant in `[0, 2^N-1]`; a width of 63 or more requires `V >= 0`. |
| `(const V)` | `V` is a constant. |
| `(< A B)`, `(<= A B)`, `(> A B)`, `(>= A B)`, `(== A B)`, `(!= A B)` | Integer comparison of two constants. |
| `(not P)`, `(and P Q ...)`, `(or P Q ...)` | Boolean combinators. |

A value is a constant when it is an integer, a `(const N)` node, or a pattern
variable bound to one. A range or comparison over a non-constant value is
false rather than an error. Unknown predicate names and wrong arities are
rejected when the rule is read, even if another rule would win.

## Matching and BURS

Matching a pattern against a tree node:

* `$name` binds any subtree. In a rule pattern that subtree must itself be
  covered by other tiles, and its cost is added. In a macro pattern it is
  simply bound.
* `123` and `(const $k)` require a constant; `$k` binds the integer value and
  the constant is **folded** into the tile, so no separate `li` tile is
  emitted for it.
* An identifier leaf pattern matches the same identifier leaf.
* An operator pattern matches the same operator (after aliases) with the same
  arity, and its children are matched structurally.
* A variable repeated in one pattern must bind structurally equal subtrees.
  Each occurrence contributes that subtree's cost, so repeated variables are
  best avoided in cost-sensitive patterns.

Costs are summed over tiles. The covering is a memoized post-order dynamic
program: for each node, every rule whose pattern matches is tried with the
already-computed cheapest cover of each variable subtree, and the cheapest
result is kept. Ties are broken by rule name (lexical), then by source order,
so the result is deterministic. Bare identifier leaves are implicitly
coverable at cost zero (they are operands already in registers); integer
leaves are not, so materializing a constant needs an explicit `(const $k)`
rule such as `li`.

Emission walks the chosen tiles in pattern-variable order, so an operand's
tile is emitted before the tile that uses it. A `seq` emit produces several
instructions for one tile cost.

If a node cannot be covered, the query fails with the root candidates and the
reason for each, plus the deepest uncovered node and its path:

```text
no selection for (add (const 5) (const 9)) at root; candidates:
  add-imm: no rule covers (const 5)
  deepest uncovered node: (const 5) at root.args[0]
```

## Derived rules

`deriveRules` and `select` with empty rules inspect every constructor in
`Spec::constructors` (including constructors nested in `with` blocks). A
constructor contributes a rule when its p-code body is **exactly one**
statement that is:

* an assignment (`rd = expr;`) whose target is not a memory dereference, or
* an export (`export expr;`).

`expr` must be a pure tree built from integers, identifiers, unary
`- ~ ! f-`, and binary `+ - * / % << >> & | ^ == != < <= > >= && || f+ f- f*
f/`. Everything else is listed in `skipped` with a reason: multiple
statements, locals, control flow, memory access, macro or p-code-op calls,
sized or bit-range expressions, labels, plain copies (`rd = rs1;`), bare
symbols (subtable constructors such as register decoders), `unimpl`, and
duplicates.

For a derived rule:

* the match pattern is the p-code expression tree. Identifier operands that
  are attached to registers (`attach variables`) become `$variables`; an
  operand that is a token field and not a register, or that names a subtable
  whose constructor only reshapes encoded fields (the RISC-V `immI` subtable,
  for instance), becomes `(const $name)`, so immediate leaves fold; other
  identifiers stay literal leaves (registers such as `sp`).
* `emit` is `(mnemonic operand ...)`, `table` is the constructor table, and
  `assembly` is the display text with operand names replaced by `{name}`.
* `cost` is the encoded size in bytes: the sum of the distinct token widths
  the constructor's pattern constrains, rounded up, or `1` when no token is
  identifiable. `encodingBits` reports the raw bit sum.
* The assignment target operand (for example `rd` in `rd = rs1 + rs2`) becomes
  the rule's `destination`, so `{rd}` renders the `assign` destination. When
  the tree has no `assign` wrapper, derived rules use `lenient` placeholders,
  so `{rd}` renders as `rd`.

Because cost comes from encoded size, two constructors of the same width tie;
the rule name then decides. Provide explicit rules (or narrower derived
patterns) when a particular choice matters.

## JSON output

`select`/`selectFile` return:

```json
{
  "format": "llsynth-sleigh-selection",
  "version": 1,
  "tree": "(assign r0 (add (shl a (const 2)) (const 3)))",
  "expanded": "(add (shl a (const 2)) (const 3))",
  "destination": "r0",
  "cost": 2,
  "instructions": [
    {"rule": "shl-imm", "constructor": "SHLI", "assembly": "shli a, 2",
     "table": "", "cost": 1, "pattern": "(shl $x (const $k))"},
    {"rule": "add-imm", "constructor": "ADDI",
     "assembly": "addi (shl a (const 2)), 3", "table": "", "cost": 1,
     "pattern": "(add $x (const $k))"}
  ],
  "emitted": "shli a, 2\naddi (shl a (const 2)), 3",
  "macros": {"rewrites": 0, "notes": []}
}
```

`expanded` is the canonical tree after macro rewriting; `destination` is
present only for an `assign` root; `emitted` joins the non-empty `assembly`
strings with newlines. `instructions[].cost` is the tile cost, so a `seq` tile
repeats it.

`deriveRules` returns:

```json
{
  "format": "llsynth-sleigh-selection",
  "version": 1,
  "file": "demo.slaspec",
  "constructors": 5,
  "rules": [
    {"name": "add", "pattern": "(+ $rs1 $rs2)", "emit": "(add $rd $rs1 $rs2)",
     "constructor": "add", "assembly": "add {rd}, {rs1}, {rs2}", "table": "",
     "cost": 4, "encodingBits": 32, "destination": "rd", "derived": true}
  ],
  "skipped": [
    {"constructor": "lw rd, rs1, imm", "mnemonic": "lw",
     "reason": "memory access is not a pure tree operation"}
  ]
}
```

## Limits and diagnostics

* Inputs are read fully into memory; there is no fixed size cap.
* S-expression nesting is limited to 200 levels.
* Macro expansion is bounded as described above.
* A malformed tree, an unknown predicate, an unbound placeholder, an
  unsatisfiable `where`, or an uncovered node all fail with a message; nothing
  is silently approximated.
* Comparison and `unsigned` predicates treat values as signed 64-bit
  integers.

## Build and test

```sh
cmake -S cornerstone/LLSynth/stdlib/SleighSelect -B build/llsynth-sleigh-select
cmake --build build/llsynth-sleigh-select --target llsynth_sleigh_select --parallel
```

Configuring the whole native project builds it after `Sleigh`, producing
`build/llsynth-native/lib/libllsynth_sleigh_select.so`; disable it with
`-DLLSYNTH_BUILD_SLEIGHSELECT=OFF`.

```sh
cmake -S cornerstone/LLSynth -B build/llsynth-native
cmake --build build/llsynth-native --target llsynth_sleigh_select --parallel
```

Python tools load `libllsynth_sleigh_select.so` (and, through it,
`libllsynth_sleigh.so`) from `LLSYNTH_LIBRARY_PATH` or the platform loader
path:

```sh
LLSYNTH_LIBRARY_PATH="$PWD/build/llsynth-native/lib" python3 tool.py
```

C tools include `SleighSelectApi.h` and link the shared library:

```c
#include <stdio.h>
#include "SleighSelectApi.h"

int main(void) {
    const char *json = llsynth_sleigh_select_file(
        "demo.slaspec", "", "", "(add (const 1) (const 2))", "");
    if (!*json) {
        fprintf(stderr, "%s\n", llsynth_sleigh_error());
        return 1;
    }
    fputs(json, stdout);
    return 0;
}
```

```sh
cc -std=c11 demo.c -I cornerstone/LLSynth/stdlib/SleighSelect/include \
  -L build/llsynth-sleigh-select -lllsynth_sleigh_select -o demo
```

Run the focused tests against a built companion:

```sh
LLSYNTH_SLEIGHSELECT_LIBDIR="$PWD/build/llsynth-sleigh-select" \
  python3 cornerstone/LLSynth/tests/stdlib/test_sleigh_select.py
```

The test skips unless `LLSYNTH_SLEIGHSELECT_LIBDIR` (or
`LLSYNTH_NATIVE_LIBDIR`) names a directory containing
`libllsynth_sleigh_select.so`.
