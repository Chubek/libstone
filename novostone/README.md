# Novostone

Executable compiler-method libraries based on
`/mnt/aleph/dossier-on-modern-cc-design/` as the design source of truth. The
seven compiler-method components form a small, testable compiler substrate with
relational analysis, transactional optimization, speculation/recovery,
proof-carrying rewrites, checked register allocation and native lowering, and learned
profitability decisions.

The independent [ActionSemantics](ActionSemantics/README.md) language synthesizer
uses Mosses and Watt's Action Semantics framework. Its Aurocks/ASDL frontend
translates `.acsem` syntax and semantic equations to standalone C, Python, Rust,
or Pascal interpreters and LaTeX documents.

The independent [EDIR](EDIR/README.md) component provides the normalized
Encoding Description IR for target instruction forms, profile composition,
bidirectional encoding/decoding, exact re-encoding and symbolic fixups.
It can import existing Sandstone descriptions, and is suitable as the
instruction-description contract for a future global encoder/decoder.

## Components and dependencies

| CMake target / directory | Implementation | Dossier basis |
| --- | --- | --- |
| `Novostone::Datalog` / `Datalog` | Aurocks/ASDL source frontend, typed relations, indexed delta joins, semi-naive recursive fixed points, stratified negation, dependencies, budgets and counters | Chapter 07's relational analysis substrate |
| `Novostone::CCDB` / `CCDB` | Stable IDs, immutable snapshots, serializable transactions, tracked disjoint rebasing, dependency-aware caches, checkpoints and audit log | Chapters 07, 20, 22, 30 |
| `Novostone::DatabaseBasedIR` / `DatabaseBasedIR` | Relational SSA, edge-checked phis, dominance, liveness, natural loops, local memory chains, reference evaluator | Chapters 07, 16, 17; system blueprint |
| `Novostone::QueryBasedIR` / `QueryBasedIR` | Declarative rewrites, conditional constant propagation, rooted DCE, CFG simplification, CSE, forwarding, differential validation | Chapters 09, 39 |
| `Novostone::SpeculativeIR` / `SpeculativeIR` | Explicit assumptions, guards, frame snapshots, parameter specialization, invalidation, resumable deoptimization | Chapters 03, 04 |
| `Novostone::CostCC` / `CostCC` | Target-specific ridge regression, calibration, model persistence, drift quarantine, fallback, ranking and measurement logs | Chapters 11, 27 |
| `Novostone::PCC` / `PCC` | Deterministic constrained rewrite artifacts, SMT-LIB2 obligations for all built-in rewrites, and abstract and x86-64 SysV register-allocation checks | Proof-carrying optimization vertical slice |
| `Novostone::PCCPackage` / `PCC` (optional) | Signed source-level packages, independent proof replay, and a verifier for OpenSSH forced-command deployment | Authenticated proof distribution |
| `Novostone::ActionSemantics` / `ActionSemantics` | `.acsem` parser, generated AST/visitor, validated action equations, five synthesis targets | Mosses and Watt's Action Semantics |
| `Novostone::SequentIR` / [SequentIR](SequentIR/README.md) | Typed normalized cuts, linear/affine contexts, target scheduling, C89/Python generation and native scripting APIs | Sequent-calculus compiler IR |
| `Novostone::EDIR` / [EDIR](EDIR/README.md) | Validated ISA codec descriptions, portable JSON/binary profiles, exact wire transforms, C/C++ SDK, optional verification and Sandstone adapters | Encoding-description IR |

Dependency order:

```text
Datalog -> CCDB -> DatabaseBasedIR -> QueryBasedIR -> CostCC
                                 -> SpeculativeIR
                                 -> PCC
```

The seven compiler-method libraries share the same CCDB/Datalog substrate. No external database,
package download, solver, or machine-learning runtime is required for the core
libraries. PCC optionally uses the separately compiled vendored Satie SMT-LIB2
frontend; without it, obligations are emitted with `Unknown` discharge status.
Public headers of the compiler-method libraries live at
`novostone/<component>/<component>.hpp` in namespace `novostone`. EDIR
uses its independent installed `<edir/EDIR.hpp>` and C11 `<edir/edir.h>`
interfaces and also provides a standalone `find_package(EDIR CONFIG)`.

## Build, test, and run

```sh
cmake -S novostone -B build-novostone -DCMAKE_BUILD_TYPE=Debug
cmake --build build-novostone --parallel
ctest --test-dir build-novostone --output-on-failure
build-novostone/novostone demo
build-novostone/novostone optimize novostone/examples/wrapping.nir
build-novostone/novostone run novostone/examples/sum-loop.nir 10
build-novostone/novostone analyze novostone/examples/sum-loop.nir
build-novostone/novostone optimize novostone/examples/equal-phi.nir
build-novostone/novostone pcc novostone/examples/pcc.nir \
  --frontend smtlib2 --transforms constant_folding,local_cse
build-novostone/novostone validate novostone/examples/wrapping.nir novostone/examples/wrapping.nir 728
build-novostone/novostone datalog novostone/examples/reachability.dl Reach
build-novostone/novostone format-datalog novostone/examples/reachability.dl
build-novostone/ActionSemantics/acsem --check novostone/ActionSemantics/examples/expressions.acsem
build-novostone/ActionSemantics/acsem --target c novostone/ActionSemantics/examples/expressions.acsem -o expressions.c
cc -std=c11 expressions.c -o expressions
./expressions < novostone/ActionSemantics/examples/store.term
```

The aggregate build enables Novostone through `LIBSTONE_BUILD_NOVOSTONE`.
Standalone options are `NOVOSTONE_BUILD_TESTS` and `NOVOSTONE_BUILD_TOOLS`,
defaulting to the shared Libstone options. `EDIR_BUILD_TESTS` and
`EDIR_BUILD_TOOLS` inherit those defaults and can be set independently.
C11, C++20, CMake 3.20 and Perl 5.14+
are required to build. Native Aurocks generates the parser from
`Datalog/Datalog.g`; `scripts/asdl.pl` generates its owned syntax tree from
`Datalog/Datalog.asdl`. Generated files live in the build directory. Installed
libraries need neither Perl nor the source tree; no string-pool file is used.
ActionSemantics uses the same generators for its separate grammar, AST and
elaboration visitor. CMake builds the host Aurocks tool automatically unless
`LIBSTONE_AUROCKS_EXECUTABLE` points to a prebuilt native tool with `$OFFSET`
support. CLI backend tests require Python and discover optional Rust, Free
Pascal, and LaTeX toolchains.
`BUILD_SHARED_LIBS=ON` builds shared libraries; Unix installations use relative
runtime paths so the CLI and transitive libraries resolve within the prefix.

PCC options are `NOVOSTONE_PCC_USE_SATIE` (default `ON`) and
`NOVOSTONE_PCC_REQUIRE_SATIE` (default `OFF`). When no compiled Satie package is
discoverable, PCC remains usable as an emitter and reports checking as
`Unknown`. Set `NOVOSTONE_PCC_SIGNED_PACKAGES=ON` to build the signed package
tools with OpenSSL 3 Crypto. See [PCC/README.md](PCC/README.md) for the Satie
build, proof coverage, CLI formats, and native verification limits.

Installation exports a relocatable CMake package:

```sh
cmake --install build-novostone --prefix /your/prefix
cmake -S novostone/tests/consumer -B build-novostone-consumer -DCMAKE_PREFIX_PATH=/your/prefix
cmake --build build-novostone-consumer --parallel
ctest --test-dir build-novostone-consumer --output-on-failure
```

```cmake
find_package(Novostone CONFIG REQUIRED)
target_link_libraries(my_compiler PRIVATE
  Novostone::QueryBasedIR Novostone::SpeculativeIR Novostone::PCC)
```

## Build and optimize a function

```cpp
#include <novostone/QueryBasedIR/QueryBasedIR.hpp>
using namespace novostone;

ccdb::Database database(ir::program(), [](const auto& s) { ir::verify(s); });
ir::Builder builder(database, 1); // one i32 argument
auto block = builder.block();
auto x = builder.emit(block, ir::Op::Param, {}, 0);
auto zero = builder.emit(block, ir::Op::Const, {}, 0);
auto sum = builder.emit(block, ir::Op::Add, {x, zero});
builder.emit(block, ir::Op::Return, {sum});
auto source = builder.finish();

auto uses = source.query("Uses"); // rows, dependencies, revision, cache status
auto candidate = query::optimize(source);
auto optimized = query::apply(database, candidate); // rejects a stale source
auto result = ir::evaluate(ir::load(optimized), {42});
// result.value == 42; candidate.explain() describes each rewrite
```

`ir::Builder` constructs one function; the first block is its entry. Its blocks
can be allocated before emitting branches. `ir::store` writes a complete verified
function into an open transaction. `ir::publish` also checks the expected source
snapshot. Imported block/instruction IDs are reserved against future allocation.
Replacing an existing guarded body with `ir::store` is rejected before staging
edits, because core-function replacement cannot repair its recovery metadata.

## Semantic contract

The implemented dialect has one value type: a 32-bit integer bit pattern.
`add`, `sub`, and `mul` wrap modulo 2^32; `eq` and unsigned `ult` produce 0 or 1.
`select` and `branch` treat any nonzero condition as true. There is no poison or
implicit undefined overflow. Constants and parameter indices use `immediate`;
other operations require an immediate of zero.

`load(address)` and `store(address, value)` access an explicitly supplied vector
of i32 cells. Addresses are cell indices, not host pointers. Invalid accesses
produce `memory bounds` before performing the access. Stores are recorded in an
ordered observation trace. Loads are potentially trapping and are never treated
as dead pure operations. Instructions execute in block order. Rewrites never move
or duplicate stores; load removal requires prior successful-access and alias
evidence (see below). The argument count must exactly match the
function signature, even if optimization removes an unused parameter.

Blocks end in `jump`, `branch`, or `return`. The verifier checks unique positive
entity IDs, operand/target arity, reachable blocks, terminator placement, defined
values, and dominance including same-block definition order. Parameters belong
to the entry block. Leading `phi` instructions select values by predecessor edge,
with all phis assigned **in parallel**. Every CFG predecessor appears exactly
once, and each incoming value must dominate its source edge. Entry phis,
duplicate predecessors, and misplaced phis are rejected. Loop-carried data no
longer needs artificial heap traffic. Execution has a caller-controlled step budget. Budget
exhaustion is a host resource limit, not a language exception; optimization can
change instruction counts.

`ir::Outcome` reports a returned value or deterministic trap, memory, ordered
writes, and execution state. `ir::equivalent` compares semantic observations,
excluding SSA temporaries and step counts. `ir::resume` is the low-level recovery
API: its supplied PC and live values must be valid for that function.

Construct cyclic phis before their backedge values, then bind the edges:

```cpp
auto counter = builder.emit(header, ir::Op::Phi);
// ... emit the loop body and its `next` value ...
builder.incoming(counter, entry, zero);
builder.incoming(counter, body, next);
```

`Instruction::operands[k]` and `targets[k]` describe a phi's incoming value and
predecessor. These records are not CFG successor edges. `State` retains the
predecessor and captured parallel phi inputs, so suspension/resumption between
phi assignments preserves cyclic swaps.

`ir::effects` exposes read/write/trap summaries. `ir::memory_dependencies` produces
a per-block single-state chain: each access names the preceding memory access
(zero denotes block entry). These are local dependence edges, not global
MemorySSA or an alias proof across control-flow merges.

### Global SSA analyses

`ir::liveness(snapshot)` provides block live-in/live-out, edge live sets, and
instruction before/after sets tagged with the source revision. The corresponding
`LiveIn`, `LiveOut`, `LiveEdge`, `UseAt`, `BlockDef`, and `PhiUse` relations are
queryable through CCDB. Phi operands are uses on their **incoming edges**, not
uses in the join block; this avoids making values live on unrelated predecessors.
All phis share one parallel before/after boundary in instruction-level results.
Recovery `Binding` values are also live at their guard, even without ordinary
SSA users. Limits passed to `liveness` apply separately to each analysis query.

`ir::liveness(function)` analyzes a core function without recovery metadata.
`ir::natural_loops(function)` returns dominance backedge headers, latches, member
blocks, and exit edges. Multiple latches with the same header are merged; nested
loops remain distinct. Irreducible cycles are not claimed to be natural loops.
`Liveness::explain()` and the CLI `analyze FILE` expose the resulting facts.

### Text format

`ir::dump` and `ir::parse` round-trip the verified core function:

```text
novostone VERSION ARITY ENTRY_BLOCK
block BLOCK_ID
instr ID OPCODE IMMEDIATE OPERAND_COUNT OPERANDS... TARGET_COUNT TARGETS...
```

Version 1 retains the original phi-free grammar; version 2 additionally permits
phi operand/predecessor lists. The dumper selects version 2 only when needed.
The parser accepts both and verifies the full CFG.

The CLI's `optimize` command writes this format to stdout and rewrite explanations
to stderr. CCDB's separate `Snapshot::dump()` includes revision and all primary
relations, including speculative metadata. Core-function text is not a serializer
for speculative versions or cost models.

## Datalog and CCDB contracts

### Source frontend

The same typed engine accepts C++ rules and parsed source:

```cpp
auto module = datalog::parse(R"(
  .decl Edge(from: integer, to: integer).
  .decl Reach(integer, integer) derived.
  Edge(1, 2). Edge(2, 3).
  Reach(X, Y) :- Edge(X, Y).
  Reach(X, Z) :- Reach(X, Y), Edge(Y, Z).
)", "example.dl");
ccdb::Database database(module.program);
auto transaction = database.begin();
transaction.insert(module.facts);
auto source = transaction.commit("load source");
auto reachable = source.query("Reach");
auto normalized_source = datalog::dump(module);
```

Every declaration and statement ends with `.`. Column labels are optional;
`integer` means signed 64-bit, and `symbol` means a byte string. A relation is
base by default; `derived` explicitly permits rule heads and forbids imported
facts. Declarations may follow uses. Bare identifiers in terms are variables,
`_` is an anonymous wildcard, and strings are double-quoted constants.
`!Relation(...)` is negation. A constant-only seed rule can have an empty body,
for example `Ready() :- .`. Comments start with `//` or `#` and end at newline.

String escapes are `\"`, `\\`, `\n`, `\r`, `\t`, `\0` and `\xHH` (exactly two
hexadecimal digits). Quoted relation names and `?"quoted variable"` preserve
arbitrary C++ API names during round trips. Normalization preserves column labels,
schemas, rule order and facts. It discards comments and formatting.
Duplicate facts retain set semantics. No include, implicit file access, shell, foreign call,
arithmetic functor or aggregate directive is executed or supported.

`ParseError` reports the source name, byte offset and one-based line/byte column.
Whole-program stratification errors point to the beginning of the source.
`ParseLimits` defaults to 1 MiB of source and 10,000 statements. The source
frontend caps relation/atom arity and rule bodies at 256. Parsed statements and
abandoned alternatives share an ASDL arena that is freed on success or failure;
the public parser serializes Aurocks global state for concurrent callers.
Semantic validation uses the same `Program::validate_rule`, type checks and
stratification checks as the C++ API. Failed parsing returns no partial module.

`DatabaseBasedIR/Analysis.dl` is the authoritative source of the built-in IR
schemas and rules, including reachability, edge-aware liveness, dead groups and
rewrite candidates. CMake embeds it into the library, and `ir::program()` parses
and validates it once. Editing this file triggers regeneration; no second C++
rule database is maintained. The migration preserves the previous exact rule
signature, including ordering, so existing CCDB checkpoints remain compatible.

`Transaction::insert(Facts)` validates a whole source fact set before staging it.
An invalid batch leaves both facts and write dependencies unchanged. Publication,
cache invalidation, deletion and tracked rebasing use the ordinary CCDB paths.

### Defining facts with CSV, JSON and YAML

Use `.data RELATION FORMAT PAYLOAD.` alongside ordinary facts. A backtick
pair encloses literal, possibly multiline data. A double-quoted Datalog string
works too, including escapes. Payloads are always data, never filenames.

```text
.decl Edge(src: integer, dst: integer).
.data Edge csv `1,2
2,3`.
.data Edge csv_header "dst,src\n4,3\n".
.data Edge json `[{"dst":5,"src":4}, [5,6]]`.
.data Edge yaml `- src: 6
  dst: 7
- [7, 8]`.
```

These statements add the seven edges from 1 through 8. The declaration may
follow the data. Use the same formats with external files through the CLI.
For example, from the Novostone directory the second command extends the
example graph and derives `(1, 6)`.

```sh
novostone datalog examples/data.dl Reach
novostone datalog examples/data.dl Reach --data Edge csv_header examples/edge.csv
novostone datalog graph.dl Reach --data Edge json edges.json --data Node yaml nodes.yaml
```

- `csv` reads positional rows without a header. Quote fields containing
  commas, quotes or line breaks with double quotes and double embedded quotes.
  Whitespace and blank lines are data.
- `csv_header` reads a header row first. Each declared label must appear once.
- `json` reads an array of arrays or objects. Use JSON integers for integer
  columns and strings for symbols. Null, Boolean and floating values fail.
- `yaml` reads a single sequence of sequences or mappings. CSV and YAML
  interpret scalar text according to the column type. Integers must be signed
  64-bit decimal values. Quote YAML null-like symbols. Nulls, aliases,
  anchors, custom tags and nested fields are unsupported.

Use one field per column, including for unary relations (e.g. `[[1],[2]]`).
Object and mapping keys match column labels exactly in any order. Name every
column for these rows. Missing, duplicate or extra fields fail. Only declared
base relations accept data. Repeated inputs union their facts. Formatting a
module preserves labels and emits ordinary facts, independent of input format.

In C++, call `datalog::load_data(module, "Edge", "json", "[[1,2]]")` with
in-memory bytes. The function validates the entire batch before merging it
and returns the row count before deduplication. Invalid data throws
`std::invalid_argument`. Inline errors surface as `ParseError` on the directive.
The optional fifth argument is `ParseLimits`. Each external input defaults
to 1 MiB and 10,000 rows. Inline payloads share the source budgets, with
each directive costing at least one statement and each row counting once.

The CMake build embeds the Millstone CSV kernel and the in-tree yaml-cpp
and nlohmann JSON snapshots. Their headers stay private to the build.

### SMTLIB2 integer guards

Use `@smt` to filter a binding and `@exists` to search an inclusive integer
interval for a local witness. For example, this derives only `Pairable(6)`.

```text
.decl Job(integer).
.decl Pairable(integer) derived.
Job(6). Job(7). Job(20).
Pairable(N) :- Job(N), @smt("(< x0 16)", N), @exists("(= (* 2 w) x0)", 1, 8, N).
```

The first argument is one quoted SMT-LIB formula. For `@exists`, the next
two arguments bound `w` (lower then upper). A reversed interval is empty.
The remaining arguments name `x0`, `x1`, etc. in order. Each argument
after the formula must be an integer literal or an integer variable bound
by a positive body atom. Guard position in the body is immaterial. Both
evaluators check guards after joins and negation, before inserting the head.
A witness never binds a Datalog variable or introduces new values.

In C++, append `SmtGuard` records to `Rule::guards` before adding the rule.
For example, the second guard above is
`SmtGuard{"(= (* 2 w) x0)", {Term::constant(1), Term::constant(8), Term::var("N")}, true}`.
Guarded programs use signature version 2. Unguarded programs keep version 1.

The private header-only dependency on `headstone/SMTLIB2` accepts its
conjunction fragment of linear integer arithmetic, including comparisons,
`distinct`, affine sums, differences and multiplication by numeral coefficients.
Arithmetic is exact beyond the signed 64-bit input range. Commands, general
disjunction and nonlinear products are rejected during validation.
Each formula is limited to 4096 bytes, 256 tokens and 32 nesting levels.
Translation has a 32768-unit constraint expansion budget.

Keep witness intervals small. Each candidate reserves work for the whole
interval, even on an early match. The charge per possible witness is
`4 * (dimensions + 1) * (constraints + 1)` where dimensions count positional
inputs plus the optional witness. A plain guard has one possible assignment.
Exhaustion or an undecided solver result raises `BudgetExceeded`.
`Statistics::smt_checks` counts solver calls.

### Evaluation

Declare integer/symbol columns and mark derived relations explicitly. Rules use
`Term::var`, `Term::constant`, and `Term::any`. Every head or negated variable must
occur in a positive body atom. Anonymous wildcards in negation are existential
tests. Repeated variables enforce equality. Type/arity errors, unbound variables,
and recursion through negation are rejected. Extensional facts cannot be written
to derived relations. Relations have set semantics and deterministic tuple order.

Evaluation restricts work to the queried dependency closure, uses bound-column
indexes for joins, and computes each stratum's least fixed point. The default
semi-naive evaluator seeds nonrecursive rules once, then evaluates recursive rules
with at least one previous-round delta input. Nonlinear and mutually recursive
rules are supported; negative inputs come only from completed lower strata.
`Program::evaluate(..., limits, datalog::Evaluation::Naive)` retains a synchronous
full-recomputation reference for differential tests. `Result::statistics` records
rounds, rule evaluations, tuple visits and index builds. These are deterministic
engineering counters, not measured wall-clock speedups. Fact and work
budgets throw `datalog::BudgetExceeded` on exhaustion. Fact validation and index
construction consume work too; joins are capped at 256 body atoms to bound native
recursion depth. Malformed public term/type discriminants are rejected. This is
a function-free engine with both C++ and source APIs. Its grammar is the explicit
subset above, rather than the dossier's illustrative nominal type notation.

CCDB starts at an empty bootstrap revision. A snapshot owns its data and remains
usable after later commits or database destruction. Transactions stage a private
copy, run validators before publication, and atomically compare the base snapshot
identity. Conflicting or foreign revisions cannot publish. Failed transactions
can be corrected or aborted. Destroying an uncommitted transaction discards it.
Allocated/reserved IDs are never recycled, including after abort.

Caches record transitive **base-relation** dependencies, including negative
dependencies. Unrelated commits retain cached results; affected queries recompute
from primary facts, so deletions retract recursive consequences correctly. The
invalidation granularity is a relation, not individual tuples. By default,
transactions use whole-revision conflict checks. Facts are copied, rather than
maintained by a disk-backed storage engine.
Snapshot reads and independent transactions are thread-safe; each transaction
itself is single-threaded. The audit log records successful commits and their
changed relations. Rejections propagate exceptions to the caller.

### Dependency-checked independent transactions

`commit()` retains its strict stale-revision rejection. For independently edited
relations, opt into `commit_disjoint()`. Transaction `relation()` and `query()`
reads automatically register base-relation dependencies, including transitive and
negative query inputs. Writes register their relation too. `preview()` exposes an
unrestricted snapshot, so it conservatively records every primary relation as read.

```cpp
auto first = database.begin();
auto second = database.begin();
// Read and edit distinct relations through these transaction objects.
first.insert("Profile", {std::int64_t{42}});
second.insert("TargetFlags", {std::string("scalar")});
first.commit_disjoint("profile update");
second.commit_disjoint("independent target update");
```

The example assumes those relations were declared in the database's program.
Rebasing compares per-relation **versions**, not just contents, so an intervening
change followed by restoration (ABA) still conflicts. The engine overlays only
the write set on the current head, re-runs all validators against that merged
candidate, and publishes with a head-identity check. Concurrent head changes
trigger bounded retries; conflicting read/write sets always reject. Validators
must be replay-safe, depend on their supplied snapshot, and avoid external effects.

For facts consumed through an external base snapshot, call
`transaction.depend(base, {"AnalysisRelation", ...})` before `commit_disjoint()`.
The base must be the transaction's exact source snapshot. Unregistered external
reads are outside this opt-in protocol's correctness contract; use ordinary
`commit()` when dependencies cannot be enumerated. Whole-function IR publication
continues using the conservative strict path. Audit events record the original
source revision, actual parent, changed relations and registered reads.

### Checkpoints

`Database::checkpoint()` captures primary facts, the allocation high-water mark,
the originating revision, and a complete canonical schema/**rule** identity.
`Database::restore(expected, text, limits)` parses under byte/fact caps and
publishes a new local revision through the usual validators and conflict check.
It rejects truncated, trailing, duplicate, mistyped, or incompatible data; cached
analyses are never deserialized. Old snapshots remain usable after restoration.
Allocated-but-aborted IDs remain reserved across a checkpoint round trip.

```cpp
auto checkpoint = database.checkpoint();
ccdb::Database restored(ir::program(), [](const auto& s) { ir::verify(s); });
auto revision = restored.restore(restored.snapshot(), checkpoint);
```

Checkpoint strings preserve symbols containing quotes, backslashes, newlines or
NUL bytes. The caller handles file I/O and atomic file replacement. Checkpoints
are not authenticated artifacts, write-ahead logs, or serializers for process-local
assumption registries.

## Query-based optimization

`Fold`, `ConstCandidate`, `CopyCandidate`, `CopyValue`, and `Dead` are Datalog
relations. They drive constant folding for add/sub/mul/eq/ult; add-zero, sub-zero,
sub-self, mul-zero, mul-one, eq-self, ult-self; constant/equal-arm select reduction;
copy propagation; and dead pure instruction elimination. Rule priority and tuple
order resolve conflicts deterministically. Every replacement is reverified and
committed before the next query. Explanations retain consumed relations and local
rewrite revision numbers alongside the original source revision.

`query::Candidate` construction is restricted to the built-in engine or an
unchanged verified baseline. CostCC can rank these objects but cannot manufacture
a rewrite or bypass its legality checks. A candidate's semantic root is an actual
snapshot identity, not merely a revision number. Speculative snapshots require
recovery-aware transformations and are rejected by the generic optimizer.

`query::Options` bounds rewrite count, cumulative Datalog work, per-query facts,
and cumulative conditional-analysis work. Exhaustion returns the last verified candidate prefix (possibly the
unchanged input), with `budget_exhausted()`, `stop_reason()`, and conservative
charged `query_work()` / `analysis_work()` metadata. Partial edits are never exposed, and running
out of optimization budget does not itself fail compilation. These are work-unit
limits, not wall-clock deadlines; structural verification has separate cost.

The second optimization regiment also includes:

- **Branch folding:** constant/nonzero conditions and identical targets become
  jumps; unreachable blocks are removed and surviving phi edge lists repaired
  in the same verified transaction.
- **Uniform phis:** identical incoming values reduce to their common value.
- **Local CSE:** pure expressions are value-numbered inside one block, with
  commutative keys for add/mul/eq. Phis are not ordinary expression keys.
- **Load forwarding:** a previous successful load/store of the same address
  proves availability and bounds. An intervening unknown-alias store destroys
  the evidence; stores at provably different constant addresses retain it.
  Analysis never forwards across blocks or beyond this dialect's fixed-size,
  single-threaded, nonvolatile memory model.

### Third-regiment global optimization

`query::propagate(function, work_budget)` implements sparse conditional constant
propagation (SCCP) with the lattice `Unknown -> Constant -> Overdefined`, sparse
SSA-user updates and an executable-edge worklist. Phis meet only executable
incoming edges. A late edge or a changing backedge widens constants; no edit is
authorized by a provisional analysis value. Loads and parameters are overdefined,
and the analysis conservatively follows control flow beyond potentially trapping
accesses rather than assuming they succeed. Budget exhaustion throws instead of
returning a partial fixed point. `Propagation::explain()` exposes values and edges.

After cheap relational/local rewrites, the optimizer uses completed SCCP constants
to replace pure expressions and phis, then revisits branch folding and CFG repair.
Promoted phis move after the remaining parallel phi group. Set
`Options::conditional_constants = false` to disable this exploration; its work is
bounded separately by `Options::analysis_work`.

`Needed` / `DeadGroup` relations additionally trace dependencies backwards from
observable roots, including trapping loads, stores, control flow, returns and
recovery bindings. Entire unneeded pure cycles are removed in one verified
transaction: deleting one phi at a time would leave dangling cyclic uses. This
does not remove CFG loops or change observable divergence. Rooted DCE is
conservative about all potentially trapping memory operations.

### Bounded semantic validation

`query::validate(before, after, inputs, step_budget)` compares return values,
traps, final memory, and ordered write traces. It reports `Passed`, `Mismatch`
(with the first reproducible counterexample), or `Inconclusive` when either
execution exhausts its resource budget. Two equally timed-out executions never
count as equivalent. Empty or wrong-arity input domains are rejected.

`query::corpus(arity, seed, samples, max_memory)` creates reproducible boundary
and random cases under allocation caps. `apply_checked` requires a passing report
before calling the ordinary stale-revision-checked publication path. This gate
supplements, rather than replaces, built-in rewrite legality.

```cpp
auto inputs = query::corpus(ir::load(source).arity, 728);
auto report = query::validate(ir::load(source), ir::load(candidate.result()), inputs);
// inspect report.explain(), including its finite-domain scope
auto committed = query::apply_checked(database, candidate, inputs);
```

The CLI `validate BEFORE AFTER [SEED]` exposes the same finite-domain check (exit
0 passed, 1 mismatch, 2 inconclusive); `run FILE [I32...]` executes with empty
initial memory. No finite-domain result is a universal proof.

On a mismatch, the CLI also prints a reduced reproduction. The library API
`query::minimize(before, after, input, ReductionOptions)` first rechecks the input,
then removes memory suffixes and simplifies argument and memory-cell bit patterns.
Surviving cells keep their addresses. Each accepted reduction must still produce
a completed mismatch in return value, trap, memory, or ordered writes. A trial
that exhausts its execution budget is counted as inconclusive and discarded.
The mismatch category may change during reduction.

`ReductionOptions::evaluations` caps paired executions (default 256, including
the required initial check); `step_budget` caps each execution (default 100000).
Exhaustion returns the last reproduced witness with `budget_exhausted = true`.
An initially matching or inconclusive input, zero evaluation budget, or wrong
argument count is rejected. `Reduction::explain()` includes the input, outcomes,
work counters, and stopping status. Reduction is deterministic and greedy; it
does not claim a globally minimal input or minimize the programs themselves.

## Proof-carrying optimization

`pcc::build(function, constraints)` packages the verified source IR, a complete
source SCCP fixed point, deterministic optimizer work counters, the accepted
rewrite prefix, its stopping reason, and transformed IR. The default constraint
set permits only constant folding and local CSE. Selection stops before the first
disallowed QueryBasedIR rewrite, so a later allowed rule is never reordered
across a policy boundary.

```cpp
#include <novostone/PCC/SMTProof.hpp>

pcc::RewriteConstraints constraints;
constraints.limits.max_rewrites = 100;
auto artifact = pcc::build(function, constraints);
auto proof = pcc::emit_smt_proof(artifact);
pcc::discharge_smt(proof);
if (!proof.all_proved()) {
  // Reject or preserve the artifact as unproved/Unknown.
}
```

Proof emission independently replays every recorded optimizer step and verifies
both IR endpoints. Constant folding uses exact 32-bit Boolean bit-blasting; CSE
encodes both matching expression circuits over shared operand words. Additional
obligations cover algebraic replacements, copy propagation, uniform phis,
branch folding with CFG and phi repair, same-block load forwarding, rooted dead
code and dead-cycle elimination, and SCCP constants. Use
`RewriteConstraints::all_query_rewrites()` to opt into all the built-in rules.

The optional Satie conduit parses and solves the selected standardized SMT-LIB2
frontend. Since each script asserts the negated claim, only `UNSAT` produces
`UnsatProved`; `SAT` is a counterexample and unavailable or unsupported checking
remains `Unknown`. The core `Artifact` and optional evidence attachments do not
themselves expose a positive trust bit.

The companion register allocator derives an interference graph from SSA
liveness, validates abstract argument/return register locations and explicit
constraints, and emits a one-hot Boolean obligation. It models no stack
arguments, spills, instruction constraints, call clobbers, or
prologue/epilogue. Callee-saved use therefore remains `Unknown` in the abstract
API. The separate [native verifier](PCC/Native.md) checks assembly for
straight-line i32 on x86-64 SysV Linux, including spills, stack frames,
callee-saved registers, and clobbers at calls to a checked unit-local helper.

The `novostone pcc` command emits a versioned diagnostic report containing the canonical
artifact core plus source/optimized IR, constraints, analysis, transformations,
and length-prefixed SMT code. `--frontend smtlib2` is mandatory;
`--require-proof` exits 3 if any obligation is not proved. The separate
`pcc-pack`, `pcc-verify`, and `pcc-serve` commands handle [signed wire
packages](PCC/Package.md) and regenerate proofs using a configured public key
and Satie; `pcc-serve` supports authenticated SSH deployment.

## Speculation and recovery

```cpp
auto assumptions = std::make_shared<speculative::Assumptions>();
auto assumption = assumptions->assume("argument usually equals 42");
auto version = speculative::Version::specialize(source, assumptions,
                                               {{x, 42, assumption}});
auto hit = version.execute({42});
auto miss = version.execute({7}); // resumes baseline at the failed guard
assumptions->invalidate(assumption);
auto invalidated = version.execute({42}); // baseline recovery
```

The supported refinement is a parameter instruction replaced by a constant, with
a guard immediately before that instruction checking the actual argument and
assumption epoch. `Assumption`, `Guard`, `Frame`, and `Binding` are stored CCDB
relations. Guards and frames have version-local IDs; assumptions have
registry-local IDs. Each frame records the baseline block/offset and the SSA values
live immediately before its parameter. Liveness comes from the baseline body and
includes future phi-edge uses; dead preceding temporaries need no binding.
Structural refinement verification independently recomputes these requirements,
checks that every required value is present, and rejects unavailable bindings.
Older conservative frames containing additional available values remain valid.
Liveness uses the standard Datalog analysis limits; failure to finish analysis
rejects specialization before publication.

Execute a speculative artifact through `Version::execute`, which interprets its
guard metadata. The core `ir::load` projection alone represents only its body.
On a failed guard, recovery retains memory, write trace, and consumed step budget,
reconstructs locals, and resumes the baseline **at** the original parameter. It
does not restart the function or replay prior effects. Every guard can be forced
to fail by ID for testing. Immutable versions pin their baseline snapshots.
Unknown forced-guard IDs are rejected. `Version::statistics()` exposes atomic
counts of executions, deoptimizations, predicate failures, invalidations and
forced failures. Version copies share counters. Multi-counter reads during
execution are not coherent epoch snapshots; quiescent totals are suitable for
profitability evaluation.

Invalidation is synchronized with execution: it waits for active executions to
leave their shared epoch lock; future entries fail the invalidated guard. This is
a coarse safepoint policy rather than asynchronous machine-code patching. A new
assumption gets a new identity. The SSA evaluator has one frame and no operand
stack, so nested frames, object materialization, native stack maps, and OSR are
outside this dialect.

## Learned cost ranking

`cost::Model::train` fits normalized ridge regression on four features: pure-op,
load, store, and control-transfer counts. Training and calibration workload names
must be disjoint. Context keys include target, ISA, cache description, optimization
context, and profile epoch; model versions are explicit caller-supplied strings.
Samples must have finite nonnegative features and positive measured latency.

The calibration score is `1 / (1 + RMS relative error)` on held-out samples. It is
an empirical ranking confidence score, not a statistical correctness guarantee.
Predictions also carry an empirical latency envelope using the largest absolute
held-out residual: `[max(0, prediction - error), prediction + error]`. Calibration
evidence records both sample counts and distinct workload counts for training and
calibration, so repeated observations are not presented as distinct workloads.
These ranges describe observed error; they are not statistical confidence
intervals and give no coverage guarantee for future measurements.

Unseen contexts, feature values outside training ranges, invalid predictions, or
confidence below the threshold trigger a deterministic weighted-count heuristic
for the entire candidate set. Missing calibration evidence also triggers fallback.
For multiple candidates, the predicted winner's upper envelope must be strictly
below every alternative's lower envelope. Overlap or a tie falls back to the
heuristic, even with a high aggregate confidence score. No shipped model claims
hardware speedups.

`Ranker::choose` logs context, model version, source revision, candidate features,
predictions, confidence, calibration counts, error envelopes, selected candidate,
and selection reason. `observe`
attaches measured latency and flags excessive relative prediction error. Drift
quarantines the active model after a model-selected decision; subsequent choices
use the heuristic even for in-range targets. `replace_model` requires a fresh
version identity before restoring model use, even if the retired model never
produced a ranking decision. Feedback for retired models cannot
quarantine a replacement. No feedback silently retrains models or changes legality.

`Model::serialize` / `Model::parse` preserve version, context, full-precision
coefficients, feature ranges, calibration confidence and evidence in a bounded, versioned,
locale-independent format. Invalid ranges, non-finite coefficients and truncated
or trailing artifacts are rejected. Format version 2 adds calibration evidence;
version 1 remains readable, but its missing evidence makes ranking fall back.
Re-serializing an older model preserves the absence of evidence. Persisted models contain no authority to
create or publish unchecked candidates.

### Dossier traceability for these extensions

Paths below are relative to the source-of-truth directory named above. The
dossier describes proposed architectures; these implementations cover the
following bounded portions of those proposals.

| Source | Implemented contract | Regression suite |
| --- | --- | --- |
| `chapters/04-deoptimization-as-an-ir-operation.md`, sections 1, 3–4 | Live recovery bindings, independent completeness/availability checks, preserved effects and resume budget | `novostone-recovery` |
| `chapters/11-compiler-with-a-learned-cost-model.md`; `chapters/27-compiler-with-explicit-uncertainty.md`, sections 1–4 | Held-out residual evidence, workload counts, uncertainty-aware ranking and conservative fallback | `novostone-uncertainty` |
| `chapters/39-semantic-fingerprints-and-metamorphic-compiler-testing.md`, section 3 | Reproducible input reduction using outputs, traps and effect traces under explicit budgets | `novostone-reduction` |

## Verification scope and current boundaries

CTest covers recursive/negated analysis, graph differential tests, cache
invalidation after deletion, concurrent publication, SSA rejection cases, text
round-trips, arithmetic overflow, memory traps, seeded random optimizer
differential tests, forced failure at every guard, exactly-once effects through
deoptimization, concurrent invalidation, calibration, and model fallback.
The added regression executable covers loop sums against an independent reference,
parallel cyclic phis, mid-phi suspension, malformed incoming edges, CFG/phi repair,
thousands of aliased/out-of-bounds memory cases, effect-dropping mutants, bounded
validation rejection, checkpoint recovery, model quarantine and concurrent cache
population during transaction validation.
The third test regiment compares semi-naive and naive recursion, relational and
independent worklist liveness, and abstract constants against observed executions.
It covers nonlinear/mutual recursion, cyclic deletion, dependency rebasing, write
skew, ABA and negative reads, replayed validators, executable-edge widening,
generated effectful CFGs, dead phi groups, and irreducible/nested loop boundaries.
The dossier suites cover compact and empty recovery frames, future phi-edge uses,
forced failure with prior stores, uncertainty overlap despite high confidence,
model-format migration, malformed calibration evidence, deterministic witness
reduction, and inconclusive or exhausted reduction trials.
The PCC suites cover deterministic rewrite-policy boundaries, modular-i32
folding, independently encoded CSE expressions, Satie UNSAT/SAT results,
malformed and unsupported obligations, SSA interference, invalid colorings,
callee-saved uncertainty, and impossible register-only allocations.

This implements the dossier's executable reference and bounded vertical-slice
approach. Verification combines structural checks, semantic differential tests,
and SMT obligations for the built-in PCC rewrites. Native verification covers
the documented assembly subset, not machine-code bytes. The current IR dialect
excludes calls, floating point, allocation, language-level exceptions, atomics,
FFI, and object shapes. CCDB is in-memory; Datalog uses
semi-naive fixed-point recomputation of affected queries rather than persistent
differential dataflow across revisions.
Future extensions can retain the same dependency and recovery contracts.
