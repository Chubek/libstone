# LibSynth checked-arithmetic QF_BV corpus

`libsynth_queries.inc` holds the exact script bytes up to and including
`(check-sat)\n`, plus the requested input names in order. The existing
`session_bitvector` test includes the snapshot; normal builds need neither
Firestone nor an external solver to use it.

## Provenance and regeneration

`COMPLETE.md` describes an earlier, built-in checked-integer dialect. The last
revision before its removal is `aa655af4d95f2f030c26f96b2a1190598891e6a8`
(`cd0e1d338^`). Its `verify_symbolic_refinement_with_witness` passes the exact
witness script and a separate list of input names to a solver callback;
`export_refinement_smt` returns the violation and undefined-predicate scripts.
`libsynth_generate.cpp` invokes those APIs, captures the callback arguments
without solving, and writes the two status-only scripts from the export. It
does not reimplement or normalize the emitter. The current LibSynth
`symbolic::verify` takes a caller-owned `BuildQuery`; it no longer generates
these terms itself. The snapshot is therefore a regression for the dialect in
`COMPLETE.md` and ready-made caller input for the current transport, not
output attributed to a generator in current LibSynth.

From the repository root, using a POSIX shell and a C++20 compiler:

```sh
scratch=$(mktemp -d)
git archive aa655af4d95f2f030c26f96b2a1190598891e6a8 firestone/libsynth |
  tar -x -C "$scratch"
git archive ccb68ad4feda61532a9a7f1193d36e87b35504ac headstone/SMTLIB2/include |
  tar -x -C "$scratch"
g++ -std=c++20 -Wall -Wextra -Werror -I "$scratch/firestone/libsynth" \
  -I "$scratch/headstone/SMTLIB2/include" \
  headstone/SMTLIB2/tests/libsynth_generate.cpp -o "$scratch/generate"
"$scratch/generate" > "$scratch/libsynth_queries.inc"
cmp "$scratch/libsynth_queries.inc" headstone/SMTLIB2/tests/libsynth_queries.inc
```

The snapshot SHA-256 is
`5cc6ad5f6f067610f2aa019b89c32a7fa8bdba7f33f9b53f7a416e791903e57d`.
The archived SMTLIB2 headers pin a build dependency of the old LibSynth header;
the generator does not invoke that solver.

## Expected answers and evidence

| Script | Semantic result and witness (signed where applicable) |
| --- | --- |
| `add`, `add_at_max` | SAT: `INT64_MAX` overflows `x+1`. The latter applies only at that input. |
| `square` | SAT: e.g. `INT64_MIN`; any valid witness must overflow signed BV64 multiplication. |
| `guarded_ite`, `guarded_ground_square` | SAT: `false` selects the overflowing branch. The exact widened sum/product is `2^63` at width 65 / `2^126` at width 128. |
| `guarded_ite_safe`, `guarded_ite_defined` | UNSAT: requiring `true` selects the safe branch; the second query separately checks for undefined predicates. |
| `short_and`, `short_or` | SAT: `true` / `false`, respectively, forces evaluation of the overflowing RHS. The skipping input is not a refutation. |
| `signed_lt`, `signed_le` | SAT: `(-1, true, 1)` in request order. The violated postconditions demand that `-1 < 1` be false and that `1 <= -1` be true, respectively. |
| `signed_le_equal` | SAT: `-1`; the violated postcondition demands `-1 <= -1` be false. |

A fresh strict, streams-only Session executes each exact script. It requests
values only after SAT and on that Session. All input signatures in this
corpus, including Bool-only, are `QF_BV` and yield `BVValuesResponse` for the
input names. A list containing the original wide subterm additionally checks
`WideBVValuesResponse`. `ValuesResponse` belongs to the non-BV Boolean path,
not to these scripts. Values are checked in order and replayed on every
original assertion after independently inlining the nullary definitions. For
each UNSAT query the harness enables proof production before the fixture,
parses and checks the emitted CNF refutation, and exhaustively evaluates the
exact source assertions at both values of their sole Bool input. The CNF
checker alone does not verify translation correctness. Repeating each ordinary
run in a fresh Session compares status and the observed model, proof, or
reason; this is same-TU determinism, not a cross-TU guarantee.

## Structural budgets and observed boundaries

The normal test budget is 256 referenced bits (Bool counts as one), 10,000,000
structural work units, 4,096 maximum BV width, and otherwise default
`SatLimits` (262,144 CNF variables, 2,097,152 literals, depth 512; on the
configurable backend, 262,144 generated gates). There is no wall-clock
cancellation or time-based assertion in the corpus. On the legacy wide path
only work reaches the inner SAT search; the hidden ceiling counts at most
65,535 allocated input and gate IDs together. The modern gate cap counts gates
separately from inputs.

- On the archived `ccb68ad4f` backend, unpinned `add` and `square` both give
  `(:reason-unknown "BV work limit")` at 10M, 100M and 1B work. The probe
  (`-DLIBSYNTH_CORPUS_MEASURE` against the archived include directory above)
  records 48 tape instructions for each. `add` completes construction with
  830 fresh ID allocations (including 64 input bits); `square` fails
  construction at the ceiling. It records 70,852 attempts, **not** 70,852
  allocated gates: the multiply instruction continues spending on failed
  allocations until it returns. `add` also remained unknown at 2B and 10B
  work on the legacy backend (64-bit host). Neither observation implies
  UNSAT or identifies the first successful search budget. `add_at_max` and
  `guarded_ground_square` are separate exact fixtures that are decisive
  even on this backend; they do not substitute for the unpinned scripts.
- On the working-tree configurable-gate backend, the unmodified `add` and
  `square` are both SAT at 10M work. The direct `check_arbitrary` overload
  with `WorkStatistics`, run on `read_source(query).inputs` and
  `.assertions` after expansion, measured respectively 9,255 / 585,432 work,
  128 / 14,050 gates, 192 / 14,114 CNF variables, and 1,222 / 157,581 CNF
  literals. These are measurements, not thresholds asserted by the tests.
  The full Session test requires SAT with the configurable backend; a
  legacy build still accepts only its measured work-limit outcome or SAT.
- Negative controls, holding the inputs and scripts fixed: 128 referenced
  bits for `signed_lt` returns `(:reason-unknown "BV search bit limit")`;
  129 succeeds. One work unit for `add_at_max` returns
  `(:reason-unknown "BV work limit")`; the ordinary budget succeeds.
  On the configurable backend, one gate for `square` with 10M work returns
  `(:reason-unknown "BV gate limit")`; the ordinary gate budget succeeds.
  These checks assert both an empty solver witness and the exact info reply.

For a direct test of the current headers:

```sh
g++ -std=c++17 -O1 -I headstone/SMTLIB2/include \
  headstone/SMTLIB2/tests/session_bitvector.cpp -o "$scratch/session_bitvector"
"$scratch/session_bitvector"
```

For the legacy budget probe, replace the include root in that command with
`"$scratch/headstone/SMTLIB2/include"` and add `-DLIBSYNTH_CORPUS_MEASURE`.

## Adapter coverage

`firestone/libsynth/tests/smtlib2_adapter.cpp` uses the same `.inc` fixture
with a bounded `SessionTransport`. It checks ordered and complete bindings
on SAT, the status-only path on both UNSAT scripts, and no bindings after
budget exhaustion. Source and proof replay are checked in the Session suite,
not asserted by the adapter. Current `symbolic::verify` treats a bare UNSAT
reply as `SolverClaim`, not `CheckedCertificate`; a caller requiring the
stronger claim must carry proof evidence separately.
