# EDIR 0.2 follow-up assessment

Audited the merged libstone at commit
`0f5a2b6568f332831d0c77dd667c26f12c897951`. The original standalone
EDIR suite rebuilt cleanly and all 10 baseline CTests passed. The IR,
codec, adapters and ABI are a working foundation, not a complete global
instruction engine. This follow-up addresses the boundary cases most
likely to affect an eventual Sandstone GED integration.

## Reproduced baseline gaps

1. **Legal nonminimal variable encodings.** The previous canonical-only
   Wasm example rejects `41 83 00` (i32.const 3), `41 ff 7f`
   (i32.const -1) and `20 80 00` (local.get 0) as RESERVED. This is
   documented behavior, but the
   [WebAssembly integer binary format](https://webassembly.github.io/spec/core/binary/values.html#integers)
   permits redundant LEB groups within the value-width and terminal-bit
   constraints. For Wasm-like profiles, exact decoding must preserve
   those original bytes while canonical encoding uses minimal bytes.

2. **Instruction boundaries before opcode lookup.** In the RV64/C
   example, a known partial instruction produces NEED_MORE, but unknown
   32-bit and longer parcel prefixes were indistinguishable from invalid
   opcodes. The [RISC-V parcel convention](https://docs.riscv.org/reference/isa/v20240411/unpriv/intro.html)
   gives independent length discriminators. A codec should classify a
   truncated known-length instruction even when the profile's opcode
   catalog is incomplete; it must not consume unknown or disabled forms.

3. **Symbolic fixups are descriptions only.** The original encode call
   emits a placeholder and metadata. A consumer must resolve the symbol,
   addend, PC basis, operand scale, width and split-field restrictions
   consistently with the codec, or reject it without a partial edit.

4. **Whole-buffer stream driver.** The original CLI correctly stopped
   on a failing instruction rather than skipping it, but it required a
   bounded whole-file read; embedders had no first-class incremental,
   recoverable, context-aware session. The new SDK separates feed,
   observe, commit and explicit discard. Exact versus canonical encoding
   of a stream must also preserve instruction selection at boundaries.

5. **Architecture adapters.** The baseline test admitted 754 strict
   ArchML forms (ten overlapping forms withheld) and 2,863 SimpleISA
   forms. Some overlaps are exact no-op specializations that can be
   proved or given explicit canonical handling; many x86 memory and
   prefix recipes require explicit fixed variants rather than a guessed
   inverse. Keep forward-only DSymspec records explicitly unavailable
   until they have an actual decode contract.

6. **Verification scope.** The previous verifier covered a chosen
   resolved feature/mode context and recognized fixed-field disjointness
   evidence. Future consumers need bounded context coverage, replayable
   certificates, and exact versus canonical variable-encoding evidence
   without confusing finite testing with a universal proof.

7. **Repository checkout metadata.** The published root has two mode
   160000 gitlinks but no root .gitmodules. Earlier hosted checkout jobs
   failed before reaching build. The separate metadata patch registers
   the existing pinned upstream ASMtk/SheenBidi URLs without updating
   pins or changing checkout credentials. The EDIR workflow uses the
   standalone build, a reduced shared library and a sanitizer lane.
   Local gitlink inventory and submodule-status checks verify the
   mapping; hosted CI itself must run once the user applies/pushes it.
   The existing global manifest also has four unrelated schema/reference
   errors (three unlisted Cornerstone component references and an undeclared
   LibProof domain). The EDIR inventory entry introduces no additional
   errors or missing EDIR paths; unrelated manifest corrections are not
   included in this EDIR-specific batch.

## Admission policy

The JSON/binary EDIR/1 interoperability schema remains version 1.
New optional fields (including LEB acceptance and length classifiers)
are omitted when defaulted, so legacy profile descriptions remain
readable with their previous canonical-only behavior. As with other
schema additions, old strict readers may reject new fields; upgrade
the consumer when using those profiles. Native C ABI 1 is preserved with
additive API functions. Rebuild C++ clients after updating their headers.

No claim of exhaustive ISA support, arbitrary native code execution,
object linking, or whole-program semantics is made. EDIR remains the
normalized representation plus reference codec, not GED itself.

## Results after the follow-up

The new standalone release is EDIR 0.2.0. All 13 full CTests and ten lean
shared-core tests pass. The original merged commit passed its ten-test
baseline. These are real local build and test results, not hosted CI results.

| Metric | Baseline | Follow-up |
|---|---:|---:|
| ArchML strict codec forms | 754 | 771 (from 764 original source descriptions) |
| ArchML explicitly unavailable overlaps | 10 | 0 |
| SimpleISA admitted source operations | 2,863 | 2,948 |
| SimpleISA admitted codec forms/variants | 2,863 | 3,569 |
| SimpleISA unavailable source operations | 427 | 342 |
| SimpleISA metadata-only sources | 107 | 107 |
| Forward-only RISC-V DSymspec forms classified external | 1,740 | 1,740 |

New AMD64 adaptation covers all 146 source operations in the supplied
SimpleISA source through 767 generated variants (including 14 aliases);
this does not mean all x86 instructions are implemented. The expanded
addressing forms exposed a real upstream SIB defect: the high index bit
could corrupt the scale, and Python's null-or-zero shortcuts were also
incorrect for register number zero. Both Sandstone loaders have been
corrected and independently checked against GNU as.

The CLI now preserves `418300` on exact Wasm re-encoding and emits
`4103` for the canonical spelling. RISC-V `0b00` requests four bytes even
without a matching opcode; the completed unknown `0b000000` and longer
parcel encodings report unsupported instead of silently consuming them.
