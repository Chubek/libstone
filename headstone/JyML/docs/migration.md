# Migrating to JyML

## From OCaml or another ML

1. Put each module in a `.jyml` file and use `import "./model.jyml" as Model`
   to load it. Keep public types and values in an explicit `sig … end` when
   an interface needs to hide members.
2. Keep curried calls such as `List.map render items`. Use `^` or
   `String.concat` for string concatenation and `String.equal` for string
   comparison. Infix integer comparisons take `int`; floating operations
   and conversions use prelude functions.
3. Use a typed `external` for a JavaScript dependency. Integer arguments
   and results use `BigInt`, and a function declared `a -> b -> c` must
   expose the corresponding curried interface. Keep the JavaScript modules
   alongside the generated `.mjs`, preserving their relative layout.
4. For a polymorphic helper used by JavaScript, expose a monomorphic JyML
   specialization, for example `let identity_int : int -> int = identity`.
5. To build an interface, use `html { … }` for a reusable description or
   `dom { … }` for a fresh live instance. Interpolated strings become text.
   For event handlers, use `on:click="${handler}"` with a
   `tag_click Event -> unit` callback.

## From the JyML bootstrap

The normal compiler entry point is still `jymlc SOURCE -o FILE`. Source
inspection is available through `--emit-tokens`, `--emit-ast`, `--infer`,
and `--emit-typed-ir`. `--emit-amir` now emits the SDK's `functional-v1`
profile for JavaScript, not native C-oriented AMIR.

Generated modules embed the core runtime. A browser app written entirely
with JyML and the shipped prelude can instead use `--html` and open the
result directly from disk. For release setup, installation, and detailed
commands, see [Release and installation](release.md).
