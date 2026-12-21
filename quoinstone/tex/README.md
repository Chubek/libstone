# TeX82PS

A C++17 split of the supplied TeX82.c, a port of Donald Knuth's TeX82
via the Pascal-H code in TeXSource/TeX.p. The original WEB section and
Pascal line references remain in the sources. This modified engine uses
dvips for PostScript generation. It is designed for classic Plain TeX.

## Build and run

Use a POSIX host with make, a C++17 compiler and a working TeX installation
including dvips, kpsewhich, plain.tex, hyphen.tex, Computer Modern, manfnt
and the driver font maps. The tests also need Ghostscript and mktemp.

    make
    ./plain examples/demo.tex
    make check

The example produces examples/demo.ps and examples/demo.log. The wrapper
finds the TeX resources with kpsewhich and builds plain.fmt in the current
directory on first use. Run in a writable directory. Remove plain.fmt to
rebuild after changing the engine or TeX resources. Use trusted inputs and
formats only. TeX supports file I/O and PostScript can contain executable code.

To run INITEX directly, set TEXINPUTS and TEXFONTS to colon-separated
directories containing the macros, patterns and metrics. TEXFORMATS is
optional. The engine's path search is literal, without recursive expansion.
Use a trailing colon to retain default search paths for TeX tools.

    ./tex82ps -interaction=nonstopmode '\input plain \dump'
    ./tex82ps -interaction=nonstopmode '&plain' examples/demo.tex

The native format stores the original union-based memory representation.
Use a format built by this executable on the same platform. The inherited
fixed limits include a 40-character filename buffer. Keep paths short.
This is not a modern LaTeX or Unicode engine.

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
  That module invokes dvips -R2 -q -f without a shell, checks its exit status
  and output signature, then renames the temporary output into place.
  No named DVI is created. Jobs with no pages skip the driver.
- tests/check.sh builds a fresh format, renders two pages through Ghostscript
  and checks preservation of a previous output when the driver is missing.

The split preserves the global engine model and original algorithms.
It is single-job, non-reentrant code. The tests are smoke tests, not the
full TeX TRIP conformance suite.
