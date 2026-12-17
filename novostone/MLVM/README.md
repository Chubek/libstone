# MLVM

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

`bekern/` contains the Python backend for target descriptions, instruction
selection, scheduling, register allocation, layout, peepholes, and code
generation. From the repository root, run a kernel by its advertised name:

```sh
PYTHONPATH=novostone/MLVM python3 -c '
from bekern import run
result = run("bekern.regalloc.live_interval",
             {"instructions": [{"opcode": "const", "defs": ["v0"]}]},
             operation="compute_intervals")
print(result["result"])
'
```

`bekern.find_kernel(name)` returns a kernel and its advertisement, or `None`
for an unknown name. Both Python functions accept `bekern.*` and
`domainlet.bekern.*` names. For a CMake installation, put
`<prefix>/share/MLVM/python` on `PYTHONPATH` (using the configured data directory
if it differs from `share`). The Python package requires Python 3.10+.
Universal instruction selection uses `z3-solver`; SLEIGH integration uses
`domsleigh` and can use a library configured via `SLEIGH_LIB`.

C and C++ callers can include `MLVM/bekern/modules.h` or look up the same
canonical `bekern.*` names with `mlvm_catalog_find()`. The C catalog includes
the operation contracts and available architecture metadata. Execution is
provided by Python; to use a BEKERN entry with `mlvm_catalog_kernel()` from C,
pass an explicit executor.

## LANGSYS coverage

The translation is **not complete**. Many source modules advertise operations
but execute a generic fallback rather than the algorithms their names describe.
Several translated interfaces expose typed projections of those fallback results,
not the complete Python object, serialization, or metadata behavior. Substantive
analysis, transform, polyhedral, and vtable implementations also cover only a
subset of their source modules. Do not treat the presence of a kernel name as
evidence that its advertised algorithm is implemented.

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
their source route metadata. Routes to LANGSYS's default and extra executors
retain their existing structural behavior. With libisl, the polyhedral routes
reuse MLVM's native ISL implementation. Other advertised operations without a
native executor report `unimplemented-operation`. These include the dynamic
BEKERN architecture bridge, universal instruction selection, several
target-specific lowering operations, FEKERN lexing and AST validation,
and full-source directive import and emission.

The Lua bridge supports literal `ldomil` calls through its restricted built-in
evaluator. It does not execute general Lua programs.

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
standalone build needs a C++20 compiler for `MLVM::ilkern`; existing C headers
remain usable directly from C11.
For an installed build, use `find_package(MLVM REQUIRED)` and link
`MLVM::ilkern`. A C application that links the static library through CMake
should enable both `C` and `CXX` so CMake selects the C++ linker.

To build and run the available standalone tests:

```sh
cmake -S novostone/MLVM -B build/mlvm -DBUILD_TESTING=ON
cmake --build build/mlvm
ctest --test-dir build/mlvm --output-on-failure
```

The polyhedral test is enabled when `pkg-config` finds `isl`; otherwise it is
skipped. Other headers do not require ISL merely because they are installed
alongside the polyhedral header.
