# Regenerating the YASS job phases

[`JobPhases.am8`](../amalgam8/JobPhases.am8) defines the native SDK's
phase order: parse, synthesize, verify, emit, complete. The SDK checks
the current phase before doing work and uses the generated
`yass_phase_after` helper to advance only after success. Both the Tilly
host and the native bootstrap link the same SDK.

Ordinary builds compile the checked-in `amalgam8/JobPhases.hpp`. Build the
Amalgam8 compiler from the same Libstone checkout to regenerate or verify
this header:

```sh
# From the Libstone root:
cmake -S cornerstone/Amalgam8 -B build/amalgam8 \
  -DAMALGAM8_BUILD_TOOLS=ON -DAMALGAM8_BUILD_TESTS=OFF
cmake --build build/amalgam8 --target amalgam8
make -C cornerstone/YASS regenerate-amalgam8
make -C cornerstone/YASS check-amalgam8
```

Set `AMALGAM8` to an absolute executable path if you built the compiler
elsewhere. `regenerate-amalgam8` invokes `amalgam8 --api` on the DSL file.
`check-amalgam8` runs it on a temporary copy and compares the output
byte for byte. Commit the DSL and its generated header together.
