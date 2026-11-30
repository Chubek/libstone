# CCAMR

CCAMR is a hermetic, header-only C++17 implementation of a Lua-compatible
runtime. The **compatibility target is Lua 5.4** (pinned to 5.4.9 in
`docs/spec/lua54.md`), but this tree is **not** a conformant Lua 5.4
implementation and is **not** a sandbox. See `docs/STATUS.md` for the exact
phase-by-phase status and `README.md` claims are limited to behaviour exercised
by the test suite.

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
- **Values and numbers:** nil, booleans, 64-bit wrapping integers, doubles and
  strings; Lua integer/float subtype rules, floor division, Lua remainder,
  comparisons without double rounding, `tonumber`/`tostring`, `//`, `%`, `^`,
  shifts and bitwise operators; locale-free number parsing/formatting.
- **Runtime model:** tables with Lua key rules, raw and metamethod-capable
  access, metatables and the Lua 5.4 metamethod set, closures with shared
  upvalues, varargs, multiple results and result adjustment, coroutine
  resume/yield round trips, errors with source spans and tracebacks.
- **GC:** bounded incremental mark-sweep `GcHeap`, explicit roots, write
  barriers, weak tables (`k`, `v`, `kv`) with ephemerons, and bounded
  finalizers with resurrection. Not a generational collector.
- **Standard library (`ccamr::stdlib`):** `type`, `tostring`, `tonumber`,
  `assert`, `error`, `select`, `raw*`, `next`, `pairs`, `ipairs`,
  `getmetatable`/`setmetatable`, `print` (host sink); the complete `math`
  library including Lua 5.4 `xoshiro256**` random; `string` patterns,
  `find`/`match`/`gmatch`/`gsub`, `format`, `pack`/`unpack` and the rest;
  `utf8` including `utf8.codes`; `table` (`concat`, `insert`, `remove`,
  `move`, `pack`, `sort`, `unpack`). A shared string metatable is installed,
  so `("abc"):upper()` and `getmetatable("x")` behave as in Lua.
- **Multi-result natives:** the additive `NativeMultiFn` registry delivers the
  full result list of standard-library functions, so `local a, b =
  string.find(...)`, `select('#', f())` and `table.unpack` arguments work. The
  single-value `NativeFn` surface is unchanged for embedders.
- **Host libraries:** `State::capabilities()` is the single authority for
  `io`, `os`, `package`, `coroutine` and `debug`; `HostPolicy` is a builder
  onto it. The default record denies everything, so `ccamr::run` and a default
  `State` are sandboxed; `HostPolicy::development(root)` opts in explicitly.
  Denied operations raise `StateError(ErrorKind::unsupported)`.
  `os.execute`/`os.exit` and native C module loading are always refused:
  absence of IO is not a sandbox, and subprocesses are outside the hermetic
  contract.
- **GC wiring:** source-level `collectgarbage('count'/'step'/'collect'/'stop'/
  'restart'/'isrunning')` is routed to the executing VM's `GcHeap`, with
  automatic table-store barriers and frame roots; unsupported Lua modes refuse
  explicitly. Strings are values, not GC objects (see `docs/gc.md`).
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
| VMWeave | yes | prototype | reviewed spec `vmweave/ccamr_bytecode.lua` + `lower_to_tape` from verified bytecode into the pinned tape ABI (`tape.hpp`) + hand-written inline tape runtime (`vmweave_runtime.hpp`, arithmetic/string/branch subset) |
| native amd64/aarch64/riscv64 | **no** | unavailable | none; `native/amd64_emit.hpp` is a non-installed four-instruction W^X proof of concept |

VMWeave's generated C is **not** shipped as a header: it contains external
non-inline symbols and does not link from two translation units. The shipped
tape runtime is hand-written and reviewed; it consumes a validated tape
lowered from verified bytecode, but it still executes only the arithmetic,
comparison, string, branch, `ERROR` and single-`RETURN` subset. Tables, calls,
closures/upvalues, varargs, coroutines, to-be-closed unwinding and GC hooks
fail explicitly, and `SETLIST`/`JMP`-metadata forms are rejected by lowering
rather than guessed. There is no native Lua code generation.

## Known gaps and divergences

These are explicit, not silent: unsupported operations raise
`ErrorKind::unsupported` or `ccamr::Error` with a diagnostic.

- No claim of Lua 5.4 conformance. The differential corpus has 58 programs
  (50 pass, 8 documented skips) and is a default CTest that uses a reference
  `lua5.4` when present; without one it reports `Skipped`, never a pass.
- `pcall`, `xpcall` and `error(value, level)` are implemented with arbitrary
  error values and handler failures, and a yield inside a protected call works:
  protected frames are resumable. `<close>` handlers run on error in reverse
  order.
- `coroutine.resume`/`yield` carry all values in both directions, return values
  arrive on completion, and `wrap`, `status`, `running`, `isyieldable` and
  `close` are implemented.
- `string.gsub` function replacements and function-valued `table.sort`
  comparators work through the VM call seam; yielding across those library
  callbacks is refused with an explicit error.
- `<const>` assignment is rejected; `<close>` runtime semantics are partial.
- String ordering is byte-wise (no `strcoll`); some error-message text and
  argument names differ from Lua (for example `sort` instead of `table.sort` in
  one diagnostic); `math.random` seed defaults are fixed unless seeded.
- Error positions follow Lua's chunk-id rules (`@file`, `=id`, literal source
  text) and match Lua 5.4 byte-for-byte for levels 0/1/2/9 with a named chunk;
  a chunk compiled without a name defaults to `=ccamr`, so `run(source)`
  reports `ccamr:line:`.
- `io.open` returns real userdata with `read`/`write`/`seek`/`close`/`flush`/
  `lines`/`setvbuf` and `io.lines` works. `io.popen`, `os.execute` and
  `os.exit` are refused by policy; `os.time(table)` and `os.date("*t")` remain
  partial.
- A `Machine` owns its per-execution `GcHeap`. `run()`/`VM::execute` still
  transport nil/boolean/integer/float/string only; `run_retained`/
  `VM::execute_retained` return an `ExecResult` that keeps the machine and heap
  alive, with `value()`, `get`/`get_field` and `call()`.
- `ccamr_c.h` requires one translation unit to define
  `CCAMR_C_IMPLEMENTATION`. ABI 1.0 is **frozen**: raw table accessors
  (`ccamr_gettable`/`ccamr_settable`/`ccamr_rawlen`/`ccamr_next`), owned value
  lists with detected double release, error codes and single-threaded use.
- The collector is bounded incremental mark/sweep with working
  `collectgarbage('incremental'/'setpause'/'setstepmul'/'step'/'stop'/
  'restart'/'isrunning')` tuning; `'generational'` is refused explicitly and
  Lua strings remain `Value` payloads rather than GC objects.
- VMWeave executes tables, calls, closures, metamethods and multiple results
  by decoding the re-verified tape into the reference machine; an independent
  tape object runtime and the generated C runtime are not shipped. Native amd64
  is a real in-process emitter for a documented integer/float subset, only for
  an explicit `x86_64-*-linux-gnu` target, and can also write a relocatable
  ELF64 object; AArch64 and RISC-V are unavailable.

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
