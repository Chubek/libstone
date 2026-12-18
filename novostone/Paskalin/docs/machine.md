# Runtime and implementation scope

## Pipeline

1. The lexer and parser in src/parser.cpp build graphs, expand literal nodes and preserve wire declarations. Generated names use a dollar prefix.
2. Program::verify in src/verify.cpp binds ordered and named ports. It rejects undefined sources, duplicate or missing producers and cycles, even in unused parts of a graph. Kahn's algorithm constructs dependency levels. Qualified names and output paths are separated internally by byte 0x1f.
3. Static propagation checks scalar families, some generic constraints and call interfaces. Runtime checks handle value ranges, symbolic extents, record contents, shape compatibility and dynamic graph applications. The public Graph structure includes inferred types and the schedule.
4. The runtime starts with the requested results plus final state outputs, then walks backwards to mark dependencies. Every graph activation has an independent environment. Nodes in a level read a frozen environment and publish after all workers join. A shared atomic cursor distributes ready nodes. The first failing node in schedule order reports its graph, name and line.
5. The root graph can use up to 128 workers. Nested activations execute serially on their caller's thread. The default call depth limit is 128. Use the C++ Options object to change it, keeping platform stack size in mind. The graph remains immutable while executing.

## Optimization

Run `./pask optimize examples/rewrite.pask`. The output graph connects x straight to y. The rule is preserved for subsequent passes.

The optimizer supports structural patterns over ordered operands, constants, repeated captures and wildcard nodes declared with the any operation. The optional predicates are integral, numeric and floating. A replace clause redirects the root to one captured subexpression. Match operands in declaration order. The root must be a supported pure arithmetic, comparison or identity operation. Rules apply in declaration order in a forward sweep. The rule author is responsible for preserving values, overflow and failure behavior.

The same sweep shares identical unannotated arithmetic nodes with identical ordered input wires. A later pass evaluates eligible exact constant expressions, preserving potential errors for runtime. Dead nodes are removed and the graph is verified again. Optimization reconstructs wires and may discard edge hints. Text dumping flattens subgraph names, expands literals and emits explicit ports. It is a canonical listing for execution and loses comments and some metadata.

## Binary layout

PBC1 begins with four ASCII magic bytes. Unsigned 32-bit integers are little endian. Strings use a byte length followed by raw bytes. Tables use an element count. A port list contains strings and an attribute map contains string pairs.

The payload stores entry name, rewrite rules, variant names, type declarations and graphs in that order. Each graph contains its name, input and output lists, types, attributes, node table and edges. A node stores its name, operation, type, attributes and source line. An edge stores both endpoint strings and attributes. src/io.cpp is the format definition. PBC excludes host callbacks and schedule caches. Loading reconstructs the declarations. Verify before running.

## Boundaries of this implementation

- CPU interpreter and reference tensor kernels only. No GPU backend, native graph compiler, JIT, work stealing, distributed runtime, ArchTensor, TraceML or Cephyr integration. The separate Lucid IR and demand warehouse are outside this project.
- The Linux CLI build command invokes the system C++ compiler and links a PBC payload with libpaskalin.a. The executable needs the normal C++ and GMP runtime libraries. It no longer needs the source graph.
- The verifier combines static and dynamic checks. There is no complete polymorphic proof system, region alias analysis or static proof of exclusive branch activation. State wires have fan-out checks, while token values and numeric handles are ordinary in-process values. Use a single state chain for each mutable resource.
- Types use GMP integers and rationals, binary32 and binary64. No half, bfloat or quad floats. Nested arrays use value copies. There is no dedicated layout planner or zero-copy tensor transport.
- Custom operations are registered in the C++ host. Declarative operator bodies, dynamic plugin loading, raw system calls, networking and asynchronous message transports are outside the built-in set. Unsupported operations fail verification. Unrecognized metadata is generally retained without execution semantics.
- Optimizer rules can eliminate matched roots. They cannot synthesize arbitrary replacement subgraphs. There is no general fusion, loop unrolling or automatic vectorization pass. Differentiation evaluates tangents at runtime. There is no symbolic adjoint graph.
- The debugger observes completed nodes. It does not reorder the ready queue, inspect pending work or rewind effects. Errors stop an activation. Already committed I/O cannot be rolled back.

## Testing

Run `make test` from the root. The C++ suite exercises numerical operators, parallel execution over a grid, extensions, malformed graphs, budgets and truncated bytecode. The C test checks lifecycle and error reporting. The POSIX shell suite runs the examples from source, PBC, a text dump and optimized source. Graphviz validation runs when dot is installed.

For a separate sanitizer build on Linux with GCC, start with a clean tree.

```sh
make clean
SKIP_LINK=1 UBSAN_OPTIONS=halt_on_error=1 make -j3 test \
    CXXFLAGS='-O0 -g1 -fno-omit-frame-pointer -fsanitize=address,undefined -fno-pie -no-pie'
```

SKIP_LINK skips linking a standalone executable with a sanitizer-instrumented archive. The ordinary suite tests this step. If ptrace prevents LeakSanitizer from starting, ASAN_OPTIONS=detect_leaks=0 disables that pass.
