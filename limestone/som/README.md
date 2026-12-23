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
