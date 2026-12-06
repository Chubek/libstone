# G-machine SDK example

This plugin is a small, lazy, integer G-machine variant, separate from CESK-Theta
and MetaKrivine. It demonstrates separately registered components over a
versioned textual tape. It does not add another native tracing engine.
It follows the lazy graph-reduction model in [Peyton Jones and Lester,
*Implementing Functional Languages*, chapter 3](https://www.cse.iitb.ac.in/~as/fpcourse/PJ_DL_book.pdf#page=87),
with a deliberately smaller instruction set.

Build from the repository root:

```sh
cmake -S limestone/traceml/sdk -B build/traceml-sdk -DTRACEML_SDK_BUILD_TESTS=ON
cmake --build build/traceml-sdk
ctest --test-dir build/traceml-sdk --output-on-failure

SDK="$PWD/build/traceml-sdk"
P="$SDK/plugins/gmachine/traceml-gmachine.so"  # adjust the suffix if needed
"$SDK/traceml-sdk" --plugin "$P" list
"$SDK/traceml-sdk" --plugin "$P" run gmachine.parse \
  < limestone/traceml/sdk/plugins/gmachine/example.gm > example.tape
"$SDK/traceml-sdk" --plugin "$P" run gmachine.verify-stack < example.tape
"$SDK/traceml-sdk" --plugin "$P" run gmachine.run < example.tape  # 84
"$SDK/traceml-sdk" --plugin "$P" pipe traceml.gmachine.asm.v1 \
  gmachine.parse gmachine.rewrite gmachine.validate gmachine.run \
  < limestone/traceml/sdk/plugins/gmachine/example.gm  # 84
```

| Capability | Behavior |
| --- | --- |
| `gmachine.parse` | Token PEG via Firestone LibLR; emits a canonical G-machine tape. |
| `gmachine.run` | Unwinds a spine of applications, enters saturated globals, and updates redexes with indirections. |
| `gmachine.analyze` | Reports each global's arity, maximum operand-stack height, and instruction count. |
| `gmachine.profile` | Runs the program and counts completed reductions by global, including shared thunks. |
| `gmachine.rewrite` | Removes `slide 0` and re-emits the validated tape. |
| `gmachine.validate` | Checks tape syntax, globals and stack preconditions; passes valid input through unchanged. |
| `gmachine.verify-stack` | Checks the stack-height invariant for every global independently; not a termination, type, or overflow proof. |

An assembly module contains definitions of the form
`def name arity: instruction; ... return; end`. The zero-arity entry is
`main`. Integers are signed 64-bit, comments begin with `#`, and arithmetic
traps on overflow. A canonical tape starts with `gmachine-tape 1` on its own
line, then the definitions. Opcodes:

- `push-int n`, `push-global name`: push a node.
- `push i`: duplicate the node `i` slots below the top (zero means top).
- `mkap`: pop the function first and the argument second, then push the
  application without forcing it. Push arguments right to left when building
  nested applications. At entry, arguments begin on the stack, with the first
  argument on top.
- `eval`: force the top to weak head normal form. Under-applied functions are
  values; applying an integer or explicitly forcing a black hole traps.
- `add`, `sub`, `mul`: pop right then left, force both to integers, push result.
- `slide n`: retain the top, removing `n` items below it.
- `return`: return the top. On entry to a saturated global, the engine marks
  that heap node as under evaluation. On return it updates that node with an
  indirection to the result, so aliases see the same reduction.

Execution uses a bounded heap without GC, bounded fuel and bounded evaluation
depth. The rewrite preserves guest results and traps in the unbounded instruction
semantics, not host budget consumption. This sample's runtime is C++; a CCAMR
runtime would need a stateful machine adapter (or a CCAMR interpreter compiled
through the CCAMR-to-CESK frontend) and its own trace/deopt contract.
