# driver — the Dynamo command-line entry

This directory holds the `dynamo` script, the `dynamo-init.c` wrapper for
`dynamo init`, and the pinned JSON Schema for `Dynamo.toml`. From the
Dynamo directory, build and test the standalone host and driver with:

```sh
build_dir=/tmp/opencode/dynamo-build
cmake -S host -B "$build_dir" -DDYNAMO_BUILD_TESTS=ON -DDYNAMO_BUILD_TOOLS=ON
cmake --build "$build_dir"
ctest --test-dir "$build_dir" --output-on-failure
"$build_dir/dynamo" --help
```

The standalone build uses CMake, a C11/C++20 toolchain, pkg-config and
JsonCpp development files. The driver requires Python 3.11 or newer and
the built `dynamo-validate` executable. CCAMR and Valijson come from the checkout.
For the original `init`/`check` workflow, `sh driver/build.sh` still
builds `driver/dynamo-init` with `cc`, and `sh driver/tests/run.sh`
runs the Phase 2 regression tests.

## Verbs

| Verb | State | Behaviour |
| --- | --- | --- |
| `dynamo init [--scaffold-script SCRIPT] [--name NAME] [--ir-kind KIND] [--version VERSION] [--description DESC] [DIR]` | Implemented | Writes `DIR/Dynamo.toml` (default: current directory), refusing to overwrite an existing file. |
| `dynamo check [PROJECT_DIR ...]` | Implemented | Validates each project's `Dynamo.toml` and data plane; exits nonzero on any failure. |
| `dynamo semantic <FILE>` | Implemented | Emits a deterministic `dynamo.semantic-report/v1` JSON report for a canonical `dynamo.semantic-model/v1` `.sem.json` file (canonical hash, per-operation stable ids, strict validation). |
| `dynamo build [--output-dir DIR] [PROJECT_DIR]` | Implemented | Normalizes a linear control plane and emits a C11 header with operation descriptors and structural builders. |
| `dynamo facet <analysis\|rewrite\|proof\|synthesis> [--name NAME] [PROJECT_DIR]` | Implemented | Lists normalized facet descriptors; `--run --contract PATH` executes a facet. |
| `dynamo verify --contract PATH [--name NAME] [PROJECT_DIR]` | Implemented | Discharges one schema-validated proof obligation and exits successfully only if it is proved. |
| `dynamo verify --program PATH [--against CANDIDATE \| --rewrite PASS[,PASS...]] [PROJECT_DIR]` | Implemented | Checks typed SSA with Firestone. `--against` checks return-value equivalence; `--rewrite` applies selected passes (`rooted-dce`, `const-fold`, `copy-prop`, `const-prop`, `algebraic`, `cse`) in order and proves the changed candidate against the source. Exclusive `loop-algebraic` uses a checked structural certificate for cyclic blocks. |
| `dynamo verify --program PATH --invariants CONTRACT [PROJECT_DIR]` | Implemented | Checks project-defined structural predicates after SSA verification; all results must be `satisfied`. |
| `dynamo verify --stack-program PATH [--steps COUNT] [PROJECT_DIR]` | Implemented | Checks a stack-VM program, including branch targets, reachable join heights, fixed cells and internal calls. With `--steps`, runs it under an explicit instruction budget. |
| `dynamo verify --stack-bytecode PATH [--steps COUNT] [PROJECT_DIR]` | Implemented | Decodes bounded DSVM v1 toy bytes, then uses the existing stack checker and execution. |
| `dynamo verify --register-program PATH [--steps COUNT] [PROJECT_DIR]` | Implemented | Checks register-VM control flow and definite assignment. With `--steps`, runs the program under an explicit instruction budget. |
| `dynamo verify --register-program PATH --lift [--steps COUNT] [PROJECT_DIR]` | Implemented | Emits structurally verified SSA for supported bounded decoded register programs, including some terminating loops and private cells, after a concrete VM/SSA return check. Calls are refused; optional execution reports go to stderr. |
| `dynamo verify --register-bytecode PATH [--lift] [--steps COUNT] [PROJECT_DIR]` | Implemented | Decodes bounded DRVM v1 toy bytes, then uses the existing register checker, execution and optional SSA lift. |
| `dynamo doc [--output-dir DIR] [PROJECT_DIR]` | Implemented | Emits a Markdown reference generated from the normalized IR. |
| `dynamo execute [--strict] [--certificate FILE] [DIR] [--aux DIR]... [--primary NAME]` | Implemented | Runs the project's analysis, rewrite, proof, synthesis and lowering stages through the real engines and prints a `dynamo.facet-execution/v1` report. |
| `dynamo execute --schedule FILE [DIR]` | Implemented | Runs a user-authored `dynamo.pipeline-strict/v1` schedule through the real engines and prints a `dynamo.facet-execution/v2` report in which every stage is bound to the artifacts it consumed and published. An explicit `--schedule` wins over a schedule the project declares; several declared schedules are ambiguous and refused; none keeps the legacy path. |
| `dynamo execute --replay REPORT` | Implemented | Re-checks a `dynamo.facet-execution/v2` report in a fresh process without re-running the engines, re-deriving each obligation from the recorded payloads. |
| `dynamo bench [--plan] [--mahak PATH] [--benchmark ID] [--store DIR] [--work-root DIR] [--format FMT]` | Implemented | Plans or explicitly runs the opt-in Mahak suite. |

## `dynamo semantic`

`dynamo semantic <FILE>` reaches the **canonical C++ semantic model**
(`host/include/dynamo/semantic.hpp`, protocol `dynamo.semantic-model/v1`) from
the driver. It is an additive verb: it does not change any existing verb and
does **not** use the `dynamo-host` request protocol (which requires a legacy
`Dynamo.toml` project model). Instead it dispatches to the small standalone
binary `dynamo-semantic`, built from `host/src/semantic_tool.cpp` against the
header-only helper `host/include/dynamo/semantic_host.hpp`.

The tool parses the `.sem.json` file with `SemanticModel::from_json`, gates it
with A01's `dynamo::sem::a01::validate_strict`, and prints one deterministic
JSON line with protocol `dynamo.semantic-report/v1`:

```
{"protocol":"dynamo.semantic-report/v1","name":...,"version":...,"op_count":N,
 "canonical_hash":"<decimal>","validation_ok":bool,
 "operations":[{"name":..,"representation":..,"operand_count":N,
                "result_count":N,"stable_id":"<decimal>","traits":[..],
                "effects":[..]}, ...]}
```

`canonical_hash` and each per-operation `stable_id` are `uint64_t` content ids
emitted as **decimal strings** (never lossy JSON integers). Field order is
fixed and two runs on the same input are byte-identical. `validation_ok` is a
strictly structural/typed gate, not a proof or universal-equivalence claim.

Binary resolution: the driver uses `$DYNAMO_SEMANTIC_BINARY` when set, otherwise
`dynamo-semantic` next to the invoked driver (`BIN_DIR`). Malformed or
unreadable input yields a nonzero exit and a `dynamo-semantic:` error on stderr.

For example (after building `dynamo-semantic`):

```sh
DYNAMO_SEMANTIC_BINARY=/path/to/dynamo-semantic \
    python3 driver/dynamo semantic examples/09-wave-dialect/dialect.sem.json
```

## `dynamo init` and the dynamo-init boundary

The Python driver does not write the project file itself. `dynamo init`
executes the compiled C11 wrapper `dynamo-init` (built by `build.sh`), which:

1. exports the initialisation context as environment variables to the
   optional scaffold script — `DYNAMO_PROJECT_DIR` (absolute),
   `DYNAMO_SCHEMA_VERSION` (`dynamo.ir/v1`), `DYNAMO_IR_NAME`,
   `DYNAMO_IR_KIND`, `DYNAMO_IR_VERSION`, `DYNAMO_IR_DESCRIPTION`;
2. spawns the scaffold script through its shebang (`execve` directly; the
   kernel interprets `#!`), with a pipe as the IPC channel;
3. reads `key = value` lines the script prints on stdout and uses them to
   override the template defaults (unrecognised keys warn on stderr; a
   nonzero scaffold exit aborts without writing);
4. writes `Dynamo.toml` atomically (temporary file + rename).

A scaffold script may create files relative to `DYNAMO_PROJECT_DIR`.
Recognised IPC keys: `name`, `version`, `description`, `ir.kind`,
`ir.profile`, `abi.header`, `abi.binding`, `control_plane.entry`,
`control_plane.serialisation` (comma-separated), `data_plane.schemas`,
`data_plane.documents`, `data_plane.homoiconic`, `facets.analysis`,
`facets.rewrite`, `facets.proof`, `facets.synthesis` (comma-separated),
`benchmark.enabled` (`true`/`false`), `benchmark.profile`.
`driver/tests/scaffold-example.sh` is a working example of the contract.

## `dynamo check`

For every project directory, in order:

1. **TOML parse.** `Dynamo.toml` is read with Python `tomllib`; a parse
   error fails the project.
2. **Schema validation.** The parsed document (TOML → JSON) is validated
   against the pinned schema `driver/schema/dynamo-ir-v1.schema.json`
   (JSON Schema draft 7, `additionalProperties: false` everywhere).
   The driver uses Python `tomllib` and the `third_party/valijson`-based
   `dynamo-validate` executable for both manifest and data-plane schemas.
3. **Referenced files.** `ir.profile`, `abi.header`, `control_plane.entry`,
   every `facets.*` entry and `data_plane.homoiconic` must exist; the
   `data_plane.schemas` glob must match at least one `*.schema.json` file,
   and `data_plane.documents` must match at least one file.
4. **Data-plane contract validator.** The validator is invoked as
   `<validator> --project <dir>` with exit code 0 = all data-plane
   documents valid, 1 = validation failures, 2 = operational error.
    Lookup order: `$DYNAMO_CONTRACT_VALIDATOR`, `dynamo-validate` next to
    the invoked driver, `tools/contract-validate`,
    `tools/validator/dynamo-validate`, and
    `tools/validator/build.sh`'s default output path. If none is executable,
    manifest validation fails closed, so `dynamo check` cannot succeed.

If `benchmark.enabled` is true a note reminds that measurement is opt-in
only (docs/07-benchmarking.md); it is not an error.

## Host commands

`build`, `facet`, `verify` and `doc` use the same manifest and referenced-file
checks, require the data-plane validator, and pass the project sources to
`ldynamo`. JSON contracts and schemas are validated under `contracts/`.
Other contract formats have the same limits as in `dynamo check`.
`ir.profile` and `control_plane.entry` must resolve to the same file.

`dynamo build` writes `<name>_generated.h` and prints its path. Specify an
output directory outside the source project, or omit `--output-dir` to get
a fresh temporary directory. The generated header provides the operation
descriptors recovered from the CCAMR Lua declaration. It can be included
alongside the authored `[abi].header`. The generated `<prefix>_build_operation`
and `<prefix>_verify_operation` helpers check the opcode (an index in the
current descriptor table), operand arity and presence. Instances borrow the
operands from the caller. The `<prefix>_init_program`,
`<prefix>_append_operation` and `<prefix>_verify_program` helpers manage a
fixed-capacity sequence backed by a caller-owned array. Append checks all
live instances before adding a new one and leaves the array and count
unchanged on rejection. These are structural checks, not type, effect or
control-flow checks; the helpers allocate nothing and execute no IR.

`dynamo doc` follows the same output rules and writes `<name>_generated.md`.
It describes operations and facets without executing them. For graphical
profiles it also lists node and edge types, kinds, invariants and effects as
declared; it does not check whether a graph obeys them. Tree references list
expression and width types, operators, traits and invariants. The stack-VM and
register-VM references likewise report declarations, not VM execution or
binary lifting.

`dynamo facet` prints a JSON array with descriptor kind, name, IR, form
and source path. `--name` selects a profile by name within the chosen kind;
when a profile omits a name its script basename without `.lua` is used.
A missing kind or name is an error. Listing inspects the declarations without
running CCAMR Lua callbacks or Pebble adapters. `--run` requires a
schema-validated JSON document in the project's `contracts/` directory,
declared by `data_plane.documents`. For a Blackstone rewrite, run
from the checkout or pass the example's absolute project path. For a relative
kernel directory, the adapter searches the working directory and its ancestors
before falling back to the project and its ancestors. The contract path itself
is resolved from the working directory.

`dynamo verify --contract` requires a project JSON proof obligation and an unambiguous
proof profile. Pass a path relative to the working directory or an absolute
path; the document must be declared by `data_plane.documents` and validated
in the project's `contracts/` directory. Use `--name` to select a profile when there is more than one.
The command prints the proof result as JSON and returns nonzero for a verdict
other than `proved`. It checks the supplied SMT-LIB2 obligation, not the
correctness of the entire IR or the equivalence of arbitrary programs.

`dynamo verify --program` uses the same path and validation rules, but takes
one JSON program and does not select or run a proof facet. It reports `valid`
and Firestone-backed diagnostics for the supported SSA subset. Add `--against`
to compare two project SSA contracts; only a `proved` equivalence succeeds.
Alternatively, `--rewrite PASS[,PASS...]` applies the named passes left to
right and emits a candidate only after an equivalence check.
The SMT-validated passes are `rooted-dce` (drop unobserved pure definitions from
Firestone's data-dependence graph), `const-fold` (fold constant arithmetic in
one block), `copy-prop` (substitute and delete copies), `const-prop` (substitute
typed literals from earlier same-block constants), `algebraic` (the specified
typed integer identities), and `cse` (reuse exact pure expressions within one
block). Constant propagation leaves phi inputs and other-block uses alone;
CSE does not reorder instructions or match across terminators. The report's `rule`
is the comma-joined pipeline and `passes` records each pass's change count. The
contract and program modes are mutually exclusive. See
[Verifying a typed SSA program](../docs/08-ssa-programs.md).

For example, `ssa.catalogue.json` in the graphical SSA project accepts
`--rewrite const-prop,algebraic,cse,copy-prop,rooted-dce`. It reports change
counts of 2, 2, 1, 3 and 2 and removes six definitions after a final `proved`
comparison. `algebraic` implements `x + 0`, `x - 0`, `x * 1`, `x * 0` and
`eq(x, x)` under the fixed modular integer semantics; see the linked pass table
for operand and result restrictions. The host verifies the final candidate
before comparing it against the original source. A final `unknown` never
emits a candidate and reports zero removals.

`--rewrite loop-algebraic` applies those identities only in reachable cyclic
blocks. Firestone SCCs identify loop blocks, including self-loops and
irreducible regions. An independent checker requires identical signature,
CFG, phis and instruction positions, permitting only the specified total
integer identities. A changed result reports `status: "certified"`,
`result: null` and `certificate: {"rule": "loop-algebraic.v1", "checked": N}`.
This structural rule preserves every execution step for any iteration count;
it is separate from the SMT verdicts and uses no finite execution as proof.
Repeating the pass is allowed; mixing it with other passes or using disconnected
CFGs is refused with `unknown` and no candidate. See the
[loop proof conditions](../docs/08-ssa-programs.md#a-checked-structural-rule-for-loops).

`dynamo verify --program PATH --invariants CONTRACT` accepts a schema-validated
`dynamo.invariants.v1` document under the same declaration and path rules as
the program. It returns `kind: "ssa-invariants"`, the project `name`, and an
`invariants` list of `{name, kind, status, detail}`. Each predicate is
`satisfied`, `violated` or `unknown`; any violated or unknown entry fails.
Invalid input and usage errors go to stderr. `--invariants`, `--against` and
`--rewrite` are mutually exclusive. The profile's `single_assignment`,
`dominance`, `type_consistency` and `valid_control_flow` names map to
`verify_ssa_program`; any other declared name requires an exact contract
label. CLI SSA modes without that contract reject such declarations. See
[Project-defined SSA invariants](../docs/12-project-invariants.md) for the
catalogue and explicit truth conditions.

Add `--allow-lua-invariants` to explicitly enable `lua_predicate` entries in
that contract. Each carries `params.source`, a single `return EXPR` in the
bounded pure subset documented in the same reference. CCAMR parses the source;
Dynamo interprets comparisons, boolean operators, lengths and field/index
access over immutable verified SSA records. Calls, functions, loops, mutation
and host facilities are unsupported. Lua entries are `unknown` without opt-in;
unsupported source, evaluator errors and exhausted limits are also `unknown`
and fail the command. This does not execute the project's facet callbacks.

`dynamo verify --stack-program` uses the same path and validation rules.
It checks control targets, fall-off, reachable stack heights at joins and
return shape using Firestone. Signed i32 programs may use stack manipulation,
branches and loops; unreachable stack states are ignored, while instruction
fields and targets are always checked. `targets` contains source instruction
indices. Pass `--steps COUNT` to also run it; a trap or an exhausted budget exits
unsuccessfully, with no value. Each source instruction (including a branch,
jump or return) counts as one step. Structural verification does not prove
termination or absence of overflow. The optional `memory`, `functions` and
`call_depth` fields describe fixed initialized i32 cells and zero-argument
internal i32 calls, with private operand stacks per activation and a shared
source instruction budget. See [Stack VM programs](../docs/09-stack-vm-programs.md)
for the extension's limits and truth conditions.

`dynamo verify --register-program` checks the same contract rules and uses the
same execution statuses. Branches and jumps use instruction indices; the
register file starts unassigned. See
[Register VM programs](../docs/10-register-vm-programs.md) for fixed initialized
i64 cells, zero-argument internal calls, depth limits and the shared source
instruction budget. These extensions are refused by `--lift`.

Add `--lift` to emit a `dynamo.ssa-program.v1` document directly on stdout.
The input is checked first; reachable loops, incompatible live register kinds,
SSA resource limits and trapping VM executions are refused. Every output
passes SSA verification and a concrete empty-input return comparison, without
an SMT proof. `--lift` requires `--register-program` or `--register-bytecode` and is mutually exclusive
with `--against` and `--rewrite`. With `--steps`, the input VM runs after
lifting and its existing execution report goes to stderr; a trap or exhausted
budget exits nonzero. See [Binary lifting](../docs/11-binary-lifting.md) for
the C++ API, output rules and limits.

`--register-bytecode PATH` accepts the explicit binary path relative to the
working directory, including outside `contracts/`. It snapshots at most
98,320 bytes and decodes the versioned [DRVM v1 toy wire format](../docs/13-register-bytecode.md).
It uses the same statuses, execution budgets and lift checks as the decoded
JSON path; project and JSON contract validation still apply. Object files and
native instructions remain unsupported.

`--stack-bytecode PATH` applies the same explicit-path and snapshot rules with
a bound of 49,168 bytes and the [DSVM v1 toy wire format](../docs/14-stack-bytecode.md).
It decodes the scalar and control opcodes into the existing stack checker;
cells, internal functions, SSA lifting, objects and native instructions are
not encoded. Both binary verbs keep project and JSON contract validation.

These commands default to the current project directory. The build directory
contains the driver entry and its `dynamo-host` companion;
`DYNAMO_HOST_BINARY` can select an alternate companion.

## Files

| File | Purpose |
| --- | --- |
| `dynamo` | Driver entry (`init`, `check`, `semantic`, `build`, `facet`, `verify`, `doc`, `bench`). |
| `dynamo-init.c` | C11 wrapper implementing `dynamo init` (POSIX process/pipe interfaces for the IPC boundary). |
| `build.sh` | Standalone `cc` build of the wrapper; no CMake target (AGENTS.md §8). |
| `schema/dynamo-ir-v1.schema.json` | The pinned `dynamo.ir/v1` schema. |
| `tests/run.sh`, `tests/schema-validate.py`, `tests/scaffold-example.sh` | Test suite. |

`dynamo-init` (the compiled binary) is a build artefact and is not tracked;
run `build.sh` to produce it.
