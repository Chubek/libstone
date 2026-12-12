# Tilly

Tilly programs import named libraries and combine their qualified forms. The
first pass provides a generated frontend, module and symbol-pack resolution,
procedure checking, PEG elaboration, and a runner for the markup-processing
subset used in `examples/MD2HTML.tly`.

## Build and try it

From this directory, with Perl, Make, LibYAML development headers and library
(`libyaml-dev` on Debian/Ubuntu), a C11 compiler and a C++20 compiler:

```sh
make -j4
make test
printf '# Hello\n' > heading.md
build/tilly check examples/Heading.tly
build/tilly run examples/Heading.tly heading heading.md
# <h1>Hello</h1>
build/tilly run examples/MD2HTML.tly parseMarkdown heading.md
```

A standalone CMake build is also configured here. From the repository root,
select Tilly with `-DLIBSTONE_BUILD_TILLY=ON`; set
`-DLIBSTONE_BUILD_COMPONENTS=OFF` for a Tilly-only build.

## Marble project and package manager

`tilly marble` initializes projects, resolves and locks local packages, and runs
a project's Tilly entrypoint. Marble reads TOML, YAML, or JSON manifests. See
[Marble](Marble.md) for the schema, examples, and command reference.

## Pipeline

1. The repository's Aurocks and ASDL Perl generators compile `Tilly.g` and
   `Tilly.asdl` into C. The parser constructs an arena-owned form tree. Each
   form retains its source byte offset, qualified name, argument text, raw
   payload and child forms. Both generators run at build time.
2. The executable embeds the checked-in Lua modules and the rewritten engine
   (`src/engine.lua`). The engine is not a language evaluator: it reads the
   form forest through the Tilly SDK, resolves every `Ns:Op` against the SDK
   directive registry, and hands resolved forms to the library handlers.
   The SDK (`include/tilly/`, documented in `include/tilly/SDK.md`) owns the
   frontend, loader, directives, scopes, intrinsics, FFI, diagnostics
   and run budgets. The previous `src/pass.lua` driver is gone. A normal build
   checks the bundled libraries against the Markdown example. The logical
   prefix `symbols.literals` maps to the `symbols/` directory. Add a new
   bundled module to both build manifests.
3. `check` resolves aliases in declaration order, decodes named arguments
   through the imported symbol packs, checks procedure bindings, and compiles
   each static PEG definition. It does not open input documents.
4. `run` calls a named procedure once per file with fresh local bindings. The
   compiled PEG is reused across calls. Named helper rules carry capture
   boundaries through the PEG recognizer. Semantic actions reconstruct
   values from successful postorder captures and construct a markup
   tree. The runner writes its HTML representation to standard output.
   Diagnostics go to standard error. Invalid programs and failed runs exit 1;
   invalid CLI usage exits 2.

## SDK and embedding

The C ABI under `include/tilly/` turns a Tilly program into a sequence of
library calls. `tilly_sdk_create()` wires the frontend, loader, directive
registry, environments, intrinsics and executor; embedders can
also use each subsystem alone. See `include/tilly/SDK.md` for the ownership
rules, a minimal embedding example, and a directive handler.

The SDK unit tests are standalone and run with `make test` (or
`tests/sdk/run.sh build/tilly .`). The coordination record for the eight-worker
implementation wave lives in `/dev/shm/tilly-expand` and is produced by
`tools/blotter.py`.

## First-pass language

The public examples are the supported language fixtures. Procedures take one
String path and return a markup Document. They support local bindings, UTF-8
file reads (bytes are preserved), static grammar definitions, full-input
parsing, a failure guard with Raise, and Return. The markup library implements
the constructors used by the Markdown example. The example is a small
Markdown dialect.

PEG operations include ordered choice, sequence, reference, bounded or
unbounded repetition, negative lookahead, byte literals, captures, until, any
byte and end of input. Regex supports sequences of byte classes and escaped
CR/LF/TAB with optional `?`, `+`, or `*` suffixes. Bounds are limited to 256.
Markup actions can use a bound value or a heading level computed with
`Length(binding)`. Leaf payloads currently exclude literal braces. The string
pack accepts double-quoted strings without embedded quotes. Source comments
begin with `--` or `# ` outside raw payloads.

The first pass uses bundled imports, fixed procedure statement shapes and
the documented constructors. General user-defined libraries, inheritance,
arbitrary procedure expressions, and independently persisted CCAMR bytecode
are future extensions. Host file access is for trusted local programs.

## Expressions and systems programming

The prelude provides `G`, `Expr` and `SExpr`. Run top-level forms with
`build/tilly run PROGRAM`. Each top-level value is printed in source order.
When a procedure is selected, it runs after the top-level forms. Procedures
can return `String`, `Number` or `Boolean` with a bound value or a nested
expression, and keep the existing markup-document return path.

```text
Expr:Eval{1 + 2 * 3};
Expr:Eval(notation: polish){+ 2 1};
SExpr:Parse{(hello (from tilly))};
SExpr:Eval{(+ 2 (* 3 4))};
G:SystemCall{getpid};
G:Exec{printf '%s\n' 'one argument'};
G:System{printf '%s\n' hello | wc -l};
```

`Expr:Eval` supports decimal numbers, parentheses and arithmetic with
`+`, `-`, `*`, `/` and `%`. Infix supports unary signs. Polish uses
binary operators and accepts signed numeric literals. `SExpr:Parse` and
`SExpr:Render` parse a single form and return its canonical text.
`SExpr:Eval` evaluates arithmetic S-expressions in Polish notation.

| Form or library | Behavior |
|---|---|
| `G:SystemCall` | Dispatch by name to `getpid`, `getppid`, `getuid`, `open`, `read`, `write` or `close`. For example, `G:SystemCall(name: write, fd: 1){hello}`. |
| `G:Exec` | Spawn a program found via PATH, inherit standard streams and wait. The payload is an argument list with single and double quotes and backslash escaping. |
| `G:System` | Run the payload through the host's shell and wait. |
| `G:LoadLib(name: Lib){./example.so}` | Load a native shared library with local symbol visibility. The optional name binds its numeric handle in the current scope. |
| `std.system.process` | `Pid`, `ParentPid`, `Uid`, `Exec` and `System`. |
| `std.system.fd` | `Open{path}` opens read-only, `Read(fd: fd, count: 32)` returns bytes, `Write(fd: 1){text}` returns the number of bytes written, and `Close(fd: fd)` closes a descriptor owned by Tilly. |
| `std.system.env` | `Get{NAME}` reads the environment and accepts an optional `default` string. |
| `std.system.dynamic` | `HasSymbol(library: Lib){symbol}` checks a loaded library for a symbol. |

The POSIX forms run only under `run`. `check` validates the program and
its static expressions without spawning commands, opening their input files,
or loading native libraries. Process forms return the child's exit status as an
integer (128 plus the signal number for signal termination). The Tilly CLI
itself reports success when evaluation completes. Native calls surface host
errors as diagnostics. Descriptor reads and writes are single operations and
may be short. Shared library support covers loading and symbol lookup.

## Closures

Import `std.imperative.closure` explicitly. A closure's final body expression
is its result. The optional comma-separated `captures` and `params` lists
declare its lexical bindings; no globals or whole caller environment are
implicitly captured.

```text
G:Import(C){std.imperative.closure};

Proc:Define(name: make_reader) {
  Proc:Param(name: text, type: String);
  Proc:Returns(type: Closure);
  Proc:Return {
    C:Make(captures: "text") { C:Get{text}; };
  };
};

Proc:Define(name: read_back) {
  Proc:Param(name: text, type: String);
  Proc:Returns(type: String);
  Proc:Let(name: reader) { Proc:Call(make_reader) { C:Get{text}; }; };
  Proc:Return { C:Call(name: reader); };
};
```

- `C:Get{name}` reads the current value of a visible lexical binding.
  `C:Set(name: name){expression}` updates a scalar binding with a new value
  of the same type. A mutation is visible to sibling closures capturing it.
- `C:Call(name: reader)` invokes a bound closure. Supply positional arguments
  as nested expressions. Procedures can pass and return `Closure` values
  internally; the CLI only accepts and prints its usual non-closure values.
- Captures initially refer to a live procedure or closure activation slot.
  On normal return, only captures reachable through a returned closure and
  owned by the closing activation are promoted. Sibling closures share one
  box per promoted binding; any slot owned by a still-live activation stays
  borrowed. Discarding a local closure or unwinding a failed call does not box
  its captures.
- This version supports scalar and closure captures, nested closures, and
  escape through a direct return (including closures captured by that
  return). It does not hand closures to the C ABI, FFI, or arbitrary containers,
  and does not transfer resource ownership through a capture.

See `examples/Closures.tly` for local calls, returned closures, shared
mutation, and passing closures as parameters.

## Web applications

Tilly binds its own HTTP/1.1 TCP socket. The example serves an HTML page,
its CSS, a health route, and a JSON endpoint through the same listener.

```sh
make -j4
build/tilly check examples/Website.tly
build/tilly run examples/Website.tly
```

With the foreground listener running:

```sh
curl http://127.0.0.1:8080/
curl -H 'Content-Type: text/plain' --data 'Hello' http://127.0.0.1:8080/api/echo
```

To detach the example, stop the foreground listener and start it in daemon mode:

```sh
pid=$(build/tilly daemon examples/Website.tly website.log)
curl http://127.0.0.1:8080/health
kill -TERM "$pid"
```

The daemon command prints the PID after the listener binds and the child
redirects standard output and error to the append-only log. The daemon
keeps the working directory from launch, so relative static roots and log
paths use that directory. A supervisor can run `tilly run` in the
foreground instead. A reverse proxy can terminate TLS and forward to
`http://127.0.0.1:8080`. Use a numeric IPv4 `host` to choose another bind address.

| Library | Forms |
|---|---|
| `std.web.http` | `Serve(host: ..., port: ...)` contains one optional `Static{directory}` and any number of `Route` forms up to 256. |
| `std.web.html` | `Escape{text}` or `Escape(from: binding)` escapes HTML text and quoted-attribute characters. |
| `std.web.json` | `String{text}` or `String(from: binding)` returns one serialized JSON string. |

A route matches an exact path and method. The method defaults to GET and
the status to 200. `type` sets the response Content-Type. Supply inline
response bytes or a named `handler` procedure returning String or Document.
A handler can take one String parameter. It receives the request body by
default, or the path and query when the route sets `input: target`.
GET routes also handle HEAD unless an explicit HEAD route exists.

Static serving handles GET and HEAD, serves `index.html` for directory
paths ending in a slash, and uses extension-based content types. It runs
after explicit routes and opens files relative to the configured directory
descriptor. The server rejects traversal, hidden path components, and
symlinks below that root.

This server uses one request per connection. It runs up to 16 concurrent
POSIX workers with a 10-second limit per connection. Workers inherit the
checked program and start each request with the original Tilly state.
Changes to in-memory state are local to the request. The implementation
supports request bodies up to 1 MiB and static files up to 16 MiB. The
listener uses plain HTTP, with TLS available through a reverse proxy.
`make test` runs the web integration tests with Python 3.

## Calls, environments and symbols

`Proc:Call(identity){42}` invokes a named procedure. Comma-separated literal
or caller binding arguments and sequences of nested expression forms are
accepted. A procedure can declare multiple ordered parameters. See
`examples/Environment.tly` for executable examples.

The prelude's Env library manages named slot tables. Create selects the global
parent by default. Use `inherit: system` for process environment lookup.
Isolation copies a managed parent. A stack environment belongs to the current
call frame and requires a positive size measured in slots. The optional
`name` names the environment (default `local`). Constructor forms run with
the new environment selected. An optional nested `Env:OnError` handles
constructor failure after the new environment is removed.

Let defaults to an immutable slot. With `eval: false`, its initializer runs
on first read and the result is cached. Copy writes to a mutable destination
or creates one. Boxify and cell slots use managed storage; shallow copies
share this storage, deep copies clone it. Borrow creates shared or exclusive
aliases. Stack-environment borrows are released on procedure exit. GetPointer
accepts an optional `source`; omitting it takes the address of the previous
destination binding. DerefPointer reads the referent. Nested forms in either
pointer operation run on failure. Pointers are managed slot references.

Register aliases address a virtual x86 general-purpose register bank. Explicit
word sizes are 8, 16, 32 and 64 bits, with 32 as the default. Writes replace
the selected low bits. Architectural AL is 8 bits and AX is 16. Use
`G:Symbol(name: Dimension, pattern: "%d+em")` to register a full-token Lua
pattern. Matching symbols retain their spelling.

## File declarations

Every source file begins with exactly one `G:Declare`. Comments and
whitespace may precede it. Existing programs need the five-line header
shown in `examples/Heading.tly`. Programs that use daemon mode also
set `daemonizable: true`.

| Declaration | Contents | Inspection |
|---|---|---|
| `G:Declare(Module){foo.bar.buzz}` | Named module with ordinary Tilly definitions | Check definitions and print module identity |
| `G:Declare(Interface as Intf){foo.bar.buzz}` | Environment and package declarations qualified by the alias (default Intf) | Print qualified environment, symbol, type, package and module entries |
| `G:Declare(Program, type: CLI, specs: YAML){...}` | A program manifest and executable Tilly forms | Print the validated manifest as JSON |

Use `tilly check FILE` for all three kinds and `tilly inspect FILE` to see
their declarations. Modules and interfaces are declaration units. Cross-file
linking is a separate facility. The interface package directory is a literal
path expression such as `$ROOT/foo`.

LibYAML reads the manifest. Valijson checks the embedded
`schemas/CLISpecs.schema.json@v1` schema, including scalar types, unknown
fields, and the shapes of CLI, sandbox and cron entries. The schema also
covers version, license, description, authors, dependencies, environment,
working directory, arguments and usage metadata. External constructor
descriptors remain strings in the inspected manifest. Checking a manifest
does not launch its handlers, sandbox wrapper or cron scripts. A program
declaring a sandbox requires an external sandbox runner before execution
support can be enabled. See `examples/Manifest.tly` and `examples/Package.tly`.

## Meta-variable directives

```text
%{$Foo=bar}
%{$Output=`printf '%s\n' from-stdout`}
%{$Other=`printf '%s\n' from-fd >&6`, sink=FD[6]}
%{$Saved=`printf '%s\n' from-file > report.txt`, sink=Path[report.txt]}

G:Declare(Program, type: CLI, specs: YAML)
{
  $schema: "CLISpecs.schema.json@v1"
  name: "MetaExample"
};
Meta:Foo;
```

`%{$Name=value}` defines a run-local String, read with the expression
`Meta:Name`. Names are case-sensitive; duplicates and built-in redefinitions
are errors. Declarations must be top-level. Put them before `G:Declare` for
readability; declarations placed later still initialize in source order before
any normal statement runs. Unquoted literal values have their outer
whitespace trimmed. Quote a literal to preserve it or to include braces. Use
`Meta:Name` as a form, for example nested in `Proc:Return`, not as textual
interpolation in a shell fragment or an argument.

Backtick-delimited fragments run under `/bin/sh -c`, with no input, during
`run` and `daemon` startup only. `check` and `inspect` validate the declarations
but never launch a fragment. A backslash can protect an embedded backtick from
the Tilly delimiter. Use foreground fragments in trusted Tilly programs:
commands run with the launcher's permissions and working directory.

- Default or `sink=STDOUT`: capture child descriptor 1.
- `sink=FD[n]`: connect the child's descriptor `n` (1–255) to capture.
  POSIX shell redirection to descriptor 6 is `>&6`. The available descriptor
  syntax for larger numbers depends on the shell.
- `sink=Path[p]`: read the named regular file after the fragment runs; the
  fragment is responsible for writing it. Relative paths resolve from `PWD`.
  This does not redirect child output or remove the file.

Uncaptured child output keeps its inherited destination. Captured bytes are
bounded by the SDK value budget, with trailing LF bytes removed. A nonzero
command exit is recorded rather than treated as a Tilly error; launch or
capture errors fail the run.

| Built-in | Value |
| --- | --- |
| `OS`, `Arch` | `uname` system and machine names |
| `UID`, `GID` | Real process user and group IDs |
| `UUID` | One UUID v4 per run, generated on first read |
| `ExitStat` | Last meta fragment, `G:Exec`, or `G:System` status; initially 0; signals use 128 + signal |
| `PWD`, `Home`, `Shell` | Working directory, `HOME` (empty if unset), and the meta shell `/bin/sh` |
| `ARGV`, `ARGC` | JSON array and count of procedure inputs, excluding the launcher, source path, and procedure selector |
| `ARGV(index: 1)` | One input by 1-based index |
| `Env`, `Env(name: "HOME")` | Environment as a JSON object, or one value (empty if unset); prefer named reads to avoid printing secrets |
| `CPUID` | x86 CPUID leaf 1 EAX signature, or -1 if unavailable |
| `FD` | Tilly CLI output descriptor: 1 for run, 2 for daemon; arbitrary SDK output sinks need not be descriptors |
| `FileName`, `DirName` | Basename and lexical directory of the Tilly source, not a procedure input |
| `Time` | Current Unix time in seconds |

All built-ins in the table are under the reserved `Meta` namespace, such as
`Meta:Time`. See `examples/MetaVariables.tly` for a runnable example.

## Imports, preludes and types

`G:Import(Storage as Stg){std.system.env}` binds the bundled module to
`Stg`. Unaliased imports keep their original spelling. The default prelude
provides Proc, Env, Type, Expr, SExpr and the boolean, string and integer
symbol packs. Set the comma-separated build option `TILLY_PRELUDES` in Make
or the CMake cache to select entries. An empty value selects only the core G
namespace. The pack names in this option are `booleans,string,integer`.
Explicit imports and symbol-pack declarations work in either configuration.

The type library is importable as `std.types.core`. See `examples/Types.tly`
for integer widths, encoded text, containers, callable signatures, code
chunks, named aliases, sums and products. Type declarations live in a separate
namespace. `Type:NewEnv(name: domain, inherits: global)` defines an inheriting
type environment. Use `env: domain` on Type:New, and `typeenv: domain` when
annotating a variable. Named references may resolve later in the same file.

Let, Copy, Borrow, GetPointer, Boxify and Register accept value type annotations.
For example, `Env:Let(name: count, storage: cell, type: Type:Int32){42}`.
Legacy `type: cell` still selects a storage kind. Annotations are optional.
Pointer and borrow annotations describe the referent. Register values use
the runtime's integer representation. Text descriptors retain their declared
encoding; runtime text uses UTF-8. Callable and code-chunk descriptors carry
signature and language metadata.

## Text and lexical paths

Import these libraries explicitly; neither adds prelude names:

```text
G:Import(Text){std.text.string};
G:Import(Path){std.io.path};

Text:Upper { Text:Trim{  café  }; };
Text:Contains(needle: "a.b"){literal a.b};
Path:Join(base: "book/chapters"){../index.md};
```

| Module | Operations |
| --- | --- |
| `std.text.string` | `Trim`, `Upper`, `Lower`, `ByteLength`, `StartsWith(needle: ...)`, `EndsWith(needle: ...)`, `Contains(needle: ...)` |
| `std.io.path` | `Normalize`, `Basename`, `Dirname`, `Extension`, `IsAbsolute`, `Join(base: ...)` |

Pass the input as literal body text, a single nested expression that returns a
String, or `from: local_name` with no body. `needle` and `base` are fixed
strings, not binding lookups. Predicates return booleans; `ByteLength` returns
the byte count. Case conversion and whitespace trimming are ASCII-only;
matching is literal, case-sensitive, and byte-oriented. An empty needle
matches any string.

Paths use POSIX separators. Normalization removes redundant separators and
`.`, resolves `..` lexically, preserves unresolved relative parents, and
returns `.` for an empty relative result. `Join` uses the second path as-is
before normalizing if it is absolute, ignoring the base. `Basename` and
`Dirname` ignore trailing separators but do not normalize the path first.
`Extension` returns the last suffix including its dot; a dotfile such as
`.profile`, a trailing dot, or a name without a suffix yields an empty string.
These operations do not touch the filesystem or resolve symlinks. Do not use
them as a filesystem confinement check.

Run `build/tilly run examples/TextAndPaths.tly label guides/intro.md` for the
examples and a procedure that uppercases the basename of its input.

## Runtime imports from C headers

The [Cephyr runtime SDK](../../cornerstone/Cephyr/RUNTIME.md) provides
built-in containers under `kernels.millstone.*`. The default shared build needs no
kernel path, compiler or trust flag for these imports. The optional runtime
profile build requires a compatible C compiler and TILLY_ALLOW_NATIVE_KERNELS=1. Tilly represents handles as integer
tokens. Pass them back to the same adapter within the same execution.
See [Millstone.tly](examples/Millstone.tly) for a FIFO queue.

### External C headers

On Linux x86-64, a Tilly CLI program can import selected functions from C
headers through a generated bridge. Tilly projects the declarations with
Cephyr; `run` then checks them with the host C compiler, builds a private
shared object, and calls it through fixed wrappers.

Imported functions and companion libraries execute as **native code inside the
Tilly process**. They run with Tilly's permissions, environment and open file
descriptors; the bridge is not a sandbox. Set
`TILLY_ALLOW_NATIVE_KERNELS=1` only when both the Tilly program and every
directory on `TILLY_KERNEL_PATH` are trusted. Without that variable each external
`G:ImportKernel` fails.

```text
G:ImportKernel(KBits){kernels.mulib.popcount};
KBits:mulib_popcount_u64{255};  -- prints 8
G:ImportKernel(KLocal){kernels.example.math};
KLocal:increment{41};           -- prints 42
```

The checked-in example roots are described in
[`examples/kernels/README.md`](examples/kernels/README.md). From the libstone
root:

```sh
export TILLY_KERNEL_PATH="$PWD/millstone/kernels:$PWD/mortarstone/tilly/examples/kernels"
TILLY_ALLOW_NATIVE_KERNELS=1 TILLY_CEPHYR=/path/to/cephyr \
  mortarstone/tilly/build/tilly run mortarstone/tilly/examples/RuntimeKernels.tly
```

### Roots and search order

`TILLY_KERNEL_PATH` is a colon-separated list of header roots. Each root holds
a Lua/CCAMR manifest named `.tilly`. Tilly reads and validates every manifest
on the first kernel import, resolves symlinks, and searches the roots from left
to right. A root is a candidate only when its `namespace` matches the component
after `kernels.` and the implied header exists; the first root with a usable
file wins. A later root may therefore supply a header that an earlier root of
the same namespace does not have.

Empty entries, entries that are not directories, directories without a
manifest, and invalid manifests are errors. Relative entries are resolved
against the process working directory. Listing the same directory twice is
harmless. A program that never calls `G:ImportKernel` never reads
`TILLY_KERNEL_PATH`, so neither the variable nor the trust flag is required for
programs that do not import kernels.

The import name maps to a path. With `namespace = "vendor"`,
`prefix = "pack-"`, `suffix = ".inc"`, and `underscores_to_hyphens = true`,
`kernels.vendor.demo.ops_set` becomes `demo/pack-ops-set.inc`. Dots select
directories; the affixes and the underscore mapping apply to the final
component only. A per-kernel `header` override replaces the derived path. A
missing explicit header fails the import instead of searching later roots.

### Directory manifest

A manifest runs in a fresh, budget-limited CCAMR state with no Tilly callbacks
or host capabilities. At minimum it returns
`{ version = 1, namespace = "example" }`. The checked-in
`millstone/kernels/.tilly` configures the `mulib` namespace, strips `mulib-`
and `.h` from public import names, and enables `MULIB_IMPL_*` implementation
macros. A larger example:

```lua
return {
  version = 1,
  namespace = "widgets",
  prefix = "widget-",
  suffix = ".h",
  underscores_to_hyphens = true,
  implementation_prefix = "WIDGET_IMPL_",
  library_root = "library",
  include_dirs = { "include" },
  defines = { "WIDGET_ABI=2" },
  export_prefix = "widget_",
  inline = "wrap",
  overrides = {
    fast_hash = { link = { "m" }, inline = "extern" },
    ["formats.image"] = {
      header = "include/widget-image.h",
      companions = { "image.c" },
      link_declarations = true,
    },
  },
}
```

| Field | Scope | Meaning |
| --- | --- | --- |
| `version` | directory | Must be `1`. |
| `namespace` | directory | One identifier, matched after `kernels.`. Required. |
| `prefix`, `suffix` | directory | Filename affixes for the final component. `prefix` is empty by default; `suffix` defaults to `.h` and must start with `.`. |
| `underscores_to_hyphens` | directory | Map `_` to `-` in the final component before applying the affixes. |
| `implementation_prefix` | directory | Enables a derived macro such as `WIDGET_IMPL_FAST_HASH`. |
| `library_root` | directory | Base directory for companions, relative to the manifest directory; `..` is allowed. |
| `include_dirs` | directory, override | Additional compiler include directories, relative to the header root. |
| `defines` | directory, override | `NAME` or `NAME=token` definitions for the generated Cephyr and adapter translation units. |
| `export_prefix` | directory, override | Required C symbol prefix; empty by default. Matching symbols keep their names. |
| `inline` | directory, override | `"wrap"` (default), `"skip"`, or `"extern"`. |
| `link` | directory, override | System libraries, emitted as `-lNAME`. |
| `header` | override | Explicit header path, relative to the root. |
| `companions` | override | `.c`, `.o`, `.a`, or `.so` files under `library_root`. |
| `link_declarations` | override | Allow declarations to bind to definitions from companions or `link` libraries. |
| `implementation` | override | `false` suppresses the derived implementation macro. |
| `export_from` | override | Extra header paths whose declarations may be exported. |
| `overrides` | directory | Per-kernel settings keyed by the dotted name after the namespace. |

Unknown directory fields, unknown override fields, invalid override names, and
invalid values are errors. Manifest-loading diagnostics name the manifest path
and, for a value, the offending field, which matters when several roots are
configured.

An override starts from the directory defaults. `defines`, `include_dirs`, and
`link` append to those defaults; `inline` and `export_prefix` replace them.
`header`, `companions`, `link_declarations`, `implementation`, and
`export_from` are only accepted inside an override. `export_from` is useful for
umbrella headers: symbols that appear only in included headers are otherwise
not exported, even though the compiler sees them.

`implementation_prefix` adds a macro derived from the actual file stem: the
configured prefix is removed, letters are uppercased, and hyphens become
underscores. The definition is written at the top of both generated inputs,
the Cephyr projection and the host adapter, together with the manifest
`defines`; the last definition of a name wins. Companion sources are separate
translation units and do not receive those definitions on the command line, so
a companion that needs the configuration must include a header that provides
it.

`inline = "wrap"` accepts ordinary definitions and `static inline` functions
and ignores external inline-only definitions. `"skip"` also ignores anything
declared `inline`. `"extern"` additionally materializes C11 external-inline
definitions in the adapter; use it only when no companion supplies those
definitions.

`library_root` is resolved relative to the manifest directory, not relative to
the selected header, and may use `..`; the checked-in millstone manifest uses
`../library`. It is not itself confined to the header root. Header paths,
`export_from` entries, and `include_dirs` are confined to the header root, and
companions are confined to `library_root`. Symlinks are resolved before the
check, so a link that stays inside the permitted root is accepted while one
that points outside it is rejected.

Companions may be C sources, objects, static archives, or shared objects. They
require `library_root`, and each extension must be one of `.c`, `.o`, `.a`, or
`.so`. A `.so` companion also adds an rpath to its directory. `link` adds
system libraries to the bridge link.

For example, `widgets/include/widget-image.h` might contain

```c
int widget_image_width(int index);
```

and `widgets/library/image.c` might contain

```c
int widget_image_width(int index) { return index < 0 ? 0 : index * 2; }
```

The `formats.image` override above selects that header explicitly, names
`image.c` as a companion, and enables declarations from the header, so
`kernels.widgets.formats.image` resolves even though the file does not follow
the derived `widget-formats-image.h` convention.

### ABI and selection

The bridge calls fixed prototypes with up to eight arguments and an integer or
`void` result. Supported scalar types are `_Bool`, `char`, `signed char`,
`unsigned char`, `short`, `int`, `long`, `long long`, and their unsigned forms.
Plain `char` takes its signedness from the target ABI. A named C `enum` is
accepted as its underlying integer representation, but the generated
signature keeps the enum type so the host compiler can verify it. Anonymous
enums are skipped. Argument values must fit the declared parameter, and Tilly
range-checks every call instead of silently truncating. Pointer,
floating-point, aggregate, function-pointer, and variadic interfaces are not
supported, and neither are integers wider than 64 bits or unsigned 64-bit
results above `INT64_MAX`. Cephyr entries that cannot be
expressed in this ABI are skipped rather than rejected; a header with no
remaining functions is an error for that import. An import exports at most 256
functions, and one execution may import at most 64 aliases.

### check, inspect, and run

Cephyr is always involved: it runs a Cephyr runtime compiler extension and projects
the C interface. `TILLY_CEPHYR` defaults to `cephyr` on `PATH`. Like
`TILLY_KERNEL_CC`, it names an executable, not a shell command line; use a
small wrapper script when extra flags are required. All three modes still
require `TILLY_ALLOW_NATIVE_KERNELS=1`, because even `check` and `inspect`
execute the Cephyr projection and read the trusted manifests.

- `check` resolves kernels and validates names, arity, and manifest policy, but
  does not run the host C compiler and does not load native code.
- `inspect` also projects and prints the program without compiling or loading a
  bridge.
- `run` compiles a private shared object from the generated adapter and the
  configured companions, loads it with `dlopen`, and calls through the
  wrappers.

`TILLY_KERNEL_CC` defaults to `cc` and is used only by `run`. Because `check`
and `inspect` never link, they cannot prove that declared functions have
definitions or that companions satisfy the linker; those failures appear when
the program runs, so a companion that does not define the declared symbols can
pass `check`.

Each compiler invocation is subject to a timeout. `TILLY_KERNEL_TIMEOUT` is a
positive integer number of seconds, default `120`, maximum `3600`. Invalid
values are errors, and an expired timeout fails the import. Compiler standard
error is captured and included in the Tilly diagnostic, and tools are started
without a shell.

### Scope and caching

Kernel imports are memoized for one Tilly execution: importing the same logical
name again reuses the projection and module, and an alias may be imported only
once. Identically declared functions reached through several export paths are
deduplicated; genuinely conflicting signatures are rejected. Generated
adapters live in a temporary directory that is removed when the run ends;
nothing is installed or cached between runs.

The header must parse in Cephyr and compile against the host headers. Tilly
exports only what the manifest policy and ABI allow; other functions are
ignored rather than diagnosed individually. Imports do not sandbox native
code, do not provide memory safety, and do not verify that an implementation
matches its declaration.

For the end-to-end CTest in a standalone Tilly build, configure with
`-DTILLY_TEST_CEPHYR=/path/to/cephyr`. Or run
`make test-kernels CEPHYR=/path/to/cephyr` from this directory.

### Optional ArchVirt launcher

Use the separate [tilly-vm launcher](vm/README.md) to run a freestanding guest ELF
with native KVM, no guest networking or host shares, and no host fallback.
It is independent of Marble packaging and does not run ordinary Linux binaries.
