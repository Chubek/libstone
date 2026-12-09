# QMR guide

QMR renders text templates containing Lua expressions and statements. Start
with the runnable files in [examples/](examples/README.md); their reference
outputs are in [examples/expected/](examples/expected/).

This guide uses the **native C++20/Lua backend** and its CMake-built `qmr`
command. It uses only LibStone's vendored Lua and Kaguya, not system Lua.
The separate [Tilly/Mune CLI](tilly/README.md) implements the same basic template
notation but has a narrower runtime and different limits. Select that command
explicitly; the C and C++ embedding APIs described here use the native backend.

## 1. Build and render your first template

Run these commands from the **LibStone repository root**, with CMake 3.20+,
a C/C++20 toolchain, and the existing `third_party/lua`, `third_party/kaguya`
and `third_party/klib` trees:

```sh
cmake -S moonstone/qmr -B build-qmr -DCMAKE_BUILD_TYPE=Debug \
  -DQMR_BUILD_TOOLS=ON -DQMR_BUILD_TESTS=ON -DQMR_BUILD_EXAMPLES=ON
cmake --build build-qmr --parallel
ctest --test-dir build-qmr --output-on-failure

QMR=./build-qmr/qmr
EXAMPLES=moonstone/qmr/examples
"$QMR" "$EXAMPLES/greeting.qmr" --define name=QMR
```

Output:

```text
Hello, QMR!
```

The template is:

```qmr
Hello, {{ qmr.default(data.name, "world") }}!
```

Without `--define`, it says `Hello, world!`. Ordinary strings are HTML-escaped
by default:

```sh
"$QMR" "$EXAMPLES/greeting.qmr" --define 'name=Ada & Grace'
```

This produces `Hello, Ada &amp; Grace!`, followed by a newline.
`--define` always creates a **string**, even for `count=2` or `active=false`.
Use JSON input for typed numbers and booleans.

## 2. Template syntax and data

| Form | Meaning |
| --- | --- |
| `{{ expression }}` | Evaluate a scalar and escape with the selected codec |
| `{{{ expression }}}` | Emit a scalar without escaping |
| `{% statement %}` | Execute Lua; does not itself emit text |
| `{# comment #}` | Emit nothing |
| `{{- expression -}}` | Trim adjacent template whitespace |
| `{% include 'item.qmr', {item=value} %}` | Render a partial with explicit variables |

Control flow uses **Lua syntax**, including `then`, `do`, and `end`:

```qmr
{% if data.active then %}Active{% else %}Paused{% end %}
{% for i, item in ipairs(data.items) do %}{{ i }}: {{ item.name }}
{% end %}
```

There are no Jinja-style filters or automatic object serialization.
Use `data.user.name` for object fields and `data.items[1]` for the first array
element. Quoted strings, long-bracket strings and Lua comments inside tags
can contain template delimiters.

`data` is the explicit host-provided model. C++ supports null, booleans,
integers, doubles, strings, arrays, objects and trusted `SafeHtml`.
JSON null becomes Lua nil; null array elements therefore become holes and
should not be traversed with `ipairs`. Interpolation accepts scalar values,
not arbitrary tables: select a field, loop, or explicitly join string entries
with `table.concat`.

Useful helpers:

- `qmr.default(value, fallback)` replaces nil, false **and empty strings**.
  It preserves zero. If false is meaningful, test `value == nil` instead.
- `qmr.escape_url(text)` percent-encodes a URL query component, not a whole URL.
- `qmr.escape_html(text)` returns an escaped string. Feeding it through
  ordinary HTML interpolation escapes it again; normally just use `{{ text }}`.
- `qmr.safe_html(text)` explicitly trusts markup; it does **not** sanitize it.

The native engine provides `math`, `string`, `table` and `utf8`. General file,
OS, module-loading and code-loading APIs are not provided.

## 3. JSON input, loops and includes

```sh
"$QMR" "$EXAMPLES/layout.qmr" --data "$EXAMPLES/data.json" \
  --root "$EXAMPLES"
```

`data.json` supplies a title and an array of names. The page loops through
the array and calls `item.qmr`:

```qmr
{% for _, item in ipairs(data.items) do %}
  {% include 'item.qmr', {item=item} %}
{% end %}
```

The partial reads its explicit argument:

```qmr
<li>{{ vars.item }}</li>
```

Includes share `data`, but **do not inherit the parent's Lua locals**.
Pass locals through the second argument and read them through `vars` in the
partial. Nested includes temporarily replace `vars`; the previous table is
restored when they return, including on failure.

The filesystem resolver interprets include names relative to the including
template. The default root is the main template's directory. `--root` sets
the containing tree; it does not change how the CLI locates the main path.
Absolute include paths, `..`, symlink escapes, missing includes, cycles and
excessive include depth fail instead of silently emitting nothing.
`item.qmr` is not meant to be rendered directly without `vars`.

The CLI accepts only a JSON **object** at the root and rejects duplicate keys,
trailing content, invalid JSON and oversized/deep input. Definitions override
JSON fields regardless of flag order:

```sh
"$QMR" "$EXAMPLES/greeting.qmr" --data "$EXAMPLES/data.json" \
  --define name=Override
```

## 4. Text, JSON and XML output

Select the codec for the intended output. Codecs escape interpolated values;
they do not validate or serialize the complete document.

### Plain text

```sh
"$QMR" "$EXAMPLES/report.qmr" --data "$EXAMPLES/report.json" --codec plain
```

This shows a local variable, a boolean branch and a loop. The output retains
literal `&`, `<` and quotes. `--no-escape` is another way to select plain output;
do not use it as a shortcut for generating HTML with untrusted data.

### JSON

```sh
"$QMR" "$EXAMPLES/response.qmr" --data "$EXAMPLES/report.json" --codec json
```

The JSON codec emits complete quoted string literals, numbers, booleans and
`null` for nil. **Do not add quotes around an interpolation**:

```qmr
{"title": {{ data.title }}, "active": {{ data.active }}}
```

`response.qmr` explicitly loops over items and inserts commas only between
elements. An empty array emits `[]`. It does not try to interpolate a table
as a JSON object. Use a host JSON serializer for arbitrary structures.
JSON output intended as a standalone document is not automatically safe to
embed in an HTML `<script>` element.

### XML

```sh
"$QMR" "$EXAMPLES/catalog.qmr" --data "$EXAMPLES/report.json" --codec xml
```

XML interpolation escapes `&`, `<`, `>`, double quotes and apostrophes, making
the example's text and quoted attributes work. It does not check XML character
legality, element names, document structure or schemas.

## 5. HTML trust and whitespace

```sh
"$QMR" "$EXAMPLES/escaping.qmr"
"$QMR" "$EXAMPLES/whitespace.qmr"
```

The first example contrasts ordinary escaped text with raw interpolation and
`qmr.safe_html`, using **only fixed, author-owned markup** for the latter two.
It also encodes a query component inside a fixed, quoted `href`.

HTML escaping is not URL scheme validation or a JavaScript/CSS escaper.
Keep attributes quoted, validate any complete URLs independently, and do not
insert ordinary HTML-escaped values into script, style, tag-name or attribute-name
positions. Never mark arbitrary user input as `SafeHtml`.

`SafeHtml` bypasses escaping only under HTML/plain codecs; JSON/XML still escape
it. Triple braces bypass **every** codec and can break any output format.

The whitespace example emits exactly `ABC` plus a newline. A `-` immediately
inside either side of a tag removes adjacent whitespace on that side, including
newlines. Avoid trimming indentation/newlines that matter in plain-text output.

## 6. Embed from C++ or C

The first build command enables two runnable, self-checking programs:

```sh
./build-qmr/qmr_embed_cpp
./build-qmr/qmr_embed_c
```

[`examples/embed.cpp`](examples/embed.cpp) constructs a nested typed model,
uses a fixed virtual include resolver, trusts a host-owned markup constant,
shares a compiled-template cache across two renders, configures resource limits,
and handles a source-mapped error. Each render still creates a fresh Lua VM:
the cache stores compiled programs, **not** Lua globals or rendered results.

In another CMake project, use the existing targets (substitute your checkout's
path):

```cmake
cmake_minimum_required(VERSION 3.20)
project(MyRenderer LANGUAGES C CXX)
include(GNUInstallDirs)
add_subdirectory(/path/to/libstone/moonstone/qmr qmr)
add_executable(my_renderer main.cpp)
target_link_libraries(my_renderer PRIVATE Moonstone::Qmr)
```

Include `<qmr/Qmr.hpp>`. The simplest native file render is:

```cpp
using namespace moonstone::qmr;
Context model{{"name", "Ada & Grace"}};
const auto text = Engine{}.render_file(
    "moonstone/qmr/examples/greeting.qmr", model, "moonstone/qmr/examples");
```

`render(source, model, name)` renders in-memory text. `render_file(path, model,
root)` adds a bounded filesystem resolver unless you already supplied one.
A custom `Options::resolver` must enforce its own source-access policy and
return a stable `Source::name` for cycle detection and diagnostics.

`compile(source, name, limits)` is a separate, pure template-to-Lua compiler.
It returns `Program::lua_source` and a line map, without executing Lua or fully
checking Lua syntax. Link `Moonstone::QmrCompiler` if that is all you need.
`Engine` handles Lua loading and execution; there is no public render-`Program`
overload. Use `Options::cache` to reuse compiled templates by exact name and
source text. Changed text gets a new entry; old entries remain until eviction
or explicit `invalidate`/`clear`. There is no filesystem modification watcher.

[`examples/embed.c`](examples/embed.c) demonstrates `<qmr/qmr_abi.h>`.
Check `qmr_abi_version()` against `QMR_ABI_VERSION`, create an engine, provide
flat string key/value arrays, check the return code, and release returned output
and error buffers with `qmr_free`. Destroy the engine with
`qmr_engine_destroy`. Use the C++ API for arrays or nested objects.
Link C consumers to `Moonstone::Qmr` as well; the implementation requires the
C++ runtime and vendored Lua.

## 7. Errors, limits and verification

```sh
"$QMR" "$EXAMPLES/layout.qmr" --data "$EXAMPLES/data.json" --check
"$QMR" "$EXAMPLES/greeting.qmr" --define name=QMR --max-output 4
```

The first prints `OK`. **`--check` executes the template**, including includes;
it is not a parse-only operation. The second fails with a nonzero exit status
and an output-limit diagnostic, rather than returning a truncated document.
Successful CLI renders write stdout; errors go to stderr.

Native template diagnostics include the original name and a 1-based position,
for example `broken.qmr:1:1: QMR_EVALUATE: ...`. Included-template errors retain
their own source identity. Catch `moonstone::qmr::Error` for structured code,
file, line and column; also handle `std::exception` for file/host failures.

`Options::limits` bounds source/generated code, output, context depth/bytes,
template nodes, includes, Lua instructions, VM allocation and render duration.
Defaults include 1 MiB per template, 4 MiB output, 16 include levels, two million
instructions, 64 MiB Lua VM memory and a five-second deadline. Deadline checks
run from the VM instruction hook, not a preemptive watchdog. The Lua allocation
quota does not cap all host allocations.

Templates execute trusted Lua code. These limits and the reduced API are
**not a security sandbox**. Use OS/process isolation and independent resource
controls for hostile templates.

CTest checks the example outputs byte-for-byte, exercises CLI edge cases, and
runs the embedding programs when enabled. The existing compiler, runtime,
lexer and ABI suites remain in the same build. For the broader GCC/Clang,
Debug/Release and sanitizer matrix, see [scripts/verify.sh](scripts/verify.sh)
and the [README](README.md).
