# VMWeave specifications

* `ccamr_bytecode.lua` — reviewed VMWeave description of the CCAMR tape ABI:
  all 64 opcodes pinned to `amalgam8/Opcodes.am8` /
  `include/ccamr/generated_opcodes.hpp`, operand arity, flow and scalar ABI
  fields. `package_runtime.py` takes the opcode switch and metadata emitted
  by `vmweave-cli --generate` and writes the checked-in
  `include/ccamr/generated_vmweave_dispatch.hpp`, a
  C++17 header with no linked dependencies.
* `include/ccamr/tape.hpp` lowers verified bytecode into the pinned tape ABI.
  `include/ccamr/vmweave_runtime.hpp` fetches from that tape and uses the
  generated switch to select statically bound handlers for scalar and managed
  operations. The frame, value, GC and Lua opcode semantics are shared with
  the reference interpreter. Its bytecode projection provides verification,
  constants, upvalues and other frame metadata; tape-owned frames fetch their
  instructions exclusively from tape cells. Any separately loaded bytecode
  uses the reference dispatcher and is reported as `mixed_dispatch`.
  Tape ABI 4 carries the `SAFEPOINT` live-slot cleanup flag. It rejects
  bytecode `JMP` with goto/live-local metadata; compiled source-level gotos
  with that metadata resolved during IR lowering can use generated dispatch.
* `integer_prototype.lua` + `integer_prototype.tape` — the pre-existing
  `(20 + 1) * 2` smoke path for the VMWeave tool. Not CCAMR bytecode.

Reproduce out of tree (the consumer never runs a generator):

```sh
out=$(mktemp -d)
vmweave-cli --check vmweave/ccamr_bytecode.lua
vmweave-cli --generate -o "$out" vmweave/ccamr_bytecode.lua
python3 vmweave/package_runtime.py "$out" "$out/generated_vmweave_dispatch.hpp"
cmp "$out/generated_vmweave_dispatch.hpp" include/ccamr/generated_vmweave_dispatch.hpp
```

`tests/backend_test.cpp` checks opcode-number and operand-arity agreement
across Amalgam8, the generated header, this spec and the runtime table,
round-trips lowered tapes, rejects malformed tapes, differential-tests the
verified tape against the reference interpreter, and compares the packaged
C++ header to a fresh generation when the CLI is available.
