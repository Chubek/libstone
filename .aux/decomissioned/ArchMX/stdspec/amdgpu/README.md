# AMDGPU gfx1030 scalar subset

`root.arch` is a little-endian, fixed-width codec for selected 32-bit
**gfx1030** scalar instructions. The scope is deliberately narrower than
the hardware ISA: it accepts the ordinary scalar registers `s0`–`s105`
only, as both sources and destinations. It does not accept special registers,
inline constants, literals, vector registers, scalar register pairs, memory,
branches, or any other GPU generation. A source encoding for one of those
unmodeled forms is rejected by the decoder.

The covered forms are `s_mov_b32`, `s_not_b32`, `s_movk_i32`, 23 scalar
binary arithmetic/bitwise/shift operations, 12 signed and unsigned 32-bit
comparisons, `s_nop` with delay 0–15, and `s_endpgm` with zero payload. See
`scalar.arch` for the precise list. Each is a four-byte encoding.

`s_mov_b32`, `s_movk_i32`, `s_mul_i32`, `s_add_u32`, `s_sub_u32`,
`s_addc_u32`, and `s_subb_u32` have executable semantics. The latter four
also read or update the one-bit `SCC` carry/borrow state as appropriate.
All others are **encoding-only**: in particular, the arithmetic and
comparison forms without semantics do not silently discard their SCC
effects. Execution does not model GPU wavefront scheduling, memory,
control flow, exceptions, or hardware timing.

`encoding-golden.tsv` covers every instruction and includes register and
immediate boundaries. Its bytes were independently obtained using LLVM
23.1.5 `llvm-mc -triple=amdgcn-amd-amdhsa -mcpu=gfx1030 -show-encoding`.
From `archstone/ArchML` run:

```
python3 -m unittest discover -s stdspec/amdgpu -v
python3 -m archml check stdspec/amdgpu/root.arch
```

## Evidence

Infobank snapshot at repository revision `a1911ee2e663114bffd6a2804a4096770a17c85e`:

* `.aux/sources-of-truth/infobank/LLVM-TD/SIRegisterInfo.td:390-392`
  defines `SGPR_32` with `SGPR0`–`SGPR105` and other registers; this
  specification intentionally excludes the latter.
* `LLVM-TD/SOPInstructions.td:72-79,638-645,1056-1062,1323-1330,1523-1527`
  define the SOP1/SOP2/SOPK/SOPC/SOPP layouts. GFX10 selection and opcodes
  occur at `2370-2372,2426-2430,2628-2631,2673-2709,2899,3095,3140,3369-3380`.
  The operand and SCC definitions are at `82-85,213-230,665-674,688-708,
  1080-1085,1392-1403,1548-1557`; multiplication is at `852-859`.
* `LLVM-Target/AMDGPU/AMDGPUInstructionSelector.cpp:537-579` uses
  `S_ADD_U32` and `S_SUB_U32` for unsigned add/sub overflow and copies their
  SCC output; the add-with-carry and subtract-with-borrow forms use SCC input.

These are backend definitions plus an independent assembler check, not a
claim that the subset is a complete AMD specification.
