# SOM for Limestone

A C11 syntax-tree interpreter for the [Simple Object Machine](https://som-st.github.io/).
The C runtime provides the bootstrap classes and primitives. SOM classes
outside the bootstrap, including the upstream collection library, can be
loaded from source on the classpath. The standalone build needs a C
compiler, `ar`, `make`, and `libm`.
Unicode classification uses the in-tree `third_party/utf8proc`; no system
Unicode library or locale setting is required.

## Run

```sh
make check
./build/som examples/Fibonacci.som
./build/som examples/Args.som -- hello world
./build/som -cp examples Args hello world
./build/som -e '1 to: 5 do: [:i | i println]. 42'
./build/som examples/Fibonacci.som -e 'Fibonacci new fib: 8'
```

Use a class name or load one or more files left to right, one class per
file. The CLI searches the explicit files' directories, the ordered `-cp`
directories, then the current directory. Separate directories with `:`
on Unix or `;` on Windows. The loader resolves superclasses and referenced
classes on demand, and reports class-name mismatches and cycles.

The CLI instantiates the entry class and sends `run:` if defined, otherwise
`run`. The argument array starts with the class name string, followed by
the other command-line strings. The legacy `Class.som -- args` form sends
`run:` with a class name symbol. `-e` prints the last value. `system exit:`
sets the CLI exit status.

Files are limited to 4 MiB. The Makefile builds `libsom.a` and `libsom.so`
for Unix. CMake exposes Limestone::SOM and accepts BUILD_SHARED_LIBS.

## Embedding

Include `som.h` and link `libsom`. The VM owns every object and copies
input text. An object handle is valid until `som_destroy` on its VM. A
`NULL` execution result means failure or a guest exit, distinct from
`som_nil`. Check `som_exit_status` and `som_error` immediately. A guest
exit unwinds the current execution without terminating the host. Lookup
and type probes can report absence without setting a diagnostic. Arrays
use one-based indexing.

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

Use `som_load` for class definitions and `som_send` for message dispatch.
To load from disk, call `som_load_file` or configure `som_set_classpath`
before calling `som_load_class`, `som_eval`, or `som_run`. A new VM has
no implicit search path. The `System loadFile:` primitive can read files
directly. `som_sdk.h` describes native method registration and field access.

Classes persist across calls. Expression locals are fresh each time. Failed
calls preserve prior side effects. Each VM is single-threaded and
non-reentrant; separate VMs share no interpreter state. `som_defaults`
sets a 64 MiB heap cap, 2 million evaluation steps per call, and a nesting
limit of 256. Configure output and limits before `som_create`. The heap
keeps handles exposed through the embedding API valid through VM
destruction. Unreachable guest allocations, including cycles and temporary
syntax trees, can be reclaimed by `system fullGC`. Monitor `som_used` for
VM heap usage. The interpreter is not a sandbox.

## Language coverage

- Classes and metaclasses, single inheritance, instance and class fields,
  class-side methods after `----`, `self`, `super`, implicit receiver
  returns, and explicit `^`.
- Unary, binary and keyword sends in Smalltalk precedence order, assignment,
  locals, lexical blocks, mutable captures, non-local returns, and
  `escapedBlock:`, `unknownGlobal:`, and `doesNotUnderstand:arguments:` hooks.
- Integers, doubles, byte strings, interned symbols, arrays, booleans, nil,
  conditionals, loops, reflection, console and file I/O, and timing.
- Native method registration and primitive declarations.

The CLI enables wide integers up to 16,384 bits. Embedders get checked
signed 64-bit integers by default and can opt in with `som_enable_bigints`.
`som_get_int` fails for a value outside the signed 64-bit range. Strings
and symbols can contain NUL bytes; use `som_get_string_bytes` for their
full length. Indexing remains byte-oriented. `isLetters`, `isDigits`, and
`isWhiteSpace` classify Unicode letters, decimal digits, and whitespace in
UTF-8; they return false for empty or malformed text.
Keyword selectors are capped at 255 bytes and sends at 32 arguments.
Separate adjacent operator tokens with spaces. `system fullGC` collects
synchronously and returns true if it reclaimed memory. `system gcStats`
reports collection count, time spent collecting in milliseconds, and
current VM heap usage in bytes.

## Tests

`make check` runs the interpreter, garbage collection, IR, SDK, classpath,
and conformance tests. For a standalone CMake build, use `ctest --test-dir build`
after building with `BUILD_TESTING=ON`.

With an [upstream SOM checkout](https://github.com/SOM-st/SOM), run:

```sh
upstream=/path/to/SOM
./build/som -cp "$upstream/TestSuite:$upstream/Smalltalk" TestHarness --fail-on-optionals
./build/conformance tests/conformance "$upstream/TestSuite/BasicInterpreterTests"
```

Upstream revision `12ddd9b` reports 221 successful tests and no unsupported
optional features. The standalone conformance runner also exercises 61
upstream interpreter cases.

## SOM IR v1

The C11 header som_ir.h defines a stack machine for dynamic OO frontends.
Use tests/ir.c as a minimal producer and headstone/Lapis as a complete
frontend. The SOM source interpreter still evaluates its own syntax tree.

A module borrows contiguous code, text, function and class tables. Counts
are nc, nt, nf and nk. Capacity fields are for growing producers. Provide
valid backing storage and NUL-terminated text with byte lengths excluding
the terminator. String and symbol literals can contain interior NULs;
global, field, and selector names cannot. This is an in-memory interface
for trusted producers.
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

`som_ir_vm.h` supplies `som_ir_run` for native execution of all v1 opcodes.
Hashes preserve insertion order and support indexed lookup and update.
`CLASS` declares or reopens a class; `DEFINE` installs a method whose IR
remains valid when the original module is released. `BLOCKCALL` runs
synchronous iterator blocks (`times`, array `each`, `map`, `collect`,
`select`, `reduce`, `inject`, and hash `each`) with lexical captures.

Direct IR integer arithmetic stays in the signed 64-bit range. IR sequence
indexing is zero-based with negative offsets from the end; SOM messages
such as `at:` use one-based indexing. Only nil and false are falsey.
The instruction budget is shared across nested IR calls in an invocation,
and native sends use the VM's own execution limits.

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
