# Reusing a KernCC context

`kerncc_get_parameters(ctx, &params)` copies the current scalar configuration
into a full `kerncc_parameters` structure. Modify the copy and pass it to
`kerncc_configure`; an invalid configuration leaves the previous one intact.
This structure does not contain include paths, defines, exports or filters.
For example:

```c
kerncc_parameters params;
if (kerncc_get_parameters(ctx, &params)) {
    params.collect_analysis = 1;
    if (!kerncc_configure(ctx, &params)) {
        /* kerncc_error(ctx) describes the error */
    }
}
```

`kerncc_clear_filters(ctx)` removes all registered filters, without freeing
their borrowed user data or changing the scalar configuration or other lists.
In C++, `Compiler::clear_filters()` does the same. Neither operation may be
called on a context from its own filter callback. As with other context
operations, callers must synchronize concurrent access.

After building the shared SDK, run the focused integration checks with
`sh millstone/kerncc/tests/sdk_options_check.sh`. Set `BUILD` and
`JSON_INCLUDE` if using nondefault locations.
