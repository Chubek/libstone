# Data exchange core

[Manuals](README.md) · [Data exchange format families](data-exchange.md)

These are independent header-only C11 kernels. All interfaces here are
static inline; define **MULIB_IMPL_UTF8** in one translation unit for typed
values, JSON and binary readers. Define **MULIB_IMPL_BUFFER** for the native
CBOR/MessagePack item writers used by stand-alone consumers, and
**MULIB_IMPL_SHA** for the SHA-256 fingerprint. The native item readers and
the exchange binary adapters themselves do not allocate. The dependencies
are normal headers; no process-global registries, dynamic library loading,
network, filesystem, or code execution is implicit.

| Header | Responsibility |
|---|---|
| `mulib-datawire.h` | Checked wire reader/writer, 1–8 byte unsigned integers, ULEB128 and ZigZag, alignment, generic length-tag-value, offset tables and bitmaps |
| `mulib-exchange-value.h` | Rich ordered typed tape, arena, shape and graph validation |
| `mulib-exchange-events.h` | Begin/scalar/end pull iterator over validated immutable tape |
| `mulib-exchange-registry.h` | Caller-owned versioned codec descriptors and explicit transcode loss policy |
| `mulib-exchange-json.h` | Strict RFC 8259 JSON preserving arbitrary-precision number lexemes and duplicate member order |
| `mulib-exchange-binary.h` | Typed RFC 8949 CBOR and MessagePack adapters using the native item readers |
| `mulib-exchange-canonical.h` | Ordered structural identity byte stream and SHA-256 |

## Model

A document is a single rooted, contiguous preorder array of
`mulib_ex_node`. The child count refers to immediate children, not
descendant count. `mulib_ex_subtree` computes an exclusive subtree end.
An array's children are values; a map's children alternate arbitrary
keys and values. Duplicate keys and insertion order are preserved by design.
A record contains FIELD nodes with a name and/or numeric field ID; each field
contains one value. A TAG or ANCHOR has one child and an unsigned ID.
REFERENCE is a leaf whose ID must resolve to exactly one ANCHOR in the
document; forward references and symbolic cycles are legal and never
expanded. An ELEMENT has a length-delimited UTF-8 name; ATTRIBUTE nodes
precede its other children and have exactly one TEXT child. A TABLE
specifies its column count in `u` and contains ROWs with that many
immediate children. These are structural contracts, not XML name validation,
graph isomorphism, a record schema or SQL type checking.

A scalar may be NULL, MISSING, Boolean, signed/unsigned 64-bit integer,
a negative integer `-1-u` beyond signed 64-bit range, exact NUMBER
lexeme, raw IEEE floating-point bits (16/32/64), TEXT, BYTES, UUID (16 bytes),
DECIMAL (signed coefficient in `i` and decimal exponent in `aux`),
TIMESTAMP (Unix seconds in `i` plus 0..999999999 nanoseconds in `aux`),
SIMPLE (non-Boolean/null CBOR simple code), or EXTENSION (MessagePack type
byte in `u` plus opaque payload bytes). Unused payload fields must be zero.
All slices are length-delimited; embedded NUL is legitimate. Integer/decimal
identity and missing/null are not collapsed to floating-point or a JSON tree.
The tape does not pretend to contain every schema or format's semantics:
native schema-directed codecs may use their own representations.

`mulib_ex_validate` checks shape, UTF-8, numeric grammar, typed payloads,
all child counts, graph reference resolution and uniqueness, and a hard
node count, byte count, nesting and work budget. It rejects trailing roots.
The graph check costs at most the configured work budget, no graph expansion.
The maximum supported nesting is 128 (default 64); default 65,536 nodes,
16 MiB data, 32 MiB wire, 4 MiB work units. Bytes and work are independently
bounded: the effective maximum is the tighter limit. `bad` reports a
zero-based node index for structural or work-limit failures, not an input
byte offset. No canonical sort or duplicate-key normalization occurs.

A fresh arena has caller-provided arrays and zero counts. `mulib_ex_push`
copies nonempty slices, does not allocate or validate the entire tape;
`mulib_ex_validate` must succeed before use. On success decoded node
pointers refer to stable arena storage until it is reused. Decode copies
input values to the appended arena region, and commits counts/output only
on success; unused scratch bytes/nodes may be modified. The input, node
array, byte arena and output buffers must be distinct except the documented
overlap-safe datawire operations. Caller-owned arrays must actually contain
the advertised capacities.

## Registry and conversion policy

Create a registry from an array of descriptor pointers and zero count.
Descriptors are ABI 1, contain stable format ID/version/media-type strings,
capabilities, provider state and decode/encode functions. Registering a
duplicate ID fails; unregister by ID does not free descriptor or state.
The registry borrows these objects; they must outlive registration/active
calls. Configure once, then use from concurrent readers only if provider
state is also safe. There is no automatic negotiation or dynamic code
loading; callers choose formats and schemas. CAP_SCHEMA means the provider
requires an explicit provider-specific immutable schema. Codecs are
trusted C callbacks, not a sandbox.

The typed API returns `MULIB_EX_OK` (0) or negative status:
INVALID, SYNTAX, LIMIT, UNSUPPORTED, LOSS, PROVIDER, NOT_FOUND.
`mulib_ex_options.allowed_loss` defaults to zero. A conversion that reports
a loss outside the caller's allowlist returns LOSS. Report flags separately
describe type collapse, precision, order, metadata, unknown values, graph
identity, and loss of value lexical form. An unsupported representation is
not silently dropped even when some loss flags are allowed. The generic
registry validates provider-produced bounds/tapes and output lengths, but
cannot prove the behavior of an arbitrary native provider.

`mulib_ex_transcode` uses caller scratch and a temporary copy of arena
counts. Neither the final byte buffer, written count nor loss flags are
changed on failure, and arena counts are not committed. Direct generic
encode may touch its scratch destination before detecting callback failure;
the included JSON/CBOR/MessagePack writers preflight size and policy first.
Transport, framing, envelope signing and schema registration are separate
layers.

## Included adapters

| ID | Input/model | Output limits |
|---|---|---|
| json-exact | Strict UTF-8 JSON, exact numbers, duplicate ordered keys, decoded Unicode escapes incl. surrogate pairs | Null, bool, text, NUMBER, arrays and text-key maps; I64/U64/NEGINT/DECIMAL convertible without rounding only with TYPE loss allowed. Nonfinite, binary floats, bytes, refs, extensions, records and nontext keys explicitly unsupported. |
| cbor-native | Definite/indefinite strings/collections, all unsigned/negative ranges, tags, simple codes, raw half/single/double bits; uses native RFC 8949 reader | Definite/minimal heads, ordered maps, same float bits, exact integral NUMBER conversion subject to TYPE loss; CBOR tags preserved. Node kinds not naturally expressible are rejected. |
| messagepack-native | Native bytes/text, arrays/maps, full wire integer range, raw float32/64, extension byte+payload | Minimal-sized integer/container heads, opaque extension payloads; tags, half floats, negative integers below INT64_MIN and nonintegral NUMBER unsupported. |

JSON lexemes `42` and `-2` can become native integers only with explicit
TYPE loss. JSON decimal fractions and exponent spellings, `-0`, and integer
magnitudes outside the supported destination range are rejected rather than
rounded. Positive signed native integers become unsigned wire values with
TYPE loss. JSON whitespace and escape spelling and binary wire chunking
are syntax, not typed data: byte-for-byte reconstruction is not promised.
CBOR/MessagePack native parsers enforce their own maximum nesting and may
rescan subtrees. Adapter work is charged for wire spans at each step.
Native emitters do not sort map keys or perform preferred float shortening.

## Structural identity and events

The event iterator validates once and yields BEGIN, SCALAR, END with
zero-based indexes/depth; an empty container yields BEGIN and END too.
Borrowed nodes must remain immutable. The iterator is pull-streaming over
an already materialized tape, not a parser for partial network input.

The ordered canonical emitter validates and checks the whole encoded
length before calling a sink. Its private identity profile starts with
the NUL-terminated domain "MuLIB/Exchange/Ordered/1", a big-endian
u64 node count, then for each node: u8 kind, u64 child count, u64 slice
length, u64 unsigned payload, u64 signed payload modulo 2^64, u32 auxiliary
payload modulo 2^32, and slice bytes. No native struct padding is hashed.
Sink cancellation stops traversal; side effects from earlier sink calls
cannot be rolled back. Fingerprinting streams it through SHA-256. It
preserves ordered keys, float bits and anchor IDs, so is not a map-order
normalizer, graph-isomorphism digest, JCS (RFC 8785), or deterministic CBOR.
A digest is not a signature, MAC or authenticated envelope.

## Wire layout

Datawire operates with borrowed slices and fixed caller buffers.
`mulib_dw_take` and `put` use byte counts, never infer lengths.
Multi-byte operations have explicit endian selection. ULEB128 accepts
up to 10 bytes, detects overflow/truncation, and can require minimal
encoding. ZigZag is total across signed 64-bit range. Alignment must be
a nonzero power of two; read can require zero pad bytes. Generic TLV
is ULEB128(tag), ULEB128(size), payload, not a claim that BER or Protobuf
uses that wire record. TLV and cursor error paths leave the position and
result unchanged. Offsets must be monotone and within payload; optional
full coverage requires first offset 0 and last offset payload length.
Validity bitmap functions use least significant bit first, check indexes,
and do not treat NULL as all-valid. For other transformations reuse
`mulib-bitpack.h`, `mulib-deltacodec.h`, `mulib-rle.h`,
`mulib-endian.h`, `mulib-varint.h`, `mulib-base64.h` and the existing
compression and hash kernels.

## Demonstration and evidence

From the Millstone directory:

```sh
make build/mulib-data-exchange
./build/mulib-data-exchange
# a1 61 78 18 2a
# loss flags = 0x1
make build/test-exchange-core build/test-exchange-binary
./build/test-exchange-core
./build/test-exchange-binary
```

The two tests cover transactional cursor failures and overflow, graph
validation, symbolic cycles, structural fingerprints, pull events, exact
large JSON numbers, UTF-8 and Unicode escapes, malformed and truncated
input, policy-denied conversion, integer/bytes/tags/extension/NaN
round-trips, and known CBOR/MessagePack vectors. No broad format standards
certification is implied.
