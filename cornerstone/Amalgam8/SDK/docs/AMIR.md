# AMIR — the Amalgam8 portable IR

AMIR (`.amir.json`) is a single JSON object: a portable serialization of the core
C++ `Unit` (see [`../../docs/adapter.md`](../../docs/adapter.md) §2). It is the
lingua franca of the SDK: `amir.py` loads and structurally validates it, and
`engine.Renderer` lowers it to a target language. AMIR mirrors
`Unit`/`Decl`/`Stmt`/`Expr`/`Type` 1:1, so a future `--emit-amir` on the core
compiler is a mechanical serialization.

This document gives the full schema, the exact node-kind enumerations, the
canonical `minimal.amir.json` fixture, and the documented `.am8` subset accepted
by `parse_am8`.

## Top-level object

```text
{
  "amir": "1.0",                 // version; must equal "1.0" (validate_amir checks)
  "name": "minimal",            // Unit.name (library/module name); required, non-empty
  "mode": "api",                // "api" | "cli"
  "entry": "minimal_answer",    // or null; Unit.entry.text (raw ignored)
  "dependencies": [ ... ],      // informational (see below)
  "declarations": [ <Decl>, ... ]
}
```

`validate_amir` requires `amir == "1.0"`, a non-empty `name`, `mode` in
`("api","cli")`, and a `declarations` list. `empty_amir(name="unit")` returns a
valid skeleton.

| Field | Type | Meaning |
| --- | --- | --- |
| `amir` | string | Version, always `"1.0"`. |
| `name` | string | Library/module name. `NAME` (its upper-case form) is available to templates for include guards. |
| `mode` | string | `"api"` or `"cli"`. When `"cli"`, `Renderer.adapt()` appends the target's `entry` template. |
| `entry` | string or null | Entry-point name for CLI mode. |
| `dependencies` | list of `<Dependency>` | Informational dependency records; not used by the renderer. |
| `declarations` | list of `<Decl>` | Ordered declarations. |

`<Dependency>`: `{"name", "header", "context", "kind", "conditions"}` — all
strings.

## Node kinds (exact enumerations)

These are the fixed sets defined in `amir.py` (`DECL_KINDS`, `STMT_KINDS`,
`EXPR_KINDS`, `TYPE_KINDS`). Note `return` and `enum` use the JSON spellings that
map to the C++ `return_` / `enum_`.

### DeclKind — `declarations[].kind`

| Kind | Meaning |
| --- | --- |
| `constant` | Object-like constant / macro (e.g. C `#define`). |
| `alias` | Type alias (`typedef`). |
| `record` | Struct / record; `parameters` are the fields. |
| `enum` | Enumeration; `enumerators` hold the members. |
| `function` | Function definition; `type` is the result, `parameters` the args, `body` the statement. |
| `variable` | Static object with a constant `initializer`. |
| `external` | External (C-linkage) function declaration. |
| `raw_c` | Opaque C source fragment (`raw`). |
| `raw_cpp` | Opaque C++ source fragment (`raw`). |

### StmtKind — `Stmt.kind`

| Kind | Meaning |
| --- | --- |
| `block` | Group of `children`; owns the braces/colon for the target. |
| `local` | Local declaration: `text` = name, `type`, optional initializer in `expressions[0]`. |
| `assign` | Assignment: `expressions[0]` = target, `expressions[1]` = value. |
| `branch` | If/else: `expressions[0]` = cond, `children[0]` = then, optional `children[1]` = else. |
| `loop` | While: `expressions[0]` = cond, `children[0]` = body. |
| `return` | Return: `expressions[0]` = value (optional). |
| `expression` | Expression statement: `expressions[0]`. |
| `opaque` | Raw statement source in `text`. |

### ExprKind — `Expr.kind`

| Kind | Meaning |
| --- | --- |
| `name` | Identifier (`text`). |
| `number` | Numeric literal (`text`). |
| `string` | String literal (`text`; escaped C-style by `escape_string` when rendered). |
| `call` | Function call: `text` = callee, `children` = arguments. |
| `unary` | Prefix unary op: `text` = operator, `children[0]` = operand. |
| `binary` | Binary op: `text` = operator, `children[0]` = lhs, `children[1]` = rhs. |
| `field` | Struct field access: `text` = field, `children[0]` = target. |
| `ptr_field` | Pointer field access: `text` = field, `children[0]` = target. |
| `index` | Array index: `children[0]` = target, `children[1]` = index. |
| `opaque` | Raw expression source in `text`. |

### TypeKind — `Type.kind`

| Kind | Meaning |
| --- | --- |
| `named` | Named/primitive type (`name`). |
| `pointer` | Pointer: `children[0]` is the pointee. |
| `array` | Array: `children[0]` element, `extent` length. |
| `function` | Function: `children[0]` result, `children[1:]` parameter types. |
| `opaque` | Opaque spelling in `name`. |

## Node shapes

`<Decl>` — every field is present in practice (some may be `null`/empty):

```text
{
  "kind": "constant|alias|record|enum|function|variable|external|raw_c|raw_cpp",
  "name": "...",
  "type": <Type> | null,
  "parameters": [ <Parameter>, ... ],      // function params / record fields
  "enumerators": [ {"name":"...", "value": <Expr>|null}, ... ],
  "initializer": <Expr> | null,
  "body": <Stmt> | null,
  "raw": "...",
  "exported": true
}
```

`<Type>`:

```text
{
  "kind": "named|pointer|array|function|opaque",
  "name": "int" | "<opaque spelling>",
  "is_const": false, "is_volatile": false,
  "extent": 0,                             // array length
  "children": [ <Type>, ... ]             // pointer/array: 1; function: result + params
}
```

`<Parameter>`: `{"type": <Type>, "name": "..."}`.

`<Stmt>`:

```text
{
  "kind": "block|local|assign|branch|loop|return|expression|opaque",
  "text": "...",                          // local name / opaque source
  "type": <Type> | null,                 // local's type
  "expressions": [ <Expr>, ... ],
  "children": [ <Stmt>, ... ]            // block children; branch: then[,else]; loop: body
}
```

`<Expr>`:

```text
{
  "kind": "name|number|string|call|unary|binary|field|ptr_field|index|opaque",
  "text": "...",                         // identifier, literal, operator, field, callee, raw
  "children": [ <Expr>, ... ]
}
```

Operator spellings in `Expr.text` for `unary`/`binary` use the DSL spellings
`+ - * / % == != < > <= >= && || & | ^ ! ~ << >>`; each target's `operators`
table maps them to that language's spelling.

## Canonical fixture — `minimal.amir.json`

The checked-in fixture (a single `int`-returning function) is:

```json
{
  "amir": "1.0",
  "name": "minimal",
  "mode": "api",
  "entry": null,
  "dependencies": [],
  "declarations": [
    {
      "kind": "function",
      "name": "minimal_answer",
      "type": { "kind": "named", "name": "int", "is_const": false, "is_volatile": false, "extent": 0, "children": [] },
      "parameters": [
        { "type": { "kind": "named", "name": "int", "is_const": false, "is_volatile": false, "extent": 0, "children": [] }, "name": "x" }
      ],
      "enumerators": [],
      "initializer": null,
      "body": {
        "kind": "block",
        "text": "",
        "type": null,
        "expressions": [],
        "children": [
          {
            "kind": "return",
            "text": "",
            "type": null,
            "expressions": [
              {
                "kind": "binary",
                "text": "+",
                "children": [
                  { "kind": "name", "text": "x", "children": [] },
                  { "kind": "number", "text": "40", "children": [] }
                ]
              }
            ],
            "children": []
          }
        ]
      },
      "raw": "",
      "exported": true
    }
  ]
}
```

Load it with `am8sdk.load_amir("examples/minimal.amir.json")`. `validate_amir`
recursively checks decl/type/stmt/expr kinds and returns a list of problems
(empty means valid); `load_amir` raises `AmirError` on any problem.

## The `.am8` subset front-end (`parse_am8`)

`parse_am8(source: str) -> dict` (in `parser.py`) implements a **deliberately
small** front-end so the whole pipeline is demonstrable end to end. It reads
S-expressions with `;` line comments and double-quoted atoms (C-style
backslash escapes for quotes, backslashes, newlines, carriage returns and tabs
are decoded by the tokenizer), matching the core DSL reader.

### Top level

Exactly one `(library NAME FORM...)` or `(module NAME FORM...)` per source. The
name becomes `AMIR.name`. A `(cli ENTRY)` form sets `mode = "cli"` and
`entry = ENTRY`; every other form becomes a declaration.

| Form | Produces |
| --- | --- |
| `(type NAME TYPE)` | `alias` decl |
| `(record NAME ((TYPE FIELD) ...))` | `record` decl (fields = `parameters`) |
| `(enum NAME (ITEM ...))` | `enum` decl; `ITEM` is `NAME` or `(NAME EXPR)` |
| `(fn TYPE NAME ((TYPE PARAM) ...) STMT)` | `function` decl |
| `(var TYPE NAME EXPR)` | `variable` decl |
| `(extern TYPE NAME ((TYPE PARAM) ...))` | `external` decl |
| `(def NAME EXPR)` | `constant` decl |
| `(c "source")`, `(cpp "source")` | `raw_c` / `raw_cpp` decl |
| `(cli ENTRY)` | sets `mode`/`entry` (not a declaration) |

### Structured types

| Spelling | Type kind |
| --- | --- |
| `int`, `bool`, `void`, named atoms | `named` |
| `"unsigned long"` (quoted compound scalar) | `named` |
| `"const char *"` (quoted legacy pointer) | `opaque` |
| `(ptr TYPE)` | `pointer` |
| `(const TYPE)` | inner with `is_const = true` |
| `(volatile TYPE)` | inner with `is_volatile = true` |
| `(array TYPE LENGTH)` | `array` with `extent` |
| `(function RESULT (TYPE ...))` | `function` (`children` = result + param types) |

### Statements

`(block STMT ...)`, `(let TYPE NAME [EXPR])`, `(set TARGET EXPR)`,
`(if EXPR STMT [ELSE])`, `(while EXPR STMT)`, `(return [EXPR])`,
`(expr EXPR)`, `(raw "C statement text")`.

### Expressions

Numbers (`^-?\d+$`), quoted strings, names, and prefix operators:

| Spelling | Expr kind |
| --- | --- |
| `(op ARG ...)` with `op` in the operator set | `unary` (1 arg) or `binary` (2 args) |
| `(call NAME ARG ...)` | `call` |
| `(string "text")` | `string` |
| `(field EXPR NAME)`, `(ptr-field EXPR NAME)`, `(index EXPR INDEX)` | `field` / `ptr_field` / `index` |
| `(raw "text")` | `opaque` |
| any other `(NAME ARG ...)` list | `call` (fallback) |

Operator set: `+ - * / % == != < > <= >= && || & | ^ ! ~ << >>`.

### What is NOT supported

The SDK front-end is a **subset**. Staging (`stage`, `stage-bind`, `stage-fn`),
macros (`syntax`, `def` as a macro expansion — here `def` is only a constant),
`import`/`export` module graphs, `native` callbacks, `include`/`use`, and
`declarations` groups are **not** handled. Quoted legacy function bodies and
opaque `raw`/`c`/`cpp` text are passed through as trusted source, not parsed as
DSL. Full-fidelity parsing (the staged core) is explicitly out of scope — that
remains the C++ compiler's job.

### `parse_am8` example

```python
import am8sdk

amir = am8sdk.parse_am8(
    "(library demo (fn int answer () (return (+ 40 2))))"
)
print(amir["name"])                          # "demo"
print(amir["declarations"][0]["name"])       # "answer"
print(amir["declarations"][0]["body"]["kind"])  # "return"

# The hand-written fixture and the parsed form are both valid AMIR; the renderer
# wraps a non-block function body in a block (engine.Renderer.decl).
```

`parse_am8` returns a plain AMIR dict; pass it directly to `am8sdk.adapt(amir,
target, paradigm)` or write it out with `json.dumps`. `ParseError` (a
`ValueError`) is raised on malformed input or unsupported forms.
