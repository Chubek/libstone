# SynthMX

SynthMX synthesizes small command line programs from typed grammars and exact
stdout examples. It enumerates grammar terms through Firestone LibSynth,
evaluates them on fixtures, and can emit C++20 for the first accepted term.

From this directory, build the compiler and generate a native newline counter.

```sh
make
./synthmx check examples/wc.smx
./synthmx synth examples/wc.smx
./synthmx emit examples/wc.smx > /tmp/synthmx-wc.cpp
c++ -std=c++20 -Iinclude /tmp/synthmx-wc.cpp -o /tmp/synthmx-wc
printf 'one\ntwo\n' | /tmp/synthmx-wc
```

The counter should print `2`. To interpret a synthesized directory listing,
run `./synthmx run examples/ls.smx -a .`. The shipped CLI examples cover a
newline counter, stdin copying, and a single directory listing with `-a`.
The listing uses bytewise name order and one name per line.

For the structured syntax, try `./synthmx synth examples/pad.smx`. Its named
fixtures distinguish two applications of `newline` from one application and
from constant output. `make test` checks both syntax versions through the
compiler driver, including native output from emitted C++.

For a declared command line and filesystem scenarios, try
`./synthmx run examples/list-cli.smx --everything .`. The spec declares a
default path and its own option aliases; its fixtures check sorted output,
hidden entries, and the stderr and status for invalid options or missing
directories. The parity tests also use filenames containing unusual bytes.

For recursive traversal, `./synthmx synth examples/walk.smx` finds a term
that lists descendants without following symlinks. Run it on a chosen
directory with `./synthmx run examples/walk.smx examples`.

See [the language reference](docs/Language.md) for grammar, operations and
budget semantics. See [the implementation guide](docs/Implementation.md)
and [AGENTS.md](AGENTS.md) for the continuation plan.
