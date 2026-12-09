# Runtime kernel example root

This directory is a `TILLY_KERNEL_PATH` root with one CCAMR manifest:

- `.tilly` declares `namespace = "example"` and sets `inline = "wrap"` (the
  default), so `static inline` definitions are usable.
- `math.h` provides `increment(int)`. With the default affixes the import name
  `kernels.example.math` maps to `math.h`; after
  `G:ImportKernel(KLocal){kernels.example.math};` the function is callable as
  `KLocal:increment{41}`.

The repository also ships the `millstone/kernels` root, which exposes the
`mulib` namespace. Its manifest derives `MULIB_IMPL_*` macros and configures a
`library_root` for companions; the popcount example only needs its header.

From the libstone root:

```sh
export TILLY_KERNEL_PATH="$PWD/mortarstone/tilly/examples/kernels:$PWD/millstone/kernels"
TILLY_ALLOW_NATIVE_KERNELS=1 TILLY_CEPHYR=/path/to/cephyr \
  mortarstone/tilly/build/tilly run mortarstone/tilly/examples/RuntimeKernels.tly
```

The program prints `8` and then `42`. `check` and `inspect` still require
Cephyr and the trust flag, but they do not need a host C compiler; only `run`
builds and loads the bridge. See the "Runtime imports from C headers" section
of the main Tilly README for the manifest fields, search order, and ABI
limits.
