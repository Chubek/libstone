ArchBFO — 14 ordered Git patches
================================

Repository: https://github.com/Chubek/libstone
Base: a1911ee2e663114bffd6a2804a4096770a17c85e
Expected result tree: 589b882f100683d91b6ac86108bebfc4d96c46b1
Original result commit: b9a9beda0240994059c8f2704f517c36b2145cd0

Apply on a clean checkout of the base:
  git am /absolute/path/to/ArchBFO-Patches/*.patch
  make -C archstone/ArchBFO check

The archive contains exactly 14 ordered Git format-patch files, including
the core DSL, typed BFOIR, runtime and canonical/native object model,
checked arithmetic, relocation rules, ELF generation, 28 format profiles,
Simdette acceleration, C/C++ SDKs, CLI/build, integration adapters and tests.
No changes have been pushed to GitHub.

Verification:
 - 58 changed files, 2,444 inserted lines and 2 removed.
 - Independent fresh shallow sparse clone and git am: all 14 patches
   applied, exact expected tree, clean working tree.
 - GCC strict C++20 and C11 builds (-Wall -Wextra -Werror).
 - 36,082 checks on 28 independently constructed fixtures and real ELF,
   including 8,192 SIMD/scalar byte-search comparisons, malformed BFOIR,
   randomized object mutations and 26,065 signed PC-relative relocations.
 - Normal Simdette and scalar-only make check passed, plus AVX2 test.
 - ASan/UBSan core test passed with leak detection disabled: this execution
   sandbox prevented LeakSanitizer from operating under ptrace.
 - GNU readelf/objcopy/ld independently accepted and checked the emitted
   ELF and extracted section; actual ar archive, native C++ generated
   descriptor, C ABI provider, and DynLOAD inspect-only interface tests passed.
 - Actual EDIR and GED runtime resolved a symbolic RV64 branch, and actual
   ObjChain SDK accepted a descriptor-derived section.
 - Installed CLI, independent C++ header client, and C shared ABI client passed.
 - CMake was not installed on the test host; optional CMake config and
   CCINT/Boost adapter not executed. No cross-host native toolchain tests.

Scope: this is a working descriptor-driven implementation, not exhaustive
libbfd compatibility or complete ABI conformance. See
archstone/ArchBFO/docs/COVERAGE.md for supported profiles, advanced
relocation/format limitations and unsupported general cross-format conversion.
The DSL frontend is handwritten, with an ASDL exchange schema; generated
Tria/NeoTMG parsing and LibProof proof discharge remain unimplemented.
Native emission means typed C++ descriptor generation, not a fully
specialized/JIT decoder. Existing native loaders are not replaced.
