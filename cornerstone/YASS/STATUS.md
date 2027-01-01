# YASS verification

## Profile extensions and artifact lifecycle

Tested on Linux x86-64 with GCC 16.2.1 using the repository builds of
Extens1bl, Tilly, KernCC, and DynLOAD, and the repository's CCAMR headers.

| Check | Observed result |
|---|---|
| `make check-core` | Passed native generation and replay, logical shift boundaries, SDK/Tourchstone pins, CCAMR expansion and rejection cases, and staged publication under a concurrent destination create. |
| `make check` | Passed the Tilly host pipeline and real KernCC catalog integration alongside generation, extension and replay checks. |
| `make check-amalgam8 AMALGAM8=…` | Passed byte-for-byte regeneration of `JobPhases.hpp`. |
| `tests/check_henpeck_adapter.py` with the Shiba30 Standard ML parser | Passed ChickenML invocation, a distinct replayable certificate, native fallback, and frozen grammar rejection. |

Replay checks evidence and source consistency. The artifact manifest
records file digests; it does not authenticate the producer. The optional
language adapters retain the existing Bool/BV and finite search bounds.

## Earlier extended KernCC integration

Baseline: libstone master at `7f1b8565e84564e0a654662f9ee9eaf35663d990`.
Tested on Linux x86-64 with GCC 14.2, CMake 4.5.2, libyaml and libffi,
building the actual Shiba30, DynLOAD, KernCC, Tilly and Extens1bl libraries
from this checkout.

| Command / check | Observed result |
|---|---|
| Extens1bl configure/build with Tilly enabled | Passed. Fixed CMake export of the private Tilly SDK dependency. |
| Extens1bl install and separate CMake C consumer | Passed in the preceding integration revision; not repeated here. |
| Extens1bl CTest | 5/5 passed with the full Tilly CLI and KernCC enabled. |
| `make check-host` | Passed against the actual interpreter with KernCC enabled. |
| KernCC catalog compilation of Millstone popcount, CRC32 and geometry | Passed through the actual Tilly/YASS import route; generated checked KernIR. |
| KernIR native shared-library emission with NeoTMG | Passed. |
| KernCC `build/bridge-test` | Passed: real aggregate frame call, expected signature mismatch rejection, and native compiler rejection of a deliberately wrong member offset without publishing an artifact. |
| `make check-kerncc` | Passed: integer calls, real catalog CRC32 pointer/buffer call, geometry struct-by-value/double call, nested results, custom pipeline and rejection cases. |
| Tilly `tests/kerncc.sh` | Passed: mixed frame adapters, structs/unions, nested arrays, float/real results, typed buffers and pointer handles, bounds and invalid signature tests. |
| Marble check/install/demo | Passed in the preceding integration revision; not repeated here. |

The full generation suite creates CLIUtilGen, UnaryGen, WideGen, and
ProtocolGen. It exercises XOR/add/AND, example-only behavior, unary
complement, unsigned 32-bit wraparound, jointly synthesized Bool
encoding/decoding, changed dynamic constraints under a frozen grammar,
infeasible or contradictory examples, rejected grammar substitution and
assumptions, invalid CLI arguments, digest consistency and certificate/source
tampering. It includes NeoTMG and ArchML end-to-end execution and actual C
utility compilation.

The host regression suite rejects wrong or duplicate phase order,
incomplete pipelines, incorrect final values and native assertions after
the emit request. None of these failure cases creates a generator bundle.
The KernCC suite explicitly enables trusted native imports, exercises
`G:ImportKernel` on the real Millstone catalog, rejects imports without
permission or with missing kernels, incorrect arity or non-integer
arguments, and checks that kernel-backed assertion failures cannot
publish a generator.

Limitations: the runtime kernel bridge supports checked fixed-prototype
integer, real, object-pointer and complete struct/union layouts, fixed
array members and single array-parameter adjustment (up to eight
arguments). Integers retain signed-64-bit representability. Function
pointers/callbacks, variadic calls, unknown record layouts and complex
adjusted array declarators remain unsupported; borrowed pointers are
subject to explicit native lifetime contracts. The default generation pipeline needs no native
kernel permission; native core helpers remain compiled directly, and
generated synthesizer binaries use the native SDK. The synthesis domains
remain bounded CLI-word and proof-only generic joint SyGuS, without
general OS, filesystem, stream or string semantics, RTOS synthesis, native
instruction emission, or certified compilation. Proofs establish the
specified typed semantic claim, not host OS behavior.
