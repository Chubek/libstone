# TermSpec

TermSpec compiles terminal profiles, queries a live terminal and translates
between terminal byte streams and application events. It uses TTyTk for
Terminfo, Termcap, parameter expansion, input protocols, capability replies,
OSC, graphemes and image encoding. TTyUtils provides XDG data discovery.

## Build and try

From the repository root on Linux, use a C++20 compiler and make.
The checks additionally use a C compiler, Python 3 and tic.

```sh
cd TermSpec
make
make check
./termspec info -t xterm-256color cursor.move
./termspec compile standard.tdl example.tdb
./termspec vm -d example.tdb -t xterm-kitty cursor.move 3 4
./termspec diff -d example.tdb -t xterm-kitty tmux-256color
printf '\033[97;5u' | ./termspec trace
./termspec width 'a界'
```

The vm command quotes the bytes as "\u001b[4;5H". The put command writes
the bytes directly. Rows and columns start at zero in the profile API.
Mouse reports retain the protocol's one-based coordinates.

Use `make install PREFIX=/usr/local` to install the executable, public
header, static archive and profiles. The short tool names stay local to the
build directory to avoid collisions such as tsc. To use the installed profiles
set TERMSPEC_DB to /usr/local/share/termspec/standard.tdb.

## Commands

| Command | Local alias | Purpose |
|---|---|---|
| compile FILE OUTPUT | tsc | Build a TDB1 database |
| lint FILE | tslint | Parse and round-trip the database |
| dump FILE | tsdump | Print each profile and its parameter programs |
| import NAME-OR-PATH OUTPUT | tsimport | Read one compiled Terminfo entry |
| termcap FILE NAME OUTPUT | | Read the first Termcap entry and resolve inheritance |
| export | tsexport | Print representable Terminfo source for tic -x |
| info [KEY] | tsinfo | Inspect type, raw program, source and signature |
| probe [--timeout MS] | tsprobe | Probe the foreground TTY and print the resulting profile |
| put KEY [INTEGER ...] | tsput | Write raw operation bytes |
| vm KEY [INTEGER ...] | tsvm | Inspect expanded bytes without executing the operation |
| diff OTHER | tsdiff | Compare two profiles in one database |
| trace | tstrace | Decode standard input to one JSON object per event |
| width TEXT | | Measure grapheme display cells |

For profile commands put -d FILE and -t NAME before positional arguments.
Files can be TDL or TDB1. The default name is TERM. File lookup tries the
argument, TERMSPEC_DB, then the XDG data directory's termspec/default.tdb.
Without a database, TermSpec loads system Terminfo and considers COLORTERM
outside tmux and screen. Explicit databases require a matching profile.
Use trusted profiles since output programs can send terminal control bytes.
JSON represents each non-ASCII byte as a separate Unicode escape. Encode the
decoded string with Latin-1 to recover the original bytes.

Probe needs stdin and stdout on the same terminal. It temporarily enters raw
mode, sends TTyTk capability requests and a keyboard query, then waits up to
150 ms by default. A missing reply leaves the prior value unchanged. The
standalone probe consumes input during that interval. In interactive programs
use ts_probe and ts_feed on your existing event loop to retain user events.
Probe results describe the visible terminal endpoint. Multiplexers can filter
queries. TermSpec does not force passthrough.

## Writing profiles

```text
trait base {
  display.colors = 256;
  display.truecolor = unknown;
  description = text "portable example";
  cursor {
    move(row:u16,col:u16) = CSI(row+1,col+1,"H");
    hide = "\E[?25l";
    show = "\E[?25h";
  }
}
terminal example {
  use base;
  cancel cursor.hide;
  display.truecolor = true;
  style.fg(r:u8,g:u8,b:u8) = CSI(38,2,r,g,b,"m");
}
```

Declare traits before use. Later definitions override earlier ones. Nested
blocks join names with dots. Comments start with # outside strings.
Strings use Termcap escapes, including backslash E, octal and caret controls.
A bare quoted value defines a sequence. Use text for metadata. CSI prefixes
ESC [ and separates adjacent numbers with semicolons. bytes concatenates
without separators. Parameters are unsigned 8- or 16-bit integers, up to nine.
Parameter arithmetic accepts +, - and * with decimal constants in left-to-right
order. Compilation emits TTyTk tparm programs. The signature uses b for u8 and
w for u16. Imported entries lack signatures and accept up to nine integers.
Termcap expansion uses tgoto with at most row and column.

TDB1 begins with four ASCII magic bytes and a little-endian uint32 profile
count. Each profile holds a name and a uint32 entry count. Entries hold five
fields in order — key, type, value, origin, signature. Every field has a
little-endian uint32 byte length followed by its bytes. Maps are sorted.
The loader checks lengths, types, duplicate keys and trailing data. File
size is capped at 16 MiB and fields at 64 KiB.

## Embedding

```c
#include "termspec.h"
#include <stdio.h>

static int output(void *ctx, const char *data, size_t n) {
    return fwrite(data, 1, n, ctx) == n ? 0 : -1;
}

int main(void) {
    ts_session *s = ts_open("standard.tdb", "xterm-kitty", output, stdout);
    if (!s) return 1;
    int position[] = {3, 4};
    int rc = ts_emit(s, "cursor.move", position, 2);
    if (!rc) rc = ts_text(s, "hello", 5);
    ts_close(s);
    return rc != 0;
}
```

Compile with `cc -I. -c example.c` and link with
`c++ example.o libtermspec.a -o example`. The caller owns transport,
timeouts and callback storage. Use one owner per session. Callbacks run
synchronously and must not reenter the session or throw. Sinks return zero
on success. Check negative errors and consult ts_error for library exceptions.
Copy ts_get results before mutation and event payloads before callback return.

* ts_register binds a named output encoder to a user pointer. ts_emit checks
  registered operations before profile entries. ts_close sends outstanding
  paired mode resets in reverse order. It cannot infer preexisting mode state.
* ts_feed accepts arbitrary chunks and holds incomplete frames up to 1 MiB.
  Pass an empty string and finish=1 at EOF or after an Escape timeout.
  Key action values 1, 2 and 3 indicate press, repeat and release. Mouse
  action bits 0 and 1 indicate pressed and motion. ts_resize delivers
  caller-supplied dimensions. Event kind numbers follow termspec.h.
* ts_override uses negative for unknown, zero for false and positive for true.
  Overrides take precedence over probes. ts_clipboard_write requires an
  explicit clipboard.write override. ts_link falls back to plain labels.
* ts_image consumes tightly packed RGB24 with three bytes per pixel.
  It selects Kitty, Sixel, iTerm2, colored blocks or ASCII in that order.
  Width and height are limited to 4096 and total pixels to 1048576.

The supplied profiles are starting points for emulator configurations.
Tests cover synthetic replies and system tools. They do not certify every
emulator version. This release uses an in-memory database, a POSIX probe,
fixed protocol decoders and TTyTk's expression evaluator. It does not provide
a separate TermVM instruction set, arbitrary query grammars, ConPTY, clipboard
reads, a curses ABI or a full terminal state emulator.
