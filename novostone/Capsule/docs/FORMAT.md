# Canonical format v1 and verification contract

All byte sequences are preserved exactly. SHA-256 is lowercase 64-character
hex. Raw blobs have identity SHA-256(bytes), regardless of filename. The
content store uses `objects/<digest>`, immutable insertion, atomic hard-link
publication, verified read, a regular-file check, no symlink-following for
object opens and bounded file reads. The root is chosen by the trusted local
host; hostile modifications to the root, ancestor paths or denial of storage
are outside the guarantee. No persistent index is trusted to prove integrity.

## Encodings

The format is binary, and textual inspection is a separate interface. There
are three magic strings, each followed by one version byte `0x01`:
`HCAP-RECIPE`, `HCAP-MANIFEST`, `HCAP-BUNDLE`. Integers are unsigned 64-bit
big-endian (unless documented as a byte). A string or blob is encoded as u64
length then exactly those bytes. A boolean is byte 0 or 1. A list is u64
count followed by entries. Map records are ordered by ascending ASCII key;
duplicates, noncanonical ordering, unknown enums, truncated data, excess
lengths, trailing bytes and invalid digests are rejected during decoding.

Recipe fields, in order:

1. source, initial IR, target, toolchain, semantic model digests;
2. revision and PRNG seed (u64); reproducibility byte (0 exact, 1 semantic);
   `allow_bounded` boolean;
3. input map: key, category byte (0 semantic, 1 observation, 2 assumption,
   3 cache), content digest, epoch u64, observation target digest or empty;
4. environment map: key, pinned boolean, value (empty if excluded);
5. ordered stages: pass component, validator component, declared input names,
   declared environment names, step/byte budgets (u64), guard assumption name,
   checker-present boolean, optional guard component. A component encodes
   name, version and implementation-artifact digest.

Manifest fields: recipe body (without recipe magic), final output digest,
list of steps. A step encodes before/candidate/selected digests (candidate
may be empty), decision byte (0 accepted, 1 fallback, 2 error), verdict byte
(0 unknown, 1 tested, 2 bounded, 3 proven, 4 refuted), scope, checked count u64,
evidence-object digest, decision reason, actually-read input names and
actually-observed environmental names. Every stage must chain from the
preceding selected output, and a fallback/error cannot change the prior IR.
Accepted results must carry the appropriate verdict under the recorded
validation policy. Structure verification does **not** certify the verdict.
`pipeline_id` and `evidence_id` separately hash canonical ordered descriptions
with domain magic; the manifest binds both through its complete serialization.

Bundle fields: manifest digest, manifest bytes, list of digest/blob pairs.
The pairs are exactly the sorted unique set of all flat references reachable
from the manifest, not directory paths or executable instructions. Missing,
extra, duplicate, reordered, truncated and substituted objects are rejected;
all hashes and closure are checked before any bundle objects are written to
the receiver's trusted store. A partial write failure can leave harmless orphan
blobs, never an accepted partial bundle. The default limits are 64 MiB/blob,
4 MiB manifest, 256 MiB exchange/object closure, 64 stages, 4096 named inputs
or environment entries, 256-byte ASCII identifiers and 64 KiB text fields.

## Evidence semantics

`Proven` means the *registered validator* produced evidence for the stated
scope. `Bounded` means only the recorded finite domain or bounds; policy
must opt in. `Tested` is insufficient for promotion even when all observed
cases agree. `Refuted` carries a negative structural result or concrete
counterexample. `Unknown` includes unsupported/inconclusive obligations and
failed resource/guard execution. Native validator outputs are not inherently
trusted merely because a bundle contains them: replay uses a locally trusted
implementation, recomputes validation, and compares deterministic output
and decision evidence. In semantic mode final output equivalence can be
established by the locally registered final validator even if exact
provenance differs; this does not authenticate the original history.

Measurements are deliberately not included in the decision identity. The
CSV uses a full capsule ID to attach compiler timing and size observations.
It can itself be content-addressed with `put` and transported separately;
never treat measured performance as proof. Profile snapshots consumed by a
pass must include a target and epoch, are bound into the recipe, and must be
explicitly declared. Cache objects may be recorded but are not accepted as
semantic input through the broker. Guarded assumptions must name a checker
and actually pass its check before candidate execution. All stages have a
local step/byte budget. Ambient locale, clock, filesystem and scheduling are
not queried by the reference adapter. Native callbacks must uphold the same
contract; a process sandbox is a separate concern.
