# Jiterati Lua macros

Load the Lua module with `require("ljiterati")`, or open the Lua libraries and
bind it through `jiterati::LuaRuntime`.
Each script returns the same macro table that it registers by name:

```lua
local add = dofile("Macros/QuickAdd.lua")
local fn = ljiterati.ir.build("sum", "i32", {"i32", "i32"}, add.run)
local dfg = dofile("Macros/DataFlowGraph.lua").run(fn)
for _, edge in ipairs(dfg.edges) do
    print(dfg.nodes[edge.from].kind, dfg.nodes[edge.to].opcode, edge.operand)
end
```

`macro.run(name_or_table, ...)` also invokes a macro. `main` receives the
arguments; `init` and `cleanup` take none. The call returns all results of
`main`. After a successful `init`, `cleanup` runs even if `main` raises.

`ir.build` passes SSA parameters to its callback and returns an owned,
in-memory Jiterati function. `insn.load` pushes a parameter, a local read, or a
literal. Lua booleans become `i1`; integers become `i32` when representable
and `i64` otherwise; floating literals become `f64`. Arithmetic requires two
integers of the same type. `jump_if` consumes an `i1` and takes a true label
and optional false label. Without a false label, a fallthrough block is
created. Across labels, branches, and returns, the operand stack must be
empty after consuming the branch condition or return value. `local_value`
declares an entry-block stack slot, `store` consumes a value for that slot,
and `dec` decrements an integer slot; `CountDownLoop` uses an `i32` counter.

The three graph macros call the corresponding `ljiterati.graph` functions.
Queries also accept a host-supplied `jiterati::Function*`. Results are
independent snapshots with a `name`, `kind`, and 1-based `nodes` and `edges`
arrays:

| Graph | Nodes | Edges |
|---|---|---|
| `cfg` | Basic blocks in function order; `entry` names the first node by ID | `flow`, ordered by each source's `successor` position |
| `dfg` | Parameters, constants, and instructions | `data`, with 1-based IR `operand` and `incoming_block` for phi operands |
| `pdg` | Same as `dfg` | `data`, postdominance-based `control`, and conservative `memory` ordering |

`edge.from` and `edge.to` index `nodes`. Instruction nodes include the native
`instruction` ID, `opcode`, `type`, `block` ID, `block_name`, and `position`
within their block. Block IDs follow CFG node order. Constants hold their
printed value and pool index. Graphs include unreachable blocks; control
dependence uses a virtual exit for terminal and non-exiting blocks.
Control edges identify the determining branch's `successor` position. Memory
edges cover possibly aliasing accesses ordered on a CFG path, including
loop-carried accesses. The `flow`, `anti`, and `output` flags distinguish
write→read, read→write, and write→write ordering respectively.
