# SemaSynth

SemaSynth compiles a YASS `joint_sygus` profile into a specialized synthesizer.
One generated executable solves two specifications with the same frozen
grammar. Each solution is a pair: a DFA transition and the evaluator for
one guarded accumulator instruction.

## Model

The DFA starts in state `false`, reads left to right over `{0, 1}`, and accepts
if its final state is `true`. A trace's acceptance controls a single update to
the two-bit accumulator `x` using the two-bit operand `y`.

| Problem | Transition on `0` | Transition on `1` | Accepted two-symbol traces | Accepted update |
|---|---|---|---|---|
| `odd-add` | Keep state | Toggle state | `01`, `10` | `(x + y) mod 4` |
| `some-sub` | Keep state | Set state to `true` | `01`, `10`, `11` | `(x − y) mod 4` |

Rejected traces leave `x` unchanged. The typed interface is
`next : Bool × Bool → Bool` and `exec : BV2 × BV2 × BV2 → BV2`, with
arguments `exec(mask, x, y)`. The constraints fold the **synthesized** `next`
over two input symbols, then select which evaluator equation must hold:
`exec(#b11, x, y)` performs the update on acceptance and
`exec(#b00, x, y)` preserves `x` on rejection. The acceptance predicate is
also specified separately, so a candidate cannot make the update vacuous
by rejecting every trace.

The obligations cover both DFA states, both input symbols, all four
length-two traces, and every pair of two-bit operands. There are no input
assumptions. The proof does not cover other trace lengths, masks `#b01` and
`#b10`, other widths, or instruction sequences. Search uses the typed
grammar in `grammar.sl.in`, with height 3 and a 256-tuple limit for this demo.
The two `*.spec.sl` files supply the constraints; the
second task changes both semantics without changing the grammar.

## Run and inspect

From the repository root, with the
[native YASS build prerequisites](../../cornerstone/YASS/README.md#build-and-run):

```sh
make -C flintstone/SemaSynth check
```

The target builds native YASS, assembles the profile and complete SyGuS
queries, and calls `yass-native generate` to compile `generator/SemaSynth`.
It runs `synthesize` and then `replay` as separate processes for each task.
Replay checks the selected terms against the frozen grammar, replays the
Henpeck/LibProof certificate against the current query, and independently
asks SMTLIB2 whether the counterexample formula is unsatisfiable.

The target prints the unique run directory (under `flintstone/SemaSynth/build/`
by default, or set `OUT=/tmp/opencode/semasynth-check`) and the terms read
from each replayed `candidate.txt`. In that run directory:

```sh
cat odd-add/candidate.txt some-sub/candidate.txt
./generator/SemaSynth replay odd-add.sl odd-add
./generator/SemaSynth replay some-sub.sl some-sub
```

`generator/plan.hgp` is the frozen plan; both proof bundles record its
digest. Each proof bundle includes `evidence.hge`, the `candidate.fsp`
certificate, and SMTLIB2's `check.smt2` input. The output is a checked term
bundle; the executable is the synthesizer.

The same target rejects three negative cases: replacing an unused grammar
production, requiring `3 + 1` to return `1` on an accepting trace, and
substituting the other task's valid proof evidence. The first two failures
must leave no published bundle; the last must fail specifically in Henpeck
replay.

## Standalone specifications

A `.semsyn` file is a complete joint SyGuS problem: explicit grammars,
input declarations, constraints, and `(check-synth)`. SemaSynth embeds it
in a YASS profile with height 3 and a 20,000-tuple frontier cap, freezes the
grammar in the generated executable, and synthesizes and replays the
problem. The solver and proof-attempt limits still apply.

The [C99 memory](../../archstone/ArchCC/C99MemorySemantics.semsyn) and
[C99 type](../../archstone/ArchCC/C99TypeSemantics.semsyn) specifications
are bounded models. Each file documents the C99 rules and assumptions it
encodes.

```sh
make -C flintstone/SemaSynth check-c99
make -C flintstone/SemaSynth synthesize \
  SPEC=../../archstone/ArchCC/C99MemorySemantics.semsyn
```

`SPEC` is relative to `flintstone/SemaSynth` unless given as an absolute
path. Each run prints the output directory and stores the original
specification as `input.semsyn`, the generated executable under `generator/`,
and the checked candidate and certificates under `proof/`.

## Optional integration routes

```sh
make -C flintstone/SemaSynth check-ccamr
TILLY_ALLOW_NATIVE_KERNELS=1 make -C flintstone/SemaSynth check-trusted
```

`check-ccamr` adds `expand ccamr` and passes `--ccamr-profile expand.lua`.
The trusted Lua script reads `yass_seed` and resolves the `@WORD@` sort
alias to `(_ BitVec 2)`. The check compares the emitted `generator/profile.yass`
with the expected concrete profile, then runs the same synthesis and replay
checks. The generated synthesizer does not run Lua.

`check-trusted` also needs the
[Extens1bl/Tilly/KernCC host build](../../cornerstone/YASS/README.md#build-and-run).
Its `TracePipeline.tly` explicitly imports the catalogued Millstone
popcount provider through KernCC and Tourchstone DynLOAD. It checks the
cardinalities of the two encoded accepting sets before publishing a
generator. The native preflight is separate from semantic admission;
the generated executable still uses the two replay mechanisms above.

`trusted.requires` pins the YASS SDK version from `Marble.toml` and declares
`1.0.0` as this example's deployment pin for the catalogued popcount
provider. The catalog does not resolve that version string. The check reads
the pins from the frozen profile and `generator/SemaSynth requirements`,
and verifies that the same pinned profile cannot run the pipeline when
native permission is disabled. Imports, permissions, and installed versions
are managed by the host and deployment; declarations alone do not load or
authorize anything.

To try ChickenML proof strategy selection, set `YASS_CHICKENML_PARSER` as
described in the [YASS adapter guide](../../cornerstone/YASS/henpeck/README.md)
before running a target. Replay requires neither the parser nor the tactic.
