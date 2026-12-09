# Cephyr `wasm32` freestanding C11 header set

Header-only, integer-profile compatible C11 freestanding headers for Cephyr's
freestanding **WebAssembly (wasm32) integer-only** backend
(`--target=wasm32-unknown-unknown` / `--target=wasm32`). The files live in
[`include/`](include/) and are **standalone definitions** — they deliberately
do **not** wrap or include the bundled Linux LP64 `stdlib/include` headers.

> This package is documentation + headers only. The compiler's predefined
> macros, production code, CMake/build wiring and the regression harness are
> **not** modified here; integration, build and tests are owned separately.
> The existing native `stdlib/` and `stdlib/freestanding/` are untouched.

## The profile these headers describe

From the Cephyr WebAssembly README section and the Wasm driver
(`src/main.cpp`, `src/wasm_backend.cpp`):

- One translation unit; externally linked C functions are exported, static
  helpers stay private; no cross-TU linking or relocatable objects.
- **ILP32 integer model**: `int`, `long`, and pointers are 32-bit;
  `long long` is 64-bit. Wasm values are `i32`/`i64`.
- Integer operations, conversions, branches/loops, direct calls and recursion
  only. Automatic nonescaping scalar slots map to Wasm locals.
- Predefined macros injected by the Wasm driver (read, never changed, by these
  headers): `__CEPHYR__`, `__wasm__`, `__wasm32__`, `__ILP32__`,
  `__SIZEOF_INT__=4`, `__SIZEOF_LONG__=4`, `__SIZEOF_LONG_LONG__=8`,
  `__SIZEOF_POINTER__=4`, and `__STDC_HOSTED__ = 0`. `__LP64__` is **not**
  defined on this path (it is native-only). `char` is **signed** and
  `wchar_t` is a **signed 32-bit int**.
- **Not in the profile**: floating point, imports/WASI, a start function,
  libc, linear memory, general/explicit pointers, aggregates and global
  storage, atomics, variadic functions, heap, `FILE`/IO, native plugins and
  native optimization passes. Unsupported features are errors, not fallbacks.
- "No standard headers are added automatically" — add this directory with
  `-I` (explicit include paths are supported by the Wasm driver).

## Using the headers

```sh
cephyr --target=wasm32 \
  -I cornerstone/Cephyr/stdlib/wasm/include \
  add.c -o add.wasm
```

The headers make no assumptions about the host ABI and do not define, undef,
or depend on any core compiler predefined macro other than the standard
`__cplusplus` guard and the standard `__CHAR_UNSIGNED__` char-signedness
query (both supplied by the compiler). They only define C11 library
typedefs/macros/limits.

## Type and macro decisions (target-correct for wasm32 ILP32)

| C type / name | Definition | Reason |
| --- | --- | --- |
| `char` | 8-bit, **signed** | `plain_char_signed = 1`; `CHAR_MIN == -128` |
| `short` | 16-bit | fixed |
| `int` | 32-bit | `__SIZEOF_INT__ = 4` |
| `long` | **32-bit** | ILP32 (`__SIZEOF_LONG__ = 4`); all `LONG_*` limits are 32-bit |
| `long long` | 64-bit | `__SIZEOF_LONG_LONG__ = 8`; `64`-bit constants use `LL`/`ULL` |
| pointer | 32-bit | `__SIZEOF_POINTER__ = 4` |
| `size_t` | `unsigned int` (32-bit) | matches the frontend `sizeof`/`size_type()` result (`unsigned int`) |
| `ptrdiff_t` | `int` (32-bit) | pointer width |
| `wchar_t` | `int` (signed 32-bit) | `wchar_signed = 1`; `WCHAR_MIN/MAX` are `INT32_*` |
| `int8/16/32_t` | `signed char` / `short` / `int` | exact widths |
| `int64_t`, `intmax_t` | `long long` | 64-bit types are **not** `long` here |
| `intptr_t`, `uintptr_t` | `int`, `unsigned int` | 32-bit pointer width |
| `int_least*/int_fast*` | equal to the exact-width types | backend canonicalizes subword values to `i64`; mirrors bundled libc convention |
| `max_align_t` | `long long` typedef | greatest fundamental alignment here is 8 bytes; a struct would introduce an unsupported aggregate |
| `NULL` | `0` | integer null pointer constant (no usable pointer objects) |
| `offsetof` | `__builtin_offsetof` | frontend builtin (usable only with aggregate support) |
| `PRI*64/MAX` | `"ll*"` | `int64_t`/`intmax_t` are `long long` |
| `PRI*PTR` | `"*"` (no length) | `intptr_t` is 32-bit `int` |

## Files in this package

| File | Provides |
| --- | --- |
| `include/stddef.h` | `size_t`, `ptrdiff_t`, `wchar_t`, `max_align_t`, `NULL`, `offsetof` |
| `include/stdint.h` | exact/least/fast/pointer/max integer `typedef`s, all `*_MIN/MAX` limits, `INT*_C`/`UINT*_C` constant macros |
| `include/limits.h` | `CHAR_BIT`, `SCHAR/UCHAR/CHAR/SHRT/USHRT/INT/UINT/LONG/ULONG/LLONG/ULLONG` limits, `MB_LEN_MAX` |
| `include/stdbool.h` | `bool`, `true`, `false`, `__bool_true_false_are_defined` |
| `include/stdalign.h` | `alignof`, `alignas`, `__alignof_is_defined`, `__alignas_is_defined` |
| `include/stdnoreturn.h` | `noreturn` |
| `include/iso646.h` | alternative operator spellings (`and`, `or`, `not`, ...) |
| `include/inttypes.h` | **macro-only** `PRI*`/`SCN*` format specifiers; includes `<stdint.h>` |
| `README.md` | this document |

All headers are header-only: no function prototypes, no external symbols, no
linkable libc dependencies. There are no `string.h`/`memcpy`, `stdlib.h`/
`malloc`, or `stdio.h` declarations — nothing in this profile can link them.

## Deliberately omitted headers

The C11 freestanding header set is `<float.h>`, `<iso646.h>`, `<limits.h>`,
`<stdalign.h>`, `<stdarg.h>`, `<stdbool.h>`, `<stddef.h>`, `<stdint.h>`,
`<stdnoreturn.h>` (plus conditional `<stdatomic.h>`). For this integer-only
profile the following are intentionally **not provided as working headers**:

- **`<stdarg.h>`** — variadic functions are rejected by the backend
  (`src/wasm_backend.cpp` fails on `sig.variadic`; the Wasm driver rejects
  hosted/variadic setups). There is no `va_list` representation and no
  argument-staging memory/stack, so `va_start`/`va_arg`/`va_copy`/`va_end`
  cannot be expressed. It is **excluded** (no stub is shipped, to avoid a
  misleading `va_list` that pretends to work) and documented here.
- **`<float.h>`** — the profile has no floating-point types in the frontend or
  backend (Wasm emits only `i32`/`i64`), so describing IEEE-754 format
  characteristics would imply support that does not exist.
- **`<stdatomic.h>`** — no atomics in the backend (`scalar()` rejects
  `is_atomic`); the Wasm driver sets `native_atomics = false`.
- **Hosted headers** (`<stdio.h>`, `<stdlib.h>`, `<string.h>`, `<time.h>`,
  `<wchar.h>`, etc.) — require a linkable libc, `FILE`/IO, heap, and linear
  memory/imports, all absent from the profile.
- **`inttypes.h` functions and `imaxdiv_t`** — `<inttypes.h>` is a hosted
  header; only its pure format macros are provided here (no `imaxabs`,
  `imaxdiv`, `strtoimax`/`wcstoimax`, etc., and no aggregate `imaxdiv_t`).

## What is unsolvable without compiler changes

These are **not** fixable within a header-only stdlib; they require backend /
frontend / predefined-macro changes, which are out of scope for this package:

1. **`va_list` / `va_arg` and a working `<stdarg.h>`** — needs a defined
   variadic ABI (how extra arguments are staged and addressed) plus a memory
   model to hold them. The Wasm backend explicitly rejects variadic
   signatures, and the profile forbids linear memory / general pointers.
2. **Floating-point (`<float.h>`, `FLT_*`/`DBL_*`, `float`/`double`)** —
   needs FP types, FP operations and FP Wasm value emission (`f32`/`f64`) in
   the compiler; the integer profile has none.
3. **Atomics (`<stdatomic.h>`)** — needs atomic operations and a memory model
   in the backend.
4. **Any hosted function that links** (`memcpy`, `malloc`, `printf`, ...),
   `FILE`/IO and heap — need a libc/runtime, imports or WASI, and linear
   memory, which the profile explicitly forbids.
5. **`offsetof` usability and aggregate types generally** — the Wasm path has
   no aggregate/struct support; the `offsetof` macro is defined (frontend
   builtin) but cannot be applied to a supported type in this profile.
6. **Correct `long`/pointer widths themselves are a compiler property**, not
   something a header controls. These headers only *describe* the compiler's
   ILP32 model; they cannot change `__SIZEOF_LONG__`, `__ILP32__`, the native
   `__LP64__` default, or the baked-in `size_type()` result. In particular,
   we deliberately did **not** redefine any predefined macro; the wasm32
   preset (`__ILP32__`, `__SIZEOF_*__`, signed char, `__STDC_HOSTED__ = 0`)
   is produced by the driver.

## Relationship to the native stdlib

`stdlib/include` and `stdlib/freestanding/include` describe the bundled Linux
LP64 targets (`long` 64-bit, `size_t = unsigned long`, `int64_t = long`,
`__LP64__`, `__linux__`, `PRId64 = "ld"`, etc.). Those are **preserved
unchanged**. This `wasm/` package is a separate, parallel set tuned to ILP32
and is selected only by explicitly adding its `include/` directory with `-I`.
