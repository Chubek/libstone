# Native extensions and foreign calls

The embedding API is still ABI version 1. Its existing `seq_register` and
`seq_bind_foreign` functions continue to register C callbacks. The two
interfaces below are additive; loading an extension does not implicitly bind
an IR external, and binding an external does not register extension commands.

## Extension descriptor, version 1

Include `sequentir/extension.h`. A module exports
`seq_extension_query_v1` using `SEQ_EXTENSION_EXPORT` and C linkage
(`extern "C"` in C++). The query returns a descriptor whose `abi_version`
is `SEQ_EXTENSION_ABI_VERSION` and whose `struct_size` is
`sizeof(seq_extension_v1)` (or larger if compatible fields follow that
prefix). An incompatible version, incomplete prefix, invalid export, or
duplicate name fails registration. Export names share the same namespace as
`seq_register` and standard libraries. Extension names have a separate
namespace for lifecycle operations. Names are case-sensitive.

```c
#include <sequentir/extension.h>

static int host_version(void *state, const seq_extension_host_v1 *host,
                        seq_context *ctx, const char *input,
                        seq_sink output, void *user) {
    (void)state;
    return host->core(ctx, "version", input, output, user);
}

SEQ_EXTENSION_EXPORT const seq_extension_v1 *seq_extension_query_v1(void) {
    static const seq_extension_export_v1 entries[] = {
        {"example.version", host_version}
    };
    static const seq_extension_v1 descriptor = {
        SEQ_EXTENSION_ABI_VERSION, sizeof(seq_extension_v1), "example",
        sizeof(entries) / sizeof(entries[0]), entries, NULL, NULL
    };
    return &descriptor;
}
```

The host calls `seq_load_extension(ctx, path)` or, for linked-in code,
`seq_register_extension(ctx, descriptor)`. A dynamic module can use the host
function table without linking its own copy of SequentIR or requiring the
executable to export its symbols. On success, the host calls
`seq_invoke(ctx, "example.version", "", sink, user)` as with any other command.

The descriptor, names, and export table are copied before registration
returns. Registration validates every export before `initialize` runs. The
optional initializer receives a private state slot initially set to `NULL`.
The exports become callable after the initializer returns zero. On failure,
no exports are registered; if provided, `finalize` receives the state left
by the initializer, which may be `NULL` or partially initialized.
Every invocation receives the state for its context, the host function
table, and a borrowed context/input/output.

`seq_unload_extension(ctx, name)` removes the exports before calling the
optional finalizer and releasing the loader reference. Context destruction
does the same in reverse registration order. A module remains resident while
any other loader reference is live, including an independent native foreign
binding. Loader changes and context destruction cannot run from a callback or
lifecycle hook on the same context. Contexts still require external
synchronization if shared across threads. Hooks and callbacks should not let
exceptions cross the C interface.

## Typed foreign calls

Include `sequentir/interop.h`. `seq_bind_native_foreign` resolves the
specified symbol in a shared library and prepares a libffi call interface
using the host's default C calling convention. The binding is keyed by the
IR external name. Before each call it checks the external declaration's C
symbol, return type, arity, and argument types against the bound signature.
Bindings are independent of the Python names in the declaration, and share
the external-name namespace with `seq_bind_foreign`.

| IR scalar | Signature tag | Native C type |
| --- | --- | --- |
| `u32` | `SEQ_FFI_U32` | `uint32_t` |
| `bool` | `SEQ_FFI_BOOL` | `uint8_t` restricted to 0 or 1 |

For `extern adjust u32 my_adjust example adjust u32 bool`, the function must
have the prototype `uint32_t my_adjust(uint32_t, uint8_t)`. The host binds it
before evaluating the module:

```c
const seq_ffi_type args[] = {SEQ_FFI_U32, SEQ_FFI_BOOL};
int status = seq_bind_native_foreign(ctx, "adjust", "/path/to/library.so",
                                      "my_adjust", SEQ_FFI_U32, args, 2);
```

The array is copied. A zero-argument function can pass `NULL, 0`.
Booleans are checked in both directions. The library stays loaded until its
context is destroyed. Native calls are in-process and require a trusted
library and an accurate prototype. The loader cannot infer C prototypes from
symbols. In particular, SequentIR's C89 emitter uses `unsigned long` in
generated prototypes; use a fixed-width adapter when exposing the same
implementation to both interfaces. Pointers, aggregates, variadic
functions, and alternate calling conventions are outside this scalar ABI.

Registration and loading functions return zero on success or nonzero on
failure; retrieve diagnostics with `seq_error(ctx)`. On a failed registration
the attempted names remain available. On a failed invocation no evaluator
result is emitted; side effects already performed by called code are its own.

## Memory helpers

`seq_memory_copy(ctx, destination, destination_offset, source, source_offset,
length)` copies a byte range between existing regions. It uses a snapshot, so
overlapping ranges work in either direction. A failed range check leaves the
destination unchanged. Zero-length copies still validate both regions and
allow offsets exactly at the end.

The textual operations are `std.memory.copy` (five unsigned decimal fields in
the same order as the C arguments after the context) and `std.memory.align_up`
(an offset and a nonzero power-of-two alignment, returning the aligned
offset). Alignment is checked using Firestone's memory helper, including
integer overflow, and does not allocate or access a region.
