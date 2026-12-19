# C and MuLL

A C99 program can host the MuLL interpreter using [mull.h](mull.h) and
the `mull_c` shared library. The C++20 interpreter stays inside the library.
The [complete example](example.c) calls a MuLL closure from C, passes a
number to a C callback with user data, and prints 42.

## Build and install

Run these commands from the repository root to build just the C interface.

```sh
cmake -S firestone/libdsl/mull/capi -B build/mull-c -DBUILD_TESTING=ON
cmake --build build/mull-c
ctest --test-dir build/mull-c --output-on-failure
cmake --install build/mull-c --prefix "$PWD/build/mull-install"
```

The full MuLL build also includes this library. A C-only consumer can use
the installation prefix in `CMAKE_PREFIX_PATH` with the following CMake file.

```cmake
cmake_minimum_required(VERSION 3.20)
project(host LANGUAGES C)
find_package(MuLLC CONFIG REQUIRED)
add_executable(host example.c)
target_link_libraries(host PRIVATE MuLL::c)
```

For a direct Linux build against the standalone build tree, use

```sh
cc -std=c99 firestone/libdsl/mull/capi/example.c -Lbuild/mull-c \
  -Wl,-rpath,"$PWD/build/mull-c" -lmull -o build/host
./build/host
```

## Calling in both directions

1. Create a VM with `mull_new()`. It has its own globals, Firestone bindings
   and native standard libraries. Package search starts empty. Use
   `mull_add_path(vm, path)` for each trusted root containing package folders.
2. Wrap C callbacks with `mull_function`. Bind them directly with `mull_define`
   or group them in a record. The example defines a record named `C` and
   calls `C:Scale(x)`. The host chooses the name. `FS:` stays dedicated to
   Firestone, and `G:` supplies the usual MuLL services.
3. Use `mull_eval` for length-delimited source or `mull_eval_file` for a file.
   The optional source label appears in diagnostics. Top-level definitions
   persist across evaluations. `mull_get` retrieves a binding.
4. Call any function handle with `mull_call`. C callbacks can use this to
   invoke a MuLL function argument. Nested calls share the current execution
   budget. Starting a new evaluation inside a callback fails.
5. Release individual handles with `mull_release` or destroy the VM and all
   its values with `mull_free`. Use a VM from one thread at a time.

## Values and ownership

- Every successful value operation returns a nonzero, VM-local handle,
  including MuLL nil. Zero signals an error. Status functions return 1 for
  success and 0 for failure. `mull_type` returns `MULL_INVALID` on error.
  Read `mull_error(vm)` immediately after failure. The VM owns this diagnostic
  (up to 2047 bytes), which the next operation may overwrite. No C++ exception
  crosses the API boundary.
- Strings and record keys may contain embedded NUL bytes. Use the lengths
  supplied to and returned by the API. `mull_as_string` borrows bytes until
  its handle expires. Numbers are finite doubles. Accessors check exact types.
- Lists and records are immutable. Constructors copy the argument values,
  so source handles may be released independently. `mull_at`, `mull_member`
  and `mull_key` return new handles. Indices start at zero and record keys
  enumerate in sorted order. Empty arrays may use a null pointer.
- A callback borrows its arguments. All handles it creates expire on return,
  including handles created by nested calls. Return any live handle to copy
  its value back to MuLL. Return `mull_fail(vm, "message")` for an application
  error or zero to propagate a failed API call. Keep user data alive while
  the callback is reachable. Never destroy the VM, throw or use `longjmp`
  across a callback.
- Native code runs with host privileges and outside interpreter step limits.
  Only install trusted callbacks. The [CLI linker interface](../cli/README.md#packages-versus-native-libraries)
  remains available for direct numeric C symbols in x86-64 programs.
