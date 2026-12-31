# Modern document pipeline hardening

## Implemented scope

- Scoped typed control-sequence assignments distinguish undefined meanings,
  primitive aliases, macros and character tokens. Primitive aliases retain their
  meaning after the original name is redefined. Conditional expansion in eager
  definitions, optional first macro arguments, token registers and format-image
  persistence are covered by token regressions. Format images use version 3 and
  retain readers for versions 1 and 2.
- Modern CLI and SDK script registration can use Extens1bl as a single native
  host registry for CCAMR, Xtl and Lazuli. Each script chunk gets an independent
  interpreter session; the host retains document state. Only explicitly trusted
  scripts run. The older compatibility interfaces remain separate.
- Optional PressAlgebra line fitting quantizes shaped aggregate width and glue
  into rational micro-big-point units. The selected horizontal packing is
  independently replayed. A compile-time certificate option adds Henpeck
  certification/replay; the SDK evidence sink receives a length-delimited QPF1
  model and PAF1 proof per selected line. This is not a glyph, paragraph, page,
  renderer or whole-document correctness proof.
- SMT line checking expands breakpoints by fitness class and checks the chosen
  minimum integer cost, using the same rounded, shifted edge demerits as the
  dynamic program. It is bounded to 256 original breakpoints and only certifies
  the candidate graph after the existing search bounds/pruning.
- Optional prose numeral conversion preserves source syntax and leaves math,
  code and drawing subtrees unchanged.

## Verification and outstanding work

Focused token machine, token string, rational packing and numeral conversion
tests were run directly with C++20. The Extens1bl bridge test was built and run
against actual CCAMR and Lazuli backends. Xtl, full Make/CMake application builds,
full rendering and the optional Henpeck certificate configuration require
verification in a complete checkout with the build dependencies initialized.

The roadmap is not complete. TeX's full mode, box, alignment and output-routine
semantics, complete primitive/semantic-command equivalence, LaTeX compatibility,
float/table/bibliography support, math families and TFM machinery, pagination
proofs, PDF conformance and unification of historical frontends are still open.
The evidence stream does not yet ship a standalone validator. Existing
native layout remains the default.
