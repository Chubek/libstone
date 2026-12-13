# Release and installation

[Reference](reference.md) · [Migration notes](migration.md) · [Verification results](../STATUS.md)

## Offline setup

The source archive contains JyML, the required Amalgam8 and LibDSL sources,
the Amalgam8 SDK and targets, and all test fixtures. Building and running the
release suite does not download tools, language packages, or browser assets.
Before going offline, provision a POSIX shell, make, a C++20 compiler, and the
exact test tool versions in [`tests/release-tools.json`](../tests/release-tools.json).
The pins are for the reproducible release suite; `make all` builds with
Python 3.9 or later and does not require either browser.

Put Python, Node, Neovim, and bat on `PATH`. `JYML_FIREFOX` and
`JYML_CHROMIUM` can name browser executables explicitly. The Chromium gate
also accepts Google Chrome with the pinned engine version. The browser
drivers use Node's built-in WebSocket client. Browser tests use loopback
automation, and standalone tests open `file:` pages with HTTP(S) blocked.

```sh
export JYML_FIREFOX=/path/to/firefox
export JYML_CHROMIUM=/path/to/chromium
python3 tests/release_tools.py
make check-release
```

An unavailable browser, wrong pinned version or missing fixture fails the
release check. Use `make check-7` for the frontend-through-browser-app gates
with Firefox only. `JYML_BROWSERS=firefox,chromium` selects both engines
for those browser gates; the multi-module release application always tests both.

## Install and distribute

From `headstone/JyML` in the checkout or source archive:

```sh
make -j2
make install PREFIX="$HOME/.local"
"$HOME/.local/bin/jymlc" --version
make uninstall PREFIX="$HOME/.local"
```

`PREFIX` defaults to `/usr/local`. Use `DESTDIR` to stage a package and
`PREFIX` for its intended install prefix, for example
`make install DESTDIR="$PWD/build/stage" PREFIX=/opt/jyml`.
Keep the installed `bin/` and `lib/jyml/` directories together when relocating.
Uninstall uses the manifest and leaves unrelated files intact.

`make dist` writes `build/jyml-source.tar.gz` and
`build/jyml-runtime.tar.gz`. Override the locations with `SOURCE_ARCHIVE`
and `RUNTIME_ARCHIVE`. Build the source archive by entering
`headstone/JyML` inside its top-level directory. The runtime archive already
contains the compiler, SDK, target data, and JavaScript runtime. Its native
compiler must be used on a compatible OS and architecture; invoke its
`bin/jymlc` with Python available. The REPL requires Node.

## Persistent REPL

```text
$ jymlc --repl
jyml> let total = ref 40;;
jyml> total := !total + 2;;
jyml> !total;;
- : int = 42
jyml> :quit
```

The session preserves values, types, and mutable state across submissions.
Finish multiline input with `;;`. `:quit` or end of input closes the session.
An unsuccessful submission does not bind new names; effects that occurred
before a runtime failure still follow normal strict evaluation. Keep imported
JyML source files unchanged for the duration of a session.

## Neovim and bat

- **Neovim:** put the `addons/neovim` directory on `runtimepath`, for example
  with `vim.opt.runtimepath:prepend("/path/to/JyML/addons/neovim")`.
  Enable `filetype plugin on` and `syntax enable`. The plugin detects
  `*.jyml`, sets the ML comment string and highlights the embedded syntax.
- **bat:** copy `addons/bat/JyML.sublime-syntax` into the `syntaxes/`
  subdirectory of `bat --config-dir`, then run `bat cache --build`.
  `bat --list-languages` lists `JyML`, and `.jyml` files select it automatically.

## Feature-to-test matrix

`make check-release` runs the cumulative gates from a fresh source archive,
then verifies SDK regressions, repeat builds, syntax packs, and installation.
The [verification record](../STATUS.md) reports the actual results.

| Feature | Reproduce |
|---|---|
| UTF-8, nested comments, source spans, precedence and embedded tokens | `make check-1` |
| Polymorphic functions, closures, recursion, value restriction, primitives | `make check-2` |
| Variants, patterns, collections, references, modules and foreign signatures | `make check-3` |
| Optimization, AMIR replay, source maps, deep self recursion, portable modules | `make check-4` |
| Immutable markup, entities, typed holes and DOM instance lifecycle | `make check-5` |
| CSS/XPath syntax and types; differential native query results | `make check-6` |
| Typed events, Promise interop, input/form/canvas ops and offline examples | `make check-7` |
| CLI options, persistent bindings, shadowing, and failure recovery | `python3 tests/check_cli.py` |
| Tail calls with curried pattern checks, signature constraints, Promise and DOM edge cases | `python3 tests/check_regressions.py` |
| Multi-module application: recursive variants, polymorphic rows, dynamic attributes, CSS, XPath, events and Promise outcomes | `python3 tests/check_release_app.py` |
| Relocatable installation and removal | `python3 tests/check_install.py` |
| Neovim detection and bat syntax cache | `python3 tests/check_editors.py` |
| Fresh source build, repeat outputs and archives, SDK and installed execution | `make check-release` |
| Higher-order tail continuations and abstract-signature isolation | `make check-release` |
| Parameterized seals, manifest aliases, nested signatures, and projected constructors | `python3 tests/check_regressions.py` |
