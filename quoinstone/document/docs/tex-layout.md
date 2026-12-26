# Modern TeX layout semantics

The modern document compiler now has a scaled-dimension and glue model, natural
box registers, a fitness-class paragraph breaker, and a vertical page builder.
The implementation is used by `Compiler::parse` and the normal semantic
`layout`/PDF/DVI/PostScript path; it is not a disconnected demonstration.

## Dimension and register execution

Dimensions use signed integer scaled points (`sp`, 65536 per TeX point), with
TeX's `max_dimen` bound of 2^30−1 sp. The scanner accepts signed decimal
numbers and the units `sp`, `pt`, `pc`, `bp`, `in`, `cm`, `mm`, `dd`, `cc`;
physical-unit conversion rounds to a scaled point. The decimal scanner uses
at most nine fractional digits for its conversion; very large decimal
spellings, nonfinite geometry, overflow, and unknown units are rejected.
Layout converts TeX points to PDF big points via 7200/7227, rather than
assuming a TeX point is a PDF point.

```
\dimen0=12pt
\advance\dimen0 by 0.5pt
\multiply\dimen0 by 2
\divide\dimen0 by 5
\ifdim\dimen0>1pt Larger\else Smaller\fi
\skip1=3pt plus 2pt minus 1pt
\the\dimen0
\the\skip1
```

Both numbered register families support scoped and global assignments, register
references, and `\the` expansion. `\dimen` supports `\advance`, `\multiply`,
`\divide`; the skip/glue register supports assignment and retrieval. Glue has
natural width, stretch, shrink, and order 0 (finite), 1 (`fil`), 2 (`fill`), or
3 (`filll`). Negative natural dimensions/kerns are permitted; negative
stretch/shrink amounts are explicitly unsupported in this profile. `em`/`ex`,
`\dimexpr`, LaTeX named length allocation, `\dimen` aliases, and arithmetic on
skip registers are not implemented here.

```
A\hskip 15pt plus 4pt minus 2pt B
C\kern -1pt D
Left\hfill Right
\par
\vskip 20pt
\hbox{unbreakable text}
\penalty -10000
More text
```

The expanded structural syntax carries numeric glue/penalty records in node
tags, not printable text. `\hskip`, `\vskip`, `\kern`, `\hfil`, `\hfill`,
`\hss`, `\vfil`, `\vfill`, and `\penalty` are consumed by the ordinary
compiler. Horizontal glue has measured natural width and contributes to line
stretch/shrink; a kern does not create its own breakpoint. An explicit
penalty at a horizontal boundary blocks a breakpoint at +10000 and requires
one at −10000. A penalty-only vertical block influences the preceding page
break or forces a page boundary. `\newpage` remains an explicit boundary.

## Natural boxes and box registers

```
\def\word{initial}
\setbox0=\hbox{\word}
\def\word{changed}
\copy0  \box0  \copy0
```

The assignment captures execution of the braced natural box list in a local
group, so its expanded content is not re-expanded against later macro or
register changes. The example emits `initial` twice: `\copy` keeps the box,
`\box` consumes that active register binding. Box assignments are group-scoped
unless prefixed with `\global`. A box-register image stores captured tokens,
not renderer-dependent glyphs. `\input` while capturing a box is rejected.
The profile supports **natural** `\hbox{...}` and `\vbox{...}`; box target
sizes (`to`, `spread`), `\wd`/`\ht`/`\dp`, unboxing, repositioning, font-state
snapshots and TeX's exact box packing/leading dimensions are not modeled.
A natural hbox is unbreakable inside a paragraph. A natural vbox is a vertical
block whose constituent lines cannot be split across pages; oversized boxes
produce an explicit layout error rather than silently overflowing.

Format images use version 2 and preserve dimension, glue and captured box
registers. Version 1 format images remain readable (their additional register
state defaults to empty). Existing format images still contain trusted macro
and script state and are subject to the usual format bounds/validation.

## Paragraph and page breaking

The paragraph engine obtains Unicode breakpoints and discretionary hyphens
from the typography subsystem, resolves bidi by paragraph, and measures
candidate lines using actual shaped glyph advances. For each candidate it
computes available stretch/shrink, adjustment ratio, cubic badness and one
of four fitness classes. The least-cost dynamic program carries fitness
state, adds line and adjacent-fitness demerits, discretionary-hyphen costs,
and signed penalties, and respects forced/prohibited breaks. It uses higher
orders of glue before finite glue and does not shrink finite glue past its
capacity. Selected lines are adjusted by the actual per-space/per-glue
amounts, including explicit infinite glue. Final lines are ragged unless
infinite glue calls for filling. Natural text space currently approximates
stretch as half its measured width and shrink as one third; this is not
TeX's TFM interword-glue or `\spaceskip` policy. A bounded optional SMT
adapter checks feasible candidate edges, not equality of the complete
fitness-state objective.

The vertical builder places shaped lines and explicit vertical glue into a
bounded list, finds least-cost feasible page breaks between forced page
boundaries, includes page penalties and simple widow/orphan costs, and
honors unsplittable vertical boxes. Leading/trailing discardable glue is
removed. Intermediate pages prefer full heights; a final page is ragged
unless it contains higher-order stretch. Line heights still use modern
font/ascent measurements, not TeX's complete `\baselineskip`, `\lineskip`,
`\prevdepth`, `\topskip` or `\vbadness` model.

```
Text\insert0{An insertion placed at the bottom of its reference page.} continues.
```

Modern `\footnote` nodes and explicit `\insert` classes 0–255 create numbered
references and a bottom-of-page note block. The page solver reserves their
measured height and keeps the reference and note on the same page. The
current model uses one bottom note stream regardless of insertion class and
keeps each insertion intact; insertion splitting, separate classes with TeX
insertion registers, marks, floats, custom `\output` routines, `\shipout`
control and full page-builder equivalence remain beyond this profile.

Semantic IDs and roles survive line/page breaking for the tagged document
renderer. Horizontal/vertical spacing semantics apply to the paginated
layout path; structured HTML/text exports are not page-geometry equivalents.

## Verification

The end-to-end `quoinstone.tex_layout` regression checks scaled unit
conversion, grouping and dimension arithmetic, conditionals, glue and box
format-image round trip, natural box capture and destructive retrieval,
measured horizontal/vertical spacing, forced line/page breaks, infinite
vertical glue, same-page bottom insertions, and oversized unbreakable boxes.
The existing token, document, format, native, script and SDK regressions run
alongside it. These tests establish the implemented profile, not full TeX82
or e-TeX compatibility.
