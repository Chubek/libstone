# Henpeck

Local reproducible projects and stdio LSP: [Tools/README.md](Tools/README.md).

Henpeck is Libstone's programmable proof assistant, logical engine and
proof-directed language-tool generator. Version 0.1 runs on the shared
Firestone LibProof foundations; it is not a verified implementation of a full
general-purpose prover. The original implementation workbook remains in
[workbook](workbook/00-reference-workbook.md).

## Build

From the repository root:

```sh
cmake -S cornerstone/Henpeck -B build/henpeck
cmake --build build/henpeck --parallel 2
ctest --test-dir build/henpeck --output-on-failure
cmake --install build/henpeck --prefix "$HOME/.local"
```

Or `make -C cornerstone/Henpeck check`. The core requires C++17 and C11;
the ChickenML interpreter requires Python 3.10+ and Shiba30's genuine SML
parser (Tree-sitter >=0.25). Supply an explicit executable with
`-DCHICKENML_SML_PARSER=/path/to/shiba30-sml-parser`, or provide Tree-sitter
via pkg-config. When CMake finds Tree-sitter through pkg-config and discovers
no other parser, it builds and installs `chickenml-sml-parser`, including in
builds with `BUILD_TESTING=OFF`. See [ChickenML](ChickenML/README.md).

CCAMR is enabled by default and Xtl is opt-in
(`-DHENPECK_EXTENSIONS_XTL=ON`; requires its normal repository dependencies).
A lean core build uses `-DHENPECK_EXTENSIONS_CCAMR=OFF
-DHENPECK_EXTENSIONS_XTL=OFF`. QuoinTeX's extension requires the
Quoinstone::TeX SDK and C++20, separate from the portable exporter.

Henpeck uses the in-tree [Headstone SMTLIB2](../../headstone/SMTLIB2)
headers for SAT/SMT search. The installed CMake SDK includes those headers;
there is no solver executable to install. When compiling against a source
checkout without CMake, add `headstone/SMTLIB2/include` to your include paths.
The bundled SMTLIB2 BigInt snapshot and LibProof's source BigInt share a
header guard and the same reviewed definition, so either header include order
works. This compatibility requires the matching headers from this checkout.

### Simdette synthesis sampling

CMake enables `HENPECK_WITH_SIMDETTE` by default when the in-tree
`leadstone/Simdette` headers and C++20 compiler support are available.
Use `-DHENPECK_WITH_SIMDETTE=OFF` for the C++17 scalar build. The exported
target propagates the selected profile. See [sampler coverage](Algorithms/Synthesis/README.md#simdette-sampling).

## ProofGen

[ProofGen](Extraction/ProofGen/README.md) provides three composable pipelines:
constructive extraction, proof-directed synthesis and certificate-checked IR
compilation, with a public target/stage SDK and explicit target assurance.
Use `henpeck proofgen --help` or the standalone `henpeck-proofgen`.

## Quick start

See the [standard-library guide](Stdlib/README.md) for available modules,
load order, and installed usage.

```sh
h=build/henpeck/henpeck
p=cornerstone/Henpeck
"$h" check --out /tmp/checked "$p"/Stdlib/Logic.hen "$p"/Stdlib/Arithmetic.hen
"$h" replay --details /tmp/checked/identity.fst /tmp/checked/identity.fsp
"$h" dependent --out /tmp/constructive "$p"/Stdlib/Dependent.hdt
"$h" witness /tmp/constructive/natWitness.fsd
"$h" normalize --out /tmp/normalized /tmp/constructive/natWitness.fsd --fst
"$h" dependent --out /tmp/indexed "$p"/Stdlib/Indexed.hdt
"$h" dtt /tmp/indexed/two.fhi
"$h" generate --out /tmp/generated "$p"/Stdlib/Arithmetic.hlang
"$h" eval "$p"/Stdlib/Arithmetic.hlang 'Eq(Add(Lit(2),Lit(3)),Lit(5))'
"$h" canonicalize "$p"/Stdlib/Arithmetic.hlang ' Eq ( Lit(2), Lit(3) ) '
"$h" tex --out /tmp/proof-doc /tmp/checked/identity.fst /tmp/checked/identity.fsp
```

Output directories must not already exist. An I/O error can leave an incomplete
directory, never a successful checker verdict for a corrupted artifact.
`replay --details` prints the checked judgment and the declared axioms
actually used. `replay` and `tex` both accept `--no-classical` and repeatable
`--allow-axiom NAME` options to select the replay policy.

### HOL source

```
theory Propositional : HOL {
    theorem identity : forall p:Bool, p -> p
    proof { intro p; intro h; exact h; }
    theorem commute : forall p:Bool, forall q:Bool, p && q -> q && p
    proof { auto; }
}
```

Types are Bool, Int, Nat, BV1..BV4096, named sorts and function types.
Typed quantifiers, lambda, arithmetic, Boolean connectives, calls and
nonrecursive definitions elaborate to LibProof terms; binder IDs are not
source names. Literals use context when possible, and `Nat(0)`, `Int(1)`,
`BV8(255)` annotations disambiguate. Use `IHOL` and
`--intuitionistic` for the constructive simple-type profile.
The script engine includes introduction, split, left/right, exact, apply,
witness, assumption, induction, reflexivity, axiom, auto, focused, dpll,
ground_resolution, equality, linarith, finite, bv_decide, affine_smt,
solve and smt. `simp` invokes the bounded built-in search/definitional
conversion, not an unrestricted equational completion package.

Use `exact name with (term, ...);` or `apply name with (term, ...);` to
specialize leading universal binders of a local hypothesis or previously
checked theorem. Arguments are checked against the binder types in order.
`exact` requires the specialized conclusion to match the goal; `apply` can
also open the leading implication premises as subgoals. For example, in a
module loaded after `Stdlib/Logic.hen`:

```
theorem zero_reflexive : Nat(0)=Nat(0)
proof { exact nat_reflexive with (Nat(0)); }
```

For an assumed disjunction, `cases h as hp, hq;` opens the left and right
branches in that order. Each branch gets its own hypothesis name:

```
theorem or_swap : forall p:Bool, forall q:Bool, p || q -> q || p
proof { intro p; intro q; intro h; cases h as hp, hq; right; exact hp; left; exact hq; }
```

`reflexivity` also checks definitional equality, for example when one side
unfolds to the other. See the [proof script reference](Frontend/README.md)
for the rules and branch scoping.

Supply modules in dependency order. A Workspace is a monotonic shared theory;
imports validate the named preceding module, not module-local visibility.
A failed source load preserves the previous snapshot and admitted theorems.
No implicit file inclusion or automatic native loading. Named axioms have
no authority unless the checker policy explicitly allows them.
Proof reuse in an extended theory reconstructs and replays the prior proof,
not just a stored theorem ID.

### Dependent source

```
theory Indexed : DTT {
    family Vec(1);
    constructor Nil() : Vec(0);
    constructor Cons(n:Nat, item:Nat, tail:Vec(n)) : Vec(succ(n));
    theorem one : Vec(1) = Cons(0,7,Nil());
    theorem self : Id(Vec(1),one,one) = refl(Vec(1),one);
}
```

The DTT source language uses annotated `pi(A:Type0,...)`, `lam(x:A,...)`,
`sigma`, `let`, `app`, `pair`, `fst`, `snd`, `Nat`, `succ`,
`rec`, `Id`, `refl` and `J` terms. All family declarations must precede
constructor/theorem use; mutually recursive families share a checked signature.
The direct strictly positive profile validates natural indices, constructor
field scopes and dependent elimination with `elim(Family,...)`; see
[Inductives](Inductives/README.md) for precise restrictions. Constructive
witness and computation export is distinct from HOL classical proofs.

### Generating a DSL

```
language Arithmetic {
    root formula;
    sort expr : Int;
    sort formula : Bool;
    constructor Lit(x:Int) : expr = x;
    constructor Add(x:expr,y:expr) : expr = x+y;
    constructor Eq(x:expr,y:expr) : formula = x=y;
    law literal_exact : forall x:Int, eval_Lit(x)=x
    proof { auto; }
}
```

DSLGen emits a typed ASDL schema, checked denotations and a portable
interpreter. CCLog emits NeoTMG and Tria grammars plus a Shiba30 manifest
and CCAMR model. The generator provides explicit evidence for constructor
definitions and user laws, and separately lists open backend obligations.
QuoinTeX emits document and certificate artifacts; generated TeX alone is
not proof. [Plugins](Plugins/README.md) documents the typed builder,
finite synthesis API and generator registry. The source language above
currently requires constructor semantics; inference of a missing
denotation is available through the C++ synthesis API.
`henpeck canonicalize` checks an expression's constructor syntax and sorts
without evaluating denotations, and prints its canonical source.

## Extending source proof scripts

```sh
"$h" check --ccamr extension "$p"/Stdlib/Auto.lua "$p"/Stdlib/Extension.hen
# Requires the Xtl-enabled build:
"$h" check --xtl extension "$p"/Stdlib/Auto.xtl "$p"/Stdlib/Extension.hen
# Register a ChickenML tactic whose entry receives the actual goal snapshot:
"$h" check --chicken extension "$p"/ChickenML/chickenml.py \
  /path/to/shiba30-sml-parser "$p"/Stdlib/ChickenTactics.sml \
  "$p"/Stdlib/Chicken.hen
```

Use `--native-plugin NAME FILE.so` to explicitly load a trusted prover
module and expose its tactic in source. Use `--chicken-plan NAME FILE`
to bind a previously emitted plan without starting Python. The actual
ChickenML script can use ML functions to construct tactics depending on
the goal. All these extension paths return proof candidates checked
against the exact original judgment. SDK filters may transform
presentation text, but cannot alter theorem identity or admission.

After installing a build with the bundled SML parser, the ChickenML example
can also run entirely from the install prefix (using the default `bin` and
`share` directories):

```sh
prefix="$HOME/.local"
data="$prefix/share/henpeck"
"$prefix/bin/henpeck" check --chicken extension "$data"/ChickenML/chickenml.py \
  "$prefix"/bin/chickenml-sml-parser "$data"/Stdlib/ChickenTactics.sml \
  "$data"/Stdlib/Chicken.hen
```

The [ChickenML standard library](ChickenML/README.md#standard-library-tactics-and-presentation)
also includes reusable tactic recipes and a Markdown proof report filter.

## SDKs

- `Core/Session.hpp`, `Frontend/Frontend.hpp`: immutable checked proof
  artifacts, theory snapshots, tactic registry, transactional workspace.
- `SDK/Henpeck.h`: versioned C11 opaque embedding API; C callbacks borrow
  evidence bytes only during the call. `SDK/HenpeckPlugin.h` is the C11
  proof-provider/presentation-filter ABI.
- `SDK/Embedding.hpp`, `SDK/Plugin.hpp`: typed host/extension registry and
  checked certificate admission. `SDK/NativeLoader.hpp`: explicit trusted
  POSIX plugin loading.
- `Solvers/Engine.hpp`: portfolio, solver registration and explicit
  attempt statuses. `Logics/`: object logic tools, including independent
  IMALL checking, Hoare VCs, resources and finite CTL.
- `Extensions/`: actual CCAMR and Xtl proof producers and filters.
- `ChickenML/`: Shiba30 Standard ML AST interpreter, typed ML programs,
  tactic combinators, process host and plugin registration. Pure
  presentation filters preserve the original checked theorem.
- `Plugins/`: DSLGen, CCLog, QuoinTeX and public generator registry.

The installed CMake package exposes `Henpeck::henpeck` (headers) and
`Henpeck::embedding` (C11 shared library). Optional extension headers
require the corresponding CCAMR/Xtl/Quoinstone SDK dependencies.
Host-authorized native callbacks and tool executables are trusted code;
a certificate check is not process memory isolation. Use OS isolation
for untrusted native modules and hostile external tools.

## Extended mechanical logic algorithms

The [algorithm layer](Algorithms/README.md) provides 15 independently
testable families, with explicit domain-specific evidence or LibProof
certificate replay. The CLI and C embedding host register the additional
proof-producing tactics and a bounded portfolio. C++ consumers link
`Henpeck::algorithms` for registration; individual headers are also
available through `Henpeck::henpeck`.

```sh
build/henpeck/henpeck algorithms
build/henpeck/henpeck check cornerstone/Henpeck/Stdlib/Algorithms.hen
ctest --test-dir build/henpeck -R henpeck.algorithm --output-on-failure
```

`henpeck algorithms` lists the family headers, evidence types and named
tactics. Families with structured evidence expose their checkers through
the C++ SDK.

## Foundations and guarantees

`FSP1` is a checked HOL proof DAG pinned to its exact `FST` theory.
`FSD1` is a separately checked dependent term/type pair.
`FHI1` additionally binds the checked inductive signature.
These are not interchangeable. Only replay creates opaque checked
results. Failures, timeouts, counterexamples and unknowns do not admit
theorems. Export and extraction do not claim verified target code
generation; native dependencies and checker implementation are part
of the trusted computing base.

See [Solvers](Solvers/README.md), [Logics](Logics/README.md),
[Inductives](Inductives/README.md), [Extraction](Extraction/README.md)
and [ChickenML](ChickenML/README.md) for exact supported profiles.
The new algorithm layer supplies bounded, explicit implementations of
superposition, pattern unification, well-founded ranked induction,
Presburger/Gröbner, CDCL, DPLL(T), IC3/PDR and grammar-guided synthesis.
Unrestricted higher-order unification, arbitrary dependent inductive
families, unrestricted recursion without accessibility evidence, coinduction, complete FOL/SMT,
unbounded synthesis, and full SML '97 execution remain outside the
implemented profiles. The separate algebraic and transition-system
certificate formats are not automatically HOL theorem formats. Unsupported
or unproved work must remain explicit rather than become a trusted theorem.

## General synthesis SDK

See [General synthesis](Algorithms/Synthesis/General.md) for typed semantic
templates, jointly constrained targets, reusable bounded synthesizer plans,
witness providers, cost-directed proof replay, portable evidence and
translation-model checks. [Advanced synthesis](Algorithms/Synthesis/Advanced.md)
adds recursive FHI1 search, HCP1 objectives, native schedules, progressive
search and checked x86-64 BV64 machine-code emission. The `synth-joint`, `synth-replay` and
`synth-joint-replay` commands supplement the existing scalar `synth` command.

## Completion pass

See [COMPLETION.md](COMPLETION.md) for the executable extensions, new
certificate formats, regression cases and explicit unfinished research
obligations. In particular, `henpeck synth`, `henpeck normalize`,
the `lk` proof tactic and `henpeck-tool` project/LSP utility are now
available through the standalone build.
