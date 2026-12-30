# ilazuli

`ilazuli` is the standalone REPLGen console for the Lazuli Ruby VM. From
`headstone/Lazuli`, build it with `make ilazuli` and run `build/ilazuli`, or
configure CMake with `-DLAZULI_BUILD_ILAZULI=ON` and build the `ilazuli`
target. The CMake option is independent of `LAZULI_BUILD_TOOLS`; an install
with it enabled installs `ilazuli` in the binary directory.

```sh
build/ilazuli --no-history
build/ilazuli --plain
build/ilazuli --eval '6 * 7'
build/ilazuli --check 'def answer; 42; end'
```

In the terminal, Enter evaluates complete Ruby input, adds a continuation
line for incomplete input, and leaves invalid input editable. Alt+Enter
inserts a newline, and pasted multiline code waits for submission. Ctrl+C
clears the editor or requests cooperative cancellation of the running VM.
The adapter supplies Ruby syntax highlighting, delimiter pairs, AST
selection and snapshots of locals, top-level names and built-in features for
Tab completion. Try Tab after typing `require 'jso` or `@:ruby-v`.

F1 opens settings; F2 splits the current tab, F3 switches panes, and F4/F5/F6
switch, create and close tabs/panes. Each pane has an independent VM. Ctrl+B
selects or expands an AST range (Ctrl+Shift+B shrinks); Ctrl+K and F8 delete
or duplicate it, and F9/F10 indent or outdent it. PageUp/PageDown browse pane
output; F7 follows recent output. Use `@:help` for REPLGen commands including
`@:find TEXT`, `@:inspect`, `@:history` and `@:forget`. Interactive history and
settings use the REPLGen ZethaDB store for `ilazuli`; `--history-db PATH`
overrides its path, and `--no-history` starts with history and suggestions
disabled. Piped input automatically selects plain mode.

## Lazuli commands

The `@:` prefix leaves Ruby instance variables such as `@count` available as
ordinary expressions. Enter `@:ruby-help` for signatures in the console.

| Command | Behavior |
| --- | --- |
| `@:check SOURCE` | Parse and verify bytecode without running Ruby. |
| `@:ast SOURCE` | Show the AST and source spans. |
| `@:bytecode SOURCE` | Disassemble verified VM bytecode. |
| `@:source-directives SOURCE` | Display source directives, e.g. `@:source-directives # {!build#app}`. |
| `@:features [PREFIX]` | List built-in requireable features. |
| `@:require FEATURE` | Load a built-in feature in the current pane, e.g. `@:require json`. |
| `@:loaded` | Show the current pane's loaded features. |
| `@:locals [PREFIX]` | Inspect pane-local variables without invoking Ruby methods. |
| `@:symbols [PREFIX]` | List top-level method and constant names. |
| `@:debug locals [PREFIX]`, `@:debug loaded` | Inspect state via the debugger hook; step and breakpoint commands are unavailable. |
| `@:reset` | Replace only the current pane's interpreter; tab layout, output and REPL history stay in place. |
| `@:ruby-version` | Display the Lazuli version and compatibility target. |

Source directives take a single line of Ruby; use semicolons for multiple
statements. Parsing uses the pane's current local names. `--check` is
REPLGen's parser check; `@:check` also compiles and verifies bytecode.

## Extensions and verification

`--directive ruby NAME FILE` registers a Ruby script as `@:NAME`. It runs
in a fresh restricted VM and receives the literal argument string in
`repl_args`. For example:

```sh
build/ilazuli --plain --directive ruby echo repl/echo.rb
# Enter @:echo hello
```

`--plugin FILE` loads an explicitly selected native REPLGen extension.
Native extensions run with the authority of the host process. The
[REPLGen guide](../../../cornerstone/Amalgam8/REPLGen/README.md) describes the
keymaps, extension ABI, private history and noninteractive limitations.

`ILazuli.am8` declares the generated entry point, adapter, prompts and
directive prefix. REPLGen's native form takes a C++ registry callback;
`interactive.hpp` supplies the pane-aware commands and registers the Ruby
script engine. Run `make check-ilazuli` for CLI and PTY tests, or configure
CMake with `-DLAZULI_BUILD_TESTS=ON` and use `ctest -R lazuli.ilazuli`.
