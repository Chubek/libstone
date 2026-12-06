Tilly has two domainlet profiles:

- **Importable domainlets** are small form libraries generated at build time
  from `domainlet-src/*.domain` and imported by ordinary Tilly programs with
  `G:Import(){domainlets.<name>}`. See [Importable domainlets](#importable-domainlets).
- **Native-kernel Domainlets** are the isolated Lua programs with a native
  Millstone bridge described below.

# Native-kernel Domainlets: the Adler-32 pilot

A Tilly Domainlet runs a Lua body in CCAMR and can call a precompiled
Millstone kernel through a narrow process interface. The pilot exposes
`tilly.domainlet.kernel.adler32(bytes)`. The [Tilly target][target] and
[Kernel profile][profile] describe this native bridge; Amalgam8 bundles
the C header, and the AOT tool compiles it with a curated wrapper.

## Build and run

Use Linux, Python 3, C and C++20 toolchains with static libraries, CMake,
Make, and BubbleWrap on a host that permits user namespaces. From the
repository root, build the native Amalgam8 CLI and the worker, then
precompile the helper:

```sh
cmake -S cornerstone/Amalgam8 -B build/amalgam8 -DAMALGAM8_BUILD_TOOLS=ON
cmake --build build/amalgam8 --target amalgam8
make -C commissary/tilly domainlet-worker

mkdir -p build/domainlet
python3 commissary/tilly/tools/precompile_kernel.py \
  --amalgam8 build/amalgam8/amalgam8 --repo-root . \
  --output build/domainlet/tilly-kernel-adler32
```

The output directory must already exist. Use a directory outside the
checkout or a build directory inside it. Run the precompiler with a trusted
checkout, Amalgam8 executable, and C compiler. It selects
`mulib-adler32.h`, defines `MULIB_IMPL_ADLER32`, and compiles the wrapper in
ISO C11 mode. It publishes the executable only after a successful build and
doesn't run it.

Run the [Clamp example](examples/ClampDomainlet.tly) with the dedicated
runner, supplying absolute paths to the trusted worker and helper:

```sh
python3 commissary/tilly/tools/run_domainlet.py \
  --worker "$PWD/commissary/tilly/build/tilly-domainlet-worker" \
  --kernel "$PWD/build/domainlet/tilly-kernel-adler32" \
  commissary/tilly/examples/ClampDomainlet.tly
```

Expected output: `clamp=10; adler32=103547413`. The example clamps a
number in Lua and checksums `"hello"` through the native helper.

## Source and runtime contract

The runner accepts one UTF-8 declaration, up to 64 KiB, with the
CCAMR/failure and BubbleWrap/Mote directives shown in the example. The
`Amalgam8`, `Millstone` and `Extract` directives select the fixed Adler-32
profile. The runner also accepts `Extract("adler32")` as a shorthand.
These declarations don't fetch, build or resolve native code at runtime.
Use `run_domainlet.py` for this file form; `tilly run` handles ordinary
Tilly programs.

`adler32` takes one Lua string as bytes, including embedded zero bytes,
and returns the checksum as a Lua integer. The worker allows up to 32
kernel calls per Domainlet. Each call uses `stdin-bytes-stdout-u32-v1`:
the helper reads at most 1 MiB from stdin through EOF and writes an unsigned
decimal checksum followed by a newline. A nonzero helper exit is an error.
A Domainlet's scalar result is written to stdout with a trailing newline
and is limited to 4096 bytes before that newline; `nil` produces no output.

BubbleWrap receives the two statically linked executables as read-only
mounts and runs with a cleared environment. The Lua body has no ordinary
Tilly system functions or module loader. If BubbleWrap is missing or
refuses to start, the runner fails; Mote isn't implemented.

The Kernel profile describes C89, C99 and C11 compiler modes. Each new
kernel needs a reviewed wrapper, explicit implementation flags, and an
ABI and execution policy. Amalgam8's ordinary AMIR template renderer
doesn't translate C header implementations to Lua.

## Verify the pilot

```sh
python3 commissary/tilly/tests/kernel_aot.py build/amalgam8/amalgam8
python3 commissary/tilly/tests/domainlet.py \
  commissary/tilly/build/tilly-domainlet-worker \
  build/domainlet/tilly-kernel-adler32
```

The process tests exercise worker IPC directly with trusted inputs and
check the runner separately. If the host denies user namespaces, the
runner's test checks that execution fails closed.

[target]: ../../cornerstone/Amalgam8/targets/Tilly.t
[profile]: ../../cornerstone/Amalgam8/targets/ti/Kernel.ti

## Importable domainlets

This profile is separate from the native-kernel pilot above. An importable
domainlet is a small form library generated at build time and imported by an
ordinary Tilly program:

```tly
G:Import(){domainlets.geometry};
geometry:RectArea(width: 3, height: 4);   -- prints 12
```

### Sources and build output

#### From a C kernel header

A C kernel is declared once in [`kernel-domainlets.json`](kernel-domainlets.json)
and the ordinary build does the rest:

```json
{
  "schema": 1,
  "kernels": [
    {"name": "popcount", "header": "../../millstone/kernels/mulib-popcount.h"},
    {"name": "adler32", "header": "../../millstone/kernels/mulib-adler32.h",
     "functions": ["mulib_adler32"],
     "byte_spans": {"mulib_adler32": ["data", "length"]}}
  ]
}
```

`sscripts/kernel_domainlet.py` runs the whole pipeline for each entry, during
`make` or `cmake --build`:

1. Cephyr (`--emit-interface=sexp`) resolves the header and reports the
   ordered parameters and resolved C types of the functions it declares.
2. Those declarations become a declarative spec in `domainlets/specs/<name>.domain`.
3. The host C compiler builds a typed adapter (`domainlets/<name>-<hash>.so`)
   that re-checks each signature against the header and marshals values.
4. The spec and adapter are rendered as `domainlets/<name>.lua`.

Header paths in a spec are relative to the repository root (`millstone/...`).
`scripts/gen_domainlets.pl --kernel-manifest FILE` invokes the script and folds
its modules into `domainlets/index.json`; no separate step is needed:

```sh
make                      # or: cmake --build build
./build/tilly run program.tly
```

```tly
G:Import(){domainlets.popcount};
popcount:mulib_popcount_u64(x: 255);   -- 8
adler32:mulib_adler32(data: "hello");  -- 103547413
```

The script also runs on its own, which is useful for trying a kernel without
touching the manifest:

```sh
python3 sscripts/kernel_domainlet.py \
  --header ../../millstone/kernels/mulib-popcount.h --output domainlets
TILLY_DOMAINLET_PATH="$PWD/domainlets" ./build/tilly run program.tly
```

`--byte-span FUNCTION:POINTER:LENGTH` (as a manifest `byte_spans` entry)
identifies a borrowed `(const void *, size_t)` input; the caller supplies a
Tilly string and its length is passed automatically. Supported inputs and
results are C integers, `float`, and `double`, within Tilly's value range.
Other pointers, aggregates, variadics, and unprototyped functions are rejected
and leave the previous spec in place. Repeat `--function` to select a subset.
`-D MACRO` sets a header's implementation switch; Millstone switches default to
those in `kernels/registry.json`.

Without Cephyr the build still succeeds and skips kernel domainlets with a
note. To deploy a kernel domainlet, copy its `.lua` file **and** its adapter
(`adapter` in `index.json`); the adapter name carries a content hash, so an
older one stays usable by a previously bundled module. Cephyr and a C compiler
are only needed at build time. The adapter runs in the Tilly process.

#### From Lua form expressions

Specs live in `domainlet-src/<name>.domain` (JSON). The build runs
`scripts/gen_domainlets.pl`, which writes `domainlets/<name>.lua` and
`domainlets/index.json`. `domainlets/` is generated and ignored by git.

```json
{
  "schema": 1,
  "name": "geometry",
  "description": "Plane geometry helpers",
  "constants": { "Pi": 3.141592653589793 },
  "forms": {
    "RectArea": {
      "args": { "width": "expression", "height": "expression" },
      "result": "width * height"
    },
    "Upper": { "raw": true, "result": "string.upper(payload)" }
  }
}
```

`result` is a trusted Lua expression evaluated inside the generated form
handler. Named arguments and constants are bound as locals; `payload` is
bound when `"raw": true`. Argument types are
`number`, `string`, `boolean`, or `expression` (which accepts a literal or a
Tilly binding name and is resolved from the procedure frame). Constants are
exposed as zero-argument forms. `body` forms are not supported.

Run the generator directly to refresh the output:

```sh
perl scripts/gen_domainlets.pl --source domainlet-src --output domainlets
```

### Importing

The module path is `domainlets.<name>`. The alias defaults to the final
component, so `G:Import(){domainlets.geometry}` binds `geometry`. An explicit
alias works too: `G:Import(Geo){domainlets.geometry}`.

Build-generated domainlets are embedded in the Tilly library bundle, so they
work without configuration. External domainlets are found through the
comma-separated `TILLY_DOMAINLET_PATH` environment variable (directories
containing `<name>.lua`), and through a `domainlets` directory next to the
`tilly` executable. Missing domainlets fail closed with a diagnostic naming
the searched directories. Search order is: embedded modules, then
`TILLY_DOMAINLET_PATH` entries in order, then the executable-relative
directory. A domainlet module is trusted Lua; do not point
`TILLY_DOMAINLET_PATH` at an untrusted directory.

### Generated module shape

The generated file is an ordinary Tilly form module:

```lua
return {
  forms = { RectArea = true, Pi = true },
  options = { RectArea = { width = "expression", height = "expression" } },
  lower = function(f)
    -- returns function(env) ... end
  end,
}
```

`scripts/gen_domainlets.pl` validates names, argument types and results, is
idempotent, and removes stale generated modules when a spec disappears.
`tests/domainlets.sh` covers generation, importing, implicit aliases,
constants, raw payloads, frame binding, the runtime path and missing
domainlets.
