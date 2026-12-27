# EDIR verification SDK

The optional `Novostone::EDIRVerify` target provides independent, bounded
checks for EDIR's normalized encoding model. It uses Weighstone CCINT's
arbitrary-precision integers and bitvectors to calculate expected wire
values without relying on the encoder/decoder's unsigned arithmetic. It does
not require a particular host word width or native target instruction
execution. Public `edir/verify.hpp` has no Weighstone/Boost types in the ABI.

## Claims and verdicts

**Verified**, **refuted**, and **unknown** are deliberately distinct:

| Operation | Claim | Verified means |
|---|---|---|
| `verify_form(codec, form, budget)` | Active codec form has a nonempty operand domain, and every valid tuple round-trips exactly (alias to explicit canonical form) | Entire independently bounded Cartesian domain was enumerated; independently computed bytes, decoder result and exact re-encoding all agreed. |
| `verify_roundtrip(codec, budget)` | Same for all active forms in the supplied resolved architecture context | Every active form verified. Inactive forms are out of scope, active external/metadata-only forms leave the result unknown. |
| `verify_profile(profile,budget)` | Round-trip claim in every valid mode/feature context | All explicit subsets considered and all unique resolved contexts verified. |
| `verify_overlap(profile,a,b,budget)` | The two forms are disjoint in all allowed contexts and input streams | A conflicting fixed mask bit, an impossible common mode/feature context, or complete exhaustion of compatible fixed-layout wire patterns or both finite variable wire domains establishes disjointness. |
| `verify_overlaps(profile,budget)` | All unordered pairs are disjoint | Every pair checked and verified; reports intended overlaps rather than silently discarding them. |
| `verify_goldens(codec,cases,budget)` | Encoder, decoder and exact re-encoding match independent supplied byte examples | Every supplied finite case passed; does not establish a universal claim. |

A failing encoding, a wrong expected byte, an invalid decoded length or
operand value, a false admission by the numeric model, a proven-empty
operand domain, or a concrete common-input witness can refute the relevant
claim. Counterexamples name forms, contain the input/logical operand values
and observed/expected bytes as available, and carry the resolved context.
For raw operand-oracle failures the single reported operand value denotes
raw bits; the reason explicitly labels the operation. For overlap witnesses
`operands` and `decoded_operands` are the two independently legal assignments.

A sampled test is **never** sufficient for a verified universal result.
Budget exhaustion, large products, unknown dependent interpretations, and
nonexhausted variable-tail intersections stay unknown even if samples pass.
The report carries reasons, actual cases checked, exhaustion flags and
candidate/operand-check counts. A lower-priority form which is completely
shadowed is not treated as a successful round trip. Intentional aliases and
explicit decoder priorities can resolve a known overlap at runtime; they do
not prove disjointness, so those flags remain present in overlap reports.

## Independent exact arithmetic

The reference operand calculation uses the actual `Weighstone/CCINT/BitVector.hpp`
API:

1. Interpret the raw-width bitvector as signed or unsigned.
2. Multiply by scale using arbitrary precision and check exact signed- or
   unsigned-64 logical representability.
3. Enforce constant/whitelist/exclusion/register-bank domains.
4. Check the codec model's pack/unpack result against that oracle.
5. Assemble fixed wire fields at EDIR's byte-zero LSB coordinates. Generate
   ULEB/SLEB bytes independently with exact arithmetic, including signed
   64-bit extrema. Compare exact bytes, lengths, form, operands, and replay.

Explicit constants, finite whitelists and register banks can be enumerated as
logical domains even for 64-bit widths. Unrestricted raw domains are enumerated
only within the configured budget. Boundary values and deterministic seeded
samples exercise oversized domains; their report remains unknown.

For fixed-prefix conflict the proof obligation is the exact bitvector
calculation

```
((fixedA XOR fixedB) AND maskA AND maskB) != 0
```

restricted to the common wire prefix. CCINT can represent the full prefix,
not just the first 32/64 bits. The certificate is a `conflicting_wire_bit`,
which must be fixed in both forms with contradictory values and is checked
by `recheck_mask_conflict(a,b,bit)` using the original form metadata. Compatible
prefixes are then tested for feasible modes and feature implications/conflicts.
For two fully covered fixed bit layouts, the remaining free wire bits can be
enumerated. Every witness is checked using independent field extraction and
CCINT domains for both forms. For variable tails the verifier independently interprets LEB payloads as
CCINT integers, enforces terminal sign extension, width, canonical/padded
policy and logical domains, then enumerates both forms' valid wire prefixes.
This is sufficient for a finite proof because the longer of two consumed
prefixes must itself be a valid wire encoding in one of the enumerations.
Padded LEB variants are enumerated up to their width-derived maximum; bounded
sampling finds some common streams, but only full two-sided exhaustion proves
absence. `recheck_overlap_witness` independently validates both assignments
against the original bytes and resolved common mode/features, without
calling the native encoder or decoder. Separately, `recheck_overlap_proof` checks
recorded fixed-bit or context contradictions directly and recomputes finite
exhaustion in reversed form order, ignoring the original candidate count.
An insufficient replay budget or changed premise rejects the proof claim.
It rejects forged operands, contexts,
truncated/overflowing LEB tails and strict-policy noncanonical strings.
This evidence establishes a common form-local decode, not the global priority
winner.

`verify_profile` traverses mode/explicit-feature subsets, resolves implication
closure, excludes conflicts, deduplicates equal resolved contexts and shares
global tuple/check budgets. A declaration hidden by a feature or alternate
mode is therefore tested as well as default-context forms. Context attempt and
unique-context budgets are separate; an incomplete traversal cannot establish
a universal verdict. `edir-verify PROFILE --all-contexts --contexts 128
--context-attempts 1024` exposes the same report. Feature traversal is
exponential in the worst case, and the budget is an essential bound.

## Example

```cpp
#include <edir/verify.hpp>
#include <iostream>
// 'profile' is loaded/validated by EDIR, 'context' selects ISA mode/features.
edir::Codec codec(profile, context);
edir::VerificationBudget budget;
budget.max_cases_per_form = 16384;
budget.max_total_cases = 100000;
auto roundtrips = edir::verify_roundtrip(codec,budget);
for (const auto& f : roundtrips.forms) {
    std::cout << f.form_id << " " << edir::verdict_name(f.verdict)
              << ": " << f.reason << '\n';
    if (f.counterexample) { /* inspect and reproduce the concrete input */ }
}
auto overlaps = edir::verify_overlaps(codec.profile(),budget);
```

Separate budgets bound per-form and aggregate cases, operand-oracle checks,
values per operand, pairs, and per-pair/aggregate overlap candidates; hard
ceilings prevent unbounded requested counts. Budgets bound work item counts,
not elapsed time. The seed affects deterministic sampling only. Model
validation should precede verification; pair checking also supports comparing
potentially conflicting declarations before a `Codec` can be constructed.

## Limits and testing

This is independent finite-domain validation and exact bitvector contradiction
checking, not a HOL proof of the C++ implementation, not cross-ISA semantic
verification or complete instruction-set coverage. It does not infer a
functional inverse for opaque/native providers, apply relocations, or certify
unbounded variable-tail overlap; use independent external goldens and profile
specific analysis for those. No untested architecture is marked correct.

`tests/verify.cpp` exercises constrained fixed fields, implicit operands,
canonical alias decoding, signed and unsigned 64-bit LEB extrema, scaled
signed overflow, above-64-bit wire mask certificates and certificate rejection,
mode and implied feature disjointness, legal mixed-length overlap witnesses,
operand-domain disjointness, truncation and sampled unknown outcomes,
a shadowed form counterexample in default and non-default contexts, finite canonical and padded variable-tail overlap proofs, forged-wire witness rejection, active metadata-only unknown, and independent
expected-byte goldens (including a deliberately incorrect golden).
