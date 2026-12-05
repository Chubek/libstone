# 8. Verifying a typed SSA program

`dynamo verify --program PATH [PROJECT_DIR]` checks one function in Dynamo's
fixed, integer SSA interchange format. It loads a graphical project, validates
the program document against the project's JSON Schema, and translates it to
Firestone's `libir/SimpleSSAGraph`. This mode checks a concrete program, not the
project's Lua callbacks or an SMT-LIB2 equivalence claim. Use `--contract`
instead of `--program` to discharge a proof obligation.

From the Dynamo directory, with `build_dir` pointing at the standalone build:

```sh
"$build_dir/dynamo" verify \
  --program examples/02-graphical-ssa/contracts/ssa.diamond.json \
  examples/02-graphical-ssa
```

The diamond branches to two blocks. Each arm defines a different value. A
`phi` in the join selects the value for the incoming control-flow edge; the
return uses the phi result. In `ssa.invalid-dominance.json`, the join instead
uses a value defined on only one arm. That document passes schema validation
but fails SSA verification: the definition does not dominate the use.

`PATH` is absolute or relative to the working directory. It must name a
schema-validated JSON document listed by the project's `data_plane.documents`
glob in `contracts/`. For a program the host can read, the command prints a
JSON report with `kind: "ssa-program"`, the project `name`, the Firestone
`engine`, a Boolean `valid`, and `diagnostics`. A diagnostic has a `code` and
`message`, plus a block identifier and zero-based instruction index where
available. A valid program exits with status 0. An invalid program prints the
report and exits nonzero; CLI, schema and input errors are reported separately.

## The interchange format

The schema is
[examples/02-graphical-ssa/contracts/ssa.schema.json](../examples/02-graphical-ssa/contracts/ssa.schema.json).
It checks document shape, not relationships between definitions, uses and
blocks. The top-level object has these fields:

| Field | Meaning |
| --- | --- |
| `protocol` | `dynamo.ssa-program.v1`. |
| `ir` | Name of the selected graphical project. |
| `entry` | ID of the entry block. |
| `parameters` | Ordered array of `{id, type}` records. Parameters have definitions at function entry. |
| `blocks` | Ordered array of `{id, instructions}` records. The entry is selected by ID, not array order. |

An instruction has an `op` and, for value-producing operations, a `result`
ID and `type`. Operand arguments belong in `args`; branch destinations belong
in `targets`. A phi uses `incoming`, an array of `{block, value}` entries,
rather than `args`. A value operand is a string naming an SSA value or an
explicit integer literal `{ "imm": 42, "type": "i64" }`. Types are `i1`,
`i8`, `i16`, `i32` and `i64`. An `i1` literal is `0` or `1`; wider literals
must fit their signed width. These literal conventions do not make a claim
about execution or arithmetic overflow.

| Operation | Inputs and constraints |
| --- | --- |
| `const` | One literal of the result type. |
| `copy` | One operand of the result type. |
| `add`, `sub`, `mul` | Two operands of the result type. |
| `eq` | Two operands of the same type; result is `i1`. |
| `phi` | One incoming operand of the result type per predecessor, with no duplicate predecessor; phi instructions precede ordinary instructions. |
| `jump` | One target, no value operands. |
| `branch` | An `i1` condition and two distinct targets, true target first. |
| `ret` | Zero or one operand, no targets. |

Terminators have no result and must end each block. The entry block has no
predecessors and cannot be a branch target. Values are defined once;
a non-phi use must be dominated by its definition, including instruction
order within the same block. A phi operand is used on its incoming edge, so
its definition need only dominate the end of that predecessor. The verifier
limits a program to 256 blocks and 4,096 parameters and instructions combined.

This is a fixed, bounded SSA subset. The verifier does not interpret declared
node kinds or effect names, execute instructions, validate a return signature,
check arbitrary project invariants, or relate one program's behaviour to
another's. The older `program.before.json` and `program.after.json` examples
are a separate, illustrative rewrite contract, not inputs to this verifier.

## Project-defined invariants

Add `--invariants CONTRACT` to evaluate explicit structural predicates after
SSA verification. The schema, closed catalogue, three result statuses and
profile name mapping are specified in
[Project-defined SSA invariants](12-project-invariants.md). The four baseline
profile names map to the structural checks above; CLI SSA verification rejects
any additional declared names unless invariant mode supplies matching contract
labels. `--invariants` is mutually exclusive with `--against` and `--rewrite`.

## Checking a rewrite candidate

Pass `--against PATH` with `--program` to verify both endpoints and compare
their return values. For example, from the Dynamo directory:

```sh
"$build_dir/dynamo" verify \
  --program examples/02-graphical-ssa/contracts/ssa.compare-source.json \
  --against examples/02-graphical-ssa/contracts/ssa.compare-equivalent.json \
  examples/02-graphical-ssa
```

Both documents must meet the project contract rules above. If either fails
SSA verification, the comparison reports source and candidate diagnostics and
does not call the solver. Each endpoint must be a reachable, acyclic CFG with
at most 16 blocks, 16 parameters, and 64 total instructions. Every `ret` must
return one value, and all return sites must agree on its width. Ordered
parameter widths and return widths must match across endpoints; SSA names
need not. Loops, disconnected blocks, void returns and other unsupported
cases yield `unknown` rather than a verdict about equivalence.

The comparison gives `const` and `copy` their bit-vector values, interprets
`add`, `sub` and `mul` modulo the result width, and gives `eq` the `i1` value
`1` for equal operands and `0` otherwise. At a branch, the incoming path
condition is split by the branch condition; `phi` selects the value on the
taken predecessor edge, and the return is selected by the path that reaches
it. These are fixed semantics, not semantics recovered from Lua. Dynamo builds a
`QF_BV` obligation whose assertion says that the outputs differ on a shared
positional input. An `unsat` result proves equivalence for all inputs under
those rules. A `sat` result disproves it and can report a counterexample;
solver limits are reported as `unknown`.

The JSON response has `kind: "ssa-comparison"`, `name`, `source_diagnostics`,
`candidate_diagnostics`, and `result`. `result` is `null` if either SSA check
fails; otherwise it is the proof report. Only `proved` exits successfully.
This is translation validation for two supplied endpoints. It does not
produce a candidate, modify either program, or authorize an automatic rewrite.

## Generating a verified rewrite

Pass `--rewrite NAME[,NAME...]` with `--program` to apply one or more rewrite
passes to a typed SSA contract. Passes run from left to right. Each one is
bounded to the integer subset and preserves the signature, blocks and
terminators.

| Pass | Effect |
| --- | --- |
| `rooted-dce` | Firestone's data-dependence graph identifies which values feed a terminator, directly or through another value (including phi inputs). Unused pure definitions are removed. |
| `const-fold` | `add`, `sub`, `mul` and `eq` fold to a `const` when every operand is a literal or a constant defined earlier in the same block. Arithmetic wraps at the declared width and the literal is sign-extended to fit it. |
| `copy-prop` | Uses of a copy result take the copied operand, and the copy is deleted. The substitution is dominance-preserving because the copied operand dominates the copy. |
| `const-prop` | Replaces ordinary operand references to earlier same-block `const` results with their typed literals, including in `copy`, arithmetic, equality, branch conditions and returns. Definitions remain for a later `rooted-dce`. Phi incoming values and uses in other blocks are left alone. |
| `algebraic` | Replaces `x + 0`, `x - 0` and `x * 1` with `copy x`, `x * 0` with `const 0`, and `eq(x, x)` with `const 1`. Arithmetic identities require a right-hand literal of the result type; equality requires identical operands of the same type and an `i1` result. |
| `cse` | Deletes a repeated pure `const`, `copy`, `add`, `sub`, `mul` or `eq` in one block and redirects its uses to the earlier result. Matches require the same operation, result type and ordered operand references or typed immediates. No commutative matching, phi matching, instruction reordering or expression matching across blocks. |
| `loop-algebraic` | Applies the `algebraic` identities only in reachable cyclic blocks, checked by the separate structural rule below. Runs exclusively, with no SMT comparison. |
| `branch-constants` | Uses constant invariants across joins and loop backedges to replace branch conditions with `i1` literals. Runs exclusively, with no SMT comparison. |

The `const-fold` and `const-prop` knowledge is deliberately local: neither uses
constants from another block, even when they dominate the use. All passes only
replace or delete instructions; they never add them. For `const-prop`, an
instruction with several replaced operands counts once in `changed`.

The algebraic identities hold at every supported integer width: adding or
subtracting zero and multiplying by one preserve the bit pattern modulo the
width; multiplying by zero produces zero. Equality of an operand with itself
always produces `i1` one. These operations are pure and total in the fixed
subset, so discarding an arithmetic dependency cannot hide a trap or alter
definedness. Result and operand types are checked before any pass runs. The
algebraic pass keeps result IDs and types; a later `copy-prop` can delete its
copies. For CSE, the earlier same-block result dominates the duplicate, which
dominates its uses; redirecting those uses (including phi edges and uses in
other blocks) therefore preserves dominance. The expression table resets at
each block and never crosses a terminator.

```sh
"$build_dir/dynamo" verify \
  --program examples/02-graphical-ssa/contracts/ssa.dead-code.json \
  --rewrite rooted-dce examples/02-graphical-ssa
```

The pass removes the unused multiply and the constant it depends on, keeps
`ret x`, and emits the candidate after proving return-value equivalence.

Composing passes is the point of the pipeline. The source below defines 2 and
3, adds them, adds the result to the parameter, copies the sum and returns the
copy:

```sh
"$build_dir/dynamo" verify \
  --program examples/02-graphical-ssa/contracts/ssa.optimize.json \
  --rewrite const-fold,copy-prop,rooted-dce examples/02-graphical-ssa
```

`const-fold` turns the add into `const five = 5`; `copy-prop` rewrites the
return to `sum` and deletes the copy; `rooted-dce` removes `two` and `three`,
which now feed nothing. The proof compares the final candidate with the
original source, not with each intermediate program, and reports
`"removed": 3`. Repeating a pass is allowed and runs it again.

The wider catalogue has a combined fixture:

```sh
"$build_dir/dynamo" verify \
  --program examples/02-graphical-ssa/contracts/ssa.catalogue.json \
  --rewrite const-prop,algebraic,cse,copy-prop,rooted-dce examples/02-graphical-ssa
```

`const-prop` substitutes the local zero and one into two operand uses;
`algebraic` turns the add-zero and multiply-one into copies. `cse` merges the
two identical adds, `copy-prop` deletes three copies, and `rooted-dce` drops
the unused zero and one. The final candidate retains `first = x + 2`,
`sum = first + first`, and `ret sum`; `removed` is 6. The per-pass `changed`
counts are 2, 2, 1, 3 and 2, respectively.

For pipelines of the first six passes, the `ssa-rewrite` report has `status`,
`rule` (the comma-joined pass list),
`passes` (one `{pass, changed}` entry per named pass), `removed`,
`source_diagnostics`, `candidate_diagnostics`, `result` (proof), and
`candidate`. `changed` counts instructions a pass folded, propagated or
removed; `removed` counts instructions absent from the emitted candidate and is
zero unless the candidate was proved. A changed candidate is returned only
with status `proved`, after structural verification and return-value
equivalence checking. It is emitted in the same SSA interchange format.
`unchanged` also exits successfully and has no candidate or proof. `invalid`
and `rejected` exit unsuccessfully, with no candidate. An unknown pass name is
a usage error. Solver bounds and restrictions are the same as for `--against`;
a proof verdict of `unknown` never releases a changed candidate. The command
leaves the project files untouched.

The rewrite tests also exercise a supported 54-instruction program with two
`i8` inputs whose final comparison exhausts the fixed solver work budget.
Its source and candidate pass structural verification and all requested passes
run, but the final `unknown` yields `rejected`, no candidate and `removed: 0`.
This is a proof limit, not a counterexample to the rewrite identities.

C++ hosts use `dynamo::rewrite_ssa_pipeline` for any pass list and
`dynamo::rewrite_ssa_rooted_dce` for the single-pass case, from
[`<dynamo/ssa_rewrite.hpp>`](../host/include/dynamo/ssa_rewrite.hpp).

### A checked structural rule for loops

`--rewrite loop-algebraic` applies the five `algebraic` identities above only
inside cyclic CFG blocks. Firestone's strongly connected components identify
these blocks, including singleton components with a self-edge. The supported
CFGs have every block reachable from entry and pass the SSA verifier's bounds
(256 blocks, 4,096 parameters and instructions combined). Self-loops, nested
loops, multiple entries to a cyclic region, multiple exits, and nonterminating
loops are supported. Acyclic blocks are left alone. There is no unrolling,
trip-count assumption, invariant inference, code motion or concrete execution.

A separate checker verifies both endpoints and compares all records. It permits
only an in-place replacement of `x + 0`, `x - 0`, or `x * 1` by `copy x`,
`x * 0` by a typed `const 0`, or `eq(x, x)` by `const 1 : i1`, in a cyclic
block. Result IDs and types, instruction counts and order, all other operands,
phi incoming edges, terminators, block order and IDs, entry, IR and positional
parameters must remain identical. Constants must be typed literals; the
checker does not infer a constant from an SSA name. Unsupported changes fail
the check.

The proof condition is local equality of total operations under the fixed
modular integer semantics. Starting from equal inputs at the same instruction,
each checked replacement writes the same value to the same result. Unchanged
phi groups select equal incoming values simultaneously, and unchanged
terminators take the same edge or return the same value. Induction over
execution steps therefore preserves the entire value state and control flow
for any number of iterations, as well as termination or divergence. Instruction
counts are unchanged, so evaluator step budgets are preserved too. Finite test
executions are not used as a proof of loop equivalence.

A changed result has `status: "certified"`, `result: null`, `removed: 0`, and
`certificate: {"rule": "loop-algebraic.v1", "checked": N}`, where N counts
the replacements independently checked against the original source. This is a
checked structural rule, distinct from an SMT-LIB2 `proved` verdict. The C++
`check_ssa_loop_algebraic` API recomputes this evidence from the endpoints;
certificate metadata alone is not evidence. A failed check releases no
candidate. A no-op is `unchanged` with no certificate. Repeating
`loop-algebraic` is allowed; mixing it with other passes is refused with
`unknown` and no candidate. Existing passes and `--against` retain their
acyclic SMT bounds and never release a candidate on `unknown`.

### Checked branch constants across joins and loops

`--rewrite branch-constants` binds Wetstone SCCP to the Firestone graph
produced by the SSA verifier. Every syntactic successor of a reachable branch
is considered, irrespective of branch facts. Only constants, copies and phis
transport exact values. Other computations and input parameters are unknown;
in particular, Wetstone's integer arithmetic does not supply Dynamo modular
arithmetic facts. A phi joins all predecessor values. At a fixed point, a
constant fact means every execution of that definition produces that value.
The lattice ascends from bottom to a constant to unknown, so no widening is
necessary. The analysis is recomputed for the exact source on each check.

The checker verifies both endpoints and allows only an `i1` literal replacing
a branch reference with the derived value. The inductive invariant is equal
program position, predecessor and SSA value state on both sides. Equal inputs
establish it; unchanged instructions and simultaneously evaluated phis
preserve it, while the proved branch value selects the same successor even
on a loop backedge. Thus return bits, order, termination or divergence, and
the evaluator's step budget outcome are preserved. The verified subset has
no writes, traps or calls.

A changed result carries a `branch-constants.v1` structural certificate;
`check_ssa_branch_constants` recomputes it from both endpoints. The default
limit is 256 sweeps and at most 2^20 projected instruction, operand and edge
visits per analysis (charged as full sweeps). A smaller limit can be passed
to the C++ APIs. Exhaustion returns `unknown` and withholds the candidate.
The [worked program](../examples/02-graphical-ssa/contracts/ssa.branch-constants.json)
specializes both a diamond join and a loop header. Changing its latch copy
to `copy 0 : i1` destroys the loop invariant: input `[1, 3]` returns `99`,
whereas a faulty specialization retaining `branch 1` at the header returns `7`.

## Evaluating one input

C++ hosts can call `dynamo::evaluate_ssa_program` from
[`<dynamo/ssa_evaluate.hpp>`](../host/include/dynamo/ssa_evaluate.hpp). It first
verifies the entire SSA program, then takes one unsigned bit pattern per
parameter in declaration order. Bits above the declared width are rejected.
Arithmetic wraps at the declared width; branches choose one successor and
phis read all incoming values before updating any phi result.

One step is charged per evaluated instruction, including phis and terminators.
The smaller of the caller's budget and 100,000 steps is used. A return on the
last allowed step succeeds; reaching the limit before a return gives
`budget_exhausted` with no result. Evaluation supports loops under that limit
and distinguishes a void return from failure. It checks just one concrete
input, not equivalence, and executes neither Lua callbacks nor VM instructions.
