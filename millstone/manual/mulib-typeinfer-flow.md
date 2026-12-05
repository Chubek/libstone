# MuLIB typeinfer-flow

[Example](../examples/modules/typeinfer-flow.c) · [Regression tests](../tests/test_typeinfer_flow.c)

Use `mulib_typeinfer_flow_analyze` to compute which outer runtime type tags each
slot can have at the entry and exit of a control-flow block. A slot may describe
a variable, register, or temporary. The caller supplies the graph and lowers
any expressions to the supported instructions.

## Graph and abstract domain

The tags are unit, bool, int, function, and product. Each slot contains a
nonempty bit set of possible tags. Use `MULIB_TYPEINFER_FLOW_ALL` for an
unknown tag. Function and product tags do not describe argument, result, or
component types. The analysis does not track value ranges or relationships
between slots, even after a copy. A reachable result can overapproximate the
possible runtime states.

A `mulib_typeinfer_flow_graph_t` supplies a block array, a slot count, and an
entry block index. Block and slot indices are zero-based. Each block contains an
instruction array and one terminator. Instructions run in array order. A block
with no instructions may use a `NULL` instruction pointer.

| Instruction or terminator (prefix `MULIB_TYPEINFER_FLOW_`) | Fields and effect |
| --- | --- |
| `SET` | Replace `dst` with the nonempty bit set `tags`. |
| `COPY` | Replace `dst` with the current mask in `src`. |
| `STOP` | No successors. |
| `JUMP` | Pass the block's exit state to `target`. |
| `TEST` | Compare `slot`'s outer tag with the single bit in `tag`. On the true edge to `target`, intersect the mask with `tag`. On the false edge to `false_target`, remove `tag` from the mask. Skip either edge if narrowing leaves the slot with no possible tag. |

Fields unused by an instruction or terminator are ignored. Both targets of a
test may name the same block. Self-edges, back edges to entry, and disconnected
blocks are supported. Incoming states join by per-slot union, including the
initial state at the entry block. A worklist revisits blocks when first reached
or when their input gains a tag. Union only adds facts and there are five tags
per slot, so the worklist reaches a fixed point even in loops.

## Calling and reading results

Include `mulib-typeinfer-flow.h` and define `MULIB_IMPL_TYPEINFER_FLOW` in one
translation unit. The core header supplies `mulib_typeinfer_status_t`; this
module calls no core functions and needs no core implementation switch or
additional native libraries.

Provide `entry_tags` with exactly `slot_count` masks and set `entry_count` to
that count, or use `NULL` and zero to start every slot at
`MULIB_TYPEINFER_FLOW_ALL`. All slots are assumed to have a value when
execution enters the graph. The supplied entry and `SET` masks must include
every tag the corresponding runtime values can have.

On success, `block_in` and `block_out` each contain `block_count * slot_count`
masks in block-major order. Index a slot with `block * slot_count + slot`;
`block_out` describes the state after the instructions and before any edge
narrowing by the terminator. `state_capacity` is the available number of masks
in **each** matrix. `reachable` contains one byte per block (`1` or `0`), with
capacity given by `reachable_capacity`. An unreachable block has zero masks in
both matrices. Capacity past the written ranges is untouched.

An empty graph is invalid. With zero slots, the graph can contain `JUMP` and
`STOP` blocks with no instructions; the matrices can be `NULL` and
`reachable` still reports graph reachability.

All arrays are borrowed for the call and must be large enough for their
declared counts or capacities. The output ranges must be disjoint from one
another and all inputs. There is no setup or cleanup, no heap allocation, and
no state retained across calls. Calls can run concurrently with shared
read-only inputs and separate outputs.

## Validation and bounds

| Status (prefix `MULIB_TYPEINFER_`) | Meaning |
| --- | --- |
| `OK` | The fixed point is available, including reachability. |
| `INVALID` | Required pointer is absent, the entry shape is wrong, or an instruction, terminator, mask, or index is invalid. Zero and unknown tag bits are invalid in `entry_tags` and `SET`; `TEST` also rejects multiple bits. Unreachable blocks are validated too. |
| `LIMIT` | Either output capacity is insufficient, or the graph exceeds 128 blocks, 64 slots, or 4096 total instructions (`MULIB_TYPEINFER_FLOW_MAX_*`). |

Any failure leaves all output bytes unchanged. The bounded worklist uses
storage for at most 128 block indices, a pending byte per block, and 64 default
entry masks. For `B` blocks, `S` slots, and `I` instructions, a block executes
at most `1 + 5*S` times; the work is bounded by
`O((1 + 5*S) * (I + B*(1 + S)))`.

<!-- manual-reference -->
## Source and build reference

[Manual index](index.md) · [Integration guide](integration.md)

| Resource | Location |
| --- | --- |
| Header | [`kernels/mulib-typeinfer-flow.h`](../kernels/mulib-typeinfer-flow.h) |
| Implementation switch | `MULIB_IMPL_TYPEINFER_FLOW` |
| Repository-local includes | [mulib-typeinfer-core](mulib-typeinfer-core.md) |
| Complete example | [`examples/modules/typeinfer-flow.c`](../examples/modules/typeinfer-flow.c) |

The include list includes conditional and implementation-only includes;
it is not a minimal link recipe. Use the example (and any setup header it
includes) for a complete switch configuration. See the integration guide
for dependency placement and platform-specific linking.

Compile the example from the repository root on Linux:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels examples/modules/typeinfer-flow.c -pthread -lm -ldl -o mulib-example
```
<!-- /manual-reference -->
