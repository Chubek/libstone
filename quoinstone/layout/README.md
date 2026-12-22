# SMT line-break adapter

The document `Typesetter::typeset()` path uses `smt_line_break.h` for simple
ASCII glyph/glue paragraphs when the page specification has a positive
content width. It enumerates glue and core `Hyphenator` opportunities, measures
glyphs using the lexicographically first loaded font (or 500 scaled units per
glyph if none is loaded), and inserts a visible hyphen glyph at selected
hyphenation breaks. Positive node values override glyph/glue widths. Each
candidate includes its hyphen width. The adapter checks widths with Headstone's
in-process finite LIA solver and finds a minimum-cost path through the DAG.
No external solver is used.

This is not TeX's Knuth–Plass algorithm: there is no shaping, stretch/shrink,
penalty handling, or font selection per node. The hyphenator accepts
explicit exceptions and language-keyed Liang patterns (see
`../core/hyphenation.md`); the paragraph path currently uses the `en` model.
Without that model it uses an ASCII heuristic. Groups containing other node types, non-ASCII
glyphs, more than 4096 nodes or more than 256 breakpoints are left unchanged.
Likewise, infeasible and solver-unknown layouts retain the original tree.
Without an explicitly configured positive page content width, layout is not
attempted. The public `break_paragraph` returns an empty vector for all these
cases, not a proof of infeasibility.

Run the standalone tests from the repository root:

```
c++ -std=c++17 quoinstone/layout/test_smt_line_break.cpp -o /tmp/opencode/smt_line_break_test
/tmp/opencode/smt_line_break_test
cc -std=c11 -c quoinstone/core/hyphenation_kernel.c -o /tmp/opencode/hyphenation_kernel.o
c++ -std=c++17 quoinstone/layout/test_hyphenation_flow.cpp quoinstone/core/hyphenation.cpp /tmp/opencode/hyphenation_kernel.o -o /tmp/opencode/hyphenation_flow_test
/tmp/opencode/hyphenation_flow_test
c++ -std=c++17 -ffunction-sections -fdata-sections quoinstone/layout/test_typesetter_flow.cpp quoinstone/core/typesetter.cpp quoinstone/core/hyphenation.cpp quoinstone/core/parser.cpp quoinstone/core/tokenizer.cpp quoinstone/core/expander.cpp quoinstone/core/page_builder.cpp quoinstone/fonts/font_manager.cpp /tmp/opencode/hyphenation_kernel.o -Wl,--gc-sections -o /tmp/opencode/typesetter_flow
/tmp/opencode/typesetter_flow
```

The last test uses the real tokenizer, parser, typesetter, font manager and
page specification; unused page-output dependencies are discarded by the linker.
Replace `test_typesetter_flow.cpp` with `test_pattern_typesetter.cpp` in that
command to exercise pattern-based breaks through the same pipeline.
