# Experimental MLVM syntax

`mlvm.tria` defines a small, generic version-0 textual syntax using Tria.
It recognizes modules containing qualified dialect operations, optional SSA
result names, value references, optional bracketed scalar literals, and optional
operand/result type signatures.
For example:

```
module {
  %x = arith.constant() [42] : () -> (i32);
  io.print(%x);
}
```

Link `MLVM::syntax` and include `<MLVM/syntax/module.hpp>` to parse this
syntax into an owning `mlvm::syntax::Module`. Pass a registry from
`MLVM::dialect`; the parser checks operation registration, definition before
use, unique SSA names, and operand/result arity and types. Explicit signatures
must agree with the registry. The grammar itself only recognizes structure.

This is an experimental flat IR. Scalar literals retain their spelling;
the dialect lowering checks their meaning and range. Named attributes, regions,
blocks, and successor edges are not modeled. A successful parse does not
establish effect semantics or provide lowering or execution. The example
requires the caller to register both operation schemas.

From the repository root, run its standalone parser tests with:

```
cc -std=c11 -Icornerstone/Tria \
  novostone/MLVM/syntax/grammar_test.c cornerstone/Tria/tria.c \
  -o /tmp/opencode/mlvm-grammar-test
/tmp/opencode/mlvm-grammar-test novostone/MLVM/syntax/mlvm.tria
```
