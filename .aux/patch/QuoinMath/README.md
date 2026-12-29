# Quoinstone mathematical typography — seven Git patches

Base: Chubek/libstone master commit
`90dbda17e099e117ba368ef161ca8d40175ac552` ("Implemented: the third regiment of Henpeck").

Apply the patches in lexical order from a clean libstone checkout:

```sh
unzip Quoinstone-Mathematical-Typography-Patches.zip -d quoin-math-patches
git am --whitespace=error quoin-math-patches/*.patch
git submodule update --init third_party/sheenbidi
cmake -S quoinstone -B /tmp/quoin-build
cmake --build /tmp/quoin-build -j4
ctest --test-dir /tmp/quoin-build --output-on-failure
/tmp/quoin-build/quoinlatex -f pdf -o math-typography.pdf quoinstone/examples/math-typography.tex
```

If optional Xtl or ICU facilities are unavailable, configure with
`-DQUOINSTONE_ENABLE_XTL=OFF -DQUOINSTONE_ENABLE_ICU=OFF`.
For a native Make build with the optional Xtl dependency disabled:
`make -C quoinstone XTL= XTL_LIBRARY= test-math`.

## Patch order

1. Typed, style-aware MathIR and versioned QuoinMath records.
2. Actual OpenType MATH integration: Millstone SFNT/typecore constants,
   HarfBuzz glyph IDs and ink extents, explicit math font, C/C++ SDK.
3. Noad classes, contextual binary reclassification and signed mu spacing.
4. Fraction/script shifts, limits, MathKern and generalized fractions.
5. Font variants, extender assemblies, radicals and mathematical accents.
6. Matrices, alignment, cases, numbered equations, tags and references.
7. Alphabet semantics, directional stretch fallback, cross-format parity,
   documentation, CLI/C ABI regressions and demonstration.

All changes are under quoinstone. No upstream files were pushed. The
existing Millstone kernels and pinned math font are reused.

The final profile covers the implemented constructs rather than claiming
full TeX82, e-TeX, amsmath, MathML or OpenType conformance. See
`quoinstone/document/docs/mathematical-typography.md` for exact
capabilities, rejected syntax, remaining limits and public API.

In particular, math in native DVI now fails explicitly instead of
substituting inaccurate Computer Modern glyphs; use PDF or PostScript.
Equation tags occupy a right-hand column of the equation's natural box,
not the physical page margin. Advanced alignment preambles, math line
breaking, variable fonts and historical TFM math family execution are
outside the implemented profile.
