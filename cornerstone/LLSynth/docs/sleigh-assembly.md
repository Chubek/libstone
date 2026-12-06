# Assembling SLEIGH text with `std.Sleigh`

`std.Sleigh` can assemble a small but useful subset of Ghidra SLEIGH
constructors. The assembler consumes the parsed constructor model described in
[Parsing Ghidra SLEIGH](sleigh.md), matches newline-separated source text
against constructor displays, resolves display operands to pattern operands,
and writes fixed-width token bytes. It does not run p-code, expand macros, or
relocate branch targets.

```text
.language "SleighDemo"
.import std.Sleigh as SLEIGH
.token SOURCE: String = /[^\r\n]+/
.skip /[\r\n]+/
.rule Start
'syntax: source:SOURCE EOF
'semantics:
let report = SLEIGH:assemble($source, "inline.slaspec", "", "",
                             "add ra, sp, gp");
print(report);
return report;
.end
```

## API

| Call | Result |
| --- | --- |
| `SLEIGH:assemble(source, filename, includePaths, defines, text)` | Parse `source`, assemble `text`, and return the JSON report. |
| `SLEIGH:assembleFile(path, includePaths, defines, text)` | Read and parse the `.slaspec` at `path`, then assemble `text`. |
| `SLEIGH:version()` | Companion version. |

Both calls return a JSON string on success. A failure returns the empty string
and sets the thread-local error; `std.Sleigh` reads it and throws `!Assemble`
with the prefix `SLEIGH assembly: `. The C ABI functions are:
```c
const char *llsynth_sleigh_assemble(const char *source, const char *filename,
                                    const char *include_paths,
                                    const char *defines,
                                    const char *assembly);
const char *llsynth_sleigh_assemble_file(const char *path,
                                         const char *include_paths,
                                         const char *defines,
                                         const char *assembly);
```

`include_paths` is colon- or newline-separated. `defines` is newline-separated
`NAME=VALUE`, matching the parser API. `filename` is the SLEIGH source name used
for include resolution and parse diagnostics; assembly diagnostics always use
the synthetic name `input.s` because the API has no separate assembly filename.

`std.Sleigh` exports `assemble`/`assembleFile`; `std.assembler` exports a
different `assemble`. Import at least one of them qualified when a
specification uses both libraries.

## Input grammar

Input is newline-separated text. One line is one instruction:

```text
# a comment
add ra, sp, gp
addi ra, sp, -1
// another comment
```

* An empty or whitespace-only line is ignored.
* A line whose first non-space character is `#` is a comment. A `#` elsewhere
  starts a comment only when it is followed by whitespace or end of line, which
  keeps Toy-style `#5` immediates usable. `//` starts a comment outside quoted
  strings.
* Lines beginning with `.text`, `.data`, `.section`, `.byte`, `.word`, `.align`,
  `.globl` and the other common assembler directives are rejected with a
  line-numbered diagnostic. Other `.`-prefixed text is left for normal
  mnemonic matching. `@` directives and `define`/`attach`/`macro`/`with`
  declarations are rejected.
* Operands are separated by commas and by display punctuation. Parentheses,
  brackets, and braces are balanced, and quoted strings are kept as one token.
* Integer operands accept decimal, `0x`/`0X` hexadecimal, `0b`/`0B` binary,
  `0o`/`0O` octal, `$` hexadecimal, an optional leading `+`/`-`, and an optional
  leading `#`.
* Register and attachment names are case-sensitive. Mnemonic and display
  literals are matched case-insensitively.
* Supported operand shapes include `16(x2)`, `[x2 + 16]`, `x2+16`,
  `disp(base, index)`, `(imm8,X)`, and `(imm8),Y`. The shape comes from the
  constructor display; the assembler does not invent addressing modes.

## Matching and encoding rules

1. Root constructors are those with an empty table name. Named-table
   constructors are selected recursively as subtable operands.
2. The assembler matches the input token stream against the constructor
   display. A display identifier that names a pattern operand, a display-local,
   or a table is a placeholder; punctuation, mnemonics, and implicit varnode
   names are literals. `^` is concatenation (`sk^CC` accepts `skeq`), and a
   display `#` before an immediate is optional. A plain field placeholder does
   **not** swallow a leading `#`; only a subtable placeholder may carry that
   spelling into its own display. This keeps immediate and direct forms
   distinct: `LDA #$10` selects the immediate subtable and `LDA $10` selects
   the direct one.
3. A placeholder may cover several input tokens, which is how subtable
   operands such as `[r1]`, `(16,X)`, and `immI(rs1)` are passed through to
   their own table.
4. `&` binds fields of the current token. `;` advances to the next token.
   A subtable operand starts at the current token and may consume several
   tokens; its slots are merged into the enclosing encoding.
5. `|` alternatives are tried independently. An alternative that conflicts
   with already encoded bits is discarded. Alternatives that survive and
   produce different bits are reported as ambiguous.
6. `...` permits unspecified bits in the current token; they encode as zero.
   Without an ellipsis, every bit of every emitted token must be specified by a
   field or a constraint. A constructor that leaves bits unspecified is
   rejected rather than guessed.
7. Token fields set by a pattern operand use the operand value. If the field
   has `attach variables` or `attach names`, the spelling is looked up in the
   attached list (`_` entries are holes and cannot be selected). If the field
   has `attach values`, the numeric operand is mapped to its list index.
   Numeric register indexes are not accepted for `attach variables`/`names`.
8. Signed fields (`signed` attribute) accept negative values; unsigned fields
   reject them. Every field value is range-checked against its `(low, high)`
   width. Positive values that fit the raw bit width are accepted for signed
   fields.
9. Bit numbering follows SLEIGH: `field = (low, high)` is an inclusive
   least-significant-bit range of the token value. Fields are placed at those
   bit positions, then each token is serialized in the token's explicit
   endianness, otherwise the architecture endianness, otherwise little endian.
   Token sizes must be positive multiples of 8 bits.
10. Display-local assignments such as
    `[ computed = (imm1213 << 8) | imm0007 ]` are inverted for the simple
    `(a << N) | b`, `a + c`, `a - c`, `a * c`, and `a / c` forms. Expressions
    using `inst_start` or `inst_next` are rejected as unsupported relocations.
11. If a constructor is inside a `with` block, the block's context pattern is
    encoded first. A context field that cannot be derived from the display or a
    constraint fails with a clear message instead of producing wrong bytes.
12. When several constructors match, the assembler prefers the highest display
    match score, then the smallest encoded instruction, then source order.
    Identical bytes are not ambiguous; different bytes with equal score and
    size are reported with both candidate displays and locations.

## JSON schema

Success returns an object with `format` `"llsynth-sleigh-assembly"` and
`version` `1`:

```json
{
  "format": "llsynth-sleigh-assembly",
  "version": 1,
  "input": "add ra, sp, gp\naddi ra, sp, -1\n",
  "valid": true,
  "bytes": [179, 0, 49, 0, 147, 0, 241, 255],
  "hex": "b30031009300f1ff",
  "instructions": [
    {
      "offset": 0,
      "size": 4,
      "table": "",
      "mnemonic": "add",
      "display": "add rd , rs1 , rs2",
      "constructor": ": add rd , rs1 , rs2 is ...",
      "bytes": [179, 0, 49, 0],
      "fields": { "funct3": 0, "funct7": 0, "r0711": 1 }
    }
  ]
}
```

| Key | Meaning |
| --- | --- |
| `input` | The exact assembly text passed to the assembler. |
| `valid` | Always `true` on success. |
| `bytes` | Concatenated instruction bytes in input order. |
| `hex` | Lowercase hexadecimal of `bytes`. |
| `instructions` | One entry per assembled line, in order. |
| `offset` | Byte offset in `bytes`. |
| `size` | Number of bytes emitted by this instruction. |
| `table` | Constructor table name; empty for a root constructor. |
| `mnemonic` | First display piece as recorded by the parser. |
| `display` | Normalized constructor display. |
| `constructor` | Flattened constructor source. |
| `bytes` | Encoded token bytes for this instruction. |
| `fields` | Sorted map of encoded field name to numeric value. |

Grouped fields are reported under their own names; a register attached to
`r0711` appears as `r0711`, not as the display name `rd`. Values are the
semantic value used for the field (signed fields keep their sign).

## Diagnostics

Errors are strings with a line number and, where useful, candidate displays:

```text
input.s:2: no constructor matches 'foo ra'
input.s:1: cannot assemble 'add q1, x2, x3': unknown register 'q1' for field 'rd'
input.s:1: cannot assemble 'addi x1, x2, 5000': field 'imm': value 5000 does not fit in a 12-bit field
input.s:1: unbalanced '('
input.s:1: assembly directives are not supported ('.text')
input.s:1: ambiguous assembly 'foo 1': foo a (spec.slaspec:3) or foo a (spec.slaspec:4)
```

A failure clears the result, so a generated tool sees `""` and throws
`!Assemble`. The C ABI returns `""` and `llsynth_sleigh_error()` supplies the
message.

## Supported and unsupported SLEIGH features

Supported:

* Fixed-width tokens with any number of 8-bit bytes, per-token or
  architecture endianness, named fields, `signed`, and overlapping fields.
* `&`, `|`, `;`, `=`, `!=`, `<`, `<=`, `>`, `>=`, bare operands, empty
  patterns, and ellipsis.
* Register/name/value attachments, including holes and implicit varnodes in a
  pattern.
* Root and named-table constructors, recursive subtables, and simple
  constructor-local context assignments.
* Constructors inside `with` blocks when their context constraints are
  satisfiable from constants or operands.
* Newline-separated multi-instruction input with offsets, comments, and
  hexadecimal output.

Not supported (documented limits):

* Branch targets, labels, PC-relative fixups, relocations, and macro
  expansion. A display local that mentions `inst_start`/`inst_next` fails
  explicitly.
* P-code execution, semantic evaluation, and p-code-based aliasing.
* Variable-length instruction grammars, prefix sequences, and constructors
  whose display cannot be matched without decoding bytes first.
* `define bitrange` operands and constraints.
* Context selection that depends on a value not present in the display or a
  constant constraint.
* Floating-point literals, symbol expressions, and assembly directives.
* Immediate values outside the signed 64-bit range; token fields wider than
  64 bits.
* Automatic filling of unspecified bits when no ellipsis is present.

Determinism: the assembler uses ordered maps and stable sorts, performs no I/O
while encoding, links no third-party libraries, and never throws across the C
ABI. Input is read fully into memory; there is no fixed input-size cap.

## Build and test

Build the companion:

```sh
cmake -S cornerstone/LLSynth/stdlib/Sleigh -B build/llsynth-sleigh
cmake --build build/llsynth-sleigh --target llsynth_sleigh --parallel
```

Build the whole LLSynth native project instead:

```sh
cmake -S cornerstone/LLSynth -B build/llsynth-native
cmake --build build/llsynth-native --target llsynth_sleigh --parallel
```

Run the assembler tests against the built library:

```sh
LLSYNTH_SLEIGH_LIBDIR="$PWD/build/llsynth-sleigh" \
  python3 cornerstone/LLSynth/tests/stdlib/test_sleigh_assembler.py
```

The test file generates Python and (when a C compiler is available) C11 tools
from an `.llsynth` probe, exercises the RISC-V, Toy, and 6502 reference banks,
checks diagnostics, verifies multi-line offsets through the C ABI with
`ctypes`, and prints an informational constructor-capability sweep. It skips
when neither `LLSYNTH_SLEIGH_LIBDIR` nor `LLSYNTH_NATIVE_LIBDIR` is set.

## Examples

RISC-V (bank names):

```text
add ra, sp, gp        # b3 00 31 00  (0x003100b3)
addi ra, sp, -1       # 93 00 f1 ff  (0xfff10093)
lw ra, 16(sp)         # 83 20 01 01  (0x01112083)
```

Toy (big endian, 16-bit tokens):

```text
add r1, r2            # c0 12
mov r3, r4            # df 34
ret                   # f4 00
add r1, #5            # c8 15
```

6502 (little endian):

```text
NOP                   # ea
LDA #$10              # a9 10
ADC #$10              # 69 10
LDA $1234             # ad 34 12
ASL A                 # 0a
```

C ABI example:

```c
#include <stdio.h>
#include "SleighApi.h"

int main(void) {
    const char *json = llsynth_sleigh_assemble_file(
        "riscv.lp64d.slaspec", "", "", "add ra, sp, gp\n");
    if (!*json) {
        fprintf(stderr, "%s\n", llsynth_sleigh_error());
        return 1;
    }
    fputs(json, stdout);
    return 0;
}
```

```sh
cc -std=c11 demo.c -I cornerstone/LLSynth/stdlib/Sleigh/include \
  -L build/llsynth-sleigh -lllsynth_sleigh -o demo
```

The returned pointer is owned by the library and is valid until the next call
on the same thread.
