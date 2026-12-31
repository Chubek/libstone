# MLVM

Start with [BUILD.md](BUILD.md) and the [tutorial](TUTORIAL.md). See
[ARCHITECTURE.md](ARCHITECTURE.md) for the public entry points,
[COMPLETION.md](COMPLETION.md) for verified features and open work, and
[coverage.json](coverage.json) for operation-by-operation coverage.

MLVM groups its C11 and C++ interfaces by subsystem. Headers live in
directories such as `ir`, `backend`, `runtime`, and `optimization`;
include them as, for example, `MLVM/interp/interp.h`. Each subsystem's generated
`modules.h` provides a named catalog entry for every kernel declared in that
source subsystem. For example, `mlvm_interp_stack_vm_entry()` returns the entry
for `langsys.interp.stack_vm`. Pass an entry to `mlvm_catalog_advertisement()`
for an owned advertisement, or to `mlvm_catalog_kernel()` to bind it to an
executor. Regenerate these headers with `python3 novostone/MLVM/tools/catalog_gen.py`.
Consult each header for its types, ownership rules, and supported operations.
The polyhedral header additionally requires ISL headers and library.

## Native backend

`MLVM::bekern` builds the C++20 backend. Include `MLVM/backend/native.h`
and call `mlvm_bekern_run(name, payload, options)` from C or C++. The result
uses the owned `mlvm_k_value` envelope; release it with `mlvm_k_free()`.
Use an `"operation"` option to select an operation, or pass `NULL` to run the
first advertised operation. Both `bekern.*` and `domainlet.bekern.*` names are
accepted.

```c
mlvm_k_value *result = mlvm_bekern_run("bekern.arch.bfd_targets", NULL, NULL);
/* Inspect the result. */
mlvm_k_free(result);
```

The shared catalog exposes backend operation contracts and architecture
metadata through `mlvm_catalog_find()` and `MLVM/backend/native_modules.h`. Its
native input is `backend/catalog.json`. Neither building nor running the backend
requires Python. ILKERN pipelines can invoke BEKERN stages by name.
BEKERN stages receive the current object as their payload, so keys such as
`instructions` and `target_rules` are available directly. ILKERN's
`select_universal` operation also uses the native BEKERN solver.

SPIR-V IDs and Wasm local indices are numeric. CO-RE records are not marked
resolved without resolution information. The catalog describes built-in
targets; it does not dynamically discover SLEIGH processor definitions.

## Subsystem coverage

The [coverage manifest](coverage.json) distinguishes executable operations,
record projections, optional providers, and operations that return
`unimplemented-operation`.

## Compiler dispatch

The `MLVM::ilkern` CMake target builds native C++20 implementations from
`.aux/sources-of-truth/ilkern`. Include `MLVM/ir/compiler.h` and call
`mlvm_ilkern_run(name, payload, options)` from C or C++. The result uses the
same owned `mlvm_k_value` tree and result envelope as `mlvm_kernel_run`.
`options` may contain `"operation"`; pass `NULL` to run the first advertised
operation. Both `ilkern.core.il_module` and `domainlet.ilkern.core.il_module`
resolve to the same entry.

The compiler dispatcher shares the catalog and diagnostics with the native
backend. It also runs compiled LANGSYS operations, including code generation,
interoperability, and intrinsics, using their `langsys.*` catalog IDs.
Header-only clients use `mlvm_catalog_kernel()` for the executors supplied by
the C headers. Routes to polyhedral execution require libisl. See the
[coverage manifest](coverage.json) and [COMPLETION.md](COMPLETION.md) for
operation-specific support and provider requirements. The named IR, memory,
and transformation payloads are documented in
[`memory/catalog_contracts.h`](memory/catalog_contracts.h).

For asynchronous tasks and plugins, link `MLVM::interop_lifetimes`, include
`MLVM/interop/lifetimes.h`, and pass a host-owned context to `mlvm_interop_run`.
Native plugins additionally require `MLVM_WITH_INTEROP_PLUGINS` and the
Tourchstone dynload and SequentIR targets in the enclosing CMake build.
For live native FFI bindings and callbacks, see [Native FFI capabilities](ffi/CAPABILITIES.md).

### Scripting

`ilkern.metaprog.script_bridge` runs trusted source through Extens1bl. Its
`eval_block` operation takes `code`, optional `language` (`ccamr` by default),
and optional `captures` symbol records. Scripts may call `ldomil.define_i64`,
`ldomil.define_bool`, `ldomil.define_f64`, `ldomil.define_string`,
`ldomil.define_nil`, `ldomil.emit`, `ldomil.emit_bytes`, `ldomil.emit_string`,
and `ldomil.emit_integer` through the registry. Run `describe_bridge` to list
the enabled languages. DOMIL source can embed `.script LANGUAGE` blocks
terminated by `.end`. CCAMR's `.lua` and the old `ilkern.metaprog.lua_bridge`
ID provide the original `ldomil` call syntax through the same provider.

For applications, link `MLVM::scripting` and include
`MLVM/interop/extens1bl.hpp`. `register_ccamr_check()` registers
`mlvm.check_ccamr` for parse/lower/verify without execution; the CLI registers
the same function. [DIALECTS.md](DIALECTS.md) covers schema authoring and the
shared scalar IR. Existing explicit host adapters remain available to
callers embedding their own CCAMR, Xtl, or MuLL runtimes.

The `ilkern.compose.pipeline` kernel accepts a stage list and threads each
stage's `result.value` into the next stage's payload. For example:

```json
{
  "data": {
    "data": {"term": {"kind": "Identifier", "name": "old"}, "rules": {"old": "new"}},
    "stages": [
      "ilkern.frontend.rewrite_import",
      {"module": "ilkern.frontend.semantic_import", "operation": "collect_bindings"}
    ]
  }
}
```

The pipeline stops on a failed stage and reports which stage failed. The
standalone build needs a C++20 compiler for the BEKERN and ILKERN libraries;
existing C headers remain usable directly from C11. For an installed build,
use `find_package(MLVM REQUIRED)` and link `MLVM::bekern` or `MLVM::ilkern`.
A C application that links either static library through CMake should enable
both `C` and `CXX` so CMake selects the C++ linker.

To build and run the available standalone tests:

```sh
cmake -S novostone/MLVM -B build/mlvm -DBUILD_TESTING=ON
cmake --build build/mlvm
ctest --test-dir build/mlvm --output-on-failure
```

The polyhedral test is enabled when `pkg-config` finds `isl`; otherwise it is
skipped. Other headers do not require ISL merely because they are installed
alongside the polyhedral header.
