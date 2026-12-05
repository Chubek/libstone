# 02 — Graphical SSA with a proof obligation

**Status:** Dynamo implements structural verification, bounded SSA translation
validation, a composable verified rewrite pipeline (`rooted-dce`, `const-fold`,
`copy-prop`, `const-prop`, `algebraic`, `cse`), project-defined structural
invariants checked with `--invariants`, and explicit SMT-LIB2 obligation
checking. The exclusive `loop-algebraic` pass also supports a checked
structural rule for loops, reported as `certified` without an SMT verdict.
The Lua facet callbacks, legacy graph endpoints, C11 ABI declaration
and proof-carrying certificate are illustrative. Verification does not run the
Lua callbacks.

## Verify an SSA program

From `cornerstone/Dynamo/`, with `build_dir` pointing to the standalone build
(see the [driver README](../../driver/README.md)):

```sh
project=examples/02-graphical-ssa
"$build_dir/dynamo" check "$project"
"$build_dir/dynamo" verify --program "$project/contracts/ssa.diamond.json" "$project"
"$build_dir/dynamo" verify --program "$project/contracts/ssa.invalid-dominance.json" "$project"
```

Both fixtures pass `check`: [ssa.schema.json](contracts/ssa.schema.json)
governs them by dotted prefix, and schema validation does not establish SSA
validity. `--program` takes a path relative to the working directory or an
absolute path. It must select a JSON document in the project's `contracts/`
directory covered by `data_plane.documents`.

The diamond branches to `left` on true and `right` on false. The `i32` phi in
`join` merges the two branch-local definitions on their incoming edges. The
first `verify` exits 0 and prints this JSON report:

```json
{"kind":"ssa-program","name":"gssa","engine":"firestone/libir/SimpleSSAGraph","valid":true,"diagnostics":[]}
```

The second `verify` exits 1 and prints the same report fields with
`"valid": false` and a `dominance` diagnostic for block `join`, instruction `0`: the
`ret` uses `left_value` directly, but the definition does not dominate `join`
because execution can reach it from `right`. Diagnostics carry `code` and
`message`, plus `block` and a zero-based `instruction` position when
applicable. Malformed input and contract validation failures produce stderr
errors instead of a JSON validity report.

The verifier checks a fixed structural subset: typed parameters and values,
integer immediates (`i1` uses `0` or `1`; `i8`, `i16`, `i32` and `i64`
literals are signed),
`const`, `copy`, `add`, `sub`, `mul`, `eq`, `phi`, `jump`, `branch` and `ret`.
It checks control flow, unique definitions, types, dominance and phi inputs
on predecessor edges. `--program` by itself does not evaluate programs,
model effects, enforce a return signature, or prove program equivalence.

## Check project-defined invariants

```sh
"$build_dir/dynamo" verify --program "$project/contracts/ssa.diamond.json" \
  --invariants "$project/contracts/invariants.diamond.json" "$project"
```

The fixture checks all eight predicates: block and instruction budgets,
parameter and pure-value uses, reachability, one return block, uniform return
width and acyclic control flow. Each result in the `ssa-invariants` report
has a project `name`, predicate `kind`, `status` and diagnostic `detail`.
All are `satisfied` on the diamond; `violated` or unsupported (`unknown`)
results exit nonzero. Both documents follow the declaration and schema rules
above. The profile's four baseline invariant names map to SSA verification;
any additional name requires an exact contract label. See
[Project-defined SSA invariants](../../docs/12-project-invariants.md) for
truth conditions and the mapping rule. This mode is mutually exclusive with
`--against` and `--rewrite`.

For project-specific expressions, a separate executable fixture uses the
explicitly enabled bounded pure Lua subset:

```sh
"$build_dir/dynamo" verify --program "$project/contracts/ssa.diamond.json" \
  --invariants "$project/contracts/invariants.lua.json" --allow-lua-invariants "$project"
```

Its two Lua expressions inspect block count, parameter type and entry shape;
a catalogue entry checks the return count. Without opt-in the Lua entries are
`unknown` and the command fails. Only one returned expression is supported,
over immutable verified SSA views, with fixed parser and evaluation budgets.
Full Lua, host functions, mutation, loops and facet callbacks are unsupported;
see the linked invariant reference for the grammar and limits.

## Compare two verified SSA programs

With the same working directory and variables:

```sh
"$build_dir/dynamo" verify --program "$project/contracts/ssa.compare-source.json" \
  --against "$project/contracts/ssa.compare-equivalent.json" "$project"
"$build_dir/dynamo" verify --program "$project/contracts/ssa.compare-source.json" \
  --against "$project/contracts/ssa.compare-different.json" "$project"
```

Both paths must select declared project JSON contracts. The source returns
`x + 0` for an `i8` input. The first candidate copies its input, which has a
different name; parameters are matched by position, not name. The second
candidate adds one instead. Dynamo verifies each SSA program with Firestone,
then generates a bounded QF_BV obligation with no assumptions. The first
comparison is `proved` (exit 0); the second is `disproved` with a
counterexample (nonzero exit).

The comparison admits bounded acyclic programs, including branches, phi
nodes and multiple return sites. Arithmetic wraps and `eq` produces an `i1`.
The programs must have matching ordered parameter widths and all return sites
must return one value of the same width. A valid but unsupported program pair, or a solver limit, yields
`unknown`. The `ssa-comparison` report separates `source_diagnostics` from
`candidate_diagnostics`; `result` is null if either program fails SSA
verification. This is **translation validation** of two supplied programs,
not execution or automatic rewriting or adoption of a candidate.

## Generate a dead-code elimination candidate

```sh
"$build_dir/dynamo" verify --program "$project/contracts/ssa.dead-code.json" \
  --rewrite rooted-dce "$project"
```

The pass removes the unused multiply and the constant it depends on, keeps
`ret x`, and emits the candidate after proving return-value equivalence.
See [Generating a verified rewrite](../../docs/08-ssa-programs.md#generating-a-verified-rewrite).

## Compose the rewrite passes

```sh
"$build_dir/dynamo" verify --program "$project/contracts/ssa.optimize.json" \
  --rewrite const-fold,copy-prop,rooted-dce "$project"
```

`ssa.optimize.json` adds two constants, adds the result to the parameter,
copies the sum and returns the copy. `const-fold` replaces the constant add
with `const five = 5`; `copy-prop` rewrites the return to `sum` and deletes
the copy; `rooted-dce` removes the two constants that now feed nothing. The
report has `"rule": "const-fold,copy-prop,rooted-dce"`, `"removed": 3`, and
one `passes` entry per step. The emitted candidate is proved equivalent to the
original program, not to an intermediate one.

The additional passes work together in a second fixture:

```sh
"$build_dir/dynamo" verify --program "$project/contracts/ssa.catalogue.json" \
  --rewrite const-prop,algebraic,cse,copy-prop,rooted-dce "$project"
```

`const-prop` replaces two uses of same-block constants with typed literals;
`algebraic` replaces add-zero and multiply-one with copies. `cse` redirects
the second identical add to the first, `copy-prop` deletes three copies, and
`rooted-dce` drops the unused constants. The final three instructions compute
`first = x + 2`, `sum = first + first`, and return `sum`. The report records
per-pass change counts of 2, 2, 1, 3 and 2 and `"removed": 6`, with a `proved`
return-value comparison against the original source.

Constant knowledge and expression matching stay within each block; phi edge
constants are not propagated. CSE requires identical ordered operands and
result types. Algebraic identities apply to matching integer types under
modular arithmetic; equality of identical operands gives `i1` one. These
operations are pure and total, so the identities do not hide traps or change
definedness. See the [pass table](../../docs/08-ssa-programs.md#generating-a-verified-rewrite)
for the exact rules. A final solver `unknown` withholds the candidate even
when all passes and structural checks succeed.

## Check a loop rewrite

For a loop example, run:

```sh
"$build_dir/dynamo" verify --program "$project/contracts/ssa.loop-algebraic.json" \
  --rewrite loop-algebraic "$project"
```

The source counts down through a backedge phi. Four identities in its latch
become two copies and two constants; the entry's add-zero and all phis and
terminators stay identical. The report has `status: "certified"`,
`result: null`, `removed: 0` and a `loop-algebraic.v1` certificate checking
four replacements. This rule supports arbitrary iteration counts and
nontermination under the fixed total integer semantics. It uses no unrolling
or finite execution proof. Mixed pipelines are refused; `--against` still
returns `unknown` for loops. See the
[supported CFGs and proof conditions](../../docs/08-ssa-programs.md#a-checked-structural-rule-for-loops).

The branch-constant example certifies two `i1` condition replacements, one
after a diamond join and one at a loop header with a backedge phi:

```sh
"$build_dir/dynamo" verify --program "$project/contracts/ssa.branch-constants.json" \
  --rewrite branch-constants "$project"
```

See the [checked invariant and concrete negative control](../../docs/08-ssa-programs.md#checked-branch-constants-across-joins-and-loops).

## Contracts and declarations

| File | Role |
| --- | --- |
| `Dynamo.toml` | IR kind `graphical`; rewrite and proof facets enabled. |
| `gssa.h` | C11 ABI for graph construction and verification. |
| `facets/ir.gssa.lua` | Nodes, edges, SSA invariants and effect kinds. |
| `facets/rewrite.gssa.lua` | `rooted-dce` and `phi-forward` rules; transactional rewrites. |
| `facets/proof.gssa.lua` | Obligation, verdict vocabulary and certificate target. |
| `contracts/rewrites.schema.json` | Schema for rewrite rules. |
| `contracts/rewrites.json` | Two authored rules. |
| `contracts/refinement.smt2` | The SMT-LIB2 obligation. |
| `contracts/obligation.schema.json`, `obligation.json`, `obligation.disproved.json` | `dynamo.obligation.v1` input contracts the proof adapter discharges (a `proved` and a `disproved` case). |
| `contracts/certificate.schema.json`, `certificate.json` | Proof-carrying output with `verdict: unknown`. |
| `contracts/program.before.json`, `program.after.json` | Illustrative graph endpoints, not `--program` inputs. |
| `contracts/program.schema.json` | Legacy schema governing both graph endpoints. |
| `contracts/invariants.schema.json`, `invariants.diamond.json` | Closed `dynamo.invariants.v1` contract and executed eight-predicate fixture. |
| `contracts/invariants.lua.json` | Executable restricted Lua predicates; requires `--allow-lua-invariants`. |
| `contracts/ssa.schema.json`, `ssa.diamond.json`, `ssa.invalid-dominance.json` | Structural SSA contract and two inputs for `verify --program`. |
| `contracts/ssa.compare-source.json`, `ssa.compare-equivalent.json`, `ssa.compare-different.json` | Single-block SSA contracts for `verify --program … --against …`: add zero, copy, and add one. |
| `contracts/ssa.dead-code.json` | Source input for `verify --program … --rewrite rooted-dce`. |
| `contracts/ssa.optimize.json` | Source input for `verify --program … --rewrite const-fold,copy-prop,rooted-dce`. |
| `contracts/ssa.catalogue.json` | Combined local constant propagation, algebraic simplification and CSE fixture, followed by copy propagation and DCE. |
| `contracts/ssa.loop-algebraic.json` | Backedge-phi loop with four identities for the exclusive structurally checked `loop-algebraic` pass. |
| `contracts/ssa.branch-constants.json` | Diamond join and loop with two branch constants derived at a checked fixed point. |

## Pebbles bound

| Facet | Pebble |
| --- | --- |
| Control plane | `firestone/libir` (`SimpleSSAGraph`, dominance verification) |
| Rewrite | `firestone/libir` (`DataDependenceGraph`); the Lua bindings to `novostone/QueryBasedIR` and `blackstone/kernels` are illustrative |
| Proof | `headstone/SMTLIB2`, `novostone/PCC`, `wetstone/verification` |
| Data plane | `third_party/valijson` |

## Check a separate proof obligation

With the same working directory and variables:

```sh
"$build_dir/dynamo" verify --contract "$project/contracts/obligation.json" "$project"
"$build_dir/dynamo" verify --contract "$project/contracts/obligation.disproved.json" "$project"
```

These commands print `kind: proof` reports with `result.verdict` of `proved`
(exit 0) and `disproved` (exit 1), respectively. They check the supplied
SMT-LIB2 obligations, not the structural SSA fixtures or the equivalence of
the legacy graph endpoints. The illustrative `certificate.json` stays
`unknown` and is not read or updated by either command. A timeout, an
exhausted budget or an unavailable checker must not become `proved`;
`trusted assumption` is for declared assumptions, not discharged obligations.

The opt-in Mahak suite uses the pair of equivalent SSA program contracts.
