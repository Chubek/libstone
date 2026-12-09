# qsynth

qsynth implements a small language synthesizer and compiler generator in s7
Scheme. A language definition supplies primitive aliases and nonrecursive,
eager derived forms. The generated compiler resolves a source program into
lexical slots and specializes it for known 16-bit word inputs. It can emit a
stack-machine program, a C99 function, or assembly for one of the instruction
catalogs in [`../instr`](../instr).

The language is deliberately small: values are unsigned 16-bit words, forms
are expanded before execution, and there are no closures, recursion, or
side-effecting primitives. The standard library in `stdlib/` builds useful
arithmetic, bit, fixed-point, encoding, and application forms on that base.

## Build

From the armory root, use C and C++20 compilers, Make, and an s7 source checkout
containing `s7.c` and `s7.h`. The build defaults to `S7/`; if it is absent, the
version used for this appendix can be obtained with:

```sh
git clone https://github.com/Conservatory/S7 S7
```

For another checkout, use `make -C qsynth S7=/path/to/s7`. The build was tested
with Conservatory s7 at `84c9c62`. No s7 headers or binaries are needed when
compiling the C or assembly emitted by qsynth.

```sh
make -C qsynth
q() { build/qsynth/s7-run qsynth/cli.scm "$@"; }
ex=qsynth/examples
out=build/qsynth

q generate "$ex/pricing.lang" > "$out/pricing-compiler.scm"
q run "$out/pricing-compiler.scm" "$ex/pricing.qs" \
  "$ex/static.scm" "$ex/inputs.scm"
# 173

q c "$out/pricing-compiler.scm" "$ex/pricing.qs" "$ex/static.scm" \
  > "$out/pricing.c"
cc -std=c99 -c "$out/pricing.c" -o "$out/pricing.o"

q asm amd64 "$out/pricing-compiler.scm" "$ex/pricing.qs" \
  "$ex/static.scm" > "$out/pricing.s"
cc -std=c99 -c "$out/pricing.s" -o "$out/pricing-asm.o"
```

`residual` and `bytecode` inspect the residual IR and stack-machine
instructions. Either output starts with the dynamic parameter map and slot
count. `run` takes a list of words in dynamic parameter order. The static
bindings file holds pairs of the form `(parameter word)`; use `-` for no
bindings. The generated C and assembly export `unsigned long qs_run(...)`;
link them with a caller whose argument list matches the source parameter order
after removing the static parameters. Each argument must be in `0..65535`.
The `run` command rejects other values; generated C and assembly assume them.

```sh
make -C qsynth check
```

## Commands

```text
s7-run qsynth/cli.scm generate LANGUAGE
s7-run qsynth/cli.scm {residual|bytecode|c} COMPILER PROGRAM [STATIC]
s7-run qsynth/cli.scm asm TARGET COMPILER PROGRAM [STATIC]
s7-run qsynth/cli.scm run COMPILER PROGRAM STATIC INPUTS
s7-run qsynth/cli.scm rewrite PROGRAM RULES
s7-run qsynth/cli.scm targets
```

`TARGET` is `amd64`, `arm64`, or `rv64`. `generate` expands `(use ...)` library
clauses before writing a self-contained compiler module; the generated module
does not read the standard library at run time.

## Compile-time S-expressions and meta operations

The s7 runner links `Armory.hpp` and provides host-side compile-time services
in `stdlib/sexp.scm` and `stdlib/meta.scm`. The CLI loads both. They are Scheme
procedures, **not** `(use ...)` word libraries: qsynth programs themselves
have only 16-bit word values and cannot hold strings or ASTs. Scripts using the
runner can load `qsynth.scm`, `stdlib/sexp.scm` and `stdlib/meta.scm` directly.
The interfaces take and return strings in Armory's S-expression syntax, not
arbitrary Scheme reader syntax. `sexp-parse` parses exactly one expression;
`meta-node` builds one from a head and child expression strings, and
`sexp-match` / `meta-match` return `#f` or a list of variable bindings as text.
Unquoted atoms beginning with `?` are pattern variables. Repeated variables
must match equal expressions.

`meta-rewrite` applies the first matching rule at each node in one bottom-up
pass. Rules are concatenated expressions such as `(= (add ?x 0) ?x)`; they
are directed, and a RHS variable must occur on the left. `meta-saturate`
uses Armory's bounded e-graph and returns `(STOP EXTRACTED)` as text. Stop is
`saturated`, `iteration-limit`, `node-limit`, or `match-limit`; the extracted
term is a minimum-node representative of the graph actually built. Equality
rules are applied left to right, merging each instantiated RHS with the LHS;
add a reverse rule if reverse matching is needed. The default limits are 30
iterations, 100000 nodes, and 100000 matches.

`meta-rewrite-program` rewrites a qsynth program's expression while preserving
its parameter list. It checks conversion through the two readers and rejects
expressions that do not round-trip. The CLI exposes this operation:

```sh
printf '%s\n' '(= (add ?x 0) ?x)' > build/qsynth/rules.sexpr
q rewrite qsynth/examples/fade.qs build/qsynth/rules.sexpr > build/qsynth/fade-rewritten.qs
```

Rules are trusted: neither interface proves equivalence, respects lexical
binding automatically, nor avoids variable capture. Use only rules valid for
the target language, its word arithmetic and evaluation semantics. The
rewritten program is still checked during normal resolution. Rewriting is
opt-in and is not automatically applied to generated compilers.

`meta-select` accepts six strings: target, value class (`w`, `l`, `s`, `d`),
root expression, a list of input expressions, a list of instruction tiles,
and optionally a string of e-graph rewrite rules. A tile has the form
`(pattern operation (variable ...) positive-cost)`. It saturates first, then
uses Armory's catalog selector to cover the graph with homogeneous register
operations. The result is text `(STOP COST ROOT (INPUT-ID ...) ((RESULT OPERATION (SOURCE ...)) ...))`.
Input IDs are in the order supplied; all numeric IDs identify e-classes, not
register assignments. This is a selection plan, not emitted assembly:
it does not allocate registers or replace qsynth's existing assembly backend.
The selector requires representable, positive-cost tiles, and its cost model
sums tree-cover costs even where emitted dependencies are shared. WebAssembly
has no register tiles and is not a target for this selector.

## Word semantics

The stack VM, C backend, assembly backend, and constant folder share one total
word algebra:

| Primitive | Result |
| --- | --- |
| `+`, `-`, `*` | Low 16 bits of the mathematical result |
| `/`, `%` | Unsigned quotient and remainder; a zero divisor yields `0` |
| `&`, `\|`, `^` | Bitwise operations on 16-bit words |
| `<<`, `>>` | Logical shifts; a count of 16 or more yields `0` |
| `=`, `<` | `1` or `0`; `<` is unsigned |

`if` treats any nonzero word as true. `let` bindings are eager, and a later
binding in the same `let` does not see an earlier one. A language rule is
nonrecursive: its template may use primitives and forms declared before it.
Compile-time specialization folds primitives whose operands become known; it
does not fold `if` unless the test becomes a literal word.

## Standard library

Library files are data, not Scheme code:

```scheme
(library arith
  (requires base)
  (export min3 max3 median3)
  (form (min3 a b c) (min (min a b) c))
  ...)
```

A language imports libraries with `(use NAME ...)`. Dependencies are loaded in
order and each library contributes its rules once:

```scheme
(language
  (use base arith)   ; import
  (form (discounted price)
    (clamp (sub price 5) 0 65535)))
```

Library lookup uses `QSQ_STDLIB` when set, then `qsynth/stdlib`, `stdlib`,
`../stdlib`, and `armory/qsynth/stdlib` relative to the working directory.
`examples/fade.lang` imports `base`, `bits`, and `interp` and compiles
`examples/fade.qs`; its input `(8)` produces `127`.

The catalogue currently contains 20 libraries:

| Library | API | Notes |
| --- | --- | --- |
| `base` | `add sub div mul rem bit-and bit-or bit-xor shl shr eq lt inc dec neg double square zero? nonzero? bool not add3 sub3 <= > >= != min max absdiff clamp between? select saturating-add saturating-sub saturating-mul avg-floor avg-ceil` | Primitive aliases and the common derived forms. |
| `arith` | `min3 max3 median3 sum4 distance clamp255 saturating-add3 mean3 weighted2` | Additional small-integer arithmetic. `weighted2` divides by `wa+wb`; a zero total yields `0`. |
| `compare` | `compare is-even? is-odd? outside? range? either-zero? both-zero? not-between?` | `compare` returns `0` for equal, `1` for less, `2` for greater. |
| `logic` | `and2 or2 xor2 nand2 nor2 implies iff choose2` | Boolean forms return `0` or `1`; operands are eager. |
| `bits` | `bit-not mask bit set-bit clear-bit toggle-bit low-byte high-byte pack-bytes swap-bytes low-nibble high-nibble pack-nibbles popcount parity reverse-bits gray ungray` | Bit positions are `0..15`; out-of-range shifts yield zero. |
| `fixed` | `q8-from-int q8-to-int q8-frac q8-add q8-sub q8-neg q8-mul q8-scale q8-div-int q8-absdiff q8-average` | Signed-agnostic Q8.8 words. `q8-mul` reconstructs the product from byte halves so the intermediate does not lose the high word. |
| `hash` | `mix16 mix16b lcg lcg-nr xorshift16 fnv1a16 djb2-step hash2` | 16-bit mixing and stepping functions. `fnv1a16` is the 16-bit reduction of the FNV-1a step, not a claim about the full 32-bit hash. |
| `checksum` | `ones-complement-add ones-complement-check xor-checksum fletcher-s1 fletcher-s2 fletcher-pack add-checksum` | Fletcher steps reduce modulo 255; the pack form stores `s2` in the high byte. |
| `random` | `random-step random-byte random-bit random-range random-zero` | Deterministic LCG steps. `random-range` returns `0` when the bound is zero. |
| `pack` | `pack-word word-low word-high word-swap nibble-swap bcd-encode bcd-decode four-pack` | Byte, nibble, and two-digit BCD packing. `bcd-encode` is intended for `0..99`. |
| `geometry` | `square-distance manhattan rect-area rect-perimeter inside-rect? chebyshev` | Nonnegative dimensions; rectangles are anchored at the origin and use half-open edges. |
| `color` | `rgb565 red565 green565 blue565 invert565 luma565 mix8` | RGB565 channel packing, a 77/150/29 luma approximation, and byte interpolation with `t` in `0..16`. |
| `poly` | `poly2 poly3 poly4 quadratic-eval cubic-eval` | Horner evaluation with word arithmetic. Coefficients and results wrap modulo 65536. |
| `control` | `cond2 cond3 choose-zero guard-zero first-nonzero if-zero if-nonzero` | Eager selection forms. |
| `stats` | `sum-of2 sum-of3 sum-of4 mean2 mean3 spread2 midpoint2 stat-min3 stat-max3` | Small-sample sums and means. `mean3` is two successive floor averages, not exact rounding division by three. |
| `interp` | `lerp8 lerp16 bilinear8 smoothstep8 ease-in8 ease-out8` | Byte interpolation with `t` in `0..16`. `lerp16` interpolates each byte independently; it is not a full 16-bit linear interpolation. |
| `vector` | `dot2 dot3 cross2 norm2-squared scale2x scale2y vec2-equal?` | Two- and three-component integer vector helpers. |
| `encoding` | `gray-code from-gray count-ones one-hot? bcd-encode8 bcd-decode8 even-parity? odd-parity?` | Gray coding, popcount, one-hot test, and BCD convenience names. |
| `units` | `percent8 celsius-to-fahrenheit fahrenheit-to-celsius scale8 meters-to-centimeters seconds-to-centiseconds` | Small scalar conversions. `percent8` and `scale8` assume products fit a word; `fahrenheit-to-celsius` assumes `fahrenheit >= 32`. |
| `misc` | `identity not3 all-nonzero any-nonzero equal3 mux4 parity3 clamp-word` | Small combinators and a four-way selector. |

Libraries are not namespaces. Importing two libraries with the same rule name
is an error unless the shared rule comes from the same dependency and is
emitted once. Use `(use ...)` for dependencies rather than redefining a
primitive alias. The library forms use 16-bit products, so callers must keep
intermediate magnitudes in range or choose a form documented to split them.

## Assembly backend and `armory/instr`

`asm.scm` reads the selected `.isa` file from `../instr` (override with
`QS_INSTR_DIR`) and selects the first integer operation template for each
needed operation. The catalogs are trusted input: qsynth checks template
fields and operand roles, not instruction legality against a processor manual.
The generated function uses a fixed stack frame, one slot per language slot and
one slot per IR node, and masks every result to 16 bits. There is no register
allocator, instruction scheduling, or tail-call support.

The calling convention is the ordinary platform convention for the selected
target:

| Target | Argument registers | Return | Limits |
| --- | --- | --- | --- |
| `amd64` | `RDI RSI RDX RCX R8 R9` | `RAX` | At most 6 parameters |
| `arm64` | `X0..X7` | `X0` | At most 8 parameters |
| `rv64` | `A0..A7` | `A0` | At most 8 parameters |

The backend emits a single `qs_run` symbol. Parameters beyond the register
list are rejected. Generated code is suitable for inspecting a real target's
instruction forms; it is not a substitute for a production backend. The
offline checks execute the amd64 result and cross-assemble the arm64 and rv64
results with `llvm-mc` when it is installed. Cross-assembly checks syntax,
register names, and frame offsets; it does not establish execution on those
targets.

## Files

| File | Purpose |
| --- | --- |
| `qsynth.scm` | Language rules, slot resolution, constant specialization |
| `backends.scm` | Stack-machine bytecode and C emission |
| `instr.scm` | Parser and selector for the `armory/instr` operation catalogs |
| `asm.scm` | amd64, arm64, and rv64 assembly emission |
| `libraries.scm` | `(use ...)` resolution and dependency ordering |
| `stdlib/*.lang` | The 20 word-language standard-library modules |
| `stdlib/sexp.scm`, `stdlib/meta.scm` | Host-side parsing, AST, rewriting and selection interfaces |
| `native.cpp` | s7 bindings to Armory S-expressions, e-graphs and instruction selection |
| `cli.scm` | Command-line entry point |
| `checks.scm`, `check.sh` | VM, library, C, and assembly checks |
