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

## Unit format

Use an object with source_semantics set to "functional-v1", ordered bindings
of [name, expression] pairs and an exports array. Each export is a binding
name or `[local, public]`, where `public` is a unique ECMAScript export name.
An alias can contain arbitrary Unicode scalars and is quoted when necessary.
Optional fields are
opaque_types (unique names), variants (type to constructor to payload type),
and imports (ordered [local, moduleSpecifier, exportedName, type] entries).
Use ASCII identifiers beginning with a letter or underscore. Import paths resolve
relative to the emitted module. Generated names are fresh and local.

Types are int (BigInt), bool, string, unit (undefined), a declared nominal type,
or [parameterType, resultType]. Curry multiple arguments through nested functions.
Evaluation is strict, left to right, except short-circuit and conditional branches.

| JSON array form | Meaning |
|---|---|
| ["unit"], ["bool", true], ["int", "-2"], ["string", "abc"] | Constants |
| ["var", name] | Lexical lookup |
| ["let", name, value, body] | Evaluate value once and bind in body |
| ["lambda", name, type, body] | Closure |
| ["rec", self, resultType, parameter, parameterType, body] | Named recursive function |
| ["apply", function, argument] | Unary application |
| ["if", test, yes, no] | Boolean condition and equal branch types |
| ["binary", operator, left, right] | BigInt arithmetic (+ - * / %), comparison (< <= > >= ===) or Boolean short-circuit AND/OR using JS spellings |
| ["variant", typeName, tag, payload] | Construct a two-element [tag, payload] array |
| ["match", value, arms] | Evaluate once, exhaustively dispatch [tag, binder, body] arms |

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
escape is accepted. Recursive calls use the JS stack. Integer division truncates
toward zero and division by zero throws RangeError. Pattern matching supports
one constructor level per expression. Lower nested patterns to nested matches.
