# MLVM

Start with [BUILD.md](BUILD.md) and the [tutorial](TUTORIAL.md). See
[ARCHITECTURE.md](ARCHITECTURE.md) for the public entry points,
[COMPLETION.md](COMPLETION.md) for verified features and open work, and
[coverage.json](coverage.json) for operation-by-operation coverage.

MLVM includes an in-progress C11, header-only translation of
`.aux/sources-of-truth/langsys`. Headers live in top-level subsystem directories;
include them as, for example, `MLVM/interp/interp.h`. Each subsystem's generated
`modules.h` provides a named catalog entry for every kernel declared in that
source subsystem. For example, `mlvm_interp_stack_vm_entry()` returns the entry
for `langsys.interp.stack_vm`. Pass an entry to `mlvm_catalog_advertisement()`
for an owned advertisement, or to `mlvm_catalog_kernel()` to bind it to an
executor. Regenerate these headers with `python3 novostone/MLVM/tools/catalog_gen.py`.
Consult each header for its types, ownership rules, and supported operations.
The polyhedral header additionally requires ISL headers and library.

## BEKERN compiler backend

`MLVM::bekern` builds the C++20 backend. Include `MLVM/bekern/bekern.h`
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

The shared catalog exposes BEKERN operation contracts and architecture
metadata through `mlvm_catalog_find()` and `MLVM/bekern/modules.h`. Its
BEKERN input is `bekern/catalog.json`. Neither building nor running the backend
requires Python. ILKERN pipelines can invoke BEKERN stages by name.
BEKERN stages receive the current object as their payload, so keys such as
`instructions` and `target_rules` are available directly. ILKERN's
`select_universal` operation also uses the native BEKERN solver.

SPIR-V IDs and Wasm local indices are numeric. CO-RE records are not marked
resolved without resolution information. The catalog describes built-in
targets; it does not dynamically discover SLEIGH processor definitions.

## LANGSYS coverage

The translation is **not complete**. Many advertised operations return
`unimplemented-operation`. Structural operations and documented partial
implementations cover a subset of the Python object, serialization, or
metadata behavior. Do not treat the presence of a kernel name as evidence
that its advertised algorithm is implemented.

## ILKERN in C++

The `MLVM::ilkern` CMake target builds native C++20 implementations from
`.aux/sources-of-truth/ilkern`. Include `MLVM/ilkern/ilkern.h` and call
`mlvm_ilkern_run(name, payload, options)` from C or C++. The result uses the
same owned `mlvm_k_value` tree and result envelope as `mlvm_kernel_run`.
`options` may contain `"operation"`; pass `NULL` to run the first advertised
operation. Both `ilkern.core.il_module` and `domainlet.ilkern.core.il_module`
resolve to the same entry.

ILKERN and LANGSYS entries share `mlvm_catalog_find()` and
`mlvm_catalog_advertisement()`. The six ILKERN aggregate catalog entries retain
their source route metadata. Routes to LANGSYS preserve the target operation's
coverage and diagnostics. With libisl, the polyhedral routes
reuse MLVM's native ISL implementation. Other advertised operations without a
native executor report `unimplemented-operation`. These include ILKERN's
dynamic architecture bridge, several target-specific lowering operations,
FEKERN lexing and AST validation,
and full-source directive import and emission.

The Lua bridge supports literal `ldomil` calls through its restricted built-in
evaluator. It does not execute general Lua programs.

### Optional language adapters

See [Dialects](DIALECTS.md#multi-dialect-ir) for the shared C/C++ registry, the
Tria IR parser, and dialect schema authoring in CCAMR Lua and Xtl Tcl.

The C++20 headers `MLVM/interop/ccamr.hpp`, `mull.hpp`, and `xtl.hpp`
install a `mlvm_check_lua` native function (CCAMR and Xtl) or
`MLVM:CheckLua` (MuLL). Each accepts one source string and returns true after
MLVM parses, lowers, and verifies its CCAMR semantic IR; failures become
language errors. The source is not executed, and embedded NUL is rejected.
These checks use MLVM's default CCAMR limits and options, not those of the
calling runtime. They do not provide general language-to-MLVM lowering or a
sandbox. Link `MLVM::ir` and supply the appropriate CCAMR, LibDSL, or Xtl
headers and, for Xtl, its library. Call `mlvm::interop::install_ccamr(state)`,
`install_mull(runtime)`, or `install_xtl(interp)` explicitly. Duplicate names
are rejected by the installers.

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
