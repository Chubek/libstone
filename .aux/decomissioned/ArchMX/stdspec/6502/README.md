# MOS 6502: selected NMOS forms

[`root.arch`](root.arch) is a mixed 1-, 2-, and 3-byte description of a
**selected** NMOS 6502 subset, not a complete emulator or an ABI definition.
The first opcode byte distinguishes every supported instruction. The target
does not cover 65C02 extensions or undocumented NMOS opcodes.

| Length | Forms |
| --- | --- |
| 1 byte | `nop`, `clc/sec`, `cli/sei`, `cld/sed`, `clv`, `tax/tay/txa/tya/tsx/txs`, `inx/dex/iny/dey`, `asl/lsr/rol/ror a`, `pha`, `pla` |
| 2 bytes | `lda/ldx/ldy`, `and/eor/ora/cmp/adc/sbc` immediate; `lda/sta` zero-page and zero-page-X; all eight relative condition branches |
| 3 bytes | `lda/sta` absolute and absolute-X; `jmp` absolute and indirect; `jsr` absolute |

Assembly is lowercase; immediates use `#` followed by an unsigned decimal or
numeric literal. ArchML currently requires unique mnemonics per instruction,
so `lda.zp`, `lda.zpx`, `lda.abs`, `lda.absx`, and corresponding `sta` forms
make addressing mode explicit; `jmp.abs` and `jmp.ind` are similarly distinct.
These suffixes are **ArchML canonical syntax**, not standard 6502 assembler
spellings. Relative branch operands are signed raw byte displacements from the
address following the instruction, not absolute target addresses. In program
assembly, `@label` is relative to the branch instruction's start, so an actual
branch to a local label requires `@label - 2`.

The state consists of byte cells `A`, `X`, `Y`, `S`, flags `N V D I Z C`, and
64 KiB of byte memory. Loads, stores, transfers, flags, accumulator shifts,
index increments/decrements, and `pha`/`pla` execute. Zero-page index and
stack pointer arithmetic wrap at eight bits; absolute-X wraps at 16 bits.
`txs` does not update flags. `cmp` sets carry when no borrow occurs. Stack
accesses use page $0100, with `pha` storing before decrement and `pla`
incrementing before loading.

`adc`/`sbc` are deliberately **encoding-only**: NMOS decimal-mode behavior
and its flags are not modeled. Branches, `jmp`, and `jsr` are also encoding-only
because instruction-level control flow and implicit PC progression are not
implemented. An attempted execution raises an error rather than acting as a
no-op. There is no instruction fetch, timing, interrupts, hardware bus,
status-byte packing, or complete machine model. Program execution is linear
and transactional at each instruction.

## Evidence and verification

The vectors in [`encoding-golden.tsv`](encoding-golden.tsv) are raw bytes in
memory order, then canonical assembly, with optional `#` comment lines.
Opcodes and addressing modes were checked against the local infobank:

- `.aux/sources-of-truth/infobank/ACME-Opcodes/6502.i`, lines 9–18, 21–85;
- `.aux/sources-of-truth/infobank/Capstone-Arch/MOS65XX/m6502.inc`, opcode
  table, particularly lines 1–256;
- `.aux/sources-of-truth/infobank/Ghidra-CPU/6502/data/languages/6502.slaspec`,
  lines 58–115, 140–153, 234–256, 265–301, 321–350, 369–390, 452–499.

The sources are snapshots at repository HEAD `5ea6029a5`; they were not modified.
Golden bytes are derived from those independent opcode/mode tables, not copied
from an external recording or executable. Tests check all golden instructions,
mixed-width streams, every accumulator shift input and carry, index and compare
boundaries, stack wrapping, memory, and rejected execution boundaries.

From `archstone/ArchML`:

```sh
python3 -m archml compile stdspec/6502/root.arch -o /tmp/opencode/6502.archdb
python3 -m archml asm /tmp/opencode/6502.archdb 'lda #128'
python3 -m archml dis /tmp/opencode/6502.archdb a980
python3 -m unittest discover -s stdspec/6502 -v
```
