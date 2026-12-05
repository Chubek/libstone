# Authoring targets and paradigms

A **target** (`targets/*.t`) is pure data: a JSON object that says how each AMIR
node kind is spelled in one language. A **paradigm interface** (`targets/ti/*.ti`)
describes the computing paradigm a target subscribes to. Both are validated by
the SDK; neither contains code. The normative contract is
[`../../docs/adapter.md`](../../docs/adapter.md) §§3–4 and the JSON Schema
[`../../targets/target.schema.json@v1`](../../targets/target.schema.json@v1).

The easiest way to add a language is to **copy `targets/C.t`, keep every key, and
change the values**. `C.t` is the fully worked reference.

## Top-level fields of a `.t` file

`id` must equal the exact `.t` file stem (case-sensitive, e.g. `Python.t` →
`"id": "Python"`); `schema` must be `1`. A target's `paradigm` (and any `hints`)
must name a real `ti/*.ti` file.

| Field | Type | Meaning |
| --- | --- | --- |
| `id` | string | Stable id; equals the file stem. One of `C`, `C++`, `Python`, `Java`, `SML`, `OCaml`, `Crystal`. |
| `schema` | integer | Always `1`. |
| `display` | string | Human name, e.g. `"ISO C11 (header-only)"`. |
| `paradigm` | string | Id of a `ti/*.ti` (without `.ti`). |
| `hints` | string[] | Optional extra paradigm ids consulted for lowering guidance. |
| `extension` | string | Output file extension, e.g. `".py"` (must start with `.`). |
| `kind` | string | `"compiled"` or `"interpreted"`. |
| `identifier` | object | `{ "style": "verbatim\|snake_case\|lowerCamel\|UpperCamel", "reserved": [..], "escape": "suffix_underscore\|prefix", "prefix": "" }`. |
| `operators` | object | DSL operator spelling → target spelling (non-empty). |
| `literals` | object | `{ "true", "false", "null" }` strings. |
| `types` | object | Type rendering templates (see below). |
| `format` | object | Punctuation / layout settings (see below). |
| `declarations` | object | DeclKind → template (+ `param`/`field`/`enumerator`). |
| `statements` | object | StmtKind → template. |
| `expressions` | object | ExprKind → template. |
| `preamble` | string | File-level prologue template (`{name}`, `{NAME}`, `{nl}` available). |
| `postamble` | string | File-level epilogue template. |
| `entry` | string | CLI `main` template for `mode == "cli"`; `{text}` = entry name. |
| `notes` | string[] | Optional author notes. |

`id`, `schema`, `display`, `paradigm`, `extension`, `kind`, `identifier`,
`operators`, `literals`, `types`, `format`, `declarations`, `statements`,
`expressions`, `preamble`, `postamble`, `entry` are required; `hints` and `notes`
are optional.

### `types` object

```
"types": {
  "named":    { "int":"i32", ... },   // C primitive -> target spelling
  "pointer":  "{inner}*",             // {inner} = rendered child type
  "array":    "{inner}[{extent}]",    // {extent} = array length
  "function": "{ret}({params})",      // {ret} result, {params} joined param types
  "opaque":   "{name}",
  "default":  "{name}",               // named types not found in `named`
  "qualifiers": { "const": "const ", "volatile": "volatile " }
}
```

`Renderer.type()` prepends the qualifiers when `is_const`/`is_volatile` is set.
`inner`, `extent`, `ret`, `params`, `name` are the only placeholders used here.

### `format` object

```
"format": {
  "indent": "    ", "statement_end": ";", "param_sep": ", ", "arg_sep": ", ",
  "field_sep": "\n", "case_sep": ",\n", "stmt_sep": "\n", "decl_sep": "\n",
  "comment": "//", "decl_prefix": "static inline ", "init_prefix": " = ",
  "else_kw": "else", "member": ".", "ptr_member": "->",
  "block_open": "{", "block_close": "}", "block_colon": ""
}
```

`block_colon` is `":"` for Python / Crystal / Ruby-style (colon) languages.

## Required template keys

The validator (`validate_target`) requires one template per node kind, plus three
helper templates inside `declarations`:

- `declarations`: `constant, alias, record, enum, function, variable, external, raw_c, raw_cpp, param, field, enumerator`
- `statements`: `block, local, assign, branch, loop, return, expression, opaque`
- `expressions`: `name, number, string, call, unary, binary, field, ptr_field, index, opaque`

`param`/`field`/`enumerator` use `{type}`, `{name}`, `{value}`.

## Template contract

Templates are Python `str.format`-style strings with `{key}` placeholders.

- **Whitelist — `KNOWN_KEYS`.** Every placeholder must be one of these (the
  validator rejects unknown keys at validation time); all are always present and
  default to `""` via a `defaultdict(str)`, so an unset key renders as empty:

  ```
  name, NAME, text, value, type, ret, params, fields, cases, init, body, raw,
  signature, indent, nl, sep, prefix, op, lhs, rhs, operand, callee, args,
  target, field, index, cond, then, else, items, statements, exprs, expr0,
  expr1, member, ptr_member, true_lit, false_lit, null_lit, comment,
  lbrace, rbrace, block_open, block_close, block_colon, else_kw, inner, extent
  ```

  (`inner` and `extent` are used only inside `types.*` templates.)

- **Literal braces.** Write `{lbrace}` and `{rbrace}` (the engine supplies the
  single characters `{` / `}`); **never** `{{` / `}}`.
- **`init` includes the prefix.** `init` is `format.init_prefix + <rendered
  initializer>` (or `""`), so a `local` template is just
  `{indent}{type} {name}{init}{sep}`. Same for enumerators' `init`.
- **`expr0`** is the rendered initializer for declarations and the first rendered
  expression for statements/exprs — a `constant` template can be
  `#define {name} ({expr0})` while `return` uses `return {expr0}`.
- **Rendered blocks.** `then`, `else`, `body` and `items` hold **fully rendered
  child statements** (already wrapped in their block), never raw expressions. A
  function template is therefore simply `{prefix}{ret} {signature} {body}`.
- **Brace vs. colon via `format.block_open`.** The engine composes blocks from
  `block_open`/`block_close`/`block_colon` and decides brace- vs. colon-style
  `else` assembly solely from whether `format.block_open` is non-empty. Brace
  target (C): `block` = `"{block_open}{nl}{items}{nl}{indent}{block_close}{block_colon}"`,
  `branch` = `"{indent}if ({cond}) {then}{else}"`. Colon target (Python): `block_open`
  is empty, `block` = `"{block_colon}{nl}{items}"`, `branch` = `"{indent}if {cond}{then}{else}"`.
  No language-specific logic is hardcoded in `Renderer`.

`NAME` = `Unit.name.upper()` (handy for C include guards); `name`, `NAME`, `text`,
`value`, `type`, `ret`, `params`, `fields`, `cases`, `init`, `body`, `raw`,
`signature`, `indent`, `nl`, `sep`, `prefix`, `op`, `lhs`, `rhs`, `operand`,
`callee`, `args`, `target`, `field`, `index`, `cond`, `then`, `else`, `items`,
`statements`, `exprs`, `expr0`, `expr1`, `member`, `ptr_member`, `true_lit`,
`false_lit`, `null_lit`, `comment`, `lbrace`, `rbrace`, `block_open`,
`block_close`, `block_colon`, `else_kw`, `inner`, `extent` — see
[`../../docs/adapter.md`](../../docs/adapter.md) §3.1 for the precise meaning of
each.

## Paradigm interface shape (`ti/*.ti`)

```
{
  "id": "imperative",              // equals file stem
  "display": "Imperative / von Neumann",
  "description": "...",
  "evaluation": "strict",          // strict | lazy | symbolic | dataflow
  "state_model": "mutable-store",  // mutable-store | immutable-bindings | ssa | cells | morphisms | combinators
  "control": {
     "iteration": "native",        // native | recursion | fold | combinator | ...
     "conditional": "native",     // native | expression | pattern-match | guard
     "return": "native",          // native | tail-expression | continuation
     "assignment": "native"       // native | binding | single-assignment
  },
  "expressible": ["block","local","assign", ...],
  "lowering_notes": ["..."],
  "required_hints": []
}
```

The five paradigms are `imperative`, `functional`, `dataflow`, `category`,
`comblogic`. `control` documents the strategy subscribed targets follow;
`expressible` lists the node kinds the paradigm handles natively. The engine is
template-driven — a target's templates realize the strategy — while `validate`
checks that each target's `paradigm`/`hints` reference real `.ti` files and that
the shapes are well formed.

## Worked example (a few templates from `C.t`)

`C.t` is a brace target (`block_open = "{"`, `block_colon = ""`):

```json
{
  "declarations": {
    "function": "{prefix}{ret} {signature} {body}",
    "constant": "#define {name} ({expr0})",
    "enumerator": "    {name}{init}",
    "param": "{type} {name}"
  },
  "statements": {
    "block": "{block_open}{nl}{items}{nl}{indent}{block_close}{block_colon}",
    "local": "{indent}{type} {name}{init}{sep}",
    "branch": "{indent}if ({cond}) {then}{else}",
    "return": "{indent}return {expr0}{sep}"
  },
  "expressions": {
    "binary": "({lhs} {op} {rhs})",
    "call": "{callee}({args})",
    "string": "\"{value}\""
  },
  "preamble": "#ifndef AMALGAM8_{NAME}_HPP\n#define AMALGAM8_{NAME}_HPP\n",
  "postamble": "#endif /* AMALGAM8_{NAME}_HPP */\n"
}
```

Note how `record`/`enum` use `{lbrace}`/`{rbrace}`, and how `{init}`, `{body}`,
`{then}` and `{items}` are already-rendered fragments supplied by the engine.

## Validating your work

From the SDK directory, validate every `.t`/`.ti` file and their cross-references
(exits non-zero and prints problems to stderr on failure):

```sh
cd cornerstone/Amalgam8/SDK
python3 -m am8sdk validate
python3 -m am8sdk validate --schema ../targets/target.schema.json@v1
```

Or call the API directly:

```python
import am8sdk, json, pathlib

targets = am8sdk.default_targets_dir()
schema = json.loads((targets / "target.schema.json@v1").read_text())
obj = json.loads((targets / "MyLang.t").read_text())

# empty list == valid (stem must match the file name)
print(am8sdk.validate_target(obj, schema=schema, stem="MyLang") or "OK")

# whole-directory check including paradigm/hint references
print(am8sdk.validate_all(targets)["problems"] or "OK")
```

`validate_target(obj, schema=None, stem=None)` checks required fields, the
`KNOWN_KEYS` placeholder whitelist, operators, and template completeness. When
the optional `jsonschema` package is installed it additionally checks the JSON
Schema; without it the SDK's own checks are still fully sufficient.
