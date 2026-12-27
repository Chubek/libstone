# EDIR 0.2 — next patch batch

Eight ordered Git patches against libstone master
`0f5a2b6568f332831d0c77dd667c26f12c897951` ("Fixed, Amended: Aurocks and ASDL").
Final local commit `455e767f47fc4d963be403b5a09e334d0ef4b00b`.

58 changed files, 3,329 insertions, 162 deletions. The baseline was
audited first; ASSESSMENT.md describes exact gaps, scope and results.

## Apply (choose one method)

From a clean libstone checkout:

```sh
git am /absolute/path/to/EDIR-Next-Patches/patches/*.patch
```

Or apply the exact aggregate diff without creating commits:

```sh
sh /absolute/path/to/EDIR-Next-Patches/apply.sh
```

The series is ordered, so apply all before building. Both replay methods
were tested against fresh snapshots of the base blobs/modes. If your
working branch already contains an equivalent root .gitmodules mapping,
review and skip patch 0001 rather than introducing a duplicate mapping;
the aggregate script expects the stated base. No pins were changed.
Nothing was pushed.

## Patch map

1. **Repository checkout metadata:** restore the two existing pinned
   submodule mappings, without changing credentials or updating pins.
2. **Wire semantics:** opt-in padded signed/unsigned LEB, minimal canonical
   encoding, exact original byte recovery, explicit native parcel length
   classifiers, model overlap disjointness and reference profiles.
3. **Checked relocation resolver:** exact symbol/PC/addend calculations,
   split fields, range/scale constraints and transactional validation.
4. **Stream SDK:** bounded incremental feed, owning observations,
   explicit commit/recovery and exact or canonical output with lookahead.
5. **Architecture adapters:** strict ArchML no-op specialization partition,
   reversible x86 REX/ModR/M/SIB/displacement/RIP forms, variant provenance,
   fixes to the actual C++ and Python SimpleISA encoders.
6. **Verification:** mode/feature-wide budgeted checking, replayable
   certificates, independent LEB checking and exact finite overlap witnesses.
7. **Additive C ABI and CLI:** length/padding metadata, stream decoder,
   relocation commands and exact/canonical re-encoding.
8. **Integration and hardening:** EDIR 0.2.0 package, deterministic fuzz,
   installed SDK examples, inventory, assessment and dedicated CI matrix.

## Build and exercise

```sh
cmake -S novostone/EDIR -B build/edir -DEDIR_BUILD_TESTS=ON
cmake --build build/edir
ctest --test-dir build/edir --output-on-failure

build/edir/edir reencode novostone/EDIR/profiles/wasm-mini.edir.json 418300
# 418300
build/edir/edir reencode novostone/EDIR/profiles/wasm-mini.edir.json 418300 --canonical
# 4103
build/edir/edir relocate novostone/EDIR/profiles/rv64-mini.edir.json rv64.beq 1 2 @loop --address 0x1000 --define loop=0x1008
# 63842000
build/edir/edir-verify novostone/EDIR/profiles/rv64-mini.edir.json --all-contexts --cases 128
build/edir/adapters/edir-import isa sandstone/isa/x86.isa x86.edir.json
```

The last verification command may return Unknown (exit 2) rather than
pretending to prove a large-domain universal property.

The C ABI remains version 1. The source schema remains EDIR/1 with optional
fields and backward-compatible defaults; older strict readers may reject
profiles using new fields. Rebuild C++ clients after header updates.
The EDIR changes remain independently buildable without whole Novostone
or Sandstone aggregation.

## Scope

EDIR remains the normalized machine instruction description / reference codec
layer, not GED, a full ISA database, behavioral simulator or object linker.
Forward-only DSymspec recipes and unresolved architecture variants remain
explicitly unavailable. The verification and encoding counts apply to the
shipped source catalogs, not all architecture extensions. The hosted CI
workflow is authored but has not run, and four unrelated pre-existing global
manifest validation errors remain unchanged.
