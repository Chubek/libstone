# The reference bidirectional codec

`edir::Codec` moves in a profile, validates it, resolves the machine context,
and constructs an immutable shared implementation. Copies share the validated
profile and index; operations never mutate the index or model. The context
contains a resolved mode and feature closure. Construction throws
`std::invalid_argument` for invalid model/context data; individual codec calls
return a structured `Status`. Resource exhaustion can still raise a standard
C++ allocation exception.

## Wire layout

A form consists of fixed prefix bytes and a byte-for-byte mask. Bit indices in
slices are always wire coordinates: bit zero is the least-significant bit of
the **first byte**. Endianness affects how the profile author maps architecture
fields onto those coordinates, not how the codec interprets an already mapped
slice. For example, an immediate stored as a big-endian 16-bit field in the
third and fourth instruction bytes maps raw bits 8..15 to wire bits 16..23 and
raw bits 0..7 to wire bits 24..31.

Each declared operand occupies one position in the binding/result vector,
including implicit constants. A successful `pack_operand` maps an admissible
logical value to a raw unsigned bit pattern; signed logical values use
sign-extended two's-complement `uint64_t` representation. Scaling is exact.
The inverse validates the same domain constraints, register bank and exclusions.
Implicit constant operands have no slices and consume no bytes.

After the masked prefix, ULEB128 and SLEB128 operands, if any, are written/read
in declaration order. The width-dependent byte maximum is ceil(width/7), not an
unbounded terminator search. The decoder rejects overflowing and overlong
values, including nonzero unused unsigned terminal bits or unused signed
terminal bits inconsistent with sign extension. By default it also compares
the received bytes with their canonical re-encoding and rejects non-minimal
representations. Operands marked `LebPolicy::padded` accept legal redundant
groups (e.g. WebAssembly's `83 00` for unsigned 3); normal encoding still
emits the shortest sequence. `encode_exact` reproduces the validated padded
representation. All signed/unsigned shifts operate on
unsigned bit patterns, including 64-bit extrema. Fixed fields are validated
before tails so a known-invalid field does not cause a spurious request for
more input.

## Selection and streaming

The decoder uses a mask-keyed first-byte index. Each form contributes to
one (mask, fixed-first-byte) leaf; only matching leaves are searched. Within
those leaves candidates are evaluated by explicit priority (largest first).
Declaration order is never precedence. Direct aliases are not separate
decode candidates; their model-validated equivalent canonical target is
returned instead.

A fully matching active form succeeds if there is no competing complete form
or still-viable partial form at the same or higher priority. A partially
matched competing form returns `need_more`, even if a lower-priority shorter
form is complete. A rejected fixed field or LEB operand falls through to the
next candidate. A matching active opaque/external form blocks lower-priority
forms because the codec cannot determine its unknown operand constraints or
semantics. Inactive modes/features do not block active forms.

If the profile declares length classifiers, the decoder first examines their
common prefix, reports that prefix length when incomplete, then reports the
exact recognized instruction length when input is truncated. Once complete,
the form search sees only the declared instruction bytes, not subsequent
instructions. A recognized unsupported length or unmodeled opcode produces
`unsupported`; an unmatched classifier produces `invalid`. This is not
automatic resynchronization: the caller must explicitly decide what to do on
failure.

Errors never consume bytes. The statuses distinguish:

- `need_more`: more stream input is necessary; `required` is a lower bound
  (at least the next byte), not a promise that that much input is sufficient.
- `reserved`: a known active prefix matched but operand restrictions or
  selected wire representation policy were violated.
- `unsupported`: a recognized form is unavailable (opaque/external or
  inactive architecture configuration), or a declared length has no
  executable coverage. A non-wire-described metadata form
  cannot claim arbitrary bytes.
- `invalid`: no matching form.
- `ambiguous`: multiple valid form identities remain, or an explicit encoding
  is shadowed/incomplete and cannot re-decode to its requested identity.
- `bad_operands` / `not_found`: invalid arguments or unknown form/mnemonic.

A successful decode records the canonical form ID, mnemonic, typed logical
operand values, exact consumed bytes and length. It may also record bounded,
unconsumed `lookahead`: bytes actually examined beyond the selected
instruction while ruling out higher/equal-priority competitors. Advance a
stream by `consumed`, not by the size of `original + lookahead`.

## Exact and canonical encoding

`encode(form_id, operands)` requests a specific form. `encode_mnemonic`
searches executable forms at the lowest successful canonical rank and rejects
ties between different form identities. An equivalent alias/canonical pair
can be coalesced because the model validates equivalent wire and operand
contracts. Literal encoding performs a defensive decode check: the result
must be one complete instruction with matching canonical identity and
logical operands. Bytes that are shadowed by a higher-priority form are not
presented as successful encodings of a different form.

A decoded short form can require stream lookahead to establish its length.
`encode_exact(decoded)` revalidates the consumed bytes **with the retained
lookahead**, checking form, mnemonic, operands, consumed length and reproduced
lookahead. It returns only the original consumed bytes, not the following
bytes. Altered evidence that changes the decoded identity or adds unexamined
bytes is rejected; this is consistency checking, not authentication.
Re-decoding the returned short instruction in isolation may need more bytes.
The ordinary standalone `encode` API will reject a short form whose isolated
bytes cannot select its identity.

## Symbolic relocation records

`encode_symbolic` accepts numeric operands or `Symbol{name, addend}`.
Only an explicitly declared relocation on nonconstant fixed-field bits
can accept a symbol. LEB tails are intentionally not relocatable by this
reference codec. A symbolic operand must have an admissible zero logical
placeholder. The output contains that placeholder, not a truncated addend,
and a separate fixup record with:

- operand/symbol/relocation names and signed addend;
- raw width, signedness, scale and exact wire slices;
- PC-relative flag, start/end-relative base selection and signed PC bias.

The consumer owns symbol resolution and relocation evaluation. Once applied,
resolved bytes must still satisfy their selected form and decode identity;
a zero-placeholder check does not prove that every possible relocated value
is valid. No object writer, relocation applier, or execution engine is
embedded in the reference codec.

## Coverage boundaries

The normalized executable kernel handles fixed/mixed prefixes, arbitrary
discontiguous bit slices, signed/unsigned scaled domains and canonical
ULEB/SLEB tails. A profile may describe other encodings as explicit opaque
external/metadata-only forms. This is not a full x86 prefix/ModR/M/SIB,
packetized execution, or GPU decoder, nor does it implement ISA semantics or
assembly parsing. Such forms need a separately verified codec provider or a
future normalized IR extension, not a guessed inverse encoding.
