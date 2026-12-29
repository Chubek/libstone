# Quoinstone PostScript

Quoinstone interprets PostScript using operators written in CCAMR Lua. The
default POSIX build uses CMake 3.20+, a C/C++20 toolchain, and the repository's
pinned zlib sources.

```sh
cmake -S quoinstone/postscript -B build/ps
cmake --build build/ps
ctest --test-dir build/ps --output-on-failure
build/ps/quoin-ps < quoinstone/postscript/examples/stack.ps
```

The standalone interpreter/driver is the default build. The optional historical
interactive REPL requires a compatible `TTyPack::TTyUtils` target or a TTyPack
source checkout at `third_party/ttypack`; enable it explicitly with
`-DPOSTSCRIPT_BUILD_REPL=ON`. The former vendored TTyPack path is not available
in a modern clean libstone checkout. Host-supplied Type 1 bytes are an independent
optional feature enabled with `-DPOSTSCRIPT_ENABLE_TYPE1=ON` and FreeType development
headers/libraries.

The example prints `false 42`. The driver reads stdin and prints the operand
stack bottom first. Exit 1 indicates a PostScript error with byte offset.
Exit 2 indicates a host or CCAMR exception. To embed the library, use
`add_subdirectory(quoinstone/postscript)` and link `Quoinstone::Postscript`.

```cpp
#include <postscript/interpreter.hpp>
auto result = quoinstone::postscript::evaluate("42 dup", 128);
```

The one-shot `evaluate` function starts a fresh VM. `Result` reports stack
text, guest output bytes in `stdout_bytes`, an error name (empty on success),
and a zero-based source offset. If
CCAMR itself exhausts a resource budget, the result reports `limitcheck`
without a stack snapshot.

The reader supports literal and immediate names, procedures, array and
dictionary delimiters, literal, hexadecimal, and ASCII85 strings, binary
tokens, and binary object sequences. Operators
cover arithmetic and conversions, composite objects, dictionary lookup, control
flow, paths and painting, color, page devices, and text. Font and text operators
support guest-defined and host-supplied Type 3 fonts, optional
[Standard 14 Type 1 compatibility](Runtime/FONT-RESOURCES.md#optional-standard-14-compatibility)
using installed URW fonts, and optional
[host-supplied Type 1 bytes](Runtime/FONT-RESOURCES.md#host-supplied-type-1-bytes).
Filter files use strings
and other filter files as sources or targets, with ASCIIHex, ASCII85, and
RunLength encoding and decoding, plus `NullEncode`, `SubFileDecode`,
`LZWDecode`, and [Flate encoding and decoding](Runtime/FLATE.md). They do
not open host files. Read decoded data with `read`, `readstring`, or
`readline`; the line reader recognizes LF, CR, and CRLF, including across
decoder buffers.

The [recording device](Runtime/RECORDING.md) supplies page and vector marks to
registered output sinks. The CLI can [write vector PDF](#render-to-pdf).
Rasterization is provided by an embedding application. Shadings and halftones
are recorded for deferred rendering.
Clip and stroke outlines use polygon approximations.
Guide coverage is not a PostScript LanguageLevel conformance claim.
[VM save/restore](Runtime/SAVE-RESTORE.md) covers local VM and graphics state
within a session. [Named resources](Runtime/FONT-RESOURCES.md) support in-memory
registration and discovery and loading from an opt-in host catalog.
Physical page devices, built-in fonts, and additional font and filter types
remain incomplete.

CMake embeds the trusted `Commands/*.lua` and `Runtime/*.lua` files. The host
checks directive attachment before registration and passes guest text as data.
Audit guide provenance with `python3 quoinstone/postscript/tools/audit.py`.

## Render to PDF

```sh
build/ps/quoin-ps --pdf < quoinstone/postscript/tests/pdf-render.ps > drawing.pdf
```

`--pdf` sends binary PDF 1.4 to stdout and guest `print` output to stderr.
It writes the pages emitted by the VM (`showpage`, `copypage`, and page-device
callbacks), in order, including blank pages. Use an explicit `showpage` for
the final page; reaching EOF does not emit one. PostScript errors exit 1;
documents that emit no pages, unsupported rendering features, and host/I/O
errors exit 2. Conversion completes before writing PDF bytes to stdout.
For documents with many vector paths, the PDF driver allows up to 65,536
PostScript execution steps and 100 million CCAMR instructions per submission.
SDK callers can set the same bounds with `SessionOptions::execution_step_limit`
and `SessionOptions::instruction_limit`; the SDK defaults remain lower.

The renderer supports vector lines and cubic curves, nonzero and even-odd
fills, intersecting clips, grayscale/RGB/CMYK device colors, and strokes with
paint-time transforms, caps, joins, miter limits, dash patterns, and hairlines.
Rectangle and arc operators and text that the VM resolves into supported
outline marks use the same path renderer. Text outlines are not searchable
PDF text. Page dimensions use `/PageSize` in points; sampling resolution and
other physical printer settings do not become PDF attributes.
Shading, patterns, non-device colors, halftones, and custom black generation
or undercolor removal are rejected. Image operators and font availability
remain subject to what the VM implements. General printer PostScript,
including `dvips` output, may require more operators or VM resources.

The encoder accepts up to 1024 pages, page dimensions of 0.001–14400 points,
and up to 64 MiB of uncompressed PDF drawing commands. Content streams are
Flate-compressed internally when doing so reduces their size. PDF geometry operands are bounded
to ±10 million and serialized to nine fractional digits; strokes whose
paint matrix is singular at that precision are rejected. Session limits
also apply.

Embedders can pass PostScript text (including bytes read from a stream) to
the normal session API and get PDF bytes from the same page recording:

```cpp
#include <postscript/pdf.hpp>
#include <postscript/session.hpp>
#include <stdexcept>

std::string convert(std::string_view postscript) {
    namespace ps = quoinstone::postscript;
    ps::PageCollector pages(1024);
    ps::SessionOptions options;
    options.output = &pages;
    const auto result = ps::Session(options).evaluate(postscript);
    if (!result.error.empty())
        throw std::runtime_error(result.error + " at byte " + std::to_string(result.offset));
    return ps::encode_pdf(pages.pages());
}
```

`SessionOptions::output` also accepts an application's own `OutputSink`
for other uses of the same recorded pages. TeX-style producers can send
`setpagedevice` with `/PageSize`, `rectfill` for rules or bitmap runs, and
`showpage` for each page. For reusable glyphs, the fixture shows a
self-contained Type 3 font drawn with `definefont`, `setfont`, and `show`.

The writer uses the Millstone MuLIB PDF structure, color, and matrix kernels.
Conversion requires no external programs. In tests, Poppler's `pdftoppm`,
when installed, rasterizes every fixture page for pixel checks.

## SDK and REPL

| Interface | Use it to |
|---|---|
| [`postscript/session.hpp`](docs/session.md) | Keep definitions, stacks, and graphics state across submissions. |
| [`postscript/operator.hpp`](OPERATOR-SDK.md) | Register trusted CCAMR operators and inspect their stack effects. |
| [`postscript/output.hpp`](Runtime/OUTPUT.md) | Consume recorded pages in a vector writer or supply an RGBA rasterizer. |
| [`postscript/pdf.hpp`](#render-to-pdf) | Encode recorded pages as vector PDF. |
| [`postscript/device.hpp`](docs/device-sdk.md) | Implement printer and finishing jobs with capability checks, page delivery, and cancellation. |
| [`postscript/repl.hpp`](repl/REPL.md) | Embed the REPL and pass it a rasterizer for its preview pane. |

`quoin-ps-repl` uses TTyPack on POSIX terminals. Use **Tab** for completion
and `{!help}` for directives, including creating and switching between
independent tabs. The preview presents the last emitted page; configure a
`Rasterizer` in `ReplOptions` to display its pixels.

The built-in Millstone preview supports closed and open dashes, one-device-pixel
hairlines, colored and uncolored tiling, and function-based, axial, and radial
shading in DeviceGray, DeviceRGB, or DeviceCMYK. Shading functions can be
exponential, stitched, or linearly interpolated from packed string samples.
Solid paints support Indexed, Separation, DeviceN, and CIEBasedA/ABC/DEF/DEFG.
Tiling uses the recorded geometric lattice with subpixel sampling; it does not
emulate printer-specific tile snapping. CMYK uses the interpreter's device
conversion, including black generation and undercolor removal when converting
solid RGB for a CMYK page device. CIE preview uses Bradford-adapted sRGB rather
than a printer color-rendering dictionary or black-point mapping.

Preview reports unsupported mesh shadings, non-device shading color spaces,
file-backed/cubic sampled functions, custom RGB-to-CMYK procedures for gradients,
custom halftones, and `UseCIEColor` device remapping. The vector PDF encoder uses
the separate feature set described above.

The REPL build requires a C++20 compiler and is enabled by default on POSIX.
Set `-DPOSTSCRIPT_BUILD_REPL=OFF` to build only the C++17 core and stack CLI.
After `cmake --install build/ps`, an external CMake project can use
`find_package(QuoinstonePostscript CONFIG REQUIRED)` and link
`Quoinstone::Postscript` or `Quoinstone::PostscriptRepl` if installed.

## Semantic mathematics and MathML

QuoinTeX-generated PostScript contains versioned `%%QuoinMath` DSC
comments. Convert the preserved typed formula trees to Presentation MathML
without executing PostScript:

```sh
quoin-ps --mathml < equations.ps > equations.mml
# Lightweight standalone converter from the main Quoinstone build:
quoinps --mathml equations.ps > equations.mml
```

The SDK in `<postscript/math.hpp>` exposes a validated formula tree,
`typeset(formula.root, size, measure)` for box layout,
`mathml(formula)`, and `encode_comments` / `decode_comments`.
The measurement callback supplies glyph metrics; generated box marks
include baseline-relative text positions and fraction/radical rules.
PDF and PostScript document backends consume the same marks.
A single formula emits a MathML root; multiple formulas emit XHTML
containing MathML. Arbitrary PostScript without semantic records is
rejected rather than attempting to infer formulas from drawn paths.
