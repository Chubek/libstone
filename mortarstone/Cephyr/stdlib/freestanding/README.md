# Cephyr freestanding headers

This directory is the default `include_mode = "freestanding"` view. It exposes
exactly the C11 §4p6 freestanding headers:

`<float.h>`, `<iso646.h>`, `<limits.h>`, `<stdalign.h>`, `<stdarg.h>`,
`<stdatomic.h>`, `<stdbool.h>`, `<stddef.h>`, `<stdint.h>`, `<stdnoreturn.h>`.

Each file is a thin wrapper around the corresponding bundled header in
`stdlib/include`, so the definitions stay in one place. Hosted headers such as
`<stdio.h>`, `<stdlib.h>`, `<string.h>`, and `<assert.h>` are deliberately not
visible. Provide them explicitly with `-I`/`-isystem` (and a matching runtime)
or select a hosted environment.

If a custom `stdlib_root` has no `freestanding/include` directory, Cephyr adds
no default headers at all; it never falls back to the hosted include tree.
