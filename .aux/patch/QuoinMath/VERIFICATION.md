# Verification

- Exact base 90dbda17e099e117ba368ef161ca8d40175ac552.
- Seven Git format-patch files, 31 paths; 1572 additions, 295 deletions.
- Exact clean git-am replay with whitespace errors enabled; replay tree
  6460ff2346843c57f66c45eeaa4239e510e20bfb matches the implementation tree.
- GCC 14.2, CMake 3.31.6, Debug profile (-O1 -g0, assertions active),
  CCAMR enabled, Xtl disabled, ICU development package unavailable (built-in
  fallback). 25/25 registered modern CTests passed.
- Real bundled Noto Sans Math: independent HarfBuzz constants comparison,
  both vertical and horizontal extender assembly verification, mathematical
  italic glyph IDs, directional wide-accent fallback, actual rule height,
  style-sensitive fraction sizing, equation numbering, and invalid inputs.
- Legacy QuoinMath/1 and new QuoinMath/2 round trips; 2048 deterministically
  mutated records tested for rejection or canonical replay.
- Native Make test-math target passed both the font geometry and publishing tests (Xtl disabled).
- Strict standalone semantic math compile with -Wall -Wextra -Werror.
- Standalone ASan/UBSan runs of semantic record and font metric/box tests
  passed (LeakSanitizer disabled).
- PDF and PostScript generation; Poppler confirmed searchable logical text
  and a tagged PDF. Ghostscript interpreted the generated PostScript.
  XHTML/EPUB XML, ZIP integrity, label references, exact QuoinMath-to-MathML
  round trip and explicit DVI math rejection tested.
- Separately built the QuoinPS interpreter and exercised its --mathml
  entry point against the native compiler's PostScript; byte-identical MathML.
- Installed modern CLI generated the proof sheet using the installed font;
  inspected the rendered demonstration page.
- Full TeX differential testing and complete monorepo build not performed;
  optional Xtl/ICU and full PostScript runtime conformance were not tested
  in this patch pass.
