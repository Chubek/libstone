# qsynth standard library

Each `.lang` file is a `(library NAME (requires ...) (export ...) rules...)`
datum. Import modules with `(use NAME ...)` in a language definition. The
resolver in `../libraries.scm` loads dependencies in order and emits each
library's rules once.

All values are unsigned 16-bit words. Products and sums wrap modulo 65536
unless a form is documented to split an intermediate. Division and remainder
by zero yield zero, and shift counts of 16 or more yield zero.

| Module | Depends on | Highlights |
| --- | --- | --- |
| `base` | — | Primitive aliases, `inc`, `dec`, comparisons, `min`, `max`, `clamp`, saturating arithmetic, averages |
| `arith` | `base` | Three-way min/max/median, sums, distance, weighted average |
| `compare` | `base` | Three-way compare, parity tests, range tests |
| `logic` | `base` | Boolean and/or/xor, implication, equivalence, mux |
| `bits` | `base` | Bit fields, packing, popcount, parity, bit reversal, Gray code |
| `fixed` | `base` | Q8.8 conversion, addition, subtraction, split-product multiplication |
| `hash` | `base` | Integer mixing, LCG, xorshift, FNV-1a step, djb2 step |
| `checksum` | `base`, `bits` | Ones-complement, XOR, and Fletcher-16-style steps |
| `random` | `base`, `bits`, `hash` | Deterministic LCG draws |
| `pack` | `base`, `bits` | Bytes, nibbles, BCD, four-nibble packing |
| `geometry` | `base` | Manhattan/Chebyshev distance, rectangle area and containment |
| `color` | `base`, `bits` | RGB565 packing and extraction, luma approximation, byte mix |
| `poly` | `base` | Horner evaluation of degree 2–4 polynomials |
| `control` | `base` | Two- and three-condition selection, zero guards |
| `stats` | `base` | Small sums, means, spreads, min/max |
| `interp` | `base`, `bits` | Byte lerp, bilinear byte lerp, easing curves |
| `vector` | `base` | Dot products, 2D cross product, squared norm |
| `encoding` | `base`, `bits`, `pack` | Gray code, popcount, one-hot, BCD, parity |
| `units` | `base` | Small scalar conversions |
| `misc` | `base`, `logic` | Identity, three-way combinators, four-way mux |

Example:

```scheme
(language
  (use base bits interp)
  (form (fade level)
    (lerp8 0 255 (clamp level 0 16))))
```

The exported names are ordinary rules. Importing two modules that define the
same name is an error; shared dependencies are deduplicated by library name,
not by rule name.
