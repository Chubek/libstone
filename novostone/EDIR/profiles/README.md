# Reference EDIR profiles

These JSON profiles are generated from the C++ builders in
`../src/reference.cpp`. They are deliberately small independent reference
examples for consumers; the runtime does not special-case these profile
names. Use `edir-reference --list` to enumerate them.

- `rv64-mini`: fixed RV64I add/sub/addi/beq plus C.NOP/C.ADDI; scattered signed branch field and explicit standard parcel length classification.
- `aarch64-mini`: add shifted-register with shift amount zero, B, RET, NOP; fixed four-byte classification.
- `x86-64-mini`: register-only REX.W ADD, MOVABS integer immediate, short and near jump, NOP, RET.
- `wasm-mini`: signed integer constants, ULEB indices/branch depths, ADD and END; accepts spec-valid LEB padding while emitting minimal canonical bytes.
- `ebpf-mini`: register ADD64, two-slot LDDW and EXIT; classify single-slot and two-slot instructions.
- `ppc64be-mini`: big-endian ADDI and BLR; fixed four-byte classification.

A profile lists only the concrete instruction forms that it specifies.
The Wasm profile does not construct or validate an entire Wasm module.
The eBPF profile does not perform verifier-style program analysis.
All these profiles describe encoding, not full instruction semantics.
Reproduce the JSON with `edir-reference PROFILE OUTPUT`. The golden tests
also compare shipped files to their builders and check independent byte
vectors and round trips. GNU as/objcopy is an additional x86 oracle on
a supported host.
