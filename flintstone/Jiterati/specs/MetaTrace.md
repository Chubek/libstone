# S-expression interpreter and meta-tracing SDK

`Jiterati-Trace.hpp` exposes `jiterati::trace::SDK` and `Session`. A
session profiles one interpreter by control location. At a hot location it
records actual interpreter operations up to the first loop backedge to that
location, a halt, or the configured trace-length limit. Cached traces replay
against fresh frame values. The guest step budget counts committed
interpreter transitions, including those executed by successful traces.

```cpp
#include <Jiterati-JIT.hpp>
#include <Jiterati-Trace.hpp>

jiterati::trace::SDK sdk;
auto machine = sdk.load("cesk", "(program (x) (+ x 1))");
jiterati::trace::Options options;
options.hot_threshold = 2;
jiterati::trace::Session session(std::move(machine), options,
    jiterati::jit::make_backend(jiterati::jit::host_target()));
auto result = session.run({41});  // 42
```

By default cached traces execute in the portable trace engine. Supplying a
host-callable backend enables JIT compilation through the normal Jiterati
pipeline. A rejected native lowering retains its portable trace;
`native_diagnostic(pc)` reports the backend error. `emit_assembly(pc, backend)`
emits a recorded trace for a chosen BE. The native trace ABI is
`uint64_t(uint64_t*)`: the argument is a private working copy of the interpreter
frame, `1` commits it, and `0` resumes interpretation from the trace entry
with the untouched original frame. Guards cover observed control and dynamic
frame bounds. `stats()` reports recording, replay, side exits, and native
execution separately.

## Syntax and extension

The parser reads one S-expression consisting of atoms and parenthesized
lists. Whitespace separates atoms; `;` starts a line comment. Parsing errors
report a byte offset. There are no quoted strings or implicit coercions.

Register a dialect using `sdk.register_semantics(name, factory)`, where the
factory receives a parsed `SExpr` and returns a `Machine`. The `Machine`
initializes a fixed-size word frame per invocation, starts at control location
zero, and defines `step(pc, context)`. It returns `{next}` to continue or
`{0, true}` to halt, with the result in frame slot zero.

`Context` performs word loads, stores, wrapping arithmetic, and comparisons.
Use `test(word)` to branch on a predicate and `specialize(word)` to obtain a
guarded control target or another exact dynamic value. Keep mutable guest
state in the frame and opaque `Word` handles within one step. Interpreter
steps must not have external side effects: a failed replay discards its
writes and re-executes the original step. A dialect controls the meaning and
validation of its own S-expressions.

## CESK semantics

Use an expression directly for zero arguments, or wrap it as
`(program (param ...) expression)`. Signed 64-bit literals, variable
references, `+`, `-`, `*`, `=`, `<`, and `(if test then else)` operate on
machine words; zero is false. The evaluator supports `(lambda (x) body)`,
unary application `(function argument)`, `(let x value body)`,
`(letrec x value body)`, `(set! x value)`, and `(begin expr ...)`.
Closures capture an environment of store addresses, not copies of values;
`set!` updates the binding visible through existing closures. Calls preserve
the caller's continuation and environment. The top-level result must be an
integer.

## G-machine semantics

```lisp
(gmachine
  (params 1)
  (global increment 1 (push 0) (eval) (push-int 1) (+) (return))
  (main (push-arg 0) (push-global increment) (mkap) (eval) (halt)))
```

`(push n)` duplicates an operand at stack depth `n` from the top; `(pop)`
discards the top. `(push-arg n)`, `(push-int value)`, and `(push-global name)`
push graph nodes. `(mkap)` builds an application with the function on top and
its argument below it. `(eval)` unwinds to weak head normal form. A saturated
global receives its arguments on the stack, with the first argument on top;
`(return)` updates the application node with its result, preserving sharing.
Partial applications are values and can be applied later. Arithmetic
instructions `(+), (-), (*), (=), (<)` pop two evaluated integers and push
the result. `(label name)`, `(jump name)`, and `(jump-if name)` are local to
one instruction sequence; `jump-if` pops an evaluated integer. `(halt)`
returns an evaluated integer from `main`. Globals and main each trap on
fallthrough.

Both built-ins use bounded operand stacks and bump-allocated stores. A run
traps on exhaustion rather than reallocating or changing the trace frame.
