# SysML: design and implementation plan

SysML is the worked language of the Grand Tutorial. It is an ML-family,
expression-oriented language for systems programming. The tutorial
implements it in portable C11 and shows both an interpreter and a
native-code path. This document is the contract shared by the tutorial
workers; chapter prose may explain alternatives, but executable examples
must follow this contract unless a chapter explicitly labels a variant.

## Source language

The surface syntax is deliberately small. Comments are `//` to end of line
and `/* ... */` for blocks. A program is a sequence of declarations.

```
type Option = None | Some(int);

extern fn putchar(c: int) -> int;

fn fact(n: int) -> int =
  if n <= 1 then 1 else n * fact(n - 1);

fn main() -> int = {
  let x = fact(5);
  print_int(x);
  let p = alloc(8);
  store(p, x);
  print_int(load(p));
  free(p);
  0
};
```

Declarations:

```
type Name = Ctor(Type, ...) | Ctor | ... ;
extern fn name(type, ...) -> type;
fn name(param: type, ...) -> type = expr;
```

The last `;` on a declaration is conventional. Type annotations on
parameters and results may be omitted; inference is Hindley--Milner with
let-polymorphism. Constructors are curried only in the sense that
`Some(3)` is an application of a constructor to one argument.

Expressions:

- integer literals are signed 64-bit; `true`, `false`, `()`, strings;
- variables and qualified names (`.` is reserved for future modules);
- unary `-` and `!`;
- binary `+ - * / % == != < <= > >= && ||`;
- `let name = expr; expr` and `let name: type = expr; expr`;
- blocks `{ expr; ...; expr }`;
- `if expr then expr else expr`;
- anonymous functions `fn (x: type, ...) => expr`;
- calls `f(a, ...)`, tuples `(a, b)`, unit `()`;
- constructor values and calls such as `None` and `Some(3)`;
- `match expr with | Ctor(x, ...) => expr | Ctor => expr ... end`;
- `while expr do { ... }` returning unit;
- primitives `alloc(bytes: int) -> ptr`, `load(ptr: ptr) -> int`,
  `store(ptr: ptr, value: int) -> unit`, `free(ptr: ptr) -> unit`,
  `print_int(int) -> unit`, `print_string(string) -> unit`,
  `putchar(int) -> int`, `read_byte() -> int`.

There is no implicit garbage collector in the reference implementation.
The runtime owns allocations until `free`; a chapter may discuss a region
or reference-counting extension, but must not silently claim it is the
implementation.

## Static semantics

Types are `int`, `bool`, `unit`, `string`, `ptr`, function types,
tuple types, named type constructors, and unification variables.
Inference uses Algorithm W with levels or ranks; generalization occurs at
`let` and at top-level `fn` declarations. Recursive functions are typed by
binding their name monomorphically in their own body before generalizing
the declaration. Pattern matching is checked for constructor arity and
result-type agreement; exhaustiveness is reported as a diagnostic, not an
unsound rejection.

The checker must report source line and column. A failed unification is a
diagnostic, never a runtime trap.

## Runtime and compiler

The reference pipeline is:

```
source -> lexer -> parser/AST -> type checker -> tree-walking evaluator
                                      \-> bytecode compiler -> stack VM
                                      \-> C emitter -> host C compiler
```

The tree-walking evaluator is the executable specification. The bytecode
VM and C emitter implement the same observable semantics for the subset
they accept. A feature rejected by a backend must produce a clear
"unsupported in this backend" diagnostic, not different behavior.

Current reference status: the frontend, Hindley--Milner checker,
tree-walking evaluator, memory primitives, and CLI are implemented and
tested. The bytecode VM, C emitter, module loader, and self-hosting path
are specified in the tutorial but are not complete backends in this
repository. The capstone
status table is authoritative when prose and implementation differ.

Runtime values are tagged:

```
INT, BOOL, UNIT, STRING, PTR, CLOSURE, TUPLE, CONSTRUCTOR
```

Closures capture an environment; pointers are host addresses returned by
`alloc`. `load` and `store` operate on an eight-byte cell for the tutorial;
a production language would carry size and provenance metadata.

## Repository layout and ownership

```
sysml/
  DESIGN.md                 this contract
  README.md                 tutorial/code entry point
  Makefile                  builds into ../build/sysml
  include/sysml.h           shared declarations (W1 owns, others may extend only by agreement)
  src/arena.c               arena and diagnostics (W1)
  src/lexer.c               tokens and lexer (W1)
  src/ast.c                 AST constructors, dump, free (W1)
  src/parser.c              recursive-descent/Pratt parser (W1)
  src/types.c               type representation and unification (W2)
  src/typecheck.c           Algorithm W and declaration checking (W2)
  src/eval.c                tree-walking evaluator (W3)
  src/bytecode.c            bytecode compiler (W3)
  src/vm.c                  stack VM (W3)
  src/runtime.c             values, closures, heap, builtins (W4)
  src/codegen.c             C99 emitter (W4)
  src/module.c              import/export subset (W5)
  src/ffi.c                 foreign declarations and host shims (W5)
  src/opt.c                 tutorial optimization passes (W5)
  src/main.c                CLI (W6)
  chapters/chapter-450.ltx ... chapter-479.ltx
  examples/*.sysml
  tests/*.sysml and test runner
```

Workers write only their assigned files. Shared headers are expanded by
the parent after the frontend is stable. Chapters live under
`sysml/chapters/`; the root TOC `tome-sysml.ltx` is owned by the parent.

## Chapter sequence

1. 450 The SysML Design Contract
2. 451 A Guided Tour of a SysML Program
3. 452 Lexical Structure and Tokens
4. 453 Parsing Expressions and Declarations
5. 454 Names, Environments, and Scope
6. 455 Hindley--Milner Type Inference
7. 456 Primitive Types and Systems Operations
8. 457 Algebraic Data Types and Pattern Matching
9. 458 Semantic Analysis and Diagnostics
10. 459 A Core Intermediate Representation
11. 460 Closure Conversion and Environments
12. 461 Memory, Pointers, and Allocation
13. 462 Bytecode and the Stack Machine
14. 463 Lowering to Bytecode
15. 464 The VM Dispatch Loop
16. 465 Runtime Values and Representation
17. 466 Calling Conventions and the C ABI
18. 467 Emitting C for Expressions
19. 468 Emitting Control Flow and Functions
20. 469 Modules, Interfaces, and Separate Compilation
21. 470 Foreign Functions and Host Boundaries
22. 471 Errors, Panics, and Recovery
23. 472 Concurrency and Runtime Boundaries
24. 473 Optimization Passes for SysML
25. 474 Testing and Differential Execution
26. 475 Debugging, Tracing, and Diagnostics
27. 476 The Command-Line Toolchain
28. 477 Bootstrapping and the Self-Hosting Path
29. 478 A Systems Case Study
30. 479 Capstone: Build, Test, and Ship SysML

## Build and test

```
cd sysml
make            # ../build/sysml/sysml
make test       # interpreter and VM differential tests
make clean
```

Every code listing in a chapter should be traceable to a file under
`sysml/src`, `sysml/examples`, or `sysml/tests`, or be explicitly marked
as a proposed extension.
