# Quoinstone implementation series

Target: `Chubek/libstone`, master at `48804db66e80ecd0348db6cbc50268113c03dad8`.

Five Git patches implement the six requested non-mathematical priorities. The
mathematical typography priority (OpenType MATH constants, italic correction,
glyph assembly, math styles, etc.) is intentionally excluded. The existing
semantic mathematics implementation and MathML output are preserved.

## Contents

| Patch | Implementation |
|---|---|
| `01-release-engineering.patch` | Declare the exact SheenBidi gitlink, clean sparse-checkout CI, separate modern/Make/QuoinPS release gates and relocated SDK consumers. |
| `02-engine-consolidation.patch` | Reuse the legacy cross-reference and index implementation in the authoritative modern document compiler; `nameref`, deterministic section-based indexes, `makeidx` package. |
| `03-tex-layout-semantics.patch` | Checked scaled dimensions; scoped dimension/glue/natural-box registers; `setbox`, `copy`, `box`; v2 format persistence with v1 reading; horizontal/vertical glue, penalties, fitness-class Knuth–Plass-style line breaking, least-cost page breaking and bottom insertions. |
| `04-unicode-publishing.patch` | Paragraph-level SheenBidi, ICU line breaks with built-in fallback, Liang patterns via legacy hyphenator, script/language-aware font fallback, tagged PDF with structure tree, ParentTree and MCIDs. |
| `05-sdk-packages-diagnostics-resources.patch` | Replaceable layout/font/resource/output/diagnostic services, manifest resolution and approval, C ABI node visitors/callbacks, structured LibDiag reports and snapshot-guarded LibRepair suggestions, source spans and include dependencies, resource allowlist/limits. Final shared build and pipeline wiring. |

These are an **ordered series**, not five independent alternatives. Several
changes share the token machine, compiler, layout, renderer and public SDK;
apply all five before configuring a build. No changes were pushed.

## Apply

Extract the archive, then from a clean libstone checkout:

```sh
/path/to/Quoinstone-Patches/apply.sh --check-only
/path/to/Quoinstone-Patches/apply.sh
git submodule update --init --checkout -- third_party/sheenbidi
```

The script checks hashes, refuses tracked modifications, preflights the entire
series using an alternate Git index, and applies the patches unstaged. The
same series can be applied manually in listed order with `git apply --check`
and `git apply`. The SHA in the manifest is the tested base; if your branch
has diverged, resolve conflicts rather than forcing application.

## Build and test

Install a C++20 compiler, CMake, Make, Python 3 and optional ICU development
headers (ICU enables full line-break iteration; the built-in fallback is
conservative), plus FreeType development headers for the optional standalone
Type1 interpreter support. Quoinstone uses the repository's pinned HarfBuzz,
utf8proc, SheenBidi and other dependencies. From the repository root:

```sh
cmake -S quoinstone -B build/quoinstone -DQUOINSTONE_BUILD_TESTS=ON \
  -DQUOINSTONE_ENABLE_ICU=ON
cmake --build build/quoinstone -j4
ctest --test-dir build/quoinstone --output-on-failure
python3 quoinstone/quality/release_smoke.py build/quoinstone

cmake -S quoinstone/postscript -B build/quoinps -DCMAKE_BUILD_TYPE=Release \
  -DPOSTSCRIPT_BUILD_REPL=OFF -DPOSTSCRIPT_ENABLE_TYPE1=ON
cmake --build build/quoinps -j4
ctest --test-dir build/quoinps --output-on-failure
```

The new release-gate script also offers `modern`, `postscript`, and `make`
modes, with separate out-of-tree builds. See `quoinstone/RELEASE.md`.

## Scope and compatibility boundaries

This series advances the modern, embeddable engine; it does not assert TeX82,
LaTeX, PostScript language-level, PDF/A or PDF/UA conformance. The historical
legacy engine is retained as an explicit optional build, not used as the
modern execution engine. The new box model implements natural sizes, not
all TeX packing modes, dimension accessors, or unboxing. The vertical solver
handles indivisible note blocks rather than full TeX insertion registers,
float protocols, and custom output routines. The package resolver approves
identities, not package code or cryptographic content. Tagged PDF does not
establish full accessibility conformance. Provenance is conservative when
macro or structural transformations prevent reliable mapping; generated
fixes are speculative and require review/recompilation. The default resource
policy bounds semantic document file reads; trusted host callbacks and
scripting are not OS-sandboxed. See the included source documentation:

* `quoinstone/document/CONSOLIDATION.md`
* `quoinstone/document/docs/tex-layout.md`
* `quoinstone/document/UNICODE-PUBLISHING.md`
* `quoinstone/sdk/PROVIDERS.md`
* `quoinstone/document/resources_diagnostics.md`

`VERIFICATION.md` records the exact verification performed and remaining gaps.
