# KernCC: configured C11 header-only kernel compiler

KernCC is a frontend client, not a native code generator. It captures the
analyzed Shiba30 AST as a typed KernIR module and relinquishes before
transform/adapt/serialize/deliver. The separate `kernir` executable consumes
that module using Amalgam8's KernIR backend SDK.

```text
Millstone manifest + input + filters -> Shiba30 -> KernCC -> .krnir
                                                          |
                                                 Amalgam8 KernIR
                       +-------------------+---------------+----------------+
                       AMIR                C / object / .a / .so          Wasm32
                                            |
                                    NeoTMG IDLGen (KrnIDL)
                                            |
                                        .interface
                                            |
                                      DynLOAD / DynIDL
```

## Build

Requirements: Linux, C11/C++20 compilers, POSIX make, nlohmann/json (the existing
vendored copy is the default), Shiba30 and Tourchstone DynLOAD libraries built
**from the patched checkout**, and Perl for NeoTMG. The standalone KernCC build
does not compile every other Libstone project. For example, after building
Shiba30 with its documented dependencies and DynLOAD with its documented
qBFD/DSLtk dependencies:

```sh
make -C millstone/kerncc \
  SHIBA_LIBDIR=/absolute/path/to/shiba/build \
  DYNLOAD_LIBDIR=/absolute/path/to/dynload/build
make -C millstone/kerncc check \
  SHIBA_LIBDIR=/absolute/path/to/shiba/build \
  DYNLOAD_LIBDIR=/absolute/path/to/dynload/build
```

Override `SHIBA_INCLUDE`, `DYNLOAD_INCLUDE`, `DYNLOAD_LIB` (default
`tdynload`, matching the DynLOAD CMake target), `JSON_INCLUDE`, `BUILD`,
`CC`, `CXX`, `CFLAGS`, `CXXFLAGS`, and `NEOTMG` if needed. Install
headers and both commands with `make install PREFIX=/desired/prefix` and
the same library settings. The installed SDK uses the separately provided
nlohmann/json and dynload.h headers. Set the runtime loader's search path
for nonstandard Shiba30 and DynLOAD installs.

The Makefile uses POSIX make syntax, but its shared-library build and runtime
paths use Linux/ELF compiler and linker options. Command-line assignments override
its defaults; use `make -e` for environment overrides. `DESTDIR` stages an
install without changing `PREFIX`. With the same build settings, for example:

```sh
make -C millstone/kerncc install PREFIX=/usr/local DESTDIR=/tmp/stage \
  SHIBA_LIBDIR=/absolute/path/to/shiba/build \
  DYNLOAD_LIBDIR=/absolute/path/to/dynload/build
sh millstone/kerncc/tests/install_check.sh /tmp/stage/usr/local \
  "$PWD/third_party/openaipp/third_party/nlohmann-json/single_include"
```

Rebuild clean after changing build flags, dependency paths or unlisted
transitive headers; the Makefile tracks the listed shared headers, not a
compiler-generated transitive dependency graph.

## Presets

| Property | One-and-Done | Ever-Lasting |
|---|---|---|
| C11 preprocessing + Shiba semantic analysis | required | required |
| Typed tree, exports, source map | retained | retained |
| SHA-256 of filtered and prepared source | yes | yes |
| Filter history | names | input/output SHA-256 per filter |
| Optional analysis | off | node counts, direct calls, binding edges |
| Observed dependency hashes | off | on |
| Default native optimization | -O0 | -O2 |
| Default node/byte budget | 150000 / 32 MiB | 500000 / 64 MiB |

Both modes check the frontend. One-and-Done omits optional indexing and
dependency hashing, but does not bypass the semantic model. Ever-Lasting's
analysis is structural, not a proof of memory safety, ownership or WCET.
Each C++ parameter can be changed independently; choosing a preset is just
a convenient starting configuration.

## CLI examples

```sh
cd /path/to/libstone
KCC=millstone/kerncc/build/kerncc
KIR=millstone/kerncc/build/kernir
NEO="$PWD/cornerstone/NeoTMG/bin/neotmg"

"$KCC" --preset Ever-Lasting millstone/kerncc/examples/arithmetic.h -o arithmetic.krnir
"$KIR" verify arithmetic.krnir
"$KIR" emit arithmetic.krnir --target amir -o arithmetic.amir.json
"$KIR" emit arithmetic.krnir --target wasm32 -o arithmetic.wasm
"$KIR" emit arithmetic.krnir --target archive --trusted-native -o arithmetic.a
"$KIR" emit arithmetic.krnir --target shared --trusted-native --neotmg "$NEO" -o arithmetic.so
"$KIR" inspect arithmetic.so > arithmetic.krnidl.json
"$NEO" pipe arithmetic.krnidl.json --pass krnidl-portable --pass idlgen:wit -o arithmetic.wit
"$NEO" pipe arithmetic.krnidl.json --pass krnidl-portable --pass idlgen:proto3 -o arithmetic.proto
```

The catalog path resolves dependency closure and implementation switches from
the repository's actual manifest. On a GCC/glibc host:

```sh
"$KCC" --catalog millstone --preset Ever-Lasting \
  -I "$(cc -print-file-name=include)" \
  -I "/usr/include/$(cc -dumpmachine)" -I /usr/include \
  ring -o ring.krnir
"$KIR" emit ring.krnir --target shared --trusted-native --neotmg "$NEO" -o ring.so
"$KIR" inspect ring.so
```

Use `-D MULIB_IMPL_NAME` for direct header translation. Use
`--export NAME` repeatedly for explicit function selection; automatic
selection includes root external functions and root static-inline definitions.
Headers with only static data produce a KernIR tree, not a callable library.
`--binary` writes the framed binary representation. `--filter-prefix FILE`
prepends a source fragment before Shiba receives the input. The C++ and C APIs
also support fully general trusted source-filter callbacks.

## C++ SDK

```cpp
#include <kerncc/kerncc.hpp>
#include <kernir/backend.hpp>

using namespace millstone::kerncc;
auto p = Parameters::ever_lasting();
p.collect_analysis = false;
p.native_optimization = 3;
p.defines.push_back("MULIB_IMPL_EXAMPLE=1");
Compiler cc(p);
cc.add_filter({"prefix", [](const Input& i) {
    return "#define FEATURE 1\n" + i.bytes;
}});
auto m = cc.compile_file("example.h");
auto portable = am8::kernir::encode(m);
auto a = am8::kernir::default_registry().emit("amir", m);
```

Filters run in registration order. A filter receives an immutable Input and
returns the subsequent source string. Reject a transformation by throwing.
The filtered source is the compilation origin; arbitrary filters cannot
claim original-source edit mappings. Filters are trusted in-process callbacks,
not a programming-language sandbox. Native extensions register new named
backends through `am8::kernir::Registry::add`; existing names cannot be
silently replaced.

## C ABI

```c
#include <kerncc/kerncc.h>
#include <string.h>
kerncc_context *ctx = kerncc_create(KERNCC_ONE_AND_DONE);
kerncc_parameters params;
kerncc_preset_parameters(KERNCC_EVER_LASTING, &params);
params.collect_analysis = 0;
kerncc_configure(ctx, &params);
const char *src = "int f(int x) { return x + 1; }";
kerncc_result *r = NULL;
if (kerncc_compile(ctx, "f", "f.h", src, strlen(src), 0, &r)) {
    /* kerncc_result_data(r), kerncc_result_size(r) */
    kerncc_result_destroy(r);
}
kerncc_destroy(ctx);
```

The C ABI owns contexts and byte buffers explicitly. The result remains valid
after freeing its context. Error strings are borrowed until the next call.
`kerncc_error_copy` can instead copy the current diagnostic into caller-owned
storage, reporting the required size including the terminating NUL.
Source callbacks use a bounded writer, with borrowed user state. No
exceptions may cross the C boundary; contexts are not concurrently mutable.

## Supported scope and boundaries

* Shiba30's C23 parser is a superset used with its new C11 **preprocessing**
  version. Semantic status means that the selected frontend checked its
  supported rules, not complete ISO C11 conformance. The native compiler uses
  -std=c11. No C11 feature or C library is silently emulated.
* KernIR preserves all reachable AST nodes, semantic facts when available,
  source slices, declarations and lexical bindings. It carries target width
  and selected alignment facts. This is not a full C abstract-machine proof.
  The source and interface metadata are not authenticated signatures.
* Native Linux ELF builds use prepared source when independent; kernels with
  physical dependencies replay the captured filtered source using the
  configured include directories and macros. The native compiler checks
  widths and prototypes. Ever-Lasting checks hashes of physical files
  observed in the analyzed AST. Macro-only includes and compiler-specific
  preprocessing may differ; this is not complete hermetic equivalence or
  cross-compilation. Rebuild on the intended target with the appropriate
  headers. Untrusted source and compiler executable choices are not sandboxed.
* `c11` emits the Shiba-prepared source for inspection/reference. System
  declarations synthesized by Shiba preprocessing may not be accepted by
  a different C compiler, which is why the native replay path exists.
* AMIR uses the actual Amalgam8 native-form SDK, then its checked lowering
  pipeline. Its structured subset is scalar, non-variadic functions with
  parameter references, simple arithmetic, conditionals and returns.
  `--opaque` is an explicit C-only escape, not a portable adapter. A target
  script must implement C integer, evaluation-order and undefined-behavior
  rules rather than assuming generic AMIR syntax rendering proves equivalence.
* Wasm32 emits actual core Wasm modules for single-return, pure i32 arithmetic
  expressions, with same-signedness operands and no pointers or calls. It
  does not expose a complete C memory model. C undefined inputs are not
  assigned new guarantees (e.g. overflowing signed addition, invalid shifts).
* Native metadata separates native signatures from checked NeoIDL scalar
  projections. Pointer, record-by-value, void-result, variadic, and ambiguous
  ABI cases are excluded from the portable subset; DynIDL scalar invocation
  rejects unsupported signatures. Full pointer/resource adapters need manual
  ownership and buffer contracts (the ring kernel is one such example).
* DynLOAD section inspection accepts the corresponding ELF, PE and Mach-O
  names, but the native emitter and end-to-end loader tests currently target
  Linux ELF. Reading metadata never executes a constructor. Native loading
  explicitly requires trusted, stable file paths; the descriptor's digest
  is not authentication. Inspect and load are not an atomic security boundary.
* The reporting and obligations targets support cataloging and downstream
  verification work. Obligations are **unknown**, never proven; they are not
  Henpeck proof certificates. Full MLVM/DSRTOS pipelines, automatic
  specialization, remote RPC execution and unrestricted C-to-AMIR/Wasm
  compilation require additional semantic providers/backends. IDL
  generation for WIT/protobuf does not implement a component/RPC runtime.
