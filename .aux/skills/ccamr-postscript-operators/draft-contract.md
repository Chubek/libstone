# Draft operator contract

Use only as a fallback until the engine and `lqps` define their interfaces.
Neither the loader nor these functions are assumed to exist. Use the real
interfaces wherever they are defined.

- A Lua chunk returns `{ name = "exact PostScript name", run = function(ctx, lqps) ... end }`.
  The future loader can register `name` without executing `run`. On dispatch it
  passes the engine context `ctx` and the `lqps` library. The handler updates
  PostScript state through `lqps`; Lua return values are not PostScript results.
- `lqps.peek(ctx, depth)` reads without popping. Depth `0` is the top; a missing
  operand raises `stackunderflow` without changing the stack.
- `lqps.replace_top(ctx, count, outputs)` removes `count` operands and pushes
  `outputs` in bottom-to-top order after validating depth and capacity. The
  outputs list is dense: PostScript objects, including `null`, are opaque to the
  module and not represented by Lua `nil`. A validation error leaves the stack
  unchanged.
- For helpers not covered here, record the proposed signature, types, effects
  and errors alongside the draft. Reuse shared proposals rather than defining a
  private stack or value model in each operator. If the contract cannot be
  specified, report the blocker instead of emitting a placeholder handler.

## Example: `exch`

Target: `headstone/CCAMR/postscript/operators/exch.lua`.

```lua
-- Draft lqps contract: peek and replace_top.
-- Source: .info/postscript-guide/commands/references/exch/index.html (Level 1).
-- Stack: any1 any2 -> any2 any1. Error: stackunderflow.
return {
    name = "exch",
    run = function(ctx, lqps)
        local below = lqps.peek(ctx, 1)
        local top = lqps.peek(ctx, 0)
        lqps.replace_top(ctx, 2, {top, below})
    end,
}
```

Check that `99 1 2 exch` leaves `99 2 1` bottom to top. Check empty and
single-operand stacks for `stackunderflow` with no mutation. With composite
operands, check that `exch` preserves identity rather than copying objects.
