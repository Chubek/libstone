# Opt-in CCAMR source extensions

`script_sources.hpp` provides a standalone, in-process source transform. A host
registers class and package **source strings** using `add_class` and
`add_package`. `\quoinclass{name}` and `\quoinpackage{name}` evaluate those
strings; `\quoinccamr{source}` evaluates inline source. Every script must
return a string, which is inserted verbatim as TeX source. Missing names,
malformed commands, evaluation failures and non-string results throw. Duplicate
registration is rejected. Each occurrence evaluates again; there is no package
deduplication, option passing, filesystem lookup, or automatic class selection.

For the source-level `quoinlatex::Runtime`, an owner can register a transform
before calling `prepare`, for example:

```cpp
auto scripts = std::make_shared<quoinlatex::ScriptSources>();
scripts->add_package("demo", "return 'hello'");
runtime.sdk().add_transform([scripts](const std::string& s) {
    return scripts->transform(s);
});
```

Include `<memory>`, `quoinlatex.h`, and this header, and compile with
`headstone/CCAMR/include` on the include path. The native `quotex::LatexRuntime`
can use the same callback via `set_source_transform`; `compile_string` and
`compile_file` report transform errors and return failure. Both profiles keep
script evaluation opt-in. The host chooses the lifecycle, capability policy,
and ordering relative to other transforms. Generated text is not rescanned
for evaluation. A plain TeX host can prepare its input with `quointex::SDK`
before passing it to `quotex::Engine::compile_string`. The simple
braced-argument scanner counts
every brace, including braces in Lua strings and comments; unbalanced braces
cannot be used inline. It recognizes ordinary TeX comments and control
sequences but is not a catcode-aware TeX parser.

CCAMR implements a subset of Lua and is not a security sandbox. Its default
host capabilities are denied; callers may configure the engine explicitly.
Only trusted scripts and generated TeX should be used.

`xtl_script_sources.hpp` provides a separate opt-in Xtl transform with the
same registration and SDK callback pattern. It recognizes `\quoinxtl{source}`,
`\quoinxtlclass{name}`, and `\quoinxtlpackage{name}`. An interpreter persists
across invocations; each successful evaluation inserts its result as TeX.
Errors throw, and Xtl has filesystem and other host access: use trusted scripts
only. The same scanner and single-pass limitations described above apply.
Link the host with `Xtl::xtl` and include the Xtl public headers.

The explicit adapter commands do not change the behavior of
`\documentclass` and `\usepackage`. The retired `domil` and `domscript`
environments and Domscript-backed `.sty` bridge descriptors are compilation
errors. To migrate a document, translate the script to the chosen language
and return the TeX source to insert, or write that TeX directly.

Standalone test from the repository root:

```sh
c++ -std=c++20 -Iheadstone/CCAMR/include quoinstone/latex/extensions/script_sources_test.cpp -o /tmp/opencode/quoinlatex-script-test
/tmp/opencode/quoinlatex-script-test
c++ -std=c++20 -Iheadstone/CCAMR/include quoinstone/latex/extensions/script_sources_sdk_test.cpp quoinstone/core/expander.cpp -o /tmp/opencode/quoinlatex-script-sdk-test
/tmp/opencode/quoinlatex-script-sdk-test
```
