# Targets and provenance

Inspect the shared catalog (`mlvm_catalog_find()` and `MLVM/backend/native_modules.h`)
for operation names and contracts. `bekern.arch.bfd_targets` lists backend
target metadata; that result does not imply the corresponding encoder, ABI,
object writer, linker and runtime all work end to end.

Baseline BEKERN tests cover an AMD64 PC-relative call encoding with a relocation,
little-endian RV64 word emission and stack-aligned frame size. Word emission
by itself is not instruction assembly. A new target capability should specify
the ISA extension or mode, ABI and object format, and whether the evidence is
from an encoding fixture, an external assembler comparison, an object-reader
check, or execution on hardware or an emulator.

`bekern.arch.riscv64_encoding` also supports 51 imported textual RV64I
forms. Its text encoder uses numeric branch and jump byte displacements;
use the assembler for label resolution. Run
`python3 novostone/MLVM/tools/import_rv64i.py --check` from the repository root
to verify the checked-in table against `RISCV-Opdoes` and the curated
Limestone ISA. LLVM MC was used for 100 differential encodings across those
51 forms.

With the Sandstone assembler SDK available, `bekern.codegen.binary_encoding`
can run `build_binary` on an `assembly` string with a `target` of `amd64`,
`aarch64` or `riscv64` and `format` of `bin` or `elf`. `elf` produces an
ELF64 relocatable object; flat `bin` rejects unresolved externals. The AMD64
Linux integration test checks a relocatable object, links it with a C fixture,
and runs the result. AArch64 and RV64 verification covers artifact structure
and encoding, with no MLVM execution claim. Sandstone assembly input follows
the provider's trusted source contract.

For Cephyr-style native calls, [the AMD64 C ABI profile](backend/AMD64-C-ABI.md)
classifies explicit scalar/aggregate layouts, hidden result pointers,
variadic register counts and aligned outgoing stack areas. Its frame-slot
lowering produces Intel-syntax assembly. The independent C caller/callee
oracle exercises mixed aggregates, register exhaustion, 16-byte aligned
arguments, variadic calls and odd byte widths. This is not a full C type
layout or full psABI implementation.

Use `.opencode/skills/infobank-scrape/scripts/scrape.py --list` to inventory
local reference collections. For reproducible evidence, record the repository
revision, source path and line range, along with the source revision or manual
page when known. Preserve differences between architecture guarantees
(encoding, register behavior, feature gates), ABI rules and CPU-specific
measurements (latency, throughput, scheduling resources). Keep absent and
conflicting facts explicit.

`limestone/metacode/infobank/isa` holds curated ISA definitions;
`sandstone/isa` and `sandstone/include` are separate target data and public
object-processing interfaces. Prefer an adapter to a verified existing
implementation when it matches the target and artifact contract.
