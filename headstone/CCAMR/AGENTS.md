# CCAMR: completion guide

CCAMR is intended to become a self-contained, header-only C++ Lua
implementation with standard libraries under `ccamr::stdlib`, compiling to a
VM generated with `limestone/vmweave` and to native amd64, AArch64 and RISC-V
code. Its compatibility target is Lua 5.4, with deviations documented and
optional extensions explicitly gated. `README.md` is the current capability
list. Full Lua conformance remains open.
Read the `@implstring` directives in every public header and keep them and this
guide consistent as code progresses.

## Constraints and integration boundaries

- Consumers must only need the installed `include/ccamr` tree and the C++17
  standard library: no linked Lua, VMWeave, Firestone or Libstone libraries,
  subprocess, generator, or source checkout. Avoid global mutable state and
  ensure inline/ODR correctness across translation units. Build-time generation
  may use Libstone Pebbles; check in reviewed, reproducible generated artifacts
  with required licenses and preserve hermeticity.
- `amalgam8/Opcodes.am8` genuinely generates the current opcode header.
  Amalgam8 uses Firestone LibDSL itself. Firestone libraries such as `liblr`,
  `libir`, `libsema`, `libvm`, `libbignum`, `librewrite` and `libmemory` are
  candidates for frontend, IR, runtime and compiler development. Check their
  APIs, licenses, dependency graphs, and Amalgam8 bundle catalog first; do not
  imply a dependency is bundled when it is not or force unnecessary dependencies
  into consumers. Consult `cornerstone/Amalgam8/docs/catalog.md` and compare
  generated files deterministically. Avoid duplicating namespaces/types if two
  generated headers bundle the same underlying component.
- VMWeave currently consumes a Lua VM description, generates a C runtime and
  STK-00, and can lower through MachineIR and a host toolchain. The supplied
  `vmweave/integer_prototype.lua` and smoke test validate this build-time path;
  they are **not** a Lua VM or CCAMR bytecode lowering. Abstract VMWeave signed
  arithmetic traps on overflow, while Lua's integer arithmetic wraps. Do not
  map these operations directly without fixing semantics and testing edge cases.
  The checked-in C++17 dispatch header is packaged from VMWeave generator
  output. Keep the generator and its Lua/Kaguya dependencies outside the
  consumer interface.
- Do not claim native target support based on a target enum or on compiling a
  C interpreter with a host compiler. Record real target triples, ABI, object
  format, relocation, machine code and linker/toolchain availability. The
  backend-status API reports a target unavailable whenever no tested artifact
  exists for it.

## Current boundaries

`docs/STATUS.md` is the maintained snapshot and `README.md` is the consumer
summary; both must match tested behaviour. In brief:

- `lexer.hpp`, `parser.hpp` and `ast.hpp` cover the documented Lua 5.4
  grammar with exact spans and `Limits` bounds.
- Gradual typing annotations survive AST serialization and source regeneration.
  `type_check.hpp` checks them when selected by `--check-type` or the C++ API.
  The Lua `typing` library constructs terms and explicitly calls their
  optional callbacks; source checking does not run those callbacks.
- `ir.hpp`/`ir_verify.hpp`/`serialize.hpp` define a verified semantic IR;
  `bytecode.hpp` lowers it and re-verifies the executable form. The reference
  interpreter (`vm.hpp`/`callframe.hpp`) executes that subset with frames,
  closures/upvalues, varargs, multiple results, tables/metamethods, errors,
  limits and coroutines. The generated VMWeave dispatch shares these runtime
  semantics and fetches directly from verified tape cells.
- `value.hpp`/`object.hpp`/`gc.hpp`/`table.hpp`/`metamethod.hpp` provide the
  value model, heap objects, bounded mark-sweep GC, tables and metamethods.
- `stdlib*.hpp` and `host_policy.hpp` implement the documented library subset;
  unsupported facilities raise explicit `unsupported` errors. Iterators
  (`pairs`/`ipairs`/`string.gmatch`/`utf8.codes`), multi-result natives and the
  shared string metatable are installed. The VM also supplies `pcall`/`xpcall`,
  `coroutine.wrap`, function-valued replacements/comparators, `__tostring`
  dispatch and file handle methods. Calendar operations use the clock capability.
- `state.hpp`/`embed.hpp`/`ccamr_c.h` provide isolated states and embedding;
  the C surface publishes ABI 1.0 with tagged value transport, C callbacks,
  owned result lists and raw table accessors. `run()`/`VM::execute`/
  `state_execute` transport nil/boolean/integer/float/string; use retained
  execution when a C++ object result needs its heap to stay alive.
- VMWeave is a validated prototype with generated inline tape dispatch.
  The amd64 scalar subset has an in-process Linux emitter and ELF64 object
  writer, reachable only through an explicit `x86_64-*-linux-gnu` target.
  AArch64 (AAPCS64) and RV64 (LP64D, M/F/D) have Linux W^X execution on a
  matching host and cross-host ELF64 object emission for the scalar subset of
  verified bytecode. Their object entry points require a native context and
  prototype function table; at the milestone that recorded the evidence, both
  linked objects and JIT images ran under QEMU user emulation. That run is a
  historical record, not something this tree re-executes; `backend_status` is
  authoritative for a given host.
- No Lua 5.4 conformance claim is made. The reference evaluator is not a
  security boundary or a sandbox.

## CLI & REPL

The optional tools are CMake targets (`-DCCAMR_BUILD_CLI=ON`,
`-DCCAMR_BUILD_REPL=ON`) built from `tools/cli.cpp` and `tools/repl.cpp`.
They are development-only and never part of the installed consumer interface.
They use bounded standard-input reading: Firestone's
`firestone/libdsl/LibDSL.hpp` currently requires C++20, while this project is
C++17, so it cannot be used in the consumer path.

`-DCCAMR_BUILD_ICCAMR=ON` separately enables `iccamr`, the POSIX Amalgam8
REPLGen console in `repl/`. Its generator and C++20 dependencies are private
to the development executable. See `repl/README.md` for the console contract.

## Completion phases

1. **Specify and test Lua 5.4.** Pin an exact upstream version, supported
   integer/float configuration, platform/ABI assumptions, licensing and known
   divergences. Build a differential corpus against an independently installed
   Lua 5.4; use its official tests when legally and practically available.
   Keep language, runtime, library and error-observability compatibility distinct.
2. **Frontend.** Complete tokens, keywords, long strings/comments, decimal and
   hexadecimal numerals, string escapes, precise spans and limits. Implement all
   statements and expressions, associativity, labels/goto restrictions,
   attributes (`<const>`, `<close>`), functions/closures, method syntax,
   constructors and correct varargs. Scope locals, globals via `_ENV`, labels
   and upvalues correctly; retain source data for diagnostics/debugging.
3. **Runtime model.** Implement exact Lua value semantics for tables, functions,
   userdata, threads, strings and numbers, keys, identity, metatables and
   metamethods. Support lexical closures and shared upvalues, Lua's result-list
   adjustment, varargs, protected calls, errors, finalizers and to-be-closed
   unwinding. Add generational/incremental GC, write barriers, weak references,
   roots and safe cleanup with resource limits; test cycles and ownership.
4. **Intermediate representation.** Introduce versioned semantic IR, precise
   operands, constants, source spans, lexical/debug metadata, call frames,
   branches, closures, variable-result calls, exception/yield edges, safepoints
   and GC roots. Specify integer overflow, numeric coercion, table operations and
   metamethod fallback once; validate before execution. Retain the reference
   interpreter as a correctness oracle. Add serialization only after validation,
   versioning, bounds, portability and untrusted-input safety are specified.
5. **Nested standard library.** Fully implement the Lua 5.4 base, coroutine,
   package, string, utf8, table, math, io, os and debug APIs in
   `ccamr::stdlib`, using per-state registries and `_ENV` rather than globally
   mutable symbols. Implement module loading, preloads, searchers, streams,
   locale/platform behavior, exact argument checks and multi-results. Separate
   host capabilities for filesystem, process and native module access and
   disable only by documented host policy; absence of IO does not make a sandbox.
6. **VMWeave backend.** Design a VMWeave spec with pinned opcode numbers and a
   tagged/object value ABI or safe handles, constant pools, calls, stack frames,
   upvalues, GC and exception/yield support. Reconcile its C handler APIs and
   stack effects with Lua semantics and reference execution. Generate a reviewed
   hermetic header-only runtime and translate verified IR to validated tapes.
   Test each instruction and complete programs, including malformed tape,
   overflow, nil/false, closures, coroutine and GC behavior. Review generated C
   trust boundaries; VM descriptions and foreign C bodies are trusted inputs.
7. **Native backends.** Lower the same verified IR to MachineIR and target
   amd64, AArch64 and riscv64. Specify OS calling conventions and stack
   alignment, register allocation, callee saves, relocations, code models,
   indirect calls, barriers, exact runtime ABI, safepoints, stack maps,
   deoptimization if needed, errors and coroutine unwinding. Integrate Archon,
   instruction selection, register allocation, assembler/object/linker facilities
   where their actual APIs permit. Preserve header-only distribution: emit code
   or object bytes at runtime using an in-process backend, or explicitly expose
   separately built offline tools as optional development utilities; no hidden
   compiler/linker process. Cross-test real targets (hardware or emulation),
   compare output and behavior against the reference VM and Lua 5.4, and report
   unsupported triples honestly. Do not confuse VMWeave's native host lowering
   with a complete CCAMR Lua native backend.
8. **Embedding and API.** Design caller-owned isolated states, allocation and
   error policy, stable C++ embedding API, optional C-ABI strategy, host-call
   lifetimes, safe reentrancy and threading rules. Do not add a linked runtime
   dependency merely to support optional bindings. Document public API and ABI
   stability, capability controls, platform support and exceptions.
9. **Quality gates.** Maintain multi-translation-unit and independent-header
   builds under GCC/Clang with strict warnings, clean installation and external
   CMake consumers, generated-source reproduction, fuzzing, ASan/UBSan,
   malformed-input/stack/limit tests and Lua differential tests. Add regression
   tests per bug and VM/native parity tests for every promoted feature. Testing
   a VMWeave prototype is not testing the eventual Lua backend.

## Development checks

Follow the build commands in `README.md` and `docs/build.md`, and the
regeneration plus optional VMWeave smoke commands in `docs/backends.md`.
Regenerate `Opcodes.am8` in a temporary directory and review the
output before replacing the checked-in header. Extend tests with each change;
keep support claims in `README.md` and `backend_status` aligned with reality.
