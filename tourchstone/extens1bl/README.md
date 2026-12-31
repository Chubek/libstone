# Extens1bl 0.2

Extens1bl is a scripting multiplexer, not another scripting language, FFI
engine, or code generator. One native function registry is adapted to five
real Libstone interpreters. An application links **libextens1bl** and any native
libraries it wants to expose; those libraries publish functions using the
same C11 SDK. No interpreter headers or language-specific glue are required
in the native library.

```text
    application / native extension libraries
                 | ex1_register
          libextens1bl registry
                 |
       +---------+---------+---------+---------+
       |         |         |         |         |
    CCAMR      Lazuli      Xtl     Tilly      MuLL
     Lua        Ruby       Tcl
```

## Build

From this checkout:

```sh
make -C tourchstone/extens1bl check
make -C tourchstone/extens1bl install PREFIX="$HOME/.local"
```

Or use CMake (3.20+; C++20 implementation, C11 public header):

```sh
cmake -S tourchstone/extens1bl -B /tmp/extens1bl-build
cmake --build /tmp/extens1bl-build -j2
ctest --test-dir /tmp/extens1bl-build --output-on-failure
cmake --install /tmp/extens1bl-build --prefix "$HOME/.local"
```

CCAMR, Lazuli, Xtl and MuLL are enabled by default. Turn off individual
adapters with `EXTENS1BL_WITH_CCAMR`, `EXTENS1BL_WITH_LAZULI`,
`EXTENS1BL_WITH_XTL`, or `EXTENS1BL_WITH_MULL`. Tilly is opt-in with
`-DEXTENS1BL_WITH_TILLY=ON`: it builds the real `Tilly::sdk` target unless
a parent already supplied it. The default Tilly SDK requires KernCC and
its native dependencies (see [Tilly](../../mortarstone/Tilly/README.md)).
For an embedding-only build without native kernels, use
`-DTILLY_WITH_KERNCC=OFF -DTILLY_BUILD_CLI=OFF`; `G:ImportKernel` then fails
with an explicit unavailable diagnostic, not a fallback.
The Xtl backend uses the Libstone Xtl target, not system Tcl. If Xtl is not
already supplied by a parent or installed CMake package, its repository
interpreter is built; its optional JIT, FFI, and interactive shell dependencies
are disabled by default in that embedded build. Existing caller-selected Xtl
configuration is respected. The installed library exports the C11 ABI;
the CMake consumer target is `Tourchstone::extens1bl` after
`find_package(Extens1bl CONFIG REQUIRED)`.

## Native SDK

```c
#include <extens1bl.h>

static void twice(ex1_call *call, void *user,
                  const ex1_value *argv, size_t argc) {
    (void)user; (void)argc;
    int64_t x = argv[0].as.i64;
    if (x > INT64_MAX/2 || x < INT64_MIN/2) {
        ex1_fail(call, "overflow");
        return;
    }
    ex1_value result = {.type = EX1_I64, .as.i64 = x * 2};
    ex1_return(call, &result);
}

ex1_status math_register(ex1_registry *registry) {
    const ex1_type parameters[] = { EX1_I64 };
    const ex1_function function = {
        "math.twice", parameters, 1, EX1_I64, twice, NULL
    };
    return ex1_register(registry, &function);
}
```

The application calls its libraries' registration functions, creates a
session with `ex1_open(registry, language, &session)`, and executes source
with `ex1_eval(session, source, length, &result)`. The native library can
also own the registry and sessions, if it wishes. All registered names are
available through a single command named `extens1bl`:

| Interpreter | Script |
|---|---|
| CCAMR | `return extens1bl("math.twice", 21)` |
| Lazuli | `extens1bl("math.twice", 21)` |
| Xtl | `extens1bl math.twice 21` |
| MuLL | `return extens1bl("math.twice",21);` |
| Tilly | `Host:Call(name: "math.twice"){Expr:Eval{21};};` (inside a Program) |

Each executes the same native function. No conversion to another scripting
language or subprocess is involved. The first call above returns integer
42, as does Ruby; Xtl's top-level result is the string "42".

See [examples/counter.c](examples/counter.c) and [examples/counterlib.c](examples/counterlib.c) for the complete C host and separately linked native library:
the same native counter is incremented successively from Lua, Ruby and Tcl.
After installation, compile the example with:

```sh
cc -std=c11 counter.c counterlib.c -I"$HOME/.local/include" -L"$HOME/.local/lib" \
   -Wl,-rpath,"$HOME/.local/lib" -lextens1bl -o counter
./counter
```

## Value contract

| Type | CCAMR | Lazuli | Xtl argument (signature-directed) |
|---|---|---|---|
| NIL | nil | nil | empty string |
| BOOL | boolean | Boolean | Tcl Boolean syntax |
| I64 | integer | Integer in signed 64-bit range | signed wide integer |
| F64 | finite float | finite Float | finite Tcl double |
| STRING | string | String | string |

Lua/Ruby arguments must match their declared type exactly. Xtl converts
according to the signature (Tcl has string representations). Nil results
are empty Tcl strings; Booleans are 0/1 in Tcl. Native callback strings are
copied at `ex1_return`, even if they originate in a callback-local buffer.
Evaluation results are borrowed from the session until the next evaluation
or close; always copy them if needed longer. Script failures, including
native failures, return `EX1_SCRIPT` with interpreter-provided diagnostics;
`ex1_return` itself reports invalid tags, result types and limits to the
host. Registry descriptors and names are copied; user data is borrowed.
Each session takes a snapshot of the registry, so subsequently registering a
function does not mutate live sessions. Native library state is shared only
when the host deliberately passes the same user pointer.

Use `ex1_available` to discover compiled backends. `ex1_abi_version` reports
the public ABI version. Source and string values are bounded to 1 MiB,
function arity to 64 and registry size to 4096. Function names consist of
dot-separated ASCII identifiers. Integer overflow and nonfinite numbers
cannot silently cross the boundary. All runtime objects, arrays, hashes,
blocks, foreign pointers, callbacks from script into script, dynamic module
loading and automatic C signature discovery are outside the original scalar ABI.
The additive tree API below transports typed lists and maps by value.
The underlying interpreters retain their own execution and language
compatibility limits. CCAMR executes each chunk with its own VM heap; do not
assume Lua closures or tables persist between evaluations. Xtl script evaluation is not subject to a universal
instruction budget. This is **not a security sandbox**; especially Xtl's
builtins may access the host. Execute trusted scripts only.

Sessions and registries are thread-confined. Native callbacks must not
close their executing session or allow exceptions to cross C. Reentry into
the same active session returns `EX1_BUSY`. Independent sessions may share
host state only under the host's synchronization policy.

## Extens1bl 0.2: structured interfaces

The original scalar ABI remains supported. The additive tree API provides
typed, recursively nested lists and string-keyed maps. Instead of manually
constructing a scalar parameter array, a native library declares its
signature in **Extens1bl's Tria-parsed interface language**:

```text
(map<list<i64>>, bool) -> list<string>
```

The signature parser is the real Cornerstone/Tria PEG engine, compiled into
libextens1bl. Its grammar is in `src/schema.cpp`. Accepted primitives:
`nil`, `bool`, `i64`, `f64`, `string`; recursive constructors:
`list<T>` and `map<T>`. Spaces are optional. Map keys are length-delimited
strings, values have homogeneous declared types. No nil container elements
are allowed because Lua would erase their slots. Signatures are normalized
without whitespace, checked at registration, and copied into the registry.
The tree API is versioned independently through `ex1_tree_api_version()`;
`ex1_abi_version()` remains 1, and old scalar descriptors and callbacks
retain the same layout and behavior.

```c
static void echo(ex1_call *call, void *u,
                 const ex1_tree *args, size_t n) {
    (void)u;
    if (n != 1) { ex1_fail(call, "arity"); return; }
    ex1_return_tree(call, args);
}

ex1_tree_function f = {
    "data.echo", "(map<list<i64>>)->map<list<i64>>", echo, NULL
};
ex1_register_tree(registry, &f);
```

| Interpreter | Call |
|---|---|
| CCAMR | `return extens1bl("data.echo", {left={1,2}})` |
| Lazuli | `extens1bl("data.echo", {"left"=>[1,2]})` |
| Xtl | `extens1bl data.echo [dict create left {1 2}]` |

A list must be a dense integer-indexed Lua table, a Ruby Array, or a Tcl
list; a map must be a string-keyed Lua table, a Ruby Hash with String keys,
or a Tcl dictionary/key-value list. The expected signature resolves Lua's
empty-table ambiguity and Tcl's string representation. Sparse/mixed Lua
tables, wrong types, duplicate wire/Tcl map keys, nonfinite floats, and
out-of-range integers are rejected rather than coerced. Tcl scalar
conversion remains signature-directed. Types are finite (maximum 16
container layers), so cyclic interpreter graphs are never transported as
cycles. Aliased values are copied. Table metatables and Ruby object
identity are not transported; lookup is raw, not metamethod dispatch.

**Capturing a typed top-level result:** use
`ex1_eval_tree(session, source, length, "map<list<i64>>", &result)`.
This explicitly decodes the interpreter's result using the given schema.
The returned `const ex1_tree *` is borrowed until the next evaluation or
close. The native callback receives borrowed trees; its
`ex1_return_tree` deep-copies a result, including strings and map keys,
before returning to the callback. A scalar uses `value` with a scalar
tag and no children; a list uses `EX1_LIST`, `items`, and `count`; a map
uses `EX1_MAP`, `items`, `keys`, and `count`. Its value union is ignored
for container tags. The tree budget is 4,096 nodes and 1 MiB cumulative
string/key bytes per call's arguments or result; registration signatures
are limited to 2,048 bytes. These limits are transport limits, not limits
on the entire interpreter heap.

**Discovery:** `ex1_registry_count/describe` and
`ex1_session_count/describe` enumerate the canonical interfaces in lexical
function-name order. A script can call `extens1bl_list()` and
`extens1bl_signature("data.echo")` in Lua/Ruby/MuLL, `Host:List` and `Host:Signature(name: "data.echo")` in Tilly, or
`extens1bl_list` and `extens1bl_signature data.echo` in Tcl. This reflects
the exact session snapshot, not registrations added later.

The C++17 SDK header `extens1bl.hpp` supplies move-only RAII Registry and
Session wrappers and an owning recursive Tree variant. Its result values
remain valid after additional evaluations and session destruction. The
native callbacks still use the same C ABI, and do not depend on interpreter
headers. See `tests/cpp_sdk.cpp` for a complete consumer.

The original scalar-only `ex1_eval` remains unchanged, including Xtl's
string result; use the typed tree API for composite results. Arbitrary
heterogeneous records, opaque foreign handles, by-reference object sharing,
script function callbacks and dynamic library loading are not implemented
by this release. The library still executes trusted scripts only.


## Tilly backend

`EX1_TILLY` is additive (the three historical enum values are unchanged).
Tilly executes the complete source through its ASDL/Aurocks frontend and its
actual bundled directive engine. Each evaluation creates a fresh Tilly SDK
and validates the usual YAML Program manifest. The last evaluated top-level
form is the typed result, including nil; CLI output is not parsed. For example:

```tilly
G:Declare(Program, type: CLI, specs: YAML){
  $schema: "CLISpecs.schema.json@v1"
  name: "Extension"
};
Host:Call(name: "math.twice"){Expr:Eval{21};};
```

The `Host` namespace exists only in embedded runs. `Host:Call(name: "f")`
accepts positional nested expressions; `Host:Signature(name: "f")` and
`Host:List;` expose the session snapshot. Construct typed arguments with
`Host:Value{42}`, `Host:Real{1.5}`, `Host:Nil;`, `Host:Array{...}` and
`Host:Map{Host:Entry(key: "left"){Host:Array{Host:Value{1};};};};`.
Nested values use the registered schema, so an empty array/map is interpreted
according to that schema. CCAMR/Lua tables cannot represent nil collection
members; those are rejected, not silently deleted. Nil scalar arguments work.
Web listeners and CLI procedure selection are unavailable in embedded runs;
normal Tilly procedures, types, imports and system forms are otherwise used.
KernCC imports still require the normal explicit native trust opt-in.

## MuLL backend

`EX1_MULL` executes the real LibDSL MuLL `Runtime`. The host bindings are
`extens1bl(name, ...)`, `extens1bl_signature(name)`, `extens1bl_list()`.
The runtime retains MuLL globals between evaluations; it has no automatic
package search roots or extra native packages. Lists and records travel
through the tree API. For example:

```mull
return extens1bl("data.echo", {left: [1,2]});
```

MuLL numbers are finite binary64: the scalar `ex1_eval` returns `EX1_F64`
for all numbers. When a registered signature or result schema requests
`i64`, only integral values in signed 64-bit range are accepted. Returned
native integers must be exactly representable in binary64, otherwise the
call fails. This avoids silently losing precision above 2^53. Functions and
references cannot cross the Extens1bl value ABI.

Both adapters share the existing registry snapshot, signature checking,
transport bounds and callback status machinery. Neither is a sandbox.
