# CCAMR integration status

The compatibility target is Lua 5.4.9 ([specification](spec/lua54.md)).
The default differential corpus has **62 passing programs and no skips** when
run against Lua 5.4.9. CTest skips the differential gate if Lua 5.4 is absent.

## Current status

| Area | Tested behavior and remaining gaps |
| --- | --- |
| Frontend and reference VM | The verified pipeline supports closures, varargs, multi-result calls, metatables, protected calls and coroutines. For-loop variables and block locals get fresh captures on each iteration. Scope exits via `break` and `goto` close abandoned locals. Globals use the lexically visible `_ENV`, and open returns keep their fixed prefix. Numeric `for` handles Lua coercion, integer boundaries and float steps; some error diagnostics still diverge. |
| Libraries | `load` accepts verified text from strings or readers. `loadfile`, `dofile`, and source `require` honor host policy. Binary chunks, custom package searchers and parts of `debug` remain unavailable. `tostring`, `print`, and `%s` honor `__tostring`; the clock capability enables calendar tables. |
| GC and embedding | Incremental and generational modes, weak tables and finalizers. Scheduling heuristics and byte accounting still differ from upstream. Retained C++ results keep their heap alive; non-retained calls return scalars. The single-threaded C ABI 1.0 includes value lists and raw table accessors. |
| VMWeave | Generated C++17 dispatch directly over verified tape ABI 4 cells for scalar and managed frames; the opcode semantics, frames and GC are shared with the reference VM. Dynamically loaded bytecode is reported as mixed execution. |
| Native | Scalar emitters for Linux x86-64, AArch64 and RV64. AArch64 AAPCS64 and RV64 LP64D JITs and linked ELF64 objects ran under QEMU. Managed Lua values and full native Lua execution remain unsupported. |
| Test coverage | GCC strict: 33/33 CTests passed, including standalone-header builds, multi-TU checks, the install consumer, and the Lua 5.4.9 corpus. All six opt-in official files passed: `bwcoercion.lua`, `closure.lua`, `gengc.lua`, `goto.lua`, `utf8.lua`, and `vararg.lua`. |

The official-suite runner explicitly enables builtin module access for files
that require `debug`, without granting filesystem or native-module access.

The VM implements `debug.getupvalue`, `debug.setupvalue`, `debug.upvalueid`,
and `debug.upvaluejoin`, including joins affecting active and suspended calls.
`string.gmatch` iterators are independent, but their debug-visible native
captures differ from Lua's. Known upstream failures include incremental GC
step pacing in `gc.lua` and a malformed-pattern assertion in `pm.lua`.
Shutdown runs reachable Lua `__gc` finalizers. `string.dump` emits Lua 5.4 chunks for a [documented subset of closures](stdlib.md).

## Integration history

The following sections record earlier snapshots. Their test counts and
limitations reflect those milestones.

### Evidence baseline

All commands run from the worktree root, with build directories outside the
source tree:

```sh
cmake -S . -B /tmp/ccamr-strict -DCCAMR_STRICT=ON
cmake --build /tmp/ccamr-strict -j
ctest --test-dir /tmp/ccamr-strict --output-on-failure      # 22/22 passed

cmake -S . -B /tmp/ccamr-san -DCCAMR_STRICT=ON \
  -DCCAMR_SANITIZE=address,undefined
cmake --build /tmp/ccamr-san -j
ctest --test-dir /tmp/ccamr-san --output-on-failure         # 23/23 passed

cmake -S . -B /tmp/ccamr-cli -DCCAMR_STRICT=ON -DCCAMR_BUILD_CLI=ON
cmake --build /tmp/ccamr-cli -j
ctest --test-dir /tmp/ccamr-cli --output-on-failure         # 22/22 passed
```

The strict gate covers: one standalone translation unit per public header, the
umbrella `ccamr.hpp`, a dedicated two-TU ODR/ABI check, every
`tests/*_test.cpp`, the install-tree consumer, the differential conformance
corpus, and the embedding fixtures. The sanitizer gate adds
`ccamr_sanitizer_presence`, which proves the instrumentation is actually
linked rather than silently absent.

With `lua5.4` on `PATH` (5.4.9) `ccamr_conformance` runs **26 corpus programs
and passes**. Without a reference Lua it exits 77 and CTest reports
`Skipped`; that is not a pass and is never counted as one.

| Area | State | Evidence |
| --- | --- | --- |
| Phase 1: Lua 5.4 pin / divergence policy | partial | `docs/spec/lua54.md`, `tests/conformance/` corpus (26 programs); no upstream suite import |
| Phase 2: lexer, source spans, parser, AST, labels | implemented for the documented grammar | `lexer.hpp`, `parser.hpp`, `ast.hpp`, `docs/frontend.md`, `docs/parser.md`, `tests/lexer_test.cpp`, `tests/parser_test.cpp` |
| Phase 3: values, tables, objects, GC, closures, coroutines | implemented subset, bounded | `value.hpp`, `number.hpp`, `table.hpp`, `object.hpp`, `gc.hpp`, `metamethod.hpp`, `docs/values.md`, `docs/tables.md`, `docs/gc.md`, `tests/value_test.cpp`, `tests/table_test.cpp`, `tests/gc_test.cpp` |
| Phase 4: IR, verifier, optimisation, serialization, bytecode, interpreter | implemented subset, verifier-gated | `ir.hpp`, `ir_verify.hpp`, `serialize.hpp`, `bytecode.hpp`, `callframe.hpp`, `vm.hpp`, `docs/ir.md`, `docs/bytecode.md`, `docs/vm.md`, `tests/ir_test.cpp`, `tests/bytecode_test.cpp`, `tests/vm_test.cpp` |
| Phase 5: base/math/string/utf8/table libraries | implemented except the explicit refusals below | `stdlib*.hpp`, `docs/stdlib.md`, `tests/stdlib_test.cpp`, `tests/stdlib_iter_test.cpp`, `tests/native_multi_test.cpp` |
| Phase 5: io/os/package/coroutine/debug + policy | policy-gated subset, one capability record | `host_policy.hpp`, `stdlib_io/os/package/coroutine/debug.hpp`, `docs/capabilities.md`, `tests/host_test.cpp` |
| Phase 6: VMWeave | tape lowering + differential-tested executor subset | `tape.hpp`, `vmweave_runtime.hpp`, `vmweave/`, `docs/backends.md`, `tests/backend_test.cpp`; generated C deliberately not shipped |
| Phase 7: native amd64/aarch64/riscv64 | **unavailable** | no Lua code generation; only a non-installed four-instruction amd64 W^X proof of concept |
| Phase 8: embedding and C surface | implemented subset, C ABI 1.0 | `state.hpp`, `embed.hpp`, `ccamr_c.h`, `docs/embedding.md`, `tests/embed_test.cpp`, `tests/embed_c_test.c`, `tests/embed_helpers.hpp` |
| Phase 9: quality gates | implemented | strict header checks, ODR two-TU test, sanitizer configuration + presence check, opt-in clang libFuzzer smoke (`CCAMR_BUILD_FUZZERS=ON`), install consumer, malformed-input/limit tests (`tests/quality_test.cpp`, `tests/backend_test.cpp`, `tests/integration_test.cpp`) |

### Executable end-to-end subset

The reference interpreter executes the verified bytecode produced from source
for: integer/float arithmetic and comparisons; strings and concatenation;
tables, field/index access, constructors and the `table` library bridge;
globals through `_ENV`; closures and shared upvalues; calls, method calls and
tail calls; fixed and open multi-result lists, varargs and adjustment;
`if`/`while`/`repeat`/numeric and generic `for`/`break`; `goto`; errors with
spans; and basic coroutine resume/yield.

Round 2 added and `tests/integration_test.cpp` now asserts:

- full result lists through the `NativeMultiFn` registry (`string.find`,
  `table.unpack`, `select('#', ...)` including an open call argument);
- real `pairs`, `ipairs`, `string.gmatch` (with captures) and `utf8.codes`
  iterators via hidden VM-registered entry points;
- the shared string metatable: `("abc"):upper()`, `("abc"):sub(2)`,
  `getmetatable("x").__index == string`;
- sandboxed vs development host policy through the same `run()` entry point
  (denial is `ErrorKind::unsupported`; `HostPolicy::development(root)` allows
  the same operation);
- source-level `collectgarbage('count')` on the executing VM heap, and explicit
  refusal of `generational`/`incremental`;
- the frozen C ABI constants in a C++ consumer, plus the link-level `embed_c`
  (pure C11) and `embed_two_unit` fixtures now registered in the default gate.

### Explicit refusals

- `pcall`/`xpcall`; no Lua-level error catching.
- `coroutine.resume` beyond `ok` plus the first value; `coroutine.wrap`.
- `string.gsub` function replacements; function-valued `table.sort`
  comparators; `dofile`/`load`/`loadfile`.
- `collectgarbage` modes this collector does not implement (`generational`,
  `incremental`, `setpause`, `setstepmul`).
- `os.execute`, `os.exit`, native C modules, `io.popen`, `io.lines` iterators,
  file handle methods (`f:read`/`f:write`; handles are registry records).
- Non-`"C"` locales; byte-wise string ordering.
- `ccamr_c.h` object/table accessors and coroutines/pcall from C; C ABI 1.0 is
  frozen but intentionally narrow.
- Object values returned from `run()`/`VM::execute`/`state_execute` decay to
  nil because the per-execution heap dies with the machine.
- VMWeave tape execution of tables, calls, closures/upvalues, varargs,
  coroutines, to-be-closed and GC hooks; `SETLIST` and `JMP`-metadata lowering.

### Work remaining at the time

Measured after the fourth wave. Everything below either refuses explicitly or
is documented as a divergence.

1. **Independent tape object runtime.** Lowering and a validated tape ABI
   exist, but tables, calls, closures and metamethods still execute by decoding
   the tape back into the reference machine; the generated C runtime is not
   shipped. An independent tape object runtime is the remaining phase-6 work.
2. **Native breadth.** amd64 is a prototype emitter for a documented
   integer/float subset and now also writes a relocatable ELF64 object
   (sections, symbols, `SHT_RELA`); AArch64 and RISC-V have no emitter, and no
   linker/ABI end-to-end exists for any target.
3. **Upstream Lua suite.** The opt-in `-DCCAMR_LUA_TESTS_DIR` manifest hook
   exists; no upstream copy is supplied or imported, so breadth is limited to
   the committed corpus.
4. **GC parity.** Incremental mark/sweep with `pause`/`stepmul`/`stepsize`
   tuning and exact byte accounting; generational/concurrent collection is
   refused, and Lua strings remain `Value` payloads rather than GC objects.
5. **Conformance polish.** Some diagnostic argument names still differ from Lua
   (for example `sort` where Lua says `table.sort`), long-running
   malformed-input campaigns are opt-in, and `<close>` on coroutine close is
   partial.
6. **Threading.** The C ABI is frozen at 1.0 for single-threaded use; no
   thread-safe state handoff or locking policy is specified.
7. **Library policy surface.** `io.popen`, `os.execute` and `os.exit` remain
   policy refusals, and `dofile`/`load` are unavailable.

### Round-4 outcome

Wave 4 (two layer owners) plus one finisher landed:

- **Yieldable protected calls:** `pcall`/`xpcall` now run as resumable frames,
  so a yield inside them works (`resume` returns the yielded values, then the
  protected call's results); `<close>` runs on error, in reverse order, with
  error replacement; handler failures still produce `error in error handling`.
- **Closure-consuming seams:** `string.gsub` function replacements and
  function-valued `table.sort` comparators call back into the VM; a yield
  across those library callbacks is refused with an explicit error.
- **Object-valued results:** `run_retained`/`VM::execute_retained` return an
  `ExecResult` that keeps the machine and heap alive, with `value()`,
  `get`/`get_field` for tables and `call()` for functions.
- **Exact error positions:** chunk ids follow `luaO_chunkid` (`@file`, `=id`,
  literal source text), the default chunk id is `=ccamr`, and positions for
  levels 0/1/2/9 are byte-identical to Lua 5.4.9 for a named chunk.
- **GC parity:** `collectgarbage` gains `incremental`/`setpause`/`setstepmul`/
  `step`/`stop`/`restart`/`isrunning` with a bounded step budget and a
  pause-scaled allocation trigger; byte accounting matches the heap counter;
  `generational` is refused with a precise message.
- **Frozen C ABI 1.0:** tag/layout guarantees, value lifetimes, owned
  `ccamr_values` lists with detected double release, table accessors, error
  codes and threading limits, tested from C11 and a two-TU C++ fixture.
- **Native object evidence:** amd64 emits a real relocatable ELF64 object for
  the documented subset; `backend_status`/`backend_report()` match what is
  tested, AArch64/RISC-V stay unavailable.
- **Conformance:** locale pattern classes, exact error text where stable,
  committed fuzz seeds with an opt-in long mode, and the corpus at 58
  programs with a validated `SKIP.txt`.

Independently verified by the orchestrator (not self-reported):

```
cmake -DCCAMR_STRICT=ON                -> 0 errors
ctest                                  -> 30/30 passed (incl. corpus vs lua5.4)
cmake -DCCAMR_SANITIZE=address,undefined; ctest
                                       -> 31/31 passed
```

A differential harness (`tests/error_position_test.cpp`, plus a manual
`lua5.4` comparison during review) confirms byte-identical `error` positions
for levels 0/1/2/9 with an `@`-named chunk, and `ExecResult` was probed for a
retained table field read and a retained closure call.

### Round-3 outcome

Wave 3 (seven workers, one per remaining issue) landed:

- **Protected calls:** `pcall`, `xpcall` and `error(value, level)` with arbitrary
  error values, handler failures and exact positioning; a non-string error
  object survives every level. Yields inside pcall are refused explicitly.
- **Coroutines:** all values in both directions on `resume`/`yield`, return
  values on completion, `wrap`, truthful `status`, `running`, `isyieldable`,
  `close`, and stacks traced as GC roots.
- **File userdata:** `io.open` returns a real userdata handle with
  `read`/`write`/`seek`/`close`/`flush`/`lines`/`setvbuf`, `io.lines`,
  `io.type`, `__index` self-reference, `__gc`/`__close`, policy checks on every
  path, and documented refusals (`io.popen`).
- **Conformance:** corpus 26 -> 56 programs (49 pass, 7 documented skips),
  validated `SKIP.txt`, a no-lua `Skipped` path that is never counted as a
  pass, fuzz seed corpus and a bounded long mode, upstream manifest hook.
- **VMWeave:** tape execution of tables, calls, closures, metamethods and
  multiple results through the decoded, re-verified tape, differential-tested
  against the reference machine; generated C still not shipped.
- **GC and C surface:** exact byte recount for `collectgarbage('count')`,
  bounded step policy, weak userdata anchors, and C table accessors plus owned
  value lists behind ABI 1.0.
- **Native amd64:** a W^X in-process emitter and executor for a documented
  verified-bytecode subset, byte-level and differential tests, honest refusals
  for strings/tables/varargs/upvalues, and unavailable AArch64/RISC-V.

Independently verified by the orchestrator, not only self-reported:

```
cmake -S headstone/CCAMR -B verify-v3 -DCMAKE_BUILD_TYPE=Debug -DCCAMR_STRICT=ON
cmake --build verify-v3 -j12          # 0 errors
ctest --test-dir verify-v3            # 26/26 passed (incl. conformance vs lua5.4)
```

That run required one integration fix: `tests/integration_test.cpp` still
asserted `type(io.open(...)) == "string"` from the registry-handle era; it now
asserts `"userdata"`. A behavioural probe additionally confirmed
`pcall`/`xpcall` with table error objects, `error('L0', 0)`, multi-value
`resume`/`yield` (`2,3,20`), `coroutine.wrap`, `f:read`/`lines`/`io.type`,
`collectgarbage('count')`, and native amd64 availability for the explicit
`x86_64-unknown-linux-gnu` triple.

### Round-2 integration fixes

These were fixed surgically during this integration pass:

- `include/ccamr/ccamr.hpp` now includes `stdlib_base/math/string/table/utf8`
  and `tape.hpp` explicitly, so every public C++ header is reachable from the
  umbrella in dependency order (the strict per-header check already proves the
  umbrella is self-contained).
- `CMakeLists.txt` registers the embedding fixtures from
  `cmake/embed_abi.cmake` (guarded by `check_language(C)`), so the pure-C11
  value-transport test and the two-TU C ABI test run in the default gate. When
  no C compiler exists, configure prints that the two fixtures are skipped; the
  installed consumer interface stays C++17-only.
- Sanitizer builds link `ccamr_embed_c` with the sanitizer runtime (the fixture
  instruments the C++ shim object but its link options do not propagate).
- `vm.hpp` `VM::execute`/`state_execute` now decay object results to nil while
  the machine is still alive. Previously a table/function result from `run()`
  returned a dangling `Object*` (ASan heap-use-after-free in
  `tests/backend_test.cpp`'s differential corpus).
- `docs/backends.md`, `docs/vm.md` and the `backend_status` reference-VM
  blockers were updated: iterators are no longer refused; `pcall`/`xpcall`,
  comparators, replacements and object-result transport are the real gaps.
