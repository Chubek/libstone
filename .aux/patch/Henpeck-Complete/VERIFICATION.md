# Verification report

Base: 981609b0d6b9074120ff8593ccc4d7be2fe6fa73
Final commit: 54869988e720bb64bf3afbe20ccfc27ab6deebb8
Result tree: f6f3ad3c6942993f8d3777589482ecb7687e5000

- 12 ordered Git patches; 58 changed files; 2,952 insertions, 83 deletions.
- Clean Git am --whitespace=error replay in a detached worktree from the
  declared base, and exact final tree equality. Git diff --check passed.
- GCC/G++ 14.2.0 and CMake 3.31.6, Debug, strict C11 and C++17 targets.
- 49/49 integrated Henpeck CTests passed, including the actual Shiba30
  Standard ML Tree-sitter v0.26.9 parser, CCAMR, native extension ABI,
  generated-artifact regression, algorithm registry and new native CLI.
- 13/13 standalone Firestone LibProof CTests passed, including certificate
  checking, native C ABI, DTT and hencheck acceptance/rejection.
- 14/14 Python miniature reference kernel tests.
- Ten dedicated new/updated C++ regression programs passed ASan/UBSan
  with LeakSanitizer disabled: temporal_wire, synthesis_exhaustive, sygus,
  termination, signed_arithmetic, classical_lk, normal_form, fair_ctl,
  clausification and dependent.
- Installed then relocated the SDK, ran the C11 embedding consumer,
  C++17 LK consumer, installed native SyGuS and checked thirteen source
  tactic demonstration theorems; installed henpeck-tool --help succeeded.
- Fair CTL independently compared SCC discovery to nested fixedpoint
  replay, and ordinary CTL when justice is empty (120 deterministic
  random graphs × 7 unary operators).
- All newly admitted HOL/DTT results use independently replayed certificates.
  Checked finite search and temporal verdicts have separate evidence types.

Reproduce from a full checkout with Python 3.10+, Perl, and a Tree-sitter
runtime >= 0.25 installed, or set CHICKENML_SML_PARSER to a trusted built
Shiba30 standardml tree executable:

    cmake -S cornerstone/Henpeck -B build/henpeck-completion -DCMAKE_BUILD_TYPE=Debug
    cmake --build build/henpeck-completion --parallel 3
    ctest --test-dir build/henpeck-completion --output-on-failure --parallel 3
    cmake -S firestone/libproof -B build/libproof-completion -DCMAKE_BUILD_TYPE=Debug
    cmake --build build/libproof-completion --parallel 3
    ctest --test-dir build/libproof-completion --output-on-failure
    (cd cornerstone/Henpeck && python3 -m unittest discover -s tests -p test_mini_kernel.py)

The complete Libstone monorepo and optional Xtl/installed QuoinTeX configurations
were not rebuilt in this pass. Tests are evidence for exercised fragments,
not a mechanized implementation-soundness theorem.

## Integrated CTest final summary
49/49 Test #25: henpeck.generated_artifacts ............   Passed    6.45 sec

100% tests passed, 0 tests failed out of 49

Total Test time (real) =   6.46 sec

## Shared LibProof final summary
13/13 Test  #4: firestone.proof.certificates ............   Passed    1.67 sec

100% tests passed, 0 tests failed out of 13

Total Test time (real) =   1.68 sec

## Sanitized checks
finite CTL and safety wire/HOL replay passed
SyGuS command frontend and checked synthesis passed
bounded and finite exhaustion, minimum height evidence replayed
signed linear certificates, equality directions and axiom-free DPLL(T) passed
multiple succedent LK proof search and all quantifier rules replayed
total correctness, rank discovery and nested call coverage passed
dependent application and constructor normalization certificates passed
generalized Büchi fairness: SCC and independent nested fixpoint checks passed
dependent frontend: FSD1/FHI1, extraction and rejection passed
checked universal CNF and closed-goal resolution replay passed
