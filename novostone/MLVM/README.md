# MLVM

MLVM is an in-progress C11, header-only translation of
`.aux/sources-of-truth/langsys`. Headers live in top-level subsystem directories;
include them as, for example, `MLVM/interp/interp.h`. Each subsystem's generated
`modules.h` provides a named catalog entry for every kernel declared in that
source subsystem. For example, `mlvm_interp_stack_vm_entry()` returns the entry
for `langsys.interp.stack_vm`. Pass an entry to `mlvm_catalog_advertisement()`
for an owned advertisement, or to `mlvm_catalog_kernel()` to bind it to an
executor. Regenerate these headers with `python3 novostone/MLVM/tools/catalog_gen.py`.
Consult each header for its types, ownership rules, and supported operations.
The polyhedral header additionally requires ISL headers and library.

The translation is **not complete**. Many source modules advertise operations
but execute a generic fallback rather than the algorithms their names describe.
Several translated interfaces expose typed projections of those fallback results,
not the complete Python object, serialization, or metadata behavior. Substantive
analysis, transform, polyhedral, and vtable implementations also cover only a
subset of their source modules. Do not treat the presence of a kernel name as
evidence that its advertised algorithm is implemented.

To build and run the available standalone tests:

```sh
cmake -S novostone/MLVM -B build/mlvm -DBUILD_TESTING=ON
cmake --build build/mlvm
ctest --test-dir build/mlvm --output-on-failure
```

The polyhedral test is enabled when `pkg-config` finds `isl`; otherwise it is
skipped. Other headers do not require ISL merely because they are installed
alongside the polyhedral header.
