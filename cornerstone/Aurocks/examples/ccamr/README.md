# Author an Aurocks grammar in CCAMR Lua

[`commands.lua`](commands.lua) builds two Aurocks production alternatives from
a Lua array. It uses `laurocks.gprintf` to synthesize their C semantic actions
and emits an ordinary `commands.g` plus a C99 diagnostic companion, `foobar.i`.

Build and run from the repository root:

```sh
cmake -S cornerstone/Aurocks -B build/aurocks
cmake --build build/aurocks --target aurocks laurocks-ccamr

mkdir -p build/aurocks/ccamr
build/aurocks/laurocks-ccamr \
    cornerstone/Aurocks/lua/laurocks.lua \
    cornerstone/Aurocks/examples/ccamr/commands.lua build/aurocks/ccamr

build/aurocks/aurocks build/aurocks/ccamr/commands.g -o build/aurocks/ccamr/commands.c
cc -std=c99 -I build/aurocks/ccamr cornerstone/Aurocks/examples/ccamr/main.c \
    build/aurocks/ccamr/commands.c -o build/aurocks/ccamr/commands

build/aurocks/ccamr/commands 'restart;'   # stdout: restart
build/aurocks/ccamr/commands 'quit,'      # stderr: use ';' instead of ','
```

The authoring host uses CCAMR's header-only interpreter. Run it on trusted
local Lua profiles; generated C fragments are ordinary native code. Aurocks
still consumes `.g` files, and its generation-time `--lua` hook remains a
separate API for inspecting or rewriting an existing grammar.

## Profile and writer API

A profile is a Lua chunk. It receives the `laurocks` module as its first
argument (`local laurocks = ...`) and returns a table of named artifact strings.
CCAMR's `meta.directives` reads the non-executable sink annotations. In
`{!sink#grammar:"commands.g"}`, `grammar` selects the field of the returned
table and `"commands.g"` names its output file. `{!sink:"foobar.i"}` selects
the default field, `code`. Each field needs a unique sink and each sink must
name a distinct basename in the host-supplied output directory.

| API | Result |
| --- | --- |
| `laurocks.gprintf(format, ...)` | A string formatted by CCAMR Lua's `string.format`. Use `%%` for a literal `%`. |
| `laurocks.c_string(bytes)` | A quoted C99 string literal for non-NUL bytes. |
| `laurocks.literal(bytes)` | An escaped Aurocks literal terminal. |
| `laurocks.regex(ere)` | An Aurocks regex terminal; use the usual `.g` escaping in the ERE body, including `\/` for a slash outside a bracket class. |
| `laurocks.grammar(spec)` | A grammar with `start`, optional `skip` ERE, optional `prologue` and `epilogue` C, optional `directives` as raw `%...` lines, and a `rules` array. |
| `laurocks.diagnostics(spec)` | A C99 companion. Supply `name`, optional `entrypoint` (default `yyparse`), ordered `cases`, and optional `fallback`. |
| `laurocks.plan(source[, chunk_name])` | Executes a CCAMR profile and returns `{path, content}` records in directive order. It does not write files. |

Each grammar rule is `{lhs, rhs, action?, directives?}`. The `rhs` array
contains bare nonterminal names and terminals returned by `literal` or
`regex`. Use an empty array for `%empty`, and repeat `lhs` to add an alternative.
The optional `action` is ordinary C without the outer braces; `directives` is
an array of raw `%...` alternative annotations. Write custom grammar text by
calling `gprintf` directly and returning the resulting string as an artifact.
The Aurocks compiler remains responsible for validating the complete `.g`.

After each parse, call the generated `const char *name(void)` while the input
is alive. It reads `<entrypoint>_error()` and returns `NULL` on success,
including success with a `NULL` semantic value. On failure it returns the first
matching message from `{eof = true, message = ...}` or
`{prefix = "...", message = ...}`, or the fallback message. The caller decides
whether and how to report it. Use `%fault` if you need parser-level PEG rules,
recovery, or retries. The companion needs neither the fault runtime nor Lua.

To re-run the end-to-end checks against an already built host and Aurocks:

```sh
python3 cornerstone/Aurocks/examples/ccamr/test.py \
    build/aurocks/laurocks-ccamr build/aurocks/aurocks cc
```
