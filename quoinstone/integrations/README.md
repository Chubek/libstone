# Optional scripting integration seams

`ccamr.hpp` is a standalone, in-process C++ adapter to the repository's
header-only CCAMR Lua implementation. It is not automatically included in
QuoinTeX and does not add a TeX command, output capture, or a `tex` module.
To integrate it, the host must compile with
`headstone/CCAMR/include` on the include path, own an adapter for the desired
document lifetime, route a deliberately designed TeX command to `eval`, and
provide explicit host callbacks and output/error handling. Do not treat script
return values as automatically escaped or safe TeX input.

The reference VM installs CCAMR's implemented standard-library subset.
Host capabilities default to deny; this is not a security sandbox. CCAMR is
not fully Lua 5.4 conformant. Its normal evaluation returns only the first
result; heap-object results are converted to nil because the VM heap does not
outlive the call. Consult CCAMR's documentation before relying on state,
library, limits, or callback semantics.

Standalone smoke test from the repository root (no external Lua runtime):

```sh
c++ -std=c++20 -Iheadstone/CCAMR/include quoinstone/integrations/ccamr_test.cpp -o /tmp/opencode/quointex-ccamr-test
/tmp/opencode/quointex-ccamr-test
```

There is no `headstone/Txl`; the tree has `headstone/Xtl`. `xtl.hpp` owns an
Xtl interpreter and copies each evaluation's status and result. Interpreter
state persists across calls. It is an opt-in embedding seam, not a TeX command
or a sandbox: Xtl exposes host-facing functionality and must only run trusted
scripts. The host is responsible for threading, lifetime, policy and any TeX
output handling.

On Unix Xtl now compiles `third_party/utf8proc` directly by default; set
`XTL_USE_INTERNAL_UTF8PROC=OFF` to use the previous pkg-config dependency.
The supplied source is currently untracked and must be included in the checkout
for this default to work. Xtl still discovers libtommath, PCRE2 and zlib
externally, so the complete no-external-dependencies requirement is not met.

The checkout contains candidate sources for libtommath 1.3.0
(`third_party/libtommath`), PCRE2 10.50
(`third_party/libglr/third_party/PCRE2`), and zlib 1.2.11
(`third_party/metatk/third_party/PDF-Writer/Zlib`); their use with Xtl has not
been validated. A repository-only build still needs build/export/package
integration and tests for those three dependencies. The nested zlib candidate is an older
release and needs a separate maintenance and security review.
