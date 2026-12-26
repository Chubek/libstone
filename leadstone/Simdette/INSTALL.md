# Installation

Include `include/` on your C++20 compiler include path, or install all headers:

```sh
cmake -S . -B build -DSIMDETTE_BUILD_DOCS=OFF
cmake --install build --prefix "$HOME/.local"
```

An installed project can use:

```cmake
find_package(Simdette CONFIG REQUIRED)
target_link_libraries(my_target PRIVATE Simdette::simdette)
```

The exported interface does not force any ISA. Use your own compiler flags.
The installation automatically includes every header in the SDK.
