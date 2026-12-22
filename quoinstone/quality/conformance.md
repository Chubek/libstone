# Conformance evidence and differential checks

This is a focused, executable sample, **not** a certification of TeX, LaTeX,
MathML, PDF, or PostScript conformance. The modern compiler explicitly describes
itself as TeX-inspired rather than a complete TeX or LaTeX implementation
(`quoinstone/README.md`, “Supported document language” and “Reliability and
current boundaries”).

Run from the repository root with a built modern CMake tree:

```sh
cmake -S quoinstone -B /tmp/opencode/quoin-conformance-build -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/opencode/quoin-conformance-build -j4 --target quointex quoinlatex
TMPDIR=/tmp/opencode python3 quoinstone/quality/conformance.py /tmp/opencode/quoin-conformance-build
```

The script uses private temporary files, invokes reference TeX with shell
escape disabled, reports each missing optional program as `SKIP`, and exits
nonzero on a tested failure. Skips are **not passes**. Its sources are fixed
and trusted; TeX itself should not be treated as a sandbox for untrusted input.
The plain TeX reference adds `\bye`, while the LaTeX reference suppresses page
numbers. Text is whitespace-normalized after Poppler extraction; these tests
do not compare typography, page layout, PDF bytes, or general expansion
semantics. The MathML test checks namespace and selected tree structure, not
MathML schema validation or rendered equivalence. qpdf and Ghostscript tests
are independent structural/interpreter checks, not full PDF or PostScript
standard validation.

On the local TeX Live 2026/Arch Linux installation, the command above reported
10 passes, zero failures and zero skips. Available tools included pdfTeX,
LaTeX, Poppler `pdftotext`, qpdf 12.4.2, libxml2 `xmllint` and Ghostscript
10.08.0. This observation applies to that build and these fixtures only.

Existing complementary evidence:

* `document/tests/token_machine_test.cpp` tests macro scoping, category codes,
  count arithmetic and error handling directly, without a TeX oracle.
* `document/tests/math_semantics_test.cpp` tests math tree construction,
  invalid forms and QuoinPS semantic-record round trips.
* `document/tests/formats.py` checks all output formats, XML parsing, EPUB ZIP
  structure and optionally Poppler and Ghostscript. Its PS-to-MathML equality
  is an internal round trip, not an independent MathML reference.
* `document/tests/render_xml_validate.py` independently parses XML generated
  by its corresponding C++ test.

Not established: comprehensive primitive, category-code and package
compatibility; TeX's box/glue/page breaking, fonts and mathematical layout;
MathML accessibility or schema completeness; EPUB conformance (no epubcheck
run); PDF/A, PDF/UA, visual fidelity or full PDF specification compliance.
Different renderer output or text extraction alone cannot prove semantic
equivalence. Supported and unsupported features remain subject to the actual
build and documented implementation boundaries.
