# Quoinstone Postscript

This scaffold embeds headstone/CCAMR and executes stack operators written in
CCAMR Lua. Build from the repository root with CMake 3.20+ and a C++17 compiler.

```sh
cmake -S quoinstone/Postscript -B build/ps
cmake --build build/ps
build/ps/quoin-ps < quoinstone/Postscript/examples/stack.ps
```

The example should print `false 42`. The driver reads stdin and prints the
operand stack bottom first. Exit 1 indicates a PostScript error with byte offset.
Exit 2 indicates a host or CCAMR exception. To embed the library from the repo root,
use `add_subdirectory(quoinstone/Postscript)` and link `Quoinstone::Postscript`.

```cpp
#include <postscript/interpreter.hpp>
auto result = quoinstone::postscript::evaluate("42 dup", 128);
```

Each call starts a fresh VM. Result carries stack text, an error name (empty
on success), and a zero-based byte offset. Guest source is a data string.
The scanner accepts whitespace-separated tokens and percent line comments.
Numbers currently follow CCAMR tonumber rules. The reader recognizes true,
false, null and mark. Unknown words fail with undefined.

| Level 1 command | Operand stack before | After | Errors in precedence order |
|---|---|---|---|
| dup | a | a a | stackunderflow, stackoverflow |
| exch | a b | b a | stackunderflow |
| pop | a | empty | stackunderflow |

All three accept any object, preserve composite identity and leave the stack
unchanged on error. They require no access to the contents of operands and
do not modify the execution, dictionary or graphics stacks.

CMake embeds trusted Commands/*.lua and Runtime/vm.lua. The host checks CCAMR
directive attachment before registration. The VM checks the returned name,
callable and uniqueness. The fallback stack contract is documented in AGENTS.md.
Procedures, dictionaries, strings, arrays, graphics, fonts, devices and file
services remain future work. This is a stack driver without a page renderer.
