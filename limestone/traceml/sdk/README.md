# TraceML native extension SDK (v1)

The SDK is a host for separately compiled extensions, not a second interpreter.
It does not replace TraceLambda, MetaKrivine, or CESK-Theta. A plugin assigns
each operation a versioned input and output format. The host can load several
plugins and compose compatible operations without linking in their runtimes.

## Build and run

From the repository root:

```sh
cmake -S limestone/traceml/sdk -B build/traceml-sdk -DTRACEML_SDK_BUILD_TESTS=ON
cmake --build build/traceml-sdk -j
ctest --test-dir build/traceml-sdk --output-on-failure
```

The standalone build uses the repository's Tourchstone dynload, dyninvoke and
Yellowstone qBFD. It requires the metatk headers in the normal
`third_party/metatk` location or `-DLIBSTONE_METATK_SOURCE_DIR=...`. For the
repository-wide build use `-DLIBSTONE_BUILD_TRACEML_SDK=ON` instead.
Native calls need a dyninvoke execution backend for the host ABI. This series
tests Linux AMD64 SysV; other hosts without a calling backend fail explicitly.

`cmake --install build/traceml-sdk --prefix /your/prefix` installs the binary,
headers and CMake package. Use `find_package(TraceMLSDK CONFIG REQUIRED)` and
link `TraceMLSDK::plugin` (header-only for plugin authors) or
`TraceMLSDK::host` (C++20 embedding API). The equivalent in-tree targets are
`traceml_sdk_plugin` and `traceml_sdk_host`.

The test fixture exercises dispatch and is not an abstract machine:

```sh
sdk="$PWD/build/traceml-sdk/traceml-sdk"
plugin="$PWD/build/traceml-sdk/tests/libtraceml_sdk_good.so"
"$sdk" --plugin "$plugin" list
printf 'payload\n' | "$sdk" --plugin "$plugin" run fixture.lower
printf 'payload\n' | "$sdk" --plugin "$plugin" pipe text/v1 fixture.lower fixture.exec
```

Supply one `--plugin /absolute/path` per native module. `list` prints plugin
ID, kind, capability ID, input format, and output format as TSV. `run` dispatches
one capability directly. `pipe` checks every format transition before it invokes
any plugin, then runs the stages in order; a non-OK result stops the pipeline.
Input and output are bytes, so text encodings and embedded NULs are not special
to the host. Diagnostics go to stderr. Non-OK statuses are process exit codes;
the CLI uses 64 for usage errors. There is no auto-discovery or network loader.

## Write a plugin

1. Include `<traceml/sdk.h>` from C or C++. Export exactly
   `traceml_sdk_query_v1` with C linkage and `TRACEML_SDK_EXPORT`. Return a
   stable descriptor and table from static storage. Fill the struct sizes using
   `sizeof`. V1 requires the exact declared structure sizes; a layout change
   requires a new query symbol. The host checks descriptor sizes, non-null
   fields, IDs, and capability kinds before it registers the plugin.
2. Choose globally unique capability IDs, for example `toy.lower`, and
   fully specified, versioned data format IDs, for example `toy/tape+v1`.
   They are nonempty ASCII tokens up to 127 bytes; permitted punctuation is
   `_.-+:/`. IDs collide across plugins and collisions are errors. Formats are
   nominal, not negotiated. Write down their encoding, validity constraints,
   and semantics; equal names alone cannot prove compatibility.
3. Implement each callback to take a borrowed request buffer plus caller-owned
   output and diagnostic sinks. Do not retain, free or mutate the input or
   descriptors. Sinks copy each chunk synchronously. An input may be empty; its
   pointer is not dereferenceable if its size is zero. The same applies to a
   zero-length sink write. Stop writing on sink failure. Ensure all callbacks
   return normally across the C ABI: catch C++ exceptions inside the plugin.
   A non-OK result discards all output but normally retains diagnostics.
4. Compile as a shared library and pass its absolute path to the host. A
   runnable C example covering all seven capability kinds is in
   [tests/fixture.c](tests/fixture.c). Real frontends should parse using their
   grammar (such as a Firestone LibLR grammar), preserve source positions in
   diagnostics, and validate the machine tape before emitting it. No LibLR
   C++ templates or parser objects cross the SDK boundary.

| Capability kind | Intended contract |
| --- | --- |
| FRONTEND | Source bytes to a documented, versioned machine tape or IR |
| MACHINE | A tape/argument envelope to results and optional machine observations |
| BACKEND | Checked IR to a named output artifact, e.g. assembly text |
| ANALYSIS | Tape or IR to a documented facts/report encoding |
| REWRITE | Tape or IR to transformed data; report preconditions or failure |
| VALIDATION | Check representation invariants; return REJECTED on a definite rejection |
| VERIFICATION | Check a stated semantic property; distinguish proven, refuted and unknown |

A validator that passes its input through unchanged on OK can act as a checked
pipeline stage. A verifier should return OK only when its advertised obligation
is discharged, REJECTED when it is refuted, and UNKNOWN when it cannot decide.
Reserve INVALID_INPUT for a malformed request and FAILED for a runtime or
internal error. The registry does not certify third-party verifiers or treat
running out of fuel as proving a property.

## Trust and current boundary

Use only trusted native plugins. Dynamic loading can execute constructors,
and publishing a matching descriptor is not a security boundary, a proof of
calling convention, or an isolation mechanism. The SDK uses dynload for eager,
local native loading and dyninvoke for fixed-signature query and capability
calls. It keeps modules owned for the registry's lifetime. Don't concurrently
share one registry or a non-thread-safe plugin without external synchronization.

The host bounds copied bytes (16 MiB request, 16 MiB response, and 64 KiB
diagnostics by default). These limits do not bound plugin CPU time, memory,
filesystem access, or effects. A runtime plugin should implement its own
execution budgets. For untrusted code, run a separately sandboxed worker
rather than loading the module into the host.

V1 machine capabilities are synchronous. A CCAMR-authored interpreter can be
packaged as a native adapter that compiles or interprets its checked semantics
on each request, or ships a precompiled tape; the SDK itself does not import
raw CCAMR scripts as native plugins. A plugin can return traces via its declared
format, but the generic host does not add JIT, OSR, or deoptimization to an
unrelated machine. An incremental stepping/OSR protocol can be built inside a
machine adapter or standardized separately.

## Machine examples

- [G-machine](plugins/gmachine/README.md): a standalone LibLR frontend and lazy
  graph reducer, with analysis, rewrite and verification capabilities.
- [CCAMR-defined machine](plugins/ccamr/README.md): compile an annotated scalar
  interpreter into CESK-Theta and execute it through a dynamically loaded SDK
  adapter, including its metatracing counters.
