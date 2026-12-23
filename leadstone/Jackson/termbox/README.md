# Termbox

Termbox packages a DOMBuild venvfs environment into a named Linux ELF.
The ELF contains a filesystem snapshot and two Termscript frontends. The C
bundle/transport layer and C++ lifecycle/catalogue adapters manage packaging,
session roots and IPC; Termscript manages the terminal session. Both frontends
launch the vendored **libshell** CLI.

## Build

From `dombuild/`:

```sh
cmake -S . -B build-termbox -DDOMBUILD_WITH_TERMBOX=ON
cmake --build build-termbox -j2
cmake --install build-termbox --prefix /usr/local
```

Installed artifacts: `bin/termboxctl`, `bin/termbox-server`, `libexec/termbox`,
`share/termbox/{termbox.tsc,window.tsc}`, and `share/termbox/TermboxServer.service`.

The default frontend build includes `vendored/termlib` and `vendored/libshell`.
Termscript's native QBE backend is available on Linux x86-64. Complete Keystone
snapshots use Keystone; pruned snapshots use the system GNU assembler to assemble
QBE's native output. `-DTERMSCRIPT_NATIVE=OFF` builds VM/C support only; requesting
`--backend native` then fails explicitly.

Dependency resolution:

* `vendored/lmdbxx/lmdb++.h` wraps the installed LMDB C library.
* A complete `vendored/nng` is built directly; the supplied documentation-only
  snapshot requires installed NNG development files.
* A complete `vendored/elfutils` builds libelf in the build tree. The supplied
  snapshot lacks `lib/`, so configuration selects installed elfutils/libelf and
  reports that choice. `TERMBOX_VENDORED_ELFUTILS=ON` requires the complete snapshot.
  elfutils validates ELF structure; the C compiler/linker and Termscript produce
  executable machine code.
* OpenSSL supplies bundle digests; the existing DOMBuild services supply archive
  snapshot/extraction and FUSE environment integration.
* Termlib needs its documented font/text libraries (Fontconfig, FreeType,
  HarfBuzz, FriBidi, utf8proc), with X11 for separate windows.

Set `TERMBOX_BUILD_FRONTENDS=OFF` to use separately installed `termscript` and
`libsh`. CMake settings `TERMBOX_TERMSCRIPT`, `TERMBOX_SHELL`, and
`TERMBOX_FONT_DIR` choose executable/font locations. Runtime environment
overrides are described below.

## Compile and launch

```sh
export TERMBOX_DIRECTORY="$HOME/.local/share/termbox"
dombuildctl env create dev --store "$HOME/.dombuild"
# Install packages into dev using the normal env install/fetch commands.
termboxctl compile dev workbench --store "$HOME/.dombuild" --backend vm
termbox-server   # keep in the foreground, a supervisor, or a user service
```

`termboxctl compile` snapshots the environment into a private staging directory,
builds the ELFs, publishes one bundle, and discards the staging copy. A failed
compile leaves the catalogue unchanged.

In another terminal:

```sh
termboxctl list
termboxctl launch workbench                 # current terminal: default
termboxctl launch workbench --inline        # explicit current-terminal mode
TERMBOX_FONT='JetBrains Mono' termboxctl launch workbench --window
```

Run the server in the foreground, in a supervisor, or install
`share/termbox/TermboxServer.service` as a **user** service (adjust `ExecStart`
for a non-default prefix). The server must be running when a session launches.
A full round trip from installed artifacts:

```sh
dombuildctl env create prod --store "$HOME/.dombuild"
termboxctl compile prod shop --store "$HOME/.dombuild" --backend native
termboxctl launch shop
```

`termboxctl compile ENV NAME --backend vm|c|native` chooses:

| Backend | Embedded frontend | Runtime requirement |
|---|---|---|
| `vm` (default) | Termscript source | Termscript driver + companions |
| `c` | ELF produced by Termscript's C AOT backend | Linked shared dependencies |
| `native` | ELF produced through QBE native code generation | Linked shared dependencies |

`--backend native` fails explicitly when the build lacks Termscript's native
backend (`-DTERMSCRIPT_NATIVE=OFF`, or a non-Linux x86-64 host).

Every bundle includes both inline and window frontends. A C/native compile
failure publishes no catalogue entry. `dombuildctl env termbox ENV NAME
--backend c` exposes the same operation through `venvfs/compile_termbox.c`.

The default ELF directory is `/var/termbox`; use `--directory DIR` or
`TERMBOX_DIRECTORY` for a user-writable catalogue. Names are immutable and limited
to 127 ASCII letters, digits, dots, underscores and hyphens (`.` and `..` are
invalid). Compile a new name for a new snapshot, and retire obsolete ones with:

```sh
termboxctl remove workbench
```

`remove` deletes the catalogue entry first and then unlinks the ELF, so a crash
leaves at most an unreferenced file. It is irreversible; recompile to restore.
Resolution additionally requires the entry's path to be a direct child of the
catalogue directory that is a regular file with the owner-execute bit set, so a
relocated or edited catalogue cannot redirect a launch to another executable.

Inline mode inherits the current terminal and does not open a display, making it
the default for WSL and terminal-only sessions. Window mode creates a Termlib X11
compositor with its PTY/VT renderer, keyboard input and resize handling; display
failure is reported. These are Linux ELF files: an MSYS terminal needs a Linux
execution layer such as WSL; this build does not produce native Windows PE files.

## Instance IPC

```sh
termboxctl instances
termboxctl send workbench-12345 'build completed'
termboxctl receive workbench-12345
# Inside a Termbox:
termboxctl receive "$TERMBOX_INSTANCE"
termboxctl send otherbox-23456 'reply from this session'
```

NNG request/reply uses a per-user Unix socket under
`$XDG_RUNTIME_DIR/termbox` (fallback `/tmp/termbox-UID`, mode 0700).
`TERMBOX_ENDPOINT=ipc:///absolute/path` selects another local endpoint; the path
must be absolute. NNG unlinks a stale socket path before binding, so the server
takes an exclusive `flock` on `<socket>.lock` and a second server on the same
endpoint fails instead of silently splitting clients.

Instances register as `NAME-PID`, heartbeat every two seconds, and unregister on
normal exit. Entries expire after 15 seconds without a heartbeat; the next
request removes expired entries. Sessions re-register after a server restart.
The CLI accepts `--` before opaque message arguments that start with a dash.

Mailboxes carry opaque text, never executable commands. `receive` removes one
message; empty mailboxes return `OK`. The same user can address any instance on
their endpoint. Limits: 64 instances, 64 messages per instance, 8 KiB/message,
16 KiB wire frames, one-second send/receive deadlines. Delivery is transient;
a timeout does not establish whether a request was processed. Server restart
discards mailboxes. Replies start with `OK` or `ERR`.

## Bundle and session semantics

* The snapshot comes from the same materialized root exposed by venvfs/FUSE.
  Compilation does not require mounting FUSE. Coordinate compilation with package
  installs if a consistent application-level snapshot is required.
* A bundle is the runtime ELF followed by the root archive, inline frontend,
  window frontend, and a 200-byte `TRMBOX01` trailer. The trailer stores explicit
  little-endian lengths, name, backend and a SHA-256 digest covering payloads and
  trailer metadata. Each payload is bounded to 4 GiB. Digests detect corruption;
  they are not signatures.
* Each launch verifies the payload and extracts it into its own private session
  directory. Session writes are ephemeral and removed at exit. The source
  environment is not needed after compilation. Runtime extraction uses the
  existing archive validator, which rejects links and path traversal.
* The environment root becomes the working directory and its `bin/` is prepended
  to `PATH`. This is an environment filesystem, not a chroot or container boundary.
* The ELF is a bundled environment, not a statically linked OS image. It needs
  matching host shared libraries and libshell; VM bundles also need Termscript.
* Publication uses no-replace hard linking and a serialized LMDB transaction.
  A crash between the file publication and database commit may leave an
  unregistered ELF; it is never automatically overwritten or launched by name.
* The catalogue directory must be owned by the calling user and must not be
  group/world writable; otherwise every catalogue operation is refused.
* The bundle must begin with ELF magic. A non-ELF prefix is rejected before any
  trailer offset is trusted. Digests detect corruption only, never authenticity.
* Sessions that are killed before cleanup can leave a `termbox-session-*`
  directory under `$TMPDIR`; these are private, unused, and safe to delete.
* Fontconfig scans `vendored/free-programming-fonts` in window mode. Inline mode
  uses the host terminal's font. `TERMBOX_FONTS` overrides the font directory,
  `TERMBOX_FONT` selects a Fontconfig pattern. Keep font licences with deployed fonts.

Environment overrides: `TERMBOX_RUNTIME` (compile-time runtime ELF),
`TERMBOX_SCRIPTS` (frontend source directory), `TERMBOX_TERMSCRIPT`,
`TERMBOX_SHELL` (single executable, not a command string), `TERMBOX_FONTS`,
`TERMBOX_FONT`, `TERMBOX_DIRECTORY`, `TERMBOX_ENDPOINT`. Sessions export
`TERMBOX_INSTANCE`, `TERMBOX_NAME`, `VENVFS_ROOT`, and `DOMBUILD_ENV`.

`termbox`, `termscript` and `libsh` defaults are resolved relative to the running
executable (or `PATH` for bare names), so a relocated or non-default install
prefix works without rebuilding. `cmake --install` places the runtime ELF in
`libexec/termbox` and the frontends in `share/termbox`.

For build-tree use, set `TERMBOX_RUNTIME=.../termbox/termbox`,
`TERMBOX_TERMSCRIPT=.../bin/termscript`,
`TERMBOX_SHELL=.../termbox/libshell/cli/libsh`, and `TERMBOX_SCRIPTS` to this directory.

## Tests

```sh
python3 termbox/tests/integration.py --build build-termbox --source termbox --native
```

The integration test uses real Termscript VM/C/QBE backends, ELF execution,
libshell, LMDB and NNG. It checks snapshot independence, immutable publication,
invalid arguments, payload/metadata corruption, headless window failure,
bidirectional mailboxes, capacity limits and session cleanup. It also covers
`std.env` behavior, controlling-TTY job control with termios restoration, the
single-writer endpoint lock, catalogue resolution against a missing, truncated,
non-executable or replaced ELF, `remove` semantics, catalogue immutability after
failed compiles, option/argument rejection, and non-`ipc://` or relative
endpoints. Omit `--native` when native compilation is disabled. It is also
registered with CTest when `DOMBUILD_BUILD_TESTS` and `TERMBOX_BUILD_FRONTENDS`
are enabled.

Verified configuration matrix in this checkout: default (vm, c, native) and
`-DTERMSCRIPT_NATIVE=OFF` (vm, c), each with the full CTest suite, plus a clean
`cmake --install` round trip driven only by installed artifacts with no
`TERMBOX_*` overrides. cppcheck reports no findings on the C and C++ sources.

Sanitizer validation:

```sh
cmake -S . -B build-termbox-asan -DDOMBUILD_WITH_TERMBOX=ON -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_FLAGS=-fsanitize=address,undefined -DCMAKE_CXX_FLAGS=-fsanitize=address,undefined \
  -DCMAKE_EXE_LINKER_FLAGS=-fsanitize=address,undefined
```
