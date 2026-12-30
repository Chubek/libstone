# `ixtl`: the REPLGen Xtl console

`ixtl` runs the real Xtl interpreter in an Amalgam8 REPLGen workspace.
`xtlsh` remains available for running script files, its own TTyPack
configuration and extensions, and its local IPC shell.

On POSIX, enable `XTL_BUILD_IXTL` from the repository root:

```sh
cmake -S headstone/Xtl -B /tmp/xtl-build -DXTL_BUILD_IXTL=ON
cmake --build /tmp/xtl-build --target ixtl
/tmp/xtl-build/repl/ixtl
```

The target generates C++ from [`ixtl.am8`](ixtl.am8) at build time. Set
`LIBSTONE_AMALGAM8_EXECUTABLE` to use a prebuilt host compiler with REPLGen
support. `cmake --install` installs `ixtl` into the configured binary directory.

## Editing and sessions

- **Enter** evaluates complete input and adds a continuation line for
  unfinished Tcl commands. **Alt+Enter** inserts a newline. Bracketed paste
  inserts input without executing it.
- **Tab** completes live commands and `$` variables, including names you
  define. Completion uses native enumeration and does not invoke a redefined
  `info`. Highlighting distinguishes Tcl commands, variables, literals and
  comments; matching delimiters are highlighted together.
- **Ctrl+B** selects a parsed word or command; use **Ctrl+K** to delete it,
  **F8** to duplicate it, and **F9/F10** to indent or outdent it. Bracketed
  substitutions get their own spans. A braced argument remains a Tcl word;
  its contents do not become AST nodes merely because the editor highlights
  a common control-flow or procedure body.
- **F2/F3** split and switch panes; **F4/F5/F6** switch tabs, open a tab,
  or close a pane or tab. Each pane has its own Xtl interpreter and draft.
- **Page Up/Down** browse output; **F7** follows recent output. Use `@find`
  with a literal search term. **F1** opens settings, including vi keys, mouse
  support, highlighting, and history suggestions.

Successful terminal submissions enter REPLGen history. The default state file
is `$XDG_STATE_HOME/replgen/ixtl/suggest.zdb`, falling back to
`$HOME/.local/state/replgen/ixtl/suggest.zdb`. A leading space or tab marks a
private submission. `--no-history` starts with history and suggestions off;
`@forget` clears the persistent suggestion history.

## Xtl directives

Enter a directive at the beginning of a line. `@help` lists both these and the
workspace directives (`@tab`, `@split`, `@history`, `@quit`, and others).

| Directive | Result |
|---|---|
| `@commands [PATTERN]`, `@procs [PATTERN]`, `@vars [PATTERN]` | List matching names in the active pane using Tcl glob patterns. |
| `@args NAME`, `@body NAME` | Inspect an existing Tcl procedure. |
| `@source PATH` | Source a file in the active pane. The argument is one literal path; enter spaces directly, without Tcl quotes or braces. |
| `@inspect` | Show the pane's last successful result. |
| `@error`, `@debug last-error` | Show the Tcl return-options dictionary for the pane's most recent failed evaluation. |
| `@reset` | Replace the active pane's interpreter with a fresh one. |
| `@ast SCRIPT` | List parser-derived command and word byte ranges without running the script. |
| `@il SCRIPT`, `@il-proc NAME` | Lower and print Xtl IL without running the script or procedure. |
| `@list-length LIST`, `@dict-keys DICT`, `@xtl-version` | Small Tcl-scripted directives for inspecting literal collection values and displaying the runtime version. |

Add your own trusted Tcl directive with `--directive xtl NAME FILE`. Its
script runs in a fresh interpreter and receives the literal argument in
`repl_args`; its variables and commands are separate from the current pane.
`--plugin FILE` loads a trusted REPLGen native directive plugin. Neither
extension mechanism loads `xtlsh` configuration automatically.

```sh
ixtl --eval 'expr {6 * 7}'
ixtl --check 'proc double {x} {expr {2 * $x}}'
printf 'set n 21\nexpr {$n * 2}\n' | ixtl --plain
```

Pane evaluation captures stdout and stderr together and preserves Tcl's
regular `puts` and file channels. Isolated Tcl directives use REPLGen's
simple `puts` bridge. Evaluation is synchronous: Tcl scripts can drive
their own event loop with `update` or `vwait`, but the editor does not pump
Tcl events while idle or interrupt a running script. Debugging is post-mortem;
there are no breakpoints or stepping commands. In plain mode, REPLGen reads
and prints results without the terminal editor or recording new submissions
to history.

Run the CLI and real-terminal integration test with
`ctest --test-dir /tmp/xtl-build -R ixtl_repl --output-on-failure`.
