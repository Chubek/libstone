# Shiba30 Interoperability API

Shiba30 is a frontend engine, not a native-code compiler. Link the optional
`Shiba30::interop` SDK target and include `<shiba30/interop.hpp>` to use
other languages' existing compiled libraries and frontend providers
through Tourchstone.

| Layer | Actual Tourchstone tool | Boundary |
|---|---|---|
| Offline inspection | dynload + qBFD | Verify a defined dynamic function export and identify the image; no loading, pointer lookup, or prototype inference |
| Native invocation | dynload + dyninvoke | Exact fixed C ABI declarations and typed owning scalar values |
| Frontend provider | dynload | Shiba30's versioned handler, pass, and semantic callback ABI |
| Outbound binding descriptions | XBind | Emit scalar binding spec for real headers/selected target generators |
| Portable declarations | dynidl + NeoTMG | Emit NeoIDL declarations for WebIDL, WIT, Proto3, TypeScript, or core Wasm types |

## Native scalar values and policy

```cpp
namespace si=shiba30::interop;
using K=si::value_kind;
si::registry foreign;
foreign.trust_module({
    "math", "Rust", "/absolute/trusted/libmath.so", true,
    {{"add",si::export_kind::scalar,{K::i32,{K::i32,K::i32}}}}
});
auto inventory=foreign.inspect("math");        // offline, no constructors
auto add=foreign.bind("math","add");           // explicit native load
auto result=std::get<int32_t>(add.invoke({int32_t(20),int32_t(22)}));
```

The module is never searched by bare name. Registration accepts an existing
absolute canonical regular-file path and explicit, unique declared C
symbol names. `allow_execution` defaults to false. Registration,
inspection and constructing a service descriptor do not execute the
library; the host's explicit `bind` call or a translation-scoped provider
installer may do so only when allowed. The loader checks an unambiguous
defined nonhidden dynamic function export and native image compatibility;
the call ABI must also match the inspected object and host. The returned
function owns the live module and Tourchstone call interface. It checks
argument count and exact value variant types, performs no coercions, and
has an owning return value (including monostate for void). Host ABI layout
queries are also available offline:

```cpp
auto layout=si::inspect_layout({K::i32,{K::i32,K::i32},"sysv_amd64"});
// layout.arguments describes actual dyninvoke carrier/stack locations.
```

Supported scalar kinds: void (return only), bool, i8/u8, i16/u16, i32/u32,
i64/u64, f32/f64. Native execution is limited to ABIs supported by
Tourchstone dyninvoke (currently Linux SysV AMD64); layout availability
does not imply execution availability. The API does not expose unchecked
raw addresses, pointer-valued arguments, variadics, records by value,
foreign heap ownership, closures, or a foreign-language runtime.

**Trust boundary.** An export match and ABI inspection do not prove a
function's actual prototype; declarations are explicit trust assertions
by the host, to be checked against the library's real C header. A native
module may execute constructors, call its dependencies, access resources,
and have arbitrary side effects. Keep its file and search/dependency paths
under trusted control; offline inspection cannot eliminate concurrent
path replacement races. Native execution is not an OS sandbox, and
foreign code must not unwind through the C ABI. Callers must also respect
the library's own threading requirements.

## Native frontend providers

A foreign language capable of exporting the stable C ABI (e.g. Rust,
Pascal, Go with cgo, C/C++) can implement existing frontend hooks:

- `si::export_kind::handler` exports the exact `sh_handler` signature.
  `hook_service(..., SH_LANGUAGE, "my.parser")` registers/selects a
  parser; SH_PREPARE registers/selects a preparer; SH_LEXER supplies a
  named lexer. Directive/block/pragma/format/sink hooks are also supported.
- `si::export_kind::semantic` exports the exact `sh_semantic_provider`
  signature. `semantic_service(..., "my.model")` registers and selects it.
- `si::export_kind::pass` exports the exact `sh_pass` signature.
  `pass_service(..., SH_ANALYZE|SH_DESUGAR|SH_TRANSFORM|SH_ADAPT)` registers
  the corresponding frontend pass. To define a first-class named pipeline
  stage, use the same pass signature with
  `stage_service("service", "module", "export", "stage",
  frontend::artifact_level::parsed, "parse", true)`.
  This interleaves it after the named anchor, with the pipeline's normal
  artifact-mutability checks. Use an existing built-in or an earlier
  service-registered anchor. A foreign stage may publish a stage payload
  or participate in relinquishment through the Pipeline API.

Factories return ordinary versioned `frontend::service` objects. For
example, after registering a module with a handler export:

```cpp
auto profiles=shiba30::frontend::language_neutral_registry();
profiles.add_service(foreign.hook_service("rust.parser","my_module",
    "parse_source",SH_LANGUAGE,"rust.parser"));
// Bind role::parser in a derived profile as with any other service.
```

Every native service declares `SH_ALLOW_NATIVE` and the
`native.plugins` capability; resolution and translation enforce policy
before installation, then wrappers check it before invocation. Modules
are retained through translation destruction. Callback pointers and
request/tree/writer objects are borrowed only for the duration specified
by the Shiba30 ABI; the provider receives NULL for its user pointer.
Separate stateful providers can use the existing shard ABI or host-owned
scoped callback adapters instead.

## Use XBind and dynidl from the same declarations

`xbind_spec(module, {"api.h"}, {"Rust","Python","Pascal"})` emits a real
Tourchstone XBind spec; save it beside the supplied real header(s) and run
the upstream tool. For example:

```sh
xbind --dump-ir api.xbind
xbind --emit-check api.xbind > check.cpp
c++ -std=c++20 -fsyntax-only check.cpp
xbind --emit-rust api.xbind > api.rs
xbind --emit-pascal api.xbind > api.pas
```

`dynidl_spec(module)` emits the NeoIDL scalar interface subset accepted by
the actual Tourchstone dynidl driver:

```sh
perl tourchstone/dynidl/generate.pl api.neo out wit proto3 typescript
```

No external generator is executed automatically by the SDK. It emits
trusted declarations for those tools, which are independently configurable.
XBind backend-specific validation still determines whether each selected
target supports an exact C type. DynIDL currently cannot represent 8/16-bit
integers or void exactly and those declarations are rejected rather than
silently widened. Core Wasm types impose additional constraints (e.g. no
Boolean). Native callback signatures are not advertised as scalar IDL
methods; these are a distinct, borrowed-context C ABI.

## Verification

The native fixture exercises offline inspection without constructor
execution, policy denial, exact scalar calls via the real dyninvoke and
dynload libraries, wrong type/count/ABI rejection, and a complete
foreign-language profile with an external parser, semantic model,
transform and independently interleaved first-class stage. Its generated NeoIDL is passed to the actual Tourchstone
dynidl CLI. A Rust cdylib example is tested when rustc is available; for
manual use compile `examples/foreign.rs` with `rustc --edition 2021
--crate-type cdylib foreign.rs -o libforeign.so` and link
`examples/use_scalar.cpp` to `Shiba30::interop`. The result is 42.

The installed shared interoperability target links the bundled dynload and
dyninvoke implementation privately when built standalone, and installs the
four Sandstone ISA data files under `share/sandstone/isa` when Sandstone does
not already provide them. The scalar SDK layout queries and native calls do
not require ISA files (the upstream `dinv_isa_regcounts` query does); for
relocated direct Tourchstone ISA queries set `DINV_ISA_DIR` to that installed
directory. An independent CMake consumer is provided under
`examples/installed-consumer`; configure it using `CMAKE_PREFIX_PATH` with
the installed Shiba30 SDK.

The generated XBind manifest is also validated using Tourchstone's actual
pure-Lua `lxbind.validate_library` contract (with the bundled Lua interpreter).
If the QaMRpp XBind CLI is built in the same project, a second test invokes
its `--dump-ir`. These checks validate declaration structure, not every
foreign target compiler or the implementation's signature.
