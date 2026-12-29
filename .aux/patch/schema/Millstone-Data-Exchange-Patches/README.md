# Millstone Data Exchange Patch Series

Repository: [Chubek/libstone](https://github.com/Chubek/libstone)  
Base revision: `f5466f86b81397eee134e06785f125fe5a7560f5` (Implemented: GED global encoder/decoder)  
Final local development revision: `caa3987d9dcf9d3ae2900158dccf933dc0c3d92c`

This series adds **83 public C11 kernels**, 2 private support headers, and
extends 6 existing format kernels under `millstone/kernels/`. In total the
series changes 207 paths, with 20,635 insertions and 24 deletions. The
Millstone manifest is updated from 2,700 to 2,783 registered modules.

## Apply

Unzip this archive. From the root of a clean libstone checkout:

```sh
git status --short
git am /path/to/Millstone-Data-Exchange-Patches/patches/*.patch
make -C millstone check-exchange
```

All nine patches are ordered and intended to be applied as a series.
Replay was checked against the exact base above. If you have advanced
master, apply normally to your working branch and resolve any unrelated
upstream conflicts. Nothing was pushed.

Alternatively, apply **only** the combined diff:

```sh
git apply --check /path/to/Millstone-Data-Exchange-Patches/Millstone-Data-Exchange-combined.diff
git apply /path/to/Millstone-Data-Exchange-Patches/Millstone-Data-Exchange-combined.diff
```

The combined diff is the same final change, not an additional patch.
To verify an exact-base replay, compare `git rev-parse HEAD^{tree}` to
`EXPECTED-TREE.txt` after applying the ordered Git patches.

## Patch map

| # | Scope |
|---|---|
| 0001 | Typed data tape, checked wire cursors, exact-number JSON, codec registry, ordered structural identity and pull events |
| 0002 | Text formats: JSONC, JSON5, EDN, RON, HOCON, CUE, Nix, Ion text, KDL, LDIF, SYLK, JSON-LD and RDF text; CSV/TSV/INI writers |
| 0003 | IDLs and validation: Proto3, Thrift, ASN.1, WIT, CDDL, Avro, JSON Schema, optional libxml2 XSD/RELAX NG/Schematron; evolution/compatibility |
| 0004 | Schema-directed encodings: Avro, Thrift, BER/DER/CER, PER/OER/XER, CDR, SBE, Bond, Etch, Cap'n Proto; Protobuf and FlatBuffers extensions |
| 0005 | Native BSON/CBOR/MessagePack, UBJSON/BJData, Ion binary, Bencode, Binn, Smile, FlexBuffers, RLP, BARE, XDR, SSZ |
| 0006 | Typed JSON/CBOR/MessagePack registry adapters, policy-controlled transcode, native round-trips and independent oracle tests |
| 0007 | Logical envelopes, Netstrings, COBS, NDJSON/JSON sequences, CBOR sequences, MIME, CloudEvents, JSON-RPC, JOSE/JWS/JWE and COSE |
| 0008 | Array metadata, NPY/NPZ, SafeTensors, Zarr, Avro OCF, GGUF, Arrow IPC, Feather, Parquet, ORC, HDF5/NetCDF and ZIP compatibility |
| 0009 | Complete manifest registration, documentation/index integration, Make/CMake test gates, C++ linked consumer, optional native backends |

Existing Millstone JSON, YAML, TOML, XML, S-expression, ASDL, WebIDL, SOAP,
gRPC and other compatible kernels are retained and used rather than duplicated.

## Documentation and support boundaries

After applying the patches, start at
`millstone/manual/data-exchange.md`.
It links to:

- `data-exchange-core.md`: model, registry, exact numbers and wire concepts
- `data-exchange-text-formats.md`: text profiles and existing codecs
- `exchange-idl.md`: schemas, IDLs and directional compatibility
- `data-exchange-envelopes.md`: framing, logical envelope and crypto boundaries
- `data-exchange-containers.md`: detailed container format support matrix
- Individual per-kernel manuals specifying dependencies, API/ownership and limits

The portable kernels are real implementations, but this is **not a blanket claim
of full compliance with every named format specification**. In particular,
complex textual languages implement bounded data-literal profiles; schema
compilers cover documented subsets; several binary protocols provide wire
primitives rather than complete schema-generated encoders/decoders. Arrow,
Feather, Parquet and ORC provide explicit bounded readers/physical decoding
profiles, not universal analytical storage engines. HDF5/NetCDF have optional
native C-library adapters. Full functionality of formats already provided by
other Millstone kernels is not reimplemented.

The generic typed registry ships three actual codecs: JSON, CBOR, MessagePack.
The remaining kernels expose independent APIs and can be adapted by consumers.
There is no claim of byte-for-byte reconstruction across distinct formats;
unsupported values fail, and type collapse requires explicit conversion policy.
