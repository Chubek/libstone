# Quoinstone

Quoinstone is a programmable document compiler for the libstone ecosystem.
QuoinTeX runs extended Plain TeX (e-TeX) for paged output. Quoinstone also
provides a native semantic document pipeline for web and AST output and for
QuoinLaTeX's TeX-inspired language. The historical DomTeX, DomLaTeX,
DomScript, PostScript interpreter and SDK remain in the tree.

## Build and run

On Linux the build needs C and C++20 compilers, GNU make, Bash, and tar
with xz support. CMake also builds the embedded Xtl library. QuoinTeX
builds its e-TeX engine from the bundled source snapshot and ships its
TeX inputs and fonts. The default PDF, DVI, and PostScript paths do not
need a system TeX distribution or a conversion executable.

The semantic PDF and PostScript renderer likewise uses bundled HarfBuzz,
FriBidi, utf8proc, and TrueType fonts. You can supply other fonts for
additional scripts or styling. Python 3 is used by the format tests;
Poppler and Ghostscript are optional independent validators.

```sh
make -C quoinstone -j4
make -C quoinstone test
quoinstone/build/quoinlatex -f pdf -o handbook.pdf quoinstone/examples/document-demo.tex
quoinstone/build/quoinlatex -f epub quoinstone/examples/document-demo.tex
quoinstone/build/quoinlatex -f html quoinstone/examples/document-demo.tex
```

`quointex` defaults to an e-TeX-enabled Plain format, including e-TeX
primitives and extended registers. `quoinlatex` installs Quoinstone's
semantic LaTeX profile through the public engine SDK. The aliases `domtex`
and `domlatex` follow their corresponding modern frontend.

```sh
quoinstone/build/quointex example.tex
quoinstone/build/quointex -f dvi example.tex
quoinstone/build/quointex -f ps example.tex
quoinstone/build/quointex --semantic -f pdf example.tex
```

By default QuoinTeX bootstraps the format with `etex.ini`, `etex.src`,
`plain.tex`, `hyphen.tex`, and the TFM metrics in [`texlib`](texlib/README.md).
The format is built in a private job directory using the same pdfTeX
executable that reads it. Use `--texlib DIR` or `QUOINTEX_TEXLIB` to choose
a different data directory, and `--tex-format NAME` or `QUOINTEX_FORMAT`
to select an existing extended format through `TEXFORMATS`. The format
must have been created by the bundled engine version. TeX jobs can read
files and should use trusted inputs and formats.

The PostScript component converts existing DVI directly to vector PDF:

```sh
quoinstone/build/quoinps --dvi-pdf example.dvi > example.pdf
```

The DVI driver handles standard TeX DVI (ID 2), with Type 1 font outlines,
TFM advances, rules and `papersize` specials. Text in converted PDFs is
outlined. `quointex example.tex` uses the engine's PDF output for
searchable text and pdfTeX PDF features.

HTML, XHTML, EPUB, Markdown, text, DocIR and MathML use Quoinstone's
semantic pipeline. `--semantic` also selects it for PDF and PostScript.
Quoinstone layout controls such as `--font`, `--page-width`, `--language`
and `--verify-smt` select the semantic renderer. For e-TeX layout and font
selection, set TeX parameters and use `\font` in the input file.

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
| Typography and Millstone kernels | FriBidi visual ordering, utf8proc grapheme boundaries, HarfBuzz shaping and semantic glyph outlines, Type 1 outlines for DVI, SFNT metrics, PDF assembly and ZIP packaging |
| Layout | Glyph-level display IR, bounded optimal line breaking, per-style runs, pages, optional SMT feasibility checking |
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

This section describes the semantic pipeline. QuoinTeX's default paged
output uses the extended Plain TeX language, including normal `\input`
lookup and the PDF or DVI facilities of pdfTeX.

- `\def`, `\gdef`, `\edef`, `\xdef`, `\newcommand`, `\renewcommand`,
  `\providecommand`, `\let` (user macro snapshots and structural aliases),
  `\catcode`, `\count`, `\advance`, `\the`, `\iftrue`, `\iffalse`,
  `\ifdefined`, `\ifnum`, `\else`, `\fi`, `\csname`, `\noexpand`,
  `\expandafter` and explicit grouping.
- Article, book and report class profiles with 10/11/12 pt and A4/letter
  options; title, author, headings, lists, quotations, links, basic formatting,
  paragraphs, references, contents and explicit page breaks.
- Two-dimensional fractions (`\frac`, `\over`, `\atop`), radicals
  including indexed roots, paired scalable delimiters (`\left` / `\right`),
  superscripts and subscripts in both inline and display math. The shared
  QuoinPS math tree exports Presentation MathML in HTML/XHTML/EPUB or as a
  standalone format. Paged output uses boxes with separate glyph baselines
  and rule marks, not linearized expressions.
- The built-in names amsmath, amssymb and hyperref are compatibility profiles
  for the corresponding **supported subset**, not the original packages.
  Additional packages can be registered using the C++ SDK. Package options
  outside the supported language are rejected.

## Embedding and extension SDK

`include/quoinstone/tex.hpp` is the engine SDK entry point.
`include/quoinstone/latex.hpp` is the LaTeX format SDK, implemented in
`latex/format.cpp` exclusively through public engine methods.
`include/quoinstone/document.hpp` provides the underlying document types.
`postscript/include/postscript/math.hpp` is the independent QuoinPS math SDK.

`tex::make_engine()` and the C ABI use e-TeX by default for paged
compilation. e-TeX jobs return rendered bytes and a page count. Use
`Options::semantic` (C++), `quointex_v1_options_set_semantic` (C), or a plain
`document::Compiler` to compile with the AST and layout hooks. `parse()`
always produces a semantic document.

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

## Embedded CCAMR and Txl

`--trusted-scripts` enables both embedded interpreters on either frontend.
Use `--trusted-ccamr` or `--trusted-txl` to enable just one. Txl scripts
run on the interpreter in `headstone/Xtl`.

```tex
\count30=40
\lua{tex.set_count(30, tex.get_count(30) + 2)}
\begin{txl}
  tex::emit "The answer is [tex::get_count 30]."
\end{txl}
```

Both languages support inline (`\lua{...}`, `\txl{...}`) and environment
syntax (`lua`, `txl`; `lu` is an alias for `lua`). The interpreter's
return value and calls to `tex.emit` / `tex::emit` insert TeX source.
Count reads and writes work on the live engine and respect TeX groups.
The host library also exposes `expand`, `define`, `set_typography`,
`define_package`, `define_class`, `use_package`, `use_class`, and `input`.
Each chunk has fresh interpreter globals; TeX state remains in the job.

QuoinLaTeX looks for `name.qlua` (CCAMR) or `name.qtxl` (Txl) when it sees
`\documentclass{name}` or `\usepackage{name}`. For example, `memo.qlua`
can contain `tex.define_class("memo", 12, "a4")`, and `words.qtxl` can
contain `tex::define_package words {\def\greeting{Hello}}`.
`--format-script PATH` runs either kind of script before the document,
so a TeX format initializer can establish macros, typography and registers.
To save the initialized engine state as a reusable format:

```sh
quointex --trusted-scripts -f fmt myformat.qlua
quointex --tex-format myformat example.tex
```

The same command accepts `.qtxl`. Set `TEXFORMATS` if the dump and the
document are in different directories.

Scripts are trusted code. The C++ SDK can register additional evaluators
with `register_document_script`; `trusted_scripts.hpp` also provides
hooks for the earlier `\quoinccamr` transform and host-provided QMR.

## MathML through QuoinPS

```sh
quoinstone/build/quoinlatex -f ps -o equations.ps quoinstone/examples/math-demo.tex
quoinstone/build/quoinps --mathml equations.ps > equations.mml
quoinstone/build/quoinlatex -f mathml quoinstone/examples/math-demo.tex
```

The standalone QuoinPS interpreter also supports
`quoin-ps --mathml < equations.ps`. Its converter reads the versioned
`%%QuoinMath` records in emitted PostScript; the encoded payload is the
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

## Reliability and current boundaries

In the semantic pipeline, inputs, token expansion, syntax nesting, rewrite steps, line candidates,
font sizes, page count and script output have explicit limits. Errors are
reported rather than producing partial or misleading documents. CLI file
output uses a temporary file in the destination directory and a final
rename, preserving an earlier output on compile failure. The byte offsets
reported by tokenization refer to the transformed input when source
transforms are enabled.

The semantic pipeline implements a subset of TeX and LaTeX:
there is no full TeX primitive set, optional macro argument defaults,
traditional LaTeX `.sty` loader, LaTeX float/table/image engine, bibliography,
persistent incremental build cache, automatic font fallback or full
OpenType MATH-table-driven layout, alignment environments, TeX math glue,
operator limits and the complete math font/style machinery. The current
mathematical spacing and delimiter scaling use bounded approximations. Bidi is resolved per line; line breaks use
spaces rather than the full Unicode break algorithm/hyphenation patterns.
PDF embeds whole TrueType fonts, not subsets; PDF/A and PDF/UA have not
been certified. Separate historical implementations remain available for
experimentation with other capabilities.
