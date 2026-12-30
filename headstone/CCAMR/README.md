# CCAMR

CCAMR is a hermetic, header-only C++17 implementation of a Lua-compatible
runtime. The **compatibility target is Lua 5.4** (pinned to 5.4.9 in
`docs/spec/lua54.md`), but this tree is **not** a conformant Lua 5.4
implementation and is **not** a sandbox. See [`docs/STATUS.md`](docs/STATUS.md)
for the implementation and test status.

```cpp
#include <ccamr/ccamr.hpp>
#include <cstdint>
#include <variant>

auto result = ccamr::run("local t = {1, 2, 3}; return math.max(t[1], t[3]) * 14");
auto answer = std::get<std::int64_t>(result.storage()); // 42
```

Consumers need only the installed `include/ccamr` tree and the C++17 standard
library. There is no linked runtime library, Lua installation, VMWeave
installation or Libstone/Firestone dependency in the consumer interface.

## What works now

The installed pipeline is source -> lexer -> parser/AST -> semantic IR ->
verifier -> bytecode -> verifier -> reference interpreter. The integration
suite (`tests/integration_test.cpp`, including a second translation unit)
exercises that path through the umbrella header.

- **Lexer and frontend:** full Lua 5.4 token inventory; long strings/comments,
  all short-string escapes, decimal/hex integer and float literals, shebang,
  exact spans, bounded by `Limits`. Grammar covers the statement and expression
  set including functions, method syntax, table constructors, varargs, labels,
  `goto`, `<const>`/`<close>` attributes, numeric and generic `for`.
- **Gradual typing:** optional annotations on locals, parameters, returns, and
  loop variables. Enable source checking with `--check-type` or
  `StateOptions::check_types`. See [`docs/typing.md`](docs/typing.md).
- **Values and numbers:** nil, booleans, 64-bit wrapping integers, doubles and
  strings; Lua integer/float subtype rules, floor division, Lua remainder,
  comparisons without double rounding, `tonumber`/`tostring`, `//`, `%`, `^`,
  shifts and bitwise operators; locale-free number parsing/formatting.
- **Runtime model:** tables with Lua key rules, raw and metamethod-capable
  access, metatables and the Lua 5.4 metamethod set, closures with shared
  upvalues and per-iteration captures, varargs, multiple results and result
  adjustment, coroutine resume/yield round trips, errors with source spans
  and tracebacks.
- **GC:** bounded incremental and generational `GcHeap`, explicit roots, write
  barriers, weak tables (`k`, `v`, `kv`) with ephemerons, and bounded
  finalizers with resurrection.
- **Standard library (`ccamr::stdlib`):** `type`, `tostring`, `tonumber`,
  `assert`, `error`, `select`, `raw*`, `next`, `pairs`, `ipairs`,
  `getmetatable`/`setmetatable`, `print` (host sink), with `__tostring` used
  by `tostring`, `print`, and `string.format("%s", value)`; the `math`
  library including Lua 5.4 `xoshiro256**` random; `string` patterns,
  `find`/`match`/`gmatch`/`gsub`, `format`, `pack`/`unpack` and the rest;
  `utf8` including `utf8.codes`; `table` (`concat`, `insert`, `remove`,
  `move`, `pack`, `sort`, `unpack`). A shared string metatable is installed,
  so `("abc"):upper()` and `getmetatable("x")` behave as in Lua.
- **Multi-result natives:** the additive `NativeMultiFn` registry delivers the
  full result list of standard-library functions, so `local a, b =
  string.find(...)`, `select('#', f())` and `table.unpack` arguments work. The
  single-value `NativeFn` surface is unchanged for embedders.
- **Extension libraries (`ccamr::stdlib`):** `functools` (map/apply/folds/
  filter/zip/compose/partial/curry and parallel `pmap`), `csp` (Hoare CSP over
  cooperative fibers: channels, `poll`/select, `spawn`/`join`), `meta` (lexer/
  parser, multi-format AST serialization, symbol tables, `{!...}` directives,
  in-place AST rewriting and the procedural-macro engine) and `ppx` (the
  out-of-process preprocessor plus node-authoring helpers). `ast_sexpr.hpp`
  serializes the AST as S-expressions, JSON, YAML or BSON through string, file
  or memory-mapped sinks. Directives are non-executable annotations such as
  `{!Name#target:(a,b)}` and `{!sink:"foobar.i"}`, exported in every format.
  See [`docs/meta.md`](docs/meta.md).
- **Dynamic loading:** `load` compiles verified text from a string or reader
  into a closure with its own source name and optional environment.
  `loadfile` and `dofile` honor the host read policy. `require` supports
  preloads and Lua source modules. `load` also accepts Lua 5.4 binary chunks
  written by `string.dump`, after the chunk reader checks byte order, 4-byte
  instructions, 64-bit integers and binary64 numbers; stdin chunk loading needs
  a host-supplied stream and is otherwise refused.
- **Host libraries:** `State::capabilities()` is the single authority for
  `io`, `os`, `package`, `coroutine` and `debug`; `HostPolicy` is a builder
  onto it. A default `State` denies host capabilities;
  `HostPolicy::development(root)` opts in explicitly.
  Denied operations raise `StateError(ErrorKind::unsupported)`.
  `os.execute`/`os.exit` and native C module loading are always refused:
  absence of IO is not a sandbox, and subprocesses are outside the hermetic
  contract.
- **GC wiring:** source-level `collectgarbage('count'/'step'/'collect'/'stop'/
  'restart'/'isrunning'/'incremental'/'generational'/'setpause'/'setstepmul')`
  is routed to the executing VM's `GcHeap`, with automatic table-store barriers
  and frame roots; an unknown option raises Lua's `invalid option` error.
  Strings are values, not GC objects (see `docs/gc.md`).
- **Embedding:** isolated `State`, per-state registries and limits, protected
  calls, an `Engine` facade, and a versioned dual-language C11 `ccamr_c.h`
  (ABI 1.0) with a tagged value transport, C callbacks and no exception
  crossing `extern "C"`.
- **Limits:** source bytes, tokens, nesting, instructions, stack, locals,
  string/comment bytes, long-bracket level, table entries/bytes, GC objects and
  work, heap budget. Every stage bounds its own allocations and recursion.

## Backends (tested truth table)

`ccamr::backend_status`, `backend_inventory` and `backend_report` in
`include/ccamr/backends.hpp` are the primary source; `docs/backends.md` gives
the evidence. `tests/backend_test.cpp` asserts the matrix.

| backend | available | readiness | shipped artifact |
| --- | --- | --- | --- |
| reference VM | yes | prototype | `vm.hpp` interpreter over verified bytecode |
| VMWeave | yes | prototype | generated C++17 dispatch directly over verified tape cells, including managed Lua operations |
| native amd64 | explicit Linux x86-64 target | prototype | in-process emitter and ELF64 relocatable object writer for a verified integer/float subset |
| native AArch64/RISC-V | cross-host emission; JIT on matching Linux hosts | prototype | in-process scalar machine-code emitters and linkable ELF64 objects |

VMWeave supplies the opcode dispatch used to generate the installed, inline
C++17 header. Tape frames fetch and dispatch tape cells directly; they share
value, frame, and GC semantics with the reference VM. Dynamically loaded bytecode
uses reference dispatch and is reported as mixed execution.

## Known gaps and divergences

These are explicit, not silent: unsupported operations raise
`ErrorKind::unsupported` or `ccamr::Error` with a diagnostic.

All 86 programs in the differential corpus pass against Lua 5.4.9. The
default CTest gate reports `Skipped` if no reference `lua5.4` is available.

- `pcall`, `xpcall` and `error(value, level)` are implemented with arbitrary
  error values and handler failures, and a yield inside a protected call works:
  protected frames are resumable. `<close>` handlers run on error in reverse
  order.
- `return f(x)` can replace the caller's Lua frame and forward every result.
  Parenthesized calls and returns in the scope of a to-be-closed variable
  retain the caller. `debug.getinfo` reports tail entry and answers Lua 5.4's
  level and function forms, but refuses the level form for a coroutine that is
  not running rather than renumbering its stack.
- `coroutine.resume`/`yield` carry all values in both directions, return values
  arrive on completion, and `wrap`, `status`, `running`, `isyieldable` and
  `close` are implemented.
- `string.gsub` function replacements and function-valued `table.sort`
  comparators work through the VM call seam; yielding across those library
  callbacks is refused with an explicit error.
- `<const>` assignment is rejected. `<close>` handlers run when leaving scopes
  through fallthrough, `break` and `goto`; full unwinding parity is still partial.
- String ordering is byte-wise (no `strcoll`); some error-message text and
  argument names differ from Lua; `math.random` seed defaults are fixed unless
  seeded.
- Error positions follow Lua's chunk-id rules (`@file`, `=id`, literal source
  text) and match Lua 5.4 byte-for-byte for levels 0/1/2/9 with a named chunk;
  a chunk compiled without a name defaults to `=ccamr`, so `run(source)`
  reports `ccamr:line:`.
- `io.open` returns real userdata with `read`/`write`/`seek`/`close`/`flush`/
  `lines`/`setvbuf` and `io.lines` works. The clock capability also enables
  `os.time(table)` and `os.date("*t")`. `io.popen`, `os.execute` and `os.exit`
  are refused.
- A `Machine` owns its per-execution `GcHeap`. `run()`/`VM::execute` still
  transport nil/boolean/integer/float/string only; `run_retained`/
  `VM::execute_retained` return an `ExecResult` that keeps the machine and heap
  alive, with `value()`, `get`/`get_field` and `call()`.
- `ccamr_c.h` requires one translation unit to define
  `CCAMR_C_IMPLEMENTATION`. ABI 1.0 is **frozen**: raw table accessors
  (`ccamr_gettable`/`ccamr_settable`/`ccamr_rawlen`/`ccamr_next`), owned value
  lists with detected double release, error codes and single-threaded use.
- Collector byte accounting and scheduling differ from upstream. Lua strings
  remain `Value` payloads rather than GC objects; see [`docs/gc.md`](docs/gc.md).
- VMWeave dispatches tables, calls, closures, metamethods and multiple results
  from verified tape cells with shared runtime semantics. Native amd64
  is a real in-process emitter for a documented integer/float subset, only for
  an explicit `x86_64-*-linux-gnu` target, and can also write a relocatable
  ELF64 object. AArch64 (AAPCS64) and RV64 (LP64D) emit a scalar subset and
  have run both in-process and as linked objects under QEMU user emulation.

`AGENTS.md` and the `@implstring` comments in each public header state the
completion phases, versioning rules and the honesty policy.

## Build and test

```sh
cmake -S . -B build -DCCAMR_STRICT=ON
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Optional tools (development only, never consumer dependencies):

```sh
cmake -S . -B build-tools -DCCAMR_STRICT=ON \
  -DCCAMR_BUILD_CLI=ON -DCCAMR_BUILD_REPL=ON
cmake --build build-tools -j
ctest --test-dir build-tools --output-on-failure   # adds the Lua differential corpus
```

For the optional terminal console with persistent sessions, multiplexing and
CCAMR inspection commands, enable `-DCCAMR_BUILD_ICCAMR=ON`. See the
[`iccamr` guide](repl/README.md).

Sanitizers and fuzzing:

```sh
cmake -S . -B build-asan -DCCAMR_STRICT=ON -DCCAMR_SANITIZE=address,undefined
cmake --build build-asan -j && ctest --test-dir build-asan --output-on-failure
```

Consumers may copy `include/ccamr`, use `find_package(CCAMR CONFIG REQUIRED)`
and link `Headstone::CCAMR`, or use `CCAMR.pc`. See `docs/build.md` for the
install-tree consumer check and `docs/CONTRACT.md` for swarm integration rules.

## Amalgam8 and VMWeave

`amalgam8/Opcodes.am8` generates the checked-in opcode vocabulary
`include/ccamr/generated_opcodes.hpp`; regeneration is a development-time
process (`-DCCAMR_AMALGAM8_EXECUTABLE=...`, target `ccamr_verify_opcodes`).
`vmweave/ccamr_bytecode.lua` is the VMWeave description of the tape ABI and is
validated by the external VMWeave CLI; the shipped runtime is
`include/ccamr/vmweave_runtime.hpp`. See `docs/backends.md`.
