# Data exchange kernels

Millstone is a collection of embeddable C interfaces, not a single universal
serializer or a network service. This series adds separate kernels for
exchange documents, binary data, serialization schemas, transfer syntaxes,
framing, provenance metadata, and scientific/analytical containers.

## Architecture

```text
application value / document / table / graph
             |
   typed model or native format-specific representation
             |
     schema + validation / compatibility (optional)
             |
     format codec / transfer syntax -> payload bytes
             |
     logical envelope (version, format, schema, correlation, content type)
             |
     frame / container (record boundaries, offsets, length, validity)
             |
     file, IPC or transport (outside these codecs)
```

The [typed exchange core](data-exchange-core.md) provides the shared C11
preorder value tape and codec registry, byte cursors, scalar representations,
maps, arrays, records, mixed markup, tables and symbolic graph references,
pull events, explicit transcode loss policy and deterministic structural
fingerprints. Three **ready-to-register** adapters are provided:
exact-number JSON, native CBOR and native MessagePack. Other formats expose
their own native kernel interfaces rather than being falsely treated as
generic JSON. A consumer such as Skemata can register additional adapters
against the versioned registry or use the kernels directly. Schema
compilers and runtime validation remain independent of encoding.

## Coverage by format family

"Profile" means that the supported syntax/wire subset is defined in its
manual; it is not blanket specification compliance. Many formats require a
separate schema, compression implementation, dictionary, layout metadata, or
external execution environment. An inspector validates structural boundaries,
not all logical values encoded within an opaque region. Existing public
APIs remain in place; new implementations do not replace them with a
different ABI.

### Textual exchange and structured documents

See the [text exchange format ledger](data-exchange-text-formats.md) and
its per-format manuals. JSON, XML, YAML, TOML, S-expressions, INI, CSV and
TSV are already present, with new CSV/TSV/INI writer interfaces and a new
exact-number JSON codec. JSONC, JSON5, EDN, RON, HOCON, CUE, Nix and Ion text
have bounded literal profiles. KDL, SYLK, LDIF, JSON-LD, Turtle,
N-Triples and N-Quads have dedicated profile-specific interfaces.
JSON-LD does not fetch remote contexts; configuration language profiles do
not evaluate programs. Full YAML, HOCON/CUE/Nix evaluators and complete
JSON-LD/RDF algorithms are not claimed.

### Binary exchange

| Format | Kernel | Scope |
|---|---|---|
| BSON | [bson-native](mulib-bson-native.md) and existing bson | Typed BSON wire elements, binary and document/array builder |
| CBOR | [cbor-native](mulib-cbor-native.md) and existing cbor | Native RFC 8949 items, typed scalars, tags, indefinite items, separate JSON-profile compatibility |
| MessagePack | [messagepack-native](mulib-messagepack-native.md) and existing messagepack | Native scalars, raw floats, byte strings, extensions and collections |
| Bencode | [bencode](mulib-bencode.md) | Canonical byte strings, integers, sequences and dictionaries |
| RLP | [rlp](mulib-rlp.md) | Canonical Recursive Length Prefix item/list wire codec |
| UBJSON | [ubjson](mulib-ubjson.md) | Profile, including flat container optimization |
| BJData | [bjdata](mulib-bjdata.md) | Little-endian typed/count profile, unsigned/half/byte |
| Binn | [binn](mulib-binn.md) | Standard v3 container layouts and current compressed keys |
| Smile | [smile](mulib-smile.md) | Nonsharing profile; no shared-reference tables or full big-number/binary modes |
| Ion binary | [ion-binary](mulib-ion-binary.md) | Ion 1.0 structural representation, annotations, symbol IDs and typed nulls; no full symbol resolution |
| FlexBuffers | [flexbuffers](mulib-flexbuffers.md) | Validated reference/map/vector readers; scalar/blob/string/uint vector root builders |
| BARE | [bare](mulib-bare.md) | Wire primitives for caller-described schemas |
| XDR | [xdr](mulib-xdr.md) | Big-endian scalar/opaque and alignment primitives |
| SSZ | [ssz](mulib-ssz.md) | Fixed values, bitlists and offset primitives; not SSZ schema or Merkleization engine |

### IDLs, schema and validation

The [IDL and validation guide](exchange-idl.md) documents new native
record parsers and reflection for Proto3, Thrift, ASN.1, WIT and CDDL,
Avro schemas and directional reader/writer resolution, JSON Schema
structural validation and optional real libxml2 validation for XSD 1.0,
RELAX NG and restricted Schematron. Existing ASDL and WebIDL source
compilers (plus WIT generation) are retained. The IDL parsers intentionally
reject unsupported language constructs; the compatibility check is
conservative and does not infer migrations or default insertion.

### Schema-directed wire encodings

| Format | Kernel | Scope |
|---|---|---|
| Protobuf | [protobuf](mulib-protobuf.md) | Existing fields plus groups, signed/packed helpers; independent .proto schema parser |
| Thrift | [thrift-wire](mulib-thrift-wire.md) | Binary + Compact wire primitives |
| Avro | [avro](mulib-avro.md) | Binary primitive and block encodings (OCF separate) |
| ASN.1 BER/DER/CER | [ber](mulib-ber.md), [der](mulib-der.md) | TLV, primitive/constructed and canonical restrictions as documented |
| ASN.1 PER | [asn1-per](mulib-asn1-per.md) | Constrained unaligned PER building blocks; not schema-generated UPER/APER codec |
| ASN.1 OER | [asn1-oer](mulib-asn1-oer.md) | Octet encoding primitives, length and integer |
| ASN.1 XER | [asn1-xer](mulib-asn1-xer.md) | XML encoding scalar primitives |
| FlatBuffers | [flatbuffers](mulib-flatbuffers.md) | Bounded table/vtable/vector/string primitives and builder support |
| Cap'n Proto | [capnproto](mulib-capnproto.md) | Segment/framing/pointers profile |
| SBE | [sbe](mulib-sbe.md) | Message header and fixed field/group wire helpers |
| Bond | [bond](mulib-bond.md) | Bounded compact binary wire primitives |
| DDS CDR | [cdr](mulib-cdr.md) | Encapsulation, alignment, primitives and bounded strings |
| Etch | [etch](mulib-etch.md) | Framing and documented wire tags/primitives |

The [SchemaWire primitives](mulib-schemawire.md) share generic DataWire
cursor, varint and endian logic. A transfer syntax implementation is not
a schema compiler, and these APIs do not claim comprehensive generated
record codecs for every schema language.

### Framing, envelopes, RPC and authenticated formats

The [envelope/framing guide](data-exchange-envelopes.md) covers logical
metadata, schema IDs, correlation IDs, limits, content encoding callbacks,
unkeyed content digests, Netstrings, COBS, NDJSON, RFC 7464 JSON text
sequences, RFC 8742 CBOR sequences, MIME multipart, CloudEvents, JSON-RPC,
gRPC and SOAP. Existing transport-facing SOAP and gRPC-Web kernels remain
separate. JOSE/JWS/JWE and COSE support specifically documented HMAC,
direct AES-GCM, Mac0, Encrypt0 and Sign1 callback profiles, not every
JOSE/COSE algorithm or JWT/PKI trust policy. A parsed envelope, checksum
or structural validation alone is never authentication.

### Analytical and scientific containers

See the [container format support matrix](data-exchange-containers.md) for native array/metadata readers and
writers, Avro OCF, Arrow IPC, Feather, NPY/NPZ, SafeTensors, Zarr,
GGUF, Parquet, ORC, NetCDF and HDF5. Full arbitrary physical encodings,
compression and query engines are separate; use the explicit supported
profile/optional native adapter appropriate to the file.

## Integration and tests

Include only the headers you need. Define each implementation macro in
exactly one C translation unit, and include declarations from C++17
consumers. Static-inline modules need no implementation macro; their
dependency modules may need one. Shared buffers, JSON, crypto and UTF-8
use existing Millstone contracts. Optional external backends are explicitly
selected and do not become default prerequisites.

From `millstone/`:

```sh
make check-exchange
# Optional external libraries (when installed):
make check-exchange-xml
make check-exchange-openssl
make check-exchange-containers-native
```

The independent interoperability scripts in `tests/` use optional Python
reference packages, not required runtime dependencies of the kernels.
The focused CMake tests are also registered with CTest.
The portable test gate covers known wire fixtures, malformed/truncated
input, bounded resources, failure-atomic cursors/output and round trips.
Do not infer universal standards certification, production authentication,
or full monorepo validation from the focused suite.
