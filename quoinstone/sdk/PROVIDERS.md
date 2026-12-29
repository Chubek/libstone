# SDK providers and manifest packages

The C++ `quoinstone::document::Options` accepts per-compilation layout,
primary-font, fallback-font, resource-read, diagnostic and output providers.
These trusted callbacks are optional; absent callbacks use the built-in
pipeline. A layout callback returns a DisplayIR, subject to finite geometry,
page-count and rule checks. An output callback receives the parsed document
and selected options and may replace the serialization. Both callbacks
receive Options with the provider still installed; clear the corresponding
provider on a copy of Options before delegating to the built-in layout/render
functions to avoid recursive dispatch. The font callback selects a path, not
an in-memory font or a new shaper. The fallback callback supplies an ordered
list of font paths instead of system discovery. Provider-produced resources
must be trusted by the host; they do not enable untrusted source callbacks.

Register approved manifest package identities with
`Compiler::register_manifest_package(manifest_text, loader, approved)`, set
a root version with `select_package_version(name, version)`, and approve or
revoke a version explicitly with `approve_manifest_package(name, version)`.
A native callback is copied into the session and invoked only after the
complete dependency graph resolves. Dependencies are ordered before users.
Conflicting pins, missing packages, cycles and unapproved identities reject
the compilation before any callback runs. Manifest metadata is not content
authentication, package download or a package-code sandbox. Unversioned built-in
packages remain supported. The document dependency graph exposes loaded
versioned identity labels. Each compilation owns a separate compiler session.

The additive ABI-1 C SDK exposes a depth-first node visitor over a successful
result, or over the borrowed document view passed to an output callback.
Node strings and views are borrowed; visitors return zero to stop. Output
and resource callbacks use a bounded byte writer and can emit embedded NUL
bytes. Null callbacks clear the respective provider. A diagnostic sink
reports codes and severity; result diagnostic accessors return borrowed
strings valid until result destruction. C callbacks are synchronous and must
not recursively destroy or compile using the same engine. The C ABI does not
expose arbitrary native manifest registration or a glyph-level layout builder;
those extensions are supported by the C++ SDK.


## Mathematical font

`Options::math_font` selects the exact standalone TrueType math face; an
empty path selects the bundled Noto Sans Math. The ABI-1 C options setter
`quointex_v1_options_set_math_font` copies the path (an empty string restores
the default). The independent PSMath `FontServices` API also accepts host
glyph metrics, explicit glyph IDs, directional stretch and MathKern
callbacks. See [mathematical typography](../document/docs/mathematical-typography.md).
