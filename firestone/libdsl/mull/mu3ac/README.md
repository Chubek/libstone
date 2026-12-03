# Mu3AC: MuLL's three-address native backend

Mu3AC lowers the validated, optionally reduced MuLL graph into per-function,
non-SSA register code. For example, from `firestone/libdsl`:

```cpp
#include "mull/mu3ac/Mu3AC.hpp"
mull::Runtime runtime;
auto graph = runtime.compile("return 6*7;", "answer.mull");
auto program = mull::mu3ac::Lowering{}.compile(graph);
auto catalog = dsl::isa::load("amd64", "instr");
auto rules = mull::mu3ac::selectionRules(runtime.readSource("rwbank/mull-native.sexpr"));
auto assembly = mull::mu3ac::X86_64{}.emit(program, catalog, rules);
```

`Runtime.parse` returns the original tree. `Runtime.compile` validates and reduces
it with the runtime's graph rules. Both return S-expressions without evaluating
user code or importing packages.

## Representation

`Program` contains `Function`s, each with parameter names, a virtual-register
count, and an ordered instruction sequence. Each instruction carries a source
line/byte-column. `Program.dump()` emits an S-expression:

```scheme
(mu3ac 1
  (function 0 2 (params)
    (tick (site 1 1))
    (number 1 "42" (site 1 8))
    (return 1 (site 1 1))
  )
)
```

That example is schematic, not the exact register numbering of every source.
The CLI emits this format for inspection; it does not yet accept it as source.

| Family | Operations and semantics |
| --- | --- |
| Values | `nil`, `number`, `string`, `literal`, `move` |
| Bindings | `load`, `bind`, `check-store`, `store`, `alias` |
| Computation | `unary`, `binary`, `member`, `index` |
| Scope | `enter`, `leave` |
| Control | `label`, `jump`, `branch-false`, `return` |
| Calls/data | adjacent `param` instructions followed by `call`, `list`, or `record`; `closure` references another function |
| Budget | `tick`, emitted for evaluated source nodes |

Arithmetic has at most two value inputs and one result. General calls use
explicit parameter instructions. Values are opaque 64-bit runtime handles;
registers are initialized to nil and may be assigned at branch joins. Scope and
binding cells are distinct from temporary registers. `and`/`or` lower to branches
and moves, preserving operand-valued results and left-to-right effects.

Closures retain live lexical environments, including later declarations and
references. Function creation does not evaluate its body. Loop breaks unwind
exactly the active body scopes; a partial iteration does not replace the last
completed iteration's result. `check-store` precedes the assignment RHS so an
invalid or immutable target fails before RHS effects.

The lowering accepts MuLL operations including collections, closures,
references, and loops. It bounds functions
at 4096, registers per function at 4096, total instructions at 262144, and literal
arguments/parameters/collection entries at 256. Oversized or unsupported input
is rejected, not executed by a hidden interpreter fallback. These bounds do not
limit the sizes of collections returned by library calls.

## Instruction selection

The backend sends binary64 addition, subtraction, multiplication, and division
to LibDSL's `dsl::isa::selectInstructions` with the AMD64 catalog. The
[`mull-native.sexpr`](../../rwbank/mull-native.sexpr) patterns map each numeric
operation to a catalog tile. The backend renders the selected operand roles and
suffix from the catalog syntax. The runtime checks and unboxes operands first,
handles string/list overloads of `+`, and checks that the result is finite when
boxing it. Branches, calls, and other dynamic operations use the native runtime
ABI.

## Native code and ABI

`X86_64.emit` produces GNU assembler text for **Linux ELF/System V AMD64**.
The backend emits real native function bodies, branch labels, scope operations,
calls, and returns; it never embeds entry source for `Runtime.run`. Baseline
code generation keeps handle registers in stack slots and call arguments in a
bounded scratch area. Runtime helpers operate on LibDSL's dynamic `Value` type.

The emitter preserves the platform's stack alignment and callee-saved frame
pointer, emits CFI unwind descriptions so C++ errors can traverse generated
frames, uses length-bearing byte views for strings/record keys, and marks the
stack non-executable. It checks register ranges, function references, labels,
and parameter/consumer balance. No assembler or shell is invoked by the library.

Generated objects export `mu3ac_entry` and `mu3ac_config`, with a versioned,
136-byte native configuration record and a private `mu3ac_*` helper ABI.
`Runtime.cpp` implements that ABI; `Main.cpp` provides process startup.
The CLI links the matching runtime archive.
Do not mix the private native ABI across releases or assume native artifacts
are a portable bytecode format. Each generated object is an entry module, not
a general multi-module linking format.

Native calls still support ordinary `G`, standard-library records, package
closures, and host callbacks. Imported source packages currently run in the
existing interpreter. Backend accounting hooks share source-step, script-call,
and environment budgets across this boundary. The flat backend does not use
the interpreter's AST evaluation-depth guard; parser/IR depth, call depth, native
stack availability, and its own register/frame budgets remain relevant.
Optimization and backend allocation strategies need not consume identical
budgets. This is not a native-code performance claim or a security sandbox.

The native context retains handles/values and environments until execution
finishes. The additional `maxValues` arena budget defaults to two million;
large loops can reach it before exhausting the source-step budget. Generated
executables embed the graph rewrites for interpreted packages; package files
and shared foreign libraries remain external. Explicit double-only C-ABI
bindings are described in [`../cli/README.md`](../cli/README.md) and `mull(1)`.
