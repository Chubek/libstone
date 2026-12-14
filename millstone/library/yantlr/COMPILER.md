# YANTLR compiler providers and ly1

Run from the millstone directory with a C11 compiler. The first example needs
only the standard registry. The second uses a Mune service to lower PEG captures.

```sh
cc -std=c11 -Ikernels library/yantlr/example.c -lm -o /tmp/y1
/tmp/y1 library/yantlr/expressions.y1

cc -std=c11 -Ikernels library/yantlr/ly1.c library/yantlr/mune-runtime.c -lm -pthread -ldl -o /tmp/ly1
/tmp/ly1 library/yantlr/services.lua library/yantlr/compiler.y1
/tmp/ly1 library/yantlr/services.lua library/yantlr/compiler.y1 sum.c > /tmp/sum.c
cc -std=c11 -c /tmp/sum.c -o /tmp/sum.o
```

CMake builds mulib_ly1 with MULIB_BUILD_TOOLS enabled. The optional third
argument selects a single artifact by exact path and prints only its bytes.
The sample without a selector prints all artifact names, sizes and bodies.

## Defining a service

Normal mulib_mune_state_create states install ly1 globally and in package.loaded.
A bare state has no standard libraries. A service file is trusted Lua code
executed with the capabilities of its Mune state.

```lua
local scale = 2
ly1.define("Services[Example]::Weighted", 2, function(a, b)
  return {value = a * scale + b, inputs = {a, b}}
end)
```

The host loads this file before linking the following module.

```text
intermediary "Example";
set Answer Services[Example]::Weighted 20 2;
set Output Services[IO]::Emit "answer.json" (Services[JSON]::Stringify!Answer);
```

Functions receive all arguments when saturated. Arity is 1 through 256.
Return exactly one data value. Booleans, finite numbers, UTF-8 strings, arrays
and records cross by value. Integer results outside the safe binary64 range
are rejected. Lua nil and ly1.null return YANTLR null. Use ly1.null in tables.
Dense one-based arrays become arrays. Use setmetatable({},ly1.array) for an
empty array. Other tables require string keys without embedded NUL. Empty
unmarked tables become records. Mixed and sparse tables, functions, opaque
objects, cycles and depth above 64 fail conversion. The bridge budgets 100000
values across arguments and result. Lua errors fail the run. Staged outputs
follow YANTLR transaction rules. Lua state mutations persist.

In C, include mulib-yantlr-mune.h and define MULIB_IMPL_YANTLR_MUNE once.
See ly1.c and mune-runtime.c for splitting the implementation switches between
translation units. Keep the Mune state and the base providers alive.

```c
size_t n = 0;
const mulib_yantlr_binding_t *base = mulib_yantlr_stdlib_bindings(library, &n);
mulib_ly1_t *snapshot = mulib_ly1_create(state, base, n);
if (!snapshot) return 1;
const mulib_yantlr_binding_t *bindings = mulib_ly1_bindings(snapshot, &n);
mulib_yantlr_run_t *run = mulib_yantlr_evaluate(module, bindings, n, NULL, &error);
/* Inspect the run and its staged artifacts before releasing it. */
mulib_yantlr_run_destroy(run);
mulib_ly1_destroy(snapshot);
```

Snapshots root registered functions and names. Duplicate names are rejected.
To replace a standard service, filter that name out of the base array first.
Create a fresh snapshot after adding services. Serialize calls using one state.

## Generators

Each provider accepts one record. The optional name is a C identifier suffix
of at most 64 ASCII characters and defaults to module. Generated names use
the y1_ prefix. Emit returned strings with Services[IO]::Emit.

| Service | Input and output |
|---|---|
| Services[Lexer]::Generate or Services[Lex]::Define | grammar string and optional syntax (peg or ebnf). Generates a prefix matcher named y1_NAME_next that rejects zero progress. |
| Services[Parser]::Generate or Services[Parse]::Define | Same grammar format. Generates a whole-input matcher named y1_NAME_parse. |
| Services[AST]::Schema or Services[Semantic]::Types | nodes array of [constructor, result type, operand types]. Generates a C header with tags, spanned nodes, type lookup and a bottom-up validator. |
| Services[Semantic]::Resolve or Services[IR]::Lowering | expr and optional params. Resolves lexical names, validates u32 expressions and produces program rows with a result index. |
| Services[Compiler]::Compile or Services[Build]::Pipeline | expr or program. Returns the complete compilation record. |
| Services[Analysis]::Bundle or Services[Register]::Allocate | Compilation record including register count, spill slots, schedule, removed instruction count and folded operation count. |
| Services[Rewrite]::Pipeline | Optimized, scheduled register instructions. |
| Services[Instruction]::Schedule | Dependency schedule of original row numbers, prioritizing the longest remaining path. |
| Services[VM]::Generate | C11 register bytecode table and its interpreter. |
| Services[Native]::C11 or Services[Native]::AMD64 | C11 or System V AMD64 ELF assembly implementing the same symbol. Link one implementation. |
| Services[FFI]::C | C and C++ declarations for the scalar function, VM and checked wrapper. |
| Services[Runtime]::Generate | C wrapper checking the input count and result pointer. |
| Services[Native]::Toolchain | Stages NAME.c and returns an argv array for compiling an object. No child process is started. |

Services[FFI]::C also accepts a functions list of [symbol, result, [argument types]]
as shown in expressions.y1. The generated C11 header declares each imported
function and supplies y1_NAME_call_SYMBOL(out, argv, argc). The wrapper checks
pointer presence and count. Supply correctly aligned addresses of matching
i32, u32 or f64 objects and link the implementing library. The y1_ prefix is reserved.

The generated lexer and parser use mulib-peg.h and require the host's PEG
implementation. They accept (const char *, size_t, mulib_parsec_result_t *).
Free results with mulib_parsec_result_free. Grammar compilation is per call.
The AST checker requires children to precede parents and verifies arity,
span order and nominal operand types. It reports the first offending index.
See compiler.y1 for examples of all three inputs. Its Lua lowering reads
the captures of Parse::Run directly.

## Expression and machine model

```text
set Image Services[Compiler]::Compile!{
  "name":"scale", "params":["x"],
  "expr":["let","factor",["add",2,3],["mul","x","factor"]]
};
```

An expression is a u32 literal, variable name, lexical let, or binary operation.
Supported operations are add, sub, mul, and, or, xor, eq and lt. Arithmetic
wraps to 32 bits and comparisons produce unsigned zero or one. Values are
pure. The program form uses zero-based SSA references to earlier rows.

```text
set Image Services[Compiler]::Compile!{
  "name":"scale", "program":[["arg",0],["const",5],["mul",0,1]]
};
```

The result defaults to the last row. Set result to select an earlier row.
There are at most 4096 rows and 4096 argument slots. Constant folding and
dead instruction removal precede scheduling. Registers are recycled on last
use. AMD64 uses six caller-saved slots and spills the rest to the stack.
The ir field uses [opcode,destination,immediate] or [opcode,destination,lhs,rhs].
The last instruction writes the result. arguments, registers, spills, folded,
removed and schedule describe the compiled program. c11, header, vm, amd64
and runtime contain source text. Call y1_NAME with an array of uint32_t,
or use y1_NAME_run with the array, count and a result pointer.

## Descriptive profiles

The Lua.y1 and YBASIC.y1 files explicitly mark their English-language records
with specificationOnly. The corresponding constructors return a record with
status "specification-only", the provider name, an index of section names,
counts and numeric YANTLR kinds, and the original spec. This mode produces
no executable artifact. Profile, Dependencies, Language Define, Module Define,
Ownership, Cases and Test Suite currently support only descriptive records.
The executable compiler covers the scalar model above. Full Lua and BASIC
semantics, general C header import, heap ownership, branch lowering, linking
and automatic test execution are outside this model.
