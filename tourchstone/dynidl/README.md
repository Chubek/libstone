# Dynamic interface descriptions

`dynidl` uses [NeoTMG IDLGen](../../cornerstone/NeoTMG/plugins/IDLGen/README.md)
to generate declarations from one `.neo` interface. It needs Perl and the
NeoTMG checkout. Run these commands from the repository root:

```sh
perl tourchstone/dynidl/generate.pl tourchstone/dynidl/examples/binding_catalog.neo out
perl tourchstone/dynidl/generate.pl tourchstone/dynidl/examples/core_types.neo out wasm-types
```

| Target | File | Purpose |
| --- | --- | --- |
| `webidl` | `.webidl` | Web API interfaces, operations and dictionaries |
| `wit` | `.wit` | WebAssembly Component Model interfaces, records and functions |
| `proto3` | `.proto` | Protocol Buffers messages and a service |
| `typescript` | `.d.ts` | TypeScript declarations |
| `wasm-types` | `.wat` | Core WebAssembly function type declarations |

With no target arguments the driver emits the first four formats. Explicit
targets select any subset. Output names use the input basename. The files are
plain declarations suitable for the target toolchains. See
[`examples/reference/`](examples/reference/) for the outputs of both commands.
The examples describe interfaces; they do not bind or implement native
Tourchstone functions. The four default formats cover the primitive types,
records and methods supported by NeoTMG's profiles.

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
