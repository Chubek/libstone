# OpenCode instructions for JyML

Work in headstone/JyML. Deliver a complete JyML 1.0 compiler by the end of
stage 8. The checked-in bootstrap precedes stage 1. Start at the first unmet
gate and continue through all eight in order. A plan or generated skeleton
does not satisfy a gate. When resuming, verify the last recorded gate first.

## Engineering contract

- Run make clean && make check here before changes. Inspect README.md,
  src/Parser.am8, src/host.cpp, scripts/jymlc.py and tests/check.sh. From
  the repository root read cornerstone/Amalgam8/README.md and
  cornerstone/Amalgam8/SDK/docs/functional.md. Run SDK regressions from
  cornerstone/Amalgam8/SDK with python3 -m unittest discover -s tests.
- Author compiler logic in structured .am8 modules. Use imports, syntax and
  staging for generated declarations and visitors. Keep the C++ host small
  and migrate its bootstrap scanner into Amalgam8. Keep Python and POSIX sh
  for generating catalogs, SDK transport, building and testing. No hidden
  compiler in raw snippets, regex source substitution or external ML compiler.
- Preserve the boundary. All JyML syntax, types, host bindings and runtime
  belong here. Extend Amalgam8 only for independently reusable features with
  SDK tests and backward compatibility. Never encode language-specific
  constructs into JavaScript.t. functional-v1 accepts monomorphic unary
  functions, named sums and opaque imports. Lower richer constructs explicitly.
  Keep C-oriented --emit-amir output separate from functional-v1 input.
- Keep make check cumulative. Add make check-N for each stage N, wired into
  check. Maintain STATUS.md from stage 1 with changed files, commands,
  actual results and remaining failures. Add positive, negative and execution
  fixtures in each stage. Never mark skipped tests or unsupported forms as
  passing. Preserve unrelated work. Do not publish without authorization.
- Preserve build/jymlc, --check, --emit-amir, -o and stdout. Emit diagnostics
  on stderr, exit nonzero on errors, and publish outputs atomically. Keep
  generated artifacts under build/. Test from another working directory too.

## Stage 1 — Language contract and frontend

Freeze docs/grammar.ebnf, semantics, precedence, module layout and diagnostics.
Define located tokens and ASTs for all stages, including embedded languages.
Implement UTF-8 input, nested ML comments, strings and escapes, numbers,
identifiers, application, operators, let/in, lambdas, declarations and
patterns. Implement lexer modes for html, dom, css and xpath braces with
nested interpolation and source offsets. Preserve embedded whitespace.
Add --emit-tokens and --emit-ast. Reject unfinished features explicitly.

Gate 1. Snapshot deterministic tokens and ASTs, verify precedence and
associativity, nested comments, escaped braces, mixed UTF-8 and malformed
inputs with path, line and column. The bootstrap sample must still execute.

## Stage 2 — Typed functional core

Implement lexical resolution, shadowing, closures, recursion, currying,
conditionals and let-polymorphism. Implement Hindley–Milner inference with
occurs check, instantiation, generalization, annotations and value restriction.
Support unit, bool, int, float, char, string and bytes. Use BigInt for int,
Number for float and explicit conversions. Specify left-to-right strict
evaluation and short-circuit Boolean operators. Add --infer and --emit-typed-ir.
Lower specializations to checked functional-v1. Handle escaping polymorphic
exports with an explicit representation or a documented source-level rule.

Gate 2. Execute captured closures, polymorphic identity at two types,
factorial, partial application, negative division and skipped traps. Reject
infinite types, unknown names, annotation mismatches and invalid applications.

## Stage 3 — Data, effects and modules

Implement records, tuples, lists, arrays, options, results, references,
assignment, sequences, user-defined recursive parameterized variants and
nested match patterns with guards. Compile pattern matrices with useful
missing-case and redundancy diagnostics. Evaluate scrutinees once. Add
modules, signatures, imports, open, qualified names and cycle diagnostics.
Implement typed externals and the core collection and string prelude.

Gate 3. Execute a multi-file tree traversal, list map/fold, record projection
and shared mutable state. Reject polymorphic reference unsoundness, cyclic
imports, duplicate constructors, invalid fields and incomplete matches.
Show side-effect counts for guarded matches and argument ordering.

## Stage 4 — ECMAScript backend and runtime

Complete normalization, closure lowering, specialization and ES module
linking for every stage 1–3 construct. Add --emit-anf and --emit-js-ast.
Implement source maps, deterministic names, single evaluation of effects,
self-tail-call elimination and optional -O2 constant folding and dead code
removal. Preserve exceptions and effects. Ship runtime helpers with generated
modules or emit a relocatable bundle. Keep browser output independent of Node.

Gate 4. Replay emitted AMIR through the SDK. Compare optimized and unoptimized
observable results including traps. Execute deep tail recursion, reserved
identifiers and multi-module imports in Node and a real browser. Map a known
runtime failure back to a source line. Reject incompatible foreign signatures.

## Stage 5 — Node literals and DOM construction

Parse html { ... } and dom { ... } into structured nodes with text, comments,
entities, void elements, attributes, multiple roots and nested ML expression
holes. Define immutable Node, Element<Tag>, Fragment and Template values.
Define DOM and Handle<Tag> for live instances. Lower static fragments into
the generated module and instantiate fresh trees for repeated descriptions.
Support child strings, numbers, nodes, lists and options, dynamic attributes,
Boolean attributes and spreads. Insert ordinary strings as text. Validate
attribute contexts and URLs. Keep executable markup and raw HTML out of
ordinary interpolation. Implement DOM.create, mount, replace and removal.

Gate 5. In a real browser check two instances of one description, list and
optional children, literal whitespace, escaped text, fragment ordering and
mounting. Reject invalid nesting, mismatched closing tags, unsafe attribute
contexts and invalid child types at their original locations.

## Stage 6 — Typed CSS selectors and XPath

Parse css { ... } and xpath { ... } with dedicated grammars, source spans and
typed ASTs. Document supported browser CSS and XPath 1.0 rules. Support
selector lists, combinators, attribute tests and pseudo-classes, XPath axes,
predicates, namespaces, functions and scalar expressions. Infer Selector<Tag>
conservatively and XPath<T> for node sets, attributes, strings, bools and
numbers. Lower DOM.select to option, selectAll to ordered lists and evaluate
to the declared result type. Respect context nodes and document boundaries.

Gate 6. Differential-test against querySelectorAll and document.evaluate in
a browser. Cover no matches, escaped names, mixed selector lists, scoped
queries, attributes and count/string/boolean queries. Reject malformed
literals and incompatible result annotations. Never silently widen a failed query.

## Stage 7 — Events, async and browser applications

Implement typed on:click, on:input, on:keydown and on:submit handlers plus
a generated event catalog. Support listener removal, cleanup on unmount,
preventDefault, promises, rejection handling and typed host interoperability.
Complete the Node, DOM, Selector, XPath, Event and Promise prelude and typed
input, button, form and canvas access. Add --html standalone output with
correct script escaping. Build a counter, a form and a searchable list in
JyML using the compiler and shipped prelude alone.

Gate 7. Automate clicks, typing, filtering, submit, async success and failure,
remounts and disposal. Verify no duplicate callbacks or stale handles. Reject
wrong event types and element operations. Run standalone output offline.

## Stage 8 — Complete JyML 1.0 and verify release

Close every gap in the frozen grammar, semantics, runtime and previous gates.
Finish CLI help, version, REPL with persistent bindings, install/uninstall,
source and runtime distribution, reference manual, migration notes, examples
and Neovim/bat support. Add make check-release to rebuild from clean sources,
run all gates and SDK regressions, execute browser tests in Chromium and
Firefox, compare repeat builds and verify installation outside the checkout.
Pin test dependencies and document offline setup. Fail release checks if a
required engine or fixture is missing.

Gate 8. Compile and run one multi-module JyML application combining recursive
variants, polymorphic functions, DOM literals, dynamic attributes, CSS, XPath,
events and promises. Verify actual rendered values and interactions. Publish
a feature-to-test matrix in the project docs with commands and results.
No known missing language features, placeholders, silently ignored constructs,
expected failures or hand-edited generated JS may remain. Keep stage 8 open
until every gate passes. Report exact blockers if completion is impossible.
