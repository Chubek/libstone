# A CCAMR-defined machine through the TraceML SDK

This optional plugin takes annotated scalar CCAMR implementing a guest machine.
It compiles that interpreter into CESK-Theta and runs it with normal TraceML
metatracing, rather than calling a Lua interpreter on every guest operation.
It complements, rather than replaces, the native G-machine example.

Build in an aggregate configuration with SDK and Limestone enabled:

```sh
cmake -S . -B build/ccamr-sdk -DLIBSTONE_BUILD_COMPONENTS=OFF \
  -DLIBSTONE_BUILD_LIMESTONE=ON -DLIBSTONE_BUILD_TRACEML_SDK=ON \
  -DTRACEML_SDK_BUILD_CCAMR_MACHINE=ON -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
  -DLIMESTONE_ENABLE_PERSISTENT_CACHE=OFF -DLIMESTONE_ENABLE_NATIVE_FFI=OFF
cmake --build build/ccamr-sdk --target traceml-sdk traceml_sdk_ccamr
```

A request begins with the literal `ccamr-machine 1` line. The following lines
declare an `entry NAME`, stage bindings (`green NAME INTEGER`,
`blue NAME INTEGER`, `red NAME INTEGER`), and optionally `hot COUNT`
(`0` means interpretation only). One blank line separates the headers from
the CCAMR source. The bundled example should return 42 and record traced
iterations and a guard exit at threshold 1:

```sh
SDK="$PWD/build/ccamr-sdk/limestone/traceml/sdk"
P="$SDK/plugins/ccamr/traceml-ccamr-machine.so"
{
  printf '%s\n' 'ccamr-machine 1' 'entry dispatch' 'green program 2' \
    'blue bias 0' 'red remaining 8' 'red acc 0' 'hot 1' ''
  cat limestone/traceml/ccamr/counter-vm.lua
} | "$SDK/traceml-sdk" --plugin "$P" run ccamr.run
```

`ccamr.lower` accepts the same header without red inputs and returns a human-
readable CESK-Theta listing. The listing is not a reloadable tape format, so
the SDK makes these separate capabilities rather than claiming they can be
piped into one another. Each `ccamr.run` starts with fresh machine state and a
fresh trace cache; no machine, JIT code or continuation handle crosses the v1
byte-buffer ABI.
