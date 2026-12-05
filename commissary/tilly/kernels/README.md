# Tilly kernel inventory

`millstone/kernels` is an independently growing collection of MuLIB kernels:
one `mulib-*.h` header per kernel (plus a few internal headers in `detail/`).
Tilly binds a small curated subset into its loadable shim, but it must still
know about **every** kernel so a newly added upstream kernel is never silently
ignored.

## Files

| File | Owner | Purpose |
| --- | --- | --- |
| `registry.json` | `scripts/sync_kernels.pl` | machine-readable inventory of all known kernels |
| `CURATION.md` | `scripts/sync_kernels.pl` | human-readable curation guide and bound-kernel list |
| `../src/kernel_inventory.h` | `scripts/sync_kernels.pl` | generated C table compiled into `tilly-kernels.so` |
| `../src/kernel_bind.c` | maintainer | the curated, bound kernels + symbol table |
| `../src/kernel_manifest.c` | maintainer | the same kernels for Cephyr's interface emission |

All generated files are checked in. **Do not edit them by hand.**

## What a registry entry records

For each `mulib-*.h` header the sync script records:

- `name` — short kernel name (`mulib-aes-gcm.h` → `aes_gcm`)
- `header` — path relative to `millstone/kernels`
- `symbol` — proposed Tilly name (`kernel.aes.gcm`)
- `impl` — the `MULIB_IMPL_*` switch(es) that include the implementation
- `functions` — exported `mulib_*` functions detected in the header
- `state` — `bound` (compiled into the shim) or `available` (known, not bound)

## Workflow

```sh
# From commissary/tilly (or anywhere):
perl scripts/sync_kernels.pl --check   # read-only; exits 1 if out of date
perl scripts/sync_kernels.pl --sync    # add new kernels, drop removed ones
perl scripts/sync_kernels.pl --json    # print the inventory as JSON
perl scripts/sync_kernels.pl --verify  # with --sync, list unbound kernels
```

`--sync` prints the kernels it added, e.g.:

```
sync_kernels: 2334 kernels (6 bound, 2328 available), 1 added
  new kernel(s) added to Tilly:
    - mulib-tilly-selftest.h -> kernel.tilly.selftest (available)
```

Commit the regenerated `registry.json`, `CURATION.md` and
`src/kernel_inventory.h` together with the change.

## Promoting an `available` kernel to `bound`

Binding is a reviewed, manual step because a kernel must compile both with the
host C compiler and with Cephyr's `--emit-interface=sexp` (Cephyr's host
x86-64 backend rejects the by-value aggregate ABI used by some headers):

1. Add `#define <MULIB_IMPL_*>` and `#include "<header>"` to both
   `src/kernel_bind.c` and `src/kernel_manifest.c`.
2. Add `TILLY_KERNEL_SYMBOL(...)` rows in `kernel_bind.c`.
3. Rebuild; `build/tilly-kernels.sexp` must still be emitted successfully.
4. Re-run `--sync`: the kernel's `state` becomes `bound` automatically.

## CI

`.github/workflows/ci.yml` has a `tilly-kernels` job that runs the script on
every pull request and push:

1. `--sync` detects a newly added kernel and adds it to Tilly's inventory in
   the working tree.
2. `git diff --exit-code` fails if the generated files were not committed, and
   uploads the required diff as an artifact.
3. `--check` verifies the committed inventory is current and that no bound
   kernel disappeared upstream.

The standalone regression test is `tests/sync_kernels.sh`, wired into
`make test` and CTest.
