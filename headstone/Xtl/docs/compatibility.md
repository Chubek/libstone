# Tcl 9 compatibility

Xtl targets Tcl 9.1 semantics. Build and compare it with a local Tcl checkout:

```sh
cmake -S headstone/Xtl -B build/xtl
cmake --build build/xtl
TCLSH="$HOME/tcl/unix/tclsh" ctest --test-dir build/xtl --output-on-failure
```

The script runtime implements Tcl command parsing and substitution, procedure
frames, namespaces, arrays and traces, control flow, list/string/dictionary
operations, and packages registered explicitly or via `package ifneeded`.
Expressions support arbitrary-precision integers, floating point, Tcl math
functions, and lazy substitution in conditional branches.

Extensions can include Xtl's `tcl.h` and link to `libxtl` or the CMake target
`Xtl::xtl`. The headers expose a Tcl 9 **source** API, including `Tcl_Size`,
interpreter and command lifecycle, evaluation and results, variables, strings,
byte arrays, lists, dictionaries, numeric conversions, allocators, hash tables,
packages, and timer/idle/event queues. Xtl uses its own interpreter and object
representations. It does not expose Tcl's binary extension stubs ABI. A separate executable,
`xtlsh-tcl91`, runs the actual upstream Tcl 9.1 runtime and supports its
binary ABI; see [extended runtime and tooling](phase4-completion.md).

In the shell, `xtlsh script.tcl args...` sets `argv`, `argc`, `argv0` and
`tcl_interactive`. Interactive POSIX builds use TTyPack by default.
`-DXTL_USE_TTYPACK=OFF` selects the isocline backend if enabled.
`-B` selects the basic REPL, and redirected stdin remains usable without a TTY.
See [the shell guide](xtlsh.md) for editor controls, configuration, and IPC.

`tcl2c` emits C source that evaluates a script through `xtl.h`. Build that
source against an installed Xtl with `cc prog.c $(pkg-config --static --cflags --libs xtl)`.

Compatibility is incomplete. Unix channels share buffering, translation,
configuration, and offsets across script and C operations. `chan copy` and
`fcopy -command` support asynchronous copying on POSIX-backed files and pipes
and custom drivers with a blocking-mode callback. Unix file handlers and
channel readiness callbacks support `fileevent` and `chan event`; custom
drivers must report readiness through `Tcl_NotifyChannel`. Background copying
waits on readiness for supported drivers and polls drivers without watches;
output draining still uses timer polling. Channel watches coexist with
independently registered file handlers for the same descriptor. On POSIX,
`open |…` and `Tcl_OpenCommandChannel` support command pipelines, redirection,
child-status reporting, and duplex half-close. Nonblocking write half-close
can require the event loop to drain pending output. Channel stacking and
half-close outside supported duplex endpoints remain incomplete. The Unix
`file` ensemble supports copy, delete, rename, normalize,
and Unix attributes, with some dangling-link and forced-permission edge cases
remaining. On POSIX, the default package-unknown handler scans `auto_path`
entries and their immediate children for `pkgIndex.tcl`, including paths
added by an index. The configured Xtl library directory (or `XTL_LIBRARY`) is appended to the search path so installed Xtl packages can be required. Tcl module paths, full default `auto_path` initialization,
`TCLLIBPATH` normalization, and some duplicate-index and error-reporting
details remain incomplete. Windows now has native file and package-discovery paths, but parity and the full
command and C API inventories in `man/` remain open. The differential tests compare selected
results and completion classes; exact error messages and stack metadata can
differ.

`regexp` and `regsub` use Firestone's liblr for a capture-free subset of Tcl
AREs (ASCII literals and positive classes, greedy quantifiers, and
alternation), returning the leftmost-longest match. Other patterns and
matching beyond the DFA's work budget use PCRE2 with Tcl's earliest-match
and whole-match longest or shortest preference. Some complex capture ties
still differ from Tcl. The `-about` option and embedded BRE and ERE modes
remain unsupported.

The new C API families are partial. On Unix, encoding supports UTF-8,
native-endian UTF-16, ISO-8859-1, ASCII, and custom conversion callbacks.
The synchronized registry also discovers Tcl `.enc` files through
`encoding dirs` and the C encoding search-path APIs. The default search
path is `$TCL_LIBRARY/encoding` when `TCL_LIBRARY` is set. `encoding names`
and `Tcl_GetEncodingNames` include discovered files. Single-byte, double-byte,
mixed-width, and stateful escape codecs support incremental conversion.
Escape codecs resolve table dependencies when loaded; nested escape codecs
are unsupported. Some exactly sized output buffers make progress sooner than
in Tcl. Names returned by `Tcl_GetEncodingName(NULL)` are borrowed
from a process-lifetime intern pool so they remain valid across concurrent
system-encoding changes. The pool grows with the number of distinct custom
names selected as the system encoding. On Unix, the `unicode` ensemble and
normalization C APIs use libutf8proc for NFC, NFD, NFKC, and NFKD. Tcl's
complete Unicode tables are not implemented. Parsing
covers commands, braced and quoted strings, variable names, token evaluation,
and prefix expression tokens. `Tcl_ParseExpr` shares Xtl's 512-level
expression nesting limit. POSIX thread and basic channel APIs are available
on Unix.
Async handlers run at command boundaries but do not wake a blocked notifier.
Zlib gzip headers and some stream-command features are not supported. These
limits apply even where a family's focused tests pass.

Xtl's `load` supports Xtl-source-compatible native extensions with inferred or
explicit package initializers. It does not make upstream Tcl's stubs ABI
compatible. For raw C function calls use `ffi_load` and `ffi_symbol`; initialized
extension modules stay mapped for process lifetime because native objects may
outlive their interpreter. See [extensions](extensions.md).
