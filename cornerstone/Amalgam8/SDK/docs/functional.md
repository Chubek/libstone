# Functional ES modules

Use this profile after frontend type inference and monomorphization. The frontend
owns syntax, literal parsing, source diagnostics and type inference. Lower domain
values to opaque types and construction or query operations to typed imports.
The backend validates the resulting program before writing any output.

From the SDK directory run

```sh
python3 -m am8sdk adapt -t JavaScript --semantics functional-v1 examples/functional.amir.json -o /tmp/demo.mjs
node --input-type=module -e 'import {answer} from "file:///tmp/demo.mjs"; console.log(answer)'
```

The example prints 42n. Python callers can use load_amir, validate_amir, adapt
and adapt_file. The source_semantics marker selects the profile automatically.
The native C compiler's --emit-amir output retains its original representation.
Python callers can also use `am8sdk.functional_ast(unit, target)` to inspect the
checked ECMAScript AST. This returns a JSON-serializable, ESTree-style module
`Program`; BigInt literals carry their decimal digits in a `bigint` field.
The same tree is used to emit JavaScript.

## Unit format

Use an object with source_semantics set to "functional-v1", ordered bindings
of [name, expression] pairs and an exports array. Each export is a binding
name or `[local, public]`, where `public` is a unique ECMAScript export name.
An alias can contain arbitrary Unicode scalars and is quoted when necessary.
Optional fields are
opaque_types (unique names), variants (type to constructor to payload type),
and imports (ordered [local, moduleSpecifier, exportedName, type] entries).
Use ASCII identifiers beginning with a letter or underscore. Import paths resolve
relative to the emitted module. Named imports of the same specifier are emitted
together, in the order each specifier first occurs. Generated names are fresh and
local.

Types are int (BigInt), bool, string, unit (undefined), a declared nominal type,
or [parameterType, resultType]. Curry multiple arguments through nested functions.
Evaluation is strict, left to right, except short-circuit and conditional branches.

| JSON array form | Meaning |
|---|---|
| ["unit"], ["bool", true], ["int", "-2"], ["string", "abc"] | Constants |
| ["var", name] | Lexical lookup |
| ["let", name, value, body] | Evaluate value once and bind in body |
| ["let*", [[name, value], …], body] | Evaluate and bind each value in order, updating the scope for later values and the body |
| ["lambda", name, type, body] | Closure |
| ["rec", self, resultType, parameter, parameterType, body] | Named recursive function |
| ["apply", function, argument] | Unary application |
| ["if", test, yes, no] | Boolean condition and equal branch types |
| ["binary", operator, left, right] | BigInt arithmetic (+ - * / %), comparison (< <= > >= ===) or Boolean short-circuit AND/OR using JS spellings |
| ["variant", typeName, tag, payload] | Construct a two-element [tag, payload] array |
| ["match", value, arms] | Evaluate once, exhaustively dispatch [tag, binder, body] arms |
| ["loc", [source, line, column, endLine, endColumn], expression] | Attach source provenance without changing the expression's type or evaluation |

Use zero-based lines and UTF-16 columns with an exclusive end for `loc`. `source`
is a nonempty source reference, typically an absolute path or a path relative to
the emitted module. Keep provenance with expressions when moving them during
frontend optimization. The JS AST uses one-based lines and zero-based columns.
`adapt` embeds a version 3 source map when the emitted program has locations,
with no output path or filesystem dependency. Units without locations continue
to emit ordinary JavaScript.

## Host integration

A language with custom literals can compile a validated token into a runtime call.

```json
{
  "source_semantics": "functional-v1",
  "opaque_types": ["Token"],
  "imports": [["make", "./runtime.mjs", "makeToken", ["string", "Token"]]],
  "bindings": [["token", ["apply", ["var", "make"], ["string", "abc"]]]],
  "exports": ["token"]
}
```

The runtime supplies a named unary export, for example
`export const makeToken = text => ({text});`. Host modules and their type
signatures are trusted. There is no runtime type enforcement at this boundary.
Keep constructors and effects in the host or generated bindings. No inline JS
escape is accepted. Integer division truncates toward zero and division by zero
throws RangeError. Pattern matching supports one constructor level per expression.
Lower nested patterns to nested matches.

Direct self-calls in tail position become loop iterations. Tail positions include
the bodies of lexical bindings, selected conditional and match arms, and the
right operand of a short-circuit operator. A chain of applications can restart
a curried recursive function if all its leading parameters are represented by
consecutive lambdas and the application is saturated. The generated function
remains curried; a partial application still returns a closure. Each new
iteration evaluates its arguments once, in order, and introduces fresh lexical
bindings so previously captured values remain intact. Calls through aliases,
mutual recursion and non-tail calls continue to use the JS stack. Curried forms
with computation between parameter bindings also retain ordinary calls, since
those computations may trap or affect evaluation of later arguments.
