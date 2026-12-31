# AMD64 System V integer/SSE C ABI

BEKERN's existing `bekern.codegen.calling_convention` operation, with
`abi: "amd64-sysv"`, now consumes explicit, checked object layouts. This
is a native ABI provider for a C compiler, not a C type checker or a
complete ABI implementation. Layout must be computed/checked by the
frontend for the target first.

Reference: the [x86-64 System V psABI, parameter passing](https://gitlab.com/x86-psABIs/x86-64-ABI/-/blob/master/x86-64-ABI/low-level-sys-info.tex).
The supported profile is LP64, integer and scalar SSE, without vector,
X87 or complex-X87 classes.

## Checked Shiba30 bridge

Cephyr's frontend can use the installed optional C++ header
`<MLVM/interop/shiba_amd64_abi.hpp>` with Shiba30's C semantic SDK:

```cpp
namespace abi = mlvm::interop::shiba_amd64;
abi::configure_target(ctx); // set the AMD64 layout before semantic checking
// Parse and analyze through Shiba30; retain the resulting context.
auto payload = abi::signature_for_node(ctx, function_decl_node);
// Pass payload.get() to mlvm_bekern_run with assign_args.
```

The bridge validates the full target layout profile and requires current
checked semantic facts, then walks the actual Shiba30 constructor graph.
It copies type sizes, alignment, member offsets and nested array extents
into owned MLVM values; no C declaration is reparsed. Unsupported type
representations, stale/unchecked facts, incomplete members, flexible arrays
and bitfields fail closed. For variadic calls, append explicit promoted
actual argument descriptors before classification. The bridge's parameter
names are stable synthetic `arg0`, `arg1`, etc.; the compiler owns symbol
bindings and frame locations.

Build the optional integration test with
`-DMLVM_TEST_SHIBA_AMD64_ABI=ON` and an installed Shiba30 package discoverable
by CMake. On AMD64 Linux the optional native oracle compiles and executes
a wrapper generated from a checked C23 function signature, linked with an
independent C caller and callee. No Shiba30 dependency is required to build the native backend
without that adapter.

## Classifying a signature

Call `mlvm_bekern_run("bekern.codegen.calling_convention", payload, options)`
where `options.operation` is `assign_args`. Check the status before
using the returned owned result.

Example payload:

```json
{
  "abi": "amd64-sysv",
  "return_type": {
    "kind": "struct", "size": 16, "align": 8,
    "fields": [
      {"offset": 0, "type": "f64"},
      {"offset": 8, "type": "i64"}
    ]
  },
  "args": [
    {"name": "x", "type": "i64"},
    {"name": "data", "type": {
      "kind": "struct", "size": 16, "align": 8,
      "fields": [
        {"offset": 0, "type": "f64"},
        {"offset": 8, "type": "i64"}
      ]
    }}
  ]
}
```

The scalar `x` retains the historical string location `rdi`.
The aggregate has split pieces `xmm0` and `rsi` at object byte offsets
0 and 8. Its return pieces are `xmm0` and `rax`. The two independent
register banks are reserved transactionally: a split value goes wholly
on the stack if either bank lacks capacity. A subsequent value can use
the bank that was not actually exhausted.

Admitted scalar type strings: `i1, i8, i16, i32, i64, i128,
u8, u16, u32, u64, u128, ptr, f32, f64`. Integer strings describe
value width, not language-level signed promotion or overflow. `void`
is permitted only for returns. Additional admitted descriptors:

- `{"kind":"struct"|"union", "size":N, "align":A,
  "fields":[{"offset":O,"type":T}, ...]}`: exact size and alignment in bytes,
  including padding. Struct fields must not overlap. Union members all start at
  zero. Packed/unaligned members are allowed and force memory when required.
- `{"kind":"array","count":N,"element":T}`: an array inside a
  struct, union or array. Top-level C array parameters must be adjusted
  to pointers before this API. Empty or flexible arrays are not admitted.

The classifier records individual byte classes before eightbyte merging
so that a nested four-byte-aligned aggregate can straddle two parent
eightbytes without losing the source classes. Integer class dominates
SSE on a merged eightbyte. Padding has no class. Ordinary aggregates
larger than 16 bytes or with unaligned scalar leaves use memory.
Alignment must be a power of two no larger than 16; size, depth and
total visited nodes are bounded. Provide all members, not merely a
representative subset. Bitfields, vector types, decimal and extended
floating-point types, arbitrary-width `_BitInt`, and C++ invisible-reference
rules are not implemented.

The result includes:

- `locations` by argument name and `arguments` in original order.
  A register scalar has its legacy string location; split locations
  carry `pieces` with `offset`, `size`, `class`, `register`.
  Stack locations report `stack_offset`; aggregate locations also
  report size and alignment. The ordered records report classification,
  size and alignment independently of register availability.
- `stack_size` covers the actual occupied outgoing area, including
  inter-argument alignment gaps; `stack_allocation` includes final
  padding to a 16-byte multiple. The pre-CALL RSP is the origin of
  all stack offsets. No padding is inserted before the first argument
  except that required by its ABI alignment.
- `return_location`: registers/pieces, void, or an indirect result.
  The latter reserves `rdi` as a caller-owned buffer pointer; the
  callee echoes it in `rax`. Register counts include this hidden GPR.
- Optional `variadic:true, fixed_args:N` computes the outgoing `al`
  vector-register count. The caller must already apply C default
  argument promotions; the API rejects unpromoted narrow integer or
  `f32` anonymous arguments. It does not implement `va_start` inside
  the callee.

## Capturing incoming arguments

Set `capture_entry:true` on an `assign_args` request, supplying
`frame_size`, nonoverlapping aligned negative `frame_offset` slots for the
arguments and `sret_pointer_offset` when the result is indirect. The
additional `instructions` array saves incoming register pieces and copies
the legitimate stack argument area above RBP into those slots, immediately
after the normal prologue. Variadic function entry is rejected; outgoing
variadic calls are supported, but register-save-area construction and
`va_start` inside a variadic function are not yet implemented.

## Emitting direct calls and returns

`lower_call` takes the same signature plus:

- `frame_size`, a 16-byte-aligned nonnegative frame size;
- `frame_offset` on each named argument, a negative displacement
  from RBP for the argument's complete, initialized object representation;
- `target`, a direct linker symbol (ASCII letters, digits, dot and underscore;
  register and operand-keyword spellings rejected), not arbitrary assembly;
- `result_offset` for any non-void result (including a memory result).

Example for a scalar call:

```json
{
  "abi": "amd64-sysv", "frame_size": 32, "target": "foo",
  "return_type": "i64", "result_offset": -24,
  "args": [
    {"name": "left", "type": "i64", "frame_offset": -8},
    {"name": "right", "type": "i32", "frame_offset": -16}
  ]
}
```

The result contains the same classification plan plus an
`instructions` array of machine text records suitable for the existing
`codegen.assembler_emission/print_asm` pipeline. It allocates an
aligned outgoing area, copies stack arguments from the frame, loads
register pieces, sets AL when required, invokes the direct symbol,
restores RSP and saves the result. Result memory is caller-owned.
Odd-sized pieces use bounded byte transfers, never load beyond the
described frame object. Work is bounded; exceptionally large copies
require a caller-provided lowering strategy.

`lower_return` takes `abi`, `frame_size`, `return_type`, and
`frame_offset` for the value unless void. A memory return also needs
`sret_pointer_offset`: the frame slot (8 bytes) containing the incoming
hidden pointer saved by the compiler at entry. It loads the return
registers or copies the result to that pointer and echoes it. It does
**not** emit the epilogue: append existing `emit_epilogue`.

The enclosing compiler must use the existing frame-pointer prologue
and maintain RSP at the bottom of its aligned frame between calls,
handle callee-saved registers, spill live caller-saved values, and
populate incoming argument frame slots with the capture-entry plan.
There is no indirect-call target, dynamic stack allocation, exception
unwind or tail-call support in this profile. Bounds and alignment
validation are structural, not proof of pointer validity or of all
machine behavior.

## Verification

`mlvm_amd64_aggregate_abi` checks classification and malformed layouts.
On x86-64 Linux it independently observes the registers and stack of
compiler-generated native calls and return values.
`mlvm_amd64_call_emit` checks bound and symbol rejection.
`mlvm_amd64_call_oracle` takes the actual BEKERN assembly,
links it with independent C callers and callees through the host toolchain,
and executes mixed aggregate, sret, variadic and odd-sized return paths,
including dynamic incoming register and stack capture.
The host compiler is a test oracle, not the implementation of this backend.
