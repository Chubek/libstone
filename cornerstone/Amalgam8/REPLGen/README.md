# REPLGen 0.1

A language-independent, header-only C++20 REPL framework and Amalgam8 native
generator. The compiler plugin is separate from the consumer runtime. A
generated application does not link Amalgam8, Firestone or Shiba30. It includes
REPLGen, TTyPack and ZethaDB headers and whatever language implementation the
adapter requires. Xtl itself is a linked C library, not a header-only VM.

## Generate a shell

From this directory:

```sh
make check
build/lua-repl
build/lua-repl --plain
build/lua-repl --eval 'return 21*2'
build/lua-repl --check 'local x = 1'
```

The Makefile builds the actual Amalgam8 CLI and uses its native-form registry:

```lisp
(library MyShell
  (native replgen)
  (replgen MyConsole "my_adapter.hpp" my::factory "my> " "... " my::configure)
  (cli "return MyConsole::run(argc, argv);"))
```

The configure callback is optional. A final quoted punctuation prefix may
follow it, such as `my::configure "@:"`; the default remains `@`. This lets
languages reserve `@` for expressions (such as Ruby instance variables).
The configured prefix controls command dispatch, completion, help text and
history filtering. The Python SDK accepts `--directive-prefix "@:"`
alongside `--configure my::configure`. The factory returns
`std::unique_ptr<replgen::Language>`. A C++ embedding host can explicitly
register `am8::replgen_plugin::register_plugin(options.native)`; the standard
Amalgam8 CLI already registers it, and source modules still opt in with
`(native replgen)`. Native lowering validates header paths, qualified names
and prompt sizes. The output is C++ rather than a C11 API. The Python SDK
`PYTHONPATH=../SDK python3 -m am8sdk.replgen` creates the source specification;
use the full compiler to lower native forms (the small Python AMIR parser
does not execute them).

Compile generated C++ with `-std=c++20 -pthread -ldl`, these include directories
and any adapter-specific dependencies:

- `REPLGen/include`
- `leadstone/TTyPack/include`
- `leadstone/ZethaDB/include`
- the adapter header directories, e.g. `headstone/CCAMR/include`.

The examples use the actual CCAMR Lua VM, not a replay of previous source.
To enable the actual repository Xtl library as well, build Xtl first and pass:

```sh
make BUILD=build/xtl XTL_LIB=/absolute/path/libxtl.a \
  XTL_FLAGS='-DREPLGEN_WITH_XTL -I../../../headstone/Xtl/include -I../../../third_party/libtommath' check
make BUILD=build/xtl XTL_LIB=/absolute/path/libxtl.a build/xtl/tcl-repl
```

Use a new BUILD directory when changing compiler flags. Link additional Xtl
dependencies if your Xtl configuration uses optional components.

## Adapter and extension SDK

`replgen/sdk.hpp` defines versioned C++ contracts:

- `Language::analyze`: complete/incomplete/invalid, diagnostic, lexical
  highlight spans, matching delimiter pairs and parser-derived AST node spans.
  Ranges are half-open UTF-8 byte offsets. Invalid ranges are discarded.
- `complete`: full source and caret offset; candidates have replacement range,
  text, label and rank. Completion is observational; never invoke untrusted
  application code to inspect a value or enumerate candidates.
- `evaluate`: result with a bounded output sink and cancellation flag.
  `background_safe` opts into one worker per busy session. No simultaneous
  language queries are made against that session while its worker runs.
- `inspect` and `debug`: optional value inspector and debugger provider;
  unsupported operations are explicit. The reference adapters expose their
  last result, not a full debugger.
- `Registry`: register directives, completion providers and script engines.
  `Plugin` installs a C++ extension transactionally; duplicate or reserved
  directive names fail before publication. Plugins are trusted code.
- `plugin.h`: C11 versioned native directive ABI. `--plugin /path/to/extension.so`
  loads only the named trusted module and keeps its handle alive while any
  callback refers to it. Native modules do not acquire a portable language
  ABI or isolation boundary just by using this API.

CCAMR and Xtl script directives use the genuine engines. A host registers
`register_ccamr_scripts(registry)` and/or `register_xtl_scripts(registry)`,
then registers a directive in C++ or loads a file from the command line:

```sh
build/lua-repl --directive ccamr echo examples/echo.lua
# @echo hello
build/xtl/lua-repl --directive xtl echo examples/echo.xtl
build/lua-repl --plugin build/native_echo.so
# @nativeecho hello
```

The script receives the literal argument string as `repl_args`, not interpolated
into executable source. Each scripted directive runs in a separate interpreter
from the current pane and returns its result/output. CCAMR uses default
restricted host capabilities and finite VM budgets; native plugins and Xtl
scripts have the host process's authority and must be trusted. Xtl's adapter
uses a scoped `puts` bridge (ordinary string and -nonewline forms); other
native Tcl channel/OS I/O can bypass it. Xtl is synchronous, since this
adapter does not assert safe off-thread cancellation. CCAMR is asynchronous
in the terminal and polls cancellation at VM bytecode safepoints; an arbitrary
blocking native host call cannot be forcibly interrupted.

## Editor and multiplexer

- Tabs are named, visibly numbered and clickable. F4 cycles tabs; F5 opens a
  tab; F6 closes a pane or tab. F2 makes a second independent interpreter pane,
  F3 switches focus. A narrow terminal shows the focused pane.
- Enter submits complete input, extends incomplete input, and leaves invalid
  input for editing. Alt+Enter inserts a newline. Bracketed paste inserts
  payload atomically; it never submits a pasted newline. Ctrl+C cancels
  cooperative evaluation / clears the editor; Ctrl+D quits on empty input.
- UTF-8 grapheme caret, left/right, up/down, up/down history on single-line
  input, Ctrl+A/E home/end, Backspace/Delete, Ctrl+Z undo; Ctrl+Shift+Z redo
  where the terminal reports modifiers. vi mode: Escape then h/j/k/l, i/a,
  x/u/v. This is a keymap subset, not a full Vim or Emacs implementation.
- Matched brackets are highlighted using adapter spans (no string/comment
  false matches in the Lua lexer). Ctrl+B selects the smallest AST node and
  expands to an ancestor on repeat; Ctrl+Shift+B shrinks. Ctrl+K deletes,
  F8 duplicates, F9/F10 indent/outdent the selected AST block. These operations
  are undoable source edits, not language-specific semantic refactorings.
- Tab opens ranked completion choices; Up/Down/Tab selects, Enter accepts the
  replacement. At the end of a command, Right accepts the ZethaDB prefix
  suggestion without executing it.
- PageUp/Down browses output; F7 follows recent output. `@find text` filters
  output by literal substring; `@follow` resets it. `@inspect` displays the
  selected interpreter's last result; `@debug command` dispatches the optional
  debugger adapter. F1 opens a keyboard-only settings panel: Up/Down select,
  Enter toggles, Escape returns.
- Built-in directives: `@help @tab [name] @split @next @close @clear @find
  @follow @history @forget @config @inspect @debug @quit`. Other names are
  registered through the SDK. No scripting extension is loaded implicitly.

## History database and privacy

The interactive CLI uses an application-specific ZethaSTORAGE database under
`$XDG_STATE_HOME/replgen/NAME/suggest.zdb` (or
`$HOME/.local/state/replgen/NAME/suggest.zdb`). Its 0700 application directory,
0600 database and lock file are owner-checked. A nonblocking exclusive lock
prevents two writers. If the default database is unavailable, the application
reports the problem and uses in-memory history. An explicitly requested
`--history-db PATH` must succeed. In noninteractive mode history is in memory
unless an explicit DB is requested. `--no-history` disables persistent history
and starts with history/suggestions off.

Only successfully evaluated statements of at most 4096 bytes enter the
frequency/recency index; leading space/tab marks a private command, and
directives themselves are not stored. `@forget` deletes records and compacts
the journal, but is not secure disk erasure. The database is not encrypted.
Do not store secrets in history; prefer --no-history. Rows and byte growth are
bounded. Settings are persisted in the same private database. Mouse changes
gate handling immediately and apply wire negotiation when the shell restarts.

## Verification and scope

`make check` compiles the generator, generated CLI, C11 plugin and host tests,
then drives the same CLI in a real PTY. Optional Xtl tests use libxtl itself.
The public runtime does not depend on either scripting language unless its
optional header is included. This initial SDK is POSIX-oriented. The Lua AST
adapter currently exports statement and nested statement-list spans; the Tcl
adapter exports parsed command/word spans, not speculative syntax inside braced
data. Full language debuggers, asynchronous Xtl execution, remote session
sharing, process isolation, complete vi/Emacs parity and fuzzy learning models
are not claimed.

`make check-sanitize` exercises the core editor, viewport, output stream and
ZethaDB journal using ASan/UBSan (the fixture does not instantiate the optional
language runtimes).
