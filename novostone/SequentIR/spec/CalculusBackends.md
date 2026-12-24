# Higher-order calculus source backends

`sequentir::calculus::compile_source` in `sequentir/calculus_backend.hpp`
verifies a closed calculus program and emits ANSI C89 or Python 3 source.
The optional `TypeOracle*` participates in verification as it does in the
reference machine. Call `seq_calculus_run()` to execute the generated program:
the C function returns `unsigned long`, and the Python function returns an
`int`. The result is a `u32` or a boolean encoded as `0` or `1`.

## Supported fragment

Both targets implement call-by-value for classical and structured programs
whose types are built from unrestricted `u32`, unrestricted `bool`, and
unrestricted arrows. Functions can accept, return, and capture other
functions; the program result must be scalar. The forms are variables,
literals, lambda, application, typed cuts, `mu`, `mu_tilde`, covariables,
boolean branching, and halt. The pure scalar primitives are `copy`,
`add`, `sub`, `mul`, `and`, `or`, `xor`, `shl`, `shr`, `eq`, `ne`, `lt`, `le`,
`gt`, and `ge`. Word arithmetic retains the low 32 bits and shifts mask the
count with 31.

Verification and lowering cover both branch arms and lambda bodies. Unsupported
types (including unit, products, sums, and linear-logic types), qualified
scalars, unsupported forms, and other evaluation strategies are diagnosed with
`sequentir::Error` before source is returned.

## Evaluation and representation

The compiler resolves lexical variable and covariable references in separate
namespaces. A generated function or continuation consists of a code block and
the free slots it captures. Block parameters and capture offsets encode binding
identity independently of source spelling and shadowing. A cut closes its
consumer before entering its producer. Application receives a function,
closes its result continuation in the caller's scope, evaluates the argument,
then passes the argument and result continuation to the function. Primitive
operands evaluate left to right.

`mu` binds the current continuation; using a covariable transfers directly to
that saved continuation with the delivered value. `mu_tilde` extends the
lexical environment with the delivered value. In classical programs a
continuation can escape in a function, discard pending work, or be entered
again. The generated trampoline makes these transfers without growing the
host call stack. It executes specialized compiled blocks, with no calculus AST
or interpreter in the generated code.

Each invocation has independent state. C89 uses the standard C library and
`unsigned long` for scalar arithmetic; closure captures live in a per-call
arena freed on halt, and allocation failure calls `abort()`. Python uses
ordinary immutable tuples for closures and needs no imports. Generated
execution has no interpreter fuel limit.

## Example

```cpp
#include "sequentir/calculus_backend.hpp"
#include <iostream>

int main() {
    using namespace sequentir::calculus;
    const Type u32_type;
    const Binding x{"x", u32_type}, y{"y", u32_type};
    auto sum = primitive("add", {variable(x), variable(y)}, u32_type.scalar());
    auto invoke = cut(lambda(y, sum), apply(u32(2), halt(u32_type)));
    const Program program{u32_type, cut(u32(40), mu_tilde(x, invoke))};
    std::cout << compile_source(program, Strategy::call_by_value, SourceTarget::c89);
}
```

Saving the output as `generated.c`, compile it with a caller declaring
`unsigned long seq_calculus_run(void);`. With `SourceTarget::python3`, save
the output as `generated.py` and use `from generated import seq_calculus_run`.
Both callers receive `42`.
