# SequentIR

A normalized, strict sequent-calculus IR for Novostone, with explicit cuts,
named continuations, affine and linear value contexts, and a source-target
compiler. The first dialect is a first-order scalar core. It trades a general
classical proof language for a representation with straightforward CFG
lowering. See [the semantics](spec/Semantics.md) for precise guarantees.

## Build and use

From this directory, with a C++17 compiler, C11 compiler and Python 3.10+:

```sh
make
make test
build/seqir --help
build/seqir verify examples/sum.seq
build/seqir analyze examples/sum.seq
build/seqir schedule c examples/sum.seq
build/seqir optimize examples/sum.seq
build/seqir run examples/sum.seq sum 10
build/seqir compile c examples/sum.seq > program.c
build/seqir compile python examples/sum.seq > program.py
python3 scripts/typus_check.py examples/sum.seq
```

CMake is also supported independently and through the Novostone build:

```sh
cmake -S . -B build-cmake
cmake --build build-cmake
ctest --test-dir build-cmake --output-on-failure
```

The CLI accepts `-` as the input file to read standard input. Diagnostics go
to standard error. `seqir library NAME [FILE]` passes its input to the named
native export and writes its output followed by a newline; some exports also
send data to the configured sink (standard error).
Inputs are limited to 8 MiB and cannot contain NUL bytes.

The C target emits functions named `seq_NAME` using ANSI C89, with unsigned
long parameters and results (portable modulo-2^32 arithmetic). The Python
target emits Python 3 functions with the same names. Both translate joins
to direct transfers (goto and a dispatch loop respectively). The host supplies
the entry point. The reference evaluator runs named functions with a fuel bound.

## Example

```text
sequent 1
func f u32
join entry x:u32
  cut acquire x -> token:lin:u32
  cut release token -> value:u32
  return value
end
```

Each cut connects its producer to the binding consumer. A join binds the
parameters of a named continuation. A jump or branch supplies the consumer
with values. An affine value may be discarded, but cannot be duplicated. A
linear value must be transferred or explicitly consumed exactly once on each
path. Resource qualifiers are independent of Firestone storage types.

## APIs

| API | Header / entry point |
| --- | --- |
| IR and embedding | `include/sequentir/ir.hpp`, `include/sequentir/embed.h` |
| Target | subclass `Target` for instruction selection and latency |
| Backend | subclass `Backend` for scheduling, selection, allocation, emission |
| Analysis | `analyze`, `Registry::analysis` |
| Rewrite | `rewrite`, `Registry::transformation`, `fold_constants` |
| Serialization | `parse`, `deserialize`, `serialize` |
| Memory | `layout`, bounded region-based `Memory` |
| Interop | `External`, evaluator foreign callback, target symbol mapping |
| Native Extension | versioned C ABI `seq_register`, `seq_invoke`, `seq_core`, sinks |
| Scripting | optional CCAMR and Xtl adapters and Lua/Tcl modules |

A C++ embedder links `build/libsequentir.a` and includes both `include` and
the Libstone root. Its concrete APIs use Firestone's actual
`firestone::type::Type`, validation and layout. The [Typus book](spec/SequentIR.typ)
specifies the cut signatures and compatibility judgments. The Typus SDK
checker independently derives them for the verified program. The native
verifier checks scopes, arity, and resource contexts and is always run before
execution or compilation. Typus checks are a separate optional proof pass
and are registered in the test suite when Python is available; they also
require the Typus SDK in the repository.

See [SDK.md](SDK.md) for C extension and custom backend examples.

## Boundaries

The executable v1 dialect supports u32 and bool, direct and external calls,
recursive and nonrecursive joins, branching, scalar resource introduction,
transfer and elimination. This is a linear usage checker over a first-order
core, not a fully general multiplicative/additive linear-logic theorem prover.
First-class continuations, closures, products/sums, polymorphism,
heap-valued IR, exception/control effects, call-by-need and machine-code
backends remain future work. Resource tokens are scalar abstractions; external
functions must uphold declared resource contracts. Memory regions in the
embedding API are not implicit runtime heap instructions. Source targets use
local slot allocation, with physical register allocation delegated to the
downstream compiler or interpreter.

## Capability matrix

These statuses describe the v1 scalar dialect, not general sequent calculus.
“Verified” means covered by the project's tests, not formally proven.

| Capability | Status | Scope |
| --- | --- | --- |
| Scalar cuts, joins, branching and linear/affine checks | Verified | First-order `u32` and `bool` core |
| Reference evaluator and C89/Python targets | Verified | Supported scalar constructs; selected differential tests |
| Scheduling and local slots | Partial | Local scheduling and slots; physical register allocation is delegated |
| Embedding and native libraries | Partial | Existing C API and scalar libraries; no general ownership or FFI runtime |
| Typus, CCAMR and Xtl integration | Partial | Optional adapters and checks; not a complete language integration |
| Text serialization | Verified | Version 1 text; parsing and serialization share an 8 MiB limit |
| Versioned binary serialization | Partial | C++ API wraps canonical v1 text in a bounded binary envelope |
| JSON serialization | Unsupported | No supported implementation |
| Higher-order terms, general linear logic and evaluation strategies | Unsupported | No closures, general connectives, polymorphism or call-by-need |
| MLVM or machine-code lowering | Unsupported | No supported backend |
| General memory operations and native foreign calls | Unsupported | Embedding regions and callbacks are not IR heap operations or a general FFI |
