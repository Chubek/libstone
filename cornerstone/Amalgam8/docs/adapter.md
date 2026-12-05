# Amalgam8 as a language adapter

This document is the **normative contract** for the `targets/` and `SDK/`
subsystems. Everything produced by the catalog, SDK and target workers must
conform to it. It is intentionally precise: several independent authors fill
the data files, and the SDK engine must be able to consume all of them without
special cases.

## 1. What "adapter" means

The core Amalgam8 compiler (`Amalgam8Base.hpp` and friends) lowers the staged
S-expression DSL to a typed `Unit` (`Contracts.hpp` struct `Unit`) and emits a
C11 header / C++ CLI via `Emitter.hpp`. The adapter does **not** modify that
core. Instead it introduces:

- **AMIR** — a portable JSON serialization of `Unit` (the lingua franca).
- **target descriptions** (`targets/*.t`) — declarative syntax tables that say
  how each AMIR node kind is spelled in one target language.
- **paradigm interfaces** (`targets/ti/*.ti`) — descriptions of a computing
  paradigm (imperative, functional, dataflow, categorical, combinatory) that a
  target subscribes to; they document and validate the lowering strategy.
- **the SDK** (`SDK/`) — a standalone Python package that loads AMIR + a target
  + its paradigm and emits source in that language, plus a small `.am8` subset
  front-end so the whole pipeline is demonstrable end to end.

Flow:

```
.am8 (subset) --[SDK front-end]--> AMIR (.amir.json)
                                      |
            +-------------------------+--------------------------+
            v                         v                          v
   targets/C.t + ti/imperative.ti   targets/OCaml.t + ti/functional.ti   ...
            |                         |                          |
            +-------------------------+--------------------------+
                                      v
                        SDK engine (template renderer)
                                      v
                     source in C / C++ / Python / Java / SML / OCaml / Crystal
```

AMIR mirrors the C++ `Unit`/`Decl`/`Stmt`/`Expr`/`Type` structs 1:1, so a future
`--emit-amir` switch on the core compiler is a mechanical serialization (see
`SDK/docs/AMIR.md`). No core change is required for the adapter to work.

## 2. AMIR (`.amir.json`) — portable IR

A single JSON object. All node kinds use the spellings below (note `return` and
`enum`, which map to the C++ `return_` / `enum_`):

```
{
  "amir": "1.0",
  "name": "minimal",                     // Unit.name (library/module name)
  "mode": "api",                         // "api" | "cli"
  "entry": "minimal_answer",             // or null; Unit.entry.text (raw ignored)
  "dependencies": [ ... ],               // see below (informational)
  "declarations": [ <Decl>, ... ]
}
```

`<Dependency>`: `{"name","header","context","kind","conditions"}` — all strings.

`<Decl>`:
```
{
  "kind": "constant|alias|record|enum|function|variable|external|raw_c|raw_cpp",
  "name": "...",
  "type": <Type> | null,
  "parameters": [ <Parameter>, ... ],   // function params / record fields
  "enumerators": [ {"name":"...", "value": <Expr>|null}, ... ],
  "initializer": <Expr> | null,
  "body": <Stmt> | null,
  "raw": "...",
  "exported": true
}
```

`<Type>`:
```
{
  "kind": "named|pointer|array|function|opaque",
  "name": "int" | "<opaque spelling>",
  "is_const": false, "is_volatile": false,
  "extent": 0,                            // array length
  "children": [ <Type>, ... ]            // pointer/array: 1; function: result + params
}
```

`<Parameter>`: `{"type": <Type>, "name": "..."}`.

`<Stmt>`:
```
{
  "kind": "block|local|assign|branch|loop|return|expression|opaque",
  "text": "...",                         // local name / opaque source
  "type": <Type> | null,                // local's type
  "expressions": [ <Expr>, ... ],
  "children": [ <Stmt>, ... ]           // block children; branch: then[,else]; loop: body
}
```

`<Expr>`:
```
{
  "kind": "name|number|string|call|unary|binary|field|ptr_field|index|opaque",
  "text": "...",                        // identifier, literal, operator, field, callee, raw
  "children": [ <Expr>, ... ]
}
```

Operator spellings in `Expr.text` for `unary`/`binary` use the DSL spellings
(`+ - * / % == != < > <= >= && || & | ^ ! ~ << >>`); the target's `operators`
table maps them to the target's spelling.

A complete, valid AMIR fixture lives at `SDK/examples/minimal.amir.json`.

## 3. Target description (`targets/*.t`)

Each `.t` file is a **JSON object** validated by `targets/target.schema.json@v1`.
It is pure data: no code. Top-level fields:

| field | type | meaning |
| --- | --- | --- |
| `id` | string | stable id, equals the **exact** `.t` file stem (case-sensitive): `C`, `C++`, `Python`, `Java`, `SML`, `OCaml`, `Crystal` |
| `schema` | integer | always `1` |
| `display` | string | human name, e.g. `"Python 3"` |
| `paradigm` | string | id of a `ti/*.ti` file (without `.ti`) |
| `hints` | string[] | optional extra paradigm ids consulted for lowering guidance |
| `extension` | string | output file extension, e.g. `".py"` |
| `kind` | string | `"compiled"` or `"interpreted"` |
| `identifier` | object | `{ "style": "verbatim\|snake_case\|lowerCamel\|UpperCamel", "reserved": [..], "escape": "suffix_underscore\|prefix", "prefix": "" }` |
| `operators` | object | DSL operator spelling -> target spelling (string) |
| `literals` | object | `{ "true", "false", "null" }` strings |
| `types` | object | see 3.2 |
| `format` | object | see 3.3 |
| `declarations` | object | kind -> template (see 3.1), one per DeclKind |
| `statements` | object | kind -> template, one per StmtKind |
| `expressions` | object | kind -> template, one per ExprKind |
| `preamble` | string | file-level prologue template (`{name}`, `{nl}` available) |
| `postamble` | string | file-level epilogue template |
| `entry` | string | CLI `main` template for `mode=="cli"`; `{text}` = entry name, `{nl}` available |
| `notes` | string[] | optional author notes |

### 3.1 Template contract (READ CAREFULLY)

Templates are Python `str.format`-style strings. Placeholders are `{key}`.
Literal braces are written `{lbrace}` and `{rbrace}` (the engine supplies them
as single-character strings), never `{{`/`}}`. The engine calls
`template.format_map(ctx)` with a `defaultdict(str)`: **any** key not set for the
current node renders as the empty string, so a template never raises on a
missing key. The SDK's validator still checks that every placeholder used is
one of the `KNOWN_KEYS` below (so typos are caught at validation time).

`KNOWN_KEYS` — the complete set of placeholders (all are always present, with
`""` as the default via a `defaultdict(str)`):
```
name, NAME, text, value, type, ret, params, fields, cases, init, body, raw,
signature, indent, nl, sep, prefix, op, lhs, rhs, operand, callee, args,
target, field, index, cond, then, else, items, statements, exprs, expr0,
expr1, member, ptr_member, true_lit, false_lit, null_lit, comment,
lbrace, rbrace, block_open, block_close, block_colon, else_kw, inner, extent
```

(`inner` and `extent` are used only inside `types.*` templates.)

`NAME` = `Unit.name.upper()` (handy for C include guards). `block_open`,
`block_close`, `block_colon`, `else_kw` are taken verbatim from `format`.
`lbrace`/`rbrace` are the literal characters `{`/`}`.

Meaning of each key (engine computes these before substitution):

- `name` — sanitized identifier for `Decl.name` / `Stmt.text` (local name).
- `text`, `value` — the node's text; for `string` expressions both hold the
  **escaped** content (backslash, double-quote, newline escaped C-style); for
  `number` the literal; for everything else the raw `.text`.
- `type` — rendered `Decl.type` / `Stmt.type` (see 3.2), else `""`.
- `ret` — rendered function result type.
- `params` — parameters rendered with the `declarations.param` template
  (`{type}`, `{name}`) joined by `format.param_sep`.
- `fields` — record fields rendered with `declarations.field` joined by
  `format.field_sep`.
- `cases` — enumerators rendered with `declarations.enumerator` (`{name}`,
  `{value}`; empty `{value}` when the enumerator has no value) joined by
  `format.case_sep`.
- `init` — `format.init_prefix + <rendered initializer>` when the node has an
  initializer/enumerator value, else `""`. (The prefix is baked in, so a
  `local` template is just `{indent}{type} {name}{init}{sep}`.)
- `expr0` — for **decls** this is the rendered initializer (or `""`); for
  **stmts/exprs** it is the first rendered expression. So a `constant` template
  can be `#define {name} ({expr0})` while `return` uses `return {expr0}`.
- `body` — for a function, the **fully rendered** `body` statement (which is a
  `block`, so it already contains its braces/colon); for a `loop`, the fully
  rendered child[0] block. `then`/`else`/`body`/`items` all hold rendered child
  statements, never raw expressions.
- `raw` — `Decl.raw` / opaque `Stmt.text`, else `""`.
- `signature` — `name(params)` string (function), else `""`.
- `indent` — current indentation string (one `format.indent` per level).
- `nl` — newline `\n`.
- `sep` — `format.statement_end` (e.g. `";"`).
- `prefix` — `format.decl_prefix` (e.g. `"static inline "`).
- `op` — `operators[expr.text]` (or `expr.text` if unmapped).
- `lhs`, `rhs` — rendered `child[0]`, `child[1]` for `binary`; `operand` =
  `child[0]` for `unary`; `lhs` also = `child[0]` for `unary`.
- `callee` — `expr.text` for `call`.
- `args` — call children rendered, joined by `format.arg_sep`.
- `target` — `child[0]` rendered for `field`/`ptr_field`/`index`/`assign`.
- `field` — `expr.text` for `field`/`ptr_field`.
- `index` — `child[1]` rendered for `index`.
- `cond`, `then`, `else` — for `branch`: expression[0], child[0], child[1];
  for `loop`: `cond` = expression[0], `body` = child[0].
- `items`, `statements` — for `block`/`branch`/`loop`: rendered child statements
  joined by `format.stmt_sep` (with `indent` applied to each line).
- `exprs`, `expr0`, `expr1` — all / first / second rendered expressions.
- `member`, `ptr_member` — `format.member` / `format.ptr_member`.
- `true_lit`, `false_lit`, `null_lit` — from `literals`.
- `comment` — `format.comment` (line comment marker).
- `lbrace`, `rbrace` — literal `{` and `}`.

`declarations.param`, `declarations.field`, `declarations.enumerator` are three
extra template keys inside the `declarations` object (besides the nine DeclKind
keys). They use `{type}`, `{name}`, `{value}` as described.

**Required template keys:**
- `declarations`: `constant, alias, record, enum, function, variable,
  external, raw_c, raw_cpp, param, field, enumerator`.
- `statements`: `block, local, assign, branch, loop, return, expression, opaque`.
- `expressions`: `name, number, string, call, unary, binary, field, ptr_field,
  index, opaque`.

### 3.2 `types` object

```
"types": {
  "named": { "int":"i32", "bool":"bool", ... },  // C primitive -> target spelling
  "pointer":  "{inner}*",        // template; {inner} = rendered child type
  "array":    "{inner}[{extent}]",
  "function": "{ret}({params})", // {ret}=result type, {params}=joined param types
  "opaque":   "{name}",
  "default":  "{name}",          // named types not found in `named`
  "qualifiers": { "const": "const ", "volatile": "volatile " }
}
```
`render_type`: for `named`, if `name` is a key in `types.named`, use that string;
otherwise `types.default` with `{name}`. Qualifiers are prepended from
`types.qualifiers` when `is_const`/`is_volatile`. For `pointer`/`array`/
`function`/`opaque` the matching template is rendered with `inner`/`extent`/
`ret`/`params`/`name`. Unknown keys fall back to `""`.

### 3.3 `format` object

```
"format": {
  "indent": "    ",          // one level
  "statement_end": ";",
  "param_sep": ", ",
  "arg_sep": ", ",
  "field_sep": "\n",
  "case_sep": ",\n",
  "stmt_sep": "\n",
  "decl_sep": "\n",
  "comment": "//",
  "decl_prefix": "static inline ",
  "init_prefix": " = ",
  "else_kw": "else",
  "member": ".",
  "ptr_member": "->",
  "block_open": "{",
  "block_close": "}",
  "block_colon": ""          // ":" for Python / Crystal / Ruby-style languages
}
```

### 3.4 (control-flow) How the engine composes blocks

`render_stmt(node, level)` returns a string with **no trailing newline**;
callers join statements with `format.stmt_sep`. `indent(level)` is
`format.indent * level`.

- **block**: `items = format.stmt_sep.join(render_stmt(child, level+1) ...)`.
  The `statements.block` template is then rendered with `indent` = indent(level),
  `items`, plus `block_open`/`block_close`/`block_colon`/`lbrace`/`rbrace`/`nl`.
  A brace target uses e.g.
  `"{block_open}{nl}{items}{nl}{indent}{block_close}{block_colon}"`; a colon
  target (empty `block_open`) uses `"{block_colon}{nl}{items}"`.
- **branch**: `cond = render_expr(expressions[0])`; `then` =
  `render_stmt(children[0], level)` (a full block); `else` = `""` when there is
  no second child, otherwise the engine builds it from `format.else_kw`:
  - brace targets (`block_open` non-empty): `" " + else_kw + " " + render_stmt(children[1], level)`
  - colon targets: `"\n" + indent(level) + else_kw + render_stmt(children[1], level)`
  The `statements.branch` template is e.g. `"{indent}if ({cond}) {then}{else}"`
  (brace) or `"{indent}if {cond}{then}{else}"` (colon).
- **loop**: `cond = render_expr(expressions[0])`; `body` =
  `render_stmt(children[0], level)`; template e.g.
  `"{indent}while ({cond}) {body}"`.

Because `then`/`else`/`body` are already-rendered blocks, a function template
is simply `"{prefix}{ret} {signature} {body}"`. The engine decides brace vs.
colon solely from `format.block_open`, so no per-language logic is hardcoded.

### 3.5 Identifier sanitization

`identifier.style`: `verbatim` keeps the AMIR name; `snake_case` converts
`UpperCamel`/`kebab` to `snake_case`; `lowerCamel` / `UpperCamel` convert to
those cases. If the result is in `identifier.reserved`, apply `escape`
(`suffix_underscore` appends `_`, `prefix` prepends `identifier.prefix`).

## 4. Paradigm interface (`targets/ti/*.ti`)

JSON object:

```
{
  "id": "imperative",              // equals file stem
  "display": "Imperative",
  "description": "...",
  "evaluation": "strict",          // strict | lazy | symbolic | dataflow
  "state_model": "mutable-store",  // mutable-store | immutable-bindings | ssa | cells | morphisms | combinators
  "control": {
     "iteration": "native",        // native | recursion | fold | combinator | dataflow-graph | composition
     "conditional": "native",     // native | expression | pattern-match | guard
     "return": "native",          // native | tail-expression | continuation
     "assignment": "native"       // native | binding | single-assignment
  },
  "expressible": ["block","local","assign","branch","loop","return","expression","opaque", ...ExprKinds...],
  "lowering_notes": ["..."],
  "required_hints": []
}
```

The five paradigms are: `imperative`, `functional`, `dataflow`, `category`,
`comblogic`. `control` documents the strategy the subscribed targets follow;
`expressible` lists node kinds the paradigm handles natively. The engine is
template-driven (so a target's templates realize the strategy), while the SDK
`validate` step checks that each target's `paradigm`/`hints` reference real
`.ti` files and that the shapes are well formed. Every target must reference a
paradigm that exists.

## 5. SDK public API (`import am8sdk`)

The package lives at `SDK/am8sdk/`. Public names (all importable from the
top-level package):

- `load_amir(path_or_obj) -> dict` — read + structurally validate an AMIR object.
- `parse_am8(source: str) -> dict` — parse the documented `.am8` subset into AMIR.
- `default_targets_dir() -> pathlib.Path` — resolves `../targets` from the package.
- `load_target(targets_dir, id) -> Target` — load `<id>.t`, validate against schema.
- `list_targets(targets_dir) -> list[str]` — sorted ids of `*.t` files.
- `load_paradigm(targets_dir, id) -> Paradigm` — load `ti/<id>.ti`.
- `list_paradigms(targets_dir) -> list[str]`.
- `validate_target(obj, schema) -> list[str]` — return human-readable problems (empty = ok); checks required fields, template key whitelist (`KNOWN_KEYS`), `operators`, template completeness.
- `validate_paradigm(obj) -> list[str]`.
- `validate_all(targets_dir, schema_path) -> dict` — validate every `.t`/`.ti`, ensure paradigm/hint references resolve; returns `{"targets": [...], "paradigms": [...], "problems": [...]}`.
- `adapt(amir: dict, target: Target, paradigm: Paradigm) -> str` — render source.
- `adapt_file(amir_path, targets_dir, target_id, out_path=None) -> str`.

`Target` and `Paradigm` are thin wrappers exposing `.data` (the parsed dict) and
`.id`. `adapt` must render every declaration in AMIR order (joined by
`format.decl_sep`), wrapped with `preamble` and `postamble`, and append the
`entry` template when `mode == "cli"`.

CLI (`python -m am8sdk`):
- `validate [--targets DIR] [--schema PATH]` — run `validate_all`, print a
  summary, exit non-zero on any problem.
- `targets [--targets DIR]` — list target ids + display + paradigm.
- `adapt --target ID [--from-am8] INPUT [-o OUT] [--targets DIR]` — with
  `--from-am8`, INPUT is `.am8` source (parsed), otherwise AMIR JSON; writes to
  OUT or prints to stdout.

## 6. `.am8` subset front-end (SDK)

`parse_am8` implements a **documented subset** (no staging, macros, imports or
native forms): a single `(library NAME FORM...)` with forms `type`, `record`,
`enum`, `fn`, `var`, `extern`, `def`, `c`, `cpp`, `cli`. Types use the structured
spellings; statements `block/let/set/if/while/return/expr/raw`; expressions use
numbers, quoted strings, names and prefix operators `(op ...)`, `(call NAME ...)`,
`(field ...)`, `(index ...)`. It reads S-expressions with `;`-comments and
double-quoted atoms (matching the core DSL). Its output is an AMIR dict. See
`SDK/docs/AMIR.md` for the exact accepted forms and `SDK/examples/*.am8` for
fixtures. Full-fidelity parsing (the staged core) is explicitly out of scope.

## 7. Consistency rules for authors

- All `.t` files MUST be valid JSON and use **only** `KNOWN_KEYS` placeholders.
- All `.t` files MUST provide every required template key (3.1).
- A `.t` `paradigm` (and any `hints`) MUST name an existing `ti/*.ti`.
- `id` MUST equal the file stem; `schema` MUST be `1`.
- Catalog `.tsv`/`.inc` rules live in `docs/catalog.md`; the uniform `.inc`
  format is generated by `tools/catalog_index.py` — do not hand-edit `.inc`.
- Nothing in `targets/`, `SDK/` or `catalog/` may require changes to the core
  `.hpp`/`.cpp` compiler files. The adapter is additive.
