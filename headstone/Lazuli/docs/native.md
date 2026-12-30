# Lazuli's MLVM native compiler

The native compiler is an **optional header-only frontend/bridge**; the MLVM
backend itself is separately linked from the repository. Neither the VM nor the
standalone amalgamated header needs MLVM. On the supported target, this bridge
produces **actual x86-64 machine code**, not an evaluation result wrapped in C,
an interpreter, or a call to a host compiler.

## Build and use

From `headstone/Lazuli`, build the repository MLVM ILKERN and BEKERN libraries
with `make mlvm`, then run `make native`. Alternatively supply the two existing
static archives explicitly:

```sh
make native MLVM_LIBS='/absolute/path/libmlvm_ilkern.a /absolute/path/libmlvm_bekern.a'
```

The native compiler requires MLVM's headers on the include path (repository
`novostone` or installation include directory), a C++20 consumer, and the
`LAZULI_WITH_MLVM` preprocessor option. ISL, Sandstone and LLVM are not needed
for this native path. `--emit-mlvm PATH` works in the ordinary build; it lowers
and verifies a typed scalar IR, whereas actual code generation requires the
MLVM-enabled build.

```sh
build/lazuli-native --native -e 'a = 3; b = 14; a * b'
build/lazuli-native --emit-mlvm answer.mlvm.json -e '(6*7)'
build/lazuli-native --emit-native answer.o -e '(6*7)'
```

`.o` selects ELF64 little-endian `ET_REL`; other suffixes select a flat `.text`
image. The object contains no unbound relocations and exports
`int64_t lazuli_entry(void)` under AMD64 System V. For instance:

```c
#include <stdint.h>
#include <stdio.h>
extern int64_t lazuli_entry(void);
int main(void) { printf("%lld\n", (long long)lazuli_entry()); }
```

```sh
cc main.c answer.o -o answer
./answer
```

The return cell contains a signed integer, Boolean 0/1, or zero for `nil`.
Treat the `Artifact.result_kind` metadata as part of the ABI; a C caller of an
object must already know its scalar result kind. There is intentionally no
native artifact loader that executes arbitrary binary files.

## Public header API

```cpp
#include <lazuli/frontend.hpp>
#include <lazuli/native.hpp>

auto ast = lazuli::parse("a = 3; b = 14; a * b");
auto ir = lazuli::native::lower(ast);
auto proof = lazuli::native::verify(ir);
auto text = lazuli::native::emit_ir(ir); // ILKERN single-block module JSON

#ifdef LAZULI_WITH_MLVM
auto code = lazuli::native::compile(ir); // immutable Artifact
// Execute only code produced by the compiler in this process.
auto result = lazuli::native::execute(code);
lazuli::native::write_object(code, "answer.o");
#endif
```

The API can also take a `Node` directly. `Limits` bounds AST depth, traversal,
IR instruction count, total loop iterations and generated instructions.
`CompileError.span` carries source byte offsets. The native API is separate
from the mutable interpreter: it compiles a fresh closed source program, not
an expression in a live Ruby environment with overridden class methods.

## Pipeline and verification

1. The real Lazuli frontend parses Ruby syntax. The scalar native lowerer
   accepts only the closed profile below. It constructs a typed SSA block,
   including operation records and a typed return terminator. Local assignment
   creates new SSA bindings. Source-order computations remain represented
   as operations; the lowerer uses exact integer proof values to admit or
   reject operations and to choose provably selected control paths.
2. A separate Lazuli verifier checks definition-before-use, operand arity,
   result types, canonical Boolean/nil encodings and every intermediate's
   exact signed-64-bit arithmetic. It recomputes these facts even when handed
   an externally constructed `IR`. No arithmetic overflow is silently wrapped.
3. The actual `mlvm_ilkern_run("ilkern.verify.ir_verifier", ..., options)`
   with `operation = verify_module` independently verifies the SSA/CFG graph.
   MLVM's general graph verifier does not prove Ruby integer semantics; that
   obligation remains with the scalar checker in step 2. IR JSON uses known
   MLVM module records and Lazuli-specific `ruby.*` operation names for floor
   division, modulo, comparison and Ruby truthiness.
4. Lazuli selects integer instructions and assigns registers by liveness.
   Caller- and callee-saved registers follow System V AMD64. Only used
   callee-saved registers are pushed/popped. If the register pool is exhausted,
   a bounded depth-first stack evaluation recomputes pure SSA operands; it
   never emits unbounded memory accesses.
5. The real `mlvm_bekern_run("bekern.arch.amd64_encoding", ..., options)`
   with `operation = encode_x86` encodes every selected machine instruction.
   Lazuli checks the returned instruction sizes/byte values, resolves only
   compiler-internal PC32 branch fixups, and rejects unsupported relocation
   forms. It adds an ELF64 header, local section symbol, global function symbol
   and nonexecutable GNU-stack marker for `.o` output. This container writer
   does not transcode instructions; all instruction bytes came from BEKERN.
6. `execute` is explicit and available only for POSIX x86-64. The code image
   is mapped writable but not executable, copied, then switched to read/execute
   (never writable+executable). A compiler-created immutable artifact is the
   only accepted input; the return value is checked against the exact proof.
   Object files may be linked independently, without Lazuli or MLVM runtime
   libraries, since this profile emits a closed leaf function.

The current compiler is deliberately bounded, fresh-state and conservative.
It is not a machine-code sandbox or a complete Ruby-to-native compiler.

## Accepted scalar profile

* Signed 64-bit `Integer` literals (including base prefixes and separators),
  `true`, `false`, `nil`, initialized local variables and local assignments.
* `+ - * / % ** << >> & | ^`, unary `+ - ~`, all usual signed comparisons,
  equality/inequality and `<=>`; `!`, `not`, `&&`, `and`, `||`, `or` preserve
  Ruby truthiness (notably, zero is truthy). Nonnegative integer powers and
  shifts must stay in the checked range. For shifts of negative counts, the
  direction is reversed, as in Ruby.
* `if`/`unless`/ternary and simple scalar `case`; short-circuit conditions and
  branches are resolved using proven values. `while`/`until` loops are bounded
  statically unrolled, including supported `break` and `next`. No general CFG
  loop or unknown runtime branch is claimed. `begin` without rescue/ensure is
  supported as a group. Top-level return may end the scalar program.
* Top-level user method definitions with simple required positional parameters
  can be called implicitly from closed source; each call is inlined into the
  checked SSA with a fresh local scope. Recursion is admitted only within the
  AST/IR resource bounds. No general dynamic dispatch or native call ABI for
  these methods is claimed. Scalar primitive overrides, defaults and block
  parameters are rejected.
* Pure closed calls such as integer `abs`, `zero?`, `positive?`, `negative?`,
  `odd?`, `even?`, `pred`, `succ`, `to_i`, `to_int`, `div`, `modulo`,
  `remainder`, and scalar `itself` and `nil?`.

Division and modulo obey Ruby's floor convention, not C's truncation toward
zero. Machine `idiv` computes the actual quotient/remainder, with a sign/floor
adjustment justified by the exact closed operands. Division by zero and the
signed overflow `INT64_MIN / -1` are rejected before emission; the modulo
`INT64_MIN % -1` is correctly zero without invoking faulting `idiv`.

Not yet admitted: heap objects, Strings, Float/SSE code, arrays, hashes,
closures, class/module definitions, arbitrary method definitions, dynamically dispatched calls,
Ruby arbitrary-precision promotion, rescued exceptions, uninitialized
locals, runtime inputs or external symbols. Unsupported reachable constructs
fail with a diagnostic. In particular, exact arithmetic or loop bounds that
cannot be proved inside this finite profile are refused and may instead be
run through the ordinary Lazuli VM. There is no implicit fallback from the
native API or `--native` CLI. Branches proved unreachable do not execute.

## Verification tests

`make check-native` runs the actual frontend and MLVM-enabled native tests.
`tests/native.cpp` compares scalar proofs against the reference VM and the
executed BEKERN machine code on POSIX x86-64, with signed boundaries, floor
arithmetic, comparisons, liveness register pressure, loops, malformed SSA and
unsupported-profile cases. `tests/native_object.sh` links one generated ELF64
object through an independent C compiler/linker and checks its actual return
value. Neither path uses a fake native backend.
