# Optional QMR preprocessing

`QmrTemplate` renders trusted QMR templates to TeX source, without changing
the normal QuoinTeX input path. For example:

```cpp
quointex::templating::QmrTemplate template_engine;
moonstone::qmr::Context data{{"name", "Ada"}};
auto source = template_engine.render("\\textbf{ {{ data.name }} }", data, "letter.qmr");
// Pass source to the engine's compile_string(source) only after render succeeds.
```

In a parent build, first provide `Moonstone::Qmr` using the in-tree
`moonstone/qmr` CMake project, then add this directory with `add_subdirectory`
and link the consumer against `quointex_qmr_template`. No shared build or
engine file is modified here; the CLI and engine do **not** automatically
invoke this adapter. Integration must explicitly select templating, obtain
the context and source, catch rendering exceptions (including
`moonstone::qmr::Error` and other `std::exception`s), and feed the result to
the correct engine API. The current public engine namespace and the modified
implementation namespace must be reconciled by that integration.

The adapter always selects QMR's plain codec: it does **not** escape TeX
metacharacters. Untrusted values can inject TeX commands; validate or escape
them according to their exact TeX context before rendering. QMR templates
execute Lua and are not a security sandbox. Never treat untrusted templates as
safe. QMR limits and custom in-memory include resolvers can be provided through
`Options`; `render_file` uses QMR's filesystem include handling and optional
root. Diagnostics refer to templates during rendering, but subsequent TeX
errors refer to the rendered source, not a template source map.

Standalone adapter tests (using vendored Lua and Kaguya):

```sh
cmake -S quoinstone/templating -B /tmp/opencode/quointex-qmr
cmake --build /tmp/opencode/quointex-qmr
ctest --test-dir /tmp/opencode/quointex-qmr --output-on-failure
```

QMR requires C++20 and the in-tree vendor sources. Do not link duplicate Lua
VM copies into the same executable; see `moonstone/qmr/README.md`.
