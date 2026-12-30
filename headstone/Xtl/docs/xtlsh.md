# `xtlsh`

`xtlsh` runs scripts with the Xtl Tcl 9 runtime. A script filename and its
arguments, piped stdin, and `-B` / `--basic-repl` use the plain shell. When
stdin and stdout are both terminals and `TERM` is not `dumb`, starting it
without a script opens the TTyPack shell. Builds with `XTL_USE_TTYPACK=OFF`
can use the optional isocline editor instead.

See [`ixtl`](../repl/README.md) for the separate Amalgam8 REPLGen console.

## Terminal editor

- **Enter** evaluates a complete script. Incomplete input gets a new,
  automatically indented line. **Alt+Enter** inserts a line without running
  the script. Terminal bracketed paste inserts text without evaluating it.
- **Tab** completes Tcl commands and variables from the current interpreter,
  including extension directives. It also completes simple unquoted paths
  after `source` and indents on blank lines. Ambiguous choices are shown
  below the editor.
- Tcl comments, command words, numbers, substitutions, strings, escapes,
  and delimiters have distinct styles. The delimiter at or just before the
  cursor is underlined with its partner. Common braced bodies such as `proc`
  and `if` receive script highlighting; arbitrary braced arguments are
  treated as literal Tcl data.
- Arrow keys and **Home/End** edit the buffer. **Up** on the first input
  line recalls earlier scripts; **Down** from the end of a recalled script
  returns toward the current draft. **Ctrl+Z** undoes an edit.
- The output area shows both Tcl results and stdout/stderr. **Page Up/Down**
  scrolls it, **Alt+Left/Right** scrolls horizontally, **F7** returns to the end,
  and `@find text` finds a literal match. **Shift+Page Up/Down** scrolls the
  side panel.
- **F1** toggles the side panel, **F2** splits the current tab, **F3** switches
  panes, and **F4** switches tabs. `@tab name` opens or selects a named tab;
  `@split` and `@next` are command equivalents. The shell supports up to
  eight tabs and two panes per tab. Each has an independent Xtl interpreter,
  draft, history, and output. On narrow terminals, only the focused pane
  may be visible.
- **Ctrl+C** clears input; **Ctrl+D** deletes forward in a draft or exits
  from an empty editor. `@clear` clears output and `@quit` exits.

Tabs and panes live in the current `xtlsh` process. History is session-local.
The terminal and `--serve` modes provide these additional built-in directives:

- `@follow` returns to the end of the current pane’s output, like **F7**.
- `@history ?count?` returns up to `count` editor submissions as a Tcl list,
  oldest first, preserving multiline entries. The default count is 10.
  A directive submitted from the editor is itself recorded; IPC requests
  do not enter editor history.
- `@panel ?show|hide|toggle?` controls the current pane’s side panel.
  With no argument, it toggles the panel like **F1**.

Evaluation is synchronous: a long-running script or callback may delay
editing and IPC. Xtl's event queue is shared by the shell thread; idle
callbacks run even while the prompt is idle. Their stdout/stderr goes to
the focused pane under `[Tcl events]`, or to stderr in headless mode.

## Configuration and extensions

The terminal and `--serve` modes source regular `extensions/*.xcl` files in
lexical filename order, then `Config.xcl`, all under
`$XDG_CONFIG_HOME/xtlsh/` (default: `~/.config/xtlsh/`). Each new pane sources
these files in its own interpreter. `--no-config` disables startup sourcing.
The files contain Tcl scripts and run with the shell user's permissions.
`xtlsh` does not create or modify any of these files.

Example `Config.xcl`:

```tcl
::xtlsh::indent 4
::xtlsh::theme ocean
::xtlsh::panel "Project" "Type @greet {Tcl user} to try the example."

proc greet {salutation name} {
    puts "$salutation, $name!"
}
::xtlsh::directive greet [list greet Hello]
```

`::xtlsh::directive name commandPrefix` creates an `@name` Tcl command.
The prefix is a Tcl list, and arguments are forwarded as Tcl objects with
their original word boundaries. For example, `@greet {Tcl user}` forwards
one argument containing a space. Existing custom directives can be replaced;
the built-in directive names are reserved. `::xtlsh::complete word ?word ...?`
adds explicit suggestions for command names when runtime enumeration is
insufficient, such as command names planned by an extension.

`::xtlsh::theme ocean` loads `themes/ocean.conf`, a TTyPack theme. For example:

```ini
roles.command.fg = "#73cdfa"
roles.comment.fg = "#8297a4"
roles.string.fg = "#a9df94"
roles.variable.fg = "#ffc374"
roles.number.fg = "#e7afff"
roles.bracket.fg = "#9bb9ff"
roles.escape.fg = "#ffb399"
roles.chrome.fg = "#73cdfa"
roles.prompt.fg = "#73cdfa"
```

`::xtlsh::panel title text` displays a text panel. The default panel contains
the key bindings, which are also available through `@help`.

## Local IPC

IPC is opt-in. Supply an unused socket path in a directory owned by your
effective user and inaccessible to group and other users (`0700`):

```sh
session=$(mktemp -d)
xtlsh --serve "$session/xtlsh.sock" &
server=$!
while [ ! -S "$session/xtlsh.sock" ] && kill -0 "$server" 2>/dev/null; do sleep 0.05; done
xtlsh --send "$session/xtlsh.sock" 'expr {6 * 7}'
xtlsh --send "$session/xtlsh.sock" '@quit'
wait "$server"
rmdir "$session"
```

Use `--listen PATH` instead of `--serve PATH` to expose a terminal shell; requests
then run in the pane focused when the request is processed. The listener
uses an owner-only Unix socket, checks peer credentials, and leaves any
pre-existing path untouched. `--send` prints synchronous stdout/stderr
capture and the successful Tcl result to stdout; on error it prints the
diagnostic to stderr and exits nonzero. Requests are limited to 256 KiB,
and an incomplete connection expires after about five seconds. The socket is
removed on normal shell shutdown. IPC executes code with the shell user's
permissions and does not provide a sandbox.

## Tests

With the TTyPack backend built and Python 3 available, run
`ctest --test-dir <build-directory> -R xtlsh_tty --output-on-failure`.
The stdlib-only integration test can also run directly:

```sh
python3 tests/xtlsh_tty.py /path/to/xtlsh
```
