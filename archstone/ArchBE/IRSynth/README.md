# IRSynth — ArchBE's synthesis subsystem

This is the canonical native proof-engine source tree for ArchBE's
**IRSynth** pipeline, not a second implementation or an empty facade.

* `include/archbe/IRSynth.hpp`: actual Henpeck general-HOL synthesis,
  equivalence proof/admission, EquinoxNG rewriting, sfsexp request parsing and
  independent artifact replay.
* `src/besynth.cpp`: native BESynth executable, the proof-producing engine
  used by the high-level IRSynth pipeline.
* [Python IRSynth package](python/archbe/irsynth): target admission, synthesis
  orchestration, scheduling, physical register allocation, exact native
  encoding, selector-bank generation, PGO, and Extens1bl script policies.
* [Dedicated CLI](../tools/irsynth): synthesis, verification, selector banks,
  target inventory and profile collection.
* [Tests](../tests/test_archbe.py): live proofs, generated C99, exact
  encoder/decoder execution, profile changes, tamper rejection and scripts.

## Build and exercise

From the repository root:

```sh
make -C archstone/ArchBE/IRSynth check
cd archstone/ArchBE
../ArchML/tools/archmlc ../ArchML/stdspec/riscv/rv64im.arch -o /tmp/rv64im.archdb
tools/irsynth synthesize /tmp/rv64im.archdb examples/double.json -o /tmp/double
tools/irsynth verify /tmp/rv64im.archdb /tmp/double
tools/irsynth profile /tmp/rv64im.archdb examples/measurements.json --hot-count 100 -o /tmp/profile.json
tools/irsynth synthesize-bank /tmp/rv64im.archdb examples/bank.json -o /tmp/bank
tools/irsynth verify-bank /tmp/rv64im.archdb /tmp/bank
```

For CMake, build the parent ArchBE project and link `ArchBE::IRSynth`;
include `<archbe/IRSynth.hpp>`. `ArchBE::BESynth`, the older
`<archbe/BESynth.hpp>`, and the native `besynth` executable remain compatible.
The Python SDK is `from archbe.irsynth import IRSynth, ProfileCollector`.
`from archbe import IRSynth` and the old `archbe.backend`, `archbe.bank`, and
`archbe.extensions` imports resolve to the same implementations. The Python
module can also be run with `python3 -m archbe.irsynth`.

In IRGen, use `options={"irsynth": {...}}` for the `IRSynth/` artifact
prefix; the legacy `besynth` option still emits `BESynth/`. The proof data
and bytes are identical for the same query. Never combine both options.

See the [parent manual](../README.md) for the exact proof claim, wire
formats, supported architecture semantics, and limitations. IRSynth's
current synthesized fragments are bounded pure scalar register code, not
general CFGs or hardware correctness proofs.
