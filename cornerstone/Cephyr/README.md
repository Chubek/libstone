# Cephyr

See [FactIR](docs/FactIR.md) for the verified MIR rewrite, RV64 scheduler hints,
and the CLI/TOML controls.
Cephyr lowers via its [Sea-of-Nodes MIR](docs/MIRModel.md) before emitting
Archon MachineIR. Use `--mir-opt` to enable its local integer optimizations.
The standalone [HIR](docs/HIR.md) tool provides typed SSA analyses, high-level
rewrites, scheduling and verified MachineIR lowering; it is also the home of
the QSynth rewrite probe and the Mahak speed/storage tuner.
The `-O` levels select the pass bundles that exist today; see
[optimization levels](docs/OPTIMIZATION.md) and
[profiling and cost model boundaries](docs/PROFILING.md).

## Optimization levels

`-O0`, `-O1`, `-O2`, `-O3`, `-Os`, `-Oz`, and `-Overify` are accepted and map
onto the MIR and Blackstone pass bundles:

| Level | MIR | Blackstone | SandSLAB | FactIR |
| --- | --- | --- | --- | --- |
| `-O0` | off | off | off | default |
| `-O1` | on | on | off | default |
| `-O2`, `-O3` | on | on | on | default |
| `-Os`, `-Oz` | on | on | off | default |
| `-Overify` | on | on | off | forced on |

The default (no `-O`) is not `-O0`: FactIR and Blackstone are on, MIR is off.
An explicit `--mir-opt`, `--[no-]blackstone`, `--[no-]sandslab`, or
`--[no-]factir` overrides the level. `-Os` and `-Oz` are aliases for `-O1`
because no size cost model exists yet. `-Olearn`, `-Osuper`, and `-Ocustom`
are rejected with `cephyr.option` rather than silently downgraded, because the
machinery they imply (learned cost models, bounded synthesis, user pipelines)
is not implemented. There is no inliner, loop optimizer, vectorizer, PGO, or
cost model behind any level.

Cephyr is a Unix-style C compiler driver for Archon. It currently implements a
subset of ISO C11 for **AMD64 / SysV LP64**, **AArch64 / AAPCS64 LP64**, and
**RV64IM / LP64** on Linux. It is not yet a conforming hosted or freestanding
C11 implementation.
See [the libc inventory](stdlib/README.md) and
[the target bank](triples/README.md) for the runtime and target boundaries, and
[ISO C11 implementation status](C11.md) for language and environment details.

## Translation environments

`hosted` and `freestanding` are explicit environments selected from the command
line, a triple Lua script, or `Cephyr.toml`. An environment controls
`__STDC_HOSTED__`, hosted-`main` diagnostics, the default `stdlib` policy,
packaged startup/library injection, and default header visibility.

Precedence is per field, highest first:

1. `Cephyr.toml` `[triples."<resolved-triple>"]` (the triple-specific override)
2. explicit CLI (`--environment=freestanding`, `--freestanding`, `--hosted`,
   `-ffreestanding`, `-fhosted`)
3. global `Cephyr.toml` (`environment = "freestanding"` or `[environment]`)
4. the selected triple Lua script
5. the built-in hosted default

A freestanding translation defines `__STDC_HOSTED__` as `0`, does not apply
hosted-`main` rules, defaults to `stdlib = "none"` with no packaged startup or
libraries, and exposes only the C11 freestanding headers. `-S` and `-c` never
need a runtime; a link uses only the startup, objects, and linker options the
user supplies. See [environments](docs/ENVIRONMENT.md) for the full field list,
`Cephyr.toml` examples, triple fields, and diagnostics.

```sh
cephyr --freestanding -c boot.c -o boot.o
cephyr --freestanding -static -x assembler start.S -x none boot.c -o image.elf
```

## Build and use

Building the compiler requires CMake 3.20+, a C/C++20 toolchain, Python 3.10+
(Archon and build-time generators), and Perl (MIR and QML generation).
The AST reader/writer uses libyaml (development headers and `pkg-config`),
Valijson, and nlohmann/json. Packaged ObjChain requires zlib development files.
Use `scripts/get-deps.sh valijson nlohmann-json`
to fetch the JSON dependencies if they are missing.
Packaging bundled Linux libc additionally needs `ar` and a GNU target compiler
for each of `x86_64-linux-gnu`, `aarch64-linux-gnu`, and `riscv64-linux-gnu`.
Set `CEPHYR_PACKAGE_CC_AMD64`, `CEPHYR_PACKAGE_CC_AArch64`, or
`CEPHYR_PACKAGE_CC_RISCV64IM` to an explicit target compiler, or supply trusted
`CEPHYR_PREBUILT_RUNTIME_ROOT` with `ARCH/{crt0.o,libc.a}` for all three.
Cephyr's uncompressed SymAS banks are generated with the in-tree Lua and
Sandstone assembler-record compiler. No LLVM is required. The default target
is `x86_64-linux-gnu`.

```sh
cmake -S cornerstone/Cephyr -B build-cephyr
cmake --build build-cephyr
ctest --test-dir build-cephyr --output-on-failure

build-cephyr/cephyr -E -Iinclude example.c
build-cephyr/cephyr -fsyntax-only example.c
build-cephyr/cephyr --emit-ast=json example.c -o example.json
build-cephyr/cephyr --emit-interface=sexp example.c -o example.interface
build-cephyr/cephyr -c example.json -o example.o
build-cephyr/cephyr --emit-mir example.c -o example.mir
build-cephyr/cephyr -S example.c -o example.s
build-cephyr/cephyr -c example.c -o example.o
build-cephyr/cephyr main.c example.o -o example
```

Example `main.c`:

```c
#include <stdio.h>

int main(void) {
    puts("Hello from Cephyr");
    return 0;
}
```

Run the default ELF on x86-64 Linux. For AArch64, compile with
`--target=aarch64-linux-gnu` and run on AArch64 Linux or with `qemu-aarch64`.
For RISC-V, use `--target=riscv64-linux-gnu` and run on RV64 Linux or with
`qemu-riscv64`. To pass an emulator path to CTest, configure
`CEPHYR_QEMU_AARCH64_EXECUTABLE` or `CEPHYR_QEMU_EXECUTABLE` (RV64).
Cephyr can also be enabled
from LibStone's root build with `-DLIBSTONE_BUILD_CEPHYR=ON`. Use
`cmake --install build-cephyr --prefix PREFIX` for an installed compiler,
target definitions, Archon resources, and libc sources.

See [C11 syntax documents](docs/C11Syntax.md) for parse-only output, format
details, and how to compile a saved AST. The
[C11 declaration interface](docs/C11Interface.md) instead reports resolved
file-scope declarations and target layouts without generating code.

## Embedding and extensions

The [runtime SDK](RUNTIME.md) exposes Millstone containers and projected C
functions through a shared C ABI for language hosts.

The installed shared library, `libcephyr`, exposes a versioned C ABI through
`<cephyr/Cephyr.h>` and a C++ convenience wrapper in `<cephyr/Cephyr.hpp>`.
CMake applications can use `find_package(Cephyr CONFIG REQUIRED)` and link
`Cephyr::Cephyr`. The Python `cephyr` package calls the same library in-process;
it does not need the `cephyr` executable. Set `PYTHONPATH` to
`<prefix>/<libdir>/cephyr/python` for a CMake installation.

See the [embedding guide](EMBEDDING.md) for C and C++ examples and lifecycle
requirements. The [extension SDK](SDK.md) provides opt-in, trusted callbacks
through `<cephyr/CephyrSDK.h>`, including handlers for `#pragma cephyr NAME`.
The [CCAMR extension guide](extension/README.md) describes `--extension` /
`-CX`, compiler hooks, and AST serialization and PPX.
See [the Moonstone integration](MOONSTONE.md) for optional compiler tooling
and its trust and verification boundaries.

### Python bindings

The `cephyr` package uses `ctypes` and requires the CPython main interpreter,
built with the GIL. There is no embedded CPython version dependency in the
native library. Calls can overlap and the wrapper releases the GIL while the
native compiler runs. The compiler can still run its configured build tools
when needed.

In a CMake install the package finds the shared library relative to itself.
From the source tree, use `PYTHONPATH=cornerstone/Cephyr/python` and set
`CEPHYR_LIBRARY` to the path of the built shared library. You can also pass
`library=...` to override discovery. Importing the module does not load the
library.

```python
import cephyr

compiler = cephyr.Compiler()
result = compiler.compile(
    ["-x", "c", "-", "-S", "-o", "-", "--diagnostics-format=sarif"],
    "int add(int a, int b) { return a + b; }\n",
)
if result.ok:
    print(result.output.decode("utf-8"))
else:
    print(result.diagnostics.decode("utf-8"))
```

Pass driver arguments without the program name. In-memory source is read
from `-` and can be UTF-8 `str` or verbatim `bytes`; argv entries and optional
`resource_root` and `archon_root` paths accept strings, filesystem bytes, or
path-like objects. A `Result` contains a `Status` and two byte strings,
`output` and `diagnostics`. `Result.sarif()` parses diagnostics requested
with `--diagnostics-format=sarif`. Use `-o -` for in-memory text output where
the driver supports it. The `cephyr.compile(...)` convenience function accepts
the same compile arguments and an optional `library=...` path. Both accept
`sdk=` for [trusted Python hooks](SDK.md#python).

## Configuration and compilation

Run `cephyr` from your project directory to use its `Cephyr.toml` without
`--config`. The driver uses the actual working directory, not the source
file's directory or the `$PWD` environment variable, and does not search
parents. `--config FILE` takes precedence over `CEPHYR_CONFIG`, which takes
precedence over `./Cephyr.toml`. If none is supplied or found, the driver
uses built-in defaults. Explicit CLI settings override the selected file.
The [sample configuration](Cephyr.toml) documents the strict TOML schema, path
resolution, and tool argv arrays. A triple selects a Lua table; a custom
table can point to an explicit Archon specification and set assembler,
linker, and archiver commands. Lua tables run with memory and instruction
limits and no standard file or process libraries. Configuration, target
definitions, Archon resources, tools, and the local cache are trusted build
inputs.

[Configure extensions](extension/CONFIGURATION.md) to load CCAMR scripts by
canonical name or path, and native SDK plugins by path. Native plugins
also require `--allow-native-plugins`; the configuration cannot grant it.

### Host target selection

With no target setting the default is `x86_64-linux-gnu`, even on a
different host. Use `--target=auto` or `target = "auto"` in TOML to opt in to
detecting the execution host. Cephyr uses the kernel's machine and OS and its
own process ABI, not the target advertised by a configured compiler or assembler.
Auto recognizes Linux/glibc LP64 hosts running AMD64, little-endian AArch64,
or little-endian RV64 with I and M and a soft-float ABI. AArch64 ILP32 and
big-endian AArch64, RISC-V LP64D, and AMD64 x32 are not eligible. Auto reports a
diagnostic instead of silently choosing a cross or VM target.

A concrete CLI triple overrides a TOML triple. It also bypasses a configured
script unless it repeats the TOML triple (or repeats the built-in default when
TOML omits `target`). A non-empty `paths.triple_script` bypasses auto detection;
if no concrete triple is supplied, the script supplies it. For auto builds
Cephyr checks that the packaged or configured tools for the requested stage are
executable before compiling. ObjChain's delegated linker is selected at link
time. `-E`, `-fsyntax-only`, `--emit-interface=sexp`, and ordinary
`--emit-mir` need no external tools. Tool discovery does not validate an
overridden tool's target flags, linker sysroot, or library availability.

See the [target bank](triples/README.md#automatic-selection) for how additional
host mappings become eligible.

### Compilation pipeline

Cephyr uses the linked `libcephyrpp.so` preprocessor for supported C inputs.
Automatic mode retains ucpp for `.S`, SDK pragmas, and C11 preprocessing
constructs the native engine does not yet cover. Select `native` or `ucpp`
explicitly with `[preprocess].backend` in `Cephyr.toml` or the
`CEPHYR_PP_BACKEND` environment variable. cparser-iso11 parses the C translation
unit, Wetstone evaluates integer constant expressions and analyzes control
flow, and Syren reports source diagnostics in text or SARIF. The compiler
lowers the AST to typed native Archon MachineIR and invokes a generated native
backend. CMake generates three reviewed Gated/Archon backend modules for the
compiler host and one CRT object and libc archive per Linux target. A native
compile checks the selected specification and imported source digests, then loads
that module. `-v` shows the module and effective tool argv. Artifacts are found
relative to libcephyr after installation; `resource_root`/`stdlib_root` can
select headers, but do not redirect executable package loading. Missing files
or mismatched specifications are errors. Custom targets may supply an exact
SDK backend; new built-in representations or ABIs require rebuilding Cephyr.

Compile-only stages use the packaged SandAS assembler. An ordinary static
AMD64 Linux link of `.o` files with no libraries, PIC, sysroot or custom linker
flags uses the packaged ObjChain's native `link-static`, with entry `_start`.
For example, `cephyr --target=x86_64-linux-gnu -nostdlib start.s helper.c -o app`
needs no external linker. The startup source must define `_start`.

The package needs the packaged Archon specification files and a writable
temporary directory for stages which use named intermediates.
`--cache`/`--no-cache` and the old cache path are accepted for compatibility.
They do not affect backend selection.
Old `[tools].host_cc`, `runtime_cc`, `archiver`, `[flags].compile` and `runtime`
settings should be removed.

Links using the packaged `libc.a`, shared modules, cross-target links, and
links with custom flags use ObjChain's `host-link` delegation. It runs the
target's prefixed GNU `ld` on `PATH`, or the native `ld` on AMD64 Linux if
the prefixed linker is absent. If the GNU linker is unavailable, Cephyr
selects `ld.lld` when present. For example, AArch64 needs
`aarch64-linux-gnu-ld` or `ld.lld`; bare-metal RV64 needs
`riscv64-unknown-elf-ld` or `ld.lld`. An explicit `[tools].linker` replaces
the packaged path. Linker scripts must use a format understood by the
external linker; Yellowstone Lua layouts are unavailable. For RV64
external objects, use `-march=rv64im -mabi=lp64 -mno-relax`.
`--stdlib=system` requires an explicitly configured target compiler-driver
linker and matching sysroot/libraries. Cephyr selects the linker before the
invocation; failed links are never retried with another tool.

`cephyr --emit-mir input.c` writes `input.mir` in the working directory. Use
`-o -` to print the Archon MachineIR v1 text instead. The
[embedding APIs](EMBEDDING.md#emit-mir) capture the same text in memory by
default. This is a debugging view; data that cannot be represented by native
MachineIR's word-only globals is emitted separately in `-S` output.

### Blackstone MIR optimization

Blackstone folds block-local integer MIR expressions and simplifies identities
such as `x * 1` without removing operand producers. It runs by default on C
and preprocessed C inputs, after QML and SDK
rewrites and before FactIR. `--emit-mir` shows the result; assembly, object,
and link stages use the same optimized MIR. Preprocessing and syntax checks
skip the pass. The CLI and embedding APIs use the same pipeline.

To disable Blackstone, add the following to `Cephyr.toml`:

```toml
[blackstone]
enabled = false
```

This switch is independent of FactIR and QML.

### Compilation profiles

`--profile NAME` selects a `[profiles.NAME]` entry in `Cephyr.toml`. A
top-level `profile = "NAME"` selects a default for the same invocation-wide
settings. Explicit CLI options win over the selected profile, which wins over
global settings. Choosing another profile does not inherit from the default
profile. A `target` in the profile also applies to preprocessing and interface
projection, not just native code generation.

```toml
profile = "rv64"

[profiles.rv64]
target = "riscv64-linux-gnu"
passes = ["strength_reduce"] # QML phases

[profiles.rv64.mir]
passes = ["add-zero", "fold-bitwise"]

[profiles.rv64.blackstone]
passes = ["coalesce-copies", "remove-dead-constants"]

[profiles.rv64.factir]
passes = [] # Analyze and export facts without FactIR rewriting.
```

| Table (global or under `[profiles.NAME]`) | Supported selection |
| --- | --- |
| `mir` | Named graph rewrite passes by [catalog ID](mir/README.md). Required graph verification and lowering stages cannot be disabled. |
| `blackstone` | `constant-fold`, `identities`, `coalesce-copies` (including full-width conversions), `remove-dead-constants`. |
| `factir` | Analysis plus independently selectable verified rewrites `add-zero` and `boolize`. `enabled = false` disables both analysis and rewrites. |
| `sandslab` | `zero-extend-imm32`, `sign-extend-imm32`. Selecting these passes for C code generation requires the native AMD64 backend. |
| `moonstone` | `enabled = true` enables advisory analysis. Requires a Moonstone-enabled Cephyr build; does not select the Prolific timing profiler. |

Leaving a table unspecified inherits its global setting. For rewrite tables,
`enabled = true` selects the normal full bundle, `enabled = false` disables it,
and `passes = [...]` enables exactly the listed passes in the engine's normal
order. An empty list disables rewrites; for FactIR it still runs analysis.
Unknown or duplicate named passes are errors. FactIR can run with
`--emit-mir` but not before custom SDK code generation. SandSLAB runs only
when emitting native assembly from C; it does not run for `--emit-mir` or
assembly inputs. For compatibility, the legacy global `enabled` settings
and CLI toggles still skip backend-specific stages where they do not apply.
The native pipeline keeps its stage order: graph rewrites during lowering, QML,
SDK rewrite hooks, Blackstone, FactIR, native code generation, then SandSLAB.
Profiles do not change which SDK hooks are registered.

`--[no-]mir-opt`, `--[no-]blackstone`, `--[no-]factir`,
`--[no-]sandslab`, and `--[no-]moonstone-analyze` override the corresponding
profile selections. Positive rewrite switches select the full bundle rather
than reusing a narrower pass list. Mandatory C checking is never disabled.

#### QML phases

QML rewrites Cephyr's typed Archon MachineIR after lowering. No QML pass runs
by default. Enable a built-in pass directly or select a profile:

```sh
cephyr --emit-mir --qml-pass=canonicalize example.c -o -
cephyr --config project/Cephyr.toml --profile=fast -c example.c
```

```toml
profile = "fast" # Optional invocation-wide default; --profile overrides it.

[profiles.fast]
passes = ["canonicalize", "strength_reduce", "project_optimizations"]
files = ["rules/project.qpass"]
fuel = 4096
parameters = { project_optimizations = { fuel = 256 } }
```

The legacy `[qml] profile = "fast"` spelling remains a QML-only default when
neither a top-level `profile` nor `--profile` is used. Existing profiles with
only QML settings require no changes. `passes` immediately under
`[profiles.NAME]` lists QML phase names in execution order. The built-in `canonicalize`
pass applies identities such as `x + 0 → x` to native integer MIR.
`strength_reduce` rewrites wrapping multiplication by two to addition.
The separate `integer_reduce` pass lowers unsigned remainder by a proven
nonzero power of two. Local known-bit analysis also removes redundant AND
and OR operands and folds bitwise AND to zero when the operands cannot share
a set bit.
A rule fragment may supply another phase, for example:

```qml
rewrite project_optimizations eliminate_sub_zero : sub(?x, 0) => ?x;
```

Profile `files` are relative to the configuration file; repeatable `--qml-file`
paths are relative to the working directory. Cephyr compiles all selected files
together once per invocation, in profile-then-CLI file order. Each repeatable
`--qml-pass` appends a phase after the profile passes. Select at least one pass
when passing files or fuel. `--qml-fuel N` overrides profile fuel (default 4096).
The repeatable `--qml-param PHASE.fuel=N` overrides phase-local fuel; only `fuel`
is supported and the named phase must be selected. Fuel settings accept
integers from 1 to 1,000,000. The global limit counts changes across the
translation unit, and a phase-local limit caps changes within that pass.
Unknown phases and parameter keys are errors when configuring QML.

QML operates on C and preprocessed C inputs for `--emit-mir`, `-S`, `-c`,
and linking from source. QML is not run for `-E`, `-fsyntax-only`, assembler,
or link-only inputs; those stages do not load rule files. Built-in rules are precompiled; installed Cephyr uses
`python3` (3.10+) on `PATH` only when compiling user-supplied fragments. Optional
Prolific profiles report `qml_configure` and `qml_rewrite`, as well as
`qml_verify` when the pass changes MIR or a custom backend needs verification.

Treat rules and profiles as **trusted build inputs**. Cephyr structurally checks
the rewritten MIR before it can reach SDK rewrite hooks, MIR output, or a
backend. That check does not prove equivalence or preserve program behavior
automatically.

See the [QML rule format](qml/README.md) and the [Prolific benchmark](benchmark/README.md)
for rule authoring and reproducible measurements.

## Testing with ArchVirt

Run selected freestanding C11 fixtures and the QML differential programs on
ArchVirt's AMD64, AArch64, and RV64IM software machines:

```sh
python3 -B cornerstone/Cephyr/tests/test_cephyr_archvirt.py /path/to/cephyr \
  --archvirt /path/to/archvirt
```

Use `--machine` to select a profile, or set CMake's
`CEPHYR_ARCHVIRT_EXECUTABLE` to register `cephyr.archvirt` with CTest.
The runner needs LLVM `ld.lld` and uses the DomIOS boot ABI, not Linux
system calls. It complements rather than replaces hosted libc testing.
The x86 software profile omits the larger record and CFG fixtures because
they emit instructions (`CQO`/`IDIV`) that it does not support.

## Current limits

- The native C subset covers integer and pointer operations, fixed-signature
  calls, direct external scalar variadic calls, scalar and aggregate storage,
  structure and union member access and copy, flexible array members,
  designated initializers, enums, fundamental alignment specifiers, `offsetof`,
  fixed-size `sizeof` in integer constant expressions, scalar volatile access,
  `_Static_assert`, `__func__`, `_Generic`, loops, `goto`, and `switch` including
  fallthrough.
  AMD64 and AArch64 also support native `float`/`double` arithmetic, conversions,
  comparisons, and fixed-prototype calls. Both also support a scalar subset
  of `<stdarg.h>` and direct floating-point variadic calls. AMD64 supports
  `long double` storage, scalar arithmetic, comparisons, conversions, and
  by-value parameters and returns for prototyped functions. RV64IM supports
  software floating point and fixed-prototype
  passing and returning of supported integer/pointer records. Bit-fields,
  including volatile accesses, are supported outside by-value ABI boundaries.
  [Automatic VLAs](docs/C11_VLA.md) are supported on all three bundled targets;
  [scalar atomics](docs/C11_ATOMICS.md) are supported on AMD64 and AArch64.
  See [C11 status](C11.md) for the limits of each feature, the
  [C11 conformance suite](docs/C11_CONFORMANCE.md) for clause-indexed positive
  and negative tests, the [ABI notes](docs/ABI.md) for aggregate
  classification, and the [C11 library inventory](stdlib/README.md) for the
  clause-by-clause runtime status.
  `-fsyntax-only` checks the implemented frontend subset, not all of ISO C11.
- The default hosted environment uses `stdlib = "cephyr"` and builds a
  self-contained **static** Linux executable with Cephyr's CRT and libc.
  `--freestanding` (or a freestanding triple/configuration) disables hosted
  `main`, defaults to `stdlib = "none"`, and injects no startup or library.
  Use `-nostdlib` or `stdlib = "none"` with an explicitly supplied runtime for
  other bare-metal programs, or with `-shared` for a shared object that does
  not require the bundled runtime.
- For a system CRT and libc, use `stdlib = "system"` and explicitly configure
  a target compiler-driver linker and its sysroot/flags as needed. Cephyr can
  request dynamic linkage and emit PIC; it does not supply a target dynamic
  loader, system headers, or a dynamic build of its own libc. Headers using
  unsupported compiler extensions may not parse.
- Each compilation obeys the native backend's MachineIR and frame limits.
  GNU driver extensions and later C standards are not emulated; run
  `cephyr --help` for supported flags.

## WebAssembly

The build generates the opcode table from the local wasmutils instruction
index. It needs no network access or source-tree generated include.

Cephyr can emit a finalized freestanding Core WebAssembly module directly
through [Limestone wasmutils](../../limestone/wasmutils/README.md). Select
`--target=wasm32-unknown-unknown` (or `--target=wasm32`). A single translation
unit can export externally linked C functions; static helpers stay private.

```sh
printf '%s\n' 'int add(int a, int b) { return a + b; }' > add.c
cephyr --target=wasm32-unknown-unknown add.c -o add.wasm
cephyr --target=wasm32-unknown-unknown -S add.c -o add.wat
node -e 'const m=new WebAssembly.Module(require("fs").readFileSync("add.wasm")); console.log(new WebAssembly.Instance(m).exports.add(20,22))'
```

This initial integer profile uses ILP32 for C integer types (`int` and
`long` are 32-bit, `long long` is 64-bit). It supports automatic integer
locals, fixed-signature functions (including direct calls and recursion),
returns, C integer conversions and operations, and lowered branches/loops.
Function arguments/results use Wasm `i32` up to 32 bits and `i64` above
that (JavaScript `BigInt`). The driver defaults to `a.wasm`. `-S` uses the
standard WAT printer; `-E`, `--emit-ast`, `-fsyntax-only`, and explicit
include paths are available. No standard headers are added automatically.
For binary capture from the embedding API, explicitly specify the Wasm
target and `-o -`. The CLI expects a binary output file.

The frontend lowers to Cephyr's typed control flow. The backend maps
automatic nonescaping scalar slots to Wasm locals, translates CFG edges
and parallel block-argument copies into a structured dispatcher, and
validates before publishing. The native Archon/ELF pipeline is unchanged.
There are no imports, start function, relocatable objects, cross-TU linking,
WASI, libc, explicit pointers/linear memory, aggregates, global storage,
floating-point, native plugins, or native optimization passes in this
profile. Unsupported features are errors, never native fallbacks.

A build intended for Wasm can set `-DCEPHYR_BUILD_NATIVE_RUNTIMES=OFF` to skip
building native Linux CRT/libc archives and avoid the native cross-compilers.
The ordinary default is still ON. This option does not turn off the
existing native machine-code backends. Run the focused regression with
`ctest --test-dir BUILD -R '^cephyr[.]wasm$' --output-on-failure`; it checks
execution as well when CMake finds Node.

### Freestanding C11 headers for Wasm

No standard headers are added automatically on the Wasm target. A separate,
header-only freestanding C11 set sized for the wasm32 **ILP32** model lives in
[`stdlib/wasm`](stdlib/wasm/README.md); opt in by adding its `include/`
directory with `-I` (explicit include paths are supported by the Wasm driver):

```sh
cephyr --target=wasm32 \
  -I cornerstone/Cephyr/stdlib/wasm/include \
  program.c -o program.wasm
```

For an installed compiler, point `-I` at the installed `stdlib/wasm/include`
directory. These headers describe 32-bit `long`, `size_t`, `int32_t`, and
`uint32_t`, and 64-bit `int64_t`/`uint64_t`; they are distinct from the bundled
LP64 Linux headers and must not be used for the native targets. Only the
integer typedef/limit facilities are usable: the Wasm profile still has no
imports, libc, or pointers/linear memory. The `cephyr.wasm` CTest above checks
header inclusion and target-correct ILP32 typedefs/limits, with Node runtime
assertions when Node is available, and skips those checks when the header set
is absent.
