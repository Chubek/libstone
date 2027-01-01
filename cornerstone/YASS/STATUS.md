# Verification — YASS v0.1

Baseline: libstone master at `6b1ae41c9d7511a612493c788c128c757e9eece3`.

| Command / check | Observed result |
|---|---|
| `make -j2 native` | Passed, C11 kernels and C++20 SDK/driver built. |
| NeoTMG translations of CLIUtilGen, ProtocolGen and utility fixtures | Passed. |
| ArchML compilation of the AMD64 profile | Passed; real ArchDB generated and included in the generator. |
| `make check-core` | Passed, including actual synthesized executables, independently checked HGP1/HGE1/FSP1, SMT counterexample checks, and rejected/tampered cases. |
| `c++ -std=c++20 -Wall -Wextra -Iinclude -I../../tourchstone/extens1bl/include -c src/tilly_host.cpp` | Passed against the actual Extens1bl C ABI. |
| `make check` | Blocked at link: this environment has no built libextens1bl; no CMake or libyaml development headers are installed. |
| Marble check/install/run | Not run, Tilly/Marble CLI is unavailable in this environment. |

The core suite generates CLIUtilGen, UnaryGen, WideGen, and ProtocolGen.
It exercises XOR/add/AND, example-only behavior, unary complement, unsigned
32-bit wraparound, jointly synthesized Bool encoding/decoding, changed
dynamic constraints under a frozen grammar, infeasible or contradictory
examples, rejected grammar substitution and assumptions, invalid CLI
arguments, digest consistency and certificate/source tampering.

The full Tilly/Extens1bl orchestration remains to be executed with its
actual built dependencies. The integration uses that ABI and does not
simulate an interpreter or manufacture a successful result. The native
bootstrap path executes the same checked native SDK stages.

Limitations: two domain profiles, bounded synthesis, proof-only generic
joint output, unsigned integer CLI argument utilities, ArchML metadata
rather than native assembly emission, no RTOS synthesis, no general
filesystem/stream/string effects, and no certified C compiler. Proofs
establish the specified typed semantic claim, not OS-level behavior.
