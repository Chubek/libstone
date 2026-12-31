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

## Native literals and constant-count shifts (compiler clients)

The original fragment profile treats remaining literals as caller-supplied
register live-ins. For a compiler such as Cephyr, set `literal_policy="native"`
in a Python call, JSON query, selector-bank query or IRGen synthesis options.
This policy never inserts a literal live-in: constants either become exact
encoded immediates or are materialized by instructions described in the target
ArchDB. Unsupported materialization fails rather than inventing a register or
instruction. The default profile and its bundle wire format remain unchanged.

```sh
tools/irsynth inventory /tmp/rv64im.archdb --literal-policy native
tools/irsynth synthesize /tmp/rv64im.archdb examples/native-literal.json -o /tmp/native
tools/irsynth verify /tmp/rv64im.archdb /tmp/native
```

```python
bundle = sdk.synthesize(db, ["x"], ["add", "x", 2048],
                        operations=["add"], literal_policy="native")
assert sdk.verify(db, bundle)
```

Omitting `constants` in this profile infers the distinct source literals (at
most four), and records them in `Selection.json`. An explicit constant list
remains the exact bounded grammar inventory. `ProfileCollector(db,
literal_policy="native")` and CLI `profile --literal-policy native` also
admit samples for the new native forms. The concrete planner prefers an
encodable immediate to loading a literal, and uses the existing profile cost
among equivalent forms. Its Henpeck search cost is per semantic operator, not
an optimality proof for the complete multi-instruction machine fragment.

Admission uses the exact ArchSem expression, operand kinds and widths, and
read/write effects. The in-tree RISC-V 32/64 profiles demonstrate:

* signed 12-bit `ADDI`, `ANDI`, `ORI`, `XORI` only when sign extension restores
  the exact requested word (e.g. 64-bit all-ones is `-1`, not `4095`);
* audited `LUI` and a signed low correction for representable 32-bit patterns;
  wider RV64 values use a zero register seed and base-2^k shift/add chunks,
  falling back to checked register doubling if no immediate shift exists;
* constant `SLLI`, or masked `SLL`/`SRL` with an explicitly in-range literal
  count. Shift grammar productions fix that count, rather than letting an
  arbitrary variable become the count of a masked machine operation.

`(shl 1 7)` in the `operators` list of `Query.sexp` is a cost-1 production
with a fixed second argument of 7, which must be in the declared constants
and strictly less than the word width. Two-field legacy grammar productions
are unchanged. Native register shifts with dynamic counts, or counts outside
the target word width, are not admitted as equivalent total source shifts.

The replayer checks Henpeck's original equation and reconstructs the exact
scheduled data dependencies, register assignments, encoded operands and
literal values. `Selection.json` lists actual clobbered registers; only
parameters are in `live_ins`. Hardwired zero is read, never allocated or
written. The C99 evaluator incorporates immediate and materialization steps.
Tests compare independent RISC-V binary decoding/execution, the ArchML
executor and independent source arithmetic (including randomized initial
registers), and compile emitted C99 with strict warnings. This is still a
straight-line fragment contract, **not** a function ABI or a hardware proof.

See the [parent manual](../README.md) for the exact proof claim, wire
formats, supported architecture semantics, and limitations. IRSynth's
current synthesized fragments are bounded pure scalar register code, not
general CFGs or hardware correctness proofs.
