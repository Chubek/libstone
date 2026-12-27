# Data exchange: framing, logical envelopes and authenticated formats

The **data model** describes values; the **codec** encodes them as bytes;
**framing** identifies consecutive records on a byte stream; the **envelope**
carries context such as a schema ID, media type and correlation ID. Transport
(TCP, files, HTTP, Kafka, etc.) is separate. Neither a well-formed record nor
an unauthenticated checksum proves that a trusted peer sent it.

All new modules are C11 single-header kernels with one implementation switch
per translation unit. Use each `MULIB_IMPL_*` symbol before that header's first
implementation-bearing inclusion. Borrowed outputs remain valid only while
their input storage lives; owned JSON values and byte buffers use the ordinary
MuLIB destructor/free routines. Limits and error contracts are documented on
each declaration.

## Logical envelope metadata and integrity

[`mulib-data-envelope.h`](../kernels/mulib-data-envelope.h) defines a transport-
neutral view rather than introducing a new wire protocol. It separates
`format_id`, logical version, `schema_id`, `correlation_id`, media type, extra
headers, encoded-body bytes, declared wire and decoded lengths, content
encoding and the integrity descriptor.

- `mulib_envelope_validate` checks unique lower-case extension headers,
  refuses collisions with built-in fields, validates UTF-8 metadata, and
  checks configurable header, metadata, wire and decoded-size limits.
- `mulib_envelope_digest` computes CRC-32 (big endian) or SHA-256 on the
  encoded body; `mulib_envelope_check_integrity` distinguishes absent,
  matching, mismatching and invalid digests. Both are unkeyed; neither
  authenticates the sender or the metadata.
- `mulib_envelope_decode` verifies lengths and any supplied digest before
  raw identity copy or explicit bounded codec callback. No codec is guessed,
  and callback output only commits if the declared decoded length matches.
  Codec callback owners must impose codec-specific memory/window/work
  limits and reject trailing compressed data. This layer itself is not a
  compression codec.

The caller maps an actual protocol's header/body semantics into this view.
Metadata media types and schema IDs are logical identifiers, not automatic
application schema validation. Use JWS/COSE or an authenticated transport
when authenticity is required.

## Netstrings and COBS

[`mulib-netstrings.h`](../kernels/mulib-netstrings.h) reads one complete
`<decimal length>:<binary bytes>,` prefix. It refuses leading zeroes,
overflow, exceeded limits, non-decimal lengths and invalid terminators. It
can return "incomplete" without consuming input. Example binary-safe payload
`hello` yields `5:hello,`.

[`mulib-cobs.h`](../kernels/mulib-cobs.h) implements ordinary Consistent
Overhead Byte Stuffing with a trailing zero delimiter. For bytes
`11 22 00 33`, the result is `03 11 22 02 33 00`. It validates block
lengths before decoding, handles zero-length payloads and full 254-byte
nonzero runs. The writer emits a final empty block following an exact full
nonzero run; shorter equivalent encodings are accepted. Input and output
storage must be disjoint for these raw-pointer codec APIs. Neither framing
format adds a checksum.

## JSON and CBOR text/data sequences

[`mulib-json-seq.h`](../kernels/mulib-json-seq.h) offers:
- RFC 7464 encoder/strict complete-buffer reader: each record starts with
  RS byte 0x1e, contains exactly one parsed JSON text (pretty embedded
  newlines are allowed), and ends in LF. It deliberately refuses malformed
  records rather than silently skipping to the next RS. In particular,
  unterminated top-level numbers are not accepted.
- NDJSON: one parsed JSON text per LF or CRLF line. Newlines inside record
  syntax, stray CR, blank lines and missing final LF are rejected.
  The original `mulib-ndjson.h` remains a permissive borrowed line iterator
  with no JSON validation.

The existing JSON codec's value model uses finite IEEE doubles and its
parser's own resource limits. Exact lexical JSON is not preserved by
parse/stringify. Use the existing raw NDJSON iterator for unvalidated text
inspection only.

[`mulib-cbor-seq.h`](../kernels/mulib-cbor-seq.h) uses native CBOR wire
item scanning, not the old JSON-only CBOR codec. It walks concatenated
self-delimiting values (including byte strings, tags and supported indefinite
containers), returns borrowed full encoded item spans and appends exactly
one validated item preserving its source bytes. Limit applies to a single
item. Invalid/truncated/unsupported data stops iteration; no resynchronization
or tag interpretation. See the native CBOR kernel for its item semantics.
RFC 8742 allows empty sequences: EOF is distinct from malformed input.

## MIME multipart and SOAP

[`mulib-mime-multipart.h`](../kernels/mulib-mime-multipart.h) provides a
generic RFC 2046 CRLF multipart reader and writer, beyond the existing
`mulib-multipart.h` form-data profile. It exposes raw ASCII MIME header
lines (folded continuation lines supported), binary body spans, closing
delimiters, bounded header scans and configurable serialization limits.
Preamble and epilogue are ignored. It refuses invalid header lines and body
delimiter-prefix collisions when writing. It does not recursively decode
nested multiparts, parse per-part content-disposition parameters, decode
Content-Transfer-Encoding or generate boundaries. Caller supplies a safe
boundary and interprets the returned raw headers.

The existing [SOAP kernel](mulib-soap.md) already builds and validates SOAP
1.1/1.2 XML envelopes, direct Fault structure and HTTP request/response pairing.
Use its trusted-fragment builder/escaping APIs; envelope validation is not
application XML schema validation or WS-Security.

## CloudEvents and JSON-RPC

[`mulib-cloudevents.h`](../kernels/mulib-cloudevents.h): CloudEvents 1.0
structured JSON envelope with required context attributes, ASCII URI/URI
reference grammar, RFC3339 date/time syntax and ranges (leap-second spelling
is recognized, without calendar leap-second tables), media type/parameters,
mutually exclusive JSON `data` and canonical padded `data_base64`. Supports
structured batches, int32/Boolean/string extension values and a bounded
lowercase extension-name profile. Optional null context values are rejected.
Top-level duplicate properties are refused by `mulib_cloudevents_parse`;
validate-only inspection cannot recover duplicates lost by a caller's JSON
parser. The application payload's schema, URI resolution and transport
binding are outside this module.

[`mulib-jsonrpc-envelope.h`](../kernels/mulib-jsonrpc-envelope.h) checks
JSON-RPC 2.0 requests, notifications, results, errors and homogeneous batches
without HTTP. It distinguishes missing ID from JSON null and correlates
individual request/reply IDs. Use string IDs for exact large values because
the JSON model uses doubles. Request-side reserved RPC methods are allowed
for system extensions. It does not perform application method dispatch,
ensure globally unique IDs or route batches across connections. The existing
[JSON-RPC HTTP kernel](mulib-jsonrpc.md) adds client calls and complete
response correlation across batches. The existing [gRPC kernel](mulib-grpc.md)
has bounded five-byte message framing, a compression bit and binary unary
gRPC-Web support (not a native HTTP/2 gRPC stack or a Protobuf implementation).

## Authenticated formats: JOSE and COSE

Both modules dispatch through the existing versioned MuLIB secret crypto
provider. The application pins an expected algorithm and selects a key
independently of untrusted envelope metadata. Inspection is **not**
authentication. Verify/open APIs commit payload bytes only after a successful
MAC/tag/signature check.

[`mulib-jose.h`](../kernels/mulib-jose.h):
- Compact JWS with HS256, HS384, HS512 and sufficiently long HMAC keys. The
  protected header is a JSON object with algorithm and optional
  `typ`/`cty`/`kid` string parameters. Duplicate names, unexpected
  parameters, unsupported critical extensions, padding in base64url,
  unsigned "none", detached payloads and unencoded payloads are refused.
- Compact JWE with `alg=dir`, `enc=A128GCM` or `A256GCM`, empty encrypted-key
  segment, exactly 12-byte caller-supplied nonce and 16-byte tag. The encoded
  protected header is AEAD associated data. Caller **must use a nonce unique
  per key**, and provider support is checked by actual operation.
- No JWK processing, key agreement, public-key JWS signing, compression,
  JOSE JSON serializations, JWT claims, issuer/audience checks or key trust
  discovery. `mulib-secret-jose.h` remains the previous fixed JWT-header
  HS256 profile.

[`mulib-cose.h`](../kernels/mulib-cose.h):
- COSE_Mac0 HMAC 256/384/512 with algorithm labels 5/6/7 and RFC MAC_structure.
- COSE_Encrypt0 AES-128/256-GCM (labels 1/3), explicit unique 12-byte nonce,
  RFC Enc_structure, ciphertext with appended tag.
- COSE_Sign1 uses a caller-supplied trusted algorithm-specific native
  signature callback over RFC Sig_structure. No substitute MAC or algorithm
  emulation. The callback must correctly implement its selected signature
  algorithm and COSE raw-signature representation. Tests use actual OpenSSL
  Ed25519 for the conventional COSE algorithm -8.
- Tagged structures are produced; matching tagged or untagged structures
  accepted with caller-selected kind. Strict profile: definite-length
  items, protected map exactly algorithm label 1, unprotected map allows
  optional kid and Encrypt0 full IV, bounded inline body and user-supplied
  external AAD. No detached payloads, countersignatures, critical extensions,
  partial IV, COSE multi-recipient or multi-signature objects, trust policy.
- These are interoperable restricted profiles, not full JOSE/COSE suites.
  The native provider supports AES-128-GCM; AES-256-GCM is exercised through
  the optional existing OpenSSL provider. No new runtime crypto dependency
  for the portable default build. Key management, nonce persistence and
  enclave/HSM selection belong to the embedding application.

## Build and verification

From `millstone/`:

```sh
make build/test-data-exchange-envelopes
./build/test-data-exchange-envelopes

cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -Ikernels \
  -DMULIB_TEST_COSE_OPENSSL tests/test-data-exchange-envelopes.c \
  -lcrypto -lm -o /tmp/test-exchange-envelope-evp
/tmp/test-exchange-envelope-evp
```

The test includes independent JWS/JWE/COSE wire-vector checks using Python
HMAC/AES-GCM/Ed25519-generated expected bytes, authentication tamper checks,
over 3,000 COBS round trips, bounded record and metadata rejection tests,
and an adversarial parser smoke corpus. It uses synthetic keys/payloads only.

Primary specifications: RFC 7464, RFC 8742, RFC 2045/2046, RFC 3339,
[CloudEvents v1.0](https://github.com/cloudevents/spec/tree/v1.0.2/cloudevents),
[JSON-RPC 2.0](https://www.jsonrpc.org/specification), RFC 7515/7516/7518,
RFC 9052/9053, and [netstrings format](https://cr.yp.to/proto/netstrings.txt).
