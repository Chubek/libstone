# Paskalin

Paskalin is a C++20 interpreter for a typed, DOT-like graph language. Each graph describes an acyclic network of operations. Loops and recursive calls create additional activations. Independent nodes in a level can execute concurrently.

## Build and try it

On Debian or Ubuntu install g++, make and libgmp-dev. On Arch Linux install base-devel and gmp. Graphviz is optional. The tested platform is x86-64 Linux, GCC 14. The shell tests use POSIX sh and mktemp.

```sh
make -j4
make test
./pask run examples/squares.pask --x 10 --y 4
./pask run examples/factorial.pask --n 30
./pask run examples/series.pask --xs '[1,2,3]'
./pask run examples/gradient.pask --weights '[1,2,3]'
```

The first command after the tests prints `result=84`. The summation example prints `result=14` and `prefixes=[0,1,5]`. The gradient is `result=[2,4,6]`.

To install the CLI, static library and headers under your home directory, run `make install PREFIX="$HOME/.local"`. Run `make clean` to remove build products.

## A first graph

```dot
graph Main {
    input x : i64;
    input y : i64;
    sum : add;
    diff : sub;
    prod : mul;
    { x, y } -> sum;
    { x, y } -> diff;
    { sum, diff } -> prod;
    output result : i64;
    prod -> result;
}
```

For x = 10 and y = 4, the first two nodes can produce 14 and 6 concurrently. The product consumes both values exactly once. Set `--workers 2 --trace` to observe execution.

## Terminal workflow

```sh
./pask check examples/recursive.pask
./pask run examples/recursive.pask --n 6 --trace
./pask run examples/series.pask --output prefixes xs='[2,3,4]'
./pask run examples/series.pask --graph Square x=12
./pask dump examples/polynomial.pask
./pask dot examples/polynomial.pask | dot -Tsvg > polynomial.svg
./pask optimize examples/rewrite.pask
./pask compile examples/squares.pask -o squares.pbc
./pask run squares.pbc x=10 y=4
./pask compile examples/squares.pask -o - | ./pask run - x=10 y=4
./pask build examples/squares.pask -o squares
./squares x=10 y=4
./pask debug examples/squares.pask x=10 y=4
```

The entry is Main if present, otherwise the final graph. Set `--graph NAME` to override it. Use `--output NAME` to demand a single result plus all final state tokens. Use `-O` to optimize before another command. The default budget of one million counts activations, node attempts and loop steps. Override it with `--steps N`.

Use `-` as the input file to read source or PBC from stdin, and `-o -` to write the result to stdout. Use a file when the graph needs stdin for a `read` operation. The `debug` command requires an input file, and `build` writes to an executable path.

The debugger pauses **after** each node. Enter `s` to step, `c` to continue, `break DifferenceOfSquares.prod` to continue to that node, `nodes` for the latest observed values, `p DifferenceOfSquares.sum` to inspect one, and `q` to stop. The debugger and graph input both use stdin.

## What's in this distribution

- [Language and operation reference](docs/language.md) covers syntax, types, port order and semantics.
- [Implementation and scope](docs/machine.md) describes the runtime, optimizer, serialization and limitations.
- [Embedding](docs/embedding.md) covers C++, custom operators and the C ABI.
- [Examples](examples/) contains 14 programs. [CLI tests](tests/check.sh) give complete arguments and expected values.
- [C++ tests](tests/api.cpp) include negative cases, parallel comparisons and bytecode truncation checks. [Numeric tests](tests/numeric.cpp) cover tensor contractions. The [C embedding test](tests/embed.c) is a complete C client.

This distribution implements the standalone CPU machine. It uses a level scheduler, a reference tensor implementation and forward-mode differentiation. The proposed GPU, JIT, libstone integrations and full symbolic rewrite language are outside this release. The Linux build command embeds PBC in an executable linked to the interpreter. It does not lower graph operations to native instructions.

Use trusted graphs and bytecode. The interpreter provides execution limits, but no sandbox or comprehensive memory quota. In particular a single large integer, tensor or contraction can cost far more than one scheduler step.
