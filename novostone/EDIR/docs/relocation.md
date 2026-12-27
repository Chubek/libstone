# Resolving symbolic instruction operands

The EDIR codec can emit fixed-bit symbolic operands. The symbolic result is
not executable until its fixups have been resolved. `<edir/relocation.hpp>`
offers a checked C++20 resolver for a single instruction:

```cpp
#include <edir/reference.hpp>
#include <edir/relocation.hpp>
#include <array>

edir::Codec codec(edir::reference_profile("x86-64-mini"));
std::array<edir::Binding, 1> operands{edir::Symbol{"target", 0}};
auto provisional = codec.encode_symbolic("x64.jmp.rel32", operands);
edir::SymbolTable symbols{{"target", 0x2000}};
auto result = edir::resolve_fixups(codec, provisional, operands, 0x1000, symbols);
if (result) {
    // result.bytes contains E9 FB 0F 00 00, with no pending fixups.
}
```

The resolver takes absolute byte addresses, one instruction start address,
and a symbol table or a callback returning `std::optional<std::uint64_t>`.
Each distinct symbol is looked up at most once per operation; unresolved
symbols return `Status::not_found`, callback exceptions return
`Status::invalid`. Provide a stable snapshot of addresses throughout a call.
Callback side effects are not rolled back; the resolver itself never mutates
the supplied artifact or symbol table.

## Arithmetic and encoding

For an absolute relocation the logical operand value is `S + A`. For a
PC-relative relocation it is `S + A - (P + L + B)`, where:

- `S` is the symbol address and `A` the signed addend.
- `P` is the address of the first instruction byte.
- `L` is the actual encoded instruction length when
  `use_instruction_end` is true, otherwise zero.
- `B` is the signed PC bias specified by the validated profile.

The expression is evaluated exactly using two limbs, without modular
wraparound, even when intermediate expressions exceed 64 bits. All
occupied instruction bytes must fit the 64-bit address space. The
exclusive end and biased PC are mathematical coordinates, and may be
outside that space when their difference from the target fits. Values
outside the signed or unsigned logical 64-bit representation, misaligned
values under the operand's scale, values outside its raw width, and
disallowed operand values return `Status::bad_operands`. Signed logical
values use the codec's full sign-extended two's-complement representation.

The final encoding is produced by the codec using the original form ID and
its slices, not by inserting data using untrusted fixup coordinates.
Changes of length, alias/priority shadowing, and still-pending fixups are
rejected. Any failure returns empty bytes and no fixups, not a partially
resolved instruction. The input remains unchanged.

## Artifact integrity and scope

The overload accepting only the artifact reconstructs operands from a
complete decode, substitutes its fixup expressions, and re-encodes the
entire symbolic instruction. It rejects inconsistent byte patterns,
duplicate or out-of-order fixup operands, foreign slices, widths, kinds,
scale and PC metadata. However a different *legal* symbol name, addend,
or non-symbolic operand may produce an internally consistent artifact.
This overload is intended for trusted symbolic producers.

The overload also taking an independent span of original bindings compares
the exact encoded bytes and ordered fixups against that authoritative
source; this detects altered or missing symbolic bindings and changed
legal operand values. Neither overload authenticates a profile, source
file, symbol table or context. The caller must select those from trusted
inputs; for cross-boundary use bind them to independently verified
provenance.

Only the relocation expression described by EDIR's fixed-bit operand
schema is supported. A relocation kind is a profile-defined identifier,
not an ELF/COFF/Mach-O relocation interpreter. No object sections,
relocation pairs, GOT/PLT, symbol binding, instruction widening, relaxation,
or whole-program layout is performed. Variable-length LEB operands cannot
carry symbolic fixups in the current codec; unrelated LEB operands are
preserved, and their actual encoded length contributes to the PC base.
