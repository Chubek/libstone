# Embedding API

## C++17

```cpp
#include <machina/machina.hpp>
#include <iostream>

int main() {
    auto project = machina::Project::load("examples/calc/project.mvm");
    auto program = project.compile("2 + 3 * 4");
    auto verification = machina::verify(project.machine, program);

    machina::Runtime r(project.machine);
    machina::interpret(project.machine, program, r, 2);
    machina::Jit native(project.machine, program);
    native.run(r, 100);

    std::cout << r.describe() << '\n';
    return r.state().status == machina::Status::Halted ? 0 : 1;
}
```

```sh
c++ -std=c++17 -Iinclude example.cpp build/libmachina.a -ldl -o example
./example
```

Use Grammar::parse, Machine::parse and Lowering::parse to construct projects
in memory instead of loading a manifest. Lowering::validate checks all declared
lowering bodies against the machine and grammar. VerifyReport gives exact
reachable entry stack heights and maximum reachable stack use. Program
serialization and assembly functions allow external frontends to construct
bytecode without relying on the PEG parser. Jit::generate exports specialized
native C++ for another build system.

The Runtime class owns its backing stack, slots and memory. It is not movable
or copyable, and is intentionally not designed for simultaneous use across
threads. The interpreter and native code check that the runtime's machine
fingerprint matches. Use a new Runtime per independent program run.
Jit is movable and owns its native library; keep it alive as long as it is
executing. Run calls require exclusive access to the state. Separate independent
runtimes can use a common Jit instance in serial or independently.

## Stable C ABI, version 1

Use the C99 header `include/machina/machina.h`. The library can be linked
statically using the C++ linker or dynamically using libmachina.so.

```c
#include <machina/machina.h>
#include <stdio.h>
int main(void) {
    machina_project *p = machina_project_open("examples/calc/project.mvm");
    if (!p) { puts(machina_last_error()); return 1; }
    machina_program *b = machina_compile(p, "2+3*4");
    machina_project_close(p);
    if (!b) { puts(machina_last_error()); return 1; }
    machina_execution *x = machina_execution_new(b);
    machina_program_free(b);
    if (!x) { puts(machina_last_error()); return 1; }
    int rc = machina_execution_run(x, MACHINA_OPTIMIZED, 100);
    machina_snapshot s;
    if (rc || machina_execution_snapshot(x, &s)) {
        puts(machina_last_error()); machina_execution_free(x); return 1;
    }
    printf("result=%llu\n", (unsigned long long)s.result);
    machina_execution_free(x);
    return s.status == MACHINA_HALTED ? 0 : 1;
}
```

```sh
cc -std=c99 -Iinclude -c example.c -o example.o
c++ example.o build/libmachina.a -ldl -o example
./example
```

All allocating calls return NULL on host failures. Other fallible calls return
-1 on host failures; successful execution returns zero, including traps or
budget yields. Inspect a snapshot to distinguish these outcomes. Errors are
thread-local; copy text before calling another fallible API operation. The
opaque program retains its machine and policy; an execution retains the program,
so the original project and program handles can safely be freed after creation.
The same execution handle can run multiple fuel quanta in different tiers.
The baseline and optimized native modules are cached per execution handle.

The C ABI is an embedding boundary, not a native plugin discovery or dynamic
extension framework. Build external consumers using the supplied public header.
