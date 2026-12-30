# Verified implementation

Environment: Linux x86-64, GCC 14.2.0, C++20, Python 3.12. Independent MRI
3.3.8 revision b200bad6cd built from ruby-lang.org's release source
(SHA256 44ae70fee043da3ce48289b7a52618ebe32dc083253993d486211c7e445c8642)
as a test oracle only. Lazuli does not call or link Ruby.

## Final integrated passes

- `make check check-native` with actual MLVM ILKERN/BEKERN archives built
  from the pinned repository passed:
  - 2,969 frontend regression assertions, plus deterministic malformed-input
    smoke run (3,000 generated inputs).
  - 49 verified VM assertions, including malformed bytecode, state
    persistence, classes, closure/control flow, budget and cancellation.
  - 111 integrated core checks (BigInt, collections, Regex/MatchData, UTF-8).
  - direct stdlib registry vectors, 12 stdlib VM expressions, additional
    stdlib/service profiles, File/IO and temporary resource lifetime checks.
  - C11 client + C++20 bridge linkage, REPL adapter, metadata and runtime
    generation/AMIR export, rejection and byte-identical regeneration.
  - actual generated VM and native CLIs, PTY multiline atomic paste,
    keyboard config, tab/split and SGR mouse handling, terminal restoration.
  - relocated Amalgam8-generated single header consumed in two independent
    translation units without repository include paths.
  - 180/180 stored curated and arithmetic behavior fixtures against
    expected independent outputs.
- Re-ran final CLI against independent MRI 3.3.8 via
  `python3 tests/differential.py build/lazuli --ruby /path/to/mri-oracle --arithmetic 500`.
  **580/580** comparisons (80 curated cases + 500 seeded exact arithmetic).
  Oracle wrapper used the built official source release and its standard
  library paths/bundled matrix and prime gems. No MRI code copied into Lazuli.
- Native compiler: **341/341** scalar/proof/VM comparisons. Independently
  linked ELF64 relocatable in a C caller and obtained 42. Native CLI emits
  42 for a closed user-defined method call and explicitly rejects
  unrepresentable arbitrary-precision integer results.
- Frontend strict -Wall -Wextra -Wpedantic -Werror and ASan/UBSan selected
  tests; matched 70 MRI syntax cases after correcting one lexical bug.
  Value/heap and direct stdlib algorithm sanitizer fixtures passed; native
  scalar compiler's standalone UBSan checker passed 341 checks. LeakSanitizer
  disabled for ASan checks; final full runtime not claimed globally sanitized.
- Configured and installed CMake header-only SDK; independent consumer
  located via find_package(Lazuli CONFIG REQUIRED), linked Headstone::Lazuli,
  then evaluated exact BigInt and JSON without source checkout includes.
  CMake consumer target verified; developer build driven through Make.
- Verified vendored RubySpec tree inventory SHA and group counts: 3,810
  files (2,112 core, 1,524 library, 80 language, 32 CLI, 49 optional,
  13 security). These are not test pass counts.
- `git diff --check` and every ordered patch applied with
  `git am --whitespace=error` to a pristine detached checkout and reproduced
  RESULT_TREE exactly.

## Remaining compatibility boundaries

The compiler and VM provide a substantive Ruby profile rather than a full
Ruby 3.3 implementation. Full MSpec execution, keyword arguments, pattern
matching, arbitrary eigenclasses/Binding/metaprogramming, complex heredoc
forms, encoding and Onigmo parity, blockless Enumerator behavior, native
C extensions, gems, threads/fibers, network/TLS and numerous standard library
APIs remain unsupported. The native backend supports a proved scalar subset
including bounded loops and recursive inlining; dynamic object dispatch,
strings/collections, floats and arbitrary-precision results are not silently
compiled as native. Host capability gates are not an OS sandbox, and the
object heap's cycle detection treats opaque host payloads conservatively.
