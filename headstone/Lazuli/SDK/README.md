# Lazuli C++ SDK

The header-only SDK lets a C++20 host expose native functions and source
directives to a Lazuli session. The host supplies the callbacks; Ruby can use
only the extensions the host registers.

## Run the example

From `headstone/Lazuli`, run `make check-sdk` to build and run
[`examples/host_extension.cpp`](examples/host_extension.cpp) with both header
layouts. It prints `Hello, Ruby`. The split headers can also be used directly:

```sh
c++ -std=c++20 -ISDK/include -Iinclude -I../../firestone/libbignum \
    SDK/examples/host_extension.cpp -o host_extension
./host_extension
```

For an installed SDK, configure and install `headstone/Lazuli` with CMake.
In the consumer project, point `CMAKE_PREFIX_PATH` at that installation:

```cmake
cmake_minimum_required(VERSION 3.20)
project(HostExtension LANGUAGES CXX)
find_package(Lazuli CONFIG REQUIRED)
add_executable(host_extension host_extension.cpp)
target_link_libraries(host_extension PRIVATE Headstone::Lazuli)
```

Both split layouts use `#include <lazuli/sdk.hpp>`. For a single-file
distribution, run `make dist`, copy `build/dist/Lazuli.hpp` into your
application, and use `#include "Lazuli.hpp"` instead. To build the provided
example unchanged against that header, define `LAZULI_SDK_AMALGAMATED` when
compiling it. CMake builds the same `Lazuli.hpp` when `LAZULI_BUILD_TOOLS` is
enabled.

## Register extensions

Populate one or more `lazuli::sdk::Extension` descriptors and pass them to
`lazuli::sdk::make_interpreter(options, extensions)`. The factory starts with
the standard runtime, runs each `install` callback once in the given order,
and creates an interpreter with the resulting registry and directive handlers.
`install` and `directives` are both optional.

- Use `Registry::method` for Ruby instance methods, `Registry::global` for
  top-level calls, and `Registry::constant` for Ruby constants.
- Use `Registry::feature` for an installer that runs the first time Ruby
  successfully calls `require` for that feature in the session.
- A `NativeFunction` receives the `NativeContext`, receiver, argument vector,
  and block, and returns a `Value`. Use `lazuli::arity` to check the argument
  count and `lazuli::Error` to report a Ruby exception. `NativeContext`
  provides Ruby calls, block invocation, and access to the session's limits
  and capability policy.

Native callbacks are trusted host code. `Options::capabilities` grants
capabilities to the Lazuli runtime; it does not restrict operations your
C++ callbacks can perform themselves. Register only callbacks that are
appropriate for the Ruby sources you intend to run.

## Handle source directives

A source directive is a Ruby comment the host can act on before executing the
verified Ruby code:

```ruby
# {!name}
# {!name#target:"value"}
# {!name#target:(first, second, "value")}
```

A directive starts with `{!` at the beginning of a Ruby line comment,
allowing whitespace after `#` and after the closing `}`. Directives are
ignored in literals, block comments, interpolation, and after `__END__`.
Names, targets, and parameter identifiers start with an ASCII letter or `_`;
the remaining characters may also include digits and `-`. Values can use
single or double quotes and accept `\n`, `\r`, `\t`, `\\`, `\"`, and `\'`.

Register a handler by name in `Extension::directives` or directly through
`options.directives.add(name, handler)`. Your handler receives the directive's
`name`, `target`, optional `value`, `params`, and byte `span`. Its context
provides a `Registry` and a `source_name`: the name passed to
`eval(source, source_name)` or the path of a file being loaded. Validate
directive arguments before using them: the source supplies these strings.
Unregistered directives are inert.

The directive, context, registry reference, and source name view are borrowed
for the call. Do not re-enter the same interpreter during the handler.
Handlers run in source order, including for Ruby files executed by `require`
or `load`; runtime-generated template evaluation does not dispatch them.
Registry writes are committed as a batch before Ruby executes. A failed
handler discards those writes, but a subsequent Ruby exception does not.
Guard registrations whose names must be unique if the directive can recur.

In the example, `# {!host#greeting:"Hello"}` supplies a value for the
`HOST_GREETING` Ruby constant. The Ruby code requires the registered
`host_greetings` feature and calls its `String#host_greeting` method on
that constant.
