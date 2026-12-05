# Tilly SDK workspace

This directory holds the SDK-facing material for Tilly. The **public C ABI
lives in `../include/tilly/`**; `../include/tilly/SDK.md` is the guide.

## Layout

| Path | Contents |
| --- | --- |
| `../include/tilly/TillyCore.h` | status, spans, strings, dynamic values |
| `../include/tilly/TillyDiagnostics.h` | records, sinks, rendering |
| `../include/tilly/TillyFrontend.h` | source to form forest |
| `../include/tilly/TillyLoader.h` | module catalogue, preludes, aliases |
| `../include/tilly/TillyDirective.h` | callable surface and argument specs |
| `../include/tilly/TillyEnviron.h` | scopes and frames |
| `../include/tilly/TillyIntrin.h` | native callables |
| `../include/tilly/TillyFFI.h` | shared-library access |
| `../include/tilly/TillyKernel.h` | millstone/kernels binding through Cephyr |
| `../include/tilly/TillyExecutor.h` | run loop and budgets |
| `../include/tilly/TillySDK.h` | aggregate lifecycle |
| `../kernels/registry.json` | generated inventory of every millstone kernel |
| `../scripts/sync_kernels.pl` | keeps that inventory in sync with `millstone/kernels` |

## Build artefacts

A normal build in the parent directory produces:

- `../build/tilly` — the CLI, linked against the SDK implementation in
  `../src/sdk/`.
- `../build/tilly-kernels.so` — the millstone kernel shim.
- `../build/tilly-kernels.sexp` — the Cephyr declaration interface used to
  validate and bind the shim.
- `../src/kernel_inventory.h` — generated C catalogue of all known kernels,
  compiled into the shim (`tilly kernels --inventory`).

## Tests

Standalone unit tests live in `../tests/sdk/`. They compile each module with
the exact ABI headers and no CLI dependency:

```sh
cd ..
sh tests/sdk/run.sh build/tilly .
```

## Coordination record

The eight-worker implementation wave used a blotter at
`/dev/shm/tilly-expand`. Its snapshot is copied here when preserved:
`blotter/` contains the manifest, worker records, contracts, verdicts and the
append-only journal. The protocol is documented in
`../src/sdk/CONTRACT.md`; `../tools/blotter.py` is the tool.
