# 12. Project-defined SSA invariants

`dynamo verify --program PATH --invariants CONTRACT [PROJECT_DIR]` evaluates
structural predicates over a verified `dynamo.ssa-program.v1`. Both paths must
select schema-validated JSON documents in the project's `contracts/`, declared
by `data_plane.documents`. `--invariants`, `--against` and `--rewrite` are
mutually exclusive. The structural catalogue is always available. The optional
`--allow-lua-invariants` flag enables the restricted pure Lua expression subset
specified below. This mode does not execute facet callbacks, evaluate SSA branch
conditions, prove equivalence, or measure performance.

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
`lua_predicate` instead requires exactly `{source: "return EXPR"}`; its source
is inline contract data, never a path or a callback. Unknown kinds are
representable in the schema so unsupported requests yield
an explicit `unknown` result; their optional `params` can contain only the
same bounded integer `value`. No extension kind is evaluated implicitly.

## Opt-in restricted Lua predicates

**Implemented, bounded subset; full Lua is unsupported.** A project can combine
`lua_predicate` entries with the unchanged structural catalogue:

```json
{"name":"project_shape","kind":"lua_predicate","params":{
  "source":"return #program.blocks <= 4 and #program.parameters == 1 and program.parameters[1].type == 'i1'"
}}
```

The caller must explicitly enable evaluation on each invocation:

```sh
project=examples/02-graphical-ssa
"$build_dir/dynamo" verify --program "$project/contracts/ssa.diamond.json" \
  --invariants "$project/contracts/invariants.lua.json" --allow-lua-invariants "$project"
```

Neither a profile nor a contract grants that capability. Without the flag each
Lua entry reports `unknown` with an opt-in diagnostic; catalogue entries still
run. `check` validates source as text without executing or syntax-checking it.
The opt-in flag requires `--invariants`; existing reports and exit rules apply.

CCAMR supplies the bounded Lua parser. Dynamo interprets only this grammar over
borrowed **const** records after Firestone-backed SSA verification succeeds:

```text
chunk      := return expression [;]
expression := nil | true | false | integer | string | program
            | (expression) | expression[expression] | expression.field
            | not expression | #expression | -expression
            | expression (and | or | == | ~= | < | <= | > | >=) expression
```

Operator precedence, comments, escaped strings and integer literal decoding
follow CCAMR's Lua 5.4 syntax. Values are nil, booleans, signed 64-bit integers,
byte strings and read-only SSA views. `and`, `or`, `not` use Lua truthiness
(only nil and false are false); `and` and `or` short-circuit and return operands.
The final result must be a boolean: true is `satisfied`, false is `violated`.
Equality compares types and values, with views equal only for the same record
or array. No string/number or boolean/integer coercions occur. Ordered
comparisons require integers. Unary minus requires an integer and refuses
negation of INT64_MIN instead of overflowing. `#` returns array length or
string byte length. There is no binary arithmetic or string concatenation.

The only available name is `program`. Its view has these fields:

| Record | Fields |
| --- | --- |
| Program | `ir`, `entry` (strings), `parameters`, `blocks` (arrays) |
| Parameter | `id`, `type` (strings) |
| Block | `id` (string), `instructions` (array) |
| Instruction | `op`, `result`, `type` (strings; absent result/type are nil), `args`, `targets`, `incoming` (arrays) |
| Operand | `ref` (string or nil), `imm` (integer or nil), `type` (string for immediates; nil for references) |
| Phi incoming | `block` (string), `value` (operand record) |

Arrays preserve input order, use one-based integer indices and return nil
outside their range. `targets` contains strings; the other arrays contain
records. The entry block need not be the first block; compare its `id` with
`program.entry` when that matters. Unknown fields, incorrect index types,
indexing nil and applying `#` to a record are evaluator errors. Operand views
normalize JSON string references to `{ref=...}`; they do not expose JSON or
host objects. Predicates inspect syntax, including unreachable blocks and both
branch edges, without running the SSA program.

Only a single returned expression is allowed. All calls (including native or
method calls), function definitions, loops, assignments, locals, table
constructors, metatables, varargs, floats, directives and other operators are
unsupported. The whole AST is checked before evaluation, including branches
that would be skipped. There is no Lua VM, standard library, `_ENV`, `_G`,
module loader, filesystem, process, clock, random source, FFI or callback
registry. The evaluator cannot mutate the program or retain state between
predicates. This subset intentionally omits iteration and user functions;
projects needing quantified structural properties can use the catalogue.

Hard limits are independent of project configuration:

| Resource | Bound |
| --- | --- |
| One source | 8192 bytes |
| Total parsed source per `evaluate_invariants` call | 65536 bytes, including malformed sources |
| CCAMR tokens and syntax nodes per source | 512 each |
| CCAMR syntax nesting and expression height | 32 |
| Long-bracket delimiter level | 8 |
| One decoded string or comment | 8192 bytes |
| One accessed SSA string | 8192 bytes, refused rather than truncated |
| Shared validation/evaluation work | 4096 steps total; each AST visit and each attempted Lua predicate consumes one |

C++ callers may lower the work budget; larger values are clamped to 4096. The
parser has its own bounds and does not consume AST visits. Views avoid copying
the program and inherit the SSA verifier's 256-block/4096-record limits.
Parsing allocates only bounded source, token and AST storage; strings borrowed
from SSA are bounded when accessed. No user operation can create a collection
or invoke recursion. Resource exhaustion, unsupported syntax, parse errors,
type errors and nonboolean returns produce `unknown` with a diagnostic and
never a satisfied result. Malformed contract shape or invalid SSA remains an
input error with no report. Any unknown entry makes the command fail even if
other entries succeed. `satisfied` concerns only the declared structural
predicate, never an SMT proof, callback execution or program equivalence.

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
a diagnostic `detail`. The original three-argument overload keeps Lua disabled.
The four-argument overload accepts `InvariantEvaluationOptions{true}` to opt in,
and `InvariantEvaluationOptions{true, steps}` to lower the shared work budget.
There is no callback registration API. No solver, rewrite pass or benchmark runs.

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
and schema rejection through `dynamo check`. `dynamo.lua-invariants` and
`dynamo.lua-invariants-cli` exercise the restricted subset, immutable views,
opt-in defaults, malicious/unsupported source, shared budget exhaustion and
schema enforcement. The separate `invariants.lua.json` fixture combines two
Lua predicates with one catalogue predicate.
