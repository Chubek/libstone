# Verification report

Environment: Linux x86-64, GCC/G++ 14.2.0, CMake 3.31.6. Local checkout
of Chubek/libstone master at 0f5a2b6568f332831d0c77dd667c26f12c897951 plus the
eight EDIR 0.2 prerequisite patches. GED final tree and replay tree:
06a3630a34cec4876d7434724f892107507fa2a7.

| Configuration | Passed |
| --- | ---: |
| Sandstone parent build (native SandAS/SandSLAB/ObjChain) | 7/7 |
| Full standalone GED including source adapters | 6/6 |
| Lean shared core | 4/4 |
| Lean GCC AddressSanitizer + UndefinedBehaviorSanitizer | 4/4 |
| Relocated lean C11 and C++20 installed SDK | 2/2 |
| Relocated full installed C import SDK | passed |

LeakSanitizer was disabled in the local sanitizer invocation; no leak check
is claimed. Tests in different configurations overlap.

* Imported 46 populated source profiles (23 ArchML, 23 SimpleISA),
  4,340 admitted codec forms including expanded variants. This is coverage
  of source descriptions, not an exhaustive ISA implementation.
* Compared 50,688 accelerated/cache decode results field-by-field against
  the EDIR reference codec across six EDIR reference profiles (including all
  exact one-byte inputs and deterministic random-length inputs).
* Exercised eight concurrent decoder clients with 8,000 operations.
* Checked runtime snapshot lifetimes, C provider registration and release,
  malformed provider result rejection, stale stream tokens, canonical versus
  exact encoding and checked symbolic fixup application.
* Ran real SandAS SDK directive emission and rejection tests, SandSLAB
  native vs GED output comparison including a branch fixup, and ObjChain
  creation, validation, write and read of an ELF object with resolved
  instruction bytes.
* Replayed all eight prerequisite and twelve GED patches using git am. Ran
  git apply --check with the GED combined diff on the prerequisite tree.
  Final tree hashes were exact. Git diff --check passed.
* CI workflow is provided, but no hosted run or full Libstone monorepo
  build is claimed. Native hardware performance, exhaustive ISA conformance,
  dynamic external provider discovery and complete object relocation record
  emission have not been verified or implemented.

The logs in verification/ are actual command outputs. The independent
ISA conformance comparisons performed in the previous EDIR delivery are
not counted as GED tests.
