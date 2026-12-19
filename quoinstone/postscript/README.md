# Quoinstone PostScript

Quoinstone interprets PostScript using operators written in CCAMR Lua. The
default POSIX build uses CMake 3.20+, a C++20 compiler, and zlib.

```sh
cmake -S quoinstone/postscript -B build/ps
cmake --build build/ps
ctest --test-dir build/ps --output-on-failure
build/ps/quoin-ps < quoinstone/postscript/examples/stack.ps
build/ps/repl/quoin-ps-repl
```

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
not open host files.

The [recording device](Runtime/RECORDING.md) supplies page and vector marks to
registered output sinks. Rasterization is provided by an embedding
application. Shadings and halftones are recorded for deferred rendering.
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

## SDK and REPL

| Interface | Use it to |
|---|---|
| [`postscript/session.hpp`](docs/session.md) | Keep definitions, stacks, and graphics state across submissions. |
| [`postscript/operator.hpp`](OPERATOR-SDK.md) | Register trusted CCAMR operators and inspect their stack effects. |
| [`postscript/output.hpp`](Runtime/OUTPUT.md) | Consume recorded pages in a vector writer or supply an RGBA rasterizer. |
| [`postscript/device.hpp`](docs/device-sdk.md) | Implement printer and finishing jobs with capability checks, page delivery, and cancellation. |
| [`postscript/repl.hpp`](repl/REPL.md) | Embed the REPL and pass it a rasterizer for its preview pane. |

`quoin-ps-repl` uses TTyPack on POSIX terminals. Use **Tab** for completion
and `{!help}` for directives, including creating and switching between
independent tabs. The preview presents the last emitted page; configure a
`Rasterizer` in `ReplOptions` to display its pixels.

The REPL build requires a C++20 compiler and is enabled by default on POSIX.
Set `-DPOSTSCRIPT_BUILD_REPL=OFF` to build only the C++17 core and stack CLI.
After `cmake --install build/ps`, an external CMake project can use
`find_package(QuoinstonePostscript CONFIG REQUIRED)` and link
`Quoinstone::Postscript` or `Quoinstone::PostscriptRepl` if installed.
