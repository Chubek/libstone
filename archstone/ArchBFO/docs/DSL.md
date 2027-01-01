# ArchBFO descriptor and SDK reference

## Language

The language is a deliberately bounded, deterministic integer/layout DSL.
Comments start with `#` or `//`. Integer literals are decimal or hexadecimal.
All storage offsets and lengths are unsigned 64-bit. Overflow, underflow,
division by zero, invalid shifts, out-of-bounds reads, malformed strings,
unknown operations and exhausted budgets are failures.

```
format demo {
  endian little;
  address_width 32;
  probe { size >= 8; u32(0)==0x1234; }
  let count = u32(4);
  validate { count<=size/4; }
  record Entry 4 {
    value:u32@0;
  }
  table entries Entry at 8 count count stride 4 as section {
    assert r.pos+4<=size;
    index=r.ordinal; offset=r.pos; size=4; value=r.value;
  }
  reloc R_DEMO machine 0 id 1 encoding signed u32 expression S + A - P;
  layout single {
    reserve header size 8 align 1;
    blob payload align 4;
    field u32 at 0 = 0x1234;
    field u32 at 4 = payload.size/4;
  }
}
```

- `probe` tests format identity, auto-detection rejects multiple matches.
  `fallback;` opts a format out of automatic probing (raw).
- `let` creates immutable metadata bindings, evaluated in declaration order.
  `size` is the input length.
- `record NAME SIZE` declares nonoverlapping fixed-offset fields with types
  `u8/u16/u32/u64`. Endian is the descriptor's byte order. Unknown bytes
  remain in the native object.
- `table NAME RECORD at OFFSET count COUNT stride STRIDE` reads fixed or
  variable-size rows. Alternatively `until END_OFFSET` reads exactly to an
  absolute boundary. `from TABLE when CONDITION` traverses an earlier table
  and exposes its physical record fields as `p.field`. Current fields
  are `r.field`; reserved variables `r.pos` (file position), `r.ordinal`
  (local index), `r.index` (global table index), `p.pos` and `p.ordinal`
  are automatically supplied. `assert` checks each row before mapping.
- `as section|symbol|relocation|segment|member` maps rows into canonical
  entities. Numeric attributes use arbitrary identifiers. Conventional
  attributes include `name`, `index`, `offset`, `size`, `file_size`,
  `alignment`, `address`, `type`, `flags`, `section`, `symbol`,
  `binding`, `visibility`, `addend`. The table and parent identifiers
  remain available for table-local symbol indices.
- Strings: `str(base, extent, index)` uses a bounded NUL-terminated
  string table; `fixed(offset,length)` reads a bounded fixed-width field
  and strips terminating NUL/space padding;
  `choose_str(cond, base, extent, index, fixed_offset, fixed_length)`
  selects one of the preceding representations. A zero-length table at
  index zero denotes an absent name.
- Expressions: C-like unsigned arithmetic, comparison, bitwise operators,
  short-circuit logical operations, `if(condition,true,false)`,
  `align(value,power_of_two)`, random-access `u8/u16/u32/u64(offset)`,
  `uleb(offset)`, `uleb_len(offset)`, `decimal(offset,length)`,
  `decimalz(offset,length)`, `hex(offset,digits)`,
  `line_size(offset)`, `line_span(offset)`, `sum8(offset,count)`,
  `hexsum(offset,digits)`. ASCII line processing is bounded to 1024 bytes.
- `scan(offset, count, byte_stride, index_stride)` returns the first offset
  after a variable-width sequence. The stride expressions see `scan.pos`
  and `scan.index` (initially zero) and must advance both positions by a
  positive amount. The scan must stay within the file and consume exactly
  `count` logical slots. Nested scans shadow both bindings in their stride
  expressions; starts and counts use the enclosing bindings. Scans charge
  each stride evaluation to the expression budget.
- ABI helpers: `elf_tls_reloc(machine,type)` classifies an ELF TLS relocation.
  `pe_rva(rva,extent)` finds a file-backed PE offset and checks the requested
  extent. `pe_pointer_count(rva,width)` counts a PE null-terminated pointer
  vector within one file-backed range, excluding the terminator. Both PE
  helpers charge section searches and pointer scans to the expression budget.
- Relocations have machine and type IDs and a full-field signed or unsigned
  encoding width. Formula terms S, A, P can each occur once, with sign.
  Overflow always fails; no implicit narrowing. Bitfield/pair fixups belong
  to a higher-level EDIR/GED integration until declared here.
- `layout` supports allocating aligned zeroed regions, appending supplied
  named blobs, and writing typed scalar fields at calculated positions. Each
  region exposes `name.offset` and `name.size`. The resulting file is decoded
  before publication. Output parameters and named blob inputs are explicit.
- `format derived extends base { ... }` inherits a descriptor using the
  catalog or SDK resolver. `clear probe|validate|variables|records|tables|
  relocations|layouts;` replaces a declaration family before redeclaring it.
  Duplicate names are rejected and catalog inheritance cycles are rejected.
  Source inheritance never opens arbitrary descriptor-specified paths.
  Parameters are provided through layout inputs; adding general macros and
  parametric grammar instantiation is future work.

`ArchBFO.asdl` supplies an exchange schema for the surface AST. The parser
is currently handwritten, not generated by Tria or NeoTMG; no dependency
on their runtime is needed to open an object.

## C++20 SDK

```cpp
#include <archbfo/archbfo.hpp>
auto registry = archbfo::load_catalog("formats");
auto object = registry.open(archbfo::load_file("example.o"));
auto text = object.contents(object.section(".text"));
// View remains valid while the object snapshot is alive.
archbfo::Editor editor(object);
// A same-extent replacement validates the final file before publication.
editor.replace(object.section(".text"), text);
auto result = editor.finish();
archbfo::save_file("copy.o", *result.native);
```

Registry replacement and provider registration preserve existing object
snapshots. Registry mutation itself is not synchronized. Limits are
configurable through `Limits`; these bound input bytes, descriptor bytes,
rows, evaluated operations and decoded string bytes. The SDK avoids
format-specific string-pointer casts and uses checked storage offsets.
It is intended for bounded binary data, not for adversarial untrusted native
plugins or as an operating-system sandbox.

`Object::contents` returns the wire file-backed bytes, not a loaded virtual
memory image. NOBITS has zero bytes. For a textual data record with
`encoding=1`, `decoded_contents` decodes hexadecimal payload; logical address
and size remain attributes. Native exact emission is byte-preserving.
Output `Layout` can construct arbitrary explicit layouts and
`build(descriptor, recipe, blobs, parameters)` uses the descriptor recipe.
Current ELF recipes generate simple relocatable text-only objects. For a
general object, a caller must supply a complete format-specific recipe.

`relocation_value` and `apply_relocation` implement checked full-field
relocations. The caller must supply the actual place, symbol, signed addend,
and offset appropriate to the file ABI. REL addends aren't automatically
extracted or resolved: they may be encoded in instruction fields.

## C ABI and plugin SDK

`archbfo.h` contains opaque registry/object handles. A registry copies
source or BFOIR; opening copies the supplied bytes. Object pointers returned
by getters are borrowed until object destruction. Destroy registries and
objects with their respective functions. Error strings are per-thread,
borrowed until the next guarded operation. The API does not expose C++
exceptions.

`abfo_provider_v1` is a size/version-checked trusted provider table,
returning a borrowed descriptor and explicitly specifying whether the
payload is source or BFOIR. The runtime validates it before installation.
Native code can also implement the C++ `Provider` interface.

## Libstone optional bridges

- `ARCHBFO_GED`: includes the real GED session API, validates machine/width/
  endian, uses GED relocation and EDIR symbolic bindings. This is an
  instruction-level bridge, not a replacement for object-level ABI handling.
- `ARCHBFO_OBJCHAIN`: passes an unrelocated, file-backed ELF64LE section to an
  existing ObjChain object using its actual SDK.
- `ARCHBFO_WEIGHSTONE`: compares full-field evaluation with CCINT BigInt,
  requiring Boost multiprecision (optional, outside lean build).
- `tourchstone/dynload/dynload_archbfo.hpp`: descriptor-backed inspect-only
  adapter, including ELF `.interface`, PE `.krnidl` and Mach-O
  `__interface` reading, no native constructors. DynIDL/KernCC can use
  these bytes as an IDL input. The existing DynLOAD/qBFD native loader
  remains unchanged; this adapter is not a full qBFD API replacement.
- `qbfd_compat.hpp`: lightweight adapter with common open, sections,
  symbols, relocations and section-byte operations for clients migrating
  to ArchBFO. No dependency on qBFD itself.

## BFOIR binary format

Magic: 8 bytes `BFOIR\x01\r\n`. The body is a deterministic positional
encoding of the typed descriptor, not the contents of an object file.
All integer/count/length values are little-endian uint64; strings are
length-prefixed byte sequences; expressions recursively encode op name,
literal and children. The body contains format flags, probes, checks,
variables, records, tables, layouts and relocation rules. The decoder
validates arities, shapes, bounds, counts, depth and trailing data. BFOIR
does not authenticate the descriptor or certify it against an ABI standard.

## Encoded instruction relocations (BFOIR v2)

In addition to the original whole-field `S + A - P`, a relocation can declare
`field a64_branch26`, `field a64_imm19`, `field a64_imm14`,
`field a64_adr21`, `field a64_page21`, `field a64_lo12`, `field rv_branch`,
`field rv_jal`, `field rv_hi20`, `field rv_lo12i`, `field rv_lo12s`, or
`field rv_call`. The width declares the containing instruction word(s), not
the number of payload bits. The evaluator preserves opcode and register bits,
validates the template, checks signed range/alignment, and scatters the value
into the encoding. `bias 4 instruction` declares a whole-width instruction
field with the additional PC bias (e.g. COFF x86-64 REL32). `instruction` says
that the entry is not a generic data-relocation lookup candidate.

`relocation_value()` returns the encoded field bits. `apply_relocation()`
merges them into the existing checked instruction word. For RV PCREL_LO12,
the relocation's symbol refers to the AUIPC anchor; use
`paired_relocation_value(low, high, target, high_addend, high_place)` only
with validated pairing context. Isolated low12 evaluation fails. RISC-V CALL
validates an 8-byte AUIPC/JALR pair. Descriptor decoding accepts legacy BFOIR
v1 and extended v2; v1 is still emitted for descriptors without extensions.
