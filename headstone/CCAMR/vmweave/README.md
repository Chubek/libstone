# VMWeave specifications

* `ccamr_bytecode.lua` — reviewed VMWeave description of the CCAMR tape ABI:
  all 62 opcodes pinned to `amalgam8/Opcodes.am8` /
  `include/ccamr/generated_opcodes.hpp`, operand arity, flow and scalar ABI
  fields. The generated C is a structural tape validator, not a Lua executor.
  `include/ccamr/tape.hpp` lowers verified bytecode into this exact ABI
  (`lower_to_tape`), rejects instructions it cannot encode, and
  `include/ccamr/vmweave_runtime.hpp` executes the validated tape: an
  independent cell interpreter for the side-effect-free value subset, and a
  decoded-tape path through the reference machine for tables, calls,
  closures/upvalues, varargs, metamethods, multi-results and coroutines. See
  `docs/backends.md` for the differential results and for why the generated
  translation unit is not embedded as a header. `generated/` holds the checked
  in, non-consumer `vmweave-cli --generate` artifact for provenance.
* `integer_prototype.lua` + `integer_prototype.tape` — the pre-existing
  `(20 + 1) * 2` smoke path for the VMWeave tool. Not CCAMR bytecode.

Reproduce out of tree (the consumer never runs a generator):

```sh
VMWEAVE=/mnt/nvme/libstone/build/llsynth-vmgen-limestone-mk/vmweave/vmweave-cli
"$VMWEAVE" --check vmweave/ccamr_bytecode.lua
"$VMWEAVE" --generate -o /tmp/ccamr-vmweave vmweave/ccamr_bytecode.lua
```

`tests/backend_test.cpp` checks opcode-number and operand-arity agreement
across Amalgam8, the generated header, this spec and the runtime table,
round-trips lowered tapes, rejects malformed tapes, differential-tests the
executable subset against the reference interpreter, and validates/regenerates
the spec when the CLI is available (clean skip otherwise).
