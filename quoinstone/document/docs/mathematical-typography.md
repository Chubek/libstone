# Mathematical typography: integrated OpenType MATH profile

QuoinTeX and QuoinLaTeX lower their math syntax to the same checked
`quoinstone::postscript::math::Node` model used by QuoinPS. The semantic tree
is independent of font and output, while a second pass creates a positioned
box/glyph/rule representation. PDF, PostScript and web output consume the
same semantic meaning; the web outputs delegate visual formatting to MathML.

## Source language

```tex
\usepackage{amsmath}
Inline $\tfrac{a}{b}+\dfrac{a}{b}$, $x_{i}^{n+1}$ and $\mathbb{R}$.

\begin{equation}
\sum_{k=1}^{n}k=\frac{n(n+1)}2 \label{sum}
\end{equation}
See \eqref{sum}.

\begin{align}
A&=\begin{pmatrix}a&b\\c&d\end{pmatrix}\\
f(x)&=\begin{cases}x&x>0\\-x&x<0\end{cases}\notag
\end{align}
$\left(\sqrt[\alpha+1]{\frac{x}{y}}\right)^2$
$\widehat{abcdef}+\vec{xy}+\overline{x}+\underbrace{a+b}_{n}$.
```

The supported profile includes:

* Four math styles and their cramped transitions. Style declarations are
  scoped by the source group. \mathchoice retains all four branches in
  MathIR and selects the active one at layout and MathML serialization.
* Eight atom classes, explicit \mathord, \mathop, \mathbin, \mathrel,
  \mathopen, \mathclose, \mathpunct, \mathinner; contextual binary
  reclassification and thin/medium/thick mu spacing. \mkern and fixed
  \mskip accept a literal signed decimal in mu. Stretchable math glue is
  rejected, since formulas do not yet break across lines.
* Fractions (\frac, package \dfrac and \tfrac, \over and \atop),
  \choose, \brack, \brace, \binom and styled binomial variants; \genfrac
  with literal delimiters, a physical rule dimension or default, and an
  optional numeric style 0–3.
* Subscripts, superscripts and combined scripts, \limits, \nolimits,
  \displaylimits, common named and large operators, \overset, \underset,
  \stackrel, and optional math-valued radical indices. Vertical annotations
  retain binary or relation spacing for those bases; \stackrel always uses
  relation spacing.
* Delimiters, radicals, ordinary/wide accents, overlines, underlines,
  overbraces and underbraces. The selected math font supplies accent
  attachments and script kerning.
* Mathematical Latin alphabets, digits and supported Greek transformations
  for \mathrm, \mathbf, \mathit, \mathbb, \mathcal, \mathfrak,
  \mathsf, \mathtt, \boldsymbol; use the mathematical Unicode characters
  where they exist, with normal/italic semantics for simple letters.
* LaTeX matrix, pmatrix, bmatrix, Bmatrix, vmatrix, Vmatrix, cases,
  array (literal l/c/r columns), aligned, split, gathered, align, align*,
  gather, gather*, equation and equation*. Cells contain nested math
  expressions, including nested grids. Short rows are padded; rows with
  too many columns are rejected. There are limits of 64 columns and 256
   rows. A display or row may have \tag, \label, and \notag/\nonumber;
   tagged displays and rows support forward and backward \eqref. Plain
   displays such as `\[...\]` can be labeled with an explicit tag. Numbering
   is document-global by default. In QuoinLaTeX, declare
   `\numberwithin{equation}{section}` once at document level, before the first
   automatic number, to prefix equation numbers with the section number and
   restart the counter at each section. `subsection` and `subsubsection`
   also work. Manual tags and suppressed rows do not consume an automatic
   number. Equation labels require a numbered or explicitly tagged display.

## Font selection and geometry

Use `--math-font PATH` (or `Options::math_font` in the C++ SDK,
`quointex_v1_options_set_math_font` in the additive ABI-1 C SDK). The
default is the bundled Noto Sans Math face. An explicitly chosen missing,
malformed or unsupported MATH font fails rather than reverting silently.

The existing Millstone SFNT/typecore readers validate the selected face and
extract MathConstants and unitsPerEm from its bytes. The exact same
HarfBuzz face supplies glyph IDs, ink bounds, advances, mathematical
italic correction, accent attachment, height-dependent MathKern, stretchy
variants and glyph-part assemblies. The math face must be a standalone
TrueType font with a static OpenType MATH 1.0 constants table. Device or
variation adjustments in the constants reader remain explicitly unsupported.
Font changes for the surrounding prose do not replace the math face. Text
inside formulas can use the normal Unicode shaping/fallback pipeline if the
math font lacks its characters.

The shared box builder converts MATH values to em units, uses the four
style transitions for fraction and script sizes, calculates script shifts
and gaps, uses both MathKern correction heights for single glyphs, and
places limits with the upper/lower limit constants. When a math font provides
OpenType `ssty` alternates, ordinary math atoms in script and scriptscript
styles use the corresponding outlines at the font's prescribed script sizes.
Compound boxes use
zero corner kern when no unambiguous single glyph exists. For fences and
radicals, the renderer first selects a suitable font variant, then uses a
bounded symmetric extender assembly with validated connector overlap. For
horizontal accents it uses their horizontal constructions. If a
construction is absent or cannot reach the requested size, the largest
available outline is stretched *only* along the missing axis, with a
bounded transform. This is a declared fallback, not an OpenType assembly.
It preserves the unrelated dimension and avoids giant, heavy wide accents.

The PDF text matrix and PostScript glyph transforms both carry the same
axis-specific scale. Normal/assembled glyphs use their original point size.
Native DisplayIR keeps math glyphs, rules, and logical formula text together.

The standalone `Quoinstone::PSMath` target remains independent of HarfBuzz
and Millstone. Its general `typeset(Formula, size, Measure, FontServices)`
API accepts host math font constants and optional glyph, text, stretch and
kern callbacks. If no font service is supplied, the measurement-only
compatibility API uses an approximate default metric profile. The historic
`quotex::math_font::typeset` helper delegates to the same shared box builder.

Implementation reference: [OpenType MATH specification, including MathConstants,
MathKern and MathVariants](https://learn.microsoft.com/en-us/typography/opentype/spec/math).

## Semantic interchange and output

QuoinMath/1 and QuoinMath/2 records retain their original node values.
Formulas with vertical annotations use `%%QuoinMath: 3`; other formulas
keep their existing version. The decoder validates the declared version,
arity, payload, UTF-8, numeric bounds, recursion and byte budgets. Older
record versions cannot contain newer node types. The complete semantic tree
(including unselected mathchoice branches) is retained.

Both `quoinps --mathml file.ps` and the separate `quoin-ps --mathml`
driver read the records without executing the PostScript. HTML, XHTML
and EPUB embed the direct MathML, preserving document equation anchors.
The generated MathML uses style declarations, explicit spacing, script
or limit annotations, stretchy operators and tables. Tagged PDF records
logical text; this does not establish semantic accessibility or PDF/UA.

The DVI adapter supports ordinary ASCII text but cannot preserve OpenType
math glyph IDs, assemblies and transforms. It now rejects math explicitly
instead of producing a misleading Computer Modern approximation. Use PDF
or PostScript for paginated math.

## Boundaries

This is an integrated mathematical typography profile, not full TeX82 or
amsmath conformance. Remaining limits include traditional TFM math family
and \mathcode machinery, \mathversion, arbitrary active math characters,
full macro/package compatibility, math line breaking, stretchable math
glue, tabskip/alignment preambles and arbitrary array rules, row-spacing
options, \multline and other advanced amsmath layouts, physical right-margin
tag placement (tags occupy a right column in the equation's natural box), complete variable/CFF/TTC
font support, per-character font fallback for mathematical symbols, and
full browser MathML / PDF-UA conformance. Unsupported source is rejected
instead of silently reporting complete compatibility.

The tests exercise the normal compiler and the independent PSMath APIs,
compare parsed constants against HarfBuzz, inspect native extender glyph
IDs and sizes, verify equation references, compare direct MathML against
PostScript-record extraction, parse EPUB/XHTML, and use Poppler and
Ghostscript where installed. See `examples/math-typography.tex`.
