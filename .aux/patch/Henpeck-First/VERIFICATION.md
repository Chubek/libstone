# Verification

Base db1a1b375bd1212158607075761d84060309a602; generated tree
a830fe9b0ba3a683e767ef240f1b3f47f456dca1.
All seven patches applied via git am in a clean detached sparse worktree.
The complete Git tree identity matched exactly. git diff --check succeeded.

## Executed tests

- GCC 14.2 strict C11 and C++17 (-Wall -Wextra -Wpedantic -Werror);
  CMake 3.x, native Linux x86-64.
- Root build with actual native Shiba30 SML97 tree parser and Tree-sitter
  0.26.9: 21/21 CTests passed. Includes HOL source, dependent source,
  language generation, mutation testing, C11 embedding and native plugin,
  CCAMR, ChickenML source/CLI/extension/plan replay and generated artifacts.
- Solver/logic regression: 739 assertions including independent exhaustive
  Boolean and randomized SAT comparisons; ASan/UBSan passed.
- Inductive/constructive regression: 146 checks under ASan/UBSan; original LibProof DTT
  regressions also passed.
- 2,000 deterministic mutated source inputs across HOL, dependent and
  language source under ASan/UBSan; admitted certificates independently replayed.
- Standalone Extensions build with genuine Xtl: 3/3 tests passed.
  Actual Xtl-enabled Henpeck CLI loaded an Xtl proof producer and checked
  its theorem. CCAMR interpreter and CLI tested in the integrated build.
- Genuine QuoinTeX SDK built and installed; optional Henpeck rendering
  gate 2/2 passed (generator + native QuoinTeX HTML rendering).
  Portable output also rendered through QuoinLaTeX.
- Generated artifact regression: 40 valid and 15 malformed cases,
  independent Python interpreter, NeoTMG grammar analysis and actual
  translation, ASDL schema validation, Tria parsing, real CCAMR model
  using the documented Shiba postorder tree projection, evidence replay.
- ChickenML: 7 Python test cases and 3 standalone CTests; real Shiba30
  parser, typed ML elaboration, closures/recursion/patterns, bounded
  evaluator, exact proof replay, plugin and filter checked.
- Existing LibProof tests kernel, term_regression, elaborator_regression,
  certificates, automation, dtt and fixture compiled and passed.
- Installed Henpeck SDK moved to a different directory; fresh CMake
  consumers linked Henpeck::henpeck and Henpeck::embedding; both checked
  a source theorem.

## Limitations and unsupported scope

The whole libstone monorepo was not rebuilt. Full Shiba30 CLI execution
of the generated CCLog profile was not verified: the grammar and semantic
provider executed independently using actual Tria and CCAMR, and the
Shiba30 Standard ML native parser itself did execute for ChickenML.
QuoinTeX render is a checked-artifact presentation, not mathematical
proof layout certification. Native plugins and trusted Xtl are not
process sandboxes.

General dependent families beyond direct strictly positive level-zero
Nat-indexed families, arbitrary well-founded recursive definitions,
coinduction, complete higher-order unification, general superposition,
unrestricted first-order/SMT proving, Gröbner bases, IC3/PDR,
unbounded synthesis, and the complete Standard ML module and effect
system remain outside the implemented profiles. Model-checking and
resource analyses have explicit bounded/separate semantics. Proof-based
language synthesis covers the documented constructor grammar and
denotation fragment, not arbitrary languages. Unsupported or exhausted
algorithms do not admit a theorem. The checker implementation is not
mechanically verified.
