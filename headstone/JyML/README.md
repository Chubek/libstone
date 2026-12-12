# JyML

An ML-to-ECMAScript compiler under development. Read [AGENTS.md](AGENTS.md)
for the eight-stage implementation contract. Start from the libstone checkout
with a C++20 compiler, POSIX shell, make, Python 3.9+ and Node with ES modules.

```sh
cd headstone/JyML
make check
build/jymlc --check examples/answer.jyml
build/jymlc --emit-amir examples/answer.jyml
build/jymlc examples/answer.jyml -o build/answer.mjs
node --input-type=module -e 'import {answer} from "./build/answer.mjs"; console.log(answer)'
```

The bootstrap accepts ordered top-level let bindings, optional double
semicolons, earlier names, true/false, canonical unsigned decimal literals,
parentheses and binary + - * /. Division truncates toward zero. All bindings
are exported. The example prints 42n. Parenthesis nesting is capped at 256,
and the SDK also limits recursion. Without -o, output goes to stdout.

Amalgam8 compiles src/Parser.am8 into a header. src/host.cpp scans input
and reports parser reductions. scripts/jymlc.py constructs functional-v1
units and calls the checked JavaScript target. Generated files live in build/.
The launcher depends on the checkout. Functions, inference, document literals
and queries are planned in the stages below the bootstrap.
