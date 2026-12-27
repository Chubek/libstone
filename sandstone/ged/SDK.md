# Public GED SDK and embedding contract

## Layers and ownership

* `ged::Runtime` is a shared registry; copies share the same state. It accepts
  an EDIR Profile, validated JSON/binary, filesystem path, or overlay against
  a previously installed profile. Names are unique unless replacement is
  explicit. Registration validates the complete profile before publication.
* `ged::Session` owns its immutable profile, resolved feature/mode context,
  revision, compiled EDIR codec, and opted-in provider snapshot. Replacement,
  unregistration and Runtime destruction do not invalidate existing sessions.
  Independent sessions are safe for concurrent encode/decode. A stream is
  single-writer: externally synchronize its operations.
* Configure `Limits` before creating the registry. Profiles, compiled contexts,
  serialized profile bytes, forms, stream bytes, and exact decode-cache
  entries have separate bounds. The compiled-context cache is keyed by
  revision, normalized mode/feature closure, provider epoch and external
  permission. Replacing or removing a profile retires only that revision's
  entries. Provider registration changes retire provider-enabled entries.
  The optional fixed 256-entry exact-byte table is precomputed
  by EDIR, not a second instruction decoder. The optional FIFO decode cache
  stores successful results for complete byte keys no longer than the
  profile's instruction limit. Replacing a profile cannot reuse stale keys.
  Open sessions are caller-owned, so keeping arbitrarily many sessions alive
  is not covered by the registry cache bound.
* `edir::EncodeResult` and `edir::DecodeResult` own their buffers, diagnostics,
  operands, and relocation metadata. Status/result checks are mandatory;
  bytes on a symbolic encode are not ready to emit until fixes are resolved.
  The C ABI uses opaque owned handles, borrowed getters, and no library
  allocator crossing the ABI boundary.

## C++20

```cpp
#include <ged/GED.hpp>
#include <array>
ged::Limits limits;
limits.decode_cache_entries = 256;
limits.byte_table = true;
ged::Runtime runtime(limits);
runtime.install(edir::reference_profile("rv64-mini"));
auto session = runtime.open("rv64-mini");
auto encoded = session.encode("rv64.add", std::array<uint64_t,3>{1,2,3});
if (!encoded) throw std::runtime_error(encoded.message);
auto decoded = session.decode(encoded.bytes);
if (!decoded) throw std::runtime_error(decoded.message);
```

Use `profile()`, `context()`, `revision()`, and the complete typed EDIR model
for architecture authoring and reflection. `encode_mnemonic` follows EDIR's
canonical resolution policy; explicit `encode(form_id,...)` preserves form
selection. Logical integer operands are unsigned 64-bit bit patterns
(sign-extended two's-complement for signed fields). No host endianness
conversion is performed by callers.

`encode_symbolic` accepts typed numeric or symbolic bindings. `relocate`
takes an encoded artifact, independent authoritative original bindings,
absolute instruction address, and symbol resolver. It validates every
fixup, uses EDIR's checked arithmetic, and returns a new result atomically.
A resolver returning nullopt leaves the original artifact untouched.
The returned bytes are not an object file or a relaxation decision.

`exact(decoded)` validates original bytes and observed lookahead against the
current session. `canonical(decoded)` validates the observation before using
its ordinary form encoding. If a form needs lookahead, standalone byte
emission is insufficient: use EDIR's `append_exact_sequence` with the full
neighboring observations. The stream encoder rejects unbound fixups and
does not silently alter instruction lengths.

```cpp
auto decoder = session.decoder(0x1000);
decoder->feed(encoded.bytes);
auto observation = decoder->peek();
if (observation.result()) decoder->consume(observation);
decoder->finish();
```

A successful consume requires the current token from the same decoder.
Feed, discard, context change, and consumption invalidate stale tokens.
EOF and truncation are distinct. Explicit discard is the only recovery
mechanism. The encoder has matching append/preview/take operations.
Context changes are barriers, permitted only by the EDIR session rules.

## C11 ABI version 1

Include `<ged/ged.h>` and link the installed `Sandstone::GED` target. A
pure-C translation unit is supported (the static implementation links the
C++ runtime). Standard platform ABI/compiler options must agree; do not use
short-enum ABI switches. Structs with `struct_size` must be initialized with
their respective init functions. Handles may be shared for read-only
operations as documented above. Destroy each owning handle exactly once.

| Interface | Function family | Ownership |
|---|---|---|
| Registry | `ged_runtime_create`, load file/JSON/binary/reference, derive, remove | Runtime |
| Catalog | `ged_catalog_create/count/name/destroy` | Immutable owning snapshot |
| Session | `ged_open`, revision, name, architecture, mode, feature/form/operand reflection | Session |
| Full reflection | `ged_session_profile_json` | Borrowed from session |
| Encoding | `ged_encode`, `ged_encode_mnemonic`, `ged_encode_symbolic` | Owning result |
| Decoding | `ged_decode`, explicit `ged_decode_external` | Owning result |
| Relocations | `ged_result_fixup/slice`, `ged_relocate` | Borrowed metadata; new result |
| Streams | `ged_stream_*`, `ged_encoder_*` | Owning mutable stream |
| Providers | `ged_register_provider`, `ged_unregister_provider` | Shared until snapshots expire |
| Statistics | `ged_session_cache_stats` | Copied counters |

Pointer-returning operations return NULL for API errors/allocation failure;
if a result is returned, check `ged_result_status()` for codec outcomes.
A supplied `ged_error` receives a NUL-terminated short API diagnostic.
All pointers returned by result, session and catalog getters are borrowed
until their owning handle is destroyed. They do not refer to caller input.
Bytes+length may be NULL+0 for empty buffers. Result handles outlive sessions;
a stream result's token is still specific to the originating stream.
`GED_END` and `ged_result_truncated()` distinguish stream termination and
incomplete input. Consuming a current EOF observation returns `GED_END`.
The resolver callback returns nonzero on success and writes the absolute
symbol address; zero means unresolved. It must not throw. With a NULL
resolver, relocation still validates the artifact and reports
`GED_NOT_FOUND` if any fixups need resolution.
See `examples/embed.c` for a complete ownership-safe C consumer.

## Source adapters and architecture SDK

Include `<ged/adapters.hpp>` or `<ged/adapters.h>` and link
`Sandstone::GEDAdapters`. Import literal ArchML with its actual parser,
SimpleISA with its actual parser, or a compiled DSymspec target catalog.
No trusted Scheme or Lua source is executed by these import functions.
`ImportedProfile::metadata()` exposes normalized EDIR, original adapter
notes, source provenance and expanded-form mappings. Install a profile
into a runtime and bind it to a `SourceEncoder` to compile source operation
IDs to their active EDIR form candidates. Supply exact named operand
components; missing and extra operands are rejected, and an ambiguous
equal-ranked encoding is never guessed. The C import API returns a JSON
profile, source metadata (`ged_import_source_metadata`), counts, notes and
variants; import handles own that storage.
Pass its JSON to `ged_load_json` to snapshot it into the runtime.

The full EDIR types are public through `ged/GED.hpp`: write new architecture
profiles using Profile, Feature, Register, LengthRule, Form, Operand, Slice
and Relocation. Add concrete modes/features and declared domains explicitly;
EDIR validation rejects malformed patterns and overlaps as applicable.
Profiles can be serialized independently with EDIR's JSON or checked binary
container; this is the portable on-disk compiled model, not machine-native
code.

## External provider SDK

Implement `ged::Provider` (C++) or populate `ged_provider_v1` (C) and register
a unique name matching the profile's `Form::external_codec`. A concrete EDIR
codec form cannot be overridden. Authorization is explicit in the Session
(`Runtime::open(..., true)`, or `ged_context.allow_external=1`). The
default is disabled. Normal decode and mnemonic resolution remain EDIR-only.
External decoding requires an explicit external form ID, since a forward
recipe may not establish instruction boundaries or decode precedence.
External encoding supports concrete numeric operands only.

The runtime enforces form identity, active context, operand cardinality and
declared domains, byte bounds, any declared masked prefix, input byte
identity and consumed extent.
A provider's successful output is structurally checked, not independently
proven ISA-correct. Failed/throwing providers never fall back silently.
C callbacks fill caller-owned fixed-capacity arrays, receive the resolved
mode/features, and must not allocate across the ABI or retain input pointers.
A registered provider's release callback runs exactly once after the last
registry/session reference disappears. Failed registration retains ownership
with the caller. Callbacks and destruction must be thread-safe and must not
reenter the registry. No implicit dlopen, JIT, subprocess, or network access.

## Sandstone consumer bridges

* `ged/sandas.hpp`: `ged::SandASDirective` registers a scoped `.ged`
  source directive using the actual SandAS extension SDK; e.g.
  `.ged rv64.add, 1, 2, 3`. Operands are literal numeric values. GED returns
  a standalone concrete instruction and the directive injects checked
  `.byte` source. The assembler owns its layout and must outlive the binding.
* `ged/sandslab.hpp`: `Program::binary_encoder` installs the
  `ged::sandslab_encoder(imported, session)` adapter. It converts scalar
  register/immediate/relative operands and expands AMD64 memory references
  using the SimpleISA address parser before calling the bound SourceEncoder.
  Existing SandSLAB label and displacement calculation/length checks remain
  authoritative.
* `ged/objchain.hpp`: `append_instruction` verifies the declared form and
  standalone byte identity and checks the ELF64 machine/endianness; it calls
  the real ObjChain section SDK only after those checks. `append_resolved`
  resolves verified numeric instruction fixups first, reporting relocation
  failures through `ObjChainError`. It does not emit ELF relocation records,
  determine section placement or replace the linker.

These bridges are header-only and require the corresponding Sandstone
consumer SDKs at compile/link time. They do not add mandatory dependencies
to the core GED runtime.

## Installed examples

```sh
cmake -S /prefix/share/ged/examples -B build-example -DCMAKE_PREFIX_PATH=/prefix
cmake --build build-example
ctest --test-dir build-example --output-on-failure
```

C ABI stability is versioned independently from the C++ interface. Rebuild
C++ consumers against the installed headers; there is no promise of stable
C++ binary ABI across compiler or library versions.
