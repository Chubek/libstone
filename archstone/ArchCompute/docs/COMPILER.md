# ComputeIR to C99

The optional Amalgam8 compiler emits a self-contained C99 header from a validated
ComputeIR v1 vector program. The supported profile is `u32` input, `add`, `sub`,
`mul`, `and`, `or`, `xor`, unsigned `min` and `max`, and whole-vector `sum`.
Arithmetic and sums are modulo 2³². A module can expose multiple outputs,
including input nodes, and can feed a reduction result into another scalar
node. The compiler rejects non-`u32` nodes, graphs over 256 nodes and graphs
requiring more than 16,777,216 workspace words.

## CLI and C++ API

```sh
cmake -S archstone/ArchCompute -B build/compiler -DARCHCOMPUTE_WITH_AMALGAM8=ON
cmake --build build/compiler --target archcompute_compile_c99
build/compiler/archcompute-compile-c99 archstone/ArchCompute/examples/dot.acir > build/compiler/dot.h
```

In C++20, include `<archcompute/compiler.hpp>` and call
`archcompute::compile_c99_v1(archcompute::parse_program(source))`, or pass a
`Program` built in memory. The result holds the header, ordered input and output
metadata (original ComputeIR names and word counts), and the workspace word
count. `c99_compiler_available()` reports whether the library was built with
Amalgam8. The API throws if the compiler is disabled or the program cannot be
lowered. It leaves the existing engine and C/Python SDKs unchanged.

The emitted `archcompute_u32_c99_run_v1` takes a pointer to an
`archcompute_u32_c99_buffers_v1` record:

- `inputs` is an array of `ARCHCOMPUTE_C99_V1_INPUTS` read-only buffer pointers in
  input declaration order. `outputs` is an array of
  `ARCHCOMPUTE_C99_V1_OUTPUTS` writable pointers in `output` declaration order.
  Supply at least the number of `uint32_t` elements reported by each
  `ARCHCOMPUTE_C99_V1_INPUT_<i>_WORDS` or `ARCHCOMPUTE_C99_V1_OUTPUT_<i>_WORDS`.
- `workspace` is a writable array of `ARCHCOMPUTE_C99_V1_WORKSPACE_WORDS`
  `uint32_t` elements, or null if the count is zero. Initial contents do not
  matter. The workspace holds all computed nodes, including intermediate and
  unused values; this profile does not perform liveness-based reuse.
- Inputs may share storage with other inputs. Each output and the workspace
  must be disjoint from all other data buffers and from the record and pointer
  tables. The function relies on the caller for valid pointers, extents and
  exclusive access to writable storage.

For example, save this as `build/compiler/check.c`:

```c
#include "dot.h"

int main(void) {
    static const uint32_t a[ARCHCOMPUTE_C99_V1_INPUT_0_WORDS] = {2};
    static const uint32_t b[ARCHCOMPUTE_C99_V1_INPUT_1_WORDS] = {3};
    static uint32_t dot[ARCHCOMPUTE_C99_V1_OUTPUT_0_WORDS];
    static uint32_t workspace[ARCHCOMPUTE_C99_V1_WORKSPACE_WORDS];
    const uint32_t *inputs[] = {a, b};
    uint32_t *outputs[] = {dot};
    const archcompute_u32_c99_buffers_v1 buffers = {inputs, outputs, workspace};
    archcompute_u32_c99_run_v1(&buffers);
    return dot[0] != 6;
}
```

```sh
cc -std=c99 -Wall -Wextra -pedantic-errors build/compiler/check.c -o build/compiler/check
build/compiler/check
```

Use one generated header per translation unit: the function name and include
guard are fixed for the profile. The target C implementation must supply
`uint32_t` and `uint64_t` in `<stdint.h>`.

## Execution and toolchain boundaries

Lowering calls `am8::compile_source` through `Amalgam8::compiler`. ComputeIR
input supplies validated extents, operations and references. All emitted
identifiers, includes and syntax are compiler-owned; input names appear only in
C++ metadata. The adapter supplies no Amalgam8 imports, opaque C/C++, or native
callbacks and checks the emitted artifact for opaque fragments and unexpected
dependencies. The product API does not invoke a C compiler, link objects, or
load native code. A host that chooses to compile and run a header selects its
own trusted toolchain and controls the buffer ABI. This is portable C source
for CPU execution, with no accelerator hardware or architecture simulation
claim.

`archcompute-compiler-c99` compiles the emitted source as strict C99 using the
configured compiler and executes the fixed regression fixtures on the host.
It compares results with `cpu.scalar`, including overflow, interleaved
inputs, shared graph values, reductions, output ordering, and zero workspace.
It also verifies repeatable emission and checks rejected inputs and boundary
sizes. These are concrete checks, not a proof of all translations.

## Other in-tree compiler interfaces

| Component | Available interface and integration gap |
|---|---|
| Dynamo | `dynamo/ssa.hpp` and `dynamo/ssa_evaluate.hpp` check and evaluate the fixed scalar SSA subset. Its typed interchange is single-result and has arithmetic but no ComputeIR vector buffers, bitwise operations, or reduction ABI; a bridge needs a defined lane and output contract. |
| MLVM | `MLVM::ilkern` and `MLVM::bekern` expose `mlvm_ilkern_run` and `mlvm_bekern_run` over owned `mlvm_k_value` result envelopes, with operation-specific contracts. Its scalar IR and machine-record object emitters require explicit legalization and target/ABI selection for ComputeIR. |
| KernCC and KernIR | `millstone::kerncc::Compiler` is a Shiba30 C frontend, and `am8::kernir::Registry::emit` consumes its checked tree. The Wasm32 backend is scalar and does not provide the vector buffer ABI. `verify_semantic` checks a separate CFG format with no execution or emission backend. The native file path requires trusted input and tool choices. |
| ArchBE | `archbe.sdk.Engine` produces architecture-specific artifacts including RTLGen. ArchCompute's existing RV64IM adapter uses architectural register semantics. The `archbe.irgen.api.TargetIR` and native object interfaces do not provide the vector buffer, loop, and reduction ABI used here. |
| ArchLLD | `archlld::link` handles its documented AMD64 static ELF relocatable input profile; `SessionStore` can retain exact inputs, options and output dependencies. This source artifact does not carry native objects or a target feature contract, so no link or cache entries are produced. |
