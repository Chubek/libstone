# Embedding CCAMR

Owner this wave: Barbara (`embed.hpp`, `ccamr_c.h`, the embedding tests, the
CMake fixture, this document). The embedding surface is `include/ccamr/state.hpp`
(owned by the runtime/host tasks), `include/ccamr/embed.hpp` and
`include/ccamr/ccamr_c.h`. This document describes what is implemented, what is
only a seam, and what is explicitly **not** done.

## Status at a glance

| Surface | State |
| --- | --- |
| Caller-owned isolated `State` with limits, capabilities, globals, registry, accounting | implemented and tested |
| Error policy (`StateError`, protected-call seam, span extraction, `record_failure`) | implemented and tested |
| `embed.hpp` C++ façade (open/compile/execute/eval/globals/natives/teardown) | implemented and tested against the real VM |
| C ABI `ccamr_c.h`: open/exec/result/global/call/close, tagged values, C callbacks | implemented, tested from C11 (`tests/embed_c_test.c`) |
| `ccamr_value` tagged transport (nil, boolean, integer, number, string; objects by call-scoped handle) | implemented, tested |
| Raw table accessors: `ccamr_newtable`, `ccamr_gettable`, `ccamr_settable`, `ccamr_rawlen`, `ccamr_next` | implemented, part of frozen ABI 1.0, tested from C11 |
| Multi-result delivery: bounded out-parameters on `ccamr_call` **and** owning `ccamr_values` lists with `ccamr_values_release` (state-owned header; a double release is a detected `INVALID_ARGUMENT`) | implemented, part of frozen ABI 1.0, tested |
| Lua closures (`__call`), upvalue access, coroutines from C | **not** implemented |
| `_ENV` isolation, capability *enforcement* | **not** implemented |

This is not a sandbox. `HostCapabilities` records host-policy choices; the
enforcement lives in the libraries that honour them, not in this layer.

## Isolation between states

`ccamr::State` owns everything an executing program can reach through the
embedding API:

- `StateOptions`: `Limits`, `HostCapabilities`, `heap_budget`, and the opt-in
  [`check_types`](typing.md) flag for compiling Lua source;
- an ordered `std::map<std::string, Value>` of globals plus the globals-table
  handle, a `LibraryRegistry` of native functions and an ordered value
  registry;
- an `AllocationAccount` and the single error slot (message, `Span`,
  `ErrorKind`, call depth).

States are non-copyable and non-movable, so a `State&` stays valid for the
lifetime of its owner. Two states share no container, no budget, no limit and
no error slot. Both the C++ test and the C test prove this: the second state
never sees the first's globals, registered C functions or error message.

A `ccamr_state*` in the C ABI owns exactly one `ccamr::Engine`, which owns
exactly one `ccamr::State`. Handles are never shared between states, and a
`ccamr_value` string borrowed from one state must not be read after a call on
another state (or on the same state).

## Execution seams

`state.hpp` declares, and never defines, the frozen names:

```cpp
Value state_execute(State&, const Program&);
Value coroutine_resume(State&, const Value& thread, const Value* args, std::size_t n);
Value coroutine_yield(State&, const Value* values, std::size_t n);
```

They are defined in `vm.hpp`. `embed.hpp` calls `state_execute`; a consumer
that never calls `Engine::execute`/`Engine::eval`/`ccamr_execute` does not need
the VM linked, because those are inline and uninstantiated.
`execute_with`/`eval_with` take a caller-supplied executor.

The seams are called from the protected path (`ccamr::run_protected`), so an
exception raised by the VM becomes an `EmbedResult` and a `ccamr_status`.
`ccamr_c.h` additionally wraps every entry point in its own `try`/`catch`
(`ccamr_c_detail::guard`), including `std::bad_alloc`, `std::exception` and
`...`. **No exception crosses `extern "C"`.** `tests/embed_test.cpp` proves this
with a C callback that deliberately throws a C++ exception: `ccamr_call`
returns `CCAMR_STATUS_RUNTIME_ERROR` and the message survives.

## Allocation policy

- `Limits` bounds source bytes, tokens, nesting, instructions, stack/frames and
  locals. `embed::compile_source` rejects oversized source before lexing;
  `embed_detail::check_program` rejects oversized `Program`s before execution.
- `AllocationAccount` charges logical sizes for state-owned storage (globals and
  registry entries), tracks `bytes_in_use`, `peak_bytes`, `allocations` and
  `releases`, and rejects a charge that would exceed `heap_budget`.
- The C ABI keeps one 24-byte internal registry entry per state (the handle's
  own address, so a native thunk can recover the C handle). It is charged to
  the same budget and removed by `ccamr_close`. With an absurdly small budget
  that entry cannot be created, and `ccamr_register_function` then reports
  `CCAMR_STATUS_LIMIT_EXCEEDED` instead of silently misbehaving.
- `AllocationAccount` is **not** a replacement allocator: `Value`, `std::string`
  and the frontend's containers still use the C++ standard library. Frontend/VM
  transient allocation is bounded by `Limits`, not instrumented byte-for-byte.
  Do not describe this as a hard memory cap.

## Error policy

Two paths, one classification:

1. **C++ exceptions.** Failures raise `ccamr::StateError` (an `Error` with an
   `ErrorKind` and a `Span`). Plain `Error`s from the lexer/parser/compiler are
   classified `compile_error`, or `limit_exceeded` when the message says so.
2. **Protected-call seam.** `run_protected` and `ccamr::call` run a native
   function or callable inside `try`/`catch` and return a `ProtectedResult`
   (`ok`, `value`, `kind`, `message`, `where`). The failure is also recorded in
   the state's error slot.

`Engine` exposes `last_result()`, `last_status()`, `last_value()`,
`error_message()` and `error_span()`. `Engine::record_failure(status, message,
span)` is the additive hook the C ABI uses to publish a failure observed
outside the engine, so `ccamr_error` and `Engine::error_message` never
disagree.

Spans are exact token positions from the frontend (`local x = 1;\nlocal`
reports line 2, offset 18). VM runtime errors often carry an empty span; the C
ABI reports `line == 1, column == 1` in that case, and that is stated rather
than guessed.

Call nesting is bounded by `Limits::stack` in `State::enter_call`, so a native
that re-enters through `ccamr::call` unwinds with `limit_exceeded` instead of
overflowing the C++ stack.

## C ABI: build requirement

`include/ccamr/ccamr_c.h` is valid C11 and C++17 and includes no C++ header
unless the implementation macro is defined. A C program compiles against the
header alone; **exactly one** C++ translation unit in the program defines the
implementation:

```cpp
// ccamr_shim.cpp
#define CCAMR_C_IMPLEMENTATION
#include <ccamr/ccamr_c.h>   // implementation block, outside the header guard
#include <ccamr/vm.hpp>      // VM seam, needed if ccamr_execute is used
```

Defining the macro in two translation units is an ODR violation. There is no
linked library and no hidden dependency: consumers need `include/ccamr` and
C++17.

## C ABI: status codes

| Code | Meaning |
| --- | --- |
| `CCAMR_STATUS_OK` | operation completed |
| `CCAMR_STATUS_COMPILE_ERROR` | lexer/parser/compiler rejected the source |
| `CCAMR_STATUS_RUNTIME_ERROR` | Lua-level failure, or a C callback reported one |
| `CCAMR_STATUS_LIMIT_EXCEEDED` | a `Limits`, heap or call-depth budget was hit |
| `CCAMR_STATUS_UNSUPPORTED` | the requested facility is deliberately absent |
| `CCAMR_STATUS_INVALID_ARGUMENT` | null handle, empty name, bad tag, duplicate registration, unknown function |
| `CCAMR_STATUS_OUT_OF_MEMORY` | allocation failed |
| `CCAMR_STATUS_CLOSED` | the handle's engine is already closed |

`ccamr_status_name` returns the stable lowercase spelling. `CCAMR_STATUS_CLOSED`
is only returned by operations that detect a closed engine; using a pointer
after `ccamr_close` is undefined (the handle is freed), exactly as with any C
allocation API.

## C ABI: value transport

`ccamr_value` is a tagged struct — `tag` plus a union of scalar, string and
opaque-handle payloads:

```c
typedef struct ccamr_value {
    ccamr_tag tag;
    union {
        int boolean;
        int64_t integer;
        double number;
        struct { const char *bytes; size_t size; } string;
        struct { const void *handle; } object;
    } as;
} ccamr_value;
```

Tags map one-to-one onto `ccamr::Value::type()`: `NIL`, `BOOLEAN`, `INTEGER`
(Lua `int64_t`), `NUMBER` (`double`), `STRING`, `TABLE`, `FUNCTION`, `USERDATA`
and `THREAD`. The last four carry the object identity as a borrowed opaque
`handle`. Tables additionally support the raw accessors described below;
closures, upvalues, userdata payloads and threads are still opaque.

**Object handles are call-scoped.** The reference VM allocates objects in a
heap that lives exactly as long as one `state_execute` call, so an object
identity is only meaningful *while the call that produced it is running*: as an
argument to a native/C callback, or as a result the callback returns right
away. `Engine::last_value()`/`ccamr_result` therefore never hand out a live
object: object results are decayed to nil (`embed_detail::retain_result`). That
is a deliberate, tested choice; passing a dangling handle would be a
use-after-free (it was, until an ASan run caught it).

Values are built with `ccamr_value_nil/boolean/integer/number/string/handle`,
which are `static inline` and allocation-free, and read with
`ccamr_value_tag`, `ccamr_value_to_integer`, `ccamr_value_to_number`,
`ccamr_value_to_boolean` and `ccamr_value_string_bytes`.

Conversion rules, stated exactly:

- integer → number is exact; number → integer only when the number is integral
  and inside `int64_t`, otherwise `CCAMR_STATUS_INVALID_ARGUMENT`;
- `ccamr_value_to_boolean` applies Lua truthiness: only nil and `false` are
  false, so `0` and `""` are true;
- a tag mismatch is `CCAMR_STATUS_INVALID_ARGUMENT`, never a silent 0.

**Ownership and lifetime.** Values the library writes (`ccamr_result`,
`ccamr_global_get`, the result array of `ccamr_call`) borrow storage from the
state (and object handles are additionally call-scoped, see above): a string's `bytes` pointer is NUL-terminated as a convenience, `size`
excludes the terminator, and the pointer stays valid until the next library
call on that state or `ccamr_close`. Copy the bytes if you need them longer.
Values the caller writes (`ccamr_value_string`, `ccamr_global_set`, argument
arrays) are read only during that one call; the library never retains the
pointer. There is no allocation for the caller to free and no ownership
transfer in either direction.

**Single-result transport.** `ccamr_result` returns the value of the last
successful `ccamr_execute`, and `return a, b` transports `a`. Full result lists
use `ccamr_call_values` (or the bounded out-parameters of `ccamr_call`); the
real count is always reported rather than silently truncated.

**Owned value lists.** `ccamr_call_values(state, name, args, argc, &list)`
returns an opaque `ccamr_values*` that owns every result. Its primitive and
string payloads stay valid until `ccamr_values_release(list)`, so a C caller can
retain a result list across other library calls. `ccamr_values_count` and
`ccamr_values_get` read it; `ccamr_values_release(NULL)` is a no-op. Lists are
independent of the next state operation (unlike the borrowed single values). An
object handle inside a list is still call-scoped: the list does not root the
object in the VM heap.

## C ABI: raw table accessors

```c
typedef struct ccamr_values ccamr_values;          /* opaque, caller-owned */
ccamr_status ccamr_call_values(...);
size_t       ccamr_values_count(const ccamr_values*, size_t*);
ccamr_status ccamr_values_get(const ccamr_values*, size_t, ccamr_value*);
ccamr_status ccamr_values_release(ccamr_values*);

ccamr_status ccamr_newtable(ccamr_state*, ccamr_value *out);
ccamr_status ccamr_gettable(ccamr_state*, const ccamr_value *table,
                            const ccamr_value *key, ccamr_value *out);
ccamr_status ccamr_settable(ccamr_state*, const ccamr_value *table,
                            const ccamr_value *key, const ccamr_value *value);
ccamr_status ccamr_rawlen(ccamr_state*, const ccamr_value *value, size_t *out);
ccamr_status ccamr_next(ccamr_state*, const ccamr_value *table,
                        const ccamr_value *key, ccamr_value *out_key,
                        ccamr_value *out_value, int *done);
```

These are deliberately **raw**: they do not dispatch `__index`, `__newindex`,
`__len` or `__pairs`, they use the key order of the underlying table (array
slot order, then insertion order of the hash part), and `ccamr_next` follows
Lua's contract that the key returned by one call is passed to the next (a nil
key starts the walk; an unknown non-nil key is
`CCAMR_STATUS_INVALID_ARGUMENT`, Lua's "invalid key to 'next'"). `ccamr_rawlen`
returns `#` for a table without `__len` and the byte length for a string.

Lifetime: `ccamr_gettable` and `ccamr_next` write string payloads into the
state's per-operation borrow pool. Those bytes stay valid until the next
`ccamr_execute`, `ccamr_result`, `ccamr_global_get`, `ccamr_call`,
`ccamr_values` call or `ccamr_close`; the key returned by `ccamr_next` is
therefore safe to pass to the following `ccamr_next`.
`ccamr_newtable` allocates in the collector of the **currently active VM
execution**; outside a C callback (no attached heap) it returns
`CCAMR_STATUS_UNSUPPORTED` rather than inventing a heap. A newly created table
must be returned from the callback (or stored through `ccamr_settable`) during
that same synchronous native call; C code cannot retain it as a rooted object
across calls.

## C ABI: C callbacks

```c
typedef ccamr_status (*ccamr_c_function)(ccamr_state *state, void *userdata,
                                        const ccamr_value *args, size_t argc,
                                        ccamr_value *results, size_t capacity,
                                        size_t *count);
```

`ccamr_register_function(state, name, fn, userdata)` registers a callback under
a name. It is registered in both native registries (multi-result and
single-value), so it is callable from C with `ccamr_call` and from Lua source
as a global (`c_add(1, 2)`) once the VM builds the globals table. Limits:

- at most 32 C callbacks per state (`CCAMR_STATUS_LIMIT_EXCEEDED` beyond that);
- a callback writes at most 8 results per call; `capacity` says how many slots
  the callee actually provided, `*count` is the true count and is clamped to
  `capacity` and to 8;
- `args` and their string bytes are valid only for the duration of the call;
- `userdata` is the pointer supplied at registration (proved by a test);
- returning a non-`CCAMR_STATUS_OK` status aborts the call with that status.
  Call `ccamr_report_error(state, status, "message")` first to attach a message;
  without one the status name is used.
- a C++ exception thrown inside the implementation (including from a C callback
  compiled as C++) is converted into a status; it never unwinds past the ABI.

A callback may call back into the library (`ccamr_execute` on the same state is
allowed and bounded by `Limits::stack`), but it must not call `ccamr_close` on
its own state.

## Reentrancy and threading

- Reentrancy: native functions receive `State&` and may call back through
  `ccamr::call`/`run_protected`; C callbacks receive their `ccamr_state*` and
  may call the library. The call-depth guard bounds this. A native function
  must not retain the argument `std::span` or the C `ccamr_value` argument
  array.
- One `State` (and one `ccamr_state`) must be used from one thread at a time.
  There are no locks, no atomics and no global mutable state, so *different*
  states can be driven by different threads independently. Concurrent use of
  one state is undefined; there is no thread-identity check beyond the
  call-depth counter.
- Allocating, compiling and executing may allocate and may throw internally;
  `ccamr::open` and every `ccamr_detail_*` entry point never throw.

## ABI stability (frozen at 1.0)

`CCAMR_C_ABI_VERSION == 10000` and `ccamr_abi_version()` reports the compiled
value, so a caller can compare headers and library at start-up. Frozen for the
whole 1.x line:

- the `CCAMR_C_ABI_VERSION_MAJOR/MINOR/VERSION` macros and the packed encoding
  (`major * 10000 + minor`);
- every `ccamr_*` entry-point name and signature in `ccamr_c.h`, and the
  `ccamr_c_function` callback signature;
- the numeric values of `ccamr_status` (0..7) and `ccamr_tag` (0..8) and the
  `ccamr_status_name`/`ccamr_tag_name` spellings;
- the layout of `ccamr_value`: `tag` is the first member, every payload lives in
  one union at a single offset, and string bytes are `const char*` + `size_t`
  (adding a field or a tag is a major bump). `tests/embed_c_test.c` asserts
  this with `_Static_assert` on the real C11 compiler, plus the enumerator
  values, both name functions and every constructor/accessor;
- the ownership and lifetime rules described above, including:
  - library-produced strings are borrowed until the next call on that state or
    `ccamr_close`;
  - caller-produced strings are read only for the duration of that call;
  - object handles are borrowed, call-scoped, state-scoped identities that the
    ABI never dereferences;
  - a `ccamr_values` list owns its primitive/string payloads until
    `ccamr_values_release`. The list *header* is owned by the state (bounded
    pool of 1024, released headers recycled; the pool is reclaimed by
    `ccamr_close`), so releasing twice, or reading a released list with
    `ccamr_values_count`/`ccamr_values_get`, returns
    `CCAMR_STATUS_INVALID_ARGUMENT` instead of touching freed memory; using a
    handle after `ccamr_values_release` is not allowed;
- reentrancy/threading: one state at a time on one thread, callbacks may call
  back into the same state's library functions (but not `open`/`close`), no
  locks, no global mutable state, and one `ccamr_close` per successful
  `ccamr_open` (a second close is undefined because the state is freed — the
  ABI cannot detect it and does not pretend to).

Additive in the 1.x line (safe to use, may grow):

- the layout and field set of `ccamr_options` (new fields are appended; always
  fill it with `ccamr_options_default`, never by hand);
- new entry points and new enumerators with new numeric values;
- the 32-callback / 8-result / 1024-list caps (they may grow, never shrink
  silently);
- performance characteristics and the exact wording of library error messages.

Still not present, so never claim it: closure/upvalue accessors, userdata
payload access, coroutine/pcall entry points, and roots that keep an object
alive across separate `ccamr_execute` calls.

Not stable at all: the C++ API. It is header-only, `inline`, inside
`namespace ccamr`, and template/inline layout changes between waves are
allowed. `State`, `StateOptions`, `HostCapabilities`, `LibraryRegistry`,
`NativeFn`, `NativeMultiFn`, `ValueList` and the three seams are the cross-task
frozen names; they may only be added to, never renamed.

## Deliberately not done

- No closure/upvalue/userdata-payload/thread accessors: only the raw table
  accessors above. No `ccamr_pcall`, no coroutine API from C.
- No object roots or handle table: object handles are call-scoped, so a C
  program cannot retain a table across `ccamr_execute` calls.
- No Lua value conversion for strings-with-locale, no `long double`, no
  userdata finalizers.
- No capability *enforcement* in this layer (only recording and propagation).
- No separate compiled library, no C++ exceptions in C build mode, no sandbox.

## Verification

```sh
# 1. C++ embedding test, real headers and real VM (single TU, also defines the
#    C ABI implementation)
g++ -std=c++17 -Iinclude -Wall -Wextra -Wpedantic -Werror \
    tests/embed_test.cpp -o /tmp/embed_test && /tmp/embed_test

# 2. C11 value-transport test linked with the C++ shim TU
cc  -std=c11 -Iinclude -Wall -Wextra -Werror -c tests/embed_c_test.c -o /tmp/embed_c.o
g++ -std=c++17 -Iinclude -Wall -Wextra -Wpedantic -Werror -DCCAMR_EMBED_C_SHIM \
    -c tests/embed_test.cpp -o /tmp/embed_shim.o
g++ /tmp/embed_c.o /tmp/embed_shim.o -o /tmp/embed_c_test && /tmp/embed_c_test

# 3. Two translation units (ODR + cross-unit agreement)
g++ -std=c++17 -Iinclude -Wall -Wextra -Wpedantic -Werror -DCCAMR_EMBED_TWO_UNIT \
    -c tests/embed_test.cpp -o /tmp/embed_a.o
g++ -std=c++17 -Iinclude -Wall -Wextra -Wpedantic -Werror -DCCAMR_EMBED_UNIT_B \
    -c tests/embed_test.cpp -o /tmp/embed_b.o
g++ /tmp/embed_a.o /tmp/embed_b.o -o /tmp/embed_two_unit && /tmp/embed_two_unit

# 4. The same two targets inside CTest via the fixture (no CMakeLists.txt edit)
cmake -S . -B /tmp/build -DCCAMR_STRICT=ON \
      -DCMAKE_PROJECT_INCLUDE="$PWD/cmake/embed_abi.cmake"
cmake --build /tmp/build -j8
ctest --test-dir /tmp/build --output-on-failure     # embed_c, embed_two_unit
```

`cmake/embed_abi.cmake` is the fixture that adds `embed_c` (C11) and
`embed_two_unit` to CTest. It is included from `CMakeLists.txt` after the
`tests/*_test.cpp` loop:

```cmake
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_abi.cmake)
```

That line is present, so `ctest` registers `embed_test`, `embed_c` and
`embed_two_unit` in the default gate (tests 8, 35 and 36 of the 36 registered
entries in this snapshot). The `CMAKE_PROJECT_INCLUDE` form above still works
because the fixture defers itself until the top-level directory is fully
configured.

The gate is green here: `-DCCAMR_STRICT=ON`, GCC, 36 registered tests, all
passing, including the three embedding fixtures. The earlier 20-without/22-with
counts were measured before the later test files landed and are historical.
