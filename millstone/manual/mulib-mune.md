# mulib-mune

[Manuals](README.md) · [Library index](index.md)

Mune is an independent Lua implementation targeting Lua 5.4. It provides an
owned syntax-tree frontend, lexical analysis, a garbage-collected runtime,
embedded standard libraries, tree/VM/JIT/C-AOT execution, and module bundles.
Its implementation is original C11; no upstream Lua sources or Lua runtime
library are embedded. The original numeric API remains available separately.

Normal states include the [ly1 service registry](../library/yantlr/COMPILER.md)
as a global and in package.loaded. Bare states omit it along with the other
libraries. The YANTLR bridge is linked only by consumers that use it.

Define these switches explicitly in one translation unit before including
`mulib-mune.h`:

```c
#define MULIB_IMPL_MUNE
#define MULIB_IMPL_MIR
#define MULIB_IMPL_VMWEAVE
#define MULIB_IMPL_EGRAPH
#define MULIB_IMPL_REWRITE
#define MULIB_IMPL_DYNCALL
#define MULIB_IMPL_JIT
#define MULIB_IMPL_DYNLOAD
#define MULIB_IMPL_PARSEC
#define MULIB_IMPL_PARSER
#define MULIB_IMPL_PEG
#define MULIB_IMPL_AST
#define MULIB_IMPL_STRBUF
#define MULIB_IMPL_GLOB
#include "mulib-mune.h"
```

On Linux link with `-lm -pthread -ldl`. Coroutines use C11 threads, with a
condition-variable handoff ensuring only one thread executes a state at a time.
Hosts without C11 threads can use the other runtime facilities; coroutine
creation reports an unsupported-platform error. Native JIT currently targets
Linux AMD64 SysV. The normal MuLIB implementation-placement rules apply.

## Execute Lua

```c
const char source[] =
    "local function sum(...)\n"
    "  local total = 0\n"
    "  for _, value in ipairs({...}) do total = total + value end\n"
    "  return total\n"
    "end\n"
    "return sum(10, 20, 12)\n";
mulib_mune_state_t *state = mulib_mune_state_create(NULL);
mulib_mune_result_t *result = NULL;
mulib_mune_error_t error;
if (state) {
    if (mulib_mune_run_source(state, source, sizeof(source)-1,
                              &result, &error) == MULIB_MUNE_OK) {
        mulib_mune_value_t value = mulib_mune_result_get(result, 0);
        /* value.type == MULIB_MUNE_INTEGER; value.as.integer == 42 */
        (void)value;
    }
    mulib_mune_result_destroy(result);
    mulib_mune_state_destroy(state);
}
```

Use adjacent C string literals for multiline inline source, `mulib_mune_run_file`
for `.lua` files, or `mulib_mune_parse` followed by repeated `mulib_mune_run`
calls to reuse a checked chunk. Runtime errors retain earlier Lua side effects.

`mulib_mune_state_create_bare` creates an independent state with the same
runtime options but does not install standard libraries, package searchers,
or the standard string metatable. An embedder can explicitly bind only its
approved native functions. This does not isolate the process or prevent a
host-provided binding from performing I/O. The ordinary constructor above
still installs the normal Lua libraries.
Execution results preserve nil values and multiple returns. `*result` must be
NULL on entry; failure leaves it NULL. A returned result list is owned by the
caller and is a GC root until destroyed. Destroy all results before their state.

The runtime implements lexical closures and shared upvalue cells, varargs,
multiple assignment, proper tail calls, numeric and generic iteration, scoped
goto/break, `<const>` and `<close>`, metamethods, integer wrapping and floating
arithmetic, tables, protected calls, coroutines, userdata and finalization.
Strings are length-delimited byte sequences. Integers are signed 64-bit;
floating values are C `double`. Metamethod calls share the ordinary call path.
`xpcall` invokes its handler before lexical cleanup. Closures retain their
checked chunk and only the outer bindings needed by their bodies/nested functions.

### Execution modes and compilation

`mulib_mune_set_mode(state, mode)` selects subsequent execution:

| Mode | Implementation |
| --- | --- |
| `MULIB_MUNE_TREE` | AST evaluation; default |
| `MULIB_MUNE_VM` | Typed register/control-flow MIR executed through VMWeave |
| `MULIB_MUNE_JIT` | MIR compiled through JIT into native control flow and runtime-helper calls |
| `MULIB_MUNE_AOT` | Generated C entries produced by MIR's C emitter |

The compiler lowers expressions, calls, indexing, constructors, short-circuit
operations, conditionals, while/repeat loops, statement sequencing and goto
dispatch. Dynamic values use rooted runtime slots and typed host operations.
Statically integral arithmetic lowers to MIR wrapping/bitwise instructions.
VMWeave performs constant propagation/folding and bounded e-graph/rewrite
identity optimization. Scope management, function calls, multiple results,
generic/numeric-for iteration and metamethods share runtime helpers across modes.
JIT uses writable-then-executable memory; unsupported native targets return an
error when selecting JIT.

`mulib_mune_emit_c(chunk, "mulib_generated_app", writer, user, &error)` emits
a translation unit containing source, typed MIR images, native C entry points
and `mulib_generated_app(state, &result, &error)`. The writer returns nonzero
on success. Compile this output with a MuLIB implementation translation unit
and the platform link flags above. The generated wrapper checks/reconstructs
the source AST and uses the emitted entries through `mulib_mune_run_aot`.
Generated entry arrays must remain alive while their closures exist. Lua
loaded dynamically during AOT execution uses the VM. Compiler caches belong to
the chunk and are released after its last retaining closure is collected.

### Embedded standard library

State creation installs the base functions and `math`, `string`, `table`,
`utf8`, `coroutine`, `package`, `io`, `os`, and `debug` tables. This includes Lua
patterns/captures/frontiers/balanced matches, gsub/gmatch, binary packing,
function dump/load, reader-based loading, file/pipe I/O, process/date/locale
facilities, registry/uservalues, upvalue manipulation, locals, hooks and traces.
All Lua 5.4 library entry points and file methods are installed. In particular:

| Library | Facilities |
| --- | --- |
| Base | Conversion, raw access, metatables, iteration, protected calls, loading, warnings, GC control |
| `coroutine` | Create/resume/yield/wrap, status/running/isyieldable, close and lexical cleanup |
| `package` | Require/cache/preload, four configurable searchers, searchpath and native loadlib |
| `string` | Byte operations, formatting (including `%p`/`%q`), Lua patterns, binary pack/unpack, dump |
| `utf8` | Char/codepoint, strict/lax validation and iteration, byte offsets, charpattern |
| `table` | Concat/insert/remove/move/pack/unpack and bounded in-place sort; table-like metamethods |
| `math` | Integer/float operations, transcendental functions/constants, xoshiro256** random generation |
| `io` | Default/named/temporary/pipe streams, all seven file methods, closing line iterators |
| `os` | Clock/time/date, locale/environment, file operations, process status/exit, temporary names |
| `debug` | Registry/metatables/uservalues, Lua/native upvalues, locals/varargs, hooks, function information, traces and console |

System facilities use the host C/OS APIs. Native module entry points use the
Mune callback ABI described below. Debug frame descriptions, temporary-local
visibility, instruction-hook counts, trace wording and collector scheduling
reflect this implementation rather than a particular upstream VM's internals.
`load` accepts source strings, numbers coerced to source text, or reader functions;
invalid source returns nil plus a diagnostic. `debug.getmetatable` requires one
argument (which may be nil), and `debug.setmetatable` requires the explicit second
argument, including nil when clearing a metatable.
`string.dump(f, true)` strips exposed source names, parameter/local names,
upvalue names and active-line information; executable source remains in the
independent Mune image. Unstripped dumps preserve explicit chunk names. The
loader accepts the original version-1 images and the version-2 metadata format,
and rejects truncated, malformed or trailing image data. File loading and
`require` accept these same function images.

Native closure upvalues have empty names and may be inspected/replaced through
`debug.getupvalue/setupvalue`; `debug.upvaluejoin` remains Lua-closure-only.
The deprecated `debug.setcstacklimit` compatibility entry adjusts Mune's call
limit and returns the previous limit, or false for unsupported changes. It
cannot exceed the application's original `call_depth` ceiling. Work in native
library loops and temporary byte buffers also consumes the execution step budget.

The collector is tracing mark/sweep with weak keys/values, ephemeron convergence,
resurrection and `__gc`. Incremental cycles perform an atomic tracing/finalizer
phase followed by budgeted sweeping at statement boundaries. Pause, step
multiplier and step-size settings control cycle thresholds and sweep work;
`collectgarbage('step', kilobytes)` advances a cycle even while automatic GC is
stopped. Generational cycles promote survivors, conservatively rescan old
objects for young references, and reclaim young objects between full cycles.
Minor/major multipliers control growth thresholds; a full cycle also runs after
20 minor cycles. Explicit `collectgarbage('collect')` always performs a full cycle.
Abandoned coroutines release their suspended native stacks without executing
`<close>` callbacks; explicit `coroutine.close` performs lexical cleanup.

### C integration and ownership

#### Constructing bindings from C

`mulib_mune_nil/boolean/integer/number` construct scalars. `make_string`,
`make_table`, `set_global`, `set_field` and `set_index` build ordinary Lua data
without generating source strings. `get_field/get_index` honor `__index`, and
their setter counterparts honor `__newindex`; raw table APIs bypass these.
Metamethod-aware operations root their arguments while invoking Lua, apply the
usual execution limits, and leave a C output unchanged on failure. Lua side
effects are not rolled back. `get_metatable` returns the actual metatable,
including one protected from Lua by `__metatable`.

`make_function` creates a native function value for namespace tables, methods,
properties, constructors, operator metamethods, `__call` or `__gc`. Set a
usertype's `__index` to a method table or a native property callback; put its
destructor in `__gc`, then attach the table to `make_userdata` objects. Native
callbacks validate argument tags and marshal C values explicitly. This provides
the Lua-side building blocks of sol2/kaguya-style bindings in C; C++ overload
inference, templates and automatic class/property conversion are not available.
Metamethod protection can be installed by setting `__metatable` in the table.

```c
mulib_mune_value_t settings;
mulib_mune_make_table(state, &settings);
mulib_mune_set_global(state, "settings", settings); /* root it */
mulib_mune_set_field(state, settings, "gain", mulib_mune_number(0.5));
/* Lua can now read or assign settings.gain. Check statuses in real code. */
```

`function_owner` attaches one GC-traced value to a native C function, useful
when its borrowed `user` pointer points into state-owned userdata. It rejects
Lua functions and runtime builtins. A caller-owned external pointer still needs
an externally managed lifetime. `get_uservalue/set_uservalue` associate indexed
Lua values with userdata, beginning at 1. `table_next` iterates raw entries with
a `size_t` cursor initialized to zero: 1 means entry, 0 end, -1 invalid. Do not
mutate the table while iterating. Keys and values are borrowed.

For retained C handles, `result_create` plus `result_push` forms an explicit GC
root; release with `result_destroy`. This also roots objects returned by indexing
that are not themselves retained in a table. Mixing values from states is
rejected. Bindings remain usable in tree, VM, JIT and AOT execution modes.

`mulib_mune_bind` installs a native function. Its arguments and result builder
are borrowed for the call; append return values with `mulib_mune_result_push`.
Return a Mune status. `mulib_mune_call` invokes Lua/native functions from C,
including from a native callback. Globals, raw table access, metatables,
strings and zero-initialized userdata have corresponding public APIs.
Userdata memory belongs to the state; `debug.getuservalue/setuservalue` access
its indexed Lua values. The callback ABI is independent of `lua_State`.

Object values borrow state storage. Keep retained objects in a global/table or
an owned `mulib_mune_result_create` root across calls and collections. Mixing
objects from different states is rejected. Scalar values are copied. An object
pointer retained after its root/state is destroyed is invalid. A state requires
external synchronization; native callbacks execute on the current coroutine's
thread. State destruction must occur outside execution.

Zero runtime options select 64 MiB of tracked runtime heap, 10000000 work steps,
200 nested calls and 100000 values per list. Tail calls reuse a call frame.
The heap budget covers runtime objects, tables, values and working byte buffers;
parser/AST storage, chunk compiler caches, MIR/native code and native thread
stacks have separate ownership and limits. Work counts are implementation/mode
dependent. Execution diagnostics borrow state storage until the next execution.

## Modules and bundles

`require` consults `package.loaded`, `package.preload` and configurable searchers.
The default Lua path is `./?.lua;./?/init.lua;./?.luac`; dots in module names
become path separators. Native modules use `package.cpath` (`./?.so` by default)
and `muneopen_<module>` symbols with dots replaced by underscores. A native
entry has the `mulib_mune_native_fn` signature and returns its module value in
the supplied result builder. `package.loadlib` accepts an explicit symbol.
Loaded shared libraries remain open until state destruction.
The fourth searcher supports all-in-one native libraries: `require('a.b')`
can load `a.so` and resolve `muneopen_a_b`. Hyphenated native names try the
prefix before the hyphen, then its suffix, matching Lua's symbol search rule.
`package.loadlib(path, '*')` requests global symbol visibility through MuLIB's
dynamic-loader policy. Library handles are cached per path.

`LUA_PATH_5_4`/`LUA_CPATH_5_4` override the unversioned `LUA_PATH`/`LUA_CPATH`
environment variables; `;;` inserts the corresponding default path. Windows
defaults use backslashes and `.dll`. Search-path failures list the attempted
files, and `require` includes diagnostics returned by custom searchers.
The registry exposes `_LOADED`, `_PRELOAD`, `FILE*`, the main thread (index 1)
and global environment (index 2). As in Lua, reassigning `package.loaded` or
`package.preload` does not replace the registry tables used by the loaders;
reassigning the global `package` does not invalidate retained library closures.
Native modules can call the public Mune C API exported by their host. Link
Linux/FreeBSD hosts with `-rdynamic` (or use a shared Mune implementation) so
those symbols are visible to the native loader. CMake's runtime test target
enables executable exports for the native-module integration checks.

Describe modules with `mulib_mune_bundle_module_t { name, source, length }`,
then call `mulib_mune_bundle_write(modules, count, writer, user, &error)`.
All sources are syntax/semantically checked and compiled through MIR/VMWeave
before the first output byte;
names must be nonempty and unique. The writer can target a `.luac` file.
`mulib_mune_load_bundle` and `mulib_mune_load_bundle_file` install lazy
`package.preload` functions. Alternatively, `require` discovers a bundle via
`package.path` and selects the named module from it. A bundle may contain many
interdependent modules. Successful module results are cached in `package.loaded`.

The portable bundle is a versioned **Mune compiled container**: 8-byte
`MUNEBC\0\2` magic, little-endian u32 module count, then u32 name length,
u64 source length, name bytes, source bytes and a u64 image count per module.
Each image contains its source offset (u64), production-name length (u8) and
bytes, register/instruction/host counts (u64), register types (u8), and instructions:
opcode (u8), destination/a/b/target (u64 each), integer immediate (u64).
The all-ones u64 encodes MIR's absent register/target sentinel. Host bindings and
signatures are derived from the checked AST; no addresses are serialized.
Images contain VMWeave's optimized typed MIR. The loader rechecks source and
regenerates canonical helper bindings/code to verify the supplied images,
then decodes them into executable plans. This deliberately retains validation
work at load time. The older version-1 checked-source format is also readable.
Truncation, altered code/bindings, duplicates, embedded-NUL names and trailing
data are rejected. Registration
starts after validation; allocation failure while updating `package.preload`
can leave earlier registrations in place. This format and `string.dump`'s
versioned function-image format are independent of PUC Lua bytecode.

## Verification

`tests/test_mune_runtime.c` runs language/library assertions in tree, VM and
native-JIT modes and checks C callbacks across coroutine suspension, userdata,
roots and compiled multi-module bundles.
`tests/test_mune_runtime_alloc.c` injects failures throughout state creation,
tree execution, VM/JIT compilation/execution, and bundle writing/loading.
`tools/check_mune_runtime.py` also compiles/runs the full assertion corpus as
generated C, loads native/file/bundle modules, checks pipe I/O and process-exit
cleanup, and compares the shared corpus and deterministic generated
numeric/library cases against `lua5.4` when available.
The differential corpus includes missing arguments, numeric source loading,
empty-pattern boundary positions, randomized malformed patterns/captures,
all UTF-8 encoding-width boundaries, numeric read limits, binary-pack boundary
cases, seeded random sequences and native module search conventions. The
assertion corpus checks every standard-library entry and file method, registry
aliases, source-name/stripping behavior, and hook transfer information. Allocation
injection also covers library buffers, pack/unpack, dump/load, modules and files.
These are regression/reference checks, not a claim that every Lua program or
all upstream implementation-specific behavior has been exhaustively tested.

## Lua frontend

```c
const char source[] =
    "local function factorial(n)\n"
    "  if n <= 1 then return 1 end\n"
    "  return n * factorial(n - 1)\n"
    "end\n"
    "return factorial(10)\n";
mulib_mune_error_t error;
mulib_mune_chunk_t *chunk =
    mulib_mune_parse(source, sizeof(source) - 1, NULL, &error);
if (chunk) {
    const mulib_ast_t *ast = mulib_mune_chunk_ast(chunk);
    /* Inspect ast, or render it with mulib_ast_render. */
    (void)ast;
    mulib_mune_chunk_destroy(chunk);
}
```

Adjacent C string literals provide inline multiline source. `mulib_mune_parse_file`
instead reads a file with checked I/O and the same source limit. It recognizes
the Lua `loadfile` UTF-8 BOM and first-line `#` convention, replacing this prefix
with spaces so diagnostic byte offsets remain accurate. Inline parsing treats
those prefixes as ordinary source and rejects them.

The lexer recognizes all Lua 5.4 keywords/operators, decimal/hexadecimal numbers,
short strings and escapes (including `\z`, `\x`, `\u` and decimal byte escapes),
and arbitrary-level long strings/comments. Identifiers use the ASCII/C-locale
letter/digit rules. Strings retain raw spelling in the AST; runtime evaluation
decodes them. Numeral overflow is not a syntax error. Malformed numeral
boundaries, invalid escapes, and unterminated strings/comments are diagnosed.

The lexer produces a token byte stream consumed by an embedded PEG grammar
through `mulib-parsec.h`. Transactional captures build an owned production AST.
The grammar covers expressions with Lua precedence/associativity, suffix calls
and indexing, constructors, functions/varargs, multiple assignment/return,
local attributes, loops, conditionals, labels and goto. AST node `offset`,
`length` and owned `text` refer to original source spans. The root retains the
whole source, including comments/whitespace. Children preserve grammar
structure; punctuation/operators without a named production remain in their
parent's text. Returned ASTs outlive the source and grammar. Borrowed trees
must not be mutated or individually freed; destroy the owning chunk.

Semantic analysis checks:

- legal assignment targets and function-call statements;
- lexical local shadowing and assignment to `<const>`/`<close>` locals,
  including captures by nested functions;
- local attributes and at most one to-be-closed variable per declaration;
- varargs only in vararg functions (the top-level chunk is vararg);
- break only inside a loop in the same function;
- duplicate visible labels, unresolved/non-visible goto targets, and jumps
  into local scopes, including the end-of-block label exception and repeat's
  extended local scope through its until condition.

Global names are legal without declarations. Dynamic value types, metamethods,
closability, and other runtime errors cannot be checked by this frontend. Its
temporary scope/jump records are released after validation; function capture
descriptors remain with the checked AST. Executable plans are cached lazily.

`mulib_mune_parse_options_t` bounds source bytes, tokens, AST captures/nodes,
semantic records per category, and work. Zero fields select defaults: 1 MiB,
100000 tokens, 100000 nodes, 100000 records, and 10000000 work steps. Parsing and
semantic checking each have that work budget. Parser combinator depth is 1024;
owned AST depth is 256. Both are implementation resource limits. Lexer storage
is bounded by the smaller of source length and token limit. AST source copies
can require O(source length × tree depth) memory. Diagnostic messages are static;
offsets are zero-based source byte offsets, including on allocation/limit errors.
NULL source is accepted only at zero length. Error output may be NULL.

`tests/test_mune_frontend.c` covers syntax, semantic rejection, source ownership,
file input and resource limits. Its `--check file.lua` mode performs frontend
validation without executing the file and supports differential testing against
Lua's `loadfile`.

## Legacy numeric execution

Create an owned persistent environment with `mulib_mune_create`, evaluate using
`mulib_mune_eval(m, source, length, &number, &error)`, and release it using
`mulib_mune_destroy` (NULL safe). Input is borrowed only for the call. Objects
require external synchronization; independent environments have no shared state.
`mulib_mune_get` copies a named value and leaves output unchanged if absent.

Grammar: global numeric assignments (`x = expression`), optional semicolons,
whitespace, single-line `--` comments, and an optional final `return expression`.
Expressions support decimal/exponent literals, variables, parentheses, unary
minus, `+`, `-`, `*`, `/`, and `%` with usual precedence and left associativity.
Modulo follows the divisor's sign, as in Lua. Values are finite C doubles;
require the C numeric locale for literal conversion. Division/modulo by zero,
nonfinite results and out-of-range literals are errors. An empty script or a
script without return produces zero. Assignments are transactional across the
entire evaluation: an error leaves both environment and output unchanged.

The legacy evaluator rejects strings, booleans/nil, local declarations,
functions/calls, multiple assignment/return, comparisons, concatenation,
exponentiation, floor division, control flow, tables, metatables and libraries.
All Lua keywords besides final `return` are rejected. The numeric restrictions,
transaction semantics and limits are deliberate deviations from full Lua.

Limits: 64 KiB source, 10000 lexer steps, 64 expression frames, 128 variables,
63-byte ASCII identifiers, 127-byte decimal literals. Length-delimited embedded
NULs are errors, not end-of-input. Source may be NULL at length zero. Diagnostics
hold a static message, status and byte offset. Cleanup accepts NULL; allocation
failure at creation returns NULL. Evaluation uses bounded temporary storage.

See `examples/modules/mune.c` and `tests/test_new_modules.c` for the numeric API.

`mulib_mune_version()` returns API revision 1.

<!-- manual-reference -->
## Source and build reference

[Manual index](index.md) · [Integration guide](integration.md)

| Resource | Location |
| --- | --- |
| Header | [`kernels/mulib-mune.h`](../kernels/mulib-mune.h) |
| Implementation switch | `MULIB_IMPL_MUNE` |
| Repository-local includes | [mulib-dynload](mulib-dynload.md), [mulib-jit](mulib-jit.md), [mulib-parsec](mulib-parsec.md) |
| Complete example | [`examples/modules/mune.c`](../examples/modules/mune.c) |

The include list includes conditional and implementation-only includes;
it is not a minimal link recipe. Use the example (and any setup header it
includes) for a complete switch configuration. See the integration guide
for dependency placement and platform-specific linking.

Compile the example from the repository root on Linux:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels examples/modules/mune.c -pthread -lm -ldl -o mulib-example
```
<!-- /manual-reference -->
