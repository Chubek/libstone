# QuoinTeX PostScript adapter

`compile_postscript(engine, source)` parses and typesets with QuoinTeX's
current core, and `render_postscript(page_builder)` accepts already built
pages. Both return PostScript bytes or an error; neither writes files. They
evaluate the generated program using the Quoinstone PostScript session and
return an error if execution fails. No external process is used.

This adapter is not yet registered with `Engine::OutputFormat`, the CLI, or
the shared build. To integrate it, compile `core/postscript_output.cpp`, add
the PostScript public include directory and link `Quoinstone::Postscript`.
The embedded fallback font is the MIT-licensed MicroPython bitmap font in
`third_party/metatk/third_party/micropython/extmod/font_petme128_8x8.h`.

The adapter deliberately supports only HList, VList, printable ASCII glyphs,
ligatures and glue. Other node types, including commands and math, fail
instead of silently disappearing. The current parser/typesetter does not
implement full TeX semantics; this adapter does not run Engine's Domscript
preprocessing or extension hooks. It uses fixed-size bitmap marks, simple
character wrapping and pagination, not the font manager, shaping or proper
typesetting. Text is not searchable. PageSpec values are scaled points; zero
selects Letter paper and one-inch margins. It emits no document for an empty
page builder. Output is capped at 128 characters and 1024 pages, and is also
subject to the VM's execution budgets; large or complicated inputs can be
slow or fail with `limitcheck`.
