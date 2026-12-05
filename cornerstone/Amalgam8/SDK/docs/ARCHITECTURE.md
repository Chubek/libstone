# Architecture

This document describes how the SDK is put together: the pipeline, the three
artifacts, the module map, and the template-driven renderer. For the normative
contract behind all of it, see [`../../docs/adapter.md`](../../docs/adapter.md).

## "Adapter between languages" rationale

The core Amalgam8 compiler (`Amalgam8Base.hpp` and friends) lowers the staged
S-expression DSL to a typed `Unit` (`Contracts.hpp` struct `Unit`) and emits a
C11 header / C++ CLI via `Emitter.hpp`. That produces exactly **one** target: C
(or a C++ CLI wrapper). The SDK generalises this into an *adapter*: it separates
"what a program means" from "how one language spells it".

- **AMIR** (`.amir.json`) — a portable JSON serialization of `Unit`, the lingua franca.
- **Target descriptions** (`targets/*.t`) — declarative syntax tables mapping each AMIR node kind to one language's spelling.
- **Paradigm interfaces** (`targets/ti/*.ti`) — descriptions of a computing paradigm (imperative, functional, dataflow, categorical, combinatory) that a target subscribes to; they document and validate the lowering strategy.

Because AMIR mirrors the C++ `Unit`/`Decl`/`Stmt`/`Expr`/`Type` structs 1:1, the
core compiler is left untouched: a future `--emit-amir` switch on the core would
be a mechanical serialization, and the adapter would immediately work on its
output. The adapter is **additive**.

## Pipeline

```text
                 .am8 (structured subset)
                         |
                    parse_am8            (parser.py — SDK front-end)
                         |
                         v
              AMIR  (.amir.json)         (amir.py — portable IR)
                         |
        +----------------+---------------------+
        |                |                     |
   targets/C.t     targets/OCaml.t        targets/Python.t   ...
   ti/imperative   ti/functional         ti/imperative
        |                |                     |
        +----------------+---------------------+
                         |
                 adapt(target, paradigm)   (engine.Renderer — template renderer)
                         |
                         v
      source in C / C++ / Python / Java / SML / OCaml / Crystal
```

`adapt` is the single lowering step. It takes an AMIR dict, a `Target` and a
`Paradigm`, and returns a source string. The SDK's `.am8` front-end is optional:
AMIR can also come straight from a `.amir.json` file (e.g. `examples/minimal.amir.json`)
or, eventually, from a `--emit-amir` on the core compiler.

> **Honest limitation.** The renderer is a *syntax mapper*, not a semantic
> compiler. It performs structural validation (`validate_amir`) and a template
> substitution per node; it does not evaluate expressions, type-check, or
> optimize. Control flow and functional constructs are realised entirely by each
> target's templates — a template-approximated lowering. The `.am8` front-end is
> likewise a documented subset (see [AMIR.md](AMIR.md)); staging, macros,
> imports and native forms belong to the full-fidelity C++ core.

## The three artifacts

| Artifact | Shape | Consumed by |
| --- | --- | --- |
| **AMIR** | one JSON object: `amir`, `name`, `mode`, `entry`, `dependencies`, `declarations`. Node kinds are fixed enumerations (decl / stmt / expr / type). | `load_amir`, `validate_amir`, `Renderer`. |
| **Target** (`*.t`) | JSON object of syntax tables, validated by `targets/target.schema.json@v1`. `id` equals the file stem; `schema == 1`. | `load_target`, `validate_target`, `Renderer`. |
| **Paradigm** (`ti/*.ti`) | JSON object documenting evaluation/state/control strategy and `expressible` node kinds. | `load_paradigm`, `validate_paradigm`, `validate_all`. |

The `validate_all` step also checks that every target's `paradigm`/`hints` name an
existing `ti/*.ti` file.

## Module map

The package is `am8sdk/` (pure Python, standard library only):

| Module | Responsibility |
| --- | --- |
| `__init__.py` | Re-exports the public API; defines `__version__ = "1.0.0"` and `__all__`. |
| `__main__.py` | `python -m am8sdk` entry point — calls `cli.main()`. |
| `amir.py` | AMIR constants (`DECL_KINDS`, `STMT_KINDS`, `EXPR_KINDS`, `TYPE_KINDS`, `KNOWN_KEYS`), `validate_amir`, `load_amir`, `empty_amir`, `escape_string`, `AmirError`. |
| `parser.py` | Structured-subset `.am8` front-end: S-expression reader (`_tokenize`, `_read`), `_type`/`_expr`/`_stmt`/`_decl`, `parse_am8`, `ParseError`. |
| `targets.py` | `Target`/`Paradigm` wrappers, `default_targets_dir`, `default_schema_path`, `list_targets`/`list_paradigms`, `load_target`/`load_paradigm`, `validate_target`/`validate_paradigm`/`validate_all`, `TargetError`. |
| `engine.py` | `Renderer` (the template-driven lowering), `sanitize`, `adapt`, `adapt_file`. |
| `cli.py` | argparse CLI: `build_parser`, `main`, and the `cmd_targets` / `cmd_paradigms` / `cmd_validate` / `cmd_adapt` handlers. |

`default_targets_dir()` resolves `../targets` relative to the package and honours
the `AM8_TARGETS` environment variable; `default_schema_path()` points at
`target.schema.json@v1` inside that directory.

## The template-driven renderer (`engine.Renderer`)

`Renderer.adapt()` never hardcodes any particular language's syntax. It walks the
AMIR document and, for each node, selects a `str.format`-style template from the
target's `declarations` / `statements` / `expressions` tables and fills a context
of placeholders.

Key mechanics:

- **Whitelist (`KNOWN_KEYS`).** Defined in `amir.py`, this is the complete set of
  allowed placeholders (e.g. `name`, `NAME`, `type`, `ret`, `params`, `fields`,
  `cases`, `init`, `body`, `raw`, `signature`, `indent`, `nl`, `sep`, `prefix`,
  `op`, `lhs`, `rhs`, `cond`, `then`, `else`, `items`, `true_lit`, `lbrace`,
  `rbrace`, `block_open`, `block_close`, `block_colon`, `else_kw`, `inner`,
  `extent`). `validate_target` rejects any template placeholder outside this set,
  so typos are caught at validation time.
- **`defaultdict(str)` + `format_map`.** `Renderer._ctx()` builds a
  `defaultdict(str)` seeded with the keys common to every node (`nl`, `lbrace`,
  `rbrace`, `block_open`/`block_close`/`block_colon` from `format`, `else_kw`,
  `member`, `ptr_member`, `sep`, `prefix`, `comment`, the three literals, `name`,
  `NAME`, `indent`). `Renderer._format()` calls `template.format_map(ctx)`.
  Because missing keys default to `""`, a template that is not relevant to the
  current node never raises — it simply renders empty for the unused placeholders.
- **Per-node key computation.** `Renderer.type()`, `.expr()`, `.stmt()` and
  `.decl()` compute the node-specific keys. Examples: `init` already includes
  `format.init_prefix`; `expr0` is the rendered initializer for declarations and
  the first rendered expression for statements; `then`/`else`/`body`/`items` hold
  **fully rendered child statement blocks**, never raw expressions; `op` is the
  target's `operators[expr.text]` spelling (or the raw text if unmapped); `name`
  is the sanitized identifier.
- **Identifier sanitization.** `sanitize(name, identifier)` applies the target's
  `identifier.style` (`verbatim`, `snake_case`, `lowerCamel`, `UpperCamel`) and
  reserved-word `escape` (`suffix_underscore` or `prefix`).
- **Whole unit.** `Renderer.adapt()` renders each declaration in AMIR order joined
  by `format.decl_sep`, wraps everything with `preamble`/`postamble`, and appends
  the `entry` template when `mode == "cli"`.

### Brace vs. colon, via `format.block_open`

The engine decides brace-style vs. colon-style blocks **solely** from
`format.block_open`; no per-language logic is hardcoded in `Renderer`. With a
non-empty `block_open` (e.g. C: `"{"`):

```text
statements.block   = "{block_open}{nl}{items}{nl}{indent}{block_close}{block_colon}"
statements.branch  = "{indent}if ({cond}) {then}{else}"
```

The `else` fragment is built in `Renderer.stmt()` as `" " + else_kw + " " +
child`. With an empty `block_open` and `block_colon = ":"` (e.g. Python), the
block template is `"{block_colon}{nl}{items}"` and `else` is assembled as
`"\n" + indent(level) + else_kw + child`. This single `block_open` check is the
only place the renderer branches on language shape; everything else lives in the
target's data.

Literal braces in templates are written `{lbrace}` / `{rbrace}` (supplied as the
single characters `{` / `}`), never `{{` / `}}`. Full details of the placeholder
contract are in [`../../docs/adapter.md`](../../docs/adapter.md) §3.1.

## Why the core is untouched

`adapt` consumes only the AMIR dict and the target/paradigm data. It never parses
the staged DSL and never calls into the C++ compiler. Since AMIR is a direct JSON
mirror of `Unit` (see adapter.md §2), adding `--emit-amir` to the core is a
mechanical serialization step; the SDK, the `.t` files and the `.ti` files need
no changes to consume it. This is the "additive" property: `targets/`, `SDK/` and
the catalog require no edits to any core `.hpp`/`.cpp` file.

## SDK public API

All names below are importable from `am8sdk` (see `__init__.py`):

| Name | Purpose |
| --- | --- |
| `load_amir(path_or_obj)` | Read + structurally validate an AMIR object (path, JSON string, or dict). |
| `validate_amir(obj)` | Return a list of structural problems (empty = valid). |
| `parse_am8(source)` | Parse the documented `.am8` subset into an AMIR dict. |
| `empty_amir(name="unit")` | A minimal valid AMIR skeleton. |
| `escape_string(value)` | C-style escaping shared by targets. |
| `AmirError`, `ParseError`, `TargetError` | Error types (all `ValueError` subclasses). |
| `KNOWN_KEYS` | Whitelist of allowed template placeholders. |
| `default_targets_dir()` | Resolve `../targets` (honours `AM8_TARGETS`). |
| `default_schema_path(targets_dir=None)` | Path to `target.schema.json@v1`. |
| `list_targets(dir)`, `list_paradigms(dir)` | Sorted ids of `*.t` / `*.ti` files. |
| `load_target(dir, id)`, `load_paradigm(dir, id)` | Load + validate a `Target` / `Paradigm`. |
| `validate_target(obj, schema)`, `validate_paradigm(obj)` | Return lists of problems. |
| `validate_all(dir, schema_path)` | Validate every `.t`/`.ti` and cross-references. |
| `Target`, `Paradigm` | Thin wrappers exposing `.data` (parsed dict) and `.id`. |
| `adapt(amir, target, paradigm=None)` | Render source text. |
| `adapt_file(amir_path, targets_dir, target_id, out_path=None)` | Convenience for the whole pipeline. |
| `Renderer` | The template-driven lowering engine. |
