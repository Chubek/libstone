# OpenType MATH adapter

The former isolated MATH bridge is now part of the actual document layout.
`read_font` parses MathConstants and units-per-em via Millstone SFNT/typecore.
`parameters` converts those design units to the shared box builder.
`quotex::math_font::typeset` delegates to that builder and retains the
measurement-only API. For exact glyph IDs, MathKern, variants and assemblies,
the native document provider passes HarfBuzz callbacks to
`postscript::math::typeset(Formula, size, Measure, FontServices)`.

See [the integrated typography profile](../document/docs/mathematical-typography.md)
for configuration, supported constructs, fallback policy, and remaining limits.
The CMake tests `quoinstone.math_font`, `quoinstone.math_typeset` and
`quoinstone.math_typography` exercise synthetic constants and the bundled
Noto Sans Math face; `quoinstone.math_publishing` checks the real CLI.
