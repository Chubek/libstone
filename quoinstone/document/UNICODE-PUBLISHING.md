# Unicode publishing pipeline

Paragraph embedding levels come from the bundled SheenBidi Unicode
Bidirectional Algorithm. Wrapped lines use the original paragraph's base
level and resolved embedding levels; line offsets and HarfBuzz runs remain
in UTF-8 byte coordinates. This is separate from semantic ordering in
HTML/EPUB and PDF ActualText.

When built with ICU (`QUOINSTONE_HAS_ICU`), its UTF-8 UText line iterator
supplies Unicode line-break opportunities for the document locale. A build
without ICU has a conservative fallback for common whitespace, hyphens,
zero-width space and adjacent Han ideographs; that fallback is not full UAX
#14. Both paths intersect candidates with utf8proc grapheme boundaries.
Explicit U+00AD and loaded language hyphenation patterns yield discretionary
hyphens. The visible mark is measured on the chosen break and is omitted from
the logical text as an inserted mark.

English Liang patterns come from the bundled Plain TeX `hyphen.tex`.
For other languages supply a directory in `QUOINSTONE_HYPHEN_PATTERNS`
containing files such as `de.patterns`: whitespace-separated Liang pattern
tokens, no TeX macros. Locale tags select their primary language subtag.
Missing language models do not invoke heuristic foreign-word breaks.
Patterns are case-sensitive UTF-8; only ASCII case folding is performed
since non-ASCII mappings can change encoded length. Full TeX exceptions,
automatic morphological dictionaries and locale-specific normalization
are not implemented here.

Glyph fallback still requires HarfBuzz coverage for the whole grapheme.
Language/script-specific family names are preferred among available fonts
(e.g. Japanese and Korean Han fonts, Arabic and Hebrew). Explicit primary
font paths remain authoritative when they cover a cluster. No new fonts are
downloaded, and a missing glyph remains an error.

Tagged PDF now writes a standard structure tree, per-page StructParents and
ParentTree entries, marked content with MCIDs and logical ActualText, and
semantic block roles for paragraphs, headings and list bodies. Wrapped
lines of a block share a structure element across page boundaries. The
semantic tree is not a comprehensive accessibility implementation: detailed
inline-link annotations, alternative text, reading-order audit and PDF/UA
conformance have not been established. No PDF/UA or PDF/A claim is made.
