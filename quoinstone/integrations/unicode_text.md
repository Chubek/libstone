# Unicode text adapter

`UnicodeText` is an isolated adapter, not yet wired into document layout. It
resolves the input as paragraph state once; use `line_breaks` and font
measurements to choose line ranges, then call `visual_line` or `visual_parts`
on each range.
Offsets and lengths throughout are UTF-8 bytes relative to the original input.
Ranges must start and end on Unicode scalar boundaries and cannot cross a
paragraph separator. The caller must choose appropriate grapheme and line
break boundaries, including mandatory breaks; scalar alignment alone does not
make a typographically valid break.

Runs are in visual order, but their contents remain logical text. Shape each
run in its level's direction, retaining cluster mapping to the original byte
offsets. Bidi controls, glyph mirroring, font fallback and shaping require
appropriate downstream handling. Do not reverse UTF-8 bytes or individual
codepoints. The adapter does not provide normalization, hyphenation, measuring,
line fitting or a complete layout engine. Results depend on the installed ICU
version and locale data. Millstone documents known ICU bidi corpus deviations
in `millstone/manual/text-hardening.md`; this adapter makes no full Unicode
conformance claim. Invalid input, unavailable backend and native failures throw;
the interface does not distinguish those failure causes. Serialize calls on
each instance and keep returned byte offsets associated with its unchanged text.

`visual_parts` accepts logical, nonempty style/object spans which partition the
requested line, each carrying a caller-defined index. It intersects those spans
with bidi runs and reverses the order of the pieces within odd-level runs.
Returned pieces are in visual order and carry absolute offsets, the span index
and level. It rejects lines crossing mandatory breaks and lines, style spans or
bidi-run intersections splitting an extended grapheme; this conservative
rejection can disallow some otherwise renderable styled text. It does not check
that a line ends at an allowed soft break. The locale-specific break lists are
cached per instance, but returned by value.

## Wiring into the current document layout

The layout worker/principal must apply these changes together; this adapter by
itself does **not** change document output:

1. Construct one `UnicodeText` from the complete `Block::text`, before fitting
   any lines, and pass it to both `break_lines` and `shape`. Never construct it
   from the candidate substring: that loses first-strong paragraph context.
   The short temporary math-leaf blocks need their own instance. A block can
   contain multiple bidi paragraphs; `visual_line` rejects crossing them.
2. Replace the ASCII-space-only candidate scan with `line_breaks(language)`.
   Filter to the current logical range and grapheme boundaries, preserve every
   mandatory break, and never permit an edge to cross one. Handle CRLF as a
   unit, other Unicode mandatory separators, blank lines, and the final text
   boundary. Exclude separator characters from shaped visible content while
   consuming them in logical offsets; decide explicitly which other trailing
   whitespace to trim. Do not treat every soft break as a space or trim bytes
   inside a multibyte character. Do not stop scanning longer candidate edges
   solely because one shaped edge is too wide: shaping can be non-monotonic.
3. In `shape`, replace `mulib_bidi_resolve` and its cleanup with
   `unicode.visual_parts(a, z-a, spans, lang.c_str())`, where `spans` contains
   the intersections of `b.spans` with `[a,z)` in logical order and each
   `index` is the index into `b.spans`. Set `out.rtl` from
   `paragraph_level % 2`; iterate the returned pieces in order, and shape each
   `[start,start+length)` with direction from `level % 2`. The old manual RTL
   reversal of style pieces must be removed. Verify each math placeholder is
   still whole. Preserve the existing logical-text construction independently
   of visual order. Use this same path for fitting and final rendering.
4. Decide how to render invisible bidi controls and separators, handle mirrored
   glyphs and preserve shaping context across style/font boundaries. This
   bridge deliberately throws if a style/bidi intersection splits a grapheme;
   it does not solve cross-style shaping or font fallback. Add end-to-end
   document tests (including RTL paragraph followed by a digits-only wrapped
   line, mixed styles, Unicode breaks and controls) before claiming integration.

Build integration: compile `unicode_text.cpp`, add `millstone/kernels` to include
paths, and link the existing document kernel definitions and `-ldl` where
required. Add `#define MULIB_IMPL_UNIBREAK` before the includes and
`#include <mulib-unibreak.h>` to `document/kernels.c` exactly once; bidi and
its dependencies are already defined there. Do not link the standalone test
kernel file into that build.

Standalone test from the repository root (requires an ICU runtime):

```sh
cc -std=c11 -Wall -Wextra -Werror -I millstone/kernels -c quoinstone/integrations/unicode_text_test_kernels.c -o /tmp/opencode/quoin-unicode-kernels.o
c++ -std=c++20 -Wall -Wextra -Werror -I millstone/kernels quoinstone/integrations/unicode_text.cpp quoinstone/integrations/unicode_text_test.cpp /tmp/opencode/quoin-unicode-kernels.o -ldl -o /tmp/opencode/quoin-unicode-test
/tmp/opencode/quoin-unicode-test
```
