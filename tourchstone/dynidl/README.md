# Dynamic interface descriptions

`dynidl` uses [NeoTMG IDLGen](../../cornerstone/NeoTMG/plugins/IDLGen/README.md)
to generate declarations from one `.neo` interface. It needs Perl and the
NeoTMG checkout. Run these commands from the repository root:

```sh
perl tourchstone/dynidl/generate.pl tourchstone/dynidl/examples/binding_catalog.neo out
perl tourchstone/dynidl/generate.pl tourchstone/dynidl/examples/binding_catalog.neo out python
perl tourchstone/dynidl/generate.pl tourchstone/dynidl/examples/core_types.neo out wasm-types
```

| Target | File | Purpose |
| --- | --- | --- |
| `webidl` | `.webidl` | Web API interfaces, operations and dictionaries |
| `wit` | `.wit` | WebAssembly Component Model interfaces, records and functions |
| `proto3` | `.proto` | Protocol Buffers messages and a service |
| `typescript` | `.d.ts` | TypeScript declarations |
| `python` | `.pyi` | Python type stubs |
| `wasm-types` | `.wat` | Core WebAssembly function type declarations |

With no target arguments the driver emits Web IDL, WIT, Protocol Buffers,
TypeScript and Python declarations. For `binding_catalog.neo`, this includes
`out/binding_catalog.pyi`. Explicit targets select any subset; `wasm-types`
is opt-in. Output names use the input basename. See
[`examples/reference/`](examples/reference/) for the generated declarations.
The examples describe interfaces; they do not bind or implement native
Tourchstone functions.

The **Python** target represents records as `typing.TypedDict` and the
interface as a `typing.Protocol`. Integer widths and signedness map to `int`;
both float widths map to `float`. `bool`, `string` and `bytes` map to `bool`,
`str` and `bytes`. Record keys retain their source spelling. Class, method
and parameter names are adjusted when they would conflict with Python syntax
or names used by the stub. Use the generated `.pyi` alongside a Python module
or extension that exposes the declared interface.

Use **WIT** for component APIs with strings, records or byte lists. For
**core WebAssembly**, the `wasm-types` backend emits a WAT module with one
symbolic type ID `$methodName` per source method. The type indices are local
to that module and follow source order. Both `i32` and `u32` become `i32`;
both `i64` and `u64` become `i64`. `f32` and `f64` keep their widths. Other
types are rejected because core function signatures alone do not define
their representation. To use a generated type inside a core module, copy
its declaration and reference it with e.g. `(type $checkAbi)` in a function
or import. The generated module declares types only.

Run the regeneration checks with `prove tourchstone/dynidl/t`.

## KrnIDL native kernel interfaces

Include `<dynidl/krnidl.hpp>` from the KernCC SDK. Link the KernCC core and
DynLOAD. The C++20 `inspect(path)` operation checks the KrnIDL/1 metadata
digest and declared native function exports without native loading.

```cpp
auto lib = tourchstone::dynidl::Library::load("arithmetic.so", true);
auto add = lib.function<int, int, int>("add");
assert(add(18, 24) == 42);
```

The second argument is explicit trust in the native library and stable path.
The function object retains the library handle. The scalar signature must
agree with the checked descriptor, and the target widths and alignments
must match the host. Pointers, callbacks, records, varargs and unknown
calling conventions are not reflectively called. The native descriptor
and portable NeoIDL projection are distinct; the latter can generate
WIT or Protobuf declarations through NeoTMG's `krnidl-portable` pass.

### Dynamic integer calls

For hosts whose function signatures are not known at C++ compile time,
`<dynidl/integer.hpp>` provides `integer_signature` and `IntegerFunction`.
This optional adapter links libffi and accepts only checked, defined,
non-variadic default-C signatures with up to eight arguments of standard
integer or boolean types and an integer, boolean, or void result. It rejects
out-of-range parameters/results rather than truncating, and keeps the loaded
library alive. Pointers, aggregates, floats, and unknown type spellings need
explicit adapters. Load only trusted, stable native libraries through
`Library::load`, as with the typed API.


### Compiler-checked dynamic frame adapters

`<dynidl/bridge.hpp>` adds `BridgeFunction` for extended fixed-prototype
signatures when the library was built with
`am8::kernir::BackendRequest::bridge_exports`. The expected checked
function JSON (including Shiba's `abi` layout facts) must match the
KrnIDL function record exactly. DynLOAD verifies the adapter's native
symbol; the resulting callable retains the loaded library. Its uniform
C ABI transfers bounded argument/result object representations, while
the compiler-generated adapter invokes the actual typed C function.
KernIR asserts sizes, alignments, scalar categories and record offsets
in the native compilation, including arrays and unions. The bridge
validates frame lengths but does not manage object lifetimes; dynamic
hosts such as Tilly provide typed marshalling and managed handles on top.
This is a trusted-native API, not a sandbox or portable serialization.
