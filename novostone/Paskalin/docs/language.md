# Paskalin Graph Language

A file contains named graphs, record or variant declarations and optional rewrite rules. Names are case-sensitive. Use ASCII identifiers and decimal literals. The lexer accepts line comments introduced by // or # and block comments delimited by /* and */. Terminate statements with a semicolon. Reserve dollar signs for generated symbols.

## Edges and ports

```dot
graph Main {
    input x : i64;
    input y : i64;
    q [op=divmod, type=i64];
    x -> q.numerator;
    y -> q.denominator;
    output whole : i64;
    output rest : i64;
    q.quotient -> whole;
    q.remainder -> rest;
}
```

- A declaration such as `n : add<i32>;` is shorthand for `n [op=add,type=i32];`.
- An unqualified destination takes the first unoccupied input in declaration order. A bare source must have a single output. Ordinary results are named `value`.
- `{ a, b } -> c;` binds operands in order. `x -> { a, b };` shares a value. Equal-sized groups on both sides connect pairwise. Chaining joins adjacent groups.
- Literals on edges become constant nodes. Examples include `42`, `-1.25`, `2/3`, `true`, `"Hi\\n"`, `[1,2,3]`, nested arrays and `@Square`. A named constant can use `k : const<i32> [value=10];`.
- Declare graph ports at the top level. A named `subgraph Group { ... }` scopes internal nodes. Use `Group.node` outside that scope. See polynomial.pask.
- Defaults use `node [priority=2];` or `edge [trace=true];`. A larger priority puts a node earlier in its ready level. Tracing an edge traces its producing node. The CLI recognizes `graph [workers=4];`. Additional attributes can be read by C++ operators.
- State inputs default to token zero. Use `--x -4`, `x=-4`, `xs='[1,2]'` or `state='{n:3,acc:1}'` on the command line. Quote graph strings when they contain shell metacharacters.

## Values and types

| Family | Examples and rules |
|---|---|
| Integers | i8, u8, i16, u16, i32, u32, i64, u64, i128, u128, isize, usize. Range checked at typed boundaries. |
| Exact values | integer, nat and rational use GMP. nat rejects negative values. Rational literals require a nonzero denominator. |
| Floating point | f32 rounds at typed conversion. f64 uses double. Internal math and tangents use double. |
| Other scalars | bool, string, bytes and char. The last two use string storage. |
| Collections | vector&lt;i64&gt;, array&lt;f32,4&gt;, matrix&lt;f64,2,3&gt;, tensor&lt;f32,[B,I]&gt;. Element types can themselves be collections or records. A repeated symbolic extent must agree in the same activation, including in nested collections. |
| Structured values | record names, variant names, graph(T) -> T, ptr, state&lt;Heap&gt;, state&lt;Stdout&gt;. |
| Generic graphs | See Add in series.pask. Scalar parameters support Numeric and Integer constraints. Repeated scalar parameters unify by runtime value kind. |

Use explicit casts when changing numeric families. Untyped integer literals are arbitrary precision. An explicit node type controls result conversion. Untyped arithmetic generally follows its left operand, promoting floating and rational inputs. Generic values do not retain the bit width of an integer. A one-letter parameter T may be unconstrained.

## Scalar operations

Unless specified, unary operations take `value`, binary operations take `lhs, rhs`. Arithmetic is elementwise for arrays, pairing equal lengths or applying a scalar to every element.

| Operations | Behavior |
|---|---|
| add sub mul div mod rem min max pow | Integer division truncates toward zero. rem follows truncation, mod follows floor division. Exact integer powers require a nonnegative exponent up to one million. |
| divmod | Takes numerator and denominator. Produces quotient and remainder. |
| neg abs sqrt exp log sin cos tanh sigmoid relu | Unary functions. sqrt and log validate their real domains. |
| fma | Takes a, b, c. Uses fused multiply-add for floating results. |
| and or xor not | Boolean logic or integer bit operations. |
| shl lshr ashr rotl rotr clz ctz popcnt bswap bitrev | Supply an explicit fixed width for bit operations. The default bit window is 64 bits. Shift counts must be smaller than the width. |
| eq ne lt le gt ge cmp isnan isinf | Comparisons and floating classifications. cmp returns −1, 0 or 1. |
| identity cast bitcast | Forward or convert. Bit reinterpretation supports the u32/f32 and u64/f64 pairs. |
| assert trap discard | Assert a boolean, fail unconditionally or consume a value and return true. A trap has zero inputs. Use message for diagnostic text. |

### Routing

- `select(cond, then, else)` evaluates both alternatives.
- `switch(cond, value)` emits the value on true or false and marks the opposite port absent.
- `guard(cond, value)` emits an absent value when false.
- `merge(a, b)` forwards the sole present input. Two active paths fail. Two inactive paths propagate absence.
- Ordinary nodes skip execution when a required input is absent. A mandatory graph result must be present. Connect branch-specific work directly to the routed data, including any branch-specific effect. An independent trap upstream of a guard can still run.

See branch.pask for safe division and recursive.pask for a guarded base case.

### Records and variants

```dot
record Pair { left : i64; right : i64; }
variant Number { Int(i64); Real(f64); }
```

Use `pack<Pair>` with named or ordered fields. Select fields on an edge with `pair.left`. An `unpack<Pair>` node emits each field on its own port. For variants use `tag<Number> [tag=Real]` followed by `match<Number>`. Match activates exactly one named port. Each alternative holds a single payload. The CLI represents records as `{left:1,right:2}` and variants as `{Real:3.5}`.

### Calls and collection operators

| Operation | Inputs and attributes |
|---|---|
| call | Set target=GraphName. Port names and order follow that graph. A fresh activation can call the same definition again. |
| apply | fn, arg. Invoke a unary graph reference or closure. |
| bind | fn, arg. Capture the first parameter of a binary graph reference. |
| compose | first, second. Apply first then second. |
| parallel | first, second. Construct a unary graph returning both results as a list in order. |
| iterate | init. Set graph=Step and count=N. |
| while | init. Set test=Continue and body=Step. The test must produce one boolean. |
| fix | init. Repeatedly call graph=Step until consecutive rendered values agree. |
| map filter | value. Set graph to a unary transformation or to a predicate returning `bool`. |
| zipwith | lhs, rhs. Set graph to a binary transformation on two equal-length lists. |
| reduce fold scan | value. Set graph to a binary function. Supply `initial` or `identity` for empty folds. `mode=inclusive` (the default) includes each update; `mode=exclusive` emits the accumulator before each update and requires a seed. |

Use the literal syntax for seeds, for example `initial=""` for a string or `initial={count:0,total:0}` for a record.

The reference backend executes combinators in order. It parallelizes independent root-level nodes. Use `fix` with total, deterministic steps whose rendered values distinguish successive states.

### Sequences, tensors and differentiation

| Operation | Inputs and attributes |
|---|---|
| length, flatten, sum, norm | Sequence length, row-major flattening, total, Euclidean norm. |
| extract, insert | Set index or field. insert takes value and item, returning an updated copy. |
| slice | value, start, count. Bounds checked. |
| concat, gather | Two sequences. Gather takes source and indices. |
| scatter | value, indices, items. Later assignments win. |
| reshape, transpose | Set shape=[2,3] for reshape. Transpose accepts a rectangular matrix. |
| dot, outer, matmul, gemv | Vector inner/outer product, matrix product and matrix-vector product. |
| gemm | A, B, C. Computes alpha times AB plus beta times C. Both factors default to one. C can be a scalar or a matrix with the shape of AB. |
| einsum, contract | Two numeric operands and an expression such as `expr="ij,kj->ik"`. Use single-letter indices and an empty index group for a scalar. Whitespace is ignored. |
| broadcast_add | Adds a bias vector to each matrix row. |
| conv | Image and kernel. Valid two-dimensional cross-correlation with stride=1 by default. |
| pool | Matrix. Square window=2 and stride=1 by default. Set mode=max or mode=avg. |
| softmax | A nonempty vector with maximum subtraction for stability. |
| grad | Ports from graph=Loss. Set wrt to the floating input name. The target must yield a scalar floating result. |

Contractions require rectangular operands and matching extents for repeated indices. Reducing a zero-length axis yields zero. When an empty axis hides a later extent, the same index must occur elsewhere with a known extent.

Differentiation uses a forward tangent for one coordinate per invocation. Supported smooth paths include arithmetic, exp, log, sin, cos, tanh, sigmoid, sqrt, dot and matrix products. Restrict differentiated graphs to pure, differentiable operations. Comparisons, bit reinterpretation, rounding, integer conversions and external operators do not provide general derivatives. At a ReLU zero the implementation selects zero.

### Effects

Heap handles index a per-run allocation table. Memory reads fail after free or before initialization. All memory operators consume a state token and produce an updated state. See memory.pask.

| Operation | Inputs | Outputs |
|---|---|---|
| alloc | state, count | state, ptr |
| load | state, ptr | state, value |
| store | state, ptr, value | state |
| free | state, ptr | state |
| copy | state, dst, src, count | state |
| fill | state, ptr, value, count | state |
| read | state | state, value |
| write | state, data | state |

Use offset=N for load or store. The read and write operations use standard input and output. A final state output keeps effects live. Borrow forwards a handle. Freeze and thaw forward an immutable value. The reference implementation has no borrow checker.
