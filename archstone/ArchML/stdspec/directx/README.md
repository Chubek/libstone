# DirectX DXIL compute source and operation metadata

DirectX is an API, not a fixed-width instruction set. DXIL is LLVM-derived
bitcode inside a DXBC container; operation identifiers are **i32 call
arguments**, not standalone machine opcodes or byte encodings. The new `root.arch` declares four nonbinary typed intrinsic operations for target IR generation; it does not invent an instruction codec.

`compute-ids.hlsl` is a compute shader using four dispatch/group semantics.
`op-id-golden.tsv` records four selected DXIL 1.0 operation names, numeric IDs,
callee and parameter shapes. `compute-ids.ll` is a small standalone LLVM IR
illustration of the lowered calls; it is **not** a complete shader or a valid
DXIL container and is not the input to the provider.

## Compile a real DXIL container

From `archstone/ArchML`, with Microsoft DirectX Shader Compiler (`dxc`) available:

```sh
python3 -m archml target-compile directx stdspec/directx/compute-ids.hlsl -o /tmp/compute.dxil
dxc -dumpbin /tmp/compute.dxil
```

The provider executes `dxc -T cs_6_0 -E main -Fo OUTPUT SOURCE`; `--compiler`
selects another `dxc` executable. It emits the compiler-produced DXBC
container, not ArchML-generated machine bytes. For a manually unpacked
compiler, set `LD_LIBRARY_PATH` as required by its shared libraries.

Verified with Arch Linux `directx-shader-compiler` 1.10.2611-1,
`libdxcompiler.so` version `1.10.2611.19`: provider succeeded, produced a
`DXBC`-header container, and `dxc -dumpbin` successfully decoded it as a
compute shader with entry `main`, `NumThreads=(2,2,2)` and calls:

```
dx.op.threadId.i32(i32 93, i32 0)
dx.op.groupId.i32(i32 94, i32 1)
dx.op.threadIdInGroup.i32(i32 95, i32 2)
dx.op.flattenedThreadIdInGroup.i32(i32 96)
```

These are output observations, not a guarantee of byte-stable containers
across toolchain releases. `dxc` compilation and `-dumpbin` decoding are not
a substitute for running a separate platform DXIL validator or executing the
shader on a DirectX device. Linux clang 23.1.5 additionally produced LLVM
frontend intrinsic calls from the HLSL, but its installed build lacks the
DirectX target backend; generic `llvm-as` verifies `compute-ids.ll` only as
LLVM IR.

## Evidence

Infobank snapshot at repository revision `a1911ee2e663114bffd6a2804a4096770a17c85e`:

* `.aux/sources-of-truth/infobank/LLVM-Target/DirectX/DXIL.td` lines
  1077–1114: operation IDs, result and argument types, overload and stage
  properties.
* `LLVM-Target/DirectX/DXILOpBuilder.cpp` lines 166–173, 394–397, 535–573 and
  576–588: operation naming, call function type, legality checks, and
  insertion of the i32 ID as first argument.
* `LLVM-Target/DirectX/DXILWriter/DXILBitcodeWriter.cpp` lines 2556–2575 and
  2917–2964: call encoding and module bitstream structure.

The real `dxc -dumpbin` output independently confirms the four recorded
callee names, numeric IDs, argument order and i32 results for this shader.
