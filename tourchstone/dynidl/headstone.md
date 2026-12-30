# Optional KrnIDL bridge

`dynidl/ccamr.hpp` integrates CCAMR with DynIDL and DynLOAD.
It requires the KernIR, DynIDL and DynLOAD headers, the KernIR hash
implementation, and DynLOAD's library. It is not part of CCAMR's standalone
header-only dependencies.

```cpp
ccamr::State state;
ccamr::krnidl::Import library(state, trusted_absolute_path, true);
auto result = ccamr::run(state, library.prelude() +
    "return krnidl.add(2, 3)");
```

The import reads the embedded KrnIDL, checks its digest, host ABI and dynamic
exports through DynIDL, opens the native library, and resolves functions
through DynIDL's typed API. The caller must explicitly approve native execution
and use a trusted, stable path; constructors run during loading. Metadata does
not make native code safe, validate its implementation, or prevent C undefined
behavior. Inspection/load is not a security boundary or an atomic file identity
check.

The supported complete signatures are `int(void)`, `int(int)`,
`int(int,int)`, and `unsigned int(unsigned int)`, with C default calling
convention and host ABI matching the metadata. Every exported interface
function must match one of these; otherwise import fails with an unsupported
signature error. Pointers, aggregates, floating point, variadics, other integer
types, other arities, and `void` returns are unsupported. Lua arguments must
be integers representable by the corresponding C type. Native integer overflow
and other function-specific preconditions remain the caller's responsibility.

`prelude()` constructs the `krnidl` table inside each executed chunk: CCAMR
`run` creates a fresh VM, so tables and closures must not be carried between
VMs. Keep the import alive while its chunks execute, and destroy it before the
state. One import may be active per state. The dispatcher is a reserved host
function, `__krnidl_call`; it remains registered after destruction but fails
while no import is active. Neither State nor Import is a concurrent execution
API. Reusing the state for a later import changes what that dispatcher calls.

The integration regression requires `--dynload /path/to/libtdynload.so` in
addition to `--kerncc`, `--kernir`, and `--neotmg`; `libkerncc.so` must be
next to `kernir`. It builds real shared artifacts and compares 441 signed calls
against an independent C oracle.
