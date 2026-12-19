# Shiba30

Shiba30 is a MuLL-driven C23 syntax front end. [The default MuLL program](src/pipeline.mull)
selects preprocessing, parsing, analysis, transformation, IR construction,
serialization and delivery. The host exposes these operations as `FS:Shiba`.
[The SDK](include/shiba30.h) has a C ABI. The implementation uses C++20 and C.

Shiba30 scans, expands macros, evaluates conditional expressions, reads includes
and embedded resources, and parses the resulting tokens in process. There is
no external preprocessing or parsing step. Firestone LibLR provides the lexer
DFA, recursive descent cursor and LALR tables for syntax extensions.

## Build and run

From the repository root on Linux, use CMake 3.20+, a C and C++20 toolchain,
pkg-config, libtommath 1.2+, PCRE2 (8-bit), zlib and utf8proc 2.12+ development
files. Tests use Python 3. The build uses the repository copies of Firestone,
Millstone, CCAMR, Xtl and nlohmann/json. A system installation of nlohmann/json
also works when the vendored header is omitted from a sparse checkout.

```sh
cmake -S cornerstone/Shiba30 -B build/shiba
cmake --build build/shiba -j2
ctest --test-dir build/shiba --output-on-failure
build/shiba/shiba --help
build/shiba/shiba -E cornerstone/Shiba30/examples/blocks.c
build/shiba/shiba --target ast --format json cornerstone/Shiba30/tests/c23.c
build/shiba/shiba --target c-cst --no-preprocess -o tree.c cornerstone/Shiba30/tests/c23.c
build/shiba/shiba --target graph --sink mmap -o graph.bson --format bson cornerstone/Shiba30/tests/c23.c
```

The remaining examples assume the Shiba30 directory and `shiba` on PATH.
Input defaults to stdin. A single dash also selects stdin. CLI defaults are
AST, JSON and stdout. `-o` selects a file, unless `--sink mmap` is specified.
The C API defaults to AST, JSON and a memory buffer.

## Preprocessing and trust

* `-E` stops after preprocessing. `--no-preprocess` passes the original bytes
  to the parser, including trivia. Combining both options returns the original
  input. Raw C parsing tolerates pragma lines and expects other preprocessing
  directives to have been handled already.
* `-DNAME=value` and `-IDIR` are repeatable. Quoted includes search the current
  file's directory first. Both forms then search explicit directories followed
  by the C include directories detected by CMake. `-nostdinc` removes the
  configured defaults. `#embed` searches local and explicit directories.
* `#import` fails by default. `--allow-import` enables once-only imports.
  Regular includes, `#pragma once`, `#include_next`, `__has_include`,
  `__has_embed`, `__has_c_attribute`, `#elifdef`, `#elifndef`, `#warning`,
  `#line`, `#error` and macro operations including `##`, `#` and `__VA_OPT__`
  are handled by Shiba30. Embed parameters include `limit`, `prefix`,
  `suffix` and `if_empty`.
* Active `#pragma` and `_Pragma` occurrences are recorded with their arguments
  and logical line numbers. `once` suppresses repeated includes,
  `#pragma shiba error message` stops translation, and unhandled pragmas
  remain visible in prepared source and the CST. A registered pragma handler
  supplies replacement text.
* **Treat source files, included headers, extensions and MuLL programs as
  trusted code.** Active Lua and Tcl blocks run by default. `--no-scripts`
  rejects script extensions. File access through includes and embeds is
  independent of that switch. Use OS isolation when processing untrusted files.

```c
#define DOUBLE(x) ((x) * 2)
int base = 1;
#begin(Lua, Sink=STDOUT)
print("int previous_nodes = DOUBLE(" .. shiba.count .. ");")
#end(Lua)
#begin(Tcl)
puts "int count_after_lua = $shiba_count;"
#end(Tcl)
```

`print` and `puts` write to a capture buffer. Shiba30 processes the generated
text in place using the enclosing macro environment. The compatibility spelling
`Sink=STDOU` works too. Inactive branches do not run blocks. Each invocation
gets a fresh interpreter. Lua uses the CCAMR dialect and the `shiba` table.
Tcl uses Xtl variables with the `shiba_` prefix. Both expose `file`, `line`,
`source`, `argument`, `data`, `count`, `kind(id)` and `text(id)`. Tcl queries
are commands such as `[shiba_kind 0]`. IDs start at zero. A block can inspect
the AST of a syntactically complete prefix. Inside an unfinished construct
the source prefix is available and the AST count is zero. `data` contains
the hook input, such as a custom block's body or a formatter's JSON document.

Use `--lua` or `--tcl` followed by the hook type, name and script path.
For example, `--lua directive emit emit.lua` handles `#emit`. The CLI
accepts `directive`, `block`, `pragma` and `format` hooks. The separate
`shiba30_lua` and `shiba30_tcl` adapter libraries are linked into the SDK,
which exports `sh_lua`, `sh_tcl` and `sh_script_hook`.

## Trees and outputs

| Target | Result |
| --- | --- |
| `ast` | Typed syntax nodes with ordered child IDs |
| `cst` | Concrete tree with token and trivia leaves |
| `c-ast`, `c-cst` | C99 source defining `shiba_nodes`, `shiba_root` and `shiba_count`, compiled with `-Iinclude` |
| `source` | Prepared source, also selected by `-E` |
| `xml` | Flat AST document with child references |
| `lua`, `tcl` | Lua table or Tcl dictionary construction code emitted through CCAMR or Xtl |
| `xtas` | Millstone XTas enter, text and leave events over the XML document |
| `linear` | Postorder instruction list or adapter output |
| `graph` | Instructions and labelled directed edges |

`--format` accepts `sexpr`, `json`, `yaml` (YAML 1.2 flow syntax), or
`bson`. Generated code, XML and source default to `raw` on the CLI. Selecting
a structured format for these targets puts the generated text under `content`.
Tree documents store a root ID and a node array with half-open byte ranges in
the prepared source. For the exact input use `--no-preprocess` and the CST.
Default preprocessing normalizes whitespace and removes comments.
`--sink` accepts `stdout`, `memory`, `file` or `mmap`. Memory is useful to
SDK clients through `sh_output`. The CLI discards memory output on exit.
File sinks write a sibling temporary file and rename it on success.

## MuLL and ATX syntax contracts

```sh
echo 'bool flag = true;' | shiba --pipeline examples/normalize.mull
shiba --atx statement defer examples/defer.ebnf examples/defer.c
```

[normalize.mull](examples/normalize.mull) rewrites a constant before
adaptation. `FS:Shiba` provides `Preprocessing`, `Target`, `Source`,
`Pragmas`, `Root`, `Count`, `Node` and `Rewrite` in addition to the
stage functions in [pipeline.mull](src/pipeline.mull). Call `Rewrite` after
`Parse` and before `Transform`. The host checks stage order and delivers
the selected sink only after a successful MuLL program.

An ATX contract in Shiba30 combines an insertion point, a resulting node kind
and a LibLR EBNF grammar. Register it with `sh_atx` or `--atx`. Insertion points
are `declaration`, `statement` and `primary`. For example, the following rule
adds the statement `defer cleanup();`.

```ebnf
Defer = 'defer' '@id' '(' ')' ';';
```

Literal terminals take priority over `@id`, `@number`, `@character` and
`@string`. The longest accepted prefix wins, with registration order breaking
ties. The resulting node contains one leaf per consumed token. The grammar
must generate a conflict-free LALR table and an instance may consume up to
512 tokens. The extension adds syntax. A transform or adapter defines its
meaning.

## C embedding

See [examples/inspect.c](examples/inspect.c) for a compiling custom directive,
node contract, visitor and memory sink. [tests/sdk.c](tests/sdk.c) implements a
replacement language, IR adapter, custom format and binary sink.

```sh
cc -std=c99 -Iinclude examples/inspect.c -L/path/to/build/shiba -lshiba30 -o inspect
LD_LIBRARY_PATH=/path/to/build/shiba ./inspect
```

1. Allocate a context with `sh_new`. Use one context per concurrent translation.
   Set options with a zero-initialized `sh_options`. Registrations survive
   subsequent `sh_compile` calls. Compilation clears previous translation data.
2. Register callbacks with `sh_register`. Directives and blocks receive an
   argument or body and a length-aware writer. `SH_FORMAT` receives JSON
   and writes arbitrary bytes. `SH_SINK` consumes the serialized bytes.
   Handlers return one for success or use `sh_fail` for a diagnostic.
3. To implement a language, register `SH_LANGUAGE` and call `sh_set_language`.
   Typically set `no_preprocess`. Build children before parents with `sh_add`
   and supply at least an AST with `sh_set_root`. `SH_NONE` denotes an invalid ID.
4. Register `SH_ANALYZE`, `SH_TRANSFORM` and `SH_ADAPT` passes with `sh_add_pass`.
   `sh_walk` is preorder. `sh_events` streams XTas events. Both stop when
   the visitor returns zero. Use `sh_rewrite` or `sh_replace` during a transform.
   Reachable trees are checked for cycles, sharing and registered arity
   contracts. AST transformations leave the CST intact.
5. The default IR emits one instruction per reachable AST node and one operand
   edge per child. An adapter may replace it with `sh_clear_ir`, `sh_emit` and
   `sh_connect`. Inspect the result with `sh_instruction_at`, `sh_edge_at` and
   `sh_reachable`.
6. Read `sh_error` on failure. Buffer and node views are borrowed until the
   corresponding data changes, another compilation starts or `sh_free` runs.
   Use the explicit `sh_output` length for BSON. `sh_location` maps prepared
   offsets to logical files and lines. Callback writers expire on return.

## Scope and limits

The front end produces syntax and performs structural checks. Type checking,
linkage validation, code generation for machine targets and exhaustive ISO C23
conformance testing are outside the current implementation. Source text is
expected to be UTF-8. Full Unicode identifier normalization, every
implementation-defined escape and all compiler-specific builtins are unverified.
The preprocessor uses 64-bit arithmetic and host types. Vendor headers can
require explicit compatibility definitions. For example, on glibc the
`tgmath.h` compiler check can be satisfied by `-D__GNUC__=13 -D__GNUC_MINOR__=0`.

Input and prepared text are limited to 64 MiB each, with a combined 64 MiB
budget for files and generated source entering preprocessing. Include and
generated-block nesting is limited to 100. Token, node, macro expansion and
parser recursion budgets reject excessively large or deeply nested inputs.
