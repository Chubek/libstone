# Structured Demiurge (v1)

The existing line-oriented dataflow DSL, NeoTMG pipeline, MuLL policy,
operator library, SDK and MLVM graph execution remain supported. Structured
Demiurge is an additional NeoTMG frontend for synthesizing programs with
control flow, higher-order functions and mutable objects. Choose a .dms file,
a first-line `# demiurge: structured` marker, or `--structured` on stdin.
Its Python-shaped syntax is parsed into explicit typed IR; the compiler never
executes the specification as Python. It is not a Python implementation.

Build from cornerstone/Demiurge with Make, C++20, C11, Perl and Python 3.9+:

    make test
    bin/demiurge examples/synthesized.dms -o build/demo
    build/demo
    bin/demiurge examples/synthesized.dms --emit native -o build/demo-native
    build/demo-native

## Program construction

A function has annotated parameters and a return type. Local declarations
use `name: Type = expression`. Assignment requires a declared local or field.
Blocks are lexically scoped. The compiler checks types and verifies explicit
returns on every path of non-Void functions. Statements include if/else,
while, for in range (one or two bounds), for in List, break, continue, assert,
return and expression statements. Imports, arbitrary Python expressions,
reflection, untyped variables, default/variadic arguments and unreachable
statements following return are rejected.

Types: signed-64 Int, Bool, UTF-8 Text, Void (return only), List[T],
Pair[A,B], Fn[[A,B],R], nominal object types. Lists and pairs are generic
built-in types; lists are invariant, and function signatures are exact.
Object constructors take positional field values in declaration order,
including inherited fields. Single inheritance, overriding with matching
signatures, subtype assignment/argument passing, mutable fields and dynamic
method dispatch are supported in Python, C11 and CCAMR/MLVM. Constructors
are synthesized from field declarations; no user-defined constructors,
multiple inheritance or abstract classes yet.

Functions can be recursive or passed as typed values. The map, filter and
fold builtins apply named or passed functions to List values. Higher-order
functions are not untyped host callbacks. Lambda syntax and closure conversion
are future work. Pair elements can be indexed with literal 0 or 1; lists
support signed indexing. Scalar print, list len, arithmetic, comparisons,
short-circuit Boolean expressions and conditional expressions are supported.
Int operations use checked signed-64 semantics; division is floor division.
C11 Text uses NUL-terminated UTF-8 and therefore rejects NUL literals.

    def accumulate(n: Int) -> Int:
        assert n >= 0, "negative count"
        total: Int = 0
        for i in range(n):
            total += i
        return total

    def apply(f: Fn[[Int], Int], n: Int) -> Int:
        return f(n)

    class Counter:
        value: Int
        def add(self, delta: Int) -> Int:
            self.value = self.value + delta
            return self.value

## Synthesizing expressions, entire definitions and object transitions

A hole takes a result type, ordered scalar feature expressions (variables and
field paths), and rows consisting of an input vector and expected output:

    def square(x: Int) -> Int:
        return hole(Int, [x], [([-3],9), ([2],4), ([4],16)],
                    operators=["mul"], depth=3)

The compiler constructs a typed SyGuS grammar and invokes the
headstone/SMTLIB2 SyGuS implementation through build/sygus. The solution
is independently replayed using structured signed-64 semantics before
entering the MIR. Available operators: add, sub, mul, neg, lt, le, eq,
and, or, not, if (Int), if_bool. Constants, depth (1..12) and operator
palette are configurable. The solver is bounded and intentionally rejects
unsupported/exhausted/unknown cases; it does not guarantee discovery of any
arbitrary program.

Whole function declarations can instead use pass-only bodies:

    @synthesize([([-3],9), ([2],4), ([4],16)], operators=["mul"])
    def square(x: Int) -> Int:
        pass

    @synthesize([([1,2,-3],5), ([-4,2],4), ([3,4],25)],
                strategy="reduction")
    def energy(xs: List[Int]) -> Int:
        pass

    class Counter:
        value: Int
        @synthesize([([0,2],2), ([3,4],7), ([-1,3],2)],
                    strategy="update", field="value", operators=["add"])
        def advance(self, step: Int) -> Int:
            pass

The default expression strategy synthesizes a return. Update synthesizes
an assignment to the named field and returns the new field value. By default
the feature vector for methods consists of all fields then parameters;
`inputs=["self.value","step"]` explicitly selects/reorders features.
Reduction synthesizes a typed filter-map-fold loop via the existing
MuLL/LibSynth SequenceSynth engine; the same operation can be inserted
with `reduce_hole(xs, [([1,2,-3],5), ...])`. Its grammar is the documented
five filters, four maps and two reductions; general loop/invariant and
recursive algorithm synthesis are not claimed. A program can compose
synthesized bodies with handwritten imperative, functional and object
control structure. See examples/structured.dms and examples/synthesized.dms.

## Contracts and evidence

Example agreement alone is not a universal proof. Optionally add an SMT
contract over ordered features v0, v1, ... and result:

    @synthesize([([0],1), ([2],3)], operators=["add"],
                requires="v0 >= 0 and v0 <= 10",
                ensures="result == v0 + 1")
    def increment(n: Int) -> Int:
        pass

Headstone SMTLIB2 Session checks a nonvacuous precondition and tries to
refute every postcondition/definedness obligation in QF_LIA, including
signed-64 bounds of intermediate operations. Only SAT for the precondition
and UNSAT for every counterexample obligation are accepted. Unknown,
unsupported nonlinear arithmetic, and counterexamples fail compilation.
The generated program guards the precondition. Candidate search is
example-directed; a contract failure rejects the selected candidate, rather
than iterating a full CEGIS loop. MIR witnesses distinguish finite examples
from solver-checked linear contracts; no proof-assistant certificate is
claimed. The solver's supported fragment is intentionally incomplete.

`--budget` is shared across structured holes (Headstone work units or
LibSynth candidate units), bounded further by native solver resource limits
and timeouts. It is not an operating-system sandbox or universal CPU budget.

## Output profiles and IR

Target | Description
--- | ---
ast | Raw parsed syntax tree, including locations
hir | Typed graph/tree, with unresolved holes
sygus | SMT-LIB/SyGuS synthesis queries for scalar holes
mir | Selected witnesses and checked typed expressions
lir | Scheduled structured statements, callable signatures and conservative transitive effects
smtlib2 | SMT verification queries, after successful contract checking
python | Standalone Python source
c11 | Portable C11 translation unit. Define DEMIURGE_MAIN for a standalone main
native | Optimized native executable through the platform C compiler (CC); requires -o
ccamr | CCAMR module exporting functions in a returned table
schedule | CCAMR executable program lowered from structured IR
semantic | Verified serialized MLVM ccamr.semantic IR, hex in JSON
mlvm | Executable semantic module with a native build/demirun launcher; no Python execution host
check | Resolve and verify, validate Python generation, no artifact

Use `--profile Python|C11|C11Library|Native|CCAMR|MLVM` to select a
CCAMR-defined profile from profiles/output or provide an explicit .lua file.
A profile returns JSON containing target and entry; its descriptor chooses a
verified lowerer and executable/library mode. It is not arbitrary code
generation by itself. A CCAMR or Python SDK plugin can register a custom
backend, receiving the typed structured LIR:

    bin/demiurge examples/synthesized.dms --plugin examples/structured-backend.lua --emit inventory

Structured plugins currently support backends only; graph libraries and
synthesis callback expansion remain part of the legacy .dem frontend. Custom
profile/plugin scripts are trusted code. Structured specifications are parsed
as a restricted language but generated applications have ordinary host
privileges. No security sandbox is claimed.

C11/native allocation uses a thread-local arena. Returned object/list values
remain valid until the caller calls demiurge_release_all(); the standalone
main releases its arena automatically. Library users must not retain arena
values across release or move ownership across threads. C11 failure traps
terminate the process with a diagnostic. Generated objects use typed data and
vtable dispatch. Exported functions have the dm_function_ prefix. Generated
native binaries do not require Python or the Demiurge runtime.

The MLVM launcher is a verified semantic module with an absolute shebang
pointing to build/demirun; keep that runner and libdemiurge.so together, or
invoke the relocated runner directly with the module file. Only output byte
and exit-status dispatches are supplied by the native launcher; expression,
control, higher-order, collection and object operations execute inside CCAMR.
Library-only CCAMR source can be emitted without an executable main. Linux
build/launcher tested; complete Windows parity remains work.

## SDK

SDK/demiurge.py compile_source(..., structured=True) and compile_file(.dms)
select structured compilation. target and profile are mutually exclusive.
compile_native_file(path, output) produces a binary without treating it as
text. The legacy C ABI remains the script/semantic-module ABI; the full
compiler remains available via CLI and Python SDK, not a fully native C API.

Set DEMIURGE_NEOTMG_PATH to a NeoTMG checkout root to override the default
adjacent checkout. Legacy custom .dem/.dlib operators are conservatively
effectful unless declared `pure operator NAME ...` (an author promise).
Standard pure libraries retain liveness pruning; Files/Streams are
effectful. Map/filter/fold check intermediate operator results as well as
their output collection. Structured lowering conservatively retains ordered
statements and annotates callable effects, including indirect calls.

## Scope and next steps

The implementation is a scoped, executable multi-paradigm synthesizer,
not a universal program synthesizer. Typed structured, graph and CCAMR IR
are inspectable; generic semantic optimization/superoptimization through
Dynamo, additional LibSynth strategies (including general CEGIS and
control-flow/loop template discovery), recursive/sum/refinement/resource
types, first-class closures, a Cephyr-specific backend, Millstone FFI,
proof-assistant certificates, hermetic projects/remote packages, plugin
sandboxing and complete Windows support remain future work.
