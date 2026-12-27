# Shiba30

Shiba30 is a MuLL-driven C23 syntax front end. [The default MuLL program](src/pipeline.mull)
selects preprocessing, parsing, analysis, transformation, IR construction,
serialization and delivery. The host exposes these operations as `FS:Shiba`.
[The C ABI](include/shiba30.h) is also available through the [C++20 SDK](sdk/README.md).

Shiba30 scans, expands macros, evaluates conditional expressions, reads includes
and embedded resources, and parses the resulting tokens in process. There is
no external preprocessing or parsing step. Firestone LibLR provides the lexer
DFA, recursive descent cursor and LALR tables for syntax extensions.


## Universal language frontend SDK

Shiba30 also ships a profile-driven, language-neutral frontend framework.
The existing C23 frontend remains the reference provider and the original
`shiba` executable / C ABI continue to work. A separate `shiba-front`
driver builds independent language frontends from named services, manifests
and profile inheritance rather than translating them into C.

```sh
shiba-front --list-profiles
shiba-front --profile pascal languages/pascal/statistics.pas --target graph
shiba-front --profile scheme languages/scheme/example.scm
shiba-front --profile python --require-checked program.py
shiba-front --manifest languages/languagex/LanguageX.yaml languages/languagex/example.txt
```

The shipped profiles include C23, Pascal (documented scalar subset), and
Scheme (documented lexically scoped subset). The LanguageX example uses
the actual Tria parser and CCAMR Lua semantic-provider SDK. The
language-neutral profile registry owns each native context's provider
lifetimes and separates syntax, type/binding services, AST contracts,
diagnostics, repair, macro expansion and frontend IR adapters.

- [Frontend profile SDK, manifests and lifecycle](core/README.md)
- [Advanced profiles, first-class stage handoff, typed ASDL and interoperability](core/ADVANCED-PROFILES.md)
- [Pipeline API](core/PIPELINE.md), [optional core provider features](CORE-FEATURES.md), [provider trust policy](PROVIDER-POLICY.md)
- [Semantic model SDK](semantic/README.md), [Tourchstone interoperability](interop/README.md)
- [C23](languages/c23/README.md), [Python](languages/python/README.md),
  [TypeScript](languages/typescript/README.md), [Lua](languages/lua/README.md),
  [Standard ML](languages/standardml/README.md)
- [Pascal](languages/pascal/README.md), [Scheme](languages/scheme/README.md),
  [LanguageX](languages/languagex/README.md)
- [Parser providers](providers/README.md) and [ASDL AST contracts](adapters/asdl/README.md)
- [Token macros](extensions/macro/README.md), [named DFA lexers](extensions/reader/Lexer.md),
  [compositional ATX](extensions/atx/README.md), [PPX](extensions/ppx/README.md)
- [Firestone frontend IR](adapters/firestone/README.md), [MLVM dialect IR](adapters/mlvm/README.md)

CMake consumers may link `Shiba30::frontend` for standard profiles and
YAML manifests, `Shiba30::sdk` for the core header SDK,
`Shiba30::providers`, `Shiba30::extensions` or
`Shiba30::frontend_ir` for the relevant optional SDK. The
framework is a frontend engine; none of these adapters generate native
machine code. MLVM's current flat SSA syntax does not model arbitrary
regions or CFGs. Source-changing preparation explicitly distinguishes
synthetic input from mapped original bytes; repairs remain speculative.


## Build and run

From the repository root on Linux, use CMake 3.20+, a C and C++20 toolchain,
pkg-config, libtommath 1.2+, PCRE2 (8-bit), zlib, libyaml and utf8proc 2.12+
development files. CLI tests use Python 3. The build uses the repository copies of Firestone,
Millstone, CCAMR, Xtl, Tourchstone Dynload and nlohmann/json. A system
installation of nlohmann/json also works when the vendored header is omitted
from a sparse checkout.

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

The repository root can build this component with `-DLIBSTONE_BUILD_SHIBA30=ON`.
Use `-DSHIBA30_BUILD_CLI=OFF` to build the libraries without the executable,
and `-DSHIBA30_BUILD_TESTS=OFF` to skip this component's tests.

The remaining examples assume the Shiba30 directory and `shiba` on PATH.
Input defaults to stdin. A single dash also selects stdin. CLI defaults are
AST, JSON and stdout. `-o` selects a file, unless `--sink mmap` is specified.
The C API defaults to AST, JSON and a memory buffer.

## Project extensions

Put `Shiba30.yaml` in the working directory to register extensions on every
`shiba` run. Use `--config path/to/manifest.yaml` to select another manifest,
or `--no-config` to skip loading one. The application driver `sh_app_run`
uses the same rules. Paths in the manifest are relative to its directory.

```yaml
hooks:
  - kind: directive
    name: emit
    language: lua
    source: |
      lshiba30pp.write("int " .. lshiba30pp.argument .. ";")
atx:
  - slot: statement
    kind: defer
    source: "Defer = 'defer' '@id' '(' ')' ';';"
lua_stages:
  - phase: analyze
    file: stages/verify.lua
plugins:
  my_plugin: plugins/my_plugin.so
```

In this example, `#emit value` emits `int value;`, and `defer cleanup();`
parses as a `defer` node in a function body. Hook kinds are `directive`,
`block`, `pragma`, `format` and `sink`; languages are `lua` and `tcl`.
Choose one of `file` or inline `source` per hook, ATX grammar or Lua stage.
An optional top-level `pipeline: path/to/pipeline.mull` selects a MuLL
pipeline. Select registered output hooks with `--format NAME` and `--sink NAME`.
Lua hooks and stages can open a declared native plugin with
`lshiba30.load_plugin("my_plugin")` or `lshiba30pp.load_plugin("my_plugin")`.

The manifest is trusted project code. CLI hooks and `--pipeline` override the
corresponding manifest registrations. ATX rules and Lua stages are registered in
list order, with CLI registrations appended. `--no-scripts` still disables
script hooks and Lua stages.

Try the [example manifest](examples/Shiba30.yaml) from the Shiba30 directory:

```sh
printf '#sh_default SIZE 40\nSIZE\n' | shiba -E --config examples/Shiba30.yaml
shiba --config examples/Shiba30.yaml examples/defer.c
```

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
accepts `directive`, `block`, `pragma`, `format` and `sink` hooks. The separate
`shiba30_lua` and `shiba30_tcl` build targets are linked into the SDK,
which exports `sh_lua`, `sh_tcl` and `sh_script_hook`.

Lua preprocessing hooks get a local `lshiba30pp` table. For example:

```sh
printf '#sh_default SIZE 40\n#pragma sh_feature BUILD\nSIZE + BUILD\n' |
  shiba -E --lua directive sh_default directives/default.lua \
           --lua pragma sh_feature pragmas/feature.lua
```

In addition to `argument`, `data`, `file`, `line` and `source`, the table offers
`define_object(name, replacement)`, `define_function(name, parameters, replacement)`,
`defined(name)`, `undef(name)`, `expand(text)` and `write(bytes)`. The parameter
list is a comma-separated string without parentheses; use `""` for zero
parameters or include `...` for a variadic macro. Definitions enter the current
translation's macro environment. Bytes written by a Lua directive or pragma
are preprocessed in that environment. An `_Pragma` can run the same hook during
macro expansion. API clients can include `shiba30_pp.h` for
`sh_define_object` and `sh_define_function`.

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

Read-only `lshiba30` Lua bindings expose instructions and edges to custom IR
formatters. Register one with `--lua format NAME FILE` and select it with
`--format NAME`. A Lua sink registered with `--lua sink NAME FILE` receives
the serialized payload as `lshiba30.data`. It emits bytes through
`lshiba30.write`: the SDK returns them through `sh_output`, the CLI forwards
them to stdout, and `-o` selects atomic file delivery. See the [IR format
examples](formats/README.md) and [sink examples](sinks/README.md).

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
`@string`. The longest accepted prefix wins, with priority and then registration
order breaking ties. The resulting node contains one leaf per consumed token. The grammar
must generate a conflict-free LALR table and an instance may consume up to
512 tokens. The extension adds syntax. A transform or adapter defines its
meaning.

### Strict extensions and the SDK

Use [the message dialect](examples/contracts/README.md) to try all three
insertion points, semantic checks in Lua and preprocessing directives together.

```c
sh_atx_spec rule = {
    .slot = SH_STATEMENT, .label = "send", .keyword = "send",
    .ebnf = "Send = 'send' '@id' ',' '@string' ';';",
    .priority = 10, .max_tokens = 5
};
int ok = sh_atx_register(ctx, &rule) &&
         sh_contract(ctx, "send", 5, 5) &&
         sh_contract_child(ctx, "send", 1, "identifier", NULL) &&
         sh_contract_child(ctx, "send", 2, "punctuator", ",");
```

* An optional keyword reserves a literal first token at one insertion point.
  Only rules sharing that keyword in the slot compete there. If none matches,
  parsing reports their labels at the source location. Unreserved rules
  continue to allow ordinary C fallback. A grammar that accepts empty input
  is rejected at registration, even through the original sh_atx API.
* Longest match wins. Higher signed priority breaks length ties, then earlier
  registration wins. Zero max_tokens means 512. The cap limits recognition
  for that rule. A shorter valid prefix can still match.
* sh_atx_count and sh_atx_at enumerate registrations from zero. sh_atx_remove
  shifts later indices down. Removal leaves the current trees and independent
  node contracts intact. Lua exposes lshiba30.atx_count() and lshiba30.atx(i).
  MuLL exposes FS:Shiba:Extensions(). Both use the fields slot, label, ebnf,
  keyword (empty if absent), priority and max_tokens.
* sh_contract_child checks the immediate AST child at a zero-based index
  after parsing and at pipeline validation boundaries. Either field can be
  NULL. Passing two NULLs removes the check. Contracts are keyed by node kind
  and also apply to nodes built by adapters or transforms. Use sh_validate
  after manual edits. Failed explicit validation retains the tree for repair.
* sh_parse_c takes prepared C bytes and builds both trees without running the
  configured pipeline or hooks. A failed parse clears translation results
  and keeps registrations. See [the C SDK tests](tests/contracts.c) for
  examples including borrowed descriptor lifetimes and revalidation.

### Directive SDK

Native preprocessing callbacks can use sh_pp_defined, sh_pp_undef and
sh_pp_expand from shiba30_pp.h. They operate on the active translation.
Pass the request line to sh_pp_expand for logical line expansion and supply
the callback's writer to return the expanded text. The consume example in
[tests/contracts.c](tests/contracts.c) expands and removes a definition.
The sh_macro_defined, sh_macro_undef and sh_macro_expand entry points are also
available; sh_macro_expand uses logical line 1.

The Lua examples include [require](directives/require.lua) for checking a
configuration macro, [scale](directives/scale.lua) for defining a function-like
macro with a captured factor and [port](directives/port.lua) for generating a
declaration understood by an ATX grammar.

## Embedding Shiba30

Install with `cmake --install build/shiba --prefix /path/to/prefix`. In a
CMake consumer, set `CMAKE_PREFIX_PATH` to that prefix and link the appropriate
target:

```cmake
find_package(Shiba30 CONFIG REQUIRED)
target_link_libraries(my_frontend PRIVATE Shiba30::shiba30)
target_link_libraries(my_cli_host PRIVATE Shiba30::shiba30_app)
```

### Processor and compiler SDK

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

For preprocessing alone, call `sh_preprocess` with an input buffer and optional
`sh_preprocess_options`. It uses the context's registered definitions, include
paths and preprocessing hooks, and returns prepared bytes, source locations and
pragmas without invoking the MuLL program. A host resolver can supply include and
embed data from memory. It receives both load requests and `__has_*` probes;
set `no_filesystem` to prevent unresolved requests from falling back to disk.
`tests/sdk.c` demonstrates an in-memory header and binary resource.

### Application driver

Include `shiba30_app.h` and call `sh_app_run(argc, argv, &io)` with the same
arguments as the `shiba` executable, including the program name. Fill `sh_app_io`
with your stdin reader and stdout and stderr writers. The reader can return short
chunks; return zero bytes at EOF. The writers receive byte counts, including
for BSON output. A run returns `0` for success and `1` for failure. `-o` and
file or mmap sinks retain their ordinary filesystem behavior. See
[`tests/application.c`](tests/application.c) for a driver hosted entirely in
memory.

### Lua stages

Use `--lua-stage desugar|analyze|transform|adapt FILE` to run a CCAMR Lua stage, or
register its source with `sh_lua_stage` from `shiba30_lua.h`. The option is
repeatable. Stages run in registration order within their phase and receive the
`lshiba30` bindings for inspecting the AST, rewriting or replacing nodes during desugaring and transforms,
or constructing IR during adaptation. See [the stage catalog](stages/README.md)
for the supplied passes and what each one does.

### Native Lua plugins

Both `lshiba30` and `lshiba30pp` can load a trusted shared library through
Tourchstone Dynload. A module exports `shiba30_lua_plugin_v1`, declared in
[`shiba30_plugin.h`](include/shiba30_plugin.h). Call it from a Lua hook or
stage using a path, operation name and byte string:

```lua
local plugin = lshiba30.load_library("./my_plugin.so")
local response = lshiba30.call(plugin, "operation", "input")
```

Use the same calls on `lshiba30pp` from a preprocessing hook. Handles belong to
one interpreter invocation. A plugin returns its result through the provided
writer and signals failure by returning zero.

## C23 static analysis

Run `shiba --analyze --sink memory input.c` to check a translation unit without
printing its AST. Without `--sink memory`, the normal output is produced if the
checks pass. The C SDK enables the same checks with
`sh_set_semantic_analysis(ctx, 1)`. Analysis runs in the Analyze stage after parsing, before custom analysis or
transformation callbacks, and rechecks after AST mutations. Relinquishing at
Parse intentionally skips semantic analysis.
The default model needs the built-in C23 parser; a replacement provider can be
registered and selected through `shiba30_semantic.h`. See
[Frontend services](FRONTEND-SERVICES.md) for semantic-provider, diagnostic,
message and repair APIs.
ATX registrations can coexist with semantic analysis. When checks are enabled,
`SH_DESUGAR` passes run first, after initial AST contract validation. Each pass
must produce ordinary C AST nodes and preserve valid spans and tree structure.
An unlowered reachable ATX node fails the translation with its original source
location. The CST still represents the original syntax. Syntax-only runs retain
ATX nodes and skip desugaring.

For example, register the statement rule `R = 'ret' '@number' ';';` with
label `return_number`, and pass the following as a `--lua-stage desugar` script:

```lua
for id = 0, lshiba30.count() - 1 do
    local n = lshiba30.node(id)
    if n.kind == "return_number" then
        lshiba30.replace(id, "return", "", n.children[2])
    end
end
```

With `--analyze`, `int f(void) { ret 42; }` passes while
`void f(void) { ret 42; }` fails ordinary return-type checking. Native
embedders can register a desugaring pass with `sh_add_pass(ctx, SH_DESUGAR, ...)`.
Prepared-source `sh_parse_c` also runs native desugaring when checks are enabled,
but continues to disable scripts. Lowering callbacks are trusted AST producers;
they must follow the standard C AST conventions. Extensions that introduce new
typedef names needed during parsing require further parser integration.

The checker reports the first supported C23 constraint violation as an error,
using preprocessor source locations when available. Checks include declaration
and type constraints, argument and return checks, label and jump constraints,
and constant-expression constraints such as `static_assert`, array bounds, and
evaluated calls in static-storage initializers. The checker also diagnoses
undeclared identifiers, incomplete object operands of sizeof/alignof, known
array initializer overruns, invalid member designators, and generic selections
with no compatible association. Complex brace elision and target-dependent
array bounds and compatibility remain partial.

The checker applies C23 `auto` inference for simple identifier declarators
(including parenthesized identifiers). It uses the converted initializer type
for later type checks and rejects references to an underspecified object in
its own initializer. It requires one declarator and an expression initializer;
expressions whose types the checker cannot resolve remain unknown.

For functions it can lower, the checker uses Wetstone's CFG reachability and
sparse conditional constant propagation to warn about possible fallthrough
from a non-`void` function. It models loops, branches, named jumps, and `switch`
dispatch, including case fallthrough. A known selector can prune the dispatch
edges; an unresolved selector keeps every case and the default or no-match path.
Opaque calls are modeled as possibly returning normally.

The checker tracks linkage within one translation unit, including `extern`
declarations that inherit visible internal linkage. Incompatible declarations
of a linked identifier in different scopes and mixed internal/external linkage
are warnings. Warnings go to the configured stderr stream and the structured diagnostic
engine; they do not normally fail compilation unless a warnings-as-errors
policy is configured. A clean run does not mean all C23 constraints were
checked or all paths were modeled.

## Scope and limits

The default front end produces syntax and performs structural checks. Complete
type checking, linkage validation across translation units, code generation for
machine targets and exhaustive ISO C23 conformance testing are outside the
current implementation.
Source text is expected to be UTF-8. Full Unicode identifier normalization, every
implementation-defined escape and all compiler-specific builtins are unverified.
The preprocessor uses 64-bit arithmetic and host types. Vendor headers can
require explicit compatibility definitions. For example, on glibc the
`tgmath.h` compiler check can be satisfied by `-D__GNUC__=13 -D__GNUC_MINOR__=0`.

Input and prepared text are limited to 64 MiB each, with a combined 64 MiB
budget for files and generated source entering preprocessing. Include and
generated-block nesting is limited to 100. Token, node, macro expansion and
parser recursion budgets reject excessively large or deeply nested inputs.
