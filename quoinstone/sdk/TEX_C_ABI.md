# Modern QuoinTeX C ABI, version 1

`<quoinstone/tex_c.h>` is a C11-compatible interface to the modern plain TeX
engine, independent of the legacy `quointex_sdk.h`. All exported function
names and opaque handle types carry the ABI version; `quointex_v1_abi_version`
returns 1. This is not a LaTeX engine or a compatibility ABI for legacy SDKs.

Create an engine with `quointex_v1_engine_create` and destroy it with
`quointex_v1_engine_destroy`. Compile explicit-length source with
`quointex_v1_compile`. An OK or COMPILE_ERROR return owns a result; destroy
it with `quointex_v1_result_destroy`, even for compile errors. Other returns
leave the output handle null. Result bytes and diagnostic pointers are
borrowed, valid until result destruction, and remain valid if the engine is
destroyed first. Output can be binary, including embedded NULs: always use
the accompanying size. Destroying a null handle is safe. Passing null to
result accessors yields null or zero.

`quointex_v1_format_supported` identifies formats accepted by this interface,
not whether a particular input or optional backend will succeed.
`quointex_v1_status_string` returns a static, borrowed description, including
for unknown status codes. Detailed compilation errors remain on results; errors
from argument validation, allocation, or unexpected exceptions have no
per-call diagnostic text.

For configurable compilation, create an independent options handle, use its
setters, and call `quointex_v1_compile_with_options`. Its result and error
ownership rules are identical to `quointex_v1_compile`. Options default to the
C++ SDK defaults (including PDF); setters copy their string arguments and do
not modify the previous setting on failure. Filename is used as the source
name in diagnostics, not opened as a file. Language provides the SDK's default
when the document does not select another language. Geometry is in points and
overrides document geometry and font size. The setters reject non-finite,
non-positive or otherwise obviously invalid geometry, and a zero page limit;
the layout engine applies additional constraints (including a 4096 page limit).
Geometry and page limits only apply to formats that use layout, not as general
resource limits for all renderers. Destroy options after calls finish.

An engine must not be used concurrently, including destruction during a call;
use separate engines or external synchronization. Results are immutable
after creation, and their lifetime must likewise be synchronized with readers.
Options must not be modified or destroyed while being read or used in a call.
The host must pass valid memory and lengths; the engine's own resource limits
apply. No C++ exception crosses the ABI. Failed allocation or an unexpected
exception returns a status without a diagnostic result. Compilation errors
provide the underlying engine's diagnostic. Callbacks, custom fonts,
LaTeX configuration and AST access are not exposed. Formats and the accepted
language have the same capabilities and dependencies as the modern engine.

## Integration

Integrators need `sdk/tex_c.cpp` and the document engine, and should install
`include/quoinstone/tex_c.h`. If publishing a shared library, build
its static dependencies as position-independent code, export the versioned C
symbols, and set an ABI-major SONAME.
For a static library, link the C++ runtime and transitive engine dependencies
(including the platform dynamic loader library) in the final executable.

Isolated Linux verification from the repository root:

```sh
cmake -S quoinstone -B /tmp/opencode/quointex-sdk-build -DQUOINSTONE_BUILD_TESTS=OFF -DQUOINSTONE_ENABLE_CCAMR=OFF
cmake --build /tmp/opencode/quointex-sdk-build --target quoinstone_document -j4
cc -std=c11 -Wall -Wextra -Werror -I quoinstone/include -c quoinstone/sdk/tests/tex_c_test.c -o /tmp/opencode/quointex-sdk-build/tex_c_test.o
c++ -std=c++20 -Wall -Wextra -Werror -I quoinstone/include -I firestone -c quoinstone/sdk/tex_c.cpp -o /tmp/opencode/quointex-sdk-build/tex_c.o
c++ /tmp/opencode/quointex-sdk-build/tex_c_test.o /tmp/opencode/quointex-sdk-build/tex_c.o /tmp/opencode/quointex-sdk-build/libquoinstone_document.a /tmp/opencode/quointex-sdk-build/libquoinstone_ps_math.a -ldl -o /tmp/opencode/quointex-sdk-build/tex_c_test
/tmp/opencode/quointex-sdk-build/tex_c_test
c++ -std=c++20 -Wall -Wextra -Werror -I quoinstone/include -c quoinstone/sdk/tests/tex_c_exception_test.cpp -o /tmp/opencode/quointex-sdk-build/tex_c_exception_test.o
c++ /tmp/opencode/quointex-sdk-build/tex_c_exception_test.o /tmp/opencode/quointex-sdk-build/tex_c.o /tmp/opencode/quointex-sdk-build/libquoinstone_document.a /tmp/opencode/quointex-sdk-build/libquoinstone_ps_math.a -ldl -o /tmp/opencode/quointex-sdk-build/tex_c_exception_test
/tmp/opencode/quointex-sdk-build/tex_c_exception_test
```
