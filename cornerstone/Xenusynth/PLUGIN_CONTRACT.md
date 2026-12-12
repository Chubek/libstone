# XenuSynth plugin contract (frozen)

This document is the integration contract for the compiler plugins. The
shared types are already committed in:

- `src/xenusynth/plugins/ir.cr` — machine IR (`MFunction`, `MBlock`, `MInstr`,
  `MOp`, `VReg`, `RegClass`, `IR`).
- `src/xenusynth/backend.cr` — `SDK::Backend`, `SDK::BackendRegistry`.
- `src/xenusynth/ext/lowering.cr` — `lowering` block parser.
- `src/xenusynth/plugins/minirisc.cr` — pipeline orchestration and target.

Do not change the public signatures below without coordinating. Build with:

```sh
crystal build src/xenusynth.cr -o build/xenusynth
crystal spec
```

The canonical plugin implementations live in `src/xenusynth/plugins/` so
`xenusynth build` bundles them with generated frontends. The top-level
`plugins/*.cr` files are loader entry points for hosts that import a plugin
directly.

`xenusynth check examples/TillyZ.xns` must keep passing.

## Pipeline

`lower SPEC.xns` → `ISel.select(checked)` → `CtrlFlow.build(function)` →
`ISched.schedule(function, cfg)` → `RegAlloc.allocate(scheduled, cfg)` →
`MiniRISC.emit(scheduled, allocation)`.

Stage names: `cfg`, `isel`, `schedule`, `regalloc`, `emit`.
`lower --stage=cfg|isel|schedule|regalloc` returns a deterministic text
artifact and also stores it in `Context#artifacts`.

## Control flow: `XenuSynth::Plugins::CtrlFlow`

```crystal
CtrlFlow.build(function : MFunction) : CFG
CtrlFlow::CFG#validate! : Nil
CtrlFlow::CFG#successors : Hash(String, Array(String))
CtrlFlow::CFG#predecessors : Hash(String, Array(String))
CtrlFlow::CFG#reachable : Set(String)
CtrlFlow::CFG#dominators : Hash(String, Set(String))
CtrlFlow::CFG#immediate_dominators : Hash(String, String)
CtrlFlow::CFG#loops : Array(CtrlFlow::Loop)
CtrlFlow::CFG#live_in : Hash(String, Set(Int32))       # vreg ids
CtrlFlow::CFG#live_out : Hash(String, Set(Int32))
CtrlFlow::CFG#to_text : String
CtrlFlow::CFG#to_dot : String
```

`CtrlFlow::Loop` has `header : String`, `blocks : Set(String)`,
`back_edges : Array(Edge)`. `Edge` is `record Edge, from, to`.

Required behaviour:

- Branch ops are `Jmp`, `BrZ`, `BrNZ`; `Ret`/`Halt` end a block. A block with
  no terminator falls through to the next block in `function.blocks`.
- `validate!` raises `E_CFG` for duplicate/missing labels, missing entry,
  branch to unknown label, or a terminator that is not last.
- Dominators are over reachable blocks. Loops are natural loops (back edge
  `n -> h` where `h` dominates `n`).
- Liveness is standard backward dataflow over vreg IDs; unreachable blocks may
  be omitted from the result but must not crash.
- Deterministic output: sort labels and IDs.

## Instruction selection: `XenuSynth::Plugins::ISel`

```crystal
ISel.select(checked : Runtime::Checked,
            options : Hash(String, String) = ...) : MFunction
```

Consumes the existing active-profile `Checked` tree (the same one TillyZ and
MiniC produce) and returns a MiniRISC `MFunction` named `"main"`.

Required behaviour:

- One frame slot per checked slot: `function.frame_size == checked.slot_count`.
  Variables live in frame slots (`LoadSlot`/`StoreSlot`); temporaries are
  virtual registers.
- `result_type` is the type of the last top-level `ExpressionStatement`, or
  `nil` for Unit. The function ends with `Ret` carrying that value when
  present.
- Lower definitions, assignment, blocks, `if`/`else`, and `while` using
  explicit blocks and jumps (`BrZ`, `Jmp`). Never rely on implicit fallthrough
  across non-empty blocks.
- Short-circuit `&&`/`||` must use blocks, not eager evaluation.
- Arithmetic/compare/unary ops map to the obvious `MOp`. Positive is `Mov`.
- Boolean literals are `MovImm` 0/1 with `RegClass::Bool`; integer literals use
  `RegClass::Int`.
- Call `IR.validate(function)` before returning. Errors use `E_ISEL` with the
  offending node's span.

The `Checked` fields are `program`, `resolution` (`node.id -> BindingInfo`),
`types` (`node.id -> XType`), `features`, and `slots`.

## Instruction scheduling: `XenuSynth::Plugins::ISched`

```crystal
ISched.schedule(function : MFunction, cfg : CtrlFlow::CFG,
                options : Hash(String, String) = ...) : MFunction
```

- Per basic block, build a dependency DAG: RAW/WAR/WAW on vregs; memory
  dependencies on the same frame slot; terminator stays last.
- List schedule with critical-path priority; deterministic ties broken by
  original order.
- Preserve every instruction (no reordering of `Ret`/branches beyond moving
  within the block), preserve block labels and `result_type`, set
  `schedule_cycles` to the estimated cycle count.
- Raise `E_SCHEDULE` on a dependency cycle.

## Register allocation: `XenuSynth::Plugins::RegAlloc`

```crystal
RegAlloc.allocate(function : MFunction, cfg : CtrlFlow::CFG,
                  options : Hash(String, String) = ...) : Allocation
```

- Allocatable registers are `r0..r(N-1)`. Reserve three scratch registers
  `rN`, `r(N+1)`, `r(N+2)` for the emitter (default N = 8).
- Compute live intervals from `cfg.live_in/live_out` plus instruction
  positions; ranges must cover loop bodies.
- Linear scan or graph coloring; spill when pressure exceeds N. Spill slots
  are absolute frame slots starting at `function.frame_size`; `Allocation#frame_size`
  is the total (variables + spills).
- `locations : Hash(Int32, Location)` maps every virtual register.
- `Location::Register(name)` / `Location::Stack(slot)`.
- Raise `E_REGALLOC` on impossible states. Deterministic output.

## MiniRISC emission and interpreter: `XenuSynth::Plugins::MiniRISC`

```crystal
MiniRISC.emit(function : MFunction, allocation : RegAlloc::Allocation) : String
MiniRISC.run_assembly(text : String) : String
MiniRISC::Backend < SDK::Backend   # already wired in plugins/minirisc.cr
```

Assembly grammar (one instruction per line, `#` comments):

```text
.function main
.frame N
.result Int|Bool|Unit
.registers r0 r1 ...
.scratch r8 r9 r10
B0:
  li r0, 2
  store r0, 0
  load r1, 0
  li r2, 3
  add r3, r1, r2
  ret r3
```

Opcodes: `mov rd, rs`; `li rd, imm`; `add|sub|mul|div|mod rd, ra, rb`;
`neg|not rd, rs`; `and|or rd, ra, rb`; `seq|sne|slt|sle|sgt|sge rd, ra, rb`;
`load rd, slot`; `store rs, slot`; `j label`; `jz rs, label`;
`jnz rs, label`; `ret` / `ret rs`; `halt`; `nop`.

Spilled operands are materialised with the scratch registers; a spilled
destination is computed in a scratch register and stored back. The interpreter
uses arbitrary-precision integers, traps `E_DIV_ZERO`, and displays according
to `.result` (`Int`, `Bool`, `Unit`). `Backend#execute` already calls
`run_assembly`.

## MiniC profile: `examples/MiniC.xns`

MiniC is a second, C-like profile that lowers to the *same* active AST that the
core checker/evaluator understand, so `check`, `run`, and `compile` work, while
the plugin pipeline honours the `lowering` block.

Syntax requirements:

- `int x = 2;` and `bool b = true;` declare mutable bindings; `const int` and
  `const bool` declare immutable ones.
- `x = e;`, `if (e) { ... } else { ... }`, `while (e) { ... }`,
  `for (int i = 0; i < n; i = i + 1) { ... }`, blocks, `;`, expression
  statements.
- C-style precedence for `|| && == != < <= > >= + - * / %`, unary `! + -`,
  parentheses, decimal integers, `true`, `false`, identifiers.
- `//` and `/* ... */` comments.
- Reference cases in the header must include at least:
  `int x = 2; x + 3;` → `5`,
  `int n = 0; while (n < 3) { n = n + 1; } n;` → `3`,
  `int s = 0; for (int i = 0; i < 5; i = i + 1) { s = s + i; } s;` → `10`,
  `int x = 0; if (1 < 2) { x = 7; } else { x = 9; } x;` → `7`,
  `bool b = true; b && false;` → `false`,
  `const int x = 1; x = 2;` → `E_IMMUTABLE`.

The `lowering` block must be present:

```text
lowering for MiniC
{
    target MiniRISC
    stages cfg isel schedule regalloc emit
    registers 8
    spills on
    schedule list
}
```

The `codegen` block should name `target MiniRISC version 1` and describe the
plugin pipeline; `check` requires it when execution is requested.
