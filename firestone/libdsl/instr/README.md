# Instruction catalogs and assembly templates

Each `syntax` string describes the assembly printed for one operation variant.
Literal text is preserved, including punctuation and the escaped newline and
tab sequences `\n` and `\t`. Operand declaration order does not affect
substitution. Repeated fields refer to the same operand.

| Field | Meaning | QBE |
|---|---|---|
| `{rs1}`, `{rs2}` | First and second inputs | `%0`, `%1` |
| `{rd}` | Result | `%=` |
| `{scratch}` | Backend-selected temporary shared across the expansion | `%?` |
| `{suffix}` | Value-class suffix at this position in the mnemonic | `%k` |
| `{rs1:mem}` | Print the first input as a memory address | `%M0` |
| `{rd:i8}` | Print the low byte of the result register | `%B=` |

An unqualified operand uses the instruction's default view. Integer views
`i8 i16 i32 i64` correspond to QBE's `B H W L`. Floating-point views
`f32 f64` correspond to `S D`. Views specify how to print an operand.
They do not perform conversions or specify signedness.

For value classes `w l s d`, AMD64 suffixes are `l q ss sd`. RV64 uses
`w`, an empty string, `s`, and `d` respectively. Any dot is literal.
ARM64 uses register views instead.

## AMD64 two-address operations

```
two_address = commutative;
syntax = "add{suffix} {rs2}, {rd}";
```

Both modes initialize `rd` from `rs1` if necessary. With `commutative`
(QBE `+`), swap the inputs first if `rd` already holds `rs2`. With
`ordered` (QBE `-`), preserve input order. The backend must resolve any
overlap that would destroy `rs2` before copying. Without this field,
the template requests no automatic copy or swap.

## Checking and exporting

Run `python3 qbe_templates.py amd64.isa` from this directory to check
operand references and print tab-separated operation names and legacy QBE
templates. Variants stay in file order and string escapes remain intact.

## Architecture profiles

The native catalogs start with a little-endian 64-bit target and one named calling
convention. `wasm.isa` instead describes a wasm32 typed stack machine; it has
no register bank, calling convention, or QBE operation templates. Address size describes pointer storage. Implemented virtual and
physical address widths depend on the processor and translation regime.
Instruction alignment and ABI stack alignment are separate quantities.

Register numbers are architectural indices within a bank. They supersede
the old allocator ordering. An alias names the same register, while a view
selects an inclusive high-to-low bit range. AMD64 high-byte views have
distinct encoding restrictions. A64 register field 31 is context-sensitive.
The banks describe the baseline scalar and FP registers. Flags and optional
state are summarized. ABI argument lists describe ordinary register arguments
and omit aggregate classification, variadic rules and platform variants.

| Target | Architecture reference | ABI reference |
|---|---|---|
| AMD64 | [AMD64 Architecture Programmer's Manual](https://docs.amd.com/api/khub/documents/68GKiN0gMEd6bMddsmhPwg/content) | [x86-64 psABI](https://gitlab.com/x86-psABIs/x86-64-ABI) |
| ARM64 | [Arm A64 overview](https://developer.arm.com/-/media/Files/pdf/graphics-and-multimedia/ARMv8_InstructionSetOverview.pdf) | [AAPCS64](https://github.com/ARM-software/abi-aa/blob/main/aapcs64/aapcs64.rst) |
| RV64 | [RV64I](https://docs.riscv.org/reference/isa/unpriv/rv64.html) | [RISC-V psABI](https://riscv-non-isa.github.io/riscv-elf-psabi-doc/) |

## Compiler operations

The ordered `op` blocks cover the assembly mapping tables in
[QBE](https://github.com/ibara/qbe/tree/cd778b44ba11925d65ee10ff29fe22d4a45809dd),
including the expanded condition-code macros. Within an operation, take the
first matching `qbe_match`. Kw, Kl, Ks and Kd match w, l, s and d. Ki matches
either integer class. Ka is the fallback. These selectors apply after
instruction selection. Some operations also require special emitter logic.
For instance, AMD64 integer division is lowered separately from FP division.

`reg(GPR|FPR)` selects the bank by value class. Operand declarations describe
register roles and address bases. Immediate, spill and overlap constraints
depend on the backend. The old fixed encoding blocks were removed because a
template can emit several instructions, aliases or different operand forms.

## Machine instructions

Each line starting with `machine ` contains one JSON object. Parse the rest
of the line with a JSON reader. These records are independent of the QBE
operations. Braces in their strings belong to the upstream notation.
Coverage is defined by the pinned sources in `catalog.py`. The converted
data retains upstream aliases, overlaps and optional extensions.

| Target | QBE templates | Machine catalog scope |
|---|---:|---|
| AMD64 | 68 | All 4,690 iced instruction codes marked for 64-bit mode, excluding non-instructions |
| ARM64 | 79 | All 3,585 AsmJit AArch64 and supplementary SME records |
| RV64 | 80 | 871 primary entries, 148 pseudo-ops and 139 imports from top-level rv_* and rv64_* files |
| WebAssembly | 0 | 36 selected forms from `library/archml/wasm.am` |

- [iced](https://github.com/icedland/iced) supplies Intel-style operand forms
  in `inst`, opcode notation in `op`, encoding family, feature labels and
  decoder modes. The catalog includes Intel-specific and AMD-specific forms.
  Decoder compatibility alone does not establish processor support.
- [AsmJit](https://github.com/asmjit/asmjit) supplies grouped operand forms,
  bit patterns written most significant field first, extension tags and
  constraints. Group defaults and row attributes are preserved separately.
  The source includes two unresolved SVE2 type annotations marked `TODO`.
- [riscv-opcodes](https://github.com/riscv/riscv-opcodes) supplies extension
  groups and bit assignments. A candidate matches when
  `(word & mask) == match` at the indicated width. Hex strings hold fixed
  bits. Field ranges are inclusive. Apply `equal` constraints where present.
  `base` identifies a pseudo-op's parent and `imports` references an existing
  definition. RV32-only files and the unratified directory are excluded.

The WebAssembly records preserve the source's opcode bytes, pcode, and
constraints. Integer constants are restricted to one-byte signed LEB128
values (-64 through 63); `encoding` contains the base bytes, and the
`immediate` field specifies the variable bits. This is not a full Wasm
encoder or module validator. In particular, shifts mask their counts, unlike
qsynth's 16-bit word shifts. No qsynth WebAssembly backend is provided.

The catalogs extend beyond the baseline profiles. They do not establish that
all extensions coexist or cover every ISA revision, reserved encoding, system
register, instruction effect or processor-specific timing. Consult the
architecture manuals for legality and semantics. Source licenses are in
`licenses/`.

## Reproducing the checks

Run `python3 -B check.py` offline to check register views, catalog structure,
RISC-V bit coverage and the original QBE exports. To compare against upstream,
place clean checkouts named `iced`, `asmjit`, `riscv-opcodes` and `qbe`
under one directory at the revisions linked or pinned above.

```sh
python3 -B check.py /path/to/sources/qbe
python3 catalog.py /path/to/sources --check
```

Omit `--check` to regenerate only the machine sections. The scripts use the
Python standard library. Regeneration also requires Git.

## Loading from LibDSL

```cpp
#include "LibDSL.hpp"
auto db = dsl::isa::load("amd64");
auto& add = db.operations[dsl::isa::selectOperation(db, "add", "l")];
```

Pass a directory as the second argument or set `LIBDSL_ISA_DIR`.
These overrides are authoritative, with the argument taking priority.
Otherwise lookup tries `instr` beside the compiled source/header, then
`libdsl/instr` and `instr` relative to the working directory.
A relative C++ `__FILE__` depends on the runtime working directory.
Use `loadFile(path)` for an exact filename. Ship the files with the program.
Load only trusted catalogs. These readers expect the line format generated
here and perform structural checks, without validating instruction legality.
C++ accepts the JSON subset used by these catalogs.

Register aliases and slices resolve to bank, root, index, bit offset and
width. Flags use qualified names such as `NZCV.Z`. Profile values are strings.
The operation selector implements table priority only. Apply backend-specific
lowering and the operation's setup before printing. For each part emit its
literal, then expand its role with the requested view if the role is nonempty.
Newlines and tabs are decoded. Machine records retain nested source fields
as `dsl::isa::Json` (fields, elements, scalar and kind).
The lowercase first token of inst indexes byMnemonic. Imports remain in
machines. Indices preserve source order. Keep the arrays in that order.

## Selecting instructions from an e-graph

Call `graph.saturate` with your equivalences and limits first. Check its stop
reason if completeness matters. Selection rebuilds congruence and considers
all matching alternatives currently in the graph, including nested patterns.
In C++ with `using namespace dsl::isa`:

```cpp
auto db = load("rv64");
dsl::EGraph g;
auto x = g.add("x"), r = g.add("(double x)");
g.saturate({dsl::sexpr_rule("(= (double ?x) (add ?x ?x))")});
auto plan = selectInstructions(db, g, r, "l", {x},
    {{"(add ?a ?b)", "add", {"?a","?b"}, 1}});
```

Inputs are already available virtual registers. Supply pure, semantically valid rules and a
single value class for the whole expression. Each rule names an operation
resolved by selectOperation. Arguments bind all pattern variables in catalog
operand order excluding rd. Repeated arguments are allowed. All operands
must admit the class's register bank. Invalid rules and uncovered roots throw.

The selector enumerates matches without a practical cap. Bound graph growth
and pattern complexity upstream. Relaxation minimizes additive tree cost
over representable covers, charging each source occurrence separately.
Costs must be positive. Overflowing candidates are skipped and ties retain
the first discovered cover. Shared classes emit once, so this objective
does not optimize global DAG cost. Instructions are dependency ordered.
The result and sources are canonical e-class IDs at selection time.
Index db.operations with instruction.operation for syntax and setup.
Register allocation, two-address copies, feature checks and encoding remain
the caller's responsibility.
