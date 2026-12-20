# libtypepress 0.1

A C11 typesetting library for document compilers. A TeX or roff frontend can expand its own macros and submit paragraphs, figures and page breaks. The engine is independent of the input syntax, font system and output file format.

## Build on Linux

```sh
make all check                    # static and shared core, tests
make demo graph typepress_tcl.so   # optional SDK examples
./demo                            # specimen.pdf, specimen.ps, specimen.svg
./graph                           # graph.svg
tclsh example.tcl                 # example.pdf
```

The core requires a C11 compiler, make, ar and libm. Link with libtypepress.a followed by -lm. The examples require PangoCairo, Cairo with PDF/PS/SVG support, libhyphen and DejaVu fonts. The Tcl example additionally links Tcl 8.6. On Debian the development packages include libpango1.0-dev, libcairo2-dev, libhyphen-dev, tcl8.6-dev and pkg-config. The Makefile also supports a runtime-only Linux build with versioned shared objects using runtime.h. This is the build tested here.

Pass the path to a UTF-8 libhyphen dictionary as the first argument of ./demo for automatic breaks. Dictionaries are external and can change line and page counts. Soft hyphens work without a dictionary. The example SDK lowercases ASCII, skips breaks involving spelling substitutions, and leaves words longer than 4096 bytes to manual breaks. Supply your own hyphenation function for language-specific casing, morphological analysis or model-based suggestions.

## From a frontend

```c
#include "typepress.h"

tp_status render(tp_sdk sdk, tp_sink sink, void *target) {
    tp_document doc = {.page = {612, 792, 54}};
    tp_layout layout = {0};
    tp_display list = {0};
    tp_style body = {.size = 12, .leading = 17, .after = 8,
                     .rgb = 0x182634, .justify = 1};
    tp_status e = tp_paragraph(&doc, body, "A paragraph supplied by the host.");
    if (!e) e = tp_compose(&doc, sdk, &layout);
    if (!e) e = tp_lower(&layout, &list);
    if (!e) e = tp_emit(&list, sink, target);
    tp_display_free(&list);
    tp_layout_free(&layout);
    tp_document_free(&doc);
    return e;
}
```

See demo.c for a complete application using press_metrics and press_write. The public structures in typepress.h are the IR. Each stage owns independent copies, so passes can edit the data between calls.

| Level | Contents | Example transformation |
| --- | --- | --- |
| 1 · tp_document | Page geometry, styles, paragraph text, figure streams, forced page boundaries | Change blocks[i].style.size and leading before composition |
| 2 · tp_layout | Source block index, page, y, line height, badness, hyphen flag, positioned UTF-8 runs or a figure | Recolor lines by badness or shift run positions before lowering |
| 3 · tp_display | Ordered page, transform, painting and text operations | Rewrite RGB values or translate the stream into an SDK display protocol |

Initialize objects to zero. Builders copy strings and figure operations. Do not shallow-copy owning structs or hold array pointers across appends. If replacing text directly, free the previous owned buffer and provide malloc-owned storage. Recompose after changes to metrics. Compose and lower replace the output only on success. A compound drawing helper can leave a partial path on error, so discard that figure. Free each object with its corresponding function. The SDK and sink are borrowed during calls. Give each concurrent worker its own mutable state.

## SDK contract

Use points, top-left origin, positive y down. Face numbers are host handles. The reference SDK uses 0 for serif, 1 for sans, 2 for bold sans, 3 for mono and 4 for italic serif. The measure callback returns a deterministic horizontal advance including shaping, or a negative number on failure. Space must have positive advance. The SDK must draw each run with the same metrics. The line baseline sits one font size below its top. Choose leading and paragraph spacing appropriate for your font. The hyphenation callback sets byte offsets before characters in a UTF-8 word, preserving existing marks. Avoid breaking grapheme clusters. The engine ignores continuation-byte marks.

The sink receives a borrowed operation and returns zero on success. Nonzero stops emission with TP_OUTPUT. Page and state balance are checked before dispatch. For a new target, implement the switch in press_sdk.c using your own drawing API. Host code controls all file I/O. The reference writer uses fixed page dimensions and accepts .pdf, .ps and single-page .svg. Output errors may leave a partial file.

| Operation | Operands in v, in order |
| --- | --- |
| BEGIN, END | width and height for BEGIN |
| SAVE, RESTORE | push or pop graphics state |
| MATRIX | xx, yx, xy, yy, x0, y0 |
| MOVE, LINE | x, y |
| CURVE | two control points and endpoint |
| RECT, CIRCLE | x, y, width, height or center x, center y, radius |
| CLOSE, CLIP, FILL, STROKE | stroke width for STROKE. Paint uses op.rgb as 0xRRGGBB |
| TEXT | x, baseline y. Uses op.text and op.style including its color |

Finish paths before text or state restoration. A figure is a balanced page-free operation sequence translated to its box origin. Its declared height reserves space but does not clip. Use RECT and CLIP for a viewport. tp_plot takes interleaved point coordinates. tp_graph takes explicit node centers and radii, centered labels, directed edges and signed curve offsets. Choose nonoverlapping discs and labels that fit. Self-loops require a custom path.

## Derivation and boundaries

The supplied TeX82(1).c has SHA-256 b4e38236013e9a3df4549af7b7609cc45314b9a717ebfd3f129c12d4ec294c4d. The source file itself is external to this distribution.

* Lines 4398–4427 supply the integer badness calculation including its large-value branches. The core converts point distances to scaled integers for this calculation. A differential check against the supplied function matched one million nonnegative input pairs.
* trybreak around lines 17390–17476 supplies fitness thresholds 12 and 99, squared demerits, incompatible fitness penalties and consecutive/final discretionary costs. The implementation uses a dynamic program with four states per breakpoint, cached word widths and backtracking. It measures visible fragments including the hyphen. Normal glue stretches by 65 percent of space width per unit of ratio and shrinks by at most one third. Ragged lines use a separate quadratic penalty. No TeX memory arena, format loader or DVI driver is required.
* postlinebreak and buildpage motivated separate line materialization and pagination. The page optimizer minimizes unused space and discourages widows, orphans and hyphenated page endings. It respects forced boundaries, collapses empty pages and counts paragraph spacing in the last line. An oversized indivisible box returns TP_OVERFLOW.

This release handles horizontal left-to-right word flow, one style per paragraph and a single column. Use valid NUL-terminated UTF-8. ASCII whitespace collapses. Shaping is per word fragment. Paragraph-level bidi, full Unicode line breaking, contextual shaping across words, math lists, floats, automatic graph layout, TeX macros and roff parsing remain outside this release. The three IR levels are in-memory C structures without a stable serialization format.

The Tcl adapter registers tp in an existing Tcl 8.6 interpreter. Use trusted scripts. The example demonstrates extension through procedures. Commands include reset, paragraph, arrow, badness, page and write. The interpreter owns the document. Additional language bindings can use the same C API without linking Tcl.

## Verification

Run make check for deterministic synthetic metrics, forced and automatic pagination, dictionary callback and soft breaks, ownership, transformations, overflow, stream validation and sink errors. The core also passed AddressSanitizer and UndefinedBehaviorSanitizer with leak detection disabled because this runner prevents LeakSanitizer from operating. The Linux smoke run rendered the specimen, checked PostScript in Ghostscript, parsed both SVGs, generated a two-page Tcl PDF and exercised a UTF-8 English dictionary.
