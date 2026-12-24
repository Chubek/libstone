# SequentIR

A normalized, strict sequent-calculus IR for Novostone, with explicit cuts,
named continuations, affine and linear value contexts, and a source-target
compiler. The first dialect is a first-order scalar core. It trades a general
classical proof language for a representation with straightforward CFG
lowering. See [the scalar semantics](spec/Semantics.md) for precise
guarantees. The separate [higher-order calculus](spec/Calculus.md) provides
a typed C++ AST and a step-by-step interpreter.

## Build and use

From this directory, with a C++17 compiler, C11 compiler, libffi development
files and Python 3.10+:

```sh
make
make test
build/seqir --help
build/seqir verify examples/sum.seq
build/seqir analyze examples/sum.seq
build/seqir analyze --cfg examples/sum.seq
build/seqir format --to json examples/sum.seq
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
Text and JSON inputs are limited to 8 MiB and cannot contain NUL bytes.
The binary format allows an additional 12-byte header.

The C target emits functions named `seq_NAME` using ANSI C89, with unsigned
long parameters and results (portable modulo-2^32 arithmetic). The Python
target emits Python 3 functions with the same names. Both translate joins
to direct transfers (goto and a dispatch loop respectively). The host supplies
the entry point. The reference evaluator runs named functions with a fuel bound.
Build with `-DSEQUENTIR_BUILD_MLVM=ON` to enable `seqir compile mlvm FILE`
for the [unrestricted scalar subset](spec/backends.md#mlvm). It emits
binary CCIR for `mlvm verify` and `mlvm run`.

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
| Higher-order calculus | `include/sequentir/calculus.hpp` |
| Higher-order compilation | `include/sequentir/calculus_backend.hpp`, [ANSI C89 and Python 3](spec/CalculusBackends.md) |
| Polymorphism | `include/sequentir/polymorphism.hpp`, [System F frontend](spec/Polymorphism.md) |
| Target | subclass `Target` for instruction selection and latency |
| Backend | subclass `Backend` for scheduling, selection, allocation, emission |
| Analysis | `analyze`, `analyze_control_flow` in `include/sequentir/analysis.hpp`, `Registry::analysis` |
| Rewrite | `rewrite`, `Registry::transformation`, `fold_constants` |
| Serialization | `parse`, `deserialize`, `serialize`, [JSON and binary codecs](spec/serialization.md) |
| Memory | `layout`, bounded region-based `Memory` |
| Interop | `External`, evaluator callbacks, [native scalar and host aggregate calls](spec/NativeInterop.md) |
| Native Extension | `seq_register`, `seq_invoke`, `seq_core`, sinks, [extension descriptors and loading](spec/NativeInterop.md#extension-descriptor-version-1) |
| Standard library | [32 C namespaces and 44 exports](spec/StandardLibrary.md) |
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
The higher-order calculus supports closures, continuations, products, sums,
and several evaluation strategies through its C++ API. Its structured
call-by-value fragment supports tensor and its unit, additive sum and choice,
linear implication, and promotion and dereliction. A separate C++ compiler
API emits ANSI C89 and Python 3 for the unrestricted higher-order CBV
fragment with scalar results. The scalar file formats do not represent
higher-order programs. Resource
tokens are scalar abstractions; external
functions must uphold declared resource contracts. Memory regions in the
embedding API are not implicit runtime heap instructions. Source targets use
local slot allocation, with physical register allocation delegated to the
downstream compiler or interpreter.

## Capability matrix

“Verified” means covered by the project's tests, not formally proven. The
scope column distinguishes the scalar dialect from the higher-order API.

| Capability | Status | Scope |
| --- | --- | --- |
| Scalar cuts, joins, branching and linear/affine checks | Verified | First-order `u32` and `bool` core |
| Reference evaluator and C89/Python targets | Verified | Supported scalar constructs; selected differential tests |
| Scheduling and local slots | Partial | Configurable Firestone scheduling and local slots; physical register allocation is delegated |
| Embedding and native libraries | Partial | Versioned extension loading and lifecycle; 32 native standard-library namespaces |
| Typus, CCAMR and Xtl integration | Partial | Optional adapters and checks; not a complete language integration |
| Text serialization | Verified | Version 1 text; parsing and serialization share an 8 MiB limit |
| Versioned binary serialization | Partial | C++ API wraps canonical v1 text in a bounded binary envelope |
| JSON serialization | Verified | Bounded structural v1 format for the scalar program |
| Higher-order terms and evaluation strategies | Verified | C++ AST; classical CBV/CBN, structured call-by-need and qualified CBV |
| Higher-order compilation | Partial | C89/Python for unrestricted CBV with scalar results; no compound or linear types |
| Linear logic | Partial | Structured CBV linear fragment; no par, additive units, `?`, or classical linear control |
| Polymorphism and existentials | Verified | System F frontend; closed, first-order observations run on the calculus machine |
| Native recursive types | Unsupported | Polymorphic encodings are supported by the System F frontend |
| MLVM lowering | Verified | Optional CCIR backend for unrestricted scalars, branches, loops, and internal calls |
| Machine-code lowering | Unsupported | No supported backend |
| Memory and native foreign calls | Partial | Embedding regions, `u32` / `bool` C calls from scalar IR, and by-value nested structs via the host API |
