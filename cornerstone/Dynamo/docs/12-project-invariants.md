# 12. Project-defined SSA invariants

`dynamo verify --program PATH --invariants CONTRACT [PROJECT_DIR]` evaluates
structural predicates over a verified `dynamo.ssa-program.v1`. Both paths must
select schema-validated JSON documents in the project's `contracts/`, declared
by `data_plane.documents`. `--invariants`, `--against` and `--rewrite` are
mutually exclusive. This mode does not execute Lua, evaluate branch conditions,
prove equivalence, or measure performance.

## Contract and catalogue

The contract has protocol `dynamo.invariants.v1`, `ir` equal to the project
name, and an `invariants` array of `{name, kind, params?}`. `name` is a unique
project label; `kind` selects the following closed catalogue. Unknown keys are
errors at every object level. Names and kinds are nonempty strings without
NUL. The [schema](../examples/02-graphical-ssa/contracts/invariants.schema.json)
is included through the example's `data_plane.schemas`; dotted-prefix naming
pairs it with `invariants.*.json` documents.

| Kind | Truth condition |
| --- | --- |
| `max_blocks` | The number of all blocks is at most `params.value`. |
| `max_instructions` | The number of all instructions, including phis and terminators, is at most `params.value`; parameters are excluded. |
| `every_parameter_used` | Each parameter has at least one syntactic value reference in an instruction argument or phi incoming operand. |
| `every_value_used` | Each pure instruction definition has at least one such reference. Parameters and terminators are exempt. All value-producing operations in this fixed SSA subset are pure. |
| `every_block_reachable` | Every block is reachable from the named entry by following terminator targets. Both branch targets count regardless of condition. |
| `single_return_block` | Exactly one block ends in `ret`, counting unreachable blocks too. |
| `uniform_return_width` | At least one `ret` exists and all returns have the same width; void has width zero. Reference operands use their definition's type; literals use their explicit type. |
| `acyclic_control_flow` | The entire control-flow graph, including disconnected components, has no directed cycle. This supports projects that require loop-free regions without claiming termination of general programs. |

The two size predicates require `{value: n}` with a nonnegative JSON integer
at most 9223372036854775807. Other known kinds accept absent or empty `params`.
Unknown kinds are representable in the schema so unsupported requests yield
an explicit `unknown` result; their optional `params` can contain only the
same bounded integer `value`. No extension kind is evaluated implicitly.

Uses and reachability are syntactic properties. A dead chain or phi cycle may
use a value without contributing to a return. A constant branch still has two
structural successors. These checks do not replace rooted dead-code analysis
or executable semantics. Loops are supported by the other predicates.

## Profile name mapping and errors

The graphical profile's `invariants` names have these built-in mappings:

| Declared name | Checker |
| --- | --- |
| `single_assignment` | `verify_ssa_program`: unique parameter and result definitions. |
| `dominance` | `verify_ssa_program`: definition/use dominance, including phi edges. |
| `type_consistency` | `verify_ssa_program`: supported integer types and operand/result agreement. |
| `valid_control_flow` | `verify_ssa_program`: entry, targets, block terminators and phi predecessor coverage. |

Every other declared name must occur exactly as a contract entry's `name`;
its entry's `kind` is the explicit mapping to a catalogue predicate. Extra
contract labels are allowed. Built-in names are reserved and cannot label
contract entries. Duplicate labels, missing declarations, malformed parameters
and mismatching IR names are input errors. CLI SSA modes without `--invariants`
reject profiles with additional declared names: supply their contract in
invariant mode. Structural C++ verification alone retains its narrower role.

## Reports and C++ API

The report is `{kind: "ssa-invariants", name: PROJECT, invariants: [...]}`.
Entries appear in contract order, each with `name`, `kind`, `status` and
nonempty `detail`. A checked true predicate is `satisfied`; a checked false
predicate is `violated`; an unsupported kind is `unknown` with a reason.
Exit status is zero only when every entry is satisfied. An empty contract
succeeds only when no additional profile names need definitions. Invalid SSA,
invalid contracts, schema failures and usage errors go to stderr, with no
invariant report. Baseline names are discharged by SSA verification before
any predicate runs and are not added as contract result entries.

[`<dynamo/invariants.hpp>`](../host/include/dynamo/invariants.hpp) exposes
`parse_invariants_contract`, `validate_invariants_contract`, and
`evaluate_invariants`. Parsing checks JSON shape and parameters, not project
schemas. C++ callers are responsible for data-plane schema validation.
Evaluation validates the contract and re-runs `verify_ssa_program` before
examining the program; invalid inputs throw `std::invalid_argument` and never
produce satisfied results. Per-entry results carry an `InvariantStatus` and
a diagnostic `detail`. No solver, rewrite pass or benchmark runs.

From the Dynamo directory with `build_dir` pointing at the standalone build:

```sh
project=examples/02-graphical-ssa
"$build_dir/dynamo" check "$project"
"$build_dir/dynamo" verify --program "$project/contracts/ssa.diamond.json" \
  --invariants "$project/contracts/invariants.diamond.json" "$project"
```

The diamond satisfies all eight fixture predicates. `dynamo.invariants` tests
true and false cases for every predicate, parser errors and profile mappings;
`dynamo.invariants-cli` exercises reports, failure exits, declared input scope
and schema rejection through `dynamo check`.
