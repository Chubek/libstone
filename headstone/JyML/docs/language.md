# JyML 1.0 language contract

[Grammar](grammar.ebnf) · [Implementation stages](../AGENTS.md)

## Source and locations

A JyML source file is UTF-8. Tokens carry the original spelling, including
non-ASCII characters, and the AST uses the same source coordinates. Spans are
half-open `[startByte, endByte, startLine, startColumn, endLine, endColumn]`
arrays. Bytes are zero-based; lines and Unicode scalar columns are one-based.
LF ends a line, so CRLF advances the line once. Tabs occupy one column.
The EOF token is zero-width and covers the end of the input.

ML whitespace is ASCII space, tab, LF, CR, vertical tab and form feed.
`(* … *)` comments nest. Identifiers start with an ASCII letter, underscore,
or non-ASCII scalar; continuation characters may also be ASCII digits or
apostrophes. Non-ASCII names are case-sensitive and kept without normalization.
An ASCII uppercase initial denotes a constructor or module name; `_` alone
is the wildcard. The words `true false let in rec and fun if then else match
with when type of module struct sig end val import open as external mod` are
reserved. The four embedded-language names are special only when followed by
`{` after optional trivia. An initial UTF-8 BOM is rejected.

Integers are decimal, hexadecimal (`0x`), octal (`0o`), or binary (`0b`);
capitalized base prefixes are also allowed. A float uses decimal digits
with a fractional part, an exponent, or both. Underscores separate digits.
A leading sign is a separate operator. Strings use double quotes, characters
use single quotes with one scalar or escape, and `'a` (without a closing quote)
denotes a type variable. `b"…"` is a byte literal. Literal escapes are `\\`,
`\"`, `\'`, `\n`, `\r`, `\t`, `\0`, `\xHH` and `\u{H…}`. The Unicode escape
requires one to six hex digits and a scalar value; byte literals only allow
ASCII text or byte escapes. Raw controls below U+0020 and DEL are not allowed
in quoted literals. Tokens and ASTs retain the spelling before decoding.

The CLI reports frontend diagnostics on stderr as `path:line:column: message`.
Token emission validates all lexical input but can succeed on an incomplete
syntactic expression. AST emission additionally parses the source; it does not
perform name resolution or JyML inference. It parses the structure of `html`,
`dom`, `css`, and `xpath` literals. No output is published on failure. `-o`
publishes a completed file atomically, and cannot overwrite the input source.

Tokens are a JSON array of `{kind, span, text}` objects. The AST is a JSON tree
rooted at `program`, with `{kind, span, text?, children?}` nodes. Omitted
`children` means an empty list. For ML nodes, `text` is the exact spelling of
the node's value-bearing token (for example, an identifier, literal, or
operator). Markup nodes can carry decoded text or a canonicalized name. A node
span covers the construct in the original source. The frontend limits
syntax and AST depth to 256 and diagnoses over-limit input. Embedded lexer
mode transitions also have a nesting limit.

The tree uses source child order. The main node layouts are:

| Nodes | Children |
|---|---|
| `program`, `structure`, `signature` | Declarations or interface specifications |
| `let`, `let_pattern`, `let_function`, `let_annotated` | Binding pattern, any parameters, optional `annotation`, then the value or body |
| `let_rec`, `let_group`, `let_in`, `lambda` | Bindings in order; one binding or group followed by the body for `let_in`; parameters followed by the body for `lambda` |
| `apply`, `binary`, `assign`, `sequence`, `project` | Two operands; `apply` has function first, `project` has base expression first |
| `unary`, `deref`, `group`, `annotated` | Operand, plus the type for `annotated` |
| `if`, `match`, `case` | Condition and both branches; scrutinee and cases; pattern, optional `guard`, and body, respectively |
| `tuple`, `list`, `array`, `record`, `record_type` | Values, patterns, or fields as appropriate in context |
| `type`, `type_group`, `variants`, `variant` | Optional parameters, name, optional body for `type`; type definitions for `type_group`; constructors for `variants`; constructor name and optional payload type for `variant` |
| `module`, `module_type`, `import`, `open`, `external`, `val` | Name or path first; any type, alias, signature, or module/external definition in source order |
| `html`, `dom` | Ordered markup children, including whitespace |
| `markup_element` | Attributes and spreads first, then ordered contents |
| `markup_attr`, `markup_spread`, `markup_event` | Static value or hole for `markup_attr` (no child for presence), a hole for a spread or event |
| `css`, `xpath` | Located query ASTs; the literal's `text` retains its verbatim body |
| `hole` | One ML expression |

Literal, identifier, and constructor nodes are leaves. In pattern position
there are also wildcard, constructor application, cons, alias, and
alternative nodes. Type positions use variables, qualified names, record
types, products, applications and arrows. Markup has `markup_text` and
`markup_comment` leaves.

## Binding, modules and evaluation

The grammar distinguishes declarations from expressions. A source file is a
module with ordered declarations. A `struct … end` body holds the same forms,
and a `sig … end` body holds interface declarations. `module type` names an
interface. A constrained module exposes members specified by its signature;
an unconstrained module exposes its top-level declarations. `;;` can
separate declarations. Qualified names use dots; imported `.jyml` file paths
are string literals resolved relative to the importing source. An import
introduces a module name after `as`; with `as` omitted, the filename stem
with its first ASCII letter capitalized must form a module name. `open`
makes public module members available by unqualified name in the following
scope. Source linking uses canonical file identity and diagnoses cycles. It
initializes an imported file once at its first import, even when different
module aliases or paths name it. The JavaScript entry module exposes its
monomorphic value declarations; linked module internals remain private.

## Precedence and associativity

| Highest to lowest | Form | Grouping |
|---|---|---|
| 1 | Atoms, field projection `.`, dereferencing `!` | projections left; `!` nests right |
| 2 | Function application | left |
| 3 | Unary `+ -` | right |
| 4 | `* / mod` | left |
| 5 | `+ -` | left |
| 6 | `::` | right |
| 7 | `@ ^` | right |
| 8 | `= <> < <= > >=` | nonassociative |
| 9 | `&&` | left |
| 10 | `\|\|` | left |
| 11 | `:=` | right |
| 12 | `;` | right |

Use parentheses to pass a signed or control expression as an application
argument. An unparenthesized semicolon separates list and array items and
record fields; it sequences expressions in a sequence context. The else
branch of an `if` stops at a bare sequence separator, so `if p then x else y; z`
evaluates `z` afterward. `let … in`, `fun … ->`, and `match … with` bodies use
the surrounding delimiter context. Parentheses reset that context.

## Evaluation

Evaluation is strict and left to right. A `let` evaluates its bound expression
once before the body, and function application evaluates function then
argument. `if` evaluates only the selected branch. `&&` and `||` short-circuit.
Closures use lexical scope, may be curried, and capture the environment at
their definition. Recursive declarations require `rec`. A `match` evaluates
its scrutinee once, tries cases in source order, and tests a guard only after
the corresponding pattern matches.

Integers are ECMAScript BigInt values and division truncates toward zero.
Float values use ECMAScript Number; conversions between integer and float
are explicit. A character is a Unicode scalar. Strings are Unicode text;
`\xHH` in a string or character denotes U+00HH, and in a byte literal it
denotes a single byte. Boolean, unit, character, string and byte values have
distinct types.

## Typed functional core

The Stage 2 core supports `let`, `let … in`, `fun`, application, `let rec`,
conditionals, primitive values, and the operators listed below. A function
definition `let f x y = body` is curried like `let f = fun x -> fun y -> body`.
Bindings are visible after their definition; recursive function bindings are
visible while checking their bodies. Local names and parameters can shadow
outer bindings. Duplicate names in the same top-level scope are errors.
An `and` group binds simultaneously: only a recursive group exposes the group
names to its right-hand sides. Name, wildcard and unit binding patterns are
available in the core; Stage 3 adds collection and variant patterns.

The checker uses Hindley–Milner inference. Each use of a generalized
binding instantiates its type independently. Inference rejects an infinite
type, as in `fun x -> x x`. Parenthesized annotations such as `(x : int)` and
binding annotations constrain the inferred type. Type names are `unit`,
`bool`, `int`, `float`, `char`, `string`, `bytes`; `->` is right-associative.
The value restriction generalizes only syntactic values, such as a function,
name, or literal; the result of an application or conditional is monomorphic.

Stage 2 `+ - * / mod`, unary `+ -`, and comparisons `= <> < <= > >=` are
integer operations. `&&` and `||` require boolean operands; `^` concatenates
strings. In `first; second`, `first` must have type `unit`. Floating-point
arithmetic is explicit through the curried
`float_add`, `float_sub`, `float_mul`, and `float_div` functions. Use
`float_of_int` to convert a BigInt to a Number (which may round) and
`int_of_float` to truncate a finite Number toward zero and convert to BigInt.
`int_of_float` traps on infinities and NaN. Characters are represented
as single-scalar JavaScript strings, and bytes as `Uint8Array` values.

The JavaScript interface exports monomorphic top-level bindings. A binding
with a generalized type is available within its source module and omitted
from JS exports. To export it at a particular type, declare a monomorphic
binding, for example `let identity_int : int -> int = id`. Each used
specialization is lowered to the SDK's monomorphic functional profile. A type
variable still unconstrained after source inference is represented as `unit`
in the target. Monomorphic export names retain their JyML spelling.

`--infer` lists type schemes for named top-level bindings; `'_a`-style names
denote unquantified type variables. `--emit-typed-ir` writes a resolved
source tree with node IDs, type IDs, binding references, and ordered
quantifier IDs where applicable. Its `types` table represents a primitive type
as a name, a variable as `"var"`, and an arrow as `[parameter, result]`.
`--emit-tokens` and `--emit-ast` remain available for frontend-only inspection.
Typing and compilation diagnose forms from later stages. `--emit-amir`
emits the checked SDK `functional-v1` JSON, distinct from the Amalgam8
native C-oriented AMIR.

## Data, effects and modules

Tuples have positional fields, records have named fields, and lists and
arrays have a single element type. Construct a list with `[a; b]` or `a :: xs`,
an array with `[|a; b|]`, and a record with `{field = value; other}`. A field
pun reads the local binding with the field's name. Pattern puns bind that
name. Records support projection with `record.field`.

`type 'a tree = Leaf of 'a | Branch of 'a tree * 'a tree` declares a nominal
parameterized variant. A constructor without `of` takes no payload. The
prelude provides `'a option` with `None` and `Some`, and `('a, 'e) result`
with `Ok` and `Error`. `match` supports nested destructuring, alias patterns,
alternatives with the same bound names, and boolean `when` guards. A guarded
case is not deemed exhaustive by itself. A structurally inapplicable case
does not run its guard.

`ref value` creates a reference, `!cell` reads it, and `cell := value` writes
it and returns `unit`. Arrays are mutable; records, tuples, lists and variants
are immutable values. The value restriction does not generalize a reference
allocation or a mutable array literal. Evaluation order for source operands,
literal fields, scrutinees, and guards is observable through mutation.

The collection prelude is curried. `List.map f xs` applies `f` from head to
tail, and `List.fold_left f init xs` passes the accumulator before the next
element. `List.length`, `List.reverse`, and `List.append` operate on lists;
`@` appends lists as well. `Array.length`, `Array.get`, and `Array.set` use
zero-based integer indices. `String.length`, `String.get`, `String.concat`,
and `String.slice` use Unicode scalars, with an exclusive slice end.
`String.equal` compares string contents.
An out-of-bounds index traps. The corresponding flat names, such as
`list_map` and `array_get`, are available as ordinary prelude bindings.

`module M : S = struct … end` checks and exposes the members declared in
`S`. A signature can narrow a value's type and hide other members. Abstract
specifications such as `type t` give `M.t` a fresh type identity, whether the
implementation uses an alias or a variant. Its representation and constructors
are private. Independently constrained modules have distinct abstract types;
an unconstrained alias `module Alias = M` preserves `M`'s type identities.
A manifest equation such as `type u = t list` exposes that equality using the
signature's types. An explicit variant specification exposes the declared
constructors with their public payload types.
`external f : int -> int = "./bridge.mjs" "transform"` declares a trusted
monomorphic JavaScript export; when the final string is absent, the export
name is `f`. Relative foreign specifiers are resolved from the declaring JyML
source file. JavaScript imports use the same curried calling convention and
primitive representations as generated code. Declarations of the same
foreign export in a linked program must agree on their JyML type, including
aggregate structure and nominal type identity. The declaration is trusted
as the contract with the JavaScript implementation.

Linked typed IR records the source files and retains each imported node's
original location. Compound types describe their arguments and record
fields, even though the checked JavaScript profile transports aggregates
through opaque types and typed operations.

## ECMAScript output

JyML source imports are linked before emission, so each source module is
initialized once. Generated ES modules embed the core runtime and run in
Node or a browser without compiler files. A local `external` remains a
relative ES module import, rebased to the output directory (or the current
directory for stdout). Move the module together with its JavaScript
dependencies, preserving their relative layout. Serve browser modules over
HTTP with a JavaScript MIME type.

`--emit-anf` shows the normalized functional IR before preparing its imports
and public export aliases. Sequential bindings name intermediate values
without moving evaluation across a closure, branch, or argument boundary.
`--emit-amir` emits replayable checked IR with prepared imports.
`--emit-js-ast` emits the checked ECMAScript program as JSON.
To replay AMIR containing relative imports, write the SDK's JavaScript output
to the directory the imports were prepared for.

The backend converts direct, saturated self-tail calls to loops. Each
iteration binds fresh parameter values for closures to capture. The backend
also handles curried functions whose continuation comes from a lexical
lambda, including when a higher-order function passes the closure through.
Pattern checks and other prefix operations still run before later arguments.
Calls with an unrecognized self binding, mutual recursion, and continuations
created by an opaque foreign wrapper can still use the JavaScript stack.
`-O2` additionally folds supported constant expressions and discards unused
pure local bindings. Effects and operations that may trap still run in order.

Generated modules contain an inline Source Map v3. Browser developer tools
and Node with `--enable-source-maps` can use it to identify original JyML
locations, including in imported source modules.

## HTML and DOM literals

`html { … }` builds an immutable description; `dom { … }` builds a fresh
live instance in the current browser document. A literal with exactly one
element root has a tag-specific type such as `tag_div Element` or
`tag_div Handle`. Root whitespace counts as text, so
`html {<div></div>}` has an element type while `html { <div></div> }` is
a `Fragment`. A sole text or comment root in `html` has type `Node`; empty
and multi-root descriptions are `Fragment` values. Multiple roots retain
their order.

```jyml
let paragraph (name : string) = html {<p>Hello, ${name}!</p>};;
let show () =
  let live = DOM.create_element (paragraph "JyML") in
  DOM.mount (DOM.document ()) (DOM.of_handle live);;
```

- Static text, comments, whitespace, and entity-decoded text are preserved.
  Numeric entities use decimal `&#…;` or hexadecimal `&#x…;` scalar values;
  the HTML5 named references also require a semicolon. Escape literal
  delimiters with backslashes, such as `\{` and `\}`.
- Tags and attributes are ASCII case-insensitive. Non-void elements need a
  matching closing tag. Void elements (`br`, `col`, `hr`, `img`, `input`,
  and `wbr`) use `>` or `/>` without content or a closing tag. JyML checks
  nesting and does not apply the browser's parser error recovery. Descendants
  of links and buttons cannot carry `tabindex`.
- A child hole accepts strings, `int`, `float`, descriptions, and recursively
  lists and options of those types. Lists insert in order and `None` inserts
  nothing. Strings always become text, even when they contain `<` or `&`.
  An unconstrained child type defaults to `string`; add an annotation when
  the value should have another renderable type.
- A dynamic attribute binds the entire value, as in `title="${name}"`.
  `...${record}` spreads the fields of a closed record. Text attributes
  accept strings or numbers, URL attributes accept strings, and Boolean
  attributes accept `bool`. An `option` wraps any of those types, with
  `None` omitting the attribute. Boolean presence represents `true`, and
  `false` omits the attribute. Later entries can replace or omit earlier
  attributes. Attributes and child holes evaluate once in source order when
  the description is created.
- The supported elements and attributes are an HTML subset. Attribute
  names, value types, and element contexts are checked. Script text in
  attributes, styles, executable tags, and raw markup interpolation are
  unavailable.
  URLs allow relative paths and `http`/`https`, plus `mailto`/`tel` for
  links. The compiler checks literal URL text and the runtime checks
  dynamically supplied URLs.

The DOM prelude uses curried functions:

| Function | Type |
|---|---|
| `Node.of_element` | `'tag Element -> Node` |
| `Node.of_fragment` | `Fragment -> Node` |
| `Node.template` | `Node -> Template` |
| `DOM.create` | `Node -> DOM` |
| `DOM.create_element` | `'tag Element -> 'tag Handle` |
| `DOM.instantiate` | `Template -> DOM` |
| `DOM.of_handle` | `'tag Handle -> DOM` |
| `DOM.document` | `unit -> DOM` |
| `DOM.mount`, `DOM.replace` | `DOM -> DOM -> unit` |
| `DOM.remove` | `DOM -> unit` |

`DOM.mount parent child` appends the child's roots. Mounting to
`DOM.document ()` appends to the document body; an instance with a single
element root can also be the parent. `DOM.replace old next` inserts the new
roots at the mounted instance's position and removes its roots; `DOM.remove`
detaches the instance. Static descriptions can be shared in the generated
module. `create`, `create_element`, `instantiate`, and `dom { … }` create
fresh browser trees without reparsing strings as HTML.

## CSS selectors and XPath

`css { … }` and `xpath { … }` parse and check literal queries at their
original source locations. The compiler retains their verbatim text for
the browser's query engines. These literals do not interpolate JyML values.

```jyml
let choice : tag_span Selector = css { :scope > span.note[lang|=en] };;
let first root = DOM.select root choice;;
let count root = DOM.evaluate root xpath { count(.//span) };;
```

CSS supports selector lists, type and universal selectors, IDs, classes,
escaped identifiers and strings, attribute tests (presence, `=`, `~=`,
`|=`, `^=`, `$=`, `*=` and the `i` flag), and descendant, child (`>`),
adjacent-sibling (`+`) and subsequent-sibling (`~`) combinators. Supported
pseudo-classes include `:scope`, `:root`, child and state tests, `:is()`,
`:where()`, `:not()`, `:has()` with relative selectors, `:nth-*()`,
`:lang()` with one identifier, and `:dir()`. Selector-list arguments are
checked in full.
CSS namespaces, pseudo-elements, the column combinator, and nested `:has()`
are outside this subset.

If every alternative has the same explicit type in its rightmost compound,
the selector has that tag (for example `tag_span Selector`). Otherwise it
has type `tag_any Selector`. An explicit type with uppercase ASCII also
falls back to `tag_any`, since XML contexts preserve case. An annotation
cannot claim a more specific tag than the selector proves. CSS queries use
native `querySelector` or `querySelectorAll` on the supplied element,
document, or document fragment.
`DOM.select` returns `None` when nothing matches. Matches retain native node
identity, and `selectAll` returns them in document order.

XPath follows XPath 1.0 browser syntax: absolute and relative paths, name
and node tests, forward and reverse axes, predicates, unions, scalar
operators, and the XPath core functions with checked arity. Prefixes use
the native context's namespace bindings; `xml` has its standard binding.
The namespace axis, variables, and extension functions are unsupported.
A relative path such as `.//span` starts at the context; an absolute path
uses the native document root, including when the context belongs to
another document.

| XPath expression type | JyML literal type |
|---|---|
| Node set | `(DOM list) XPath` |
| Statically attribute-only set | `(Attribute list) XPath` |
| String | `string XPath` |
| Boolean | `bool XPath` |
| Number (the native double, including NaN) | `float XPath` |

`DOM.evaluate` requests a document-order snapshot for node sets and verifies
the native type for scalar results. An incompatible annotation is a compile
error. Native query errors, including unresolved namespace prefixes, are
propagated. A JyML DOM instance used as a query context must have exactly
one root; XPath requires a context node supported by the native evaluator.

| Function | Type |
|---|---|
| `DOM.select` | `DOM -> 'tag Selector -> 'tag Handle option` |
| `DOM.selectAll` | `DOM -> 'tag Selector -> 'tag Handle list` |
| `DOM.evaluate` | `DOM -> 'a XPath -> 'a` |
| `Attribute.name`, `Attribute.localName`, `Attribute.value` | `Attribute -> string` |
| `Attribute.namespaceURI` | `Attribute -> string option` |

## Events and browser applications

The generated event catalog defines `on:click`, `on:input`, `on:keydown`, and
`on:submit`. An event attribute is a single JyML hole with type
`tag_click Event -> unit`, `tag_input Event -> unit`, `tag_keydown Event -> unit`,
or `tag_submit Event -> unit`. The compiler checks the target: `input`
events attach to input, textarea, or select elements, and `submit` attaches
to forms. Click and keydown may attach to any supported element.

```jyml
let clicked (event : tag_click Event) = Event.preventDefault event;;
let button = dom {<button on:click="${clicked}">Try it</button>};;
let () = DOM.mount (DOM.document ()) (DOM.of_handle button);;
```

`Event.preventDefault` cancels a cancelable event when called during its
dispatch. `Event.key` reads the key of a keydown event; `Event.inputValue`
reads the bound control's value for an input event. `Event.onClick`,
`Event.onInput`, `Event.onKeydown`, and `Event.onSubmit` register the same
typed callbacks on a compatible single-element `DOM` instance and return
a `Listener`. `Event.remove listener` unregisters it permanently.

Listeners are associated with the live native nodes. `DOM.remove` and
`DOM.replace` detach listeners from the unmounted subtree; mounting a retained
instance reactivates its remaining listeners once. `DOM.dispose` removes the
subtree and its listener registrations permanently. A disposed handle,
including an alias created by a query, cannot be mounted or used again.

| Operation | Type |
|---|---|
| `Node.text` | `string -> Node` |
| `Input.value`, `Input.setValue` | `tag_input Handle -> string`, `tag_input Handle -> string -> unit` |
| `Button.disabled`, `Button.setDisabled` | `tag_button Handle -> bool`, `tag_button Handle -> bool -> unit` |
| `Form.reset`, `Form.requestSubmit` | `tag_form Handle -> unit` |
| `Canvas.width`, `Canvas.height` | `tag_canvas Handle -> int` |
| `Canvas.fillRect` | `tag_canvas Handle -> float -> float -> float -> float -> unit` |

`Selector.select` and `Selector.selectAll` are also available for CSS,
and `XPath.evaluate` for XPath. Their types match the corresponding `DOM`
operations.

Promises use the postfix type `'a Promise`. Continuations run on the native
promise queue. `then` maps the payload; a promise returned as a payload is
preserved as a nested promise. Native JavaScript externals can take and
return promises of ordinary values using the same primitive representations
as JyML. JyML boxes nested promises and other callable-`then` payloads
internally to prevent JavaScript from flattening them. JavaScript rejection
reasons reach JyML rejection callbacks as strings (an error's message when
available).

| Operation | Type |
|---|---|
| `Promise.resolve` | `'a -> 'a Promise` |
| `Promise.reject` | `string -> 'a Promise` |
| `Promise.then` | `('a -> 'b) -> 'a Promise -> 'b Promise` |
| `Promise.catch` | `(string -> 'a) -> 'a Promise -> 'a Promise` |
| `Promise.observe` | `('a -> unit) -> (string -> unit) -> 'a Promise -> unit` |

`jymlc --html app.jyml -o app.html` embeds the generated ES module and the
JyML runtime in one page. It can be opened from disk without a server.
The loader encodes the module as base64 so program text cannot end the
script element. Programs with external JavaScript module imports use
ordinary `.mjs` output instead. The examples `counter.jyml`, `form.jyml`,
and `search.jyml` use only JyML and the shipped prelude.

## Embedded language boundaries

`html`, `dom`, `css` and `xpath` introduce brace-delimited literals. The
lexer retains embedded text and whitespace. HTML and DOM can interleave
`${…}` holes, even inside quoted attributes. A hole contains a JyML expression
and can itself contain an embedded literal.

Quotes shield braces in CSS, XPath, and HTML/DOM attributes. CSS escapes and
markup escapes also shield escaped delimiters. XPath 1.0 does not use
backslash escapes in its strings. Query literals do not interpolate; inside a
quoted CSS or XPath string, `${` is literal text. HTML/DOM comments
(`<!-- … -->`) and CSS comments (`/* … */`) are opaque to brace and hole
recognition. Quotes and apostrophes in ordinary HTML/DOM text do not start
quoted attributes. Embedded syntax retains its original source spans.
