# SequentIR v1

The concrete grammar is line-based. Whitespace separates tokens; `#` begins
a comment through the end of the line, and blank and comment-only lines are
ignored. In the C locale identifiers use ASCII letters, digits and underscore
and begin with a letter or underscore. The implementation uses C character
classification rather than validating UTF-8. Unsigned integers are decimal
u32 (leading zeroes are accepted). Boolean literals are `true` and `false`.

```ebnf
program   = "sequent" "1" newline { external | function } ;
external  = "extern" name type c_symbol module py_symbol { type } newline ;
function  = "func" name type newline join { join } "end" newline ;
join      = "join" name { binding } newline { cut } transfer newline ;
binding   = name ":" type ;
type      = [ "lin:" | "aff:" ] ( "u32" | "bool" ) ;
cut       = "cut" producer { operand } "->" binding newline ;
producer  = "copy" | "acquire" | "release" | binary | "call." name ;
binary    = "add" | "sub" | "mul" | "and" | "or" | "xor" | "shl" | "shr"
          | "eq" | "ne" | "lt" | "le" | "gt" | "ge" ;
operand   = name | unsigned_integer | "true" | "false" ;
transfer  = "return" operand | "jump" edge | "branch" operand edge "|" edge ;
edge      = name { operand } ;
```

There must be at least one function. A function must have at least one join,
each join ends in exactly one transfer, and `end` closes the function rather
than an individual join. Declaration order is preserved within the external
and function lists, but the serializer emits all externals before functions.
The module is a dot-separated sequence of identifiers. The tokens `true` and
`false` cannot be binding names. Function and external names share a namespace;
join names are unique within their function. An operand not recognized as a
literal must name a binding in the current join.

Each function has a return type and its first join is the entry continuation.
Names for bindings are unique within each join. A join has an isolated context
consisting of parameters and preceding cut results; free values must be
explicitly passed as continuation arguments. Jumps may be recursive.
Calls are ordinary non-tail calls and carry external effects conservatively.
Every join, including unreachable joins, is checked.

Write G for unrestricted, A for affine and L for linear assumptions.
A variable use reads G without removing it, removes its binding from A or L,
and has its declared type. The environment is threaded left to right through
the producer argument list. A literal introduces an unrestricted scalar.
A cut checks the producer signature, consumes its arguments according to their
qualifiers and extends the remaining context with the result.

Identity/copy transfers the same qualified type. Acquire converts an
unrestricted scalar to an affine or linear token of the same storage type.
Release explicitly consumes that token and returns its unrestricted payload.
Neither is an operating-system resource operation. Arithmetic requires two
unrestricted u32s. Comparisons consume two unrestricted u32s and produce an
unrestricted bool. Shift amounts are masked to 0..31.

A return transfers its operand to the function result continuation. A jump
transfers its operands into a join's parameters. The arity, storage type and
usage qualifier must match. A branch consumes an unrestricted bool and
checks the two continuations independently against the same remaining
context. At each terminal transfer the remaining L context must be empty.
This supports weakening for G and A and contraction only for G. Infinite
loops can continue to transfer a linear token; termination is not promised.

## Scheduling and compilation

The scheduler builds a per-join dependency graph with def-use edges and an
ordered chain of conservative effects (calls, acquisitions, releases and
resource-producing cuts). It uses longest weighted path priority, where the
target supplies each operation's latency. Ready nodes are chosen deterministically
by priority and source order. The backend may adjust that order, after which
dependency validation runs again. Selection produces target instruction
strings; backend allocation computes last uses in scheduled order and reuses
virtual local slots. Incoming continuation arguments use parallel staging
temporaries before assignment, including self-loops and swaps.

Integer values in both generated targets wrap modulo 2^32. Hosts must pass
valid scalar values (bool must be 0 or 1) and external callees must return
values in the declared domain. The interpreter checks bool results, while
generated code normalizes them. On valid-domain inputs the two agree.

Serialization version 1 is textual and checked before use. `parse` and
`deserialize` verify after parsing; `serialize` verifies before writing.
Serialization normalizes layout and removes comments, but retains literal
spellings such as leading zeroes, so it is not a unique representation of
semantically equivalent programs. Re-serializing parsed serialized text is
stable for inputs within the parser limit.

Parsing and serialization both reject text larger than 8 MiB. The parser
counts bytes actually present, including comments and line endings, and does
not consume bytes beyond the limit. The limit applies to text size; it does
not cap total parser or verifier allocations. Serialization can reject a
valid program if its formatted text exceeds the limit. A stream left in a failed
state without EOF is rejected even if the bytes read form a complete program.
Incomplete joins, unsupported
operations, unknown names and invalid literals are rejected. No parsing or
scripting API is a security sandbox. Foreign symbols and native libraries are
trusted executable code.

The evaluator verifies its program first. Its first join receives the supplied
arguments; every join entry and every cut consumes one unit of fuel, while a
transfer consumes no additional unit. Calls share that fuel and have a
maximum active depth of 512, counting the initial function. Each join checks
argument arity and bool values (0 or 1). External calls require a supplied
callback; their bool results are checked. Operand values for a transfer are
collected before rebinding the destination parameters.

Optimization is transactional: transformation callbacks receive a copy and
the result is verified before it replaces the original. The built-in
optimizer folds known primitives, propagates constants, simplifies branches
and removes unused pure cuts. Type preservation alone cannot certify semantic
equivalence of arbitrary client rewrite callbacks.
