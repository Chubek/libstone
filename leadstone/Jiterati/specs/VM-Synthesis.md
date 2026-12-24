# Lua VM synthesis specification, version 1

The Lua-enabled SDK compiles a Lua table into an immutable stack machine
program. The table defines the machine's opcode numbers and their semantics
as sequences of primitive operations. Synthesis expands the program into
primitive instructions, relocates branches, and verifies stack discipline.
Execution uses the compiled program directly and can outlive the Lua state.

## Spec table

| Field | Type and meaning |
|---|---|
| `version` | Required integer `1`. |
| `name` | Required nonempty string. |
| `arguments` | Input word count, integer in `0..65535`; default `0`. |
| `locals` | Local slot count, integer in `0..65535`; default `0`. |
| `opcodes` | Map from integer IDs in `0..255` to arrays of 1–64 primitive names. |
| `program` | Nonempty array of instructions: `{opcode}` or `{opcode, operand}`. |

Arrays have exactly the integer keys `1..n`, with no holes or additional
keys. Only raw table entries are read. Required entries cannot be supplied by
metatables. Unknown root fields and undefined instruction opcodes are errors.
Numeric values must be Lua integers; floats and numeric strings are invalid.

Every primitive that requires an operand uses the opcode's single operand.
If multiple primitives require an operand, their operand kinds must match and
they all use the same value. An opcode whose primitives require no operand
must use the `{opcode}` form. A branch or return must be the final primitive
of its opcode. A branch operand is a one-based index into `program`; argument
and local operands are one-based indexes into their respective input arrays.
Execution starts at `program[1]` with an empty stack and zeroed locals.

## Primitives

`lhs` is below `rhs` on the stack. A comparison pushes `0` or `1`.

| Primitive | Operand kind | Semantics |
|---|---|---|
| `push` | Signed word | Push the immediate. |
| `arg` | Argument index | Push the selected argument. |
| `load` | Local index | Push the selected local. |
| `store` | Local index | Pop into the selected local. |
| `dup` | — | Duplicate the top word. |
| `drop` | — | Discard the top word. |
| `add`, `sub`, `mul` | — | Replace `lhs, rhs` with `lhs + rhs`, `lhs - rhs`, or `lhs * rhs`, respectively. |
| `div` | — | Replace `lhs, rhs` with signed `lhs / rhs`, rounded toward zero. |
| `eq`, `lt` | — | Replace `lhs, rhs` with `lhs == rhs` or signed `lhs < rhs`, respectively. |
| `jump` | Program index | Branch unconditionally. |
| `jnz` | Program index | Pop a word and branch if it is nonzero; otherwise fall through. |
| `ret` | — | Return the sole word on the stack. |

Words are signed 64-bit integers. Addition, subtraction and multiplication
wrap modulo 2⁶⁴. Division by zero and `−2⁶³ / −1` trap at runtime.

Synthesis rejects reachable stack underflow, unequal stack depths at a
control-flow join, a return with other than one word, and fallthrough out of
the program. At least one return must be reachable in the control-flow graph.
Both successors of a conditional branch are checked without evaluating its
condition. Opcodes, operand types and operand bounds are checked even in
unreachable code. Runtime counts every executed primitive, including a return,
against the per-call step limit (default `100000`). A limit of zero traps
before the first instruction. Limits and traps do not modify the compiled
machine; every call starts with fresh state.

## SDK entry points

```cpp
#include "Jiterati-VM.hpp"

auto machine = jiterati::vm::synthesize_file("examples/vm_synthesis.lua");
auto total = machine.run({10});  // 55
```

`synthesize_lua(source)` and `synthesize_file(path)` execute trusted text
chunks that return the spec table. The loader opens no standard libraries;
the VM step limit applies after synthesis, not to the Lua chunk.
`synthesize(lua_State*, index)` compiles an existing table without executing
Lua code or changing the Lua stack.

When `ljiterati.vm` is registered in a Lua runtime that provides `dofile`:

```lua
local spec = dofile("examples/vm_synthesis.lua")
local machine = ljiterati.vm.synthesize(spec)
assert(machine.name == "sum_to_n")
assert(machine.argument_count == 1)
assert(machine:run({10}) == 55)
assert(machine:run({10}, 200) == 55)
```

Lua `run` takes a dense array of signed integer arguments, followed by an
optional nonnegative integer step limit. Synthesis and runtime failures raise
Lua errors.
