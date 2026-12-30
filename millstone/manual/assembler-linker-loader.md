# Assembler, linker and loader kernels

These 23 bounded C11 headers complement the [binary toolchain](binary-toolchain.md)
and existing assembler, MPU/ArchML, linker, ELF and relocation modules.
They are independently includable and C++17 compatible. No new implementation
macro, dynamic allocation or platform library is required by these headers.
The ELF program and symbol types come from the existing ELF reader; define its
implementation macros only if using its non-inline reader functions.

Caller-owned buffers and scratch storage must be sized as documented and
must not overlap other input/output arrays unless an API expressly permits it.
All APIs return 1 for success and 0 for rejection/absence except tokenization
(which returns an enum), hash/symbol lookup (1 found, 0 absent, -1 invalid), and
RELA application (1 success, 0 invalid, -1 unsupported, -2 unresolved).
The layout and ordering functions may update scratch on failure. Inspect header
contracts for transactional guarantees. The library never executes resolver
addresses or maps executable memory in these additions.

## Inventory

| Header | Purpose | Direct dependencies |
| --- | --- | --- |
| `mulib-asmlex.h` | Bounded assembly source tokenization with configurable comment markers | None |
| `mulib-asmexpr.h` | Parse checked integer literals and affine symbol plus addend expressions | asmlex |
| `mulib-asmstring.h` | Decode assembly quoted byte strings with checked escapes | None |
| `mulib-asmlocal.h` | Resolve nearest forward/backward numeric assembly labels | None |
| `mulib-asmdata.h` | Checked repeated data directive emission and origin padding | reloccheck |
| `mulib-asmbranchplan.h` | Monotonic short-to-long branch relaxation with aligned fragments | binalign, branchrange |
| `mulib-linkinitorder.h` | Deterministic iterative dependency-first ordering with cycle reporting | objgraph |
| `mulib-linkcommon.h` | Coalesce and allocate ELF common symbol declarations | binalign |
| `mulib-elfdyntab.h` | Read bounded ELF32/ELF64 PT_DYNAMIC entries and strings | bincursor |
| `mulib-elfdynsymview.h` | Decode dynamic symbols without ELF section headers | elfdyntab, elf |
| `mulib-elfhashlookup.h` | Bounded SysV and GNU dynamic symbol hash lookup with candidate filtering | elfhash, gnuhash, bincursor |
| `mulib-elfloadplan.h` | Plan ELF PT_LOAD file/zero extents and address translations | elf, binalign |
| `mulib-elfloadimage.h` | Materialize ELF load segments into caller-owned memory | elfloadplan |
| `mulib-elfauxv.h` | Parse bounded native-word Linux startup stack and auxiliary vector | None |
| `mulib-elfrela.h` | Decode ELF32/ELF64 REL and RELA records in either byte order | bincursor |
| `mulib-elfloadreloc.h` | Apply selected ELF64 dynamic RELA relocations with resolved symbol/TLS values | elfrela, relocfield |
| `mulib-elfrelrapply.h` | Apply decoded RELR targets to a bounded runtime image | elfrelr, bincursor |
| `mulib-elfscope.h` | Build ordered breadth-first lookup scopes for ELF dependency graphs | objgraph |
| `mulib-elfsymlookup.h` | Resolve eligible ELF symbol definitions within caller-ordered scope | symversion |
| `mulib-linktlslayout.h` | Plan ELF static thread storage for TP-before and TP-after layouts | binalign |
| `mulib-linktlsimage.h` | Initialize caller-owned static TLS images from module templates | linktlslayout |
| `mulib-linkdtv.h` | Manage caller-owned dynamic TLS slots with module identity checks | None |
| `mulib-elfexecwrite.h` | Serialize ELF32/ELF64 executable and shared-image program headers | elfloadplan |

## Assembly pipeline

- Tokenize a bounded input with `mulib_asmlex_next`. Configurable hash,
  semicolon and double-slash comments permit dialect-specific treatment of
  immediate prefixes and line separators. The source must outlive tokens.
- Use `mulib_asmexpr_parse` for constant or single-symbol +/− constant
  expressions, and `mulib_asmexpr_uint` for full-width unsigned literals.
  Arbitrary expressions, macro expansion and dialect grammar belong in a
  frontend. Decimal leading zero is decimal; use 0o for octal.
- Decode string directives with `mulib_asmstring_decode`; emit integer
  directives with `mulib_asmdata_repeat`; implement section-relative .org
  with `mulib_asmdata_org`.
- Use source-event indices for numeric-label references. Byte offsets alone
  cannot distinguish consecutive labels at the same address.
- Represent each instruction or data block as a fragment. Pass fragment
  alignment, short/long sizes, branch target index and signed displacement
  widths to `mulib_asmbranchplan_run`. The current profile measures from the
  instruction end; other PC conventions require frontend adjustment.
  Relaxation only expands branches. The final result is valid but may not
  be minimal when alignment changes. Use existing target-specific encoders
  and relocation fields to materialize the plan.

## Linker pipeline

- Coalesce common symbols by name and max size/alignment using
  `mulib_linkcommon_plan`. Supply overrides for strong definitions already
  resolved by the linker. The allocation region is half-open.
- Build a lookup scope with `mulib_elfscope_bfs` and initializer order with
  `mulib_linkinitorder_plan`. Edges point from dependent to dependency.
  DFS postorder respects acyclic prerequisite order and reports back edges
  for cycles. A runtime may impose a separate policy within cyclic groups.
  Reverse order can serve as the starting point for finalization.
- `mulib_elfsymlookup_find` selects eligible definitions in caller-provided
  scope order with optional weak fallback. It supports explicit version names,
  default versions, protected self-definitions and TLS filtering. It is not
  a complete GNU symbol version or namespace implementation. Local symbol
  references and GNU unique binding are left to the caller.
- Once segments and entry address are assigned,
  `mulib_elfexecwrite_headers` serializes ELF32 or ELF64 program headers
  into the already laid out byte image. It supports ET_EXEC/ET_DYN and
  an optional PT_INTERP entry. The caller creates any dynamic table, symbol
  tables, relocation records, TLS template and other payloads beforehand.
  The output intentionally omits section headers.

## Runtime loader pipeline

1. Read the initial process stack, given a trusted accessible word count,
   using `mulib_elfauxv_stack`. Pointers remain opaque.
2. Open the ELF image with the existing ELF reader. For each PT_LOAD, use
   `mulib_elfloadplan_segment` to validate alignment, size and calculate
   exact and page-rounded extents. `mulib_elfloadplan_extent` computes
   address reservation, optionally rejecting shared pages and W+X segments.
   Callers with shared-page ELF files must reconcile permissions themselves.
3. Translate runtime addresses to file offsets with
   `mulib_elfloadplan_file`. For offline image building or an emulator,
   `mulib_elfloadimage_copy` copies initialized bytes and zero-fills BSS
   without mapping or altering memory protection.
4. Parse the PT_DYNAMIC bytes with `mulib_elfdyntab_open`, iterate or retrieve
   tags and look up NUL-terminated strings. No section table is needed.
   Resolve DT_NEEDED and related search rules according to the host ABI.
5. Read raw DT_SYMTAB entries via `mulib_elfdynsymview_get`. SysV and GNU
   hash lookup consume bounded file spans and use a callback for symbol name,
   version and binding matching. GNU symbol count derivation walks the last
   bucket chain. The hash table is not certified as globally well-formed.
6. Read REL/RELA records via `mulib_elfrela_get`. Explicit-addend ELF64
   relocation application currently covers the following runtime families.

| Machine | Supported relocations |
| --- | --- |
| x86-64 (62) | NONE, 64, GLOB_DAT, JUMP_SLOT, RELATIVE, RELATIVE64, DTPMOD64, DTPOFF64, TPOFF64 |
| AArch64 (183) | NONE, ABS64, GLOB_DAT, JUMP_SLOT, RELATIVE, TLS_DTPMOD, TLS_DTPREL, TLS_TPREL |
| RISC-V (243) | NONE, 64, RELATIVE, JUMP_SLOT, TLS_DTPMOD64, TLS_DTPREL64, TLS_TPREL64 |

   The patch address, load bias, symbol address, TLS module number, and
   ABI-adjusted DTP/TP offsets are supplied by the caller. Relocations write
   64-bit target words and wrap modulo 64 bits as applicable. Unsupported
   types are rejected. COPY, IFUNC, TLSDESC and lazy binding require further
   runtime services. REL decoding does not read the implicit addend.
   `mulib_elfrelrapply_words` composes the existing RELR decoder with a
   bounds-checked transactional patch of decoded relative relocation words.
   Scratch and destination must be disjoint; target offsets are strictly
   increasing and unique.
7. Initialize TLS as described below, apply final platform-specific page
   protections/RELRO and invoke initializers using the existing kernels.
   Concurrency, library search, actual mmap/protection, DTV memory lifetime,
   secure execution and libc ABI compatibility remain responsibilities of
   a full loader.

## Thread storage

`mulib_linktlslayout_plan` accepts per-module memory size, initial file size,
alignment and the PT_TLS virtual address modulo alignment. It implements
TP-before-modules (Variant I) and TP-after-modules (Variant II) layouts with
a caller-selected TCB reservation and alignment. The result contains total
allocation size, required alignment, TP/TCB offset and every module's
signed TP-relative offset. Actual target-specific thread pointer/TCB placement,
architecture bias and threading runtime integration are outside this model.

Allocate separate aligned blocks for each thread and call
`mulib_linktlsimage_init` for each one. The initializer copies templates,
zero-fills the rest of each module and leaves TCB/padding unchanged.
Use `mulib_linkdtv_exchange` and `mulib_linkdtv_address` to manage dynamic
module slot identities and bounded lookups; slots must be caller-initialized
to zero. Every reused module ID needs a fresh identity. The caller must
serialize access, synchronize generation changes, allocate/free blocks, and
run destructors. These helpers do not change hardware TP registers.

## Build and verification

Run from the Millstone directory.

```sh
make check-assembler-linker-loader
make check-binary-toolchain
```

The focused tests cover malformed tokens, overflow, alignment, scope order,
cyclic dependencies, both ELF symbol hash formats, both record widths and
byte orders, segment planning, transactional validation, native relocation
formulas, RELR, TLS template initialization and DTV slot reuse.

On Linux, the Makefile also builds a real shared object with both hash styles
and checks its PT_DYNAMIC, symbol lookup, PT_TLS and relocation records after
removing section-header metadata in memory. On x86-64 Linux it writes and
runs a sectionless ELF executable whose exit status is 42.
The native fixture is never executed by the inspector.
The focused C test is automatically discovered by CMake and the main
Makefile test inventory. The native ELF inspection test also has a CMake
registration on Linux with GNU/Clang compilers.

A standalone example is `examples/mulib-assembler-linker-loader.c`. The
native executable generator is `examples/elfexecwrite.c`.
