# Mach-O classic and chained dyld guest loader

The public C++20 functions in `<archlld/macho_loader.hpp>` are:

```cpp
std::vector<MachOExport> macho_exports(const archbfo::Object&);
Image prepare_macho(const archbfo::Object&, Address base, const GuestResolver&);
```

Open an ELF-independent Mach-O image with the actual ArchBFO
`macho64le` descriptor. The supported guest machine types are x86-64 and
AArch64, little-endian Mach-O64 executables, dylibs and bundles. Prepare
returns an owned, fixed-base `Image` which can be planned and committed in
the existing `AddressSpace`. It never calls system dyld, invokes entry
points, executes code or casts a guest address to a host pointer.
This is not a general macOS process loader.

## Metadata and fixups

- Segment order comes from LC_SEGMENT_64, preserving `__PAGEZERO` in the
  dyld segment-index namespace but not mapping its guard range. ArchBFO
  normalization and `inspect` establish the bounded nonoverlapping guest
  regions, permissions and dependency names. LC_MAIN maps executable
  file offsets to the selected virtual address.
- LC_DYLD_INFO / LC_DYLD_INFO_ONLY streams support pointer rebase opcodes,
  segment offsets and bounded repetitions, and normal, weak and lazy
  pointer binding including ULEB128 and signed SLEB128 addends.
  Positive dylib ordinals select explicit dependency names. Special
  ordinals use the resolver keys `@self`, `@main`, `@flat`, and `@weak`;
  the explicitly supplied resolver is responsible for namespace and weak
  interposition policy. Missing weak imports with zero addend become null;
  unresolved strong imports reject. All external undefined nlist symbols
  must be accounted for by a bind. Lazy binding is performed eagerly in
  the returned image (there is no runtime trampoline).
- Classic rebase words must be file-backed aligned pointers to an existing region
  or its one-past endpoint, and the target segment must allow write in its
  maximum permissions without being executable in its initial protection.
  Fixups preserve initial segment permissions, use checked signed slides,
  reject overflow/out-of-range offsets and duplicate slots, except the
  deliberate classic rebased lazy pointer then lazy-bind transition.
- Export metadata comes from the dyld export trie (classic info or
  LC_DYLD_EXPORTS_TRIE). Regular RVA, absolute, weak-definition and explicit
  reexport metadata are preserved, with name/dependency ordinal validation,
  node-cycle detection, depth and traversal budgets. If no trie exists,
  externally visible N_SECT/N_ABS nlist entries are exposed. A returned
  MachOExport address is its preferred virtual guest address, not a native
  function pointer; reexports carry dependency and forwarded name rather
  than an invented address.
- LC_DYLD_CHAINED_FIXUPS version 0 supports non-authenticated pointer
  formats 64 (preferred virtual address) and 64_OFFSET (image-relative
  address), with 4-byte stride, one chain per 4 KiB/16 KiB page,
  and IMPORT/IMPORT_ADDEND/IMPORT_ADDEND64 symbol records. Import table
  addends are signed; the 8-bit per-pointer addend is unsigned. Checks cover
  metadata bounds and disjointness, reserved bits, dependency and import
  ordinals, page and segment limits, file-backed fixup words, overlapping
  pointer slots, and bounded traversal. The same explicit resolver and
  checked address arithmetic apply. Mixed classic/chained fixups,
  authenticated and cache/firmware formats, tagged pointers, compressed
  symbols, and multi-start pages are rejected. The layout references
  [Apple dyld's fixup-chains.h](https://github.com/apple-oss-distributions/dyld/blob/main/include/mach-o/fixup-chains.h)
  and its [generic 64-bit fixup decoding](https://github.com/apple-oss-distributions/dyld/blob/main/common/MachOLayout.cpp).
- Decoder rejects threaded bind opcodes, raw local/external
  relocation tables, encrypted or TLS/TLV images, thread-state entry
  commands, resolver-stub/TLS exports, malformed streams and unsupported
  rebase/bind types (e.g. text absolute32/pcrel32). A slide without classic
  rebase or chained data rejects; no claim that an arbitrary modern image is rebased.
  Constructors/destructors, code signing/entitlements, fat-image selection,
  exception handling, runtime lazy binder and host ABI execution are not
  supplied.

Each final patched 64-bit slot has a checked `Image::fixups` record with
guest address, symbol/base value, signed arithmetic addend, width and the
actual encoded value. For the classic lazy-bind replacement, only the
final bind is recorded (the intermediate rebase is not the final byte
value). Slides outside signed 64-bit evidence range reject. These facts
are byte-level arithmetic witnesses, not machine-code proofs.

All changes are to the owned guest image; errors return no prepared image.
The resolver sees explicit symbolic requests and must not itself perform
unrequested side effects. Inputs/limits are bounded by ArchBFO and the
loader's image extent, string, traversal and fixup budgets.

## Regression fixture

`tests/macho_loader_test.cpp` constructs genuine little-endian Mach-O64
load commands and segment bytes independently of the loader, tests
positive/negative slides, eager normal/lazy binds, a missing weak import,
reexport/absolute/regular export entries, a managed AddressSpace lease and
LC_MAIN executable entry mapping. It also checks malformed/truncated
opcodes, unresolved symbols, invalid ordinals, overlap, threaded
fixups and cyclic trie rejection. Independent synthetic chained fixtures
exercise both supported pointer formats with each of the three import
formats, unaligned-to-eight but 4-byte-aligned slots, external bind/addends,
and missing weak imports. Negative cases include malformed offsets, chain
stride/page overflow, incorrect ordinals, ARM64e, tagged pointers, multi-start
pages and compressed symbols. No macOS host execution or external
Apple linker is needed.
