# Sandstone profile adapters

The optional `Novostone::EDIRAdapters` library imports actual validated
Sandstone ArchML and SimpleISA profiles. Public code includes
`<edir/adapters.hpp>`; the Sandstone Scheme and DSLtk implementation
dependencies remain private to the adapter library. A generated DSymspec C
catalog can also be inspected. None of the adapters writes machine code for an
unsupported form or silently substitutes an unrelated architecture.

```cpp
#include <edir/adapters.hpp>
#include <edir/codec.hpp>
#include <edir/serialization.hpp>
#include <array>
using namespace edir;
auto imported = adapters::import_archml("sandstone/archml/stdspec/riscv64.am");
// This source declares multiple modes. Choose user explicitly.
Context ctx; ctx.mode = "user";
Codec codec(imported.profile, ctx);
auto result = codec.encode("add", std::array<std::uint64_t,3>{1,2,3});
save_profile("riscv64.edir.json", imported.profile);
```

The optional executable uses the same API:

```sh
edir-import archml sandstone/archml/stdspec/riscv64.am rv64.json
edir-import isa sandstone/isa/wasm.isa wasm.edir --binary
edir-import archml sandstone/archml/stdspec/amd64.am x86.json --source-order
```

## Availability and ambiguity

- **codec:** exact declarative EDIR wire mapping, subject to operand, feature
  and mode constraints and the codec's round-trip admission policy.
- **external:** the upstream representation may have forward encoding, but
  it needs an explicit inverse/contextual provider or ambiguity resolution.
  Provider identifiers `sandstone.archml`, `sandstone.simple_isa`, and
  `sandstone.dsymspec` are descriptive, not dynamically loaded plugins.
- **metadata_only:** text/IR operations or records with no executable encoding.
  No native bytes are fabricated.

Default import does not assign arbitrary decode priorities. When wire
patterns may overlap under a common mode/feature assignment, both become
unavailable with machine-readable notes. The original source document or
inventory is retained in `ImportResult::source_metadata`. A separate explicit
ArchML compatibility policy `preserve_source_order` reproduces the upstream
precedence by assigning distinct decode priorities to conflicting forms;
this is compatibility, not proof that the forms are architectural aliases.
Mnemonic encoding still rejects unresolved equally ranked choices. SimpleISA
has no upstream decode-order contract, so this policy is rejected there.

### ArchML

Sandstone's actual `Document::parse` with literal validated Scheme data is
used. No arbitrary `parse_scheme` evaluation is invoked. Concrete forms
retain exact zero/mask and bit slices, signedness/scaling, register class
encoding constraints and excludes, feature dependency closure, modes,
default features, effects, assembly syntax and source provenance. Repeated
exclusions and values already rejected by width or scale do not change the
imported operand domain. The complete upstream ArchML document (including nonencoding semantic/ABI
metadata) remains a separate string in the import result. EDIR does not
execute P-code, infer relocation formulas that were not declared per
operand, or claim to implement arbitrary ArchML metadata predicates.
Distinct register views in a class with indistinguishable encodings remain
unavailable if their backing/storage semantics cannot be represented.

### SimpleISA

Uses Sandstone's actual C++ parser and encodings. Fixed widths are mapped
into wire coordinates, including reversed byte ordering on big-endian
profiles. Source bit permutations and low-zero gaps with exact matching
power-of-two alignment become EDIR slices and scale. Source register
restrictions are applied to the numeric encoding domain; numeric spelling
aliases do **not** establish semantic equivalence of architectural views.
Supported stream forms have fixed byte/word prefix fields followed by
canonical LEB128 operands in declaration order. Recipes whose maximum length
exceeds EDIR's instruction limit are retained as external. The upstream source
inventory is a catalog of selected forms, not a complete ISA specification
or module grammar. For AMD64, the model admits fixed opcode/prefix/immediate
forms and fixed REX.W register-direct ModR/M or opcode-plus-register forms,
including trailing fixed PC-relative x86 fixups. Dynamic REX presence and
memory ModR/M-SIB/displacement recipes are explicitly external. No inverse
is synthesized for arbitrary forward recipes. Other architecture relative
operands retain their displacement kind and scaling, not guessed PC
bias/relocation rules.

### DSymspec

Include Sandstone's generated C catalog (.i) with `DSymspec.h`:

```cpp
#include <edir/adapters.hpp>
#include "riscv64.i"
auto inventory = edir::adapters::import_dsymspec(dsymspec_riscv64);
```

The descriptor must be a trusted valid native object. The adapter retains
individual form IDs (including overloads), mnemonic and source declaration
identity, declared features and required feature names, register catalog
encoding aliases and forward recipe binding names where available. The
catalog is not executed. The current generated standard library consists
of forward recipes, not validated inverses, and all those forms remain
external (or metadata-only when the recipe is absent/unsupported).
The source_metadata field contains a declaration inventory. No executable
forward recipe is misrepresented as a bidirectional codec.

## Verification

The native integration test imports all 23 shipped ArchML and all 23
SimpleISA architecture profiles, constructs real EDIR codecs, and compares
representative successful encodings byte-for-byte against the corresponding
actual Sandstone implementations, with exact EDIR decode/re-encode checks.
A separately generated real DSymspec RISC-V catalog uses the native adapter.
The CMake test generates this .i via the real LLSynth Perl and DSymspec Python
compilers when available. Coverage is explicitly reported; the test does
not claim exhaustive ISA conformance or that every externally marked form
is invertible. Strict ArchML import admits 754 concrete forms, marks ten
ambiguous forms unavailable, and retains 23 text/IR records. Explicit
ArchML compatibility admits 764 concrete descriptions, 760 representative
successful encodings matching upstream. SimpleISA admits 2,863 concrete
forms tested against its actual encoder, marks 427 unavailable and retains
107 text-only records. Generated RISC-V DSymspec has 1,740 forward-only
forms, none claimed to have a built-in EDIR inverse.
