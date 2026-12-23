# SOM for Limestone

A C11 syntax-tree interpreter for the [Simple Object Machine](https://som-st.github.io/).
All bootstrap classes, control flow and primitives are implemented in C.
The .som examples are client programs. No external VM or language core
is loaded. The standalone build needs a C compiler, ar, make and libm.

## Run

```sh
make check
./build/som examples/Fibonacci.som
./build/som examples/Args.som -- hello world
./build/som -e '1 to: 5 do: [:i | i println]. 42'
./build/som examples/Fibonacci.som -e 'Fibonacci new fib: 8'
```

Files load left to right, one class per file. Load superclasses first.
By default the CLI sends run to a new instance of the last class.
With -- it sends run: with an array containing the class name symbol
followed by argument strings. Expression mode prints the last value.
Files are limited to 4 MiB. The Makefile builds libsom.a and libsom.so
for Unix. CMake exposes Limestone::SOM and accepts BUILD_SHARED_LIBS.

## Embedding

Include som.h and link libsom. The VM owns every object and copies input
text. An object handle is valid until som_destroy on its VM. A NULL result
means failure and is distinct from som_nil. Inspect som_error immediately
after failure. Lookup and type probes can return NULL or zero for absence
without setting a diagnostic. Arrays use one-based indexing.

```c
#include "som.h"
#include <stdio.h>
int main(void) {
    som_vm *vm = som_create(NULL);
    if (!vm) return 1;
    som_value value = som_eval(vm, "| x | x := 6. x * 7");
    int64_t n;
    int ok = som_get_int(value, &n) && n == 42;
    if (!ok) fprintf(stderr, "%s\n", som_error(vm));
    som_destroy(vm);
    return !ok;
}
```

Use som_load for class definitions and som_send for message dispatch.
Classes persist across calls. Expression locals are fresh each time.
Failed calls preserve prior side effects. Each VM is single-threaded and
non-reentrant. Separate VMs share no interpreter state. som_defaults
sets a 64 MiB arena cap, 2 million evaluation steps per call, and a
nesting limit of 256. Configure output and limits before som_create.
The arena retains syntax trees, values and activation records until
destruction, including failed parses. Monitor som_used for reserved
bytes and recycle VMs for long-running workloads. There is no tracing
collector. Resource limits do not sandbox native code.

## Language coverage

- Classes, single inheritance, instance and class fields, class-side
  methods after ----, self, super, implicit receiver returns and explicit ^.
- Unary, binary and keyword sends in Smalltalk precedence order, assignment,
  locals, lexical blocks, mutable captures and non-local returns.
  Invoking a return from a block after its home has exited is an error.
- Signed 64-bit integers, doubles, strings, interned symbols, arrays,
  booleans, nil, conditional sends, loops, reflection and console output.
- SDK registration of native methods and primitive declarations.

This is a subset. The C bootstrap supplies a compact built-in protocol.
Full upstream class-library compatibility, metaclass reflection, automatic
classpath loading, arbitrary precision, Unicode indexing and bytecode
generation are outside this version. Selectors assembled from keywords
are capped at 255 bytes and sends at 32 arguments. Separate adjacent
operator tokens with spaces. Strings use NUL-terminated bytes.

## Tests

make check runs the VM tests, the SDK example against the shared library,
and CLI fixtures. It covers precedence, class-side state, inheritance,
super sends, lexical capture, escaped returns, invalid programs, resource
limits, cross-VM handles and atomic binding registration.

## SOM IR v1

The C11 header som_ir.h defines a stack machine for dynamic OO frontends.
Use tests/ir.c as a minimal producer and headstone/Lapis as a complete
frontend. The SOM source interpreter still evaluates its own syntax tree.

A module borrows contiguous code, text, function and class tables. Counts
are nc, nt, nf and nk. Capacity fields are for growing producers. Provide
valid backing storage and NUL-terminated text with byte lengths excluding
the terminator. This is an in-memory interface for trusted producers.
Initialize unused fields to zero. Function zero is the program entry.
Function intervals are half-open and may contain skipped nested bodies.
Use SIZE_MAX for absent owner or superclass. Owner indexes classes, parent
and name index texts. Captured locals precede arguments. Line and column
travel with instructions.

| Operations | Convention |
| --- | --- |
| INT, FLOAT, NIL, TRUE, FALSE, SELF | Push immediate integer, real or singleton/receiver |
| STRING, SYMBOL, CONST, IVGET | Push value using text index a |
| LOAD, STORE, IVSET | Local index a or field name a. Writes retain top |
| ARRAY, HASH | Collect a elements or a key/value pairs in order |
| INDEX, SETINDEX | Consume container, index and optionally value, push result |
| CALL, BLOCKCALL | Replace receiver and b arguments with result of selector a. Block function in integer |
| CLASS, DEFINE | Install class or method indexed by a, push definition result |
| JUMP, JTRUE, JFALSE | Absolute PC a. Conditional branches consume predicate |
| AND, OR | Keep top on taken edge to a, discard on fallthrough |
| LOOP, REWIND, UNLOOP | Mark stack height, restore, restore and remove mark |
| POP, DUP, RETURN | Discard, duplicate or return top |
| NEG, POS, NOT | Unary replacement |
| Arithmetic, comparisons, SHL | Replace left and right with result |

som_ir_verify follows both edges from each function entry, reporting the
first failing PC, peak operand depth and reachable instruction count.
It checks reachable instructions only. Runtime types and selector lookup
remain dynamic. It does not validate arbitrary memory or serialized input.

som_ir_vm.h supplies som_ir_run for the native SOM message subset.
It supports literals except symbols, globals, self, locals, fields, arrays,
stack operations, jumps, short circuiting, CALL and RETURN. Load classes
with som_load first. Express arithmetic through selector sends such as +.
Other instructions fail when reached. Only nil and false are falsey.
The instruction budget is per invocation. Each send uses the VM's own
execution limits. Pass handles from one VM and release them with som_destroy.

## Optional Linux AMD64 JIT

Run make check-jit with GNU Make and a C++20 compiler. The default C11
build stays independent. The JIT build searches ../../third_party/libdsl
then ../../firestone/libdsl. Override LIBDSL on the make command line or
set LIBDSL_ISA_DIR at runtime to relocate the trusted amd64.isa catalog.

build/som-jit promotes methods on call eight. Embedders link build/libsomjit.a
using the C++ linker, include som_jit.h and call som_jit_enable(vm, threshold).
Zero disables promotion and native dispatch. som_jit_statistics reports
compiled methods, native hits, guard misses and rejected methods.

The tier accepts single explicit returns of integer expressions over arguments
and literals using +, - and *. It lowers to verified SOM IR, rewrites safe
identities with LibDSL EGraph, selects long integer tiles with selectInstructions,
then encodes the catalog templates with an AMD64 emitter. Each allocation
transitions from writable to executable. Up to 256 compiled methods are
retained per VM until destruction, outside the interpreter heap budget.
Methods are considered once. Type changes, operator overrides, insufficient
fuel or depth, overflow and unsupported methods use the interpreter.

For standalone IR, som_jit_compile accepts up to 128 instructions using INT,
argument LOAD, ADD, SUB, MUL and a final RETURN. Pass an error buffer for
diagnostics. som_jit_call returns zero on invalid arguments or overflow.
Free owned code with som_jit_free. See tests/jit.c for both APIs.
