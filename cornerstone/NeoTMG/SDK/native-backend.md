# Verified native SSA backend

The existing `select` / `native` stages accept a `kind: ssa` artifact whose
data is JSON. The default `x86-64` target emits a Linux System V AMD64 callable
symbol `neotmg_entry` returning one 64-bit integer. It is an eager, ordered SSA
machine: every operation in each *visited* block runs in declaration order,
even if its result is not used. This matters for trapping divisions.

The legacy postfix example remains unchanged:

```json
{"ops":[{"id":"%0","op":"const","value":"42"}],"result":"%0"}
```

All value IDs are % followed by nonempty ASCII decimal digits. Function
parameters are optional and have the same 64-bit representation as local
values. Their declaration order is the order of the integer arguments in
the System V ABI; the first six use registers and the rest use stack slots.

```json
{"params":["%0","%1"],
 "ops":[{"id":"%2","op":"add","args":["%0","%1"]}],
 "result":"%2"}
```

The example exports `int64_t neotmg_entry(int64_t, int64_t)`. The bits may also
be interpreted as unsigned by the caller. Use signed decimal strings for
constants (range -2^63 through 2^63-1), avoiding JSON floating-point rounding.

## Control flow

Instead of `ops` and `result`, an artifact may specify a nonempty `blocks`
array. A block has a `label`, optional `params`, `ops`, and exactly one
`term`. The first block is the entry, and it has no block parameters. A jump
provides values matching the target block's parameter count, with **parallel**
assignment semantics (including self-loop swaps). Block labels must start
with an ASCII letter or underscore, then may contain ASCII letters, digits,
underscore, dot and dash. Value IDs are unique across the function.

```json
{
 "params":["%0"],
 "blocks":[
  {"label":"entry","ops":[],
   "term":{"op":"condbr","cond":"%0","then":"one","else":"zero"}},
  {"label":"one","ops":[{"id":"%1","op":"const","value":"1"}],
   "term":{"op":"br","target":"exit","args":["%1"]}},
  {"label":"zero","ops":[{"id":"%2","op":"const","value":"0"}],
   "term":{"op":"br","target":"exit","args":["%2"]}},
  {"label":"exit","params":["%3"],"ops":[],
   "term":{"op":"return","value":"%3"}}
 ]
}
```

The three terminator forms are:

- `{"op":"return","value":"%id"}`
- `{"op":"br","target":"label","args":["%id",...]}`
- `{"op":"condbr","cond":"%id","then":"label","then_args":[],
     "else":"label","else_args":[]}` (nonzero means true).

Argument lists may be omitted when empty. Loops use a back edge to a block,
with updated block-argument values. The native bridge independently verifies
unique definitions, defined labels and values, arity, reachability, and
dominance before emitting assembly. An operation's result cannot be used
before its definition; an edge uses values available at the **source**
terminator, not the destination. Block parameters are definitions at the
start of their block. Unreachable blocks are rejected, rather than silently
discarded. The verifier caps functions at 4096 values, 256 blocks and 128
function or block parameters, within a 256 KiB textual bridge input limit.

## Arithmetic and effects

| Operation | Exact behavior (64-bit) |
| --- | --- |
| const / copy | Signed decimal constant or bit-exact copy |
| add / sub / mul / neg | Wrap modulo 2^64 |
| and / or / xor / not | Bitwise |
| shl / lshr / ashr | Left, logical right, arithmetic right; count reduced modulo 64 |
| sdiv / srem | Signed quotient truncated toward zero / signed remainder; trap on zero divisor or MIN/-1 |
| udiv / urem | Unsigned quotient/remainder; trap on zero divisor |
| eq / ne | Equality/inequality, produce 0 or 1 |
| slt / sle / sgt / sge | Signed comparisons, produce 0 or 1 |
| ult / ule / ugt / uge | Unsigned comparisons, produce 0 or 1 |

All operations except const, copy, neg, not have two operands. Division and
remainder traps are observable synchronous CPU integer faults on Linux
(`SIGFPE` by default), including unused results. A branch that is not taken
does not evaluate operations in its target block. The core add/sub/mul/sdiv
tiles still use LibDSL's instruction selector; separate single-operation
selection and ordered emission avoid treating observable traps as dead
expression roots. Other operations use explicit amd64 lowering.

## Invoking the backend

With `make codegen` completed, a Perl SDK consumer can assemble an artifact:

```perl
my $ir = {params=>['%0','%1'],ops=>[
    {id=>'%2',op=>'mul',args=>['%0','%1']}
],result=>'%2'};
$sdk->pipeline({kind=>'ssa',data=>NeoTMG::json($ir)}, ['native'], 'file:math.o');
```

Use the `select` pass to examine the assembly or `native` to assemble it.
Define and link a C prototype matching the declared parameters. The bridge
uses ordinary stack slots and parallel-copy scratch space, so it avoids
register-allocation or phi-clobber hazards at the cost of redundant loads.
No calls, pointers, heap, floating-point, exception handlers, multiple
functions, or other native targets are implemented here. For multi-dialect
intermediate-language support, use the separate MLVM backend; this backend
is an intentionally explicit integer SSA reference path. Generated loops
can be nonterminating; apply the usual process limits when executing native
objects from trusted compiler inputs.

The test `t/native_backend.t` builds generated assembly into an executable
and compares 4096 deterministic randomized input pairs across 26 operations
against independent C unsigned/signed arithmetic. It also checks block
arguments, loops, stack ABI, arithmetic limits and actual child-process
faults, and verifies rejection of malformed SSA. Existing calculator CLI
tests continue to exercise selection and object generation end-to-end.

## Firestone verification and edge-copy profile

In the monorepo, build and test the optional profile with:

```sh
make codegen-firestone
NEOTMG_CODEGEN="$PWD/build/neo-codegen-firestone" \
  NEOTMG_REQUIRE_FIRESTONE=1 prove -l t/native_backend.t t/extensions.t
```

This profile first runs the native verifier, then constructs a complete
`firestone::ir::SimpleSSAGraph` with typed i64 declarations and independently
calls `verify()`. Comparisons become i1 comparisons followed by an explicit
i64 0/1 select; branch conditions become i1 nonzero tests. Each CFG edge
receives a synthetic predecessor block, so even two arms targeting one block
can have distinct phi operands. Opcode annotations retain the original SSA
spelling (signed and unsigned division, comparison and shift variants).
Firestone's abstract opcodes alone do not encode all the native overflow or
trap semantics, so the verified graph is not used as an optimization input.

At assembly emission, edge-argument assignments are resolved by
`firestone::regalloc::ParallelCopyResolution` using nonaliasing stack
locations and one scratch cell for cyclic moves. Acyclic moves do not need
scratch, and self-copies are removed. This is native use of Firestone IR,
dominance and parallel-copy infrastructure, not a Perl wrapper around an
unrelated executable. Register *selection* remains explicit stack-based
lowering; the profile does not claim general register allocation.

The default standalone profile remains available without the additional
Firestone headers. Both profiles have the same artifact format and eager
execution semantics. In the Firestone test mode each selected assembly
artifact must include the profile marker before the differential executable
test runs.
