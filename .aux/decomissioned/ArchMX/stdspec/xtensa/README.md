# Xtensa: selected little-endian forms

[`root.arch`](root.arch) describes selected 24-bit base and 16-bit Code
Density instructions, not a complete Xtensa core. Xtensa is configurable:
the default features `Density`, `Addx`, and `Abs` are enabled independently
and may be omitted via an explicit `--features=` selection. The example
combination matches options present in the infobank's little-endian `dc232b`
configuration; it does not claim to implement that whole processor. The
included 16-bit forms have prefix-disjoint opcode nibbles from the 24-bit
forms in this selected set.

| Category | Selected forms |
| --- | --- |
| 24-bit ALU | `add`, `sub`, `and`, `or`, `xor`, `neg`, `addi`, `srli`, `nop` |
| optional Addx | `addx2/4/8`, `subx2/4/8` |
| optional Abs | `abs` |
| 24-bit memory | `l8ui`, `s8i` |
| 24-bit control | `beqz`, `bnez`, `bltz`, `bgez`, `j`, `jx`, `callx0`, `ret` |
| optional Density | `add.n`, `mov.n`, `nop.n`, `ret.n` |

Registers `a0`–`a15` describe the currently visible register window, each
32-bit and writable, including `a0`; `sp` aliases `a1`. This is not a model
of window rotation, privilege, or a calling convention. Register arithmetic,
including scaled add/subtract and two's-complement `abs` (with `0x80000000`
wrapping to itself), executes. Byte loads zero-extend, byte stores truncate,
and memory is limited to a 64 KiB flat test region; accessing outside it is an
ArchML fault, not a claim about physical Xtensa memory maps. Multibyte memory
forms are intentionally omitted rather than ignoring core-specific alignment
behavior.

Branches, jumps, call, and returns are encoding-only because ArchML execution
has no instruction-level control flow or implicit PC progression. Relative
`j` and zero-branch operands are their signed **raw encoded displacement from
PC+4**, not absolute targets; when using `@label` in an assembly program,
subtract 4. Assembly is lowercase and disassembly uses decimal immediates.
`ret` is encoded as `80 00 00`, per LLVM and Binutils; Ghidra also labels
`a0 00 00` as `ret`, but that word is `jx a0` in LLVM/Binutils and is
represented here only as `jx a0`, avoiding overlap.

`encoding-golden.tsv` is a two-column table of memory-order bytes and canonical
assembly, with optional `#` comments.

## Evidence and verification

The source snapshots at repository HEAD `5ea6029a5` were inspected read-only:

- `.aux/sources-of-truth/infobank/LLVM-TD/XtensaInstrFormats.td`, lines 30–56,
  74–86, 113–138, 158–181; `XtensaInstrInfo.td`, lines 20–91, 151–166,
  213–235, 310–338, 423–463, 549–554, 617–625, 659–676, 701–710; and
  `XtensaRegisterInfo.td`, lines 28–61;
- `.aux/sources-of-truth/infobank/Binutils-BFD/xtensa-modules.c`, generated
  opcode encoders around lines 9171–9257 and 9279–10218, independently check
  fixed opcode values; concrete operands are placed using the LLVM formats;
- `.aux/sources-of-truth/infobank/Ghidra-CPU/Xtensa/data/languages/xtensaMain.sinc`,
  lines 189–195, and `xtensaInstructions.sinc`, lines 17–24, 47–85,
  575–599, 720–724, 872–885, 978–980, 1286–1310;
- `.aux/sources-of-truth/infobank/QEMU-Targets/xtensa/core-dc232b/core-isa.h`,
  lines 29–51 (option selection).

For `sub a15, a0, a2`, LLVM's RRR fields are op2=`c`, op1=`0`, r=`f`,
s=`0`, t=`2`, op0=`0` giving the 24-bit value `0xc0f020` and bytes
`20 f0 c0`; Binutils' `Opcode_sub_Slot_inst_encode` confirms base value
`0xc00000`. Tests independently check arithmetic, boundaries, all golden
vectors, mixed-width programs, feature gates, and unimplemented control flow.

From `archstone/ArchML`:

```sh
python3 -m archml compile stdspec/xtensa/root.arch -o /tmp/opencode/xtensa.archdb
python3 -m archml asm /tmp/opencode/xtensa.archdb 'add.n a2, a1, a3'
python3 -m archml dis /tmp/opencode/xtensa.archdb 3a21
python3 -m unittest discover -s stdspec/xtensa -v
```
