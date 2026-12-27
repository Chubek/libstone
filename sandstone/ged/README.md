# GED — Global Encoder/Decoder

GED is Sandstone's profile-driven **instruction codec runtime**, implemented
in C++20 with a C11 embedding ABI. EDIR 0.2 is the normalized instruction
description and reference codec; GED compiles immutable context-specific
sessions, owns profile and provider registries, adds bounded accelerators,
and connects the resulting instructions to the other Sandstone components.

    ArchML (.am) ─────┐
    SimpleISA (.isa) ─┼─ EDIR model / validated adapters ── GED Runtime
    DSymspec catalog ─┘                                      │
                  ┌─────────────────────────────────────────┼──────────────────────┐
                  │                                         │                      │
               C/C++ SDK                               SandAS .ged          SandSLAB emitter
                  │                                         │                      │
           decode / streams                           source expansion       layout / fixups
                  └─────────────────────────── verified bytes ────────────────────┘
                                                        │
                                                    ObjChain

GED does not implement a second architecture grammar, compiler IR, assembler
layout engine, object linker, or instruction simulator. The EDIR model is the
source of truth for concrete codec forms. DSymspec forward recipes remain
external declarations unless the embedding application supplies a trusted
provider; GED never pretends that a source recipe has a reversible decoder.

## Build and install

From the repository root, after applying EDIR 0.2:

```sh
cmake -S sandstone/ged -B build-ged -DGED_BUILD_TESTS=ON
cmake --build build-ged -j
ctest --test-dir build-ged --output-on-failure
cmake --install build-ged --prefix "$HOME/.local"
```

Options:

| Option | Default | Effect |
|---|---|---|
| GED_BUILD_ADAPTERS | ON | ArchML, SimpleISA, DSymspec catalog import |
| GED_BUILD_TOOLS | ON | `ged` command-line tool |
| GED_BUILD_TESTS | BUILD_TESTING | Regression tests |
| GED_USE_BUNDLED_EDIR | ON | Use checkout EDIR if an installed package is unavailable |
| BUILD_SHARED_LIBS | OFF | Shared instead of static GED/EDIR core |

To verify the real Sandstone integration without enabling the DSymspec
generator, use a checkout with the usual Sandstone third-party dependencies:

```sh
cmake -S sandstone -B build-sandstone -DSANDSTONE_BUILD_GED=ON \
  -DSANDSTONE_BUILD_OBJCHAIN=ON -DSANDSTONE_ASSEMBLER_DSYMAS=OFF \
  -DGED_BUILD_TESTS=ON -DOBJCHAIN_WITH_XTL=OFF
cmake --build build-sandstone -j
ctest --test-dir build-sandstone -R '^ged\.' --output-on-failure
```

ObjChain currently targets Linux ELF. Other consumers are optional. A lean
installation can build with `-DGED_BUILD_ADAPTERS=OFF -DBUILD_SHARED_LIBS=ON`.
EDIR 0.2 is required (install it or use the bundled source); the earlier 0.1
release does not contain the checked streaming and relocation interfaces.

## CLI examples

```sh
ged --help
ged references
ged forms ref:rv64-mini
ged encode ref:rv64-mini rv64.add 1 2 3
# b3003100
ged decode ref:rv64-mini b3003100
# rv64.add 1 2 3 [4]
ged relocate ref:rv64-mini rv64.beq 0x1000 1 2 @loop -- loop=0x1008
# 63842000

ged import isa sandstone/isa/riscv64.isa rv64.edir --binary
ged inspect rv64.edir
ged --cache 256 --byte-table stream ref:wasm-mini program.bin
cat program.bin | ged stream ref:wasm-mini - 0x1000
ged reencode ref:wasm-mini 418300 canonical
# 4103
ged reencode ref:wasm-mini 418300 exact
# 418300
```

Use `--mode`, repeated `--feature`, and `--no-defaults` before the command to
select an explicit architectural context. `stream` reads raw bytes from a file
or from standard input with `-`. Its optional offset is an unsigned decimal or
`0x` hexadecimal address for the first byte; it does not seek into the input.
CLI streams use bounded reads and stop on the first invalid, unsupported or
truncated instruction. Decoded instructions go to standard output, and decode
errors report their address on standard error. There is no implicit discard,
architecture guessing or external plugin execution.

## Public SDK

See [SDK.md](SDK.md) and [examples](examples/). The installed CMake package
exports `Sandstone::GED` and optional `Sandstone::GEDAdapters`.

## Coverage and limits

The supplied EDIR reference profiles are deliberately small, independently
specified examples. The source adapters import the 23 populated ArchML and
23 populated SimpleISA profiles, not every instruction of every architecture.
Unrepresentable or text-only forms remain explicit. Native callbacks are
trusted extension code and cannot be sandboxed by GED. GED's byte table
covers exact one-byte input and its memoization cache is opt-in. Neither
requires CPU intrinsics or JIT; neither claims a speedup without benchmarking.
Object relocations, layout and relaxation remain with ObjChain/SandAS.
