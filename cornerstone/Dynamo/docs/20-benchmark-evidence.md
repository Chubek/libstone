# Opt-in Mahak benchmark evidence

## Scope and validation

On 2026-12-03, a user explicitly authorized a benchmark. Benchmarking remains
opt-in: this did not change an example, CI gate, or default workflow.
The source checkout was at `38c27fcf4c55d863516da7f45205bc81a5e3cd94`;
`git diff --name-only master -- cornerstone/Dynamo moonstone/mahak` was empty.
The checkout had unrelated changes outside those paths. The executable was an
**existing** Debug build, not a fresh build made for this measurement; its
exact source/build provenance was not independently established. Consequently
this is an observation of that executable, not a definitive performance
baseline for the commit.

Mahak 0.1.0 was available at
`/mnt/nvme/libstone/build/libstone-root/moonstone/mahak/mahak`. From the
repository root, these non-measuring checks succeeded:

```sh
build/libstone-root/moonstone/mahak/mahak validate moonstone/mahak/suites/dynamo-ir.json
cornerstone/Dynamo/driver/dynamo bench --plan \
  --mahak /mnt/nvme/libstone/build/libstone-root/moonstone/mahak/mahak \
  --format json
```

Validation reported one target and four benchmarks; the plan listed all four.
Neither validation nor planning is a measurement.

## Measurement

The following explicit command ran **only** the stack-VM case, using a fresh
temporary store and work root on a separate filesystem:

```sh
mkdir /mnt/warble/tempdir/opencode/dynamo-w18-bench-O6WaHVA2/work
build/dynamo-corrective/dynamo bench \
  --mahak /mnt/nvme/libstone/build/libstone-root/moonstone/mahak/mahak \
  --benchmark stack-vm-execution \
  --store /mnt/warble/tempdir/opencode/dynamo-w18-bench-O6WaHVA2/store \
  --work-root /mnt/warble/tempdir/opencode/dynamo-w18-bench-O6WaHVA2/work \
  --format json
```

The parent temporary directory was freshly allocated with `mktemp -d`. The
command exited 0; session `75d10e5538cc94bf` and the case were `completed`.
The `value == 42` JSON oracle passed; the command reported a valid returned
stack program with four steps. The suite specifies one warm-up and five
repetitions. Mahak recorded five valid `wall` observations, in order, of
**86,985,207; 86,814,116; 86,113,540; 86,652,460; 85,927,008 ns**.
These are end-to-end CLI wall times, including startup and validation, not
isolated VM instruction timings. The warm-up is excluded from those five.
No other suite case was measured in this session.

The complete session, including raw observations and command outputs, was
written to
`/mnt/warble/tempdir/opencode/dynamo-w18-bench-O6WaHVA2/store/sessions/75d10e5538cc94bf.json`;
that local temporary location is not a permanent archive. The suite reports
manifest version `2.0.0` and digest `4f6bd75764a5911`.

Environment reported by Mahak: Linux x86-64, kernel `6.18.52-1-lts`,
Intel Core i7-11700K, 8 physical/16 logical CPUs, affinity 0–15, CPU frequency
policy `powersave`, `CLOCK_MONOTONIC`, `/usr/bin/cc` GCC 16.2.1. The Dynamo
build cache reports `CMAKE_BUILD_TYPE=Debug` and `/usr/bin/c++`. No isolation
or frequency stabilization was established; machine load may affect timings.

SHA-256 identities for the actual files:

| File | SHA-256 |
| --- | --- |
| `build/dynamo-corrective/dynamo-host` | `722de9843a7987986088146fd7ac6fa9ceea04f613d207cb665f9c9dae1e1c5a` |
| Mahak executable | `8088ea30e23b0c8b7b7bf1373362eaa85b6da33a81c45f6b3c421e4c3bc84791` |
| `cornerstone/Dynamo/driver/dynamo` | `c40825a891e2436c3b39558de9f4548023ea24361fe2d17e1c35fae759fb3d3e` |
| `moonstone/mahak/suites/dynamo-ir.json` | `fd166a9b4a0d0809b0af8a87d796d06bb382aaf27d67ebc20ba5fc4b250e2f2e` |

This single session is not evidence of an improvement, regression, universal
correctness, or performance of the other three cases. Compare independently
recorded sessions only with compatible execution fingerprints and uncertainty
as described in [07-benchmarking.md](07-benchmarking.md).

## Reproducing

In a full checkout, configure and build the standalone driver and supply an
existing or separately built Mahak executable. Use a fresh writable output
directory, and run measurements only when explicitly requested:

```sh
cmake -S cornerstone/Dynamo/host -B /path/to/dynamo-build -DCMAKE_BUILD_TYPE=Debug
cmake --build /path/to/dynamo-build --target dynamo -j2
mahak validate moonstone/mahak/suites/dynamo-ir.json
mkdir -p /path/to/new-session/work
/path/to/dynamo-build/dynamo bench --plan --mahak /path/to/mahak --format json
/path/to/dynamo-build/dynamo bench --mahak /path/to/mahak \
  --benchmark stack-vm-execution --store /path/to/new-session/store \
  --work-root /path/to/new-session/work --format json
```

The machine's NVMe filesystem was full during this investigation, so a fresh
build there was not attempted; build and session paths must have adequate free
space. The reproducibility commands describe a fresh build rather than claiming
the pre-existing measured binary was built by those commands.
