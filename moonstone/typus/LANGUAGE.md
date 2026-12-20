# Typus language and implementation

## Books and expressions

Books are processed in declaration order. `module M` sets a display label. Use
`import "other.typ"` to check a local book once, relative to the importing file.
Imports share one namespace. They do not create qualified modules. Use trusted
local files because the reader follows paths and has no sandbox.
Use # or // to the end of the line for comments. Whitespace separates tokens.
Semicolons between declarations are optional. Names start with an ASCII letter
or underscore. The bare underscore is reserved. Names beginning with $ in
diagnostics identify generated binders. Avoid reusing a global name for a parameter.
The word False is the Boolean constant. Use Bottom for the empty proposition.

| Expression | Interpretation |
| --- | --- |
| f(a,b) | Curried application |
| A -> B -> C | Right-associative function space |
| forall x y : A. B | Dependent product, also written pi (x : A, y : A). B |
| lambda x : A => b | Typed abstraction |
| sigma (x : A). B | Dependent sum |
| A * B | Binary product in a type position |
| pair(x,y) | Pair, checked against an expected product or sum |
| fst(t), snd(t) | Projections from a typed pair |
| requires Eq(A). B | Function type with an instance requirement |
| A -> B ! { IO } | Function requiring the IO capability |

Precedence increases from arrows through or, and, comparisons, addition and subtraction,
multiplication, division and remainder, then calls. Comparisons use ==, !=, <, <=, >, >=.
A single = introduces a body or a rule side condition. Use parentheses around a
lambda before applying it. Integers are unbounded Python integers with floor division,
and decimal literals use Python floats. String literals use double quotes.
Type-directed Peano numeral expansion works in calls to named functions with a
known Nat domain and in directly annotated Nat definitions. It requires the Nat
constructors Zero then Succ and limits literals to 200. Elsewhere use explicit
constructors. Bare numeric expressions default to Int.

## Types, values and proofs

The prelude supplies Prop, Type, Type1, Type2 and successive universes, Int, Float64,
Bool, True, False, Unit, unit, String, Char, Never, Name, Region, Effect and Map.
Prop has sort Type. Type has sort Type1. Products returning propositions are
impredicative. Other products take the maximum universe of their components.
The default checker allows cumulative sorts. Declaring universe Kind aliases Type1.

- `primitive X : Type` and `opaque X : Type` introduce abstract constants.
  Primitive attributes such as bits and align are stored in the JSON export.
  They describe representations and do not implement machine arithmetic or ABI layout.
- `alias F(A : Type) = A -> A` and kind declarations unfold during conversion.
  `newtype Id = Int` generates MkId and unId and keeps Id distinct.
- `signature f : A -> B` declares a symbol without a body. `def f(x : A) : B = b`
  abstracts the parameters and checks b. Include explicit arguments in calls.
- `axiom a : P` adds an assumption. `theorem t(P : Prop) : P -> P = lambda x : P => x`
  checks a proof. Use the audit command to inspect external declarations and rules.
- A context groups assume lines and axiom, theorem or signature declarations.
  An extension inherits all parameters. The name of a local theorem t in context C
  becomes C_t with the current assumptions abstracted in order.
- Records have an MkName constructor and Name_field projections. Fields may
  reference earlier fields. Extending a record copies its fields. A parameterless
  extension also adds a subtype edge. Variant constructors take the datatype
  parameters explicitly before payloads. Constructor names are global.
- Inductive constructors must return their family with uniform parameters.
  Recursive fields must refer directly to the family. Nested positive recursion
  and mutual inductives are outside this implementation. The positivity and
  universe checks are conservative syntactic checks, not a soundness proof.
- Inductive and variant declarations generate Name_rec and Name_ind. In order,
  supply the family parameters, result type or motive, one branch per constructor,
  any indices and the scrutinee. A branch receives each field followed immediately
  by its recursive result if recursive. Prop families eliminate into Prop. Type
  families use a Type-valued motive. Inspect the generated signatures with
  `./typus infer examples/Peano.typ Nat_ind`.

For example this fold computes 42.

```sh
./typus normalize examples/Peano.typ 'Vec_rec(Int,Int,0,lambda n : Nat => lambda x : Int => lambda xs : Vec(Int,n) => lambda r : Int => x + r,1,sample)'
```

The checker uses capture-avoiding substitution and compares bound names by binder
distance. Normalization unfolds definitions, reduces applications, computes
projections and eliminators and runs checked equations. It does not use unrestricted
eta or proof irrelevance. Computations use linear constructor patterns. Equation
coverage is checked by specializing a pattern matrix. Recursion requires a proper
pattern subterm of argument one. Use the indexed eliminator for dependent pattern
matches. No mutual recursion. Normalization uses a shared 100000-step budget per
CLI invocation and is also bounded by Python recursion depth.

## Extensions and their boundaries

A refinement checks a predicate at introduction by reducing it to True. Unknown
predicates fail conservatively. There is no SMT solver, automatic invariant induction
or runtime guard insertion. Values erase to their base representation. Subtype
declarations add trusted directed edges. Explicit + and - on primitive parameters
select covariance and contravariance. The default is invariant. No representation
conversion is generated by a subtype assertion.

Class instances are keyed by normalized concrete class applications. An instance
must provide every method, including inherited methods. Typus checks bodies
against the specialized field types. An intrinsic("name") is an external assumption.
Use Class_method(TypeArg,value,...) to select and reduce an implemented method.
The requires binder checks for an exact registered instance when a subsequent
argument is supplied. Resolution does not synthesize generic dictionaries.

Effect operations have the name Effect_operation. Applying an effectful signature
requires a declared superset of its capabilities in the definition being checked.
Use parentheses to delimit nested function types. Effect handling, execution,
row polymorphism and effect inference are outside the checker. A lambda binder
typed Owned(T) or a direct linear resource must occur once syntactically.
Borrowed and Shared are type constructors. No alias analysis, lifetimes, closure
escape analysis, destructor insertion or complete linear logic is implemented.

## Judgments and inference

A judgment has parameters ending in Prop. A rule has a name, optional given
variables, zero or more premise or require clauses, and one conclude clause.
The built-in turnstile form G |- e : A expands to HasType(G,e,A). Other
judgments use call notation. The notation declaration only accepts that turnstile
template. Premises and conclusions are checked against declared judgment types.
A requirement is typed equality. During search it unifies the two sides after
ground reduction. The reserved lookup operation searches extend(previous,key,type)
down to Empty, returning Some(type) or None. See STLC.typ for its declarations.

```sh
./typus infer examples/STLC.typ 'Var("x")' --context 'extend(Empty,"x",TBool)'
./typus derive examples/Eval.typ 'Eval(Sum(Lit(2),Lit(3)),5)'
./typus infer examples/STLC.typ 'Plus(Integer(1),Integer(2))' --core
```

The first query produces TBool. The last reports the meta-level type Expr.
Search uses depth-first first-order unification with an occurs check, fresh variables
per rule and ordered premises. The default depth is 64 and the search limit is
50000 goals. Failure within the bound does not establish unprovability.
The result is the first ground answer. Derivation JSON is an explanation of rule
execution, not a separately certified kernel proof. Rules are trusted constructors
and equality guards are checked by the interpreter. Use ground, mode-correct rules.
There is no higher-order or dependent unification.

## Pure Type Systems

Use `./typus infer examples/Cube.typ 'forall A : Star. A -> A' --theory SystemF`.
Try LambdaArrow for a rejected product. The selected sort axioms and product
triples govern a closed pure lambda term in an isolated environment. Beta is
required. Delta has no additional effect in this mode since there are no global
definitions. These specifications do not replace the declaration checker or
establish consistency, normalization or decidability of the specified system.

## Exports and native generators

```sh
./typus emit examples/Peano.typ > peano.json
./typus emit examples/STLC.typ --format asdl > syntax.asdl
./typus document examples/Peano.typ --format latex > peano.tex
./typus document examples/Logic.typ --format markdown
./typus generate examples/STLC.typ --backend c++ > stlc.hpp
./typus generate examples/STLC.typ --backend ocaml > stlc.ml
```

JSON exposes declarations as expression trees, contexts, theories, rules,
equations and selected metadata. ASDL exports monomorphic constructor shapes
with atomic fields. Supply external types such as bool to the target toolchain.
LaTeX output is a verbatim listing. Generated checkers are source libraries for
first-order, deterministic, syntax-directed ternary HasType rules on well-formed
constructor trees. Supply the context and expression to infer. See tests/native.cpp
and tests/native.ml for calling conventions. Input construction and literal validation
are the caller's responsibility. The generator specializes constructor matching and
lookup. General arithmetic conditions, arbitrary computation, ambiguity with
backtracking over earlier premises and other relations require the interpreter.
The native depth bound is 128. Test each generated checker against your rules.

## Implementation map

The single executable starts with term operations and Parser. Kernel owns the
environment. Its infer, check, norm and compatible methods implement the core.
The decl, compute and recursor methods elaborate declarations. The parse_rule,
solve and query methods handle relational specifications. The final methods
implement exports and generation, followed by CLI dispatch. Tests run each query
in a fresh process. Missing optional compilers are reported as skipped tests.
