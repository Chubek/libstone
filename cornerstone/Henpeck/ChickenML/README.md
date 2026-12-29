# ChickenML 0.1

ChickenML is Henpeck's pure Standard-ML-shaped metalanguage, inspired by ML's
original role as the LCF metalanguage. It **uses Shiba30's actual
`languages/standardml` parser**: its interpreter consumes the checked
`SHIBA30-TREE/1` AST/CST projection, resolves the surface application sequences
from that grammar, and elaborates the supported subset. It does not evaluate
source by passing it to Python `eval`, execute native ML, or replace the
Shiba30 parser with a second grammar. Shiba30's full syntax coverage and the
optional MLton static checker remain independently useful, but MLton is not
required for this runtime. Henpeck, not Shiba30, owns execution.

## Build and run

Requirements: Python 3.10+ and a POSIX host; C++17 for independent proof
replay; Shiba30 Standard ML parser plus Tree-sitter runtime >=0.25. With
Tree-sitter development files installed, `parser.sh` compiles its shipped
parser in a private directory. For repeated runs, build the trusted native
parser once using the documented Shiba30 recipe:

```sh
cd ../../Shiba30/languages/standardml
cc -std=c11 -O2 -Igrammar/src tree.c grammar/src/parser.c \
   grammar/src/scanner.c -ltree-sitter -o /tmp/shiba-sml-parser
cd ../../../Henpeck/ChickenML
make check SML_PARSER=/tmp/shiba-sml-parser
./chickenml.py --parser /tmp/shiba-sml-parser examples/metalanguage.sml
./chickenml.py --parser /tmp/shiba-sml-parser --plan --goal-kind imp \
    examples/tactics.sml
```

The equivalent CMake configuration is:

```sh
cmake -S . -B /tmp/chicken -DBUILD_TESTING=ON \
   -DCHICKENML_SML_PARSER=/tmp/shiba-sml-parser
cmake --build /tmp/chicken
ctest --test-dir /tmp/chicken --output-on-failure
```

The parent Henpeck build can include this directory; the independent
`Henpeck::ChickenML` interface target and `chicken-replay` host executable
link only LibProof. The SML integration test is enabled when the actual
parser is available, either from Shiba30's CMake target, an explicitly
configured executable, or Tree-sitter via pkg-config. No test stub pretends
an absent parser exists.

## Metalanguage syntax and semantics

```sml
fun intros 0 tactic = tactic
  | intros n tactic = Henpeck.thenAll (Henpeck.intro, intros (n - 1) tactic)

val solve = Henpeck.first (Henpeck.assumption, Henpeck.auto)
fun main goal =
  if Henpeck.goalKind goal = "imp"
  then intros 1 solve
  else solve
```

- Pure `val` declarations, simultaneous bindings, non-recursive and mutual
  recursive `fun` declarations, curried multi-clause functions and lexical
  closures. `fn`, `case`, `let`, `if`, `andalso`, `orelse`, sequences; tuples,
  lists, `true`, `false`, `nil`, integer and string constants, unit.
- Patterns: variables, wildcard, literal, unit, tuples, lists, cons,
  annotations, layered `as` patterns. Match failure is an error; no unhandled
  match can be construed as a successful proof.
- Hindley-Milner inference with occurs-check, polymorphic generalization in
  this pure language and equality-type constraints. All branches are checked
  before interpretation. Ground type annotations and the opaque
  `Henpeck.tactic`/`Henpeck.goal` types are supported.
- Standard fixed infix precedences for `* div mod + - ^ :: @ = <> < <= > >=`,
  tight function application and `op` escapes; right associativity for
  cons/append. Checked signed 64-bit arithmetic; ordering and arithmetic
  specialize to integers. SML decimal/control/string-gap escapes are decoded.
- Pure Basis subset: `not`, `~`, `Int.toString`, `List.length`, `List.null`,
  `nil`, and the standard operators above. The `String` structure supports
  `size`, `substring (text, start, length)`, `concat`, `concatWith`,
  `isPrefix`, `isSuffix`, and `isSubstring`. String positions count Unicode
  code points; an out-of-range slice is an error. Host proof functions are
  provided as explicit bindings.

This is an executable **subset**, not full Standard ML '97 static/dynamic
semantics. Local generative datatypes, refs, exceptions, paths,
modules/functors, custom fixity, arbitrary free type-variable annotations, records,
character/word/real literals, overloaded numeric operators, the full Basis
and native ML FFI are outside this version. Valid SML outside the subset is
rejected explicitly. `fun` supports recursive computations with finite fuel;
it is not a trusted termination proof.

## Native proof protocol

The ML language cannot construct the opaque native theorem type. It produces
an inert, serializable tactic-plan value. Semantics of the built-in plans:

| ML value | Operation |
| --- | --- |
| `Henpeck.intro` | Implication/negation introduction |
| `Henpeck.introForall` | Fresh universal introduction |
| `Henpeck.split` | Conjunction subgoals |
| `Henpeck.left`, `Henpeck.right` | Select disjunction branch |
| `Henpeck.refl`, `Henpeck.assumption` | Checked reflexivity up to definitional equality, or exact assumption |
| `Henpeck.auto`, `Henpeck.finite`, `Henpeck.bvDecide`, `Henpeck.linarith` | Existing bounded LibProof proof producers |
| `Henpeck.noop` | Leave this goal pending |
| `Henpeck.thenAll (a,b)` | Run `a`, then apply `b` to each resulting goal |
| `Henpeck.first (a,b)` | Try `a`; on inapplicability only, roll back and try `b` |
| `Henpeck.cases (a,b)` | Use the first disjunctive hypothesis in canonical context order; close its left case with `a` and its right case with `b` |
| `Henpeck.repeat (n,a)` | Apply plan `a` exactly `n` times to current subgoals (or until solved), `0..256` |

`cases` is implemented for HOL and IHOL. Both branch plans must close their
goals; they see the original context plus their own disjunct. If there is no
disjunction or either branch does not close, `cases` is inapplicable and
`first` can try its alternative. The branch proofs share the plan's execution
budget and the resulting certificate uses existing `Assume`, `OrElim` and
`Weaken` rules. For example, after introducing `(p || q)` into the context, the
following plan proves `q || p`:

```sml
val main = Henpeck.cases
    (Henpeck.thenAll (Henpeck.right, Henpeck.assumption),
     Henpeck.thenAll (Henpeck.left, Henpeck.assumption))
```

A program's selected entry (default `main`) can be a tactic or a function
from a read-only goal snapshot to a tactic. `Henpeck.goalKind`,
`Henpeck.assumptionCount` and `Henpeck.goalText` inspect the initial goal, not
a theorem. The plan protocol is `CHICKENML-PLAN/1`: newline-separated
preorder opcodes; `thenAll`, `first`, and `cases` consume two child plans, and
`repeat N` consumes one. Plans are parsed strictly; unknown opcodes, extra records,
malformed integers and over-limit plans are rejected. Native proof replay is
against the exact original judgment, including its assumption set and theory.
An inapplicable plan, remaining goals, an exhausted budget, malformed data or
a denied axiom do not yield a certificate.

```cpp
#include "ChickenML/Replay.hpp"
using namespace Firestone::proof;
Theory theory;
auto p = Term::free("p", Type::boolean());
Judgment goal{{}, implies(p,p)};
auto cert = Henpeck::ChickenML::replay(theory, goal,
    "CHICKENML-PLAN/1\nthenAll\nintro\nassumption\n");
if (!cert) throw Error("proof failed");
auto theorem = Kernel().check(theory,*cert);
```

The C++ embedding API offers `encode_goal`/`decode_goal` (`HPG1;` prefix +
LibProof canonical judgment encoding), `snapshot`/`encode_snapshot`,
`decode_plan`, and `replay`. Policy and proof limits are supplied by the
embedding host. The standalone native CLI accepts an FST theory and HPG1
goal file, exposes a
`describe` command and a `prove` command reading the plan on stdin and
returning checked FSP1 certificate bytes. This CLI denies arbitrary axioms
under LibProof's default policy. For proof-directed evaluation and replay in
one command:

```sh
./chickenml.py --parser /tmp/shiba-sml-parser --prove \
  --theory theory.fst --goal-file goal.fsg --replay build/chicken-replay \
  examples/tactics.sml > result.fsp
hencheck theory.fst result.fsp
```

The Python embedding API exposes `run(source, parser, goal=..., entry=...,
fuel=...)`, `plan_wire(plan)`, and `prove(source, theory, goal_file, replay,
parser, entry=..., fuel=...)`. Native consumers should verify certificates at
their own admission boundary; `run`/`--plan` can never attest a theorem.

## Resource and trust boundary

The interpreter bounds source/tree bytes, nodes, expression/type recursion,
search fuel, ML integer and string sizes and plan expansion. The native
adapter caps plan bytes, nesting, operation count and proof budgets. The
profile parser and replay child executables have time and output limits; the
caller selects their paths as trusted tools. Use an OS sandbox for hostile
native plugins and a supervising process for arbitrary resource exhaustion.
The interpreter exposes no arbitrary shell, filesystem, network or native
execution primitives. The Python interpreter is **not** a proof checker or a
proof of sandbox security. LibProof independently checks every candidate
certificate before publication. Source diagnostics contain Shiba30 byte
offsets; unsupported constructs/type errors are explicit ChickenML errors.

## Registering ChickenML extensions

`Host.hpp` invokes a selected ChickenML module through the genuine Shiba30
parser, passing an immutable initial-goal snapshot through stdin. The native
host registers `module_tactic` as an ordinary LibProof tactic or with a
Henpeck `Session`. `Extension.hpp` additionally integrates with the public
SDK registry:

```cpp
#include "ChickenML/Extension.hpp"
Henpeck::sdk::Registry registry;
Henpeck::ChickenML::Module module;
module.runtime = "/trusted/henpeck/ChickenML/chickenml.py";
module.parser = "/trusted/shiba-sml-parser";
module.source = "/project/tactics.sml";
Henpeck::ChickenML::register_script(registry, "project.tactic", module);
module.source = "/project/filter.sml";
Henpeck::ChickenML::register_filter(registry, "project.filter", module);
```

A filter is a pure `string -> string` function. It receives the UTF-8
presentation text (not a theorem handle) and returns replacement UTF-8 text.
The SDK preserves the exact checked theorem. `register_plan_producer` also
accepts a supervised external interpreter implementation which returns a
candidate plan. The same native replay and policy apply to all such producers.
The built-in POSIX host launches explicit tools without a shell, limits
interpreter fuel, time, input and output, and kills the dedicated process
group on timeout or output overflow. Tool and source paths are selected by
the embedding host, never by the extension. The parent must still treat the
native interpreter executable and its environment as trusted, and use OS
sandboxing for untrusted arbitrary executables. `--snapshot-stdin` and
`--filter-stdin` are the corresponding bounded process entry points.

## Parametric algebraic datatypes and recursive values

ChickenML now supports module-level nominal, parametric algebraic datatypes,
including mutually recursive families, constructor payloads, typed patterns
and structural equality where the carried types admit equality. Constructors
are resolved from declarations, not capitalization conventions. Every nominal
type has a unique identity, so shadowed declarations cannot be confused.
Constructor schemes are freshly instantiated by the Hindley–Milner checker.

    datatype 'a tree = Leaf of 'a | Node of 'a tree * 'a tree
    fun size (Leaf _) = 1 | size (Node (l,r)) = size l + size r
    val rec count = fn 0 => 0 | n => 1 + count (n-1)
    val main = size (Node (Leaf 2, Leaf 3))

Pure higher-order Basis functions `List.map`, `List.filter`, `List.foldl`,
`List.foldr` and `List.rev` use the same runtime fuel and call-depth counter
as ordinary functions. Mutually recursive `val rec` function bindings use
the same checked closure machinery as `fun`. Local datatype escape,
references, exceptions, full modules/functors and unrestricted SML Basis
remain outside the pure metalanguage; unsupported syntax never bypasses
type checking or native theorem replay.
