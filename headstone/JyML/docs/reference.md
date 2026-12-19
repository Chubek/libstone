# JyML reference

JyML is an ML-family language that compiles to ECMAScript modules. It uses
strict, left-to-right evaluation, curried functions, and inferred types.
Browser documents and events are accessed through the typed prelude.

The [language contract](language.md) specifies semantics, diagnostics, and
embedded browser syntax. The [surface grammar](grammar.ebnf) gives the
productions.

## Compile a source file

```sh
jymlc --check main.jyml
jymlc --infer main.jyml
jymlc -O2 main.jyml -o main.mjs
jymlc --html main.jyml -o main.html
```

By default the compiler writes an ES module to stdout. `-o` publishes a
completed file atomically. `-O2` enables constant folding and elimination of
dead pure local bindings. `--html` embeds the generated module and runtime in
one offline page; imports of other JyML sources are linked, and programs with
foreign JavaScript dependencies use `.mjs` output.

| Inspection mode | Output |
|---|---|
| `--emit-tokens` | Located lexical tokens |
| `--emit-ast` | Located ML, HTML, CSS, and XPath syntax trees |
| `--infer` | Public value bindings and their inferred types |
| `--emit-typed-ir` | Resolved tree, source paths, and type graph |
| `--emit-anf` | Normalized functional IR |
| `--emit-amir` | Replayable `functional-v1` input for the Amalgam8 SDK |
| `--emit-js-ast` | Checked ECMAScript AST |

`--help` lists CLI switches and `--version` reports the compiler version.

## Core language

```jyml
type 'a tree = Leaf of 'a | Branch of 'a tree * 'a tree;;
let id x = x;;
let rec leaves tree =
  match tree with
  | Leaf _ -> 1
  | Branch (left, right) -> leaves left + leaves right;;
let size = leaves (id (Branch (Leaf "a", Leaf "b")));;
```

- [`let`, `fun`, application, and `match`](language.md#typed-functional-core)
  support lexical closures, recursion, and polymorphic local bindings.
  Generalized bindings can be used in JyML; a concrete annotation produces
  a specialization suitable for export as a JavaScript binding.
- [`int`, `float`, `bool`, `char`, `string`, `bytes`, and `unit`](language.md#typed-functional-core)
  are primitive types. `int` is arbitrary precision and maps to `BigInt`;
  `float` maps to the native ECMAScript `Number`. Numeric conversions are explicit.
- [Records, tuples, lists, arrays, variants, and references](language.md#data-effects-and-modules)
  are supported. `ref`, `!`, and `:=` create, read, and update references.
  Arrays are mutable. Creating instances from an immutable DOM description
  allocates fresh browser nodes.
- [Modules and signatures](language.md#binding-modules-and-evaluation) control
  visibility. `import "./model.jyml" as Model` resolves relative to the declaring
  file. Members are accessed by `Model.member`. Imported sources run once.
- A typed `external` declaration identifies a named JavaScript export.
  The declared type is the interop contract; the compiler rejects conflicting
  JyML declarations of the same export.

## Prelude index

| Name | Operations |
|---|---|
| `List` | `length`, `reverse`, `append`, `map`, `fold_left` |
| `Array` | `length`, `get`, `set` |
| `String` | `length`, `get`, `concat`, `slice`, `equal` |
| [`Node`, `DOM`](language.md#html-and-dom-literals) | Typed descriptions and fresh instances; mounting, removal, replacement, disposal |
| [`Selector`, `XPath`, `Attribute`](language.md#css-selectors-and-xpath) | Typed native queries and attribute inspection |
| [`Event`](language.md#events-and-browser-applications) | Typed click, input, keydown and submit; cancellation and listener removal |
| [`Input`, `Button`, `Form`, `Canvas`](language.md#events-and-browser-applications) | Operations on handles with the required element tag |
| [`Promise`](language.md#events-and-browser-applications) | Fulfill, reject, map, recover, and observe |

See `examples/` for the counter, greeting form, searchable list, and
multi-module application. For editor integration and release checks, see
[Release and installation](release.md).

For the extended importable library, native WASM/WebGPU interfaces and Jyfile project driver, see [Platform libraries](platform.md).
