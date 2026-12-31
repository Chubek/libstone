# Quoinstone

[PressAlgebra](press-algebra/README.md) is the independent Henpeck-backed Press Calculus library: typed document composition, exact geometry/elasticity, layout optimization, and proof replay.

Quoinstone is a programmable document compiler for the libstone ecosystem.
QuoinTeX and QuoinLaTeX use Quoinstone's native token machine, semantic
document pipeline, and renderers for paged, web, and AST output.
The historical DomTeX, DomLaTeX,
DomScript, PostScript interpreter and SDK remain in the tree.

## Build and run

On Linux the build needs C and C++20 compilers, GNU make, and CMake for the
embedded Extens1bl extension-language library. The PDF, DVI, and PostScript paths do not need a system
TeX distribution, a vendored TeX engine, or a conversion executable.

The semantic PDF and PostScript renderer likewise uses bundled HarfBuzz,
SheenBidi, utf8proc, and TrueType fonts. You can supply other fonts for
additional scripts or styling. Python 3 is used by the format tests;
Poppler and Ghostscript are optional independent validators.

```sh
make -C quoinstone -j4
make -C quoinstone test
quoinstone/build/quoinlatex -f pdf -o handbook.pdf quoinstone/examples/document-demo.tex
quoinstone/build/quoinlatex -f epub quoinstone/examples/document-demo.tex
quoinstone/build/quoinlatex -f html quoinstone/examples/document-demo.tex
```

`quointex` selects the native Plain profile. `quoinlatex` installs Quoinstone's
semantic LaTeX profile through the public engine SDK. The aliases `domtex`
and `domlatex` follow their corresponding modern frontend.

```sh
quoinstone/build/quointex example.tex
quoinstone/build/quointex -f dvi example.tex
quoinstone/build/quointex -f ps example.tex
```

Both frontends support `\input{file}` and `\input file`, looking in the
including file's directory, the document directory, `TEXINPUTS`, and the
data directory selected by `--texlib DIR` or `QUOINTEX_TEXLIB`. The native
compiler implements a subset of TeX; it does not boot Plain TeX or accept
arbitrary e-TeX/pdfTeX primitives and packages.

The PostScript component converts existing DVI directly to vector PDF:

```sh
quoinstone/build/quoinps --dvi-pdf example.dvi > example.pdf
```

The DVI driver handles standard TeX DVI (ID 2), with Type 1 font outlines,
TFM advances, rules and `papersize` specials. Text in converted PDFs is
outlined. Native DVI output uses Computer Modern and supports printable
ASCII prose and rules. Mathematical text requires PDF or PostScript because
the DVI adapter cannot preserve native OpenType math glyph IDs and variants. Native PDF contains searchable text.

Quoinstone layout controls such as `--font`, `--page-width`, `--language`
and `--verify-smt` apply directly. `--semantic` remains a compatibility option.

The optional CMake build provides an installable `Quoinstone::TeX` (also `Quoinstone::Document`),
`Quoinstone::LaTeX` and `Quoinstone::PSMath` targets. Use `-DQUOINSTONE_BUILD_LEGACY=ON` for the original engine
(with its external dependencies); `-DQUOINSTONE_BUILD_POSTSCRIPT=ON`
builds the separate CCAMR PostScript interpreter. Neither is required
to emit PDF or PostScript with the modern engine.

```sh
cmake -S quoinstone -B quoinstone/build-cmake
cmake --build quoinstone/build-cmake
ctest --test-dir quoinstone/build-cmake --output-on-failure
cmake --install quoinstone/build-cmake --prefix "$HOME/.local"
```

## Architecture

| Layer | Responsibility |
|---|---|
| Token machine | UTF-8 validation, category codes, scoped definitions, arguments, expansion, conditionals and count registers |
| Firestone LibMeta | Staged structural macro expansion, parametric syntax templates, AST extensions, PPX transforms, rewrite normalization, document classes and layout protocols |
| Firestone LibFront | Semantic document tree, executable AST contracts and serialized DocIR |
| Firestone LibIR | Document/package dependency graph |
| Typography and Millstone kernels | SheenBidi visual ordering, utf8proc grapheme boundaries, HarfBuzz shaping and semantic glyph outlines, Type 1 outlines for DVI, SFNT metrics, PDF assembly and ZIP packaging |
| Layout | Glyph-level display IR, bounded optimal line breaking, per-style runs, pages, optional fitness-aware SMT cost verification |
| QuoinPS Math | Validated mathematical tree, box layout, MathML serialization and versioned PostScript semantic records |
| Renderers | PDF, PostScript, HTML, XHTML, EPUB 3, Markdown, plain text, DocIR, MathML |

A source document flows through expansion and structural parsing before
LibMeta transformations and contract checking. Label/reference resolution and
paragraph construction happen before any backend. The paged renderers share
the same glyph positions, whereas the web/EPUB renderers preserve semantic
markup. Rendering does not silently substitute question marks for missing
font glyphs. PDF uses embedded TrueType fonts, CID mappings and Unicode text
maps. EPUB uses a stored, first-entry mimetype, OPF, navigation and XHTML.

## Supported document language

This section describes the native language shared by both frontends.

### Inline vector drawings

`\qdraw{width}{height}{depth}{operations}` reserves an unbreakable inline
box. The origin is at the left edge on the text baseline. Positive
coordinates point right and up; the box extends `height` above the baseline
and `depth` below it. The extents are TeX dimensions; drawing coordinates,
stroke widths, and font sizes are numbers in `bp` (1/72 inch).

```tex
Before \qdraw{32bp}{14bp}{3bp}{
  rect 0 -3 32 17; fill 0.1 0.25 0.55;
  text 4 2 9 1 1 1 {Label};
} after.
```

Separate operations with semicolons. Build paths with `move x y`,
`line x y`, `cubic x1 y1 x2 y2 x y`, `close`, and `rect x y w h`.
Consume the current path with `fill r g b`, `eofill r g b` (even-odd),
`stroke width r g b`, `clip`, or `eoclip`. RGB components range from 0 to 1.
To fill and stroke the same path, use
`fillstroke fill-r fill-g fill-b width stroke-r stroke-g stroke-b`
(`eofillstroke` for an even-odd fill).
Append `miter limit` to a stroke operation to change its miter limit.
Use `save` and `restore` to scope changes, and `transform a b c d e f`
to append an affine transform. `text x y size r g b {label}` uses the
document font and positions the label by its baseline. The drawing is always
clipped to its declared extents.

PDF, PostScript, HTML, XHTML, and EPUB render drawings. DVI reports them as
unsupported, and plain-text formats do not display them. The C++ drawing model
is in `quoinstone/graphics.hpp`. For a package generating drawing commands, see
[`examples/scripted-packages`](examples/scripted-packages/).

Use `\includesvg{figures/diagram.svg}` to place an SVG at its intrinsic size
with its bottom edge on the text baseline. SVG files use the document resource
policy and are resolved relative to the source file first, then the main
document. The NanoSVG importer converts supported geometry to native drawing
paths. It supports solid fills and basic solid strokes; advanced SVG features
such as gradients, text, and embedded images are outside this profile. C++
clients can import SVG bytes with `quoinstone::graphics::import_svg` from
`quoinstone/svg.hpp`.

### Functions and lexical closures

QuoinTeX and QuoinLaTeX also provide first-class function values, separate
from ordinary TeX macros. They are enabled without trusted scripting:

```tex
\qdef{makeGreeting}{\qfn{prefix}{\qfn{name}{
  \qconcat{\qvar{prefix}}{\qvar{name}}
}}}
\qdef{hello}{\qcall{\qvar{makeGreeting}}{\qtext{Hello, }}}
\qeval{\qcall{\qvar{hello}}{\qtext{world!}}}
```

`\qdef{name}{expression}` binds a value for the current document;
`\qeval{expression}` emits a text value as TeX source, while
`\qexec{expression}` evaluates without emitting the result. Function values can
be bound, passed as arguments, and returned by functions, but cannot be emitted
as text. `\qfn{parameter}{body}` creates a unary function that captures
its surrounding local bindings; `\qcall{function}{argument}` evaluates and
calls it. For multiple arguments, return another function, as above.

Expressions are:

| Expression | Meaning |
|---|---|
| `\qtext{literal}` | Literal text or TeX source, without expansion |
| `\qvar{name}` | Local binding, or document-level `\qdef` binding |
| `\qlet{name}{value}{body}` | Evaluate `body` with a lexical binding |
| `\qfn{name}{body}`, `\qcall{function}{argument}` | Closure creation and application |
| `\qconcat{left}{right}` | Concatenate text values |
| `\qadd{left}{right}`, `\qmul{left}{right}` | Checked signed 64-bit integer arithmetic |
| `\qifzero{integer}{yes}{no}` | Evaluate only the selected branch |

Arguments are evaluated before a call. Locals are captured lexically;
document-level names are looked up when used, allowing recursive functions.
Function bindings belong to the document, not TeX groups. `\qeval` emits
literal strings verbatim; `\qtext` emits TeX source for further expansion.
Function expressions can be written in the main document or in `\input`
files. They are read before TeX expansion, so they cannot interpolate TeX
macro parameters or be expanded by `\edef` or a register scan.

### Strings

`(mystr)` is a string in a function expression; `()` is empty. Escape a
closing parenthesis with `\)` and a backslash with `\\`. `\concat` returns a
string, `\len` returns the number of Unicode code points, and `\size` returns
the number of UTF-8 bytes. Combining marks count as separate code points.

```tex
\qdef{greeting}{\concat{(Hello, )}{(世界)}}
\qeval{\qvar{greeting}}
\qeval{\len{\qvar{greeting}}}
\qeval{\size{\qvar{greeting}}}
\concat(hello)( world)
\len(é🙂), \size(é🙂) % 2, 6
```

### Native format files

```sh
quointex -f fmt -o library.fmt library.tex
quoinlatex --tex-format library -f text chapter.tex
```

Both frontends can write and load the same native `.fmt` files. A dump saves
macro definitions, category codes, count registers, and function bindings
including captured values, shared records, and variant payloads. End the
initializer with `\dump` or let it run to the end of the input. Loading
restores values without replaying the initializer. Select a format by path,
or by name in the current directory or `TEXFORMATS`, with `--tex-format`
or `QUOINTEX_FORMAT`. TeX-distribution `.fmt` files are incompatible.

### Prototype records and variants

The same expression language supports prototype-based records and tagged
variants. Records are mutable shared identities; field lookup delegates to
their prototype, while assignment creates or updates an own field.

```tex
\qdef{base}{\qrecord{
  {name}{\qtext{Ada}}
  {greet}{\qfn{self}{\qfn{suffix}{
    \qconcat{\qget{\qvar{self}}{name}}{\qvar{suffix}}
  }}}
}}
\qdef{person}{\qprototype{\qrecord{}}{\qvar{base}}}
\qexec{\qset{\qvar{person}}{name}{\qtext{Grace}}}
\qeval{\qsend{\qvar{person}}{greet}{\qtext{!}}}
\qeval{\qreceive{\qvar{person}}{self}{{name}{n}}{\qvar{n}}}

\qdef{result}{\qvariant{Some}{{\qtext{ready}}}}
\qeval{\qcase{\qvar{result}}{
  {None}{}{\qtext{empty}}
  {Some}{{value}}{\qvar{value}}
}}
```

`\qrecord{{field}{expression}...}` creates a record;
`\qget{record}{field}` follows its prototype chain, and `\qown` accesses
only an own slot. `\qset{record}{field}{value}` mutates and returns the
record. `\qprototype{record}{prototype}` sets its prototype, rejecting
cycles; `\qclearprototype{record}` removes it. Aliases observe changes.
`\qreceive{record}{receiver}{{field}{local}...}{body}` binds the original
receiver and selected fields lexically. `\qsend{record}{field}{argument}`
invokes a field holding a curried function with the original receiver as
its first argument, including when the field is inherited.

`\qvariant{Tag}{{payload}...}` makes a first-class tagged value; payload
entries are expressions and can include records or functions.
`\qcase{variant}{{Tag}{{binding}...}{body}...}` evaluates the matching
branch with its payload bindings. Missing fields, unmatched variants and
payload-arity mismatches are errors. These values can be saved in native
format files.

- `\def`, `\gdef`, `\edef`, `\xdef`, `\newcommand`, `\renewcommand`,
  `\providecommand`, `\let` (user macro snapshots and structural aliases),
  `\catcode`, `\count`, `\advance`, `\the`, `\iftrue`, `\iffalse`,
  `\ifdefined`, `\ifnum`, `\else`, `\fi`, `\csname`, `\noexpand`,
  `\expandafter` and explicit grouping. Integer scans accept chained signs,
  decimal, octal (`'`), uppercase hexadecimal (`"`), and backtick character
  constants.
- Article, book and report class profiles with 10/11/12 pt and A4/letter
  options; title, author, headings, lists, quotations, links, basic formatting,
  paragraphs, references, contents and explicit page breaks.
- Integrated OpenType MATH typography: four math styles, eight atom classes,
  signed mu kerns, font-driven fractions/scripts/limits, stretch variants and
  extender assemblies, accents, matrices, cases, aligned/numbered equations,
  mathematical alphabets, and semantic MathML. Select a standalone TrueType
  MATH face with `--math-font PATH` (default Noto Sans Math). See
  [mathematical typography](document/docs/mathematical-typography.md) for the
  supported profile and explicit limits.
- The built-in names amsmath, amssymb and hyperref are compatibility profiles
  for the corresponding **supported subset**, not the original packages.
  The hyperref profile provides `\nameref` and `\autoref`; the latter prefixes
  heading and equation references with their type.
  Additional packages can be registered using the C++ SDK. Package options
  outside the supported language are rejected.

## Embedding and extension SDK

`include/quoinstone/tex.hpp` is the engine SDK entry point.
`include/quoinstone/latex.hpp` is the LaTeX format SDK, implemented in
`latex/format.cpp` exclusively through public engine methods.
`include/quoinstone/document.hpp` provides the underlying document types.
`postscript/include/postscript/math.hpp` is the independent QuoinPS math SDK.

`tex::make_engine()` and the C ABI use the native token machine and renderers.
Paged jobs return rendered bytes and a page count. The compiled document
also exposes its semantic tree; `parse()` can produce the tree directly.

```cpp
#include <quoinstone/latex.hpp>
#include <iostream>

int main() {
    using namespace quoinstone::document;
    namespace meta = firestone::meta;
    auto compiler = quoinstone::latex::make_engine();
    compiler.define_extension("remark", 1,
        [](const Syntax& invocation, meta::ExpansionContext&)
            -> std::optional<Syntax> {
            return Syntax::form("em", invocation.children);
        });
    Options options;
    options.format = Format::html;
    auto result = compiler.compile(R"(A \remark{programmable} document.)", options);
    if (!result) { std::cerr << result.error << '\n'; return 1; }
    std::cout << result.bytes;
}
```

Other hooks include `define_node` for semantic commands,
`register_environment` for format-level environments, `set_default_class`,
`enable_format_declarations`, `define` for structural macros, `ppx()` and `rewriter()`
for whole-tree transforms, `register_package` for per-document package setup,
`register_class` for MetaClass-based geometry, and `contract()` for extending
the semantic contract. `layout()` and `render()` are exposed separately.

## Embedded CCAMR, Xtl and Lazuli through Extens1bl

`--trusted-scripts` enables all compiled Extens1bl backends on either frontend.
Use `--trusted-ccamr`, `--trusted-txl` or `--trusted-lazuli` to enable just one.
All three share the same typed host registry in `tourchstone/extens1bl`.

```tex
\count30=40
\lua{tex.set_count(30, tex.get_count(30) + 2)}
\begin{txl}
  tex::emit "The answer is [tex::get_count 30]."
\end{txl}
```

CCAMR and Xtl support inline (`\lua{...}`, `\txl{...}`) and environment
syntax (`lua`, `txl`; `lu` is an alias for `lua`). The interpreter's
return value and calls to `tex.emit` / `tex::emit` insert TeX source.
Lazuli supports `\ruby{...}` and the `ruby` environment; for example,
`extens1bl("tex.emit", ["Hello"])`. Count reads and writes work on the live engine and respect TeX groups.
The host library also exposes `expand`, `define`, `set_typography`,
`define_package`, `define_class`, `use_package`, `use_class`, and `input`.
Each chunk has fresh interpreter globals; TeX state remains in the job.

QuoinLaTeX looks for `name.qlua` (CCAMR) or `name.qtxl` (Txl) or `name.qrb` (Lazuli) when it sees
`\documentclass{name}` or `\usepackage{name}`. For example, `memo.qlua`
can contain `tex.define_class("memo", 12, "a4")`, and `words.qtxl` can
contain `tex::define_package words {\def\greeting{Hello}}`.
`--format-script PATH` runs any registered script before the document,
so a TeX format initializer can establish macros, typography and registers.
To save the initialized engine state as a reusable format:

```sh
quointex --trusted-scripts -f fmt myformat.qlua
quointex --tex-format myformat example.tex
```

The same command accepts `.qtxl` and `.qrb`. Set `TEXFORMATS` if the dump and the
document are in different directories.

Scripts are trusted code. The C++ SDK can register additional evaluators
with `register_document_script`; `extens1bl_scripts.hpp` exposes
`enable_extens1bl(compiler, language)` for the unified backend. The legacy
`trusted_scripts.hpp` also provides
hooks for the earlier `\quoinccamr` transform and host-provided QMR.

## MathML through QuoinPS

```sh
quoinstone/build/quoinlatex -f ps -o equations.ps quoinstone/examples/math-demo.tex
quoinstone/build/quoinps --mathml equations.ps > equations.mml
quoinstone/build/quoinlatex -f mathml quoinstone/examples/math-demo.tex
```

The standalone QuoinPS interpreter also supports
`quoin-ps --mathml < equations.ps`. Its converter reads the versioned
`%%QuoinMath` records in emitted PostScript; the version 1 or 2 encoded payload is the
validated typed math tree, not executable PostScript or arbitrary XML.
The direct and PostScript round-trip MathML exports are identical. A
single formula produces a MathML root. Multiple formulas produce a valid
XHTML document containing MathML elements in document order. Arbitrary
PostScript lacking these semantic records cannot be reconstructed
losslessly and is explicitly rejected. The converter never executes it.

The `postscript::math::typeset` API uses a caller-supplied glyph measurement
function and yields mathematical text/rule marks with box dimensions.
The document engine supplies its HarfBuzz measurement and translates the
marks to the existing common display IR for PDF and PostScript.

## Layout modes and numeral policy

`--layout native` retains native floating-point line fitting. `--layout press`
uses rational PressAlgebra packing and replays the selected packing witnesses.
`--layout certified` additionally requires a build with
`-DQUOINSTONE_PRESS_CERTIFICATES=ON` and replays Henpeck-backed line certificates.
This covers aggregate horizontal packing, not the entire document.
`--verify-smt` checks the minimum rounded cost in the bounded fitness-aware
candidate graph, subject to the existing candidate pruning.
`--digits preserve|latin|arabic-indic|persian` selects prose numeral shaping
without rewriting TeX source, mathematics or code.
See [implementation status](document/HARDENING.md) for scope and verification.

### Replayable line evidence

Build the proof-enabled tools in a fresh build directory (or with CMake
`-DQUOINSTONE_PRESS_CERTIFICATES=ON`):

```sh
make -C quoinstone BUILD=build-certified PRESS_CERTIFICATES=1
quoinstone/build-certified/quointex --layout certified \
  --layout-evidence example.qpf -o example.pdf example.tex
quoinstone/build-certified/quoinverify example.qpf
```

The verifier reconstructs each aggregate packing using the recorded exact
micro-big-point model and replays the Henpeck certificates against it.
It rejects malformed, incomplete-record, oversized and invalid proof data.
It does **not** authenticate the document or show that the supplied record
stream covers every line, glyph, or page. The PDF and QPF files are written
with individual atomic renames, not a two-file transaction.

`make test-differential` compares token expansion to an independent pdfTeX
INITEX instance (no installed TeX format required). `make test-press-evidence`
checks certificate generation, replay, and the standalone verifier.

## Reliability and current boundaries

In the semantic pipeline, inputs, token expansion, syntax nesting, rewrite steps, line candidates,
font sizes, page count and script output have explicit limits. Errors are
reported rather than producing partial or misleading documents. CLI file
output uses a temporary file in the destination directory and a final
rename, preserving an earlier output on compile failure. The byte offsets
reported by tokenization refer to the transformed input when source
transforms are enabled.

The semantic pipeline implements a subset of TeX and LaTeX:
there is no full TeX primitive set,
traditional LaTeX `.sty` loader, LaTeX float/table/image engine, bibliography,
persistent incremental build cache, full TeX math family/TFM machinery,
variable MATH adjustments, arbitrary array preambles or math line breaking.
OpenType MATH layout is integrated; see the mathematical typography profile
for supported constructs. Bidi is resolved by paragraph; ICU line breaking
and Liang hyphenation are available for text, with a conservative fallback
when ICU is unavailable.
PDF embeds whole TrueType fonts, not subsets; PDF/A and PDF/UA have not
been certified. Separate historical implementations remain available for
experimentation with other capabilities.
