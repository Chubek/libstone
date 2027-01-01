# Verification — YASS v0.2 integration

Baseline: libstone master at `50b10e8303b35edb567ecdbb39b041ee472c84a9`.
Tested on Linux x86-64 with GCC 14.2, CMake 4.5.2, libyaml and libffi,
building the actual Shiba30, DynLOAD, KernCC, Tilly and Extens1bl libraries
from this checkout.

| Command / check | Observed result |
|---|---|
| Extens1bl configure/build with Tilly enabled | Passed. Fixed CMake export of the private Tilly SDK dependency. |
| Extens1bl install and separate CMake C consumer | Passed (Tilly enabled, KernCC disabled for the install smoke test). |
| Extens1bl CTest | 5/5 passed in the minimal Tilly-only configuration, both with and without KernCC. |
| `make check-host` | Passed against the actual interpreter, with and without KernCC. |
| KernCC CLI compilation of Millstone's catalogued popcount kernel | Passed; generated checked KernIR. |
| KernIR native shared-library emission with NeoTMG | Passed. |
| `make check-kerncc` | Passed on the KernCC-enabled embedding: actual integer calls, nested results, custom pipeline and rejection cases. |
| Marble check/install/demo | Passed with the KernCC-enabled full Tilly CLI: checked one package, created the lock, ran the pipeline and produced the CLIUtilGen executable. |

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

Limitations: the runtime kernel bridge follows Tilly's checked integer ABI
(up to eight arguments, with signed-64-bit representability and range
checks). Pointer, floating-point, struct and variadic kernels are not
supported by this bridge. The default generation pipeline needs no native
kernel permission; native core helpers remain compiled directly, and
generated synthesizer binaries use the native SDK. The synthesis domains
remain bounded CLI-word and proof-only generic joint SyGuS, without
general OS, filesystem, stream or string semantics, RTOS synthesis, native
instruction emission, or certified compilation. Proofs establish the
specified typed semantic claim, not host OS behavior.
