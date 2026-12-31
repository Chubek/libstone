# JavaScript hatch

`js { ... }` embeds the body of a synchronous JavaScript function in a
JyML expression. Bare hatches have type `unit`; a value-producing hatch
must be annotated with a concrete type in parentheses.

```jyml
let answer = (js { return 42n; } : int);;
let add = (js { return x => y => x + y; } : int -> int -> int);;
let twice n = (js { return x => x * 2n; } : int -> int) n;;
let result = add (twice 20) 2;;
let effect = js { console.log("ready"); };;
```

Input operands are explicit typed curried arguments, not names captured from
compiler-generated lexical scopes. This is equivalent to an inline assembly
input/output contract, not textual substitution into generated JavaScript.
Ordinary JavaScript local variables, nested objects, strings, block/line
comments, template literals (including nested interpolation), and common
regular-expression literals are preserved verbatim. JyML interpolation is
not available inside a hatch. For lexically ambiguous regular-expression
positions (notably after a control statement's closing parenthesis or block),
use `new RegExp("...")`. Full ECMAScript lexical-goal disambiguation is not
implemented by the JyML delimiter scanner.

The compiler treats the hatch as effectful. It is called once at its
evaluation site, obeying the usual left-to-right and short-circuit rules.
The compiler does not execute the body during compilation; Node checks the
syntax of emitted hatches, and the checked functional-v1 backend receives a
typed unary import. Emitted AMIR and JavaScript include self-contained static
data-URL modules, also usable in standalone HTML. No `eval` or
`new Function` is used. Node is needed for emitted-hatch syntax validation.
The token/AST modes only inspect the source.

## ABI

| JyML type | JavaScript representation |
| --- | --- |
| int | BigInt (e.g. `42n`, not `42`) |
| float | Number |
| bool | Boolean |
| string / char | String (char: one Unicode scalar) |
| bytes | Uint8Array |
| unit | undefined |
| a -> b | Unary JS function (curried for multiple operands) |
| arrays, records, variants, references, promises and other opaque values | Existing JyML runtime representation; trusted ABI |

Primitive and function types are checked at the hatch boundary, including
the result of a returned curried function. A wrong primitive return raises
TypeError; opaque aggregate structure is not dynamically validated. Ordinary
hatches cannot introduce source-level polymorphic type variables. Do not
manufacture private handles, signature-sealed data, or user-variant tags;
prefer typed library calls for aggregates. Function bodies execute with the
host's ordinary privileges. This escape is **not a sandbox**, and code
originating from an untrusted source must not be executed. Use an async
function returned from a hatch for promise-based work; top-level await in
the synchronous hatch body is not supported.

## Tests

`make check-hatch` verifies normal and optimized Node execution, effect
ordering, skipped traps, typed argument/return values, malformed syntax,
standalone HTML packaging, and static AMIR imports. The compiler's existing
source locations still describe hatch call sites; JavaScript stack frames
inside data-URL modules are not remapped to JyML offsets.
