# Consolidated document extensions

QuoinTeX and QuoinLaTeX both compile through
`quoinstone::document::Compiler`. The modern compiler owns token expansion,
semantic trees and all output. The optional historical DomTeX engine is not
called by modern compilation. Its reusable reference and index facilities
(`extensions/crossref.cpp` and `extensions/index.cpp`) are now linked into the
modern document library and used during semantic resolution.

- Numeric references and duplicate/unresolved label checking retain the modern
  behavior. The shared table also carries heading titles for forward
  `\nameref` references when the `hyperref` subset is selected.
- `\usepackage{makeidx}` enables `\makeindex`, `\index{term}`,
  `\index{term!subterm}`, and `\printindex`. These make an alphabetically
  ordered, deduplicated **section-number** index. Entries before any heading
  are attributed to the document. The generated index is a canonical heading
  and list; HTML, text, PDF and all other renderers use their normal document
  nodes. Index terms with custom sort keys, ranges, formatting directives, or
  multiple subterm levels are rejected rather than silently misinterpreted.
- Existing article/book/report profiles and options remain unchanged. The
  modern profiles do not implement all standard class behaviors.

Packages and extension state are per document; no auxiliary files are created
by the shared resolver, and package callbacks do not leak to later documents.
The old bibliography loader is a line-based placeholder, not a BibTeX parser;
this consolidation deliberately does not pretend that it implements
bibliography styles, citation resolution, or actual page indexes. Physical page
references require pagination-derived anchors. Historical source, font, and
output paths that are not ordinary reusable facilities remain outside the
modern compiler.

Run the linked regression with CTest (`quoinstone.consolidation`).
