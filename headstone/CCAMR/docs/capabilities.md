# Host libraries, capabilities and the collector (task-5)

Status: **host half of completion phase 5 plus runtime GC wiring**, honest about
everything that is missing. Everything here is header-only and needs only
`include/ccamr` plus the C++17 standard library.

Headers:

| Header | Contents |
| --- | --- |
| `host_policy.hpp` | `HostPolicy` builder/projection, `require_*` checks, open-file accounting |
| `stdlib_io.hpp` | `io.*` core, real file userdata handles, bounded reads/writes |
| `methods.hpp` | file-handle userdata layout, metatable builder, cleanup hook |
| `stdlib_os.hpp` | `os.*` with one capability check per facility |
| `stdlib_package.hpp` | `package.searchpath`, `require`, `package.loadlib` (denies) |
| `stdlib_coroutine.hpp` | `coroutine.*` over the frozen VM seams (full result lists) |
| `stdlib_debug.hpp` | `debug.traceback` subset, `debug.getinfo` behind the table seam |
| `gc.hpp` / `vm.hpp` | `gc_control`, automatic table barriers, rooted frames, `collectgarbage` |

## One capability authority

`State::HostCapabilities` is the **single authority**. Every check in
`host_policy.hpp` reads it, and `HostPolicy` is only a builder/projection:

| `HostCapabilities` field | `HostPolicy` field | What it gates | Default |
| --- | --- | --- | --- |
| `io` | `allow_io` | the whole `io` library, `os.tmpname` | `false` |
| `filesystem` | derived (`read_roots`/`write_roots` non-empty) | informational projection only | `false` |
| `process` | `allow_process` | `os.execute`, `os.exit` (then still refused: hermetic) | `false` |
| `env` | `allow_env` | `os.getenv` | `false` |
| `clock` | `allow_clock` | `os.clock`, `os.date`, `os.time`, `os.difftime` | `false` |
| `modules` | `allow_modules` | `require`, `package.searchpath` | `false` |
| `native_modules` | `allow_native_modules` | `package.loadlib`, cpath search (loader still absent) | `false` |
| `network` | — | reserved; nothing implements it | `false` |
| `read_roots` | `read_roots` | allowed read prefixes (lexical, component-wise) | empty |
| `write_roots` | `write_roots` | allowed write prefixes | empty |
| `max_open_files` | `max_open_files` | open `io` handles per state | `8` |
| `max_bytes` | `max_bytes` | one read/write/module source, and `*a` | `1 MiB` |

```cpp
ccamr::StateOptions options;
options.capabilities = ccamr::stdlib::HostPolicy::development("/tmp/work")
                           .to_capabilities();      // the only way in
ccamr::Value v = ccamr::run(source, options);
```

- `install_host_policy(state, policy)` is now exactly
  `state.set_capabilities(policy.to_capabilities())`; it cannot fail and cannot
  diverge from enforcement. `host_policy_of(state)` is the inverse projection.
- `State::permits(HostCapability)` reports the same record (`HostCapability`
  gained `env`, `clock` and `modules` additively).
- The wave-1 registry records (`kPolicyFlags`, `kPolicyMaxBytes`, ...) are
  **retired**: they are no longer read or written. Only `kPolicyOpenCount`
  remains, as runtime accounting rather than policy.
- `host_policy_installed` is always true and `require_host_policy` is a no-op,
  both kept for source compatibility. There is no "policy missing" state any
  more: capabilities default to deny-all.

Presets:

- `HostPolicy::sandboxed()` — every capability false, roots empty. This is the
  default: a plain `State` and `ccamr::run(source)` are sandboxed.
- `HostPolicy::development()` — io on, roots `{"."}`, environment/clock/module
  search on, process and native modules off, 16 files, 4 MiB.
- `HostPolicy::development(root)` — the same with both root lists set to
  `root`. A convenience profile, **not** a sandbox.

## Automatic registration

`ccamr::run`, `VM::execute` and `state_execute` install the complete standard
library through the shared `LibraryRegistry`:

```
base, math, string, utf8, table, io, os, package, coroutine, debug
```

`ccamr::stdlib::register_standard_libraries(state)` (declared in `state.hpp`,
defined in `vm.hpp`) is idempotent per state (marker record
`__ccamr.stdlib.installed`). Embedders that want control keep calling each
header's `register_library(state)`; a later automatic call adds nothing twice.
Capability checks still decide whether each host operation is allowed — being
registered never means being permitted.

Entry points:

```cpp
Value run(std::string_view source, Limits = {});          // sandboxed
Value run(std::string_view source, StateOptions options); // opt in explicitly
Value run(State& state, std::string_view source);         // caller-owned state
```

## Denial contract

Denials are `ccamr::StateError` (an `Error`) with `ErrorKind::unsupported` and
a stable message; the classification survives traceback collection:

```text
io.open: io capability denied by host policy
io.open: read denied by host policy: '<path>'
os.execute: process capability denied by host policy
os.getenv: environment capability denied by host policy
os.time: clock capability denied by host policy
require: module capability denied by host policy
package.loadlib: native module capability denied by host policy
```

`max_bytes`/`max_open_files` use `ErrorKind::limit` (the capability exists, the
request is too big). Open/seek/format misuse raises a plain `Error` (runtime),
matching Lua's `luaL_error` shape. Nothing is silently downgraded.
With I/O enabled, an `io.open` path outside the allowed roots returns
`nil, message, EACCES` without opening the path.

### The sandbox rule

**"No IO is available" is not a security sandbox.** A sandboxed state removes
this library's host access; it does not confine the process. Header code, C++
allocation, the caller's own file descriptors, and any other component in the
same address space remain reachable. Path checks are lexical: `..` is
normalised and components are compared, but symbolic links are not resolved and
the filesystem can change between the check and the operation (TOCTOU). Use
OS-level confinement (containers, seccomp, user namespaces, a separate process)
for untrusted code; treat capabilities as accident prevention, auditability and
deterministic testing.

## The collector in the normal runtime path

- `collectgarbage` is dispatched through the `__ccamr.gc.control` seam that the
  VM registers; the seam calls task-2's `gc_control` with the optional extra
  argument. Supported: `collect`, `step`, `count`, `stop`, `restart`,
  `isrunning`, `incremental`, `generational`, `setpause`, `setstepmul`, and the
  no-argument form (= `collect`). The two modes really switch the collector
  (`docs/gc.md` lists the tuning arguments); an unknown option raises Lua's
  `bad argument #1 to 'collectgarbage' (invalid option '<x>')`. A state with no
  running VM reports its allocation accounting for `count` and refuses the
  rest.
- The heap lives in the VM; `State` borrows it (`attach_gc_heap`/`gc_heap`), and
  `ccamr::gc_heap_of(State&)` (declared in `state.hpp`, defined in `vm.hpp`) is
  the ADL customization point for `gc_control`.
- Write barriers are automatic: the heap installs a `TableBarrier` on every
  table it owns, so `raw_set`, `metamethod_set` and the table algorithms shade
  children without the VM remembering. The VM's old explicit post-`raw_set`
  barrier calls are gone.
- Frame roots are registered as ranges through `GcRootScope`: slots, varargs,
  the closure and the open result list, for running frames and for suspended
  coroutine frames (which keep their ids across suspend/resume). Coroutine
  thread values and upvalue cells are individual roots. `GcLimits::max_root_ranges`
  was raised to `1 << 16` because one frame uses four ranges.

## `io`

Implemented and tested: `io.open` (`r`, `w`, `a`, `r+`, `w+`, `a+`, optional
`b`), `io.type`, `io.close`, `io.flush`, `io.seek`, `io.read`, `io.write`,
`io.input`, `io.output`, `io.tmpfile`, `io.lines`, real `setvbuf` for userdata
handles, and read formats `*l`, `*L`, `*a`, `*n` and byte counts with multiple
results. A failed `open` returns `nil, message, errno`; policy denial throws.
`io.popen` exists only to refuse explicitly.

### File userdata and methods

When the state has a running VM (the normal `ccamr::run`/`state_execute` path),
`io.open` returns a **full userdata** (`type(f) == "userdata"`) whose inline
payload is one persistent C `FILE*`:

- the metatable provides `read`, `write`, `seek`, `close`, `flush`, `lines`,
  `setvbuf`, `__tostring`, `__gc` and `__close`;
- `__index` points at the metatable itself, so `f:read(...)` and
  `f.read(f, ...)` are the same call;
- `__gc` and `__close` close silently and idempotently; an explicit second
  `f:close()` and any use after close raise `attempt to use a closed file`;
- `tostring(f)` invokes the file's `__tostring` hook (`file (0x...)` or
  `file (closed)`);
- `io.type(f)` reports `"file"` or `"closed file"`; non-handles return `nil`.

`io.lines([filename, ...formats])` and `f:lines(...)` return a real iterator
function value plus the file userdata as the generic-for state. `io.lines`
with a filename also returns the handle as the 4th closing value, so `break`
runs `__close`. Formats are stored per handle in the state registry.

`io.stdin`, `io.stdout`, and `io.stderr` are userdata sharing the file
metatable. Each VM roots its own default input and output handles, initially
`io.stdin` and `io.stdout`. Reassigning the public fields does not redirect
these defaults. `f:close()` on a standard stream returns `nil, "cannot close
standard file"`; the VM never closes a borrowed stream.

### Compatibility path (no VM)

A bare `State` used through `stdlib::io::dispatch` has no heap and no globals,
so it cannot allocate userdata or publish method values. There the historical
per-state registry records (`"file:<id>"`, tombstone on close) are preserved so
existing embedding code and `tests/host_test.cpp` keep working. This is a
documented compatibility shim, not a second handle model: any execution through
the VM uses userdata.

### Resource governance

Handles are heap objects. `__gc` closes an unreferenced regular file, and the
`UserdataObject` destructor carries a cleanup hook that closes the descriptor
even if a heap is torn down without a collection (for example VM destruction
between `collectgarbage` calls). Open handles are counted by
`max_open_files` and released on every close path.

Honest limits:

- `io.lines` iterators use a native function value plus the file userdata; they
  do not create a Lua closure, so they cannot capture arbitrary caller data.
- `io.setvbuf` really calls `setvbuf` for userdata handles; the compatibility
  string path has no persistent stream to tune.
- `io.popen` is refused with `ErrorKind::unsupported` even when the process
  capability is on: this hermetic header-only runtime never starts a
  subprocess. `os.execute`/`os.exit` remain refused for the same reason.
- Reading `io.stdin` requires both the I/O capability and an explicit
  `chunk_stdin` stream supplied by the embedder.
- The last loop-local handle may stay in a live frame slot until the frame is
  released, so a `collectgarbage` inside the same chunk can leave one handle
  for the collector's next cycle. That is ordinary reachability, not a leak.

## `os`

| Function | Capability | Status |
| --- | --- | --- |
| `os.clock`, `os.time`, `os.date`, `os.difftime` | clock | host clock and calendar; `os.date("*t")` / `os.date("!*t")` return local / UTC fields; `os.time(table)` converts local calendar fields and writes their normalized values back |
| `os.getenv` | env | `nil` when unset; names with `=` rejected |
| `os.remove`, `os.tmpname` | io + write root | `true` / `nil, message`; deterministic free name |
| `os.rename` | write roots for both paths | `true` / `nil, message` |
| `os.setlocale` | — | reports `"C"`; unavailable locales return `nil`, with no process locale change |
| `os.execute`, `os.exit` | process | capability gate, then **always refused**: hermetic |

## `package` and `require`

- `package.searchpath(name, path, sep, rep)` filters templates by the read
  roots **before** any existence probe; missing entries return `nil, message`.
- `require(name)` consults its cache, then calls `package.searchers` in order.
  Custom searchers can supply a loader and its loader data or report a miss.
  The default preload and source searchers consult the preload registry
  and `package.path`; source modules honor capabilities and limits.
- `load` takes a text string or reader. `loadfile` and `dofile` read regular
  files under the I/O capability and read roots. An omitted or nil filename
  reads `HostPolicy::chunk_stdin` (also available on `HostCapabilities`) with
  I/O enabled. The host owns the stream and must keep it open while configured.
  No process stdin is implicitly available; `io.input` does not redirect chunk loading.
- `package.loadlib(libname, funcname)` exists only to deny: capability first,
  then "no dynamic loader". Native C modules are never loaded.
- The VM publishes `package.loaded` and `package.preload` as rooted Lua tables.

## `coroutine`

`resume`/`yield` call the frozen seams `coroutine_resume`/`coroutine_yield`
declared in `state.hpp` and defined by `vm.hpp`. `create`, `status`, `running`,
`close`, `isyieldable` and `wrap` use the optional per-state seams
`__ccamr.coroutine.*`. `isyieldable` takes Lua 5.4's optional thread argument:
no argument asks about the caller, every present argument must be a thread
(`nil` raises `thread expected, got nil`), a fresh, suspended or dead coroutine
reports yieldable, the main thread never does, and a running coroutine is
blocked only while a native callback sits under the yield point. All functions
register a multi-result entry, and
`resume`, `running` and `close` use the multi-result seams, so every yielded and
returned value crosses the native ABI (`local ok, a, b = coroutine.resume(co)`
receives the full list) and `close` can return `false, error`. `wrap` asks the VM
for a callable wrapper that forwards all arguments and results and propagates
the exact error value. A thread value that no VM produced is rejected by the
seams, not guessed at.

## `debug`

- `debug.traceback` returns the message plus `stack traceback:`; frame text
  comes from `__ccamr.debug.frames` (absent = says so explicitly).
- `debug.getinfo([thread,] f [, what])` keeps Lua 5.4's protocol: level 0 is the
  running C function, the retained Lua frames follow innermost first, a real C
  call owns one level while a metamethod the interpreter invokes keeps the
  caller's level, and a level past the outermost frame is `nil`. The default
  `what` is `"flnStur"`; `S`, `l`, `u`, `n`, `f`, `t`, `L` and `r` select the
  reference field sets, `activelines` comes from the retained instruction spans
  plus the closing `end` line, and invalid letters or subjects raise Lua's
  argument errors. The table is built through the table seams and the fields come
  from `__ccamr.debug.getinfo`; without a VM it raises `unsupported`. A thread
  argument describes a function subject on any thread, but a non-running
  coroutine's levels are refused rather than renumbered. `istailcall` is set
  when a Lua callee replaces its caller.
- `debug.getupvalue`, `setupvalue`, `upvalueid` and `upvaluejoin` are forwarded
  to the attached VM through the `__ccamr.debug.upvalues` seam; without a VM
  they raise `unsupported`.
- `debug.sethook([thread,] fn, mask [, count])` installs call, return, line
  and/or count hooks. `debug.gethook` reports the function, canonical `crl`
  mask and count, or one nil when disabled. Hook functions live in the Lua
  registry's weak-key thread table; callbacks suppress recursive delivery on
  their thread and run within the instruction budget. Count intervals measure
  CCAMR instructions; their timing need not match PUC opcodes. Lua `TAILCALL`
  instructions entering a Lua function produce tail-call events. A yielding
  `coroutine.yield` call reports its return event when the coroutine resumes.
  Other paths such as resumable protected calls do not yet model every C
  call frame. `debug.debug` is not provided.
- `debug.getlocal` and `setlocal` inspect named frame slots and varargs;
  the function form of `getlocal` returns parameter names. Temporary slots
  use CCAMR's register layout. Call/return hooks expose transferred values
  via `debug.getinfo(2, "r")` and the corresponding local indices.
- `debug.getregistry()` returns a per-VM Lua table containing the main thread,
  globals, loaded/preloaded modules, and hook table. Embedder capability
  settings remain in the separate host `State`.
- `debug.getmetatable` and `debug.setmetatable` access the actual metatable,
  even when `__metatable` protects it from the base library. Userdata created
  by CCAMR have no user-value slots; the debug accessors report absent slots.

## Limits and determinism

- `max_bytes` caps each read/write/module source and `io.read("*a")`;
  `max_open_files` caps open handles. Both are `ErrorKind::limit`.
- `os.date` output is bounded (512 bytes), temp-name attempts (1000), package
  path strings (64 KiB).
- No global mutable state: capabilities, handles, counters, caches and defaults
  live in one `State`. Search results are deterministic (first matching
  template wins; no directory iteration).

## Verification

`tests/io_userdata_test.cpp` covers the real-handle path through
`state_execute`: open/write/seek/read round trips with both method spellings,
exact `*n` scanning (including hex, fractional and exponent forms), `io.lines`
with formats and with `break`, `io.type`, double close, use-after-close,
per-state `io.input`/`io.output`, `<close>` through `__close`, `__gc` closing
unreferenced handles, denied capabilities, and 200-handle open/close churn
(also run under ASan/UBSan).

`tests/host_test.cpp` covers, through both the library API and `ccamr::run`:

- sandboxed `run()` denying `io.open`, `os.execute`, `os.getenv`, `os.time` and
  `package.loadlib` with the documented `StateError` kind and message;
- a `development(root)` policy really writing and reading a temp file, plus the
  capability record alone (no `install_host_policy`) enabling io;
- `collectgarbage('count')`/`'step'`/`'stop'`/`'restart'`/no-argument and the
  `incremental` -> `generational` mode switch returning the previous mode;
- a table mutated after `collectgarbage('collect')` keeping both its old and
  new values alive;
- real coroutine create/resume/yield through `run()`, including the yielded
  value crossing the native ABI;
- the direct per-capability denials, `max_bytes`/`max_open_files` limits,
  failed-open tuples, seek/read round trips, `package.searchpath`/`require`,
  `os.rename`/`remove`/`tmpname`, and debug traceback/getinfo limits.

```sh
g++ -std=c++17 -Iinclude -Wall -Wextra -Wpedantic -Werror \
    tests/host_test.cpp -o /tmp/host_test && /tmp/host_test
# host tests passed

g++ -std=c++17 -Iinclude -Wall -Wextra -Wpedantic -Werror \
    tests/io_userdata_test.cpp -o /tmp/io_userdata_test && /tmp/io_userdata_test
# io userdata tests passed

g++ -std=c++17 -Iinclude -Wall -Wextra -Wpedantic -Werror \
    -fsanitize=address,undefined -fno-omit-frame-pointer -g \
    tests/io_userdata_test.cpp -o /tmp/io_userdata_test_asan \
    && ASAN_OPTIONS=detect_leaks=1:abort_on_error=1 /tmp/io_userdata_test_asan
# io userdata tests passed
```

## Not done (explicit, never silent)

- `io.popen`, subprocess execution, process exit (refused, never emulated).
- Native C module loading, subprocess execution, process exit.
- Generational/incremental GC tuning that matches Lua's schedule, and
  concurrent GC: both modes exist, but ages, work units and adaptive fallback
  are CCAMR's.
- Full non-running stack inspection and PUC-compatible temporary register layout.
- Coroutine coercion of arbitrary values.
