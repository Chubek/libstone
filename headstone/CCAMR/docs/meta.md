# Meta: AST serialization, directives, `meta` and `ppx`

CCAMR exposes its frontend as data. The parser produces a `Chunk`; that chunk
can be serialized in four formats, read back, inspected and rewritten from Lua,
or handed to an out-of-process preprocessor. This document covers the pieces
added for that layer:

- `include/ccamr/ast_sexpr.hpp` — the serializer, the format readers and the
  Lua-source emitter.
- `include/ccamr/directive.hpp` — the `{!Name#target:(params)}` annotation type.
- `include/ccamr/stdlib_meta.hpp` — the `meta` standard library.
- `include/ccamr/stdlib_ppx.hpp` — the `ppx` standard library.
- `tools/cli.cpp` — the development CLI that wires `--emit`, `--output`,
  `--output-mmap`, `--lib-path`, `--ppx` and `--directives`.

Everything here is header-only and part of the installed interface. The two
optional host adapters (`tools/ppx_process.hpp`, `tools/native_library.hpp`)
are available in the source tree and never installed.

## Serialization

`ccamr::sexpr` serializes a `Chunk`, `Block`, `Stmt` or `Expr`:

```cpp
ccamr::sexpr::Options options;
options.format = ccamr::sexpr::Format::json;  // sexpr | json | yaml | bson
options.semantic = true;                       // add derived scope/ref/effect info
options.spans = true;                          // add source spans

std::string document = ccamr::sexpr::serialize(chunk, options);
```

`serialize` also accepts a `std::string_view` of Lua source, which is parsed
first. `serialize_symbols` emits the derived symbol table instead of the AST.

### The canonical S-expression vocabulary

The S-expression form is the reference vocabulary and the one the `ppx` and
`meta` node tables mirror:

```
(chunk (directives) (block (return (integer 1))))
```

- A node is `(tag child...)`. The first element is the tag.
- A quoted atom (an identifier, string, operator or keyword that must survive
  round-tripping) is written as a JSON-style quoted string.
- `chunk` always carries a `(directives ...)` child followed by the body block.
- With `Options::spans`, nodes gain a trailing `(@span begin end)` child.
- With `Options::semantic`, the chunk carries an `(@sem ...)` node and names
  gain `(@sem (ref local N))` / effect annotations.

[Type annotations](typing.md) add `(type-hint term)` children to typed
bindings, parameters and numeric loops, or `(return-type-hint term)` to a
function. A term is `type-name`, `type-union`, `type-intersection`, or
`type-arrow`; the binary forms carry the left and right terms as children.
Untyped nodes keep their original shape.

The other formats encode the same tree:

| Format | Shape |
| --- | --- |
| `sexpr` | `(tag child...)` |
| `json`  | `["tag", child, ...]` with quoted atoms as `{"atom": "..."}` |
| `yaml`  | flow-style `[tag, child, ...]` |
| `bson`  | a binary document `{tag, children}` |

### Reading and emitting

`ccamr::sexpr::emit_source(document[, format])` validates a serialized document
and returns the equivalent Lua source:

```cpp
ccamr::sexpr::EmitResult emitted = ccamr::sexpr::emit_source(document, format);
if (!emitted.ok) { /* emitted.error */ }
// emitted.source is runnable Lua
```

`emit_source` refuses a document the parser would not accept, so it is the
gate used by `meta.load_sexpr` and `ppx.rewrite`. `convert(document, from, to)`
re-encodes between formats.

### Sinks

`serialize_to(sink, chunk, options)` writes through a `Sink`:

- `StringSink` — in-memory buffer.
- `FileSink` — a disk-resident file.
- `MmapSink` — a memory-mapped file of a known size.

From Lua, `meta.serialize(value, {sink=...})` selects the same three targets:
`sink="string"` (default) returns the document, while `sink="file"` and
`sink="mmap"` write to `path` (or `output`) and return the byte count. `mmap`
also accepts `capacity`; both file sinks require the `io` capability and a
write root covering the path.

## Directives

A directive is a non-executable annotation anywhere in the source:

```
directive := '{!' Name [ '#' Name ] [ ':' (String | '(' [ Name { ',' Name } [ ',' String ] ] ')') ] '}'
```

Examples: `{!Inline}`, `{!Macro#target}`, `{!Macro:(a, b)}`,
`{!Macro#target:(a, b)}`, `{!sink:"foobar.i"}`.

The lexer emits `TokenKind::directive_open`; the parser removes the directive
from the token stream and records it in `Chunk::directives` in source order as
`ccamr::Directive{name, target, params, span, statement_span, has_statement, value}`.
Use a Lua string literal or a parenthesized identifier list with an optional
trailing string, as in `{!CephyrExtension:(v1, "MyExtension")}`. The decoded
string goes into the optional `value` field and the `(value "...")` AST child.
A directive does not open a file or take any other
action on its own. Directives are exported in every serialized format and both
semantic modes, and `emit_source` re-emits them as `{!...}` lines.

Lookup helpers: `find_directive`, `find_directives`, `directives_for_statement`
(each with a `Chunk` overload).

## The `meta` library

`meta` is registered by `register_standard_libraries`, so it is available from
`ccamr::run` and `VM::execute` without extra setup. It holds no global state:
the "current program" is a canonical S-expression stored in the per-state
registry under `__ccamr.meta.program`.

| Function | Result |
| --- | --- |
| `meta.lex(source)` | array of `{kind, text, begin, end, quote?, bracket?}` |
| `meta.parse(source[, opts])` | parse, commit as current program, return AST node |
| `meta.ast()` | current program's AST node |
| `meta.symbols([opts])` / `meta.symtab([opts])` | current program's symbol table node |
| `meta.directives([source[, target]])` | array of directive records, with `.value` for a string payload |
| `meta.serialize(value[, opts])` | serialize source or node to a string, or to a file/mmap sink |
| `meta.serialize_file(path, value[, opts])` | serialize to a file (needs `io` + write root) |
| `meta.load_sexpr(doc[, format])` | validate, commit and return the AST node |
| `meta.run_sexpr(doc, ...)` | emit Lua, compile and call the chunk |
| `meta.set_ast(node)` | validate and commit a node table |
| `meta.expand_directives([opts])` | run the procedural-macro engine |
| `meta.load_library(name)` | load a `.lua`/`.luac`/`.so` CCAMR library |
| `meta.library_path()` / `meta.set_library_path(path)` | read/write the search path |
| `meta.ppx(...)` | delegate to `ppx.rewrite` |
| `meta.quote/unquote/splice/append/replace/insert` | node editing (flat aliases) |
| `meta.rewrite.quote/unquote/splice/append/replace/insert` | same, nested spelling |

`opts` is `{format=, semantic=, spans=}`. Node tables use the shared vocabulary
`{tag=..., children={...}}`, with a bare atom as a plain string and a quoted
atom as `{tag="@string", children={bytes}}`.

### Procedural macros

`meta.expand_directives` turns directives into macros. For each `{!Name}`, it
looks up a global Lua function `prefix .. Name` and calls it as
`fn(ast, symtab, directive)`. A returned node table replaces the program and the
consumed directive is removed; returning `nil` drops the directive. Options:
`prefix`, `strict`, `max_passes` (default 8, capped at 1024).

```lua
function Inline(ast, symtab, directive)
    -- inspect the current AST and return a replacement node
    return ast
end
meta.parse('{!Inline}\nreturn 1')
meta.expand_directives()
```

## The `ppx` library

`ppx` is the out-of-process half. `ppx.rewrite(sexpr, executable, ...args)`
validates the input AST, hands the whole argument list to one registered host
seam (`__ccamr.host.ppx.process`), and validates the returned AST. Installed
headers never spawn a process: the seam is capability-gated and absent from
every consumer state, so `ppx.rewrite` raises `ErrorKind::unsupported` unless an
embedder installs it. The development CLI installs `tools/ppx_process.hpp`
(`posix_spawnp`, 5 s deadline) when `--ppx` is given.

| Function | Result |
| --- | --- |
| `ppx.rewrite(sexpr, exe, ...args)` | run the external PPX, return the rewritten AST |
| `ppx.validate(sexpr[, format])` | `true` \| `false, error` |
| `ppx.parse(sexpr[, format])` | permissive node table |
| `ppx.emit(node[, format])` | canonical S-expression |
| `ppx.walk(node, fn)` / `ppx.transform(node, fn)` / `ppx.find(node, pred)` | traversal |
| `ppx.node(tag, ...children)` / `ppx.tag(node)` / `ppx.children(node)` | construction |
| `ppx.to_source(node)` / `ppx.from_source(source)` | Lua source <-> node |
| `ppx.read(path)` / `ppx.write(path, node)` | file I/O (needs `io` + roots) |

A PPX program reads a serialized AST on stdin, rewrites it, and writes a
serialized AST on stdout. Any language works; the `ppx` library exists so a
CCAMR/Lua program can be that transform too.

## CCAMR library search path

`meta.load_library` searches a colon-separated path for `name.lua`,
`name.luac` (a Lua 5.4 binary chunk) and `name.so` (a shared library exporting
`ccamr_library_v1`). Module names may use dots as directory separators
(`a.b` -> `a/b`). A module returns one table; if it has a `lib` field, that
field is returned.

The path comes from `__ccamr.meta.path`, which the CLI sets from `--lib-path`
or the `CCAMR_PATH` environment variable. Raw Lua and bytecode compile through
the VM's chunk-loader seam. Shared libraries are opened only through the CLI's
`__ccamr.meta.native_library` seam (a `dlopen` adapter), so the installed
header never calls `dlopen` itself; native loading also requires the
`native_modules` capability.

## CLI

```
ccamr FILE [--emit sexpr|json|yaml|bson] [--output PATH | --output-mmap PATH]
           [--semantic] [--spans] [--directives] [--check-type]
           [--lib-path DIRS] [--ppx EXECUTABLE [--ppx-arg VALUE]...]
           [limit options]
```

- `--emit` serializes the parsed AST instead of running it.
- `--output` writes through a `FileSink`; `--output-mmap` through an `MmapSink`.
- `--semantic` / `--spans` select the serializer annotations.
- `--directives` prints the chunk's directives and exits.
- `--lib-path` overrides `CCAMR_PATH`; both feed `__ccamr.meta.path`.
- `--ppx` serializes the AST, runs the external program, validates the result
  and runs the rewritten source.
- `--check-type` enables [gradual type checking](typing.md). When running with
  `--ppx`, the checker runs on the rewritten source.

## Trust and limits

- `meta` and `ppx` are pure adapters over the C++ frontend; they add no global
  mutable state and use the per-state registry and seams.
- Process spawning, `dlopen`, argv construction and timeouts live only in
  `tools/`, behind capabilities and seams.
- Every transfer is bounded by `Limits::source_bytes` and the host
  `max_bytes` ceiling; node counts, traversal depth and macro passes are
  bounded too.
- A state with no attached VM cannot build tables or call Lua functions; those
  operations raise `ErrorKind::unsupported` explicitly.
