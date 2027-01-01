# PascalP8 native backend

`pascal-p8-native` consumes a canonical binary `.p8` object. The bytes are
the same whether produced by `pascal-p8 compile`, `p8code assemble`, or the
P8Code optimizer. The backend verifies the object with P8Code, lowers its
typed CFG to in-memory [MachineIR v1](../../../../archstone/ArchML/docs/MachineIR.md),
and uses ArchML's generated [AMD64/SysVAMD64 provider](../../../../archstone/ArchML/docs/NativeScalarGAS.md)
to emit position-independent ELF GAS assembly. Assemble and link with an
AMD64 ELF toolchain.

## Build

Enable the backend alongside the PascalP8 compiler with
`-DPASCALP8_BUILD_NATIVE=ON`, or build it separately without the frontend:

```sh
cmake -S mortarstone/P8CC/PascalP8/native -B build/pascalp8-native
cmake --build build/pascalp8-native
ctest --test-dir build/pascalp8-native --output-on-failure
```

The build uses an existing `ArchML::Backend` CMake target, a generated
source directory passed as `-DPASCALP8_ARCHML_NATIVE_SOURCE=…`, or an
installed `ArchMLBackend` package (set `ArchMLBackend_DIR` if needed).
Otherwise, CMake runs `python3 -m archml compile` on the canonical AMD64
spec and `tools/archml-irgen gated --profile native --abi SysVAMD64 --no-oracle`
at configure time. The wrapper requires the canonical `archbe.irgen` Python
package. If your checkout lacks ArchBE, supply the package on `PYTHONPATH`
or use the generated/installed backend. For example, with this repository's
history available, the last in-tree ArchBE revision can be extracted to a
separate directory before configuring:

```sh
mkdir -p build/archbe-generator
git archive 418047951 archstone/ArchBE | tar -x -C build/archbe-generator
export PYTHONPATH="$PWD/build/archbe-generator/archstone/ArchBE${PYTHONPATH:+:$PYTHONPATH}"
```

The build-tree CLI and trap archive are `pascal-p8-native` and
`libpascalp8_native_runtime.a`; `cmake --install` installs them in the binary
and library directories, respectively. In-tree clients can link `PascalP8::Native`
and include `<pascalp8/native.hpp>` to call
`pascalp8::compile_native(std::span<const std::uint8_t>)`. It returns assembly
or throws a diagnostic. The C++ API is build-tree only.

## Compile and link

```sh
pascal-p8 compile mortarstone/P8CC/PascalP8/examples/arithmetic.p8pas arithmetic.p8
pascal-p8-native arithmetic.p8 arithmetic.s
```

The CLI writes to standard output if the assembly filename is omitted.
Invalid objects, unsupported instructions and ArchML errors are reported
before the CLI opens the assembly file.

`pascalp8_entry` takes one `uint64_t` per entry parameter and returns
`uint64_t`. Arguments and returns are canonical low-width bit patterns; for
example, signed `i8` −1 is passed as `255`, and Boolean values are `0` or `1`.
A void P8 entry returns zero. Internal functions have reserved
`pascalp8_native_fn_*` symbols; link one generated P8 module per executable.
For the example above, a C launcher with no entry arguments can be:

```c
#include <inttypes.h>
#include <stdio.h>

extern uint64_t pascalp8_entry(void);
int main(void) {
    printf("%" PRIu64 "\n", pascalp8_entry());
}
```

```sh
cc launcher.c arithmetic.s build/pascalp8-native/libpascalp8_native_runtime.a -o arithmetic
./arithmetic
```

The archive reports the P8 trap reason or explicit trap ID on standard error
and exits with failure. Sites requiring a custom reporter can supply their own
nonreturning `void pascalp8_native_trap(uint64_t kind, uint64_t detail)` instead;
the numeric ABI is listed in [`trap.h`](trap.h). The assembly issues a target
trap if this hook returns.

## Supported profile

- Synchronous base-profile code on Boolean and signed/unsigned 8-, 16-, 32-
  and 64-bit integers. Values can be returned from direct calls (including
  ordinary recursion), passed to subsequent blocks, or stored in scalar
  parameters/locals. Direct, unprojected frame places are supported.
- Stack operations, branches, `XJP` case tables with an explicit default,
  loops, Boolean ordinals, comparisons, bitwise operations and shifts.
  Overshifts follow P8's zero/sign fill rather than the hardware's masked count.
- Checked, wrapping and saturating integer arithmetic and conversions.
  Division and remainder trap on zero and signed minimum divided by −1,
  including when `DIV` names the wrapping or saturating mode. `CHK` and
  explicit `TRAP` preserve their P8 diagnostics.

The backend rejects tail calls, globals/TLS/task storage, non-scalar values
and projections, managed storage/loans/regions, imports, exceptions,
safepoints, captures/closures and concurrent or suspended execution. Unused
base-profile type declarations may appear in an object. Signatures can have
up to 128 parameters and one result. Large inputs can also exceed ArchML's
symbol, instruction, SSA or fixed-frame limits. Native execution uses the
process stack and does not apply the interpreter's step, call-depth or
allocation quotas.

On AMD64 Linux the differential tests execute linked ELF programs and compare
their scalar results and trap diagnostics with `p8code run`. When built as part
of PascalP8, a second test also compiles actual Pascal inputs to `.p8` before
running both backends.
