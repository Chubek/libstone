# Lapis

Lapis is an embeddable Ruby-language bytecode compiler and virtual machine
implemented in one C11 header. It is an independent implementation for
Headstone. No Ruby interpreter, libffi, C++ runtime, parser generator or
other Libstone component is required at runtime. Link the C math library
where the platform requires it.

Lapis implements a useful **Ruby subset**, with SOM IR and a Ruby object
model. It does not claim complete compatibility with CRuby, mruby, YARV
instruction sequences or Ruby's standard library.

## Build and run

```sh
make
make check
make check-fuzz
./build/lapis examples/factorial.rb
./build/lapis -p -e '6.times { |i| puts i }'
./build/lapis -d examples/counter.rb
```

The `-e` switch evaluates source supplied as a command argument, `-p`
inspects the final value, `-d` disassembles bytecode without running it,
and a filename of `-` reads standard input. A standalone CMake target,
`Lapis::Lapis`, is also supplied.

## Embed

Define `LAPIS_IMPLEMENTATION` in exactly one C translation unit. Other
translation units include the header without the switch. C++17 consumers
can link an implementation built as C11. The top-level `lapis.h`
forwards to `include/lapis.h`.

```c
#define LAPIS_IMPLEMENTATION
#include "lapis.h"

int main(void)
{
    lapis_vm *vm = lapis_vm_new(NULL);
    if (!vm) return 1;

    const char source[] = "[1, 2, 3].map { |n| n * n }";
    lapis_error error;
    lapis_value result;

    lapis_status status = lapis_eval(vm, source, sizeof source - 1,
                                    &result, &error);
    if (status == LAPIS_OK) {
        status = lapis_inspect(vm, result); /* [1, 4, 9] */
        putchar('\n');
    } else {
        fprintf(stderr, "%zu:%zu: %s\n",
                error.line, error.column, error.message);
    }

    lapis_vm_free(vm);
    return status != LAPIS_OK;
}
```

```sh
cc -std=c11 -Iinclude main.c -lm -o main
```

The separate compiler path is `lapis_compile()` → `lapis_run()` →
`lapis_program_free()`. Programs are opaque immutable in-memory bytecode
and may be compiled once and executed by multiple independent VMs.
Source storage is not retained. The final Ruby value is returned
through an out parameter; compilation/evaluation failures leave it unchanged.

### Host API

| API | Purpose |
| --- | --- |
| `lapis_vm_new`, `lapis_vm_free`, `lapis_vm_reset` | VM and heap lifecycle |
| `lapis_default_limits` | Default source execution budgets |
| `lapis_compile`, `lapis_program_free` | Compile and release bytecode |
| `lapis_run`, `lapis_eval` | Run compiled code or source |
| `lapis_disassemble` | Human-readable instruction listing |
| `lapis_vm_bind` | Register a native callback with an arity range and context |
| `lapis_vm_output` | Redirect Ruby output to a host callback |
| `lapis_nil`, `lapis_bool`, `lapis_integer`, `lapis_float` | Immediate value constructors |
| `lapis_string`, `lapis_array` | VM-owned object constructors |
| `lapis_string_data`, `lapis_array_length`, `lapis_array_get` | Borrowed value inspection |
| `lapis_truthy`, `lapis_inspect` | Ruby-style truthiness and representation |

`examples/embed.c` demonstrates a native host function. Build it with
`cc -std=c11 -Iinclude examples/embed.c -lm -o embed`.

Values allocated by a VM remain owned by that VM until reset or destruction.
Do not pass heap values across VM instances. A run creates a fresh top-level
scope and method/class registry; definitions are not preserved across separate
runs. Native bindings and the output callback persist through reset.
The VM is single-threaded and rejects reentrant execution. Independent VMs
may execute independently. Native callbacks must honor the ownership
contract and are trusted application code.

## Compiler and VM

The compiler uses a bounded lexer and a precedence parser, lowering directly
into an instruction stream. Symbols and literal bytes are owned by the
program. Method and block entries identify independent bytecode ranges.
Control-flow instructions use patched jump destinations. Each instruction
carries source location metadata for diagnostics.

The VM is dynamically typed and stack based. It uses local slots, call frames,
class and instance objects, method dispatch, and a VM-owned bounded heap.
Synchronous blocks capture existing local slots and share changes with
their caller. Blocks passed to built-in iterators can nest. Heap objects
are allocated monotonically within the configured budget and reclaimed
on reset/free. There is no tracing garbage collector yet.

The default limits are 1,000,000 instructions, a 16 MiB object heap,
4,096 operand slots and 128 call frames. Compilation separately limits
source size, nesting, names, local slots and instruction count.
These are resource controls, not an operating-system sandbox.
The embedding application is responsible for controlling native callback
capabilities, external resources and untrusted code execution.

## Supported source features

- Decimal signed 64-bit integers, floating-point numbers, booleans,
  nil, byte-oriented strings, symbols, arrays and hashes.
- Arithmetic, exponentiation, comparison, short-circuit logical operations,
  and array append/string concatenation through `<<`.
- Local variables, instance variables, ordinary and compound local assignments,
  indexed array/hash reads and simple indexed assignments.
- `if/elsif/else`, `unless`, `while`, `until`, postfix conditionals,
  bare loop `break` and `next`.
- Fixed-arity methods, recursive calls, explicit and implicit method returns,
  parenthesized arguments, basic command-form calls, and endless methods.
- Top-level class declarations with method definitions, single inheritance,
  instance construction, initialization, and instance-method dispatch.
  Class bodies are restricted to method definitions.
- Synchronous `do ... end` and brace blocks with fixed parameter lists.
  Integer `times`, Array `each/map/collect/select/reduce/inject`,
  and Hash `each` support blocks with lexical capture.
- Core methods include `puts`, `print`, `p`, `raise`, `nil?`,
  `inspect`, `to_s`, `to_i`, `to_f`, `length`, `size`, `empty?`,
  `push`, `append`, `pop`, `first`, `last`, `reverse`, `include?`,
  `keys`, `values`, `key?`, `upcase`, `downcase`, `even?` and `odd?`
  on applicable types. `class_name` is a Lapis convenience method.

## Compatibility boundaries

The compiler rejects many unsupported constructs explicitly. Future work
includes arbitrary-precision integers, ranges, modules, singleton methods,
full Ruby object/class semantics, constant assignment, visibility,
keyword/optional/variadic arguments, nonlocal block control transfers,
general stored closures and `yield`, exception handling, string interpolation,
regular expressions, Unicode/encoding semantics, require/load, standard
libraries, native MRI extension compatibility, and bytecode serialization.
Ruby's exact command-call grammar, complete local scope analysis, standard
collection mutation semantics and full equality/hash semantics are not yet
implemented. String indexing and size are byte-oriented, and integer
overflow produces a runtime error. Float division follows native floating
point behavior. Hash keys that are arrays/hashes use identity.
Deep structural equality is bounded. Iteration is limited to the collection's
initial length, even when a block appends elements. No implicit OS or network
bindings are installed.

Consult the official Ruby syntax reference for the intended baseline:
[assignment](https://docs.ruby-lang.org/en/master/syntax/assignment_rdoc.html),
[control expressions](https://docs.ruby-lang.org/en/master/syntax/control_expressions_rdoc.html),
and [methods](https://docs.ruby-lang.org/en/master/syntax/methods_rdoc.html).

## Validation

`make check` compiles the header as C11 with warnings as errors, exercises
compiler/VM/embedding behavior, checks a separately linked C++17 consumer,
and tests the CLI. `make check-fuzz` compiles and runs a deterministic
20,000-input syntax/VM stress harness. The tests specify the current
compatibility boundary; they do not represent the full upstream Ruby test suite.

## SOM IR

The parser emits Limestone SOM IR directly. Compilation verifies the module
before publishing it. The Lapis interpreter implements all 48 operations
with Ruby semantics. Use lapis_ir(program) for a borrowed view. Treat all
tables as immutable and release them together with lapis_program_free.
Use -d with examples/counter.rb to inspect methods, fields and block calls.

Run make check-som in the monorepo to compile examples/som.c. It passes
the same instructions directly to the SOM message interpreter and prints 3.
Only operations and selectors shared by the two runtimes are portable.
Run sh sync-ir.sh after editing limestone/som/include/som_ir.h to refresh
the standalone header. The check-som target detects drift.
