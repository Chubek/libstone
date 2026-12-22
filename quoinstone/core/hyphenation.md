# Hyphenation integration

`Typesetter::hyphenator()` accepts language-keyed, whitespace-separated
Liang patterns with `load_patterns`. For example, `load_patterns("en",
"hy1phen")` permits the break in `hyphen`. Loading replaces that language's
model atomically; invalid or empty input returns false. Input is a list of
individual patterns, not a TeX source file: macros, comments, and replacement
patterns are not supported. No language patterns are bundled or automatically
loaded. Patterns and words are case-sensitive, without Unicode normalization or
case folding. Exceptions take precedence and their offsets are UTF-8 bytes.

Matching uses Millstone's `mulib-hyphen` kernel. `hyphenation_kernel.c` provides
its implementation and must be compiled as C and linked with `hyphenation.cpp`
when building outside CMake. Minima count Unicode scalar values; results are
byte offsets. Without a model, the old ASCII-only heuristic remains in use.
Disabling Unicode rejects non-ASCII words in pattern matching. The paragraph
breaker accepts single Unicode scalar glyph nodes, translates byte offsets to
glyph boundaries, and uses the language selected by
`Typesetter::set_hyphenation_language` (default `en`). It is not a full Unicode
line breaking or shaping implementation.
