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

Default import does not assign arbitrary decode priorities. It can prove
disjointness between operand domains and another form's fixed wire bits.
When wire patterns still may overlap under a common mode/feature assignment,
both become unavailable with machine-readable notes unless an audited exact
alias or singleton specialization applies. The original source document or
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

The four shipped LoongArch ANDI, MIPS SLL, PPC ORI and SPARC SETHI
descriptions that contain a fixed NOP encoding are handled by explicitly
audited singleton rules. The importer checks exact architecture, P-code,
effects, features/modes, fixed NOP bytes and the native encoder witness.
The generic form's remaining domain is partitioned by its first operand
differing from that singleton; NOP is canonical for the singleton. No
source ordering or arbitrary priority is used. MSP430 MOV's register
constraint already excludes its NOP bytes and is proved disjoint. The
first partition preserves the original form ID; further partitions have
`<id>.not_nop.<n>` IDs. Use mnemonic encoding or the explicit variant ID
for a generic tuple; an exact NOP tuple is represented by the NOP form.
Compatibility mode bypasses this normalization and keeps original source
ordering.

### SimpleISA

Uses Sandstone's actual C++ parser and encodings. Fixed widths are mapped
into wire coordinates, including reversed byte ordering on big-endian
profiles. Source bit permutations and low-zero gaps with exact matching
power-of-two alignment become EDIR slices and scale. Source register
restrictions are applied to the numeric encoding domain; numeric spelling
aliases do **not** establish semantic equivalence of architectural views.
Supported stream forms have fixed byte/word prefix fields followed by
canonical LEB128 operands in declaration order. Explicit 32/64-bit
SimpleISA Wasm integer tails also accept specification-valid padded groups
while encoding shortest sequences; undeclared block-type widths and fixed
opcode/subopcode bytes are not generalized. ArchML Wasm's fixed canonical
sleb7 descriptors remain fixed (the source explicitly excludes general LEB). Recipes whose maximum length
exceeds EDIR's instruction limit are retained as external. The upstream source
inventory is a catalog of selected forms, not a complete ISA specification
or module grammar. AMD64 normalizes optional REX into disjoint forms:
`.norex` contains only low registers; `.rexN` means the first high register
in wire-field order is N, preceding register fields are low, and later ones
unrestricted. Mandatory REX.W remains one fixed prefix. Register-direct
ModR/M and opcode-register operations preserve their original ID when their
wire layout is unchanged.

Memory forms use explicit typed components instead of a string expression.
The source memory operand `mem` expands in place to `mem.base` (when present),
`mem.index` and `mem.scale_log2` (when indexed), and `mem.disp` (signed
displacement, zero constant when omitted). Base/index are memory components
with GPR register bank and numerical encodings. `.base`, `.sib`,
`.indexed`, `.index` and `.rip` distinguish direct base, mandatory SIB
for rsp/r12, base+index, no-base index, and RIP-relative layouts. `.d0`,
`.d8`, `.d8.bp` and `.d32` distinguish canonical displacement widths;
rbp/r13 require a displacement even for zero. RIP-relative disp32 carries
an instruction-end relocation. Noncanonical padding/REX and redundant
displacement encodings outside the canonical upstream contract are rejected;
this is not an all-x86 decoder. To preserve the source contract, the
Sandstone C++ and Python encoders fix SIB index high-bit leakage into scale,
Python's zero-register sentinel bug, and invalid index/RIP combinations.
R12 is a valid index (REX.X), RSP is not. Known duplicate LEA catalog
entries and Intel CDQE/AT&T CLTQ spellings are explicit aliases after
checking their exact operand/wire contract.

`ImportResult::variants` maps generated IDs to source IDs; unchanged forms
are implicit identity mappings. The persisted form provenance also records
`source=<source-id>`. The CLI reports both expanded-form counts and distinct
source counts; count neither generated variants nor aliases as new source
ISA coverage. Use generated IDs and typed components for exact encoding.
No inverse is synthesized for arbitrary forward recipes. Other architecture relative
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
is invertible. Strict ArchML now admits all 764 original concrete descriptions through
771 disjoint codec forms (seven extra partitions), with zero external
forms and 23 text/IR records. Explicit ArchML compatibility still admits
764 concrete descriptions, 760 representative successful encodings matching
upstream. SimpleISA now admits 3,569 expanded concrete forms from 2,948 distinct
source operations (85 additional source operations), with 342 external
and 107 metadata-only sources. Its 146 AMD64 source operations all have
executable variants (767 total variants including 14 explicit aliases).
All 3,569 representative encodings match the upstream C++ encoder.
Fourteen exact AMD64 golden cases independently match GNU as and the
Python SimpleISA encoder, including
high registers, optional REX, SIB and RIP disp32. Generated RISC-V DSymspec
has 1,740 forward-only forms, none claimed to have a built-in EDIR inverse.
