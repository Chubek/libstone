# QMR document transform

`qmr_document.hpp` connects the existing QMR template adapter to
`quoinstone::document::Compiler`. The caller must explicitly call
`quoinstone::integrations::enable_qmr_document(compiler, context, options, name)`
before compiling. The entire input is rendered once as QMR, before TeX script
processing and parsing. Context, options and diagnostic name are captured by
value; register a new compiler to change them. Rendering errors stop compilation.
Includes work only through an explicitly supplied QMR resolver.

Templates execute Lua and must be trusted; neither QMR nor the TeX compiler is
a security sandbox. Interpolation uses QMR's plain codec, not TeX escaping:
untrusted context values can inject TeX commands. Resolver callbacks are host
code and may grant filesystem or other access; the caller owns their policy and
thread safety. QMR resource limits apply, but are not an isolation boundary.
Generated TeX diagnostics are not mapped back to template source.

## CLI

When built with the optional adapter, both `quointex` and `quoinlatex` accept
`--trusted-qmr` to render every input as a template. Repeat
`--qmr-var NAME=VALUE` to supply string values, accessed as `data.NAME`.
The variables require `--trusted-qmr`; duplicate names are rejected. Values
are command-line arguments and may be visible to other users or in shell
history, so do not pass secrets this way. For example:

```sh
quointex --trusted-qmr --qmr-var name=Ada -f text -o - letter.qmr
```

The CLI supplies no include resolver, so includes fail explicitly. Template
diagnostics use `<command-line-template>` rather than the input file name;
the compiler transform interface does not receive the file name. The same
context applies to all input files. No package discovery is provided. Neither
the filename nor the presence of QMR syntax enables QMR automatically.

The CMake build enables the CLI adapter with `-DQUOINSTONE_ENABLE_QMR=ON`;
it is off by default. When disabled, the CLI rejects the flag explicitly.
The standalone test project also demonstrates manual wiring. The SDK adapter
header currently lives in the source tree, not the installed SDK. The POSIX
Makefile does not yet provide this optional adapter.

Standalone end-to-end test from the repository root:

```sh
cmake -S quoinstone/integrations/qmr_document_test -B /tmp/opencode/qmr-document-test
cmake --build /tmp/opencode/qmr-document-test --target qmr_document_test quointex quoinlatex qmr_disabled_cli -j2
ctest --test-dir /tmp/opencode/qmr-document-test --output-on-failure
```

The test uses Python 3 and the in-tree QMR/Lua dependencies. Applications must link
`Quoinstone::Document` and `quointex_qmr_template` and avoid duplicate Lua
VM copies as described in `quoinstone/templating/README.md`.
