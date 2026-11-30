# Executable TraceLambda slice

`tracelambda::compile(source)` in `lang/tracelambda.hpp` uses the generated
TraceML S-expression parser, resolves names to lexical indices, and infers
monomorphic integer and function types. Its verifier checks IR shape, types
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
checked signed 64-bit; comparisons return 0 or 1. Conditionals test an integer
and evaluate one arm. Sequences and top-level forms execute in order.

`lang::lower_to_cesk` in `lang/lower.hpp` verifies the module, emits the CESK
tape, and runs the extended tape verifier before returning. Its source map
associates every tape PC with a TraceLambda node and its byte offset, line and
column. `lang::execute` enables typed closure handling and returns the CESK
execution record; a completed run leaves the integer result on the stack.
The CESK step observer can correlate branch and call transitions with the
same source map. The compiler does not evaluate source expressions or decide
branches while emitting the tape.

This slice does not accept first-class primitives, recursive or polymorphic
types, or a function-valued executable entry point. Function values can be
passed, returned and applied within a program. Other CESK value kinds, foreign
effects, suspension syntax, and native code generation are outside this
frontend. The legacy evaluator remains available for untyped source programs.
