# QMR examples

Start with the [guide](../GUIDE.md). Commands there run from the LibStone root.

| Example | Input | What it demonstrates |
| --- | --- | --- |
| `greeting.qmr` | `--define name=QMR` | Scalar interpolation and a default |
| `layout.qmr`, `item.qmr` | `data.json` | Loops, includes and explicit `vars` |
| `report.qmr` | `report.json`, plain codec | Locals, conditionals and text output |
| `response.qmr` | `report.json`, JSON codec | Quoted scalar values and array separators |
| `catalog.qmr` | `report.json`, XML codec | XML text and quoted attributes |
| `escaping.qmr` | None, HTML codec | Escaped strings versus explicitly trusted markup |
| `whitespace.qmr` | None | Comments and whitespace trimming |
| `embed.cpp` | Built-in C++ model | Typed context, virtual includes, caching, limits and errors |
| `embed.c` | Built-in string model | Versioned C ABI and buffer ownership |

`item.qmr` is a partial, not a standalone page: its caller supplies `vars.item`.
`expected/` contains the exact CLI output for the documented default inputs.

## Example contracts and verification

These are trusted templates, not a new template engine or a sandbox. Keep
ordinary input in `data`/`vars`; never concatenate model values into Lua source.
Only fixed, author-controlled markup is marked trusted in these examples.
Choose the codec explicitly for non-HTML output. JSON strings are interpolated
without extra surrounding quotes; object and array structure remains the
template author's responsibility.

Includes stay inside the example directory. The virtual resolver in `embed.cpp`
accepts only a fixed name and returns a stable identity; a missing name is a
failure, not empty output. A failed render produces an error rather than usable
partial output. The C example frees returned buffers on both success and failure.

CTest compares each complete CLI render with its checked-in expected output,
checks string overrides, the empty-list branch, `--check`, and output-limit
failure. With `QMR_BUILD_EXAMPLES=ON`, it also runs both embedding programs,
including the C++ program's checked error path. Run:

```sh
cmake -S moonstone/qmr -B build-qmr -DQMR_BUILD_EXAMPLES=ON
cmake --build build-qmr --parallel
ctest --test-dir build-qmr --output-on-failure
```

The CLI golden-output tests target the native `qmr` executable. Tilly/Mune has
its own compatibility suite; do not assume all native Lua library functions
are available there. See [the backend notes](../tilly/README.md).
