# Reference EDIR profiles

These JSON profiles are generated from the C++ builders in
`../src/reference.cpp`. They are deliberately small independent reference
examples for consumers; the runtime does not special-case these profile
names. Use `edir-reference --list` to enumerate them.

- `rv64-mini`: fixed RV64I add/sub/addi/beq plus C.NOP/C.ADDI; scattered signed branch field.
- `aarch64-mini`: add shifted-register with shift amount zero, B, RET, NOP.
- `x86-64-mini`: register-only REX.W ADD, MOVABS integer immediate, short and near jump, NOP, RET.
- `wasm-mini`: signed integer constants, ULEB indices/branch depths, ADD and END instruction fragments.
- `ebpf-mini`: register ADD64, two-slot LDDW and EXIT.
- `ppc64be-mini`: big-endian ADDI and BLR.

A profile lists only the concrete instruction forms that it specifies.
The Wasm profile does not construct or validate an entire Wasm module.
The eBPF profile does not perform verifier-style program analysis.
All these profiles describe encoding, not full instruction semantics.
Reproduce the JSON with `edir-reference PROFILE OUTPUT`. The golden tests
also compare shipped files to their builders and check independent byte
vectors and round trips. GNU as/objcopy is an additional x86 oracle on
a supported host.
