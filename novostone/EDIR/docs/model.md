# EDIR v1 model and validator

`<edir/model.hpp>` is the normalized, owning C++20 description model. The same
records drive the codec, interchange, proof/verification, and adapters. A
profile contains named register banks, architectural modes, feature predicates,
and stable instruction-form IDs. The validator returns diagnostics with a
severity, code, subject, and message.

## Wire coordinates

Wire bit 0 is the least significant bit of **byte zero**, even when the target
architecture is big-endian. A producer importing a big-endian ISA description
must translate its architectural bit positions into these explicit wire
coordinates. The profile's byte order is metadata; it never silently reverses
wire fields.

For a concrete form:

* `fixed.size() == mask.size()`, and the prefix is nonempty.
* `fixed[i] & ~mask[i] == 0`.
* Every bit of the fixed prefix has exactly one owner: either the fixed mask
  or a slice of a bit operand. Overlaps and holes are rejected.
* A slice maps `width` consecutive raw operand bits beginning at `value_bit`
  onto consecutive wire bits beginning at `wire_bit`. Each raw bit in a
  nonimplicit bit operand must appear exactly once.
* A bit operand may have no slices only when it is a declared implicit
  constant. The logical constant is part of the structured operand array;
  no wire bits are consumed.
* LEB operands have no slices. ULEB is unsigned and SLEB is signed; tails
  follow the fixed prefix in the declared operand order. The conservative
  maximum length includes `ceil(width/7)` bytes for each LEB operand.
  The default `LebPolicy::canonical` rejects non-minimal representations;
  `LebPolicy::padded` admits legal redundant groups within that width
  (for example WebAssembly), while preserving exact terminal-bit checks.
  A non-LEB operand cannot request padding.
* Relocations must refer to a nonconstant fixed-bit operand. Their PC-base
  metadata distinguishes instruction-start and instruction-end computation.
  EDIR does not by itself resolve or apply linker relocations.

Unavailability is explicit. Metadata-only forms have a reason and no
executable provider; external forms also name the external codec. Either can
retain a known wire prefix (for unsupported recognition) or omit it
entirely. In the latter case the form cannot claim any input bytes. Neither
is admitted to the built-in encoder.

### Declared instruction lengths

A profile may declare up to 256 mutually exclusive `LengthRule` patterns,
each containing fixed/mask bytes and an instruction length in bytes. Classifiers
use the same bit coordinates as forms, inspect one common nonempty prefix,
and require no byte-order-specific host manipulation. A positive length
cannot be smaller than the classifier prefix. A zero length or a positive
length exceeding `max_bytes` explicitly recognizes an unsupported family.
Executable forms must have no variable-length tails and their fixed bits must
imply a classifier of the exact form length. This prevents a form from
claiming bytes outside the declared boundary. Classifiers are optional;
profiles with none retain legacy prefix-driven interpretation.

## Raw and logical data

Raw widths are 1–64 bits. Logical values use `uint64_t` as a bit-preserving
carrier; signed logical values are the sign-extended two's-complement
representation, not an unsigned integer with the same narrow width. Decode
first sign-extends the raw value (if signed), then applies the positive scale.
Encode requires exact divisibility and a quotient fitting the declared raw
width. Arithmetic rejects overflow of the logical signed or unsigned
64-bit domain. `pack_operand` and `unpack_operand` do not modify their output
argument on failure. They do not rely on implementation-defined
unsigned-to-signed conversions or shifts by 64.

A constant restricts the logical value to that constant. A nonempty allowed
list restricts membership; exclusions subtract from the domain. The
validator checks all logical values against the raw arithmetic domain and
rejects an empty known domain. A register operand must use a named bank,
unsigned identity encoding, and an encoding present in that bank. Register
names and aliases are unique within each bank; different physical
interpretations of one numeric encoding belong in distinct banks.

## Context and overlap

Profile defaults are optional and can be disabled with
`Context::use_defaults=false`. A provided mode must exist. With a single
mode and no configured default, omission selects that mode; with multiple
modes and no configured default, the caller must select one. A profile
without modes requires an empty mode. A context gets a sorted feature
implication closure; missing references, implication cycles, and feature
conflicts fail validation. Conflicts are interpreted in both directions.

The verifier rejects equal-priority, potentially overlapping wire prefixes
when either form is executable. It recognizes disjoint fixed-mask tests,
disjoint modes, conflicting required feature closures, and simple disjoint
finite operand constraints on identical mapped raw fields. This is a
**conservative** validator: inability to establish disjointness is not a
claim of actual ambiguity. Supply stronger non-overlapping descriptions
or an explicit precedence policy when appropriate. Unequal priorities
are explicit, not declaration order; higher-priority partial matches can
require more input. Unavailable-only overlaps are diagnosed as warnings
because neither form can return an executable decode.

An alias must identify a direct, nonalias canonical codec with identical
wire layout and operand descriptors, equivalent known mode/feature
predicates, and strictly higher canonical decode priority. Aliases do not
compete for decoding; they resolve to the canonical record. This is a
wire-identity rule, not a proof of behavioral semantics.

## Resource limits

Version 1 bounds the maximum instruction to 256 bytes, 8192 forms, 256
modes, 1024 features with 65536 graph edges, 16384 registers, 128 operands
per form, 64 slices per operand, 131072 total operands, 1048576 enumerated
domain/alias/effect values, and 1000000 potentially overlapping same-priority
pairs. The transitive feature matrix is computed once per validated model.
The diagnostics budget is 512 ordinary diagnostics plus an explicit limit
error if exceeded. Finite-domain overlap refinement is intentionally bounded
and falls back to conservative overlap when too large. Larger/unbounded
descriptions should be split into profiles or handled by an external
provider. The codec accepts only structurally valid profiles.

Typical diagnostic codes include `form.pattern`, `form.wire_coverage`,
`form.wire_overlap`, `operand.slice_bounds`, `operand.slice_overlap`,
`operand.value_coverage`, `operand.domain`, `operand.relocation`,
`feature.closure`, `form.predicate`, `form.alias`, `form.overlap`, and
`model.limit`.
