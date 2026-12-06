# Validating Ghidra SLEIGH with `std.Sleigh`

`std.Sleigh` can validate a parsed `.slaspec`/`.sinc` source and return a
deterministic JSON diagnostic report. Validation is **structural**: it checks
the normalized model produced by the parser. It is intentionally conservative
and does not attempt to be a full SLEIGH compiler.

```text
.language "SleighValidate"
.import std.Sleigh as SLEIGH
.token SOURCE: String = /[^\r\n]+/
.skip /[\r\n]+/
.rule Start
'syntax: source:SOURCE EOF
'semantics:
let report = SLEIGH:validate($source, "inline.slaspec", "", "");
print(report);
return report;
.end
```

## API

| Call | Result |
| --- | --- |
| `SLEIGH:validate(source, filename, includePaths, defines)` | Parse and validate an in-memory source. |
| `SLEIGH:validateFile(path, includePaths, defines)` | Read, parse, and validate a file. |

The signatures, include-path grammar (`:` or newline separated), and `defines`
grammar (`NAME=VALUE` per line) match `parse`/`parseFile`; see
[`sleigh.md`](sleigh.md).

A successfully parsed source **always** returns a JSON report, even when the
source has validation errors. A preprocessing, lexing, or parsing failure is
different: the function returns the empty string and records the parser
diagnostic. `std.Sleigh` wraps that in `checked()`, so callers see `!Parse`
with the original message. In C, the same contract holds:
`llsynth_sleigh_validate()`/`llsynth_sleigh_validate_file()` return `""` on a
parse failure and `llsynth_sleigh_error()` describes it. A report is never
suppressed merely because it contains errors.

## Report schema

```json
{
  "format": "llsynth-sleigh-validation",
  "version": 1,
  "file": "demo.slaspec",
  "valid": false,
  "counts": {
    "error": 1,
    "warning": 2,
    "info": 0
  },
  "diagnostics": [
    {
      "severity": "error",
      "code": "SLEIGH010",
      "message": "field 'op' of token 'instr' extends past the 8-bit token width",
      "location": {
        "file": "demo.slaspec",
        "line": 12,
        "column": 1
      }
    }
  ]
}
```

* `format` and `version` are the literal `"llsynth-sleigh-validation"` and `1`.
* `file` is the `filename` argument (or the path passed to `validateFile`).
* `valid` is `true` if and only if `counts.error` is zero. Warnings and info
  entries do not make a specification invalid.
* `counts` has exactly the keys `error`, `warning`, and `info`.
* Every diagnostic has `severity` (`"error"`, `"warning"`, or `"info"`), a
  stable `code`, a human-readable `message`, and a `location` with `file`,
  `line`, and `column`. Unknown positions use `0`.

Diagnostics are emitted in source order where the frontend records positions,
then by `code` and `message` for a stable result. Output is two-space
pretty-printed UTF-8 JSON with control characters escaped; there is no external
JSON dependency. Two runs on the same input produce byte-identical reports.

Because the parser normalizes declaration text and preprocesses includes, every
location currently points into the preprocessed main source and uses the
`filename` supplied by the caller. P-code diagnostics are attached to the
enclosing macro or constructor rather than to an individual statement, because
the structured statement nodes do not carry their own source locations.

## Severity policy

* **error** — the model is structurally inconsistent and a SLEIGH compiler
  would reject it or derive a contradictory layout. `valid` becomes `false`.
* **warning** — the specification may still be correct, but something is
  missing, ambiguous, or suspicious. Warnings never change `valid`.
* **info** — a summary that is useful in a report but not actionable per
  entity, currently the count of `unimpl` constructors.

Error checks are chosen to have low false-positive rates on the Ghidra SLEIGH
bank, and errors are reserved for conflicts that a SLEIGH compiler would reject
or that produce a contradictory layout. Where real-world SLEIGH is deliberately
permissive, the validator follows the bank rather than a stricter reading of
the grammar. In particular:

* repeating `define context CONTEXT` is legal when it only adds new fields
  (real RISC-V/Andestar specs extend the shared context this way); redefining a
  field is an error;
* token-level `endian=` intentionally overrides `define endian` and is not a
  conflict;
* overlapping register ranges are legal register aliases; only a reused
  register *name* at a different range is an error;
* `crossbuild` resolves p-code section symbols (`<<NAME>>`) as well as tables,
  and the `instruction` root table is buildable;
* repeated constructor display shapes are reported as an aggregated advisory
  warning (`SLEIGH052`), not an error: one diagnostic is emitted per distinct
  `table + mnemonic + operand shape` group. Ghidra permits these forms and its
  assembler resolves them by trying constraints.

## Diagnostic codes

### Errors

| Code | Meaning |
| --- | --- |
| `SLEIGH001` | Duplicate space, token, pcodeop, field, context field, or within-group register name. |
| `SLEIGH010` | Invalid token/context field bounds (`low < 0`, `high < low`, `high >= token size`) or non-positive token width. |
| `SLEIGH020` | Attachment value count inconsistent with the attached field width (the value list must have `2^width` entries; `_` counts as an entry). |
| `SLEIGH030` | A p-code local is redeclared in one block, or a label is defined twice in one body. |
| `SLEIGH031` | A `goto <label>` or `call <label>` target does not resolve in that macro/constructor body. |
| `SLEIGH040` | `build TABLE` has no constructor definition, or `crossbuild` names neither a table nor a p-code section. |
| `SLEIGH041` | A table is declared/referenced but has no constructors (an empty `with TABLE:` block), or a constructor names an undefined table. |
| `SLEIGH070` | A `space`/token `endian` attribute contradicts `define endian` (explicit token `endian=` is an allowed override). |
| `SLEIGH071` | A register/varnode group has a negative offset or size. |
| `SLEIGH072` | The same register name is declared at conflicting ranges in two groups. |

### Warnings

| Code | Meaning |
| --- | --- |
| `SLEIGH002` | A register name also appears in another group at the same range (a benign alias). |
| `SLEIGH011` | A token width is not a multiple of 8 while the architecture declares byte alignment. |
| `SLEIGH021` | An `attach values` entry is not an integer and is not the `_` wildcard. |
| `SLEIGH050` | A pattern operand does not resolve to a field, attachment, table, register/varnode, space, or bound operand. |
| `SLEIGH051` | A pattern constraint targets a name that is neither a token/context field nor a bound operand. |
| `SLEIGH052` | An aggregated warning: two or more constructors share one `table + mnemonic + operand shape` assembly key. The message reports the group size and the first constructor's location. |
| `SLEIGH060` | No `define endian` declaration. |
| `SLEIGH061` | No `define alignment` declaration. |
| `SLEIGH062` | No address space is marked `default` (or no space is declared). |

### Informational

| Code | Meaning |
| --- | --- |
| `SLEIGH090` | Number of constructors declared `unimpl` (they have no p-code semantics). |

## What is and is not checked

The validator is a structural/semantic-consistency pass over the parsed model.
It checks the items listed above: declaration uniqueness, bit ranges, attachment
list sizes, p-code labels/locals/jumps, table references, operand resolution,
endianness consistency, and a few completeness warnings.

It **does not** and cannot, at this layer:

* prove that constructors are disjoint, complete, or encodable;
* prove that a constructor encodes to the bytes another tool expects, or that
  decode/encode round-trip;
* evaluate p-code, check types, or prove p-code semantic correctness;
* expand macros or evaluate display operators;
* verify ABI, calling convention, or object-format details.

Do not treat a `valid: true` report as proof of architectural correctness. It
means no structural error from this checker was found. A successful report is
compatible with an ambiguous instruction table, an unencodable constructor, or
incorrect p-code.

## Build and run

Build the companion from the repository root:

```sh
cmake -S cornerstone/LLSynth -B build/llsynth-native
cmake --build build/llsynth-native --target llsynth_sleigh --parallel
```

or build just the companion:

```sh
cmake -S cornerstone/LLSynth/stdlib/Sleigh -B build/llsynth-sleigh
cmake --build build/llsynth-sleigh --target llsynth_sleigh --parallel
```

Run the focused tests:

```sh
LLSYNTH_SLEIGH_LIBDIR="$PWD/build/llsynth-sleigh" \
  python3 cornerstone/LLSynth/tests/stdlib/test_sleigh_validate.py
```

The tests skip native checks unless `LLSYNTH_SLEIGH_LIBDIR` or
`LLSYNTH_NATIVE_LIBDIR` is set. They generate both a Python tool and, when a C
compiler is available, a C11 tool, and require both to return identical reports.
They validate the Toy, RISC-V, 6502, and JVM bank specifications and exercise
each error/warning code with small inline sources.

Quick bank sweep from a built library (ctypes example):

```python
import ctypes, glob, json
lib = ctypes.CDLL("build/llsynth-sleigh/libllsynth_sleigh.so")
lib.llsynth_sleigh_validate_file.restype = ctypes.c_char_p
for path in glob.glob("cornerstone/LLSynth/stdlib/Sleigh/bank/*/data/languages/*.slaspec"):
    report = json.loads(lib.llsynth_sleigh_validate_file(path.encode(), b"", b""))
    assert report["counts"]["error"] == 0, path
```

## Current bank results

The 148 `.slaspec` files in the checked-in Ghidra bank all validate with zero
errors. A sweep against the built companion reports 15,529 warnings: 15,524
aggregated `SLEIGH052` assembly-shape groups and 5 `SLEIGH061` (missing
`define alignment`) in the BPF/eBPF/x86 specifications. It also reports 37
informational `SLEIGH090` entries (one per specification that contains
`unimpl` constructors). `SLEIGH052` is aggregated per assembly key, so large
architectures still report one warning per repeated spelling rather than one per
constructor. None of these are failures.

## Known gaps

* P-code check granularity is per body, not per statement, because statement
  nodes do not retain source positions.
* Section symbols and ordinary labels share one representation, so a
  `crossbuild` target is accepted if it matches either a section label or a
  table.
* The attachment width check uses the first resolvable attached field; it is
  skipped when no attached field can be resolved.
* Duplicate-display detection (`SLEIGH052`) aggregates by
  `table + mnemonic + operand shape`; it reports one warning per group and does
  not prove that the constructors are indistinguishable after constraints are
  applied.
* Multiple `define endian`/`define alignment` statements cannot be compared
  because the normalized model retains only the final value; contradictions
  detectable through a `space`/token `endian` attribute are reported.
* Include-file locations are reported against the preprocessed source, not the
  original included file.
