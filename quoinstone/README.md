# Quoinstone

Quoinstone is a native, programmable document compiler for the libstone
ecosystem. The 0.2 document pipeline is deliberately a **TeX-inspired
implementation**, not a drop-in replacement for the complete TeX or LaTeX
formats. The historical DomTeX, DomLaTeX, DomScript, PostScript interpreter
and SDK remain in the tree.

## Build and run

The new compiler is independent of the historical external DomLIBS checkout.
On Linux it needs a C11 compiler, C++20 compiler and POSIX make. For paged
output, install ICU, HarfBuzz, FreeType and TrueType fonts (DejaVu is discovered
by default); the Millstone kernels load the shared libraries at runtime.
HTML, text, DocIR and EPUB do not need the font services. Python 3 is used by
the format tests; Poppler and Ghostscript are optional independent validators.

```sh
make -C quoinstone -j4
make -C quoinstone test
quoinstone/build/quointex -f pdf -o handbook.pdf quoinstone/examples/document-demo.tex
quoinstone/build/quointex -f epub quoinstone/examples/document-demo.tex
quoinstone/build/quointex -f html quoinstone/examples/document-demo.tex
```

All four CLI names (`quointex`, `quoinlatex`, `domtex`, `domlatex`) use
the same modern pipeline in the default build. This is a new CLI and SDK;
historical CLI flags and the legacy ABI are not automatically compatible.
Use `-f docir` to inspect the serialized semantic tree, `--help` for the
supported CLI, and `--font`, `--bold-font`, `--italic-font`,
`--bold-italic-font` and `--mono-font` to choose fonts explicitly.

The optional CMake build provides an installable `Quoinstone::Document`
target. Use `-DQUOINSTONE_BUILD_LEGACY=ON` for the original engine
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
| Millstone kernels | ICU bidi resolution; HarfBuzz shaping; FreeType outline extraction; SFNT metrics; PDF assembly and ZIP packaging |
| Layout | Glyph-level display IR, bounded optimal line breaking, per-style runs, pages, optional SMT feasibility checking |
| Renderers | PDF, PostScript, HTML, XHTML, EPUB 3, Markdown, plain text, DocIR |

A source document flows through expansion and structural parsing before
LibMeta transformations and contract checking. Label/reference resolution and
paragraph construction happen before any backend. The paged renderers share
the same glyph positions, whereas the web/EPUB renderers preserve semantic
markup. Rendering does not silently substitute question marks for missing
font glyphs. PDF uses embedded TrueType fonts, CID mappings and Unicode text
maps. EPUB uses a stored, first-entry mimetype, OPF, navigation and XHTML.

## Supported document language

- `\def`, `\gdef`, `\edef`, `\xdef`, `\newcommand`, `\renewcommand`,
  `\providecommand`, `\let` (user macro snapshots and structural aliases),
  `\catcode`, `\count`, `\advance`, `\the`, `\iftrue`, `\iffalse`,
  `\ifdefined`, `\ifnum`, `\else`, `\fi`, `\csname`, `\noexpand`,
  `\expandafter` and explicit grouping.
- Article, book and report class profiles with 10/11/12 pt and A4/letter
  options; title, author, headings, lists, quotations, links, basic formatting,
  paragraphs, references, contents and explicit page breaks.
- A limited math vocabulary with MathML in HTML/XHTML/EPUB. Paged output
  currently renders a readable linear expression, not two-dimensional TeX math.
- The built-in names amsmath, amssymb and hyperref are compatibility profiles
  for the corresponding **supported subset**, not the original packages.
  Additional packages can be registered using the C++ SDK. Package options
  outside the supported language are rejected.

## Embedding and extension SDK

`include/quoinstone/document.hpp` is the primary API.

```cpp
#include <quoinstone/document.hpp>
#include <iostream>

int main() {
    using namespace quoinstone::document;
    namespace meta = firestone::meta;
    Compiler compiler;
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

Other hooks include `define` for structural macros, `ppx()` and `rewriter()`
for whole-tree transforms, `register_package` for per-document package setup,
`register_class` for MetaClass-based geometry, and `contract()` for extending
the semantic contract. `layout()` and `render()` are exposed separately.

Source transformation hooks support a host-provided Xtl evaluator or QMR
template renderer. `trusted_scripts.hpp` provides convenience adapters;
CCAMR is integrated directly in builds where enabled:

```tex
\quoinccamr{return "Generated by CCAMR"}
```

Run it with `--trusted-ccamr`. No script evaluator is installed by default.
Enabling one grants the document the capabilities of that interpreter and
the host callbacks. Use **only trusted documents**; this is not a sandbox.
Xtl/QMR adapters require a host to supply those evaluators; they do not
automatically launch external tools.

## Reliability and current boundaries

Inputs, token expansion, syntax nesting, rewrite steps, line candidates,
font sizes, page count and script output have explicit limits. Errors are
reported rather than producing partial or misleading documents. CLI file
output uses a temporary file in the destination directory and a final
rename, preserving an earlier output on compile failure. The byte offsets
reported by tokenization refer to the transformed input when source
transforms are enabled.

This release is a working foundation, not complete TeX compatibility:
there is no full TeX primitive set, optional macro argument defaults,
native package loader, LaTeX float/table/image engine, bibliography,
persistent incremental build cache, automatic font fallback or full
OpenType mathematical layout. Bidi is resolved per line; line breaks use
spaces rather than the full Unicode break algorithm/hyphenation patterns.
PDF embeds whole TrueType fonts, not subsets; PDF/A and PDF/UA have not
been certified. Separate historical implementations remain available for
experimentation with other capabilities.
