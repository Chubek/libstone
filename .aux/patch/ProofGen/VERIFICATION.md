# Verification report

- 24/24 Git patches replayed in a clean worktree on the exact base using
  `git am --whitespace=error`; complete result tree equal to RESULT_TREE.
- `git diff --check` passed.
- 17/17 new integrated ProofGen CTests passed (see CTEST.txt).
- Strict C++17 builds; independent generated programs executed using
  OCaml/Zarith, Poly/ML, Guile, GHC, Python, C11, C++17 and Rust.
- Functional targets matched a shared exact-integer/data/closure fixture,
  including a negative integer larger than machine width.
- Extra differential checks: 480 Python scalar executions, 38,080 C11
  and 38,080 Rust word/checked-arithmetic cases, 4,096 checked-source C
  executions and 4,096 checked-source C++ executions.
- Native backend: 4,096 actual W^X System V AMD64 machine executions and
  exact symbolic proof replay; coherent tampering rejected.
- MLVM: separate actual ILKERN-linked check using the repository MLVM
  implementation; malformed SSA rejected.
- Constructive extraction (273 checks) and verified IR transformation
  (5,271 checks), plus native backend, passed focused AddressSanitizer and
  UndefinedBehaviorSanitizer tests (leak detection disabled due ptrace).
- A separately installed CMake SDK was consumed through
  `find_package(Henpeck CONFIG REQUIRED)` and `Henpeck::proofgen`;
  all 13 target registrations were found.

The integrated suite used the lean C++17 build, with Simdette, CCAMR and
Xtl disabled; ChickenML's optional parser was not available. These results
do not represent an all-component libstone build. The optional linked
MLVM check was run separately. Tests establish the stated supported
profiles and independent proof/certificate replay, not arbitrary fully
mechanized compiler correctness.
