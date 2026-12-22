# QuoinTeX SDK and QuoinLaTeX profile

`quointex::SDK` provides source transforms, macro registration and a compiler
callback. `quoinlatex::Runtime` builds a small LaTeX-inspired profile on that
SDK; it does not load a classic format or LaTeX kernel. The caller supplies the
engine and its output configuration:

```cpp
#include "latex/quoinlatex.h"
// engine is an existing engine exposing bool compile_string(const std::string&).
quoinlatex::Runtime latex;
latex.sdk().define("greet", "Hello, #1!", {"name"});
bool ok = latex.compile("\\begin{document}\\greet{world}\\end{document}",
                        [&](const std::string& s) { return engine.compile_string(s); });
```

The SDK uses the existing `quotex::Expander`, but expands explicitly before
calling the engine: the current parser does not expand its input. Link
`quoinstone/core/expander.cpp` (or its containing library). The SDK owns its
expander, not the engine, and definitions persist for the lifetime of the SDK.
Transforms execute in registration order, before expansion; exceptions
propagate and compiler failure is returned unchanged. Callbacks and the SDK
are not thread-safe without external synchronization.

Run the standalone tests from the repository root:

```sh
c++ -std=c++20 quoinstone/sdk/tests/sdk_test.cpp quoinstone/core/expander.cpp -o /tmp/opencode/quoin-sdk-test
/tmp/opencode/quoin-sdk-test
```

The profile handles `documentclass`, literal document wrappers, section and
subsection headings, paragraph breaks, and a few text commands. Formatting
commands currently retain text but not styling. Other environments and
commands are passed through, not implemented. There is no package loader,
classic `.sty` compatibility, document validation, metadata, counters,
cross-references, or output backend in this layer. Expansion inherits the
existing expander's textual argument handling, recursion limit and comment
behavior; it is not TeX token expansion and may expand commands in comments.
Wrapper recognition is intentionally limited to literal `{document}`.
The host engine's correctness and output support are independent of this SDK.
