# Demiurge SDK v1

Run these commands from `cornerstone/Demiurge` after `make`. The build uses
the repository's Headstone CCAMR and Novostone MLVM, with no external Lua
interpreter. Plugins and specs are trusted code. Python plugins have full
process privileges. CCAMR's default host restrictions provide no sandbox.

## Write a specification in CCAMR

```lua
{!Demiurge:"ls"}
local ls = ldemiurge.profiles.create("Unix", "CLI")
ls:import("Lists")
ls:option("path", ".", "Directory")
ls:flag("all", "-a", "--all", "Include hidden names")
ls:let("names", "entries", "path", "all")
ls:let("sorted", "sort", "names")
ls:emit("sorted")
return ls
```

    bin/demiurge examples/ls.lua -o build/ls
    build/ls --path examples -a
    bin/demiurge --emit hir examples/ls.lua

Put the directive first. The name is a Demiurge identifier. The compiler
injects `ldemiurge` and also supports `require("ldemiurge")` in specs and
plugins. CCAMR executes the body. The returned graph passes through the same
NeoTMG parser, type checks, MuLL policy and LibSynth search as a .dem file.

Graph methods return the graph for chaining. Use `arg`, `flag`, `option`,
`field`, `const`, `import`, `let`, `synthesize` and `emit` with declaration
arguments in source order. The first five quote literal values and help
strings automatically. For other declarations use `g:declare("distinct","x")`
or `g:line("distinct x")`. Pass variable names as strings. Use
`d.quote("literal")` for string literals in operand positions.

## Add a synthesis method, library and backend

[affine.lua](../examples/affine.lua) provides all three. Test the same plugin
with either frontend.

    bin/demiurge --plugin examples/affine.lua examples/calibrate.lua -o build/cal
    build/cal -7
    bin/demiurge --plugin examples/affine.lua --emit listing examples/calibrate.dem

The example fits y = 2x + 3 to three observations and evaluates its magnitude.
The executable prints 11. The listing backend shows the selected operations.
Plugin files run in order. A spec may register extensions inline too.
Each callback invocation replays registration and spec construction in a
fresh process. Keep registration deterministic and store state in declarations.

| CCAMR registration | Python registration | Contract |
| --- | --- | --- |
| `d.libraries.register(name, declarations)` | `sdk.library(name, text)` | Virtual .dlib loaded with import. CCAMR also accepts a list of declaration strings. |
| `d.synthesis.register(name, fn)` | `sdk.method(name, fn)` | Expand a synth binding to checked declarations. |
| `d.backends.register(name, fn)` | `sdk.backend(name, fn)` | Receive scheduled LIR and return UTF-8 text for --emit NAME. |

A Python plugin exports `register(sdk)`. See [plugin.py](../examples/plugin.py).
The plugin registry rejects duplicate names in each category. A library may
import other libraries. An imported virtual library cannot shadow a disk
module, and a backend cannot shadow a built-in target.

### Operators

```lua
local d = require("ldemiurge")
d.libraries.register("Measures", {
    d.ccamr("positive", {"Int"}, "Bool", "a0 > 0"),
    d.operator("double", {"Int"}, "Int", "a0 * 2")
})
```

The final argument is expression source using zero-based operand names.
`ccamr` evaluates in a fresh CCAMR state on each invocation, with Int
(signed 64-bit), Bool and UTF-8 Text operands and results. NUL is unsupported
in returned text. `operator` uses the Python host expression convention of
the standard library and supports all six types. Use unique operator names
when importing multiple libraries.

### Search callback

`synth output method arg1 arg2 ...` calls the registered method before graph
wiring. The callback receives the following record.

| Field | Value |
| --- | --- |
| name, at | Requested binding and source location |
| args | Source tokens in order, including quotes on literal strings |
| nodes | Earlier typed graph nodes, in zero-based slot order |
| operators | Linked operator signatures and host expressions keyed by name |
| capabilities | Sorted active capability names |
| budget | Candidate bound for the method to respect |

Lua arrays use one-based indexing. Slot identifiers remain zero-based.
Return .dem text or a CCAMR `d.fragment()` binding the requested output.
Allowed declarations are let, learn, derive, const, map, filter, fold,
ensure and distinct. This permits a custom search to delegate subproblems
to built-in methods. Search callbacks enforce their own budget. Recursive
synth declarations are rejected. The compiler parses and checks the result.

### Backend callback

The backend receives the same record as `--emit lir`. Read `inputs` and
`code` in order. Each node has a slot, kind, type and operand slots in args.
Liveness pruning can leave gaps. Constants carry value, and ordinary calls
carry op and expr. Plans carry chain. The outputs, checks and buttons
reference slots. Instruction languages use isa. Custom backends own target
semantics and return plain text, written atomically with -o.

## Embed the compiler

```python
# PYTHONPATH=SDK
import demiurge
listing = demiurge.compile_file("examples/calibrate.lua",
    plugins=["examples/affine.lua"], target="listing")
print(listing)
```

`compile_source(text, target="mlvm", plugins=(), includes=(), budget=100000)`
and `compile_file(path, ...)` return text and raise ValueError on compiler
failure. The file wrapper adds the source directory to the include path.

## MLVM dialect and C ABI

The default artifact is an executable Python host containing a verified
MLVM ccamr.semantic module. The module controls slot evaluation, operand
routing, contracts, emitted values and UI updates. For IR machines it drives
the opcode loop. The host implements operators, argparse, widgets and I/O.

* `--emit schedule` shows the generated CCAMR program.
* `--emit semantic` gives MLVM's hex ccamr-ir record. This module needs the
  dialect's dispatch function and the corresponding operator host.
* `--emit mlvm` packages both in a launcher. It embeds the build-time runtime
  path. Set LDEMIURGE to the absolute path of libdemiurge.so after relocation.
* `--emit python` emits direct Python. Programs using CCAMR runtime
  operators still require the shared library.

[ldemiurge.h](ldemiurge.h) exposes script execution, MLVM compilation,
module execution and lifetime management. Link with
`-ISDK -Lbuild -ldemiurge`. Script and compile return owned C strings.
Free each with demiurge_free. A null result or negative execution status
signals failure. Read demiurge_error on the calling thread. Native scripts
receive bare CCAMR. The SDK driver supplies the Lua module and spec wrapper.

Graph dispatch receives a destination slot followed by operand handles.
Return the result handle. Negative operation IDs -1, -2 and -3 request
a contract check (message index and handle), output or button update.
Return zero for those calls. IR machines use -1 to fetch the next one-based
opcode or zero at EOF. Positive IDs invoke that opcode. A negative callback
result aborts either execution mode. Handles and argument storage are local
to one evaluation.
