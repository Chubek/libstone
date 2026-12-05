# Aurocks native extension SDK

Include `aurocks/SDK.hpp`, link `Aurocks::SDK` (an alias for `Aurocks::Compiler`),
and register C++20 callbacks with an `aurocks::sdk::Registry`. Call
`aurocks::sdk::compile` with the registry and the usual compiler options. Each
call parses the canonical `.g` syntax and returns the usual `aurocks::Result`.

```cpp
#include <aurocks/SDK.hpp>

aurocks::sdk::Registry extensions;
extensions.addDirective("compact", {
    {},
    [](const aurocks::Directive&, aurocks::Rule& rule, aurocks::sdk::Diagnostics&) {
        rule.directives.push_back({"prefer", {}, rule.location});
    },
});

auto result = aurocks::sdk::compile(R"(
%start start
start: 'ab' %compact | 'a' 'b';
)", extensions);
```

Registration returns `false` for invalid names, built-in names, duplicates,
or missing required callbacks. Directive names are registered in lowercase
and without `%`; the grammar reader normalizes directive names to lowercase.
Other names are case-sensitive. An extension name starts with an ASCII letter
or `_` and continues with ASCII letters, digits, or `_`. Names other than
directive names may also contain `-`.

## Extension points

| Register with | Select with | Callback receives / provides |
| --- | --- | --- |
| `addDirective` | `%name arguments` | A global handler edits `Grammar`; a production handler edits its `Rule`. Both see the original directive location and trimmed raw arguments. |
| `addRewriter` | `%rewriter name` | Edits `Grammar`, including its start symbol and set of productions. The directive is a singleton. |
| `addProcessor` | `%processor name` | Runs a grammar pass, such as a validation or lowering. Top-level declarations can repeat and run in declaration order. |
| `addLexer` | `%lexer name` | Prepares scanner rules in `Grammar` and can supply scanner C source for a custom generator. The directive is a singleton. |
| `addDisambiguator` | `%disambiguator name` or `Options::disambiguator` | Chooses a built-in ambiguity policy, can score production alternatives, and can supply custom runtime C source. |
| `addAlgorithm` | `%algorithm name`, `%algo name`, or `Options::algorithm` | Analyzes the grammar, provides state and conflict counts, and optionally validates and generates C for a custom runtime. |

Grammar directives run first. Production header annotations are copied to
each alternative by the canonical frontend, so a registered production
handler runs once per matching alternative. A phase reads a snapshot of its
declarations; adding a directive from its own callback does not recursively
invoke it. Unsupported directives are still metadata. The rewriter,
processors, and lexer run next. The compiler then builds `%fault` rules,
applies host-supplied Lua as usual, and runs the selected native disambiguator.
Use `Grammar::directives` to introduce `%fault` declarations; `Grammar::faults`
is derived by the compiler.

An explicit algorithm or disambiguator option takes precedence over its `.g`
declaration, just as with built-in choices. Selection of native extensions
requires the supplied registry. The standard CLI and C API continue to
compile built-in profiles. Lua retains the `lua` name and its separate sandbox.

Production scores add canonical `%priority` annotations using zero-based
indices in `Grammar::rules`. You cannot score an alternative twice or
replace its explicit `%priority` or `%dprec`. The backend uses the selected
built-in policy and `Result::analysis.disambiguator` reports the native
extension name.

## Scanner and parser generation

A lexer can lower a lexical convention to canonical `SymbolKind::literal`,
`SymbolKind::regex`, and `Grammar::skip`; the built-in runtimes can consume
those rules directly. Return an empty string when matching is fully described
by the lowered grammar. To implement matching outside the built-in scanners,
return C source and select an algorithm with a generator. The generator
consumes `Generation::lexer_source` and can similarly use
`Generation::disambiguator_source`. Source fragments alone do not modify a
built-in parser.

An algorithm's analyzer returns its state and conflict counts (`%expect`
checks those conflicts) and can pass typed data to its generator via
`AlgorithmAnalysis::data` and `std::any_cast`. An algorithm with no generator
uses the selected backend's built-in runtime. A custom generator returns an
entire C translation unit and is responsible for emitting runtime entry
points, actions, and any grammar features it supports. It can reject
unsupported features in its analyzer or validator. The optional validator
also runs in check-only mode; the generator runs only when emitting output.
The stock compiler still validates canonical grammar structure, regexes,
action references, and entry point spelling.

Callbacks append diagnostics with `Severity::warning` or `Severity::error`.
An error or callback exception ends that compilation with no output.
Callback arguments are borrowed for the call. Keep mutable analysis
data within the compilation, register callbacks before concurrent use,
and synchronize any shared mutable state in a callback. Native SDK code
runs with the privileges of the embedding process.

## Build and run the example

From the repository root:

```sh
cmake -S cornerstone/Aurocks -B build/aurocks -DLIBSTONE_BUILD_TESTS=ON
cmake --build build/aurocks --target aurocks_sdk_example
ctest --test-dir build/aurocks -R '^aurocks\.sdk$' --output-on-failure

build/aurocks/aurocks_sdk_example canonical > canonical.c
build/aurocks/aurocks_sdk_example custom > custom.c
cc -std=c99 -c canonical.c custom.c
```

In [`example.cpp`](example.cpp), `canonical` uses a grammar directive, a
production directive, a rewriter, a processor, a digit-class lexer, and a
disambiguator with the built-in Earley runtime. `parse_start(" 9")` returns
the string `"chosen"`. `custom` generates a one-byte parser with an
ASCII case-folding scanner, so `parse_sample("X")` matches the grammar's
literal `x`. Each translation unit supplies the common `yyparse` entry
point and should be linked into a separate program.
