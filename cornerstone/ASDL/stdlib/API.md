# API and representation reference

All paths below are dotted names loaded with `asdl.lib.require`. A module returns a signed export mapping. Lua sequences are dense one-based arrays; sets are tables mapping elements to `true`. Unless otherwise stated, functions return a new value (graph/collection mutation methods are explicit exceptions). AST transformations return replacement roots; keep the returned root. For generic algorithms, callbacks must be pure or obey the documented contract. Names and variable IDs are strings unless stated otherwise.

## Required host interface

| Host primitive | Contract |
|---|---|
| `asdl.lib.new(name)` | Create an unsigned export mapping. |
| `asdl.lib.derive(path)` | Load a signed parent and copy its export mapping into an unsigned library. |
| `asdl.lib.require(name_or_path)` | Resolve and load a library; returns signed exports. |
| `asdl.signlib(lib)` | Validate and finalize exports. |
| `asdl.isnode(value)` | True only for actual live AST handles; accepts any Lua value. |
| `asdl.type(node)`, `asdl.tag(node)` | Declared type name and constructor name (nil for products). |
| `asdl.fields(node)` | Ordered descriptors `{name, cardinality, value}`; cardinalities `1`, `?`, `*`, `+`. |
| `asdl.destruct(node)` | Positional field values, preserving absent optional nils. |
| `asdl.children(node)` | Immediate AST children only, ordered by fields and sequence indices. |
| `asdl.make(type,tag,fields,origin?)` | Construct and validate a node, taking optional origin span; must not copy stale semantic annotations. |
| `asdl.map_children(node,fn)` | Transform immediate AST children, preserving their declared types and structural order; return original when unchanged. |
| `asdl.clone(node)` | Deep structural clone. |
| `asdl.annotate(node,key,value)` | Write session-local annotations; `annotation`, `annotations` are corresponding getters. `annotations` optional for serialization. |
| `asdl.location(node)` | Source span or nil. |
| `asdl.diagnostic.emit(record)` | Emit `{severity,code,message,location}` with optional string `name` and `group`. |
| `asdl.diagnostic.count(severity)` | Count diagnostics in the current session. |
| `asdl.logistics(node,...)` | Call the node type's registered hook; no implicit traversal. Used by examples. |
| `asdl.option(name)` | Optional host settings. Used by examples. |

The test host exposes `lib.searchpath`, `lib.resolve`, `lib.loaded`, `lib.exports`, `lib.describe`, `lib.issigned`, and testing-specific `define`, `hook`. It is not a production implementation of the proposed native `asdl` library. Metadata beyond the required API (schema reflection, native arena management, library version/dependency declarations) belongs in that future host, not in this Lua stdlib.

## Core

### `std.diagnostics`
`FaultPattern(code,format,metadata?)` creates a template. Its optional metadata
table accepts `name` (a stable message identifier) and `group` (a label shared by
related messages). Both are nonempty, case-sensitive strings, matched exactly
within the current session. They are independent of the display `code` and
are preserved on emitted records. `Error`, `Warn`, `Inform` and
`Fatal(pattern_or_string,node?,...)` emit diagnostics; `Fatal` then throws.
`Checkpoint()` records the error count; `FailedSince(mark)` detects errors
since that checkpoint. These compose with derived libraries.

`Disable(selector?)` and `Enable(selector?)` accept a severity (`"error"`,
`"warning"`, or `"info"`), `{group = "..."}`, or `{name = "..."}`. A name
setting overrides a group setting, which overrides the severity setting.
Omitting the selector sets all severities and clears all group and name
overrides. `IsEnabled(severity, pattern?)` checks the effective setting for
a pattern; omitting the pattern checks only the severity.

```lua
local D = asdl.lib.require("std.diagnostics")
local unused = D.FaultPattern("W01", "Unused binding %s",
    {name = "bindings.unused", group = "bindings"})
D.Disable({group = "bindings"})
D.Enable({name = "bindings.unused"}) -- keep just this message enabled in the group
D.Warn(unused, nil, "x")
```

All messages start enabled in each session. Suppressed messages return nil
without formatting or adding a host diagnostic record. Suppressed errors still
count toward `Checkpoint()` and `FailedSince()`, and `Fatal` still throws.
These controls only affect `std.diagnostics` and its inherited exports, not
direct calls to `asdl.diagnostic.emit`.

### `std.tree`
`Tree.walk(root,enter?,leave?)` walks in schema order; enter returning false prunes the subtree and skips leave. `Tree.collect(root,predicate,descend?)` finds matching nodes; `Tree.any(root,predicate)` short-circuits; `Tree.fold(root,initial,combine)` folds postorder. Input must be an acyclic AST. Shared subtrees are visited once per path.

### `std.scope`
`Scope.new(parent,kind,owner,ctx)` creates a lexical scope. Shared `ctx.next_binding` supplies IDs. `declare(scope,name,kind)` returns a binding or nil and the duplicate; `lookup` does not record captures; `resolve` records captures on intervening scopes; `predeclare` reuses visible binding or declares a local; `finish(scope)` writes sorted `locals` and `captures` annotations on owner. Language policy decides which scopes have lexical parents and when to predeclare. Captured mutable cells are allocated by downstream lowering, not by this analysis.

### `std.control`
`Control.enter(parent,kind,owner,ctx)` assigns a control ID; `Control.target(frame,operation,policy?)` returns the nearest allowed frame, respecting barriers. Default policy is MiniRuby-compatible (Return/Break/Next/Retry/Yield/Super). Custom policy is `{targets={Operation={kind=true}}, barrier=function(frame,operation)...end}`; `barrier` returns true to stop lookup after testing current frame. Control IDs are lexical, not activation IDs.

### `std.serialize`
`JSON(value,options?)`, `DecodeJSON(string,options?)`, `FromJSON(string,options?)`, `SExpr(value)`, `Binary(value,options?)`, `FromBinary(bytes,options?)`. JSON node objects have reserved `$type`, optional `$tag`, and schema fields; sequence fields are arrays, absent optionals null. `options.annotations=true` includes/restores `$annotations` when host supports it. Decoding validates JSON syntax, UTF-8, surrogate pairs, duplicate keys and depth (default 256). `Null` is a sentinel; `Array(xs?)` disambiguates empty arrays from objects. Generic JSON numbers must be finite; floats are formatted to round-trip Lua binary64, including negative zero. `FromJSON` reconstructs AST objects through `asdl.make`, omits null node fields, rejects null elements in AST sequence fields, and preserves null and array markers in ordinary JSON values. Binary is `ASDL\x01` + big-endian unsigned 64-bit length + UTF-8 JSON. SExpr is a human-readable encoding, not a Scheme reader or Zephyr pickle. Metadata is optional; source locations are not serialized automatically. Cyclic values are rejected. Raw binary ASDL primitives need a language adapter to encode as UTF-8 or another representation.

### `std.rewrite`
`Rewrite.bottom_up(root,rule,source_map?)`, `top_down(root,rule,source_map?)`, `pipeline(root,...)`, `rule(type,tag,fn)`, `fixed_point(root,pass,equal,limit?)`. A rule returns nil (unchanged) or same-type node. The optional map records transformations of handles, including nodes rebuilt by `asdl.map_children`. With provenance enabled, a new replacement must not be reused for multiple inputs. Top-down rules must not introduce infinitely expanding subtrees; fixed point limits passes.

`Curry(root)` handles MiniML's LambdaMany and ApplicationMany. `ConstFold(root,adapter?)` handles the Mini literal operator AST conservatively; default does not fold division/modulo where source semantics were unspecified. For IR, delegates to `std.transform.constfold` (adapter argument becomes primitive map). `LIB['foldable!'](node)` requests folding. `Inline(root,target,adapter?)` supports a safe Mini nullary, no-locals, single-literal-return function or user-provided AST adapter; the IR overload beta-inlines direct lambda applications. `BetaReduce`, `EtaReduce`, `DeadEliminate` are IR operations. Generic AST optimizers must receive language adapters; MiniRuby Send is not treated as primitive arithmetic.

### `std.ir`
Constructors `Const(value)`, `Var(name)`, `Lambda(param,body)`, `App(fn,arg)`, `Let(name,value,body)`, `If(cond,yes,no)`, `Prim(op,args)`, `Tuple(args)`. Each is a plain table with corresponding lowercase `tag` and named fields. Values are numbers, booleans or strings; tuples and closures are produced by evaluation, not mutable constant tables. Evaluation is lexical, left-to-right call by value, let is nonrecursive, if requires a boolean. Functions are unary and pure; primitive operations may fail and must not be evaluated early unless safe. `Map(e,fn)` maps immediate expression children; `Free(e)` and `Names(e)` give sets; `Freshener(e,prefix?,extra?)` produces unique strings; `Substitute(e,name,value)` is capture-avoiding; `Alpha(e)` makes binders globally unique; `Atomic(e)` recognizes constants, variables, lambdas. The IR is finite/acyclic. It is not a replacement for a source language's AST.

### `std.cfg`
`New(entry,blocks,order)` validates and returns a CFG; `Validate(cfg)` checks basic structure and branch targets; `Graph(cfg)` constructs the directed graph; `Copy(x)` copies acyclic plain tables; `Instructions(block)` returns instructions followed by terminator.

```lua
local cfg = {
  entry = 'entry', order = {'entry', 'exit'},
  blocks = {
    entry = {
      instrs = {{op='const', defs={'x'}, uses={}, value=42}},
      term = {op='jump', defs={}, uses={}, targets={'exit'}}
    },
    exit = {instrs={}, term={op='return', defs={}, uses={'x'}, targets={}}}
  }
}
```

Definitions and uses are complete lists of variable IDs, not inferred from opcodes; branch destinations occur only in `term.targets`. Model parameters as entry definitions. Instructions are plain data and must not hide variable operands elsewhere. CFG analyses treat all syntactic edges as possible. IDs should be strings or positive integers. An SSA CFG has `ssa=true`, `block.phis={{var,dest,args={ [pred]=version }}}` and `undef={ original=version }` for undefined incoming values.

### `std.passes`

`New(specs)` validates a list of named artifact-producing passes. A spec has `name`, optional `requires` list, `run(input,dependencies,context)`, and optional `cache`, `key(input,context)`, `effects`. `Plan(manager,targets?)` returns a deterministic dependency-first order, including transitive dependencies; omitted targets mean all passes in declaration order where dependencies permit. Missing names and cycles are errors. Passes run serially; dependencies are the only scheduling constraints.

`Run(manager,input,{targets?,revision?,context?})` returns a name-to-result map and `{order,ran,hits,passes={ [name]={cached=bool} }}`. Result/dependency maps omit nil values, but nil results are memoizable. The dependency map contains only direct dependencies, and inputs and cached artifacts must not be mutated. `Clear(manager)` invalidates all cached entries. Caches hold the latest entry per pass; a newer entry produced by any prerequisite invalidates dependents, including when values compare equal. Failed runs do not commit staged cache changes; side effects are not rolled back.

By default a pass is not cached. `cache=true` requires explicit effects with no writes or unknown effects. A cached pass uses its `key` callback or the run's `revision`, compared by Lua raw equality. The caller must change the key whenever any relevant input, context, or externally read resource changes; for incrementality across a change, use a per-pass key over the relevant immutable input. Effects use `{reads=set,writes=set,unknown=bool}`; omitted effects are unknown. `Conflict(a,b)` reports write/read and write/write conflicts, treating unknown as conflicting with nonempty summaries. It does not create dependency edges or schedule parallel execution.

```lua
local P = asdl.lib.require("std.passes")
local SSA = asdl.lib.require("std.transform.ssa")
local L = asdl.lib.require("std.analysis.liveness")
local manager = P.New {
    {name="ssa", cache=true, effects={}, run=SSA.ToSSA},
    {name="liveness", requires={"ssa"}, cache=true, effects={},
     run=function(_, deps)
         local live_in, live_out = L.Liveness(deps.ssa)
         return {input=live_in, output=live_out}
     end},
}
local results, stats = P.Run(manager, cfg, {revision=1})
```

### `std.sourcemap`

`New()`, `Record(map,generated,input)`, `Origin(map,generated)` (direct origin or nil), `Trace(map,generated)` (oldest origin and path, including `generated`), `Compose(previous,next_map)` (new combined map). Provenance is keyed by Lua identity for handles or by caller-chosen stable IDs. Each output has at most one direct origin; self-maps are ignored and conflicting origins rejected. Trace and composition detect cycles. Maps retain their keys and values, so keep them only as long as their provenance is needed. This tracks provenance, not line/column translations; use `asdl.location(origin)` for a native node.

## Collections

| Module | Export and methods |
|---|---|
| `std.collections.vector` | `Vector`: new, push, pop, insert, remove, map, filter, fold, slice, concat, index |
| `std.collections.set` | `Set`: new, copy, add, remove, has, union, intersection, difference, subset, equal, size, values(optional comparator) |
| `std.collections.multimap` | `MultiMap`: new, add, get(copy), remove(first match), clear(key) |
| `std.collections.orderedmap` | `OrderedMap`: new, set, get, remove, items(iterator in insertion order) |
| `std.collections.worklist` | `Worklist`: new, push(deduplicate pending), pop(FIFO), empty |
| `std.collections.bitset` | `BitSet`: new, add, remove, has, union, intersection, difference, values(sorted); sparse 32-bit words, nonnegative integer indices |
| `std.collections.priorityqueue` | `PriorityQueue`: new(less?), push, pop, peek; binary min-heap |

Mutation methods operate in place. Keys/items must be non-nil; sequences may contain false. `Set.values` iteration order is unspecified without comparator. Iterators should not be used concurrently with map mutation.

## Graphs

`std.graph.directed.Graph.new(nodes?,edges?)` gives `{nodes,out,incoming}` with stable insertion order, where each edge is `{from,to}`. `add(g,v)`, `edge(g,a,b)` mutate, deduplicating edges; `successors`, `predecessors` expose read-only-by-convention adjacency arrays; `reverse(g)` constructs a new graph. Use non-nil, truthy hashable IDs; do not mutate adjacency arrays directly.

| Module | Exports |
|---|---|
| `std.graph.reachability` | `Reachable(g,starts)` → set, BFS order; `Reachability(g)` all pairs; `Path(g,a,b)` shortest unweighted path or nil |
| `std.graph.topology` | `Topological(g)`/`Topology` → order or nil, blocked vertices if cycle |
| `std.graph.scc` | `Tarjan(g)`, `Kosaraju(g)` → arrays of SCC arrays; `Condensation(g,groups?)` → DAG, vertex→component map, groups |
| `std.graph.dominators` | `Dominators(g,entry)` → vertex→set, reachable only; `ImmediateDominators(g,entry,d?)`; `Frontier(g,entry,d?,idom?)` |
| `std.graph.loops` | `NaturalLoops(g,entry)` → `{header,latch,body=set}` for each dominance back edge (irreducible regions are not natural loops) |
| `std.graph.shortestpath` | `Dijkstra(g,start,weight(from,to))` → distance and predecessor maps, finite nonnegative weights only |

## Types

`std.types.hm`: `Fresh`, `Named(name,args?)`, `Arrow`, `Tuple`, `Prune`, `Unify(a,b,node?)`, `Free(t,out?)`, `Mono`, `Generalize(env,t)`, `Instantiate(scheme)`, `CtorScheme(quantified,argtypes,result)`, `InstantiateCtor`, `Pretty`. Type variables are identity-bearing tables with mutable union links. Occurs checking rejects infinite types. Unification mutates on success and may leave partial substitutions on failure: abort that inference session, or use a separate solver state for speculation. Quantified scheme vars must not be directly unified; instantiate first. Generalization implements pure HM let-polymorphism, not a value restriction, higher-rank types or polymorphic recursion.

`std.types.unification`: `Var(name)`, `Term(symbol,args?)`, `Apply(term,substitution)`, `Unify(a,b,initial?)` → substitution or nil,error. Initial substitution must be acyclic. `std.match.unification` reexports the same implementation.

`std.types.constraints`: `New()`, `Equal(constraints,a,b,node?)`, `Solve(constraints)` using HM unification.

`std.types.subtyping.IsSubtype(a,b,parents)` checks nominal string types, Top/Bottom, contravariant arrow domains and covariant codomains/tuples. `parents` maps names to arrays of immediate supertype names. Not a complete structural subtyping calculus.

`std.types.lattice`: `Powerset(universe)`, `Finite(elements,leq)` → lattice objects `Top()`, `Bottom()`, `Join(a,b)`, `Meet(a,b)`, `Leq(a,b)`, `Equal(a,b)`. `Join(l,a,b)`, `Meet(l,a,b)`, `Top(l)`, `Bottom(l)` convenience exports. Finite input must be a partially ordered lattice; incompatible bounds raise an error.

## Semantics

- `std.semantics.environment.Env`: `new(parent?)`, `bind_value(env,name,scheme)`, `lookup_value(env,name,node?)`, `declare_type(env,name,arity,node?)`, `type_arity`, `declare_ctor(env,name,scheme,node?)`, `lookup_ctor`, `constructors(env,type_name)`, `free(env)`, `prelude(language?)`. Environment extensions are persistent; values can shadow, nominal type/constructor declarations reject duplicates. MiniML prelude has int/real/bool/string/unit and monomorphic integer operators.
- `std.semantics.bindings`: `Scope`, `Resolve(scope,name,node?)`, `MarkRead(binding)`, `MarkWrite(binding)`, `Unused(scope)`; reads/writes must be marked by caller.
- `std.semantics.inheritance`: `Linearize(classes,name)` C3, `Lookup(classes,methods,name,method)` → method, defining class. `classes[name]` = ordered parent names; `methods[name][method]` = entry. Rejects cycles and inconsistent parent orders.
- `std.semantics.closures`: `FreeVariables(ir)`, `Captures(lambda)` → sorted names.
- `std.semantics.effects`: `Effects(root,local_effects,children?)` unions set summaries. `Pure(effects)`, `Allowed(effects,allowed)`. Unknown local effect defaults to `unknown`. Default children use native AST reflection; callback must exclude latent bodies if modeling immediate effects.
- `std.semantics.patterns`: `CheckCoverage(env,type,arms)` adapts MiniML's pattern and arm constructors to the matrix solver, returns `{exhaustive,witness,redundant}` (redundant entries are arm nodes). Constructor parameters follow declared type-parameter order. Witnesses are symbolic patterns, not necessarily concrete values; guarded arms conservatively may fail. Open literal domains are incomplete unless covered by wildcards. `Coverage` is the generic matrix solver.
- `std.semantics.controlflow`: `Control`, `Reachable(cfg)`, `Unreachable(cfg)`, `Dominators(cfg)`, `Loops(cfg)`, `PostDominators(cfg)` relative to synthetic exit (non-exiting regions omitted; not a termination proof).

## Matching

`std.match.structural`: `Any()`, `Capture(name,pattern?)`, `Node(type,tag,fields?)`, `Match(pattern,value)` → capture table or nil, `Equal(a,b)`, `Replace(root,pattern,build(captures,node))`. A repeated capture must match structurally; absent nil captures do not have a key in returned table. Plain table patterns match exact keys; AST node patterns can constrain a subset of named fields. Ignore annotations in structural equality. Input trees/tables must be acyclic.

`std.match.decisiontree`: pattern IR `{tag='wild'}`, `{tag='lit',value=...}`, `{tag='ctor',name=...,args={...}}`, `{tag='or',lhs=...,rhs=...}`. Domains are arrays of `{pattern=constructor_or_literal_head, domains=child_domains}`; `{}` means open/infinite; a function returning a domain enables recursive ADTs. Input patterns must be well-typed and correct arity. `Useful(matrix,query,domains)` returns symbolic uncovered witness vector or nil; `Coverage(arms,domain)` returns report with redundant indices. Arms are `{pattern,guarded=bool}` for coverage. `Build(arms)` creates an ordered decision DAG; `Run(tree,subject,view)` evaluates it; `Compile(arms,view)` returns callable matcher and DAG. Runtime arms use optional `guard(subject)` and `action(subject)`; view returns constructor name and dense argument array or nil for non-constructors. View must be pure. Runtime returns matching arm index and action result(s) or nil. Binding extraction is performed by caller/action (coverage deliberately erases bindings).

## Analyses

| Module | API and results |
|---|---|
| `std.analysis.dataflow` | `Forward(g,spec)`, `Backward(g,spec)` → in,out maps. Spec: bottom(), join(a,b), equal(a,b), transfer(vertex,value), optional boundary map, edge(from,to,value), limit. `statistics=true` adds a third `{steps,changes}` return value. Must be monotone on a converging domain, values treated immutably. `FixedPoint(initial,step,equal,limit?)`. |
| `std.analysis.liveness` | `Liveness(cfg)` → live-in/out sets; `LiveIn`, `LiveOut`, `Interference` (conservative symmetric graph). SSA phi uses are edge-specific. |
| `std.analysis.reachingdefs` | `ReachingDefinitions(cfg)` → in,out,definition records, per-instruction IDs. Ordinary or phi-lowered CFG only. |
| `std.analysis.defuse` | `DefUse(cfg)` → `{uses,definitions,by_definition}`; uses carry reaching def IDs. Ordinary CFG only. |
| `std.analysis.escape` | `EscapeAnalysis(graph,roots)` → reachable set and order; `Escapes(graph,roots,v)`. Caller models containment, aliases and escape roots. |
| `std.analysis.callgraph` | `CallGraph(functions,calls)`; each function has name, callback returns conservative possible callee names. Unknown external targets can be vertices. |
| `std.analysis.abstractinterp` | `Interpret(g,lattice,transfer,boundary?,limit?)` → in/out; `ConstantLattice()` flat constant domain with Top/Bottom/Constant/Join/Meet/Equal. |
| `std.analysis.usecounts` | `UseCounts(cfg)` counts instruction, terminator and phi operands. |

## Transformations

Except SSA, these use `std.ir`. They return fresh expression structures as needed. No mutation of arbitrary native ASTs, effect inference, or concrete object model is assumed.

- `std.transform.anf.ANormalize(expr)` alpha-renames and introduces lets for non-atomic operands, preserving left-to-right order and conditional laziness.
- `std.transform.cps.CPSConvert(expr)` converts to `lambda k. ...`; transformed functions take ordinary arg then continuation. Invoke result with a final continuation. A CPS caller must adapt external functions to the calling convention.
- `std.transform.closureconv.ClosureConvert(expr)` returns `{body,functions}`. A lifted function is `{name,param,captures,body}`. `closure` nodes contain code name and capture expressions (captured values available by name inside code); `invoke` calls closure with argument. Pure immutable bindings only. For mutable bindings, a language adapter must first box them.
- `std.transform.lambdalift.LambdaLift(expr)` returns same program representation, adding `formals` (captures then parameter) to each lifted function and replacing direct known closure calls with `lifted_call {code,captures,arg}`. Escaping function values retain closure records. This is lifting for nonrecursive unary IR, not an arbitrary mutually recursive functional language.
- `std.transform.constfold.ConstFold(expr,primitives?)` evaluates constant primitive applications safely under caller-provided pure semantics; default `Primitives()` includes arithmetic, comparisons, not. Defaults follow Lua number/arithmetic semantics (division/mod by zero explicitly fail). Keeps operations that throw or cannot be folded. Boolean constant branches are simplified.
- `std.transform.inline.Inline(expr,limit?)`/`BetaReduce(expr)` use capture-free let-based inlining of direct lambda applications (argument evaluated once). `EtaReduce` only reduces a statically known lambda function value where binder is not free.
- `std.transform.deadcode.DeadEliminate(expr)` eliminates unused constant/lambda bindings and constant boolean branches, not possibly failing primitive operations or calls.
- `std.transform.ssa.InsertPhi(cfg)` uses iterated dominance frontiers. `ToSSA(cfg)` inserts phis and renames by dominator-tree traversal, explicitly recording undefined incoming versions. Input CFG must have predecessor-free entry, all blocks reachable, no existing phis. No liveness-pruning of phis. `ValidateSSA(cfg)` checks unique definitions, complete phi operands and dominance, including predecessor-edge phi uses; returns true or raises an error. `FromSSA(cfg)` splits incoming edges and uses temporary copies to implement simultaneous phi assignments; leaves `undef` map for backend handling. Does not coalesce copies or allocate registers.

## Formatting/testing

- `std.format.pretty`: `Text(s)`, `Line()`, `Concat(...)`, `Nest(n,doc)`, `Group(doc)`, `Join(sep,docs)`, `Render(doc,width?)`. Group fits by byte length; line is space in flattened group and newline otherwise. Text may not contain newline.
- `std.format.dot`: `DependencyGraph(graph,label?)`, `ASTGraph(root)`, `ControlGraph(cfg)` → DOT text.
- `std.format.mermaid.DependencyGraph(graph,label?)` → Mermaid source; no renderer required.
- `std.format.html`: `Escape`, `Pre`, `AST(root)` (escaped S-expression in pre element).
- `std.testing.assertions`: `Equal(a,b,msg?)`, `Structural(a,b)`, `Throws(fn,fragment?)`.
- `std.testing.fixtures`: `Node(type,tag,fields?)`, `Run(cases)` with `{name,run}` records → counts and failure records.
- `std.testing.property`: `RNG(seed)` returns deterministic inclusive integer generator; `Generate(gen,seed,size?)`, `Integer(lo,hi)`, `Array(gen)`, `Shrink(value,shrink,fails,limit?)`, `ForAll(gen,property,opts?)` returns true or false and counterexample report. Predicate must return truthy on success. Options: runs, seed, size, shrink. Shrinker returns array of candidates; greedily accepts failing reductions within budget.
- `std.testing.snapshot.Snapshot(key,value,read,write?,update?)` compares values using Lua equality (use serialized strings for trees), optionally updates via callback; no implicit filesystem writes.

## Frontend

From the ASDL directory, run the bundled example with a built native host.

```sh
asdl-run --stdlib stdlib examples/Frontend.asdl examples/frontend.lua 'let inc x = x + 1 in inc(41)'
```

The logistics rule replaces a Source node with a Compiled node containing JSON.
The compiler is opt-in. Existing schemas retain their own logistics.
The output is a first-order program in std.cfg format, ready for CFG analyses
and SSA construction. Instruction selection and machine code emission are separate.

```lua
local F = asdl.lib.require("std.frontend")
local I = asdl.lib.require("std.ir")
local H = asdl.lib.require("std.types.hm")
local program, stages = F.Compile("@inc(41)", {
    expected=H.Named("int"),
    macros={inc={param="x",body=I.Prim("+",{I.Var("x"),I.Const(1)})}}
})
local instructions = program.entry.blocks[program.entry.entry].instrs
```

### Language and representation boundaries

The default grammar accepts decimal integers, booleans, identifiers, parentheses,
left-associative binary operators (comparison, addition/subtraction, multiplication/division
in increasing precedence), conditional expressions, nonrecursive let bindings,
fn expressions with one or more space-separated parameters and calls with one or
more comma-separated arguments. Function bindings use the same parameter syntax
as fn. Calls and parameters curry from left to right. Primitive semantics belong
to the consumer of the emitted codes, including integer width and division behavior.

Pass `surface=true` to start with a Lua expression tree. For a native schema,
use asdl.tag and asdl.destruct in its logistics rule to construct that tree.
A stage override in `options.stages[name]` receives the previous result and
options. Preserve the next stage's input contract. Compile returns the program,
a table of intermediate results indexed by stage name, and scheduling statistics.
It emits an error at the optional native `node` and raises on failure.

| Stage | Library and behavior |
|---|---|
| preprocess | std.frontend_syntax.Preprocess(source, defines) handles nested #if NAME, #else and #end. Disabled lines become blank. |
| lex, layout, parse | Lex retains preprocessed source and byte positions. Layout inserts an implicit in before each subsequent column-one expression outside parentheses. Indent continuations. Parse retains tokens, groups and expression token ranges. |
| abstract, disambiguate | Abstract removes groups and token ranges. Disambiguate(tree, select) resolves adapter-supplied choice nodes by calling select(args) for a one-based alternative index. |
| desugar, expand | Desugar handles call(fn,args), fn(params,body) and let(name,params,value,body) records plus std.ir. An intrinsics map reserves direct call names for primitive codes. Expand(tree, macros) substitutes unary closed core templates at @name(expr) with capture avoidance. A repeated parameter duplicates evaluation. |
| resolve, infer | std.ir.Alpha establishes unique local names in closed terms. std.frontend_types.Infer(root, options) records types, binding links, schemes, solved equality constraints and chosen operators. Standalone Infer accepts an Env as env. |
| specialize, typed | Specialize duplicates polymorphic let-bound lambdas at their uses and freshens binders. Infer checks the resulting tree again. This may grow the tree. Other bindings remain monomorphic. |
| elaborate | Elaborate(info, layouts) attaches typeName and concrete primitive codes. Reify produces a tuple of name and optional size and alignment from layouts[name]={size=4,align=4}. The typeOf primitive evaluates its argument once and requires a resolved type. |
| analysis, canonical | std.frontend_analysis.Analyze returns captures, effects, loans and moved names. Canonicalize moves a literal after a variable for int.add and int.mul only. |
| anf, closures | std.transform.anf and std.transform.closureconv preserve evaluation order and lift closures. |
| firstOrder, lower | std.frontend_lower.Defunctionalize maps lifted functions to numbered cases. Lower creates entry and cases CFGs. Verify checks block structure, terminators, instruction shapes and capture arity. |

CheckKind(type, kinds) checks first-order constructor arities. Extend the default
types with `kinds={Handle=0}`. ResolveOverload(op, args, options) accepts exactly
one compatible signature at the point of inference. It rejects ambiguous calls
without backtracking. The following configuration declares an intrinsic and its
ownership policy. The operation reads the original value and consumes ownership.
A later use of the same binding fails.

```lua
local options = {
    intrinsics={consume="consume"},
    overloads={consume={{args={"int"},result="unit",code="sink"}}},
    operations={sink={modes={"move"},effects={io=true}}},
    allowed={io=true}
}
```

Modes apply to elaborated codes. A move or write requires a variable with
no active loan. A unary operation marked borrow=true must initialize a let
from an owner variable. Only read arguments can use the resulting reference.
Loans end at lexical scope exit. Branches join moves by union. Captured loans
and moves from reusable captures fail. These rules cover direct variable
operations. They do not track aliases through aggregate storage or arbitrary
function boundaries. The effect set includes latent lambda bodies and marks
indirect calls and unspecified custom operations unknown. Supply an allowed
set to enforce the policy. For languages with patterns, call
std.semantics.patterns.CheckCoverage in the adapter before lowering matches.

In the resulting CFG, pack stores a variant and ordered capture values.
Dispatch evaluates a packed value and argument, selects cases[variant] and
binds captures followed by the argument to that CFG's params. Return yields
one value. Branch targets are ordered true then false. Copies from both arms
define a shared result at the join. Registers are local to each CFG.

### Pass manager extensions

Use std.frontend.New(options) with std.passes.Run to retain a manager across
compilations. Set cache=true only for pure stages and change revision whenever
source or configuration changes. Invalidate(manager, name) clears that pass and
all transitive dependents. Treat all exposed intermediates as immutable.

A pass with a positive integer limit receives a fourth argument holding its
previous output (initially nil). Return value, changed to request another
iteration while changed is true. Reaching the limit while changing raises.
Stats include iterations (zero on cache hits). A pass verify(value, context)
and a run-wide verify(name, value, context) must return truthy on success,
including cache hits. Pass diagnostics=asdl.lib.require("std.diagnostics")
to Run to abort on new errors before publishing staged cache entries.

## Program graphs

Generate all six graphs from a lowered frontend program or a single std.cfg.
The optional frontend stages preserve the original first return value.

```lua
local F = asdl.lib.require("std.frontend")
local A = asdl.lib.require("std.analysis.program")
local program, stages = F.Compile("let inc x = x + 1 in inc(41)", {graphAnalysis=true})
local bundle, report = stages.graphs, stages.graphAnalysis
local entry = bundle.functions.entry
local returns = {}
for _,id in ipairs(entry.pdg.nodes) do
    if entry.pdg.sites[id].instruction.op == "return" then
        returns[#returns+1] = id
    end
end
local relevant = A.Slice(entry.pdg,returns)
local warnings = report.functions.entry.uninitialized
```

For DOT output run `asdl-run --stdlib stdlib examples/Frontend.asdl examples/graphs.lua`.
A star marks the backward return slice. Supply source and function name as
optional driver arguments. The DOT renderer collapses parallel edges.

### std.graphs

Generate(program, options) returns functions indexed by entry, case1, case2,
etc., plus order, inputs, callgraph and pointsTo. Additional named functions
use program.functions={{name="helper",cfg=cfg}}. Each CFG has optional params
in argument order. Lower SSA phis before use. Graphs support std.graph.directed
operations. The edges array preserves individual from, to, kind and label fields.

| Constructor | Vertices and edge meaning |
|---|---|
| CFG(c) | Blocks in c.order. Each flow edge carries the one-based successor position. |
| DFG(c) | Parameter and instruction sites, including terminators. Every reaching definition connects to its operand use. Labels carry var and operand. |
| VDSG(c, dfg?) | Variable names. Each input variable points to each result of the same instruction. Labels identify the site. definitions[name] and uses[name] contain site and operand records, including isolated variables. |
| PDG(c, dfg?) | DFG plus control edges from a predicate to instructions that postdominate a particular successor but do not strictly postdominate the predicate. Labels identify the successor arm. Postdominance is relative to reachable exits. Generate also adds possible local memory dependencies. |
| CallGraph(program, options) | Caller to direct callee or resolved closure case. Labels are caller site IDs. targets[caller][site] is a set. unresolved lists dispatch sites without a known case. |
| PointsTo(program, options) | Register, return, field and heap locations point to abstract objects. Use registers[functionName][variable] to get a location and sets[location] to get its targets. |

Site numbers are local to a function. Use dfg.ids[block][index] and
dfg.sites[id] to translate. Parameters have nil block. Instructions use
one-based indexes followed by the terminator. VDSG and PDG share the site table.
The DFG missing list identifies operands with no reaching definition at all.

The points-to solver accumulates inclusions until stable across functions.
It distinguishes allocation sites and closure fields, merging execution paths,
loop iterations and call contexts. alloc creates an object, copy and select
propagate targets, store uses pointer then value, and load uses a pointer.
pack and tuple create field locations. dispatch uses a closure then an argument.
call names a callee in its callee field and uses positional arguments.
A single result flows from return to the first call definition. Seeds such as
`{seeds={entry={p={"heapA"},q={"heapA","heapB"}}}` share external object labels.
Pass these options as graphs in frontend configuration. The model includes all
blocks. External calls and arbitrary primitives have no inferred memory summaries.
Unknown dispatch and incomplete seeds can omit targets. Memory edges link local
stores to potentially aliasing loads regardless of order. Cross-function memory
dependencies are outside the local PDG.

### std.analysis.program

Run(program, options) returns report and bundle. Analyze(bundle, options) reuses
a bundle. Function(c, part) returns dominators, postdominators, natural loops,
liveIn, liveOut, interference, dataCycles, variableCycles, reachable, unreachable,
nonexiting, uninitialized and unusedResults. A forward may-analysis tracks missing
definitions across joins. An unused result can still have side effects.

The program report includes reachable functions from entries (default entry),
uncalled functions, external names, recursive SCCs, unresolved dispatch sites
and escaping objects. Escaping(pt, roots) follows captured fields and stored
pointers from return locations or supplied location IDs plus external objects.
Alias(pt, f, x, h, y) compares x in f with y in h and returns may, unknown or
disjoint-model plus the intersection. Model disjointness alone cannot justify
an optimization when inputs or effects are incomplete.

Slice(graph, seeds, direction, kinds) returns a set and traversal order, including
the seed vertices. Direction defaults to backward. Supply forward for impact
analysis and a set such as {control=true,data=true} to filter edges.
Chop(graph, sources, sinks) intersects forward and backward slices.
Dependencies(part, name) follows variable dependencies backward.
For batched queries pass graphAnalysis={queries={{name="entry",graph="pdg",
seeds={1},direction="forward"}}} and read report.slices[1].

## Typed ASTs (optional plugin)

`std.typed_ast.Model{types={name=arity,...}, rules={structural_type={tag=fn,...}}}`
declares a language-specific bottom-up semantic type model. Product rule keys
are `@product`; rule callbacks receive the frozen ASDL node and a context with
`type(name,...)`, `type_of(child)`, `same(a,b)`, `require_same(a,b,message?)`.
The model interns semantic constructor applications and rejects missing rules,
wrong arities, cross-model types and exhausted limits. `M:check(root)` returns
a checked immutable tree snapshot with `root()`, `root_type()`, `type_of(node)`,
and `entries()`. `Spelling(type)` and `Describe(type)` expose types without
mutating interned state. The checker freezes structure, not arbitrary
annotations; facts live in a separate snapshot.

`Transform(checked,fn)` runs a trusted pass, checks every resulting node and
requires preservation of structural and semantic root types.
`Rewrite(checked,rule,order?)` delegates to `std.rewrite` and gives the checked
replacement and `std.sourcemap`. These are extensions over native ASDL
schema types, not an implicit programming-language type system or behavioral
equivalence checker. See [TypedAST](../examples/TypedAST/README.md).
