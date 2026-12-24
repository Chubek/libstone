# SequentIR standard library

`seq_create()` registers the C standard library. Use
`seq_invoke(ctx, "std.<library>.<operation>", input, output, user)` to call an
export. `std.library.list` (or `seqir libraries`) lists registered export names,
one per line. A library is the `std.<library>` namespace of those names; a
fresh context has 44 exports across 32 standard namespaces. The list also includes native
exports registered later by the host or by extensions.

The C ABI takes NUL-terminated input. Output is delivered with an explicit
byte count and may contain NULs. A nonzero output-sink return fails the
invocation. Numeric results have no trailing newline unless specified. The
`seqir library NAME [FILE]` command adds a presentation newline on stdout;
use the C ABI for exact binary results.

## Strings, data, and logic

In the formats below, `\n` denotes one literal newline. Space-separated
numeric formats accept ASCII whitespace (space, tab, LF, CR, VT and FF)
between fields and on either end. Unsigned decimal values contain digits
only, with no sign or base prefix. These formats reject extra fields and
values outside the stated range.

| Export | Input | Result |
| --- | --- | --- |
| `std.string.replace` | `needle\nreplacement\ntext` | Bytewise literal replacement of all left-to-right, non-overlapping matches. The needle cannot be empty. An empty replacement deletes matches. The rest of the input is the text, including newlines. Results larger than 16 MiB fail. |
| `std.bytes.hex_encode` | Raw, NUL-free bytes | Two lowercase hexadecimal digits per input byte. |
| `std.bytes.hex_decode` | An even number of ASCII hex digits, either case, with no whitespace | Raw bytes, including zeros. Empty input decodes to zero bytes. |
| `std.collections.sort_unique` | Zero or more whitespace-separated `u64` values | Distinct values in ascending numeric order, separated by one space. |
| `std.logic.postfix` | Whitespace-separated `true`, `false`, `not`, `and`, `or`, `xor` | A Boolean expression evaluated as a postfix stack program. `not` consumes one value; the other operators consume two. Exactly one value must remain. Returns `true` or `false`. |
| `std.tensor.transpose` | `rows cols values...` with positive dimensions and exactly `rows * cols` row-major `u64` elements | `cols rows transposed-values...`, with one space between fields. The result can be used as input to recover the original layout. |

For example:

```sh
printf 'aa\nX\naaaa' | seqir library std.string.replace
# XX
printf '2 3 1 2 3 4 5 6' | seqir library std.tensor.transpose
# 3 2 1 4 2 5 3 6
```

## Control, diagnostics, and analysis

### `std.control.run_if`

Input is `boolean\ntrue-selector\nfalse-selector\nmodule`. The first line is
exactly `true` or `false`. A selector is an IR function identifier followed by
zero or more whitespace-separated `u32`, `true`, or `false` arguments. Both
selectors must be well formed; only the selected function is resolved and
executed. The module uses ordinary SequentIR text and is validated by the
interpreter. The result is the normal `std.eval.run` result; calls use the
context's foreign bindings. The unselected function need not exist.

### `std.diagnostics.excerpt`

Input is `line radius\nsource`: a one-based focus line and the number of
neighboring lines to display on each side. The focus line must exist. The
range is clipped to the source, and LF separates physical lines. A trailing
LF does not create an additional line; a final line without LF is supported.
Source line bytes are preserved, and each output line ends in LF. Prefixes
are `> N | ` for the focus line and `  N | ` for the surrounding lines.

```text
  1 | sequent 1
> 2 | func main u32
  3 | join entry
```

### `std.graph.distance`

Input is `vertices source target [from to ...]`, an unweighted directed edge
list on vertices numbered from `0` through `vertices - 1`. A graph can have
1 to 1,000,000 vertices. All endpoints are checked; loops and parallel edges
are allowed. The result is the minimum number of edges from source to
target, or `-1` when no path exists. The distance from a vertex to itself is
zero. For example, `4 0 3 0 1 1 3 0 2` returns `2`.

### `std.effects.within`

Input is `limit\nmodule` with a `u64` limit on the conservative count of
effectful cuts in the verified module. Returns `true` when the count is
less than or equal to the limit, otherwise `false`. This uses the
`effects` field of `std.analysis.facts`: calls, acquisitions, releases and
cuts producing linear or affine resources are counted once per occurrence,
across all functions and joins. The check is static; it neither runs nor
restricts the module and is independent of runtime call or loop counts.

## Host I/O

### `std.io.write_line`

Appends one LF byte to the entire input and sends it in a single call to
the sink configured by `seq_set_sink`. Returns the number of bytes accepted,
including the LF, to the invocation sink. A missing or rejecting configured
sink fails before a byte count is returned. If the invocation sink rejects
the count, the host sink may already have accepted the line.

### `std.fs.read`

Input is `max-bytes\npath`: a decimal limit from zero to 16,777,216
(16 MiB), then a nonempty host path. The path is consumed verbatim, without
trimming; Windows paths are supplied as UTF-8. Opens the regular file using
host filesystem permissions, following normal host path and symlink
resolution. The invocation succeeds only when the file can be read through
EOF within the byte limit, and returns its exact bytes. Oversize files,
directories, nonregular files, and open or read errors fail without
emitting a partial result. Relative paths resolve against the current
working directory.

## Core and existing utilities

`IR` means a complete SequentIR text module. Selectors on their own first
line are separated from the following module or payload by literal LF.
Serialization in this table is the native textual serialization API.

| Library | Exports and input |
| --- | --- |
| `std.meta` | `parse` (IR); `fragment` (declarations without the version header); `function` (`name\nIR`); `send` (IR, canonicalized and sent to both sinks). |
| `std.sink` | `write` (payload, sent unchanged to both sinks). |
| `std.verify` | `check` (IR). |
| `std.serialize` | `encode` (IR). |
| `std.deserialize` | `decode` (serialized IR). |
| `std.analysis` | `facts` (IR; returns JSON). |
| `std.rewrite` | `fold` (IR; returns rewritten IR). |
| `std.target` | `compile` (`target\nIR`). |
| `std.schedule` | `list` (`target\nIR`). |
| `std.eval` | `run` (`function [arguments...]\nIR`). |
| `std.symbols` | `list` (IR; lists functions). |
| `std.interop` | `list` (IR; lists external declarations and foreign symbols). |
| `std.cfg` | `edges` (IR; lists each function's join edges). |
| `std.linear` | `resources` (IR; counts linear and affine bindings). |
| `std.type` | `layout` (type; returns byte size and alignment). |
| `std.memory` | `allocate` (byte size); `release` (region ID); `used` (empty); `read` (`region offset\nlength`); `write` (`region offset\npayload`); `copy` (`destination destination-offset source source-offset length`); `align_up` (`offset alignment`). |
| `std.version` | `get` (empty; returns the native API version). |
| `std.library` | `list` (empty; lists registered exports). |
| `std.text` | `length` (byte count), `utf8_length` (Unicode scalar count, requires valid UTF-8), `trim` (trim ASCII whitespace); all take raw text. |
| `std.math` | `sum` (whitespace-separated `u32` values; returns their sum modulo `2^32`). |
| `std.bits` | `popcount` (one decimal `u32`; returns the number of set bits). |
