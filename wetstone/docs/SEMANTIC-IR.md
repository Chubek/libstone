# Wetstone strict semantic IR SDK

The original four headers in `semantic-ir/` remain compatible. WIR1 is the
legacy SSA codec; WIR2 adds types and metadata but does not establish typed
operation semantics. Include `semantic-ir/Semantic.hpp` (or `Wetstone.hpp`)
for the stronger, opt-in semantic module profile. No external runtime,
solver, compiler backend or nonstandard C++ extension is required.

## Header map

| Header | Capability |
| --- | --- |
| Types.hpp | Canonical type constructors, strict recursive validation, contextual immediate range rules and type spelling |
| DataLayout.hpp | Explicit byte-addressed target layouts, endianness, address spaces, integer/floating alignments, checked struct/union offsets, array/vector strides |
| ControlFlow.hpp | Instruction-boundary CFG with normal and exceptional edges, reachability, bounded immediate dominance |
| UseDef.hpp | SSA definitions and uses (including phi-edge uses), strict dominance and bounded exceptional-edge-aware liveness |
| Module.hpp | Typed signatures, globals, external declarations, linkage and effect contracts |
| Verifier.hpp | Structural/typed opcode, call, memory-order, control, result and symbol checks |
| Builder.hpp | Reserved SSA IDs for cyclic phis, block/instruction construction, metadata, checked completion |
| Effects.hpp | Conservative local and transitive effects, recursive-call/CFG cycle detection, explicit external-contract assumptions |
| MemoryGraph.hpp | Partitioned memory SSA with per-edge phis and exceptional clobber versions |
| IntegerSemantics.hpp | Concrete integer arithmetic and comparisons, 1–64-bit signed/unsigned values, wrap/trap/undefined/mathematical policies |
| Interpreter.hpp | Bounded concrete integer execution, simultaneous phis, direct calls, inputs, assertions, assumptions and trap handlers |
| Rewrite.hpp | Transactional typed use replacement and exact integer constant folding |
| ModuleWire.hpp | Versioned WIR3 module serialization, nested WIR2 functions, bounded strict decode |
| Semantic.hpp | Umbrella SDK |

## Example

```cpp
#include "wetstone/semantic-ir/Semantic.hpp"
using namespace wetstone;
using namespace wetstone::semantic;

int main() {
    auto u8 = integer_type(8);
    Module module;
    module.name = "example";
    module.layout = DataLayout::lp64();

    FunctionBuilder b("increment", {u8, {u8}, false});
    b.block();
    Metadata wrap;
    wrap.overflow = Overflow::Wrap;
    auto r = b.value(ir::Opcode::Add, u8,
        {ir::Operand::ref(b.parameter(0)), ir::Operand::constant(1)}, wrap);
    b.ret(ir::Operand::ref(r));
    module.functions.emplace("increment", b.finish());

    verify_module(module);
    auto wire = module_wire(module);
    auto decoded = read_module(wire);
    auto result = execute_integer(decoded, "increment", {BitValue::raw(255, 8)});
    return result.status == RunStatus::Returned && result.value->bits == 0 ? 0 : 1;
}
```

`FunctionBuilder::reserve` reserves a typed ID before its eventual definition,
so a loop phi can reference a value written on a backedge. `finish()` checks
structure, termination and point-level SSA. `verify_module` additionally
checks every operation against its exact type and symbolic declarations.
Definitions must be reachable and use a separate initial block if they have
a loop backedge into their first logical block.

## Type and layout contract

Types are structural and finite, not a C type system. Pointer address spaces
have explicitly specified widths and alignments. Pointers may be opaque or
carry one pointee type (void is treated as opaque). An integer's width and
signedness are independent. Array/vector count is positive and vectors have
scalar lanes; record fields cannot be void. Strict validation rejects
irrelevant fields on a type and limits recursive type complexity.

The provided LP64/ILP32 profiles describe generic layouts, not a claim of
any particular platform ABI. The layout byte is eight bits. Default scalar
alignment is the next power of two of the value's byte size, capped by the
profile; tables may override exact widths. Vectors are padded arrays of
lanes with additional alignment subject to the supplied cap. Objects
report storage/allocated size, alignment, array/vector stride and record field
offsets. All size arithmetic is checked. Packed structs, bitfields, scalable
vectors, nominal recursive types, C flexible arrays, floating formats and
ABI calling conventions need separate target policies.

Globals can be external declarations, explicit zero-filled raw storage, or
exact target-sized byte arrays. Zero-fill means storage bits, not a promise
that the target uses all-zero null pointers or floating zero. Read-only and
linkage fields describe symbol properties; they do not prove absence of
illegal mutation or perform linking.

## Strict operation contracts

The existing opcode and operand representation is reused. Immediate operands
are signed int64 syntax; their contextual integer type must represent the
literal exactly. Materialize other bit patterns with typed computation/input.
Comparisons have at least one typed integer operand and yield unsigned i1.
Branches, assertions and assumptions consume i1. Add/subtract/multiply,
division/remainder, negation, shifts and bitwise operations have the stated
integer result type; shifts may use a different integer count type.

Loads/stores use a pointer SSA operand, optional unsigned byte offset, and a
typed object; a typed pointee must match. Allocation has a byte count and a
pointer result. AddressOf names a declared global in the appropriate address
space. Direct calls match the declared signature (variadic external extras
must be explicitly typed SSA operands); variadic definitions and indirect
calls are not representable by the strict opcode set. Atomic load/store
orders are checked, including consume. The base IR has no atomic RMW/fence
opcodes, so those operations belong to Wetstone's separate concurrency model.
`Sanitize` is a language-specific marker, not automatically a pure copy.

The strict verifier checks shape, typing and SSA availability, not dynamic
memory safety, aliasing, object lifetimes, or semantic equivalence. WIR2
memory_in/out annotations are checked for basic placement/definitions; they
are not a complete memory-dependence certification. Use the computed memory
graph for explicit versioning.

## Control flow and memory

A point (block,index) is immediately before an instruction, or the boundary
after the last instruction. A normal step produces its result at the next
point. An exceptional edge leaves the failing instruction's before point:
its result does not dominate the handler, even if a loop reached the same
site on an earlier iteration. The verifier rejects phis in exception-entry
blocks because WIR2 phis only identify normal predecessor blocks, not
exceptional instruction edges. A frontend can split/normalize handlers.

MemoryGraph creates a version per partition per block entrance, then tracks
each load/store, allocation, free and call. An exception from a potentially
partial write gets a distinct clobber version, never the successful output
version. Multiple faulting instructions in the same block remain different
incoming phi edges. Without a trusted may-touch partition hint, every operation
touches all partitions. Hints apply only to loads/stores; calls/free/allocation
clobber all. Partitioned MemorySSA does not prove disjointness and is not an
atomic ordering or C11 race analysis. The old one-partition
`memory_ssa(ir::Function)` API still works.

Effect analysis unions local effects through the direct call graph. Unknown
externals are conservatively all-effects by default. Opting into assumed
external contracts records the assumed symbols; a contract is not verified
by this analysis. CFG cycles or reachable recursive call cycles contribute
a may-diverge flag. Summaries overapproximate; handled traps may still be
reported as potential effects of internal instructions.

## Concrete execution and rewrites

`BitValue` is an explicit canonical two's-complement bit pattern for widths
1–64. Arithmetic uses unsigned host operations and checked signed magnitudes,
not host signed overflow. Execution distinguishes:

- Value/Returned for a representable or wrapped evaluation.
- Trap when the explicit trap policy rejects an overflow, invalid shift or
  zero divisor; an exceptional target can handle a trap (including a trap
  escaping a direct call).
- Undefined for undefined-policy overflow, or invalid division/count under
  non-trap policies. Undefined executions are never caught by a trap handler.
- Unrepresentable for mathematical arithmetic outside the concrete finite
  representation, not a claim that the source has undefined behavior.
- AssertionFailed, Infeasible, Unsupported and Limit (step/depth budget).

Signed right shift is arithmetic by definition; signed left shift means
multiplication by a power of two, checked according to the given policy.
These are explicit IR semantics, not an automatic model of all C/C23
implementation-defined behavior. In particular checked IR left shift of a
negative value need not be acceptable source-language C. Division/remainder
by zero never produce a fabricated result; signed min/-1 follows the policy.
Parallel phis read old predecessor values before installing new ones.
Input callbacks provide actual typed values; external calls, memory/pointer
execution, floating operations, atomic execution, arbitrary-width integers,
and language-specific sanitize semantics return Unsupported when encountered.
The interpreter's step and recursion limits do not prove termination.

Constant folding uses the same checked concrete arithmetic. It does not fold
faults, unknown inputs, effectful operations or exceptional sites. It
preserves instruction sites and source/provenance metadata, changing the
overflow annotation only when rewriting a proven constant. A budget-exhausted
fold commits nothing. `replace_uses` is a different tool: exact type and
dominance checks plus transactional rollback, **not** a proof that the new
value is equivalent to the old one.

## Wire format and budgets

WIR3 is a deterministic length-framed MODULE envelope containing the data
layout, globals, signatures and effect contracts, and exact nested WIR2
function bodies. Decode charges a shared item budget including all nested
WIR2 bodies, checks the byte limit before allocation, rejects malformed or
duplicate records and verifies the whole module. It is intentionally not
handled by legacy `read_any`, which returns a single function and would lose
module information. Use `module_wire` / `read_module`.

Strict CFG construction is limited to 32768 points; immediate dominance
defaults to four million work units. Liveness reports incomplete on a work
limit; memory graph construction reports budget exhaustion via exception.
These limits are not proof results. The legacy analysis SDK does not
automatically analyze a strict module as mathematical-integer SSA.

## Regression tests

`make check-semantic-ir` runs the focused suite. It is also included in
`make check-core` and CMake's `wetstone.semantic_ir` test. Coverage includes:

- independently evaluated exhaustive small-width arithmetic and 64-bit
  boundary cases;
- target layout, typed opcode and symbol rejection, exceptional dominance,
  liveness, simultaneous loop phis, recursion and execution budgets;
- partitioned memory/exception versions, conservative transitive effects,
  trusted-external policy, and tamper rejection;
- deterministic WIR3 round-trips, framing/item limits, and transactional
  rewrites.
