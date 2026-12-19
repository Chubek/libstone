# Authoring Firestone programs in MuLL

Use the immutable `FS` global directly. It is available in both the interpreter
and x86-64 programs, including inside imported packages. Member names are
case-sensitive. Firestone operations have no entries in the `G` package registry.

```mull
val F <- FS:Front;
val tree <- F:Mul(F:Add(F:Int(20), F:Int(1)), F:Int(2));
return [F:Errors(tree), F:Infer(tree), FS:VM:Run(tree)];
```

This returns `[[], Int, 42]`. Use `FS:VM:Disassemble(tree)` to inspect the
constant pool and stack instructions before execution. The
[runnable example](../../examples/Firestone.mull) and
[coverage program](../../cli/firestone.mull) use the same public interface.

## Native authoring libraries

- `FS:Front:Node(kind, text, children)` assembles an AST as
  `[kind, text, child1, ...]`. Use `Int(value)`, `Add(a,b)`, `Sub(a,b)`,
  `Mul(a,b)` and `Equal(a,b)` for common nodes. `Infer(tree)` verifies the
  program and returns its root type or throws. `Serialize(tree)` produces
  Firestone LF1 bytes. Use `Errors(tree)` to collect semantic diagnostics.
- `FS:Rewrite:Term(op, children)` builds a first-order term. Leaves are
  atoms. `Apply(term, pattern, replacement)` performs one root match and
  substitution. Named variables begin with `?`. A mismatch returns nil.
  Invalid rules and oversized substitutions throw.
- `FS:VM:Run(tree)` and `Disassemble(tree)` compile closed integer expressions
  with `int`, `add`, `sub`, and `mul` to a verified Firestone stack module.
  The compiler accepts at most 4096 AST nodes and depth 128. Arithmetic
  uses checked signed 64-bit operations. Other AST kinds can be analyzed
  with Front but are outside this compiler's expression subset.

```mull
val R <- FS:Rewrite;
val term <- R:Term("add", ["x", 0]);
return R:Apply(term, ["add", "?value", 0], "?value");  # x
```

## Header bindings

The CLI includes these even with `--no-stdlib`. That flag skips the external
authoring helpers above and the five general native packages. See the
[primitive contracts](../../../../docs/NativeDSL.md) for operand shapes
and limits. MuLL uses lists in place of quoted S-expression lists.

| Module | Operations |
|---|---|
| `FS:BigNum` | `GCD(a,b)`, `LCM(a,b)` |
| `FS:Compute` | `Groups(global,local)` |
| `FS:Concurrency` | `TryBatch(capacity,items)` |
| `FS:CPS` | `SameSignature(widths1,widths2)` |
| `FS:DSL` | `Parse(text)`, `Dump(value)` for S-expression data |
| `FS:EqSat` | `Cheapest(a,b)` assumes equivalent terms |
| `FS:Front` | `Errors(tree)` |
| `FS:Gfx` | `FrameBytes(width,height,stride)` |
| `FS:Intrin` | `Supported(isa)` |
| `FS:IR` | `Topological(count,edges)` |
| `FS:ISched` | `Earliest(count,edges)` |
| `FS:ISel` | `Uses(inputRows)` |
| `FS:LR` | `Accepts(ebnf,tokens)` |
| `FS:Memory` | `Align(bytes,alignment)` |
| `FS:Meta` | `Expand(definitions,tokens)` |
| `FS:Object` | `MRO(definitions,name)` |
| `FS:RegAlloc` | `Intersection(a,b,c,d)` |
| `FS:Rewrite` | `Subterm(term,path)` |
| `FS:Sema` | `Scope(scopes,name)` |
| `FS:Synth` | `Productive(holes)` |
| `FS:TRS` | `Replace(text,lhs,rhs,steps)` |
| `FS:Type` | `ArrayBytes(bits,count)` |
| `FS:VM` | `Integer(op,a,b,bits)` |

The bridge accepts strings, booleans, safe integers and nested lists. Shared
sublists count once per occurrence toward the conversion budget. Use decimal
strings for integers outside ±9007199254740991 with BigNum, VM integer
operands or Front:Int. Large integer results return as decimal strings.
Unquoted syntax atoms that spell booleans or safe decimal integers become
MuLL booleans or numbers. Firestone term operators are textual, so those
spellings also normalize when terms return from the rewriting APIs.

## Embedding

Link `Firestone::native_dsl` or define `LIBDSL_FIRESTONE=1` consistently
with the Firestone header tree present. A standalone copy of `LibDSL.hpp`
without this option retains the original minimal runtime.

```cpp
#include <LibDSL.hpp>
#include <mull/native/firestone/Native.hpp>

mull::Runtime vm;
mull::stdlib::installFirestone(vm);
auto answer = vm.run("return FS:VM:Run(FS:Front:Int(42));");
```

Call either `installFirestone` or the aggregate `mull::stdlib::install`
before importing packages. Hosts can use `vm.extendFirestone` to add
module members. A duplicate rejects the whole update. Each runtime owns
its own bindings. Native callbacks run outside interpreter step limits,
so expose these operations only to trusted programs.
