# TeX82PS

A C++17 split of the supplied TeX82.c, a port of Donald Knuth's TeX82
via the Pascal-H code in TeXSource/TeX.p. The original WEB section and
Pascal line references remain in the sources. The native engine runs classic
Plain TeX and writes self-contained vector PostScript.

## Build and run

Use a POSIX host with make, a C compiler and a C++17 compiler. `make tex82ps`
builds the Plain engine by itself. `make` also builds the bundled e-TeX
compiler and LaTeX format; that build additionally uses Bash, Bison, Flex,
and tar with xz support. Neither launcher needs an installed TeX distribution.
The native converter compiles the vendored FreeType Type 1 modules into
`tex82ps`; see [resource provenance](resources/README.md).

    make
    ./plain examples/demo.tex

The example produces `examples/demo.ps` and `examples/demo.log`. Run `plain`
without arguments to build or reuse `plain.fmt` in the current directory
without compiling a document. Run in a writable directory and remove
`plain.fmt` to rebuild it after changing the engine or TeX resources.
Use trusted inputs and formats; TeX supports file I/O.

Both launchers and direct INITEX use the engine's bundled resources relative
to the actual `tex82ps` executable; keep its sibling `resources` directory.
The current directory and literal colon-separated directories in `TEXINPUTS`
(macros and patterns), `TEXFONTS` (TFM metrics), and `TEX82OUTLINES` (Type 1
PFB outlines for the corresponding fonts) precede the bundled defaults.
`TEXFORMATS` optionally adds directories for existing `.fmt` files. There
is no kpathsea path expansion. Matching TFM and byte-encoded PFB files can
be supplied for custom fonts.

    ./tex82ps -interaction=nonstopmode '\input plain \dump'
    ./tex82ps -interaction=nonstopmode '&plain' examples/demo.tex

The native format stores the original union-based memory representation.
Use a format built by this executable on the same platform. The inherited
fixed limits include a 40-character filename buffer. Keep paths short.

### PostScript scope

The DVI driver handles positioned glyphs and rules, including math fonts
and magnification. It paints the actual Type 1 glyph outlines as paths, so
the result needs no fonts or prolog at rendering time. The rendered glyphs
are vector shapes and do not provide searchable PDF text. The default paper
is US Letter; `\special{papersize=210mm,297mm}` on the first page selects
different dimensions. Other drawing specials, including raw PostScript,
EPS includes, color and hyperlink specials, and fonts requiring virtual
fonts, bitmap fonts, or dvips re-encoding are outside the current driver
scope. Unsupported specials or missing font resources fail conversion
without replacing prior PostScript.

To render the two-page example with the Quoinstone PostScript CLI:

```sh
./plain examples/demo.tex
quoin-ps --pdf <examples/demo.ps >examples/demo.pdf
```

The [PostScript SDK](../postscript/README.md#render-to-pdf) accepts the same
source and documents the execution budgets for rendering documents.

## LaTeX

The LaTeX launcher runs the repository-built pdfTeX engine with e-TeX
extensions and a private LaTeX format. The [vendored sources and
runtime](vendor/README.md) include the standard classes, LaTeX3, AMS Math and
AMSFonts. Build them offline with `make latex-compiler`. Packages outside
the bundled set must be supplied with the document or on `TEXINPUTS`.
The second stage uses the native DVI-to-PostScript converter, with the same
supported DVI subset described above.

    ./latex document.tex
    ./latex path/to/document.tex output.ps
    ./latex-postscript existing.dvi output.ps

The launcher runs one pass of the bundled LaTeX compiler in DVI mode,
resolving relative inputs from the source directory. By default it writes
the PostScript beside the source. It removes the temporary DVI and
auxiliary files, and leaves any existing PostScript in place if compilation
or conversion fails. The native `tex82ps` engine runs classic Plain TeX;
the LaTeX launcher uses `tex82ps` only for DVI conversion.

## Validation

`make check` and `make check-latex` run the launchers with utility-only paths
that exclude installed TeX tools. The LaTeX test exercises e-TeX primitives
and AMS Math. Both use Ghostscript as an independent
validator. Set `QUOIN_PS` to the absolute path of a built `quoin-ps` to
exercise PDF export in either smoke test.

## C++ SDK

The [C++17 SDK](sdk/README.md) runs either launcher in a private working
directory and returns the PostScript path, diagnostics, and process status.

## Source guide

- engine.hpp declares shared types, constants, overloads and functions.
  state.cpp owns the global tables. runtime.cpp embeds the original pool
  and implements the Pascal-style file operations.
- main, initialize, primitives, dump and formats handle startup and formats.
- scanner, expansion, quantities, tokens, symbols and assignments process input.
- nodes, lists, packing, math, math_mode, alignment, breaks, hyphenation,
  paragraphs and pages implement layout.
- shipout writes TeX's DVI instructions to an anonymous temporary file.
  shutdown finishes the postamble and calls postscript.cpp once per document.
  That module interprets the DVI, scales TFM widths through Millstone,
  and uses the
  statically linked Type 1 reader for glyph outlines. The resulting paths
  use standard PostScript painting and page operators. Publication uses a
  temporary output renamed after successful conversion. Plain TeX creates no
  named DVI. Jobs with no pages skip the driver.

The split preserves the global engine model and original algorithms.
It is single-job, non-reentrant code. The tests are smoke tests, not the
full TeX TRIP conformance suite.
