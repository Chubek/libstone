# Parsing Ghidra SLEIGH with `std.Sleigh`

`std.Sleigh` turns Ghidra SLEIGH sources (`.slaspec` and `.sinc`) into a
normalized JSON model. Import it as `.import std.Sleigh as SLEIGH`; the
unqualified names also work. It does not assemble, disassemble, execute p-code,
or generate a SLEIGH compiler. It preprocesses the source, lexes it, groups the
tokens, and parses the structural declarations and constructor bodies into a
typed JSON description that downstream tools can inspect.

```text
.language "SleighDemo"
.import std.Sleigh as SLEIGH
.token SOURCE: String = /[^\r\n]+/
.skip /[\r\n]+/
.rule Start
'syntax: source:SOURCE EOF
'semantics:
let document = SLEIGH:parse($source, "inline.slaspec", "", "");
print(SLEIGH:version());
return document;
.end
```

Build the companion and run the bundled example from the repository root:

```sh
cmake -S cornerstone/LLSynth/stdlib/Sleigh -B build/llsynth-sleigh
cmake --build build/llsynth-sleigh --target llsynth_sleigh --parallel

perl cornerstone/LLSynth/scripts/llsynth.pl --mode=interpret -T python3 \
  -o sleigh-demo.py cornerstone/LLSynth/examples/sleigh/parse-inline.llsynth

LLSYNTH_LIBRARY_PATH="$PWD/build/llsynth-sleigh" \
  python3 sleigh-demo.py <<'EOF'
define endian=little; define alignment=2; define space ram type=ram_space size=2 default; define token op (8) op=(0,7); :nop is op=0 { }
EOF
```

The tool prints `1.0.0`, then the normalized document for the inline source:
one little-endian token named `op` with an 8-bit field from bit 0 to bit 7, one
`ram` space, and one `nop` constructor. The single-line form works because
SLEIGH declarations are semicolon-terminated; real `.slaspec` files keep their
usual line breaks.

## API

All calls take and return `String`. A failed library call returns the empty
string; the wrapper raises `!Parse` with the bare diagnostic, which it prefixes
with `SLEIGH: `. Use the functions below through the imported module:

| Call | Result |
| --- | --- |
| `SLEIGH:parse(source, filename, includePaths, defines)` | Preprocess and parse an in-memory source into the JSON document. |
| `SLEIGH:parseFile(path, includePaths, defines)` | Read `path`, then preprocess and parse it. |
| `SLEIGH:preprocess(source, filename, includePaths, defines)` | Return the expanded source text. |
| `SLEIGH:preprocessFile(path, includePaths, defines)` | Read `path` and return its expanded text. |
| `SLEIGH:lex(source, filename)` | Lex a pre-processed fragment and return a JSON array of tokens. |
| `SLEIGH:version()` | Return the companion version, currently `1.0.0`. |

`filename` is used for diagnostics and for resolving relative includes; use
`""` for inline text. `parse` always preprocesses its input. `lex` deliberately
does **not** preprocess: it consumes an already-expanded fragment, so call
`preprocess`/`preprocessFile` first when the text contains `@include` or
`@define` directives.

`includePaths` is a colon-separated list of directories (newlines are also
accepted for convenience). An include is resolved relative to the including
file first, then against each directory in order. `defines` is a
newline-separated list of `NAME=VALUE` entries; one layer of matching single or
double quotes is removed from `VALUE`, a bare `NAME` defines an empty value,
and blank lines and lines beginning with `#` are ignored. Caller defines are
visible to the preprocessor and are reported in the document's `defines`
object.

Preprocessing supports `@include`, `@define`, `@undef`, `@ifdef`, `@ifndef`,
`@if`, `@else`, and `@endif`, with `${NAME}`, `$(NAME)`, and bare-name
expansion. Both `@include "file.sinc"` and `@include <file.sinc>` are accepted.

## Diagnostics

Errors are ordinary strings such as:

```text
demo.slaspec:12: expected ';'
```

The file and line are included when the frontend knows them; lexer and
preprocessor errors use the same shape. A failed call leaves the result empty
and records the message until the next successful call. The C ABI exposes that
message through `llsynth_sleigh_error()`; `std.Sleigh` reads it in `checked()`
and raises `!Parse`.

The C string itself is bare (no `SLEIGH:` prefix). Bare messages are also
produced for I/O problems, for example `absent.slaspec: cannot open file`, and
input is rejected when it contains a NUL byte.

## JSON schema

The document has `format` `"llsynth-sleigh"` and `version` `1`. Output is
pretty-printed with two-space indentation and deterministic ordering: arrays
keep source order, while `attributes` and `defines` objects are sorted by key.
Strings are UTF-8; quotes, backslashes, and control characters are escaped.
Absent numbers and strings are `null` where the schema says so.

Top-level keys:

| Key | Value |
| --- | --- |
| `format`, `version` | Literal `"llsynth-sleigh"` and `1`. |
| `file` | The `filename` argument, or `""`. |
| `endian` | `"big"`, `"little"`, or `"unspecified"`. |
| `alignment` | Declared alignment in bytes, or `null`. |
| `spaces` | `define space` declarations. |
| `tokens` | `define token` declarations. |
| `contexts` | `define context` declarations. |
| `varnodes` | `define register` and `define ram` groups, one entry per group. |
| `bitRanges` | `define bitrange` declarations. |
| `pcodeops` | `define pcodeop` declarations. |
| `attachments` | `attach names` / `values` / `variables`. |
| `macros` | `macro` definitions. |
| `tables` | Tables referenced by constructor headers, when one is named. |
| `withBlocks` | `with ... { ... }` groups. |
| `constructors` | Top-level constructors. Nested `with` constructors also appear inside their block. |
| `includes` | Include targets found in the original source, in order. |
| `defines` | The caller-provided `defines` entries, as strings. |
| `rawDefinitions` | Flattened text of units that no typed parser claimed. |

Every declaration-like entry carries `location` with `file`, `line`, and
`column` (all present; `line`/`column` are `0` when unknown).

| Entry | Keys |
| --- | --- |
| space | `name`, `type`, `size`, `wordsize`, `default`, `attributes`, `flags`, `location` |
| token | `name`, `size`, `endian`, `hasExplicitEndian`, `fields`, `attributes`, `flags`, `location` |
| field | `name`, `low`, `high`, `attributes`, `location` |
| context | `name`, `fields`, `attributes`, `flags`, `location` |
| varnode | `space`, `names`, `offset`, `size`, `location` |
| bitRange | `name`, `base`, `lsb`, `nbits`, `location` |
| pcodeop | `names`, `location` |
| attachment | `kind`, `names`, `values`, `valueIsString`, `location` |
| macro | `name`, `arguments`, `statements`, `source`, `location` |
| table | `name`, `location` |
| withBlock | `header`, `pattern`, `constructors`, `source`, `location` |
| constructor | `table`, `display`, `mnemonic`, `operands`, `pattern`, `disassembly`, `semantics`, `unimpl`, `exported`, `withHeader`, `source`, `location` |

`attributes` is an object of declaration attributes such as `type`, `size`, or
`wordsize`; `flags` is an array of bare declaration words such as `default`.
Field and context `attributes` are arrays of modifiers such as `signed`, `hex`,
`dec`, or `noflow`. `valueIsString` has one boolean per attachment value
indicating whether the value was written as a string literal. `unimpl` is true
for constructors declared with `unimpl`, `exported` for `export` constructors,
and `withHeader` is the enclosing `with` header or `""`.

### Expressions

Expression nodes are `{"kind": ..., ...fields..., "args": [...]}`. Children are
always in `args`, including for unary nodes.

| kind | Additional fields |
| --- | --- |
| `int` | `value` (integer) |
| `identifier` | `name` |
| `sized` | `size` (bytes, or `null`) |
| `bitrange` | `lsb`, `size` (bits, or `null`) |
| `unary` | `op` |
| `binary` | `op` (`args[0]` left, `args[1]` right) |
| `call` | `name` |
| `deref` | `space` (string or `null`), `size` (bytes or `null`) |
| `label` | `name` |
| `indirect` | none |

### Patterns

Pattern nodes are `{"kind": ..., ...fields..., "parts": [...]}`.

| kind | Additional fields |
| --- | --- |
| `empty` | none |
| `constraint` | `name`, `op` (`=`, `!=`, `<`, `<=`, `>`, `>=`), `value` (expression) |
| `operand` | `name` |
| `and`, `or`, `sequence` | none; children in `parts` |
| `ellipsis` | `left`, `right` booleans and any bound `parts` |

### Statements

Statement nodes are `{"kind": ..., ...fields..., "body": [...]}`. `body` is
the nested block for `if` (when present) and is empty otherwise.

| kind | Additional fields |
| --- | --- |
| `local` | `name`, `size` (bytes, or `null`) |
| `label` | `name` |
| `assign` | `target`, `value`; a store appears as an `assign` whose target is a `deref` |
| `expr` | `value` |
| `if` | `condition`, `target` |
| `goto` | `target` |
| `call` | `target` |
| `return` | `value` (or `null`) |
| `build` | `table` |
| `crossbuild` | `table`, `value` |
| `export` | `name`, `value` |

Macro bodies and constructor disassembly/semantics use the same statement
nodes. The disassembly block is `disassembly`; the p-code body is `semantics`.

### Tokens

`SLEIGH:lex` returns a JSON array. Each element is
`{"kind", "text", "raw", "line", "column"}`. `kind` is one of `identifier`,
`integer`, `string`, `operator`, `keyword`, `preprocessor`, `comment`, or
`end`; `text` is the decoded spelling (strings lose their quotes) and `raw` is
the exact source spelling. Comments are normally dropped by the lexer, so
`comment` tokens appear only where the implementation retains them.

## What is preserved and what is not

The parser is structural and normalized, not a full SLEIGH semantic
implementation. It preserves:

* all top-level declarations, their attributes and flags, and source
  locations;
* token, context, and field bit ranges with modifiers such as `signed`, `hex`,
  and `noflow`;
* spaces and register/ram groups, including default-space flags;
* attachments, p-code operation definitions, macros, `with` groups, and both
  top-level and nested constructors;
* constructor display text, operands, mnemonic, table, pattern tree,
  disassembly actions, and p-code statements;
* include targets from the original source and caller defines;
* any unit that the typed parsers do not claim, flattened into
  `rawDefinitions`, so unknown syntax is not silently dropped.

It does **not**:

* validate that patterns are disjoint, complete, or encodable, or that operand
  names resolve to fields/subtables;
* expand macros, evaluate display operators, or compute constructor semantics;
* assemble, disassemble, execute p-code, or lift to another IR;
* verify endian/alignment consistency with the declared spaces or tokens;
* preserve comments or exact whitespace (declaration text is normalized);
* guarantee that every construct in a very new Ghidra release is typed — such
  units fall back to `rawDefinitions`.

Text is read fully into memory and the JSON is built as one string, so memory
use scales with the source plus the document (a few megabytes for a large bank
architecture). There is no fixed input-size cap; callers that accept untrusted
input should impose their own.

## Runtime and build

The companion target is `llsynth_sleigh`, which produces
`libllsynth_sleigh.so` in the CMake library output directory. The standalone
commands above write `build/llsynth-sleigh/libllsynth_sleigh.so`; configuring
the whole project writes `build/llsynth-native/lib/libllsynth_sleigh.so`. The
companion requires only C++17 and POSIX; there are no third-party
dependencies. `LLSYNTH_BUILD_SLEIGH=OFF` skips it when configuring the whole
LLSynth native project.

To build the whole LLSynth native project instead of just this companion:

```sh
cmake -S cornerstone/LLSynth -B build/llsynth-native
cmake --build build/llsynth-native --target llsynth_sleigh --parallel
```

Python tools generated with `-T python3` load `.extern c` libraries with
`ctypes` on first use. The loader searches `LLSYNTH_LIBRARY_PATH`
(colon-separated directories) for the bare library name, so either set it or
install the library where the platform loader finds it:

```sh
LLSYNTH_LIBRARY_PATH="$PWD/build/llsynth-sleigh" python3 tool.py
# or
LD_LIBRARY_PATH="$PWD/build/llsynth-sleigh" python3 tool.py
```

C tools link the shared library directly with `SleighApi.h`. For example:

```c
#include <stdio.h>
#include "SleighApi.h"

int main(void) {
    const char *json = llsynth_sleigh_parse_file("demo.slaspec", "", "");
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

The returned pointers are owned by the library and remain valid only until the
next call on the same thread; copy the string if you need to keep it. The C++
tool target is not supported for `.extern c` libraries.

The checked-in `bank/` directory is the Ghidra SLEIGH architecture bank. It is
reference/test data and is not built, installed, or required at generation
time. Pass its `.slaspec` paths to `parseFile` (or point `includePaths` at the
`data/languages` directories) when you want to inspect a real architecture.

Run the focused tests against a built companion:

```sh
LLSYNTH_SLEIGH_LIBDIR="$PWD/build/llsynth-sleigh" \
  python3 cornerstone/LLSynth/tests/stdlib/test_sleigh.py
```

Related companions and guides:

* [Validation](sleigh-validation.md): structural and semantic diagnostics.
* [Assembly](sleigh-assembly.md): encode SLEIGH assembly text to bytes.
* [Instruction selection](sleigh-select.md): macro and BURS selection over
  SLEIGH constructor p-code.
