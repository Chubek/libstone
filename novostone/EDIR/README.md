# EDIR — Encoding Description Intermediate Representation

EDIR is a versioned, target-independent instruction-description IR intended
as the normalized contract between Libstone architecture descriptions and
machine-instruction codecs. It is not a compiler backend, assembler, linker,
emulator, binary lifter, or the future GED provider engine. Its reference
interpreter is useful for validating descriptors and consumers before
integrating them into GED, SandAS, SandSLAB and ObjChain.

## Architecture

```text
ArchML / Simple ISA / DSymspec / custom profile
                  |
           validated EDIR model
                  |
     profile overlay + machine context
                  |
             compiled codec
       +----------+-----------+
       |                      |
  typed operands         wire bytes
       |                      |
     encode   <------->      decode
       |                      |
   bytes + fixups     form, operands, origin
```

The same declarative slices are used both ways. EDIR never attempts to
invert arbitrary imperative encoding recipes. Imports retain explicitly
unrepresentable forms as external or metadata-only records with a reason.

## Build and installation

```sh
cmake -S novostone/EDIR -B build/edir -DEDIR_BUILD_TESTS=ON
cmake --build build/edir
ctest --test-dir build/edir --output-on-failure
cmake --install build/edir --prefix /path/to/prefix
```

CMake 3.20+, a C11/C++20 compiler and the vendored nlohmann JSON header
are needed. The optional Sandstone adapters use existing repository
libraries/headers; the verification SDK uses Weighstone. For the leanest
build, set `EDIR_BUILD_ADAPTERS=OFF` and `EDIR_BUILD_VERIFY=OFF`.
`BUILD_SHARED_LIBS` selects static or shared core.

Installed CMake clients:

```cmake
find_package(EDIR CONFIG REQUIRED)
target_link_libraries(app PRIVATE Novostone::EDIR)
# Optional: Novostone::EDIRVerify and Novostone::EDIRAdapters.
```

The aggregate Novostone project also adds the EDIR subdirectory. Full
Novostone builds require its other independent components and dependencies.

## C++ usage

```cpp
#include <edir/EDIR.hpp>
#include <array>
#include <cassert>

int main() {
    edir::Codec instruction_set(edir::reference_profile("rv64-mini"));
    const std::array<std::uint64_t,3> operands{1, 2, 3};
    auto encoded = instruction_set.encode("rv64.add", operands);
    assert(encoded && encoded.bytes == edir::Bytes({0xb3,0x00,0x31,0x00}));
    auto decoded = instruction_set.decode(encoded.bytes);
    assert(decoded && decoded.consumed == 4);
    assert(decoded.form_id == "rv64.add");
    assert(instruction_set.encode_exact(decoded).bytes == encoded.bytes);
}
```

The model, codec, serialization and composition APIs are independent and
the C ABI uses opaque owning handles. See `include/edir/edir.h`,
`include/edir/model.hpp`, and the SDK documentation under `docs/`.
The `edir-reference` tool can materialize portable sample profiles:

```sh
build/edir/edir-reference --list
build/edir/edir-reference rv64-mini my-rv64.edir.json
build/edir/edir check my-rv64.edir.json
```

## Encoding semantics

A profile is architecture plus explicit mode and feature configuration.
Finite features imply/conflict with named features. Inheritance is a
validated overlay that explicitly adds, removes or replaces records;
it never silently inherits duplicate form IDs. The source schema version
is separate from native-library version.

Each codec form has a nonempty prefix of fixed and mask bytes. The fixed
bits must match the mask; every other prefix bit must belong to exactly
one operand slice. Slices map raw operand bits to wire bits, whose
coordinate zero is the LSB of **the first byte**, independent of CPU
endianness. Noncontiguous and big-endian fields can be split into slices.

Operands describe a raw width, signedness and exact positive scale; their
logical values are represented by uint64 bit patterns (negative values
are sign-extended two's-complement). Register classes, constant operands,
allowed and excluded exact values restrict the domain. ULEB128 and
SLEB128 tails are concatenated in declaration order and must use the
canonical minimal representation. Symbolic bitfield operands produce
fixups with relocation kind, source expression, PC basis/bias, signedness,
width, scale and wire slices. They do not execute or apply the relocation.

A matching prefix is not sufficient for successful decoding: mode,
feature, raw wire length and operand restrictions must also match.
Ambiguous unranked forms are rejected during validation; explicit
priorities can resolve overlapping patterns without depending on source
order. Alias payloads must agree with the canonical form.

The codec reports disjoint outcomes such as success, incomplete input
(need_more with a required-length bound), invalid/reserved bytes,
unsupported form, ambiguity, invalid operands and resource limit.
It consumes precisely one instruction and preserves original bytes.
When an explicit priority requires looking past that instruction to
exclude a longer candidate, bounded lookahead is retained separately.
Exact re-encoding verifies the original bytes and lookahead against the
decoded claim and returns only consumed bytes. Re-decoding those bytes
in isolation can still require the same lookahead. Canonical encoding is
a distinct policy.

## Scope

The six miniature reference profiles exercise x86-64 register and
immediate forms, RV64/C mixed-width and scattered displacement fields,
AArch64, big-endian PowerPC, canonical Wasm LEB tails and split eBPF
immediates. They are intentionally documented subsets, not architecture
conformance claims. The importer coverage table reflects only forms
that can be represented and checked. General dynamic x86 addressing,
architecture-specific packet issue constraints, noncanonical preserved
prefixes and arbitrary extension codecs require explicit additional
descriptors/providers; unavailable forms are never given fabricated
machine bytes.

Structural validation and bounded proofs describe encoding constraints,
not instruction behavior or correctness of emitted programs. The core
does not execute bytes, load a native module, apply relocations, or
perform architecture-specific simulation. See documentation for the
precise verification verdicts and proof scope.

## SDK examples and inspection

The installed consumer example under `examples/installed-consumer`
links only imported package targets, and builds both C11 and C++20
clients. Try it with the installed profile data directory.

The CLI supports `check`, `dump`, `convert`, `derive`, `encode`, `decode`,
`stream` and `reencode`. The latter preserves exact instruction
encodings rather than selecting a different canonical mnemonic form:

```sh
edir encode profiles/rv64-mini.edir.json rv64.add 1 2 3
# b3003100
edir decode profiles/rv64-mini.edir.json b3003100
edir stream profiles/rv64-mini.edir.json b30031000100
edir convert profiles/rv64-mini.edir.json /tmp/rv64.edir --to binary
```

With Sandstone adapters enabled, use `edir-import archml|isa INPUT OUTPUT`
for real repository profiles. Explicit compatibility with ArchML source
order is opt-in. A full description is in the adapter documentation;
forward-only DSymspec catalogs are imported via the SDK as explicit
external records rather than pretending to be inverse decoders.

The optional verification executable exposes bounded round-trip and
pairwise-overlap checking without requiring custom host code:

```sh
edir-verify profiles/rv64-mini.edir.json --form rv64.c.nop
edir-verify profiles/x86-64-mini.edir.json --cases 128
edir-verify profiles/rv64-mini.edir.json --overlap
```

Exit codes distinguish verified (0), refuted (1), unknown (2) and
operational error (3). An exhausted sample budget does not establish
a universally quantified property.
