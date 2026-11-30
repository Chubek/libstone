# Executable TraceLambda slice

`tracelambda::compile(source)` in `lang/tracelambda.hpp` uses the generated
TraceML S-expression parser, resolves names to lexical indices, and infers
monomorphic types. Its verifier checks IR shape, types
and scope independently of parsing; `tracelambda::print` prints the verified
nodes, their types, and source locations.

```text
((lambda x 42) (neg -9223372036854775808))        ; yields 42
((lambda strict x 42) (neg -9223372036854775808)) ; reports overflow
((lambda x (lambda y (add x y))) 40 2)            ; yields 42
```

Ordinary lambdas use call-by-name: each reference evaluates the delayed
argument in the caller's lexical environment. `(lambda strict x body)` forces
the argument once before the body starts, even if it is unused. The strict
spelling is available in this frontend; the legacy MetaKrivine and C99 APIs
still accept their existing syntax. The direct primitives `add`, `sub`, `mul`,
`neg`, `eq`, and `lt` evaluate integer arguments left to right. Arithmetic is
checked signed 64-bit; comparisons return booleans. Conditionals accept a
boolean or an integer (zero is false) and evaluate one arm. Sequences and
top-level forms execute in order.

`let` evaluates its initializer once, and `letrec` requires a lambda
initializer. `set!` updates a lexical binding that holds an evaluated value,
and yields the value assigned. By-name parameters cannot be assigned.

Tuples have positional fields. Records and tagged unions use top-level
`deftype` declarations. Record field initializers run left to right in their
written order; projection and printing use the declared field layout. Match
arms can appear in any order but must cover every declared tag exactly once.

```text
(deftype Reading (record (valid bool) (value float)))
(deftype Sample (union (reading Reading) (missing unit)))
(let sample (variant Sample reading (record Reading (valid #t) (value 19.5)))
  (match sample
    (missing ignored) (tuple #f 0.0)
    (reading r) (tuple (record-get r valid) (fadd (record-get r value) 1.5))))
```

The result is the tuple `(#t 21.0)`. Decimal float literals use binary64
arithmetic; integers and floats do not implicitly convert. `tuple-get` takes
a zero-based literal index. Boolean `and` and `or` short-circuit.

`lang::lower_to_cesk` in `lang/lower.hpp` verifies the module, emits the CESK
tape, and runs the extended tape verifier before returning. Its source map
associates every tape PC with a TraceLambda node and its byte offset, line and
column. `lang::execute` enables typed closure handling and returns the CESK
execution record; a completed run leaves one result on the stack.
`lang::execute_typed` converts that result to the shared language value model.
The CESK step observer can correlate branch and call transitions with the
same source map. The compiler does not evaluate source expressions or decide
branches while emitting the tape.

This slice does not accept first-class primitives or recursive or polymorphic
types. Function values can be passed, returned and applied within a program;
a function-valued result exposes an opaque, execution-local closure handle.
Foreign effects and suspension syntax are outside this frontend. The legacy
evaluator remains available for untyped source programs.

External IR builders use `Module::types`: fixed IDs for the scalar types
precede the topologically ordered compound entries. This replaces the
function-only type table from the earlier typed frontend.
