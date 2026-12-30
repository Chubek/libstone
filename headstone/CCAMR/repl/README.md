# `iccamr`: the interactive CCAMR console

From `headstone/CCAMR`, in a Libstone source checkout on POSIX:

```sh
cmake -S . -B build-interactive -DCCAMR_BUILD_ICCAMR=ON
cmake --build build-interactive --target iccamr
build-interactive/repl/iccamr
ctest --test-dir build-interactive -R iccamr_repl --output-on-failure
```

`iccamr.am8` declares the shell and its Lua prompts; Amalgam8 emits the C++
entry point in the build tree. `LIBSTONE_AMALGAM8_EXECUTABLE` can name a
prebuilt host Amalgam8 with REPLGen support. Otherwise CMake builds the
generator from the checkout. The development executable uses C++20, TTyPack
and ZethaDB privately; the installed CCAMR headers still require only C++17.
The existing linewise `ccamr_repl` is independently enabled by
`CCAMR_BUILD_REPL`.

## Evaluating Lua

Each tab and pane starts its own CCAMR reference VM. Globals and closures
persist across submissions; top-level `local` variables are scoped to a
submission. Enter a Lua chunk or a bare expression such as `21 * 2`.
A valid Lua statement takes precedence over expression shorthand, so use
`return f()` to display a call's results. Results appear in order (including
`nil`), and `@inspect` shows their types and a bounded raw preview of the first
result if it is a table.

The terminal editor supports parser-aware continuation, syntax highlighting,
matching delimiters, undo/redo, and structural selection (`Ctrl+B` to grow,
`Ctrl+Shift+B` to shrink). Tab offers ranked Lua keyword, raw global and
dotted table member completion. Completion and inspection do not invoke
metamethods.

`F1` opens settings, `F2` adds a pane, `F3` changes panes, `F4` cycles tabs,
`F5` adds a tab, and `F6` closes a pane or tab. Tabs can also be clicked.
`Ctrl+C` cancels a running terminal job at VM safepoints. The console uses
CCAMR's restricted default host capabilities and per-command instruction
budgets; it is not a sandbox.

Use `--plain` to bypass the full-screen editor (also selected when piping),
`--eval SOURCE` for one submission, or `--check SOURCE` for a syntax check
without evaluation. The terminal persists settings and successful submissions
in the REPLGen `iccamr` state database. Use `--no-history` to disable persistent
history, or `--history-db PATH` to select the database explicitly. Plain mode
does not record submitted lines in history.

## Directives

Run `@help` for framework commands (including `@tab`, `@split`, `@history`,
`@forget`, `@find`, and `@quit`) and `@ccamr` for language commands:

| Directive | Action |
| --- | --- |
| `@globals [PREFIX]` | List a bounded selection of current globals and their types. |
| `@load PATH` | Run a regular Lua text file (up to 64 KiB) in the current pane, synchronously. The argument is the literal path, including any spaces. |
| `@reset` | Replace the current pane's VM with a fresh one. |
| `@tokens SOURCE` | Show lexer tokens and byte-based line/column locations. |
| `@ast SOURCE` | Show the parsed S-expression for a Lua chunk. |
| `@ir SOURCE` | Lower a Lua chunk and show its verified semantic IR. |
| `@typecheck SOURCE` | Check gradual Lua type annotations without running the code. |
| `@backends` | Show the available CCAMR backend inventory and identify the pane's evaluator. |
| `@inspect` | Show the last successful evaluation's results. |
| `@debug last-error` | Show the latest VM error and any diagnostic frames CCAMR supplied. This is post-mortem inspection; there is no breakpoint or stepping UI. |

Load a separate CCAMR script as a directive with
`iccamr --directive ccamr greet greet.lua`. For example, `greet.lua` can contain
`return "Hello, " .. repl_args`, and `@greet world` displays `Hello, world`.
That script runs in its own CCAMR state; `@load` instead executes in the pane.
`--plugin PATH` loads a trusted native REPLGen extension. See the
[REPLGen guide](../../../cornerstone/Amalgam8/REPLGen/README.md) for editor
keymaps, persistent history and extension details.
