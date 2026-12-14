# Extended YANTLR providers and tool driver

Patch base: Libstone master `058a346ec12af562446f1bf8ef66c9a1928ac240`.
The original scalar compiler and Y1 syntax are unchanged. The control-flow
machine is a separate, version-1, bounded u32 execution model; it does not claim
to implement general typed SSA, a full Lua compiler, or YBASIC.

## Build and verify

From `millstone/`:

```sh
cc -std=c11 -Ikernels library/yantlr/ly1.c library/yantlr/mune-runtime.c \
   -lm -pthread -ldl -o /tmp/ly1
/tmp/ly1 --help
/tmp/ly1 inspect library/yantlr/flow.y1
/tmp/ly1 services
/tmp/ly1 check - library/yantlr/flow.y1
/tmp/ly1 list - library/yantlr/flow.y1
/tmp/ly1 extract - library/yantlr/flow.y1 flow.json
/tmp/ly1 build - library/yantlr/flow.y1 /tmp/flow-generated
cc -std=c11 -Ilibrary/yantlr -c /tmp/flow-generated/factorial.c -o /tmp/factorial.o
sh tests/yantlr-flow-native.sh
sh tests/yantlr-extended-smoke.sh /tmp/ly1 "$PWD"
python3 tests/yantlr-tools-test.py
```

The legacy command `ly1 services.lua module.y1 [artifact]` remains supported.
Use `-` for an empty user registry. `inspect` parses without evaluating;
`check`, `list`, `extract` and `build` evaluate all declarations and can execute
trusted providers. `build` publishes artifacts into a new POSIX directory only;
it uses exclusive file creation and directory-relative no-follow traversal.
Failure after publication begins triggers best-effort cleanup. This is not a
crash-atomic transaction and must not be used in a directory controlled by an
adversary. There is no implicit compilation or tool execution.

## New `Services[Flow]` providers

Every provider accepts a record with `code`, `registers`, optional `memory`,
optional `arguments`, and optional `name`. All counts are bounded by 4096.
Instruction rows consist of an opcode followed by operands. The instruction
index, register index, memory index and argument index are zero-based.
Registers and memory contain unsigned 32-bit words and start at zero. Arguments
are read by `arg`; the argument vector is exact length. All operations wrap at
32 bits. Shift counts are masked to 0..31. Conditional branches test nonzero.
There is a separate 256-entry return stack; calls share registers and memory.

| Row | Meaning |
| --- | --- |
| `["const", dst, immediate]` | Set a constant |
| `["arg", dst, index]` | Read input argument |
| `["mov", dst, src]` | Copy register |
| `["add", dst, lhs, rhs]` | Add; also `sub`, `mul`, `div`, `mod` |
| `["and", dst, lhs, rhs]` | Bitwise AND; also `or`, `xor`, `shl`, `shr` |
| `["eq", dst, lhs, rhs]` | Equality; `lt` is unsigned comparison |
| `["load", dst, index_register]` | Read bounded word memory |
| `["store", index_register, value_register]` | Write bounded word memory |
| `["jmp", target]` | Jump |
| `["br", condition, true_target, false_target]` | Conditional branch |
| `["call", target]` | Call instruction address, saving continuation |
| `["ret"]` | Return from subroutine |
| `["return", value_register]` | Exit program; requires empty return stack |

`Validate` rejects malformed instructions, out-of-range operands and possible
fallthrough off the end of the image. `Analyze` returns conservative reachability
(instructions, reachable count, unreachable row indices). It is not a proof of
termination, dominance, definite assignment or stack safety. `Run` additionally
accepts `input` and optional `fuel` (1..1,000,000) and returns `status`, `value`,
`steps`, `pc`. A dynamic trap is a result, not a failed Y1 run. Malformed specs and
allocation failures do fail the Y1 run. `C11` produces specialized C switch cases
and checked operations, with the public ABI:

```c
#include "y1-flow.h"
y1f_result y1_factorial_flow(const uint32_t *args, size_t argc, size_t fuel);
```

The generated source depends on `y1-flow.h` for the common result ABI and limits;
it does not call the bytecode interpreter. The engine is independently usable
from C11. The result value is meaningful only on `Y1F_OK`.

## Lua service-to-provider calls

The existing `ly1.define` API is unchanged. While a registered service executes,
three additional functions are dynamically installed on its `ly1` table:

```lua
ly1.define("Services[Demo]::Run", 1, function(source)
  local parsed = ly1.parse("start <- [0-9]+;", source)
  if not parsed.matched then error("invalid input") end
  local image = ly1.call("Services[Compiler]::Compile", {
    name = "demo", expr = {"add", tonumber(source), 2}
  })
  ly1.call("Services[IO]::Emit", "demo.c", image.c11)
  return ly1.describe()
end)
```

* `call(name, ...)` invokes an exact-arity **base C provider** or a base constant
  (arity zero) in the current Y1 run. This preserves core fuel, sticky errors,
  values and artifact staging. It cannot directly call another registered Lua
  service; compose Lua helpers normally instead. Base callbacks must not
  re-enter the bridge. Native providers are trusted.
* `parse(grammar, input [, "peg"|"ebnf"])` compiles and runs a grammar in one
  operation, hiding the opaque grammar handle from the Lua data boundary.
* `describe()` returns an array of `{name, arity, base}` entries from the active
  registry. It is suitable for service introspection, not a capability grant.

These helpers are callback-scoped, not usable during top-level service-file
loading. They do not make arbitrary C headers callable, and do not transport
opaque or function values. Captured helpers cannot access a destroyed snapshot.
The existing conversion budget and depth limits apply across nested calls.

## Optional Libstone tool adapters

`ly1-tools.py` is an explicit host-side preparation tool. It invokes existing
Libstone CLI binaries (or the executable LLSynth Perl script) with argv vectors,
never a shell. There is no automatic tool discovery. The manifest is trusted;
inputs, executables, generated specs and scripts can themselves perform side
effects. A timeout and result-size cap are not a security sandbox.

Example manifest, relative paths resolved against the manifest directory:

```json
[
  {"kind":"archml","key":"rv64","tool":"/path/to/archml",
   "input":"/path/to/libstone/sandstone/archml/stdspec/riscv64.am"},
  {"kind":"llsynth","key":"tiny","tool":"/path/to/llsynth.pl",
   "input":"tiny.llsynth","target":"c99","mode":"interpret"}
]
```

```sh
python3 library/yantlr/ly1-tools.py tools.json generated-services.lua
/tmp/ly1 services generated-services.lua
/tmp/ly1 check generated-services.lua use-tools.y1
```

`use-tools.y1` can retrieve the prepared results:

```text
intermediary "ToolIntegration";
set Arch Libstone[ArchML]::Load!"rv64";
set Frontend Libstone[LLSynth]::Synthesize!"tiny";
set JSON Services[IO]::Emit "architecture.json" (Services[JSON]::Stringify!Arch);
set C Services[IO]::Emit "tiny.c" Frontend;
```

| Manifest `kind` | Registered Y1 service | Result |
| --- | --- | --- |
| `archml` | `Libstone[ArchML]::Load` | ArchML JSON output |
| `llsynth` | `Libstone[LLSynth]::Synthesize` | Generated C99 or Python source |
| `assembler` | `Libstone[Assembler]::Assemble` | JSON (`obj`) or hex bytes |
| `dynamo` | `Libstone[Dynamo]::Execute` | Actual Dynamo execution report |
| `dynamo-semantic` | `Libstone[Dynamo]::Semantic` | Semantic-model report |
| `sandstone-compiler` | `Libstone[Sandstone]::CompileSpec` | Validated SymAS bank as hex bytes |

Assembler tasks require `target` or `profile` (ArchML path) and accept `syntax`,
`format` (`bin`, `elf`, `coff`, `macho`, `obj`). Dynamo tasks accept `strict:true`.
The optional tool launcher preserves large JSON integers as decimal strings,
rejects result scripts larger than 512 KiB, and never overwrites an existing
service file. Machine-code bytes are represented as hex because the existing
Y1 string values require UTF-8. These are staged result providers, not live
in-process adapters or general architecture-driven code generation. The host
must build and supply the actual executables and their dependencies.

## Remaining work / scope boundaries

This patch implements the bounded flow VM and C emitter, provider invocation,
inspection, safe output publication, and staged CLI integrations. It does not
complete the entire universal-language-synthesizer roadmap: generalized typed
SSA/CFG, richer semantic analysis, automatic AST actions and recovery,
architecture-driven native selection, in-process kernel/ArchML/Dynamo bridges,
heap objects/GC, multi-function ABI, and complete Lua/YBASIC conformance remain.
The existing descriptive specimens retain their honest `specificationOnly`
status. No fake backend or unconditional success provider is added.
