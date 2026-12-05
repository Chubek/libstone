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
