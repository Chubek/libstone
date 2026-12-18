# Embedding Paskalin

## C++20

```cpp
#include <paskalin.hpp>
#include <iostream>

int main() {
    auto p = pask::Program::parse(R"(
        graph Main {
            input n : integer;
            square : mul;
            { n, n } -> square;
            output answer : integer;
            square -> answer;
        }
    )");
    p.verify();
    auto result = p.run("Main", {{"n", 12}});
    std::cout << result.at("answer").show() << '\n';
}
```

Build with `c++ -std=c++20 -Iinclude main.cpp libpaskalin.a -lgmpxx -lgmp -pthread`. The result is 144. Parse accepts text and load accepts either text or a binary string. To read a PBC file use binary mode and preserve embedded zero bytes. Exceptions carry diagnostics. Verify after changing any declarations. Do not mutate a program during execution.

## Host operations

Register a fresh operation name between parsing and verification.

```cpp
p.extensions["twice"] = {
    {"arg"}, {"answer"},
    [](const pask::Node&, const pask::Args& args) -> pask::Results {
        mpz_class answer = args.at(0).integer() * 2;
        return {{"answer", answer}};
    }
};
```

Use `d : twice; n -> d.arg; d.answer -> answer;` in a graph. The three fields are ordered input names, ordered output names and callback. Return a result for each declared output. Callbacks may run concurrently. Protect shared state and put explicit state dependencies between operations whose order matters. Re-register callbacks after loading a serialized graph.

Options::observe receives graph name, node, inputs and outputs after each scheduled attempt. The runtime serializes observation callbacks. Set Options::workers to choose concurrency and Options::output to demand one named result.

## C99 ABI

See tests/embed.c for a complete client. The ABI in include/paskalin.h exposes an opaque verified program. pask_load accepts bytes and length. pask_run accepts an optional graph name and a Paskalin record literal with unquoted keys. Its return value is an allocated record literal. Check NULL before using it. Call pask_release on each result, then pask_free on the program. The thread-local pask_error message is owned by the library.

```sh
cc -std=c99 -Iinclude -c tests/embed.c -o embed.o
c++ embed.o libpaskalin.a -lgmpxx -lgmp -pthread -o embed
./embed
```
