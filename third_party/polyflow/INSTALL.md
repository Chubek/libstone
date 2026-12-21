# Installation

Polyflow requires Linux and a C++20 compiler and standard library. The library
is header-only; the monitor is a separate executable.

## Build and install

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build --prefix "$HOME/.local"
```

This installs headers under `include/polyflow/`, including their vendored
dependencies, and `bin/polyflow-monitor`.

## Use in a project

For an installed copy:

```cmake
find_package(Polyflow CONFIG REQUIRED)
target_link_libraries(your_target PRIVATE Polyflow::polyflow)
```

For a checkout, use `add_subdirectory(path/to/Polyflow)` instead of
`find_package()` and link the same target. In either case, include
`"Polyflow.hpp"` or `"Polyexec.hpp"`. You can also use the checkout without CMake:

```sh
c++ -std=c++20 -I/path/to/Polyflow your_app.cpp -pthread -o your_app
```

Keep the `third_party/` directory alongside the library headers.
