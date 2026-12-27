# Pascal frontend profile

This intentionally defined Pascal language subset is an independent Shiba30
frontend, not a C23 dialect, native compiler, runtime, or complete ISO Pascal or
Free Pascal implementation. It uses only Shiba30's public C ABI. The C++20
header `shiba30/pascal.hpp` contains the reference implementation and can be
used by other SDK consumers or as a model for further frontend profiles.

## Embedding

```cpp
#include <shiba30/pascal.hpp>
#include <memory>
#include <iostream>

int main() {
    std::unique_ptr<sh_context, decltype(&sh_free)> ctx(sh_new(), sh_free);
    if (!ctx || !shiba30::frontend::install_pascal(ctx.get())) return 1;
    sh_options options{};
    options.target = "graph";
    options.format = "json";
    options.sink = "memory";
    if (!shiba30::frontend::compile_pascal(ctx.get(),
            "program Demo; var x: integer; begin x := 42 end.",
            "demo.pas", options)) {
        std::cerr << sh_error(ctx.get()) << '\n';
        return 1;
    }
    size_t size = 0;
    const auto *out = static_cast<const char *>(sh_output(ctx.get(), &size));
    std::cout.write(out, size);
}
```

Install into a fresh context. `install_pascal` registers the independent
`pascal` language service, AST contracts, semantic provider, structured
message descriptors, `SH_ADAPT` callback and fresh-context repair validator;
it selects the registered parser and semantic provider. It does not need
private Shiba30 headers. `compile_pascal` disables the C preprocessor; callers
using the C ABI directly should set `sh_options.no_preprocess = 1`. Installation
failure should result in discarding the context. Repeated compilations in the
same successfully installed context reset translation-local state.

## Language contract

- A single named `program` with optional constant, type-alias, and variable
  declaration sections, nested procedures and functions, and a final `begin`
  / `end.` body. Declaration sections appear in that order. Routines have
  value and `var` parameters; recursion, lexical scope and case-insensitive
  identifiers are supported. Routine declarations are visible sequentially;
  no forward declarations.
- Scalar types: signed 64-bit `integer`, finite binary64 `real`, `boolean`,
  and `string`. Aliases resolve to the underlying scalar. Integer-to-real
  conversion is implicit for value assignments and arguments, not `var`
  arguments. Constant expressions are checked and folded, including overflow
  and division-by-zero detection. Real constants use host IEEE binary64
  rounding. Strings retain byte contents and support doubled apostrophes.
- Statements: compound, assignment, call, `if`/`else`, `while`, `repeat`/
  `until`, integer `for` (`to`/`downto`), and semicolon-separated empty statements.
  Function results are assigned through the function name. Builtin `read`,
  `readln`, `write`, and `writeln` provide scalar argument contracts only;
  their implementations are outside the frontend.
- Expressions: literals, names, function calls, grouping, unary plus/minus
  and `not`, `*`, `/`, `div`, `mod`, `and`, `+`, `-`, `or`, `xor`, and one
  scalar comparison per expression. The usual product/sum/comparison
  precedence applies. Real literals use decimal fractional digits and/or
  exponents. Comments (`{...}`, `(*...*)`, `//...`) and whitespace are trivia;
  block comments are not nested.
- Unsupported syntax fails closed; arrays, records, sets, pointers, subranges,
  file types, program file parameters, labels/goto, forward declarations,
  units, objects/classes, `case`, `with`, typed constants and compiler
  directives are outside this subset. Identifiers are ASCII. No definite
  assignment/result analysis or interprocedural effect/loop-variable proof
  is claimed. Explicit writes and `var` argument passing of an active
  `for` control variable are rejected; an indirect write via a called routine
  is not yet analyzed.
- Limits: 4 MiB input, 100000 concrete tokens, nesting depth 192, 128-byte
  identifiers, 256-byte numeric literals, bounded name and visibility facts.
  Limit failures produce diagnostics instead of inventing a verified model.

## Frontend products

The AST uses `pascal.*` kinds with source-byte spans and distinct child
ownership. The lossless `pascal.cst` tree consists of concrete tokens (including
comments and whitespace) whose concatenated text exactly reconstructs the
source. The semantic provider publishes scalar type facts, resolved declaration
IDs and visible-name facts. The adapter emits a frontend graph whose instructions
retain AST origin IDs and type annotations, with `operand` and `binding` edges.
This graph is a semantic projection, not executable IR and not a native backend.

Structured Pascal diagnostics use Shiba30's shared diagnostic and repair APIs.
Missing semicolons, right parentheses and terminal periods may have insertion
fix-its. A unique nearby visible identifier may give a guarded spelling fix-it.
The profile-specific validator replays the original diagnostic and recompiles the
candidate in a fresh stock Pascal context. A successful validation demonstrates
frontend acceptance, not preservation of program intent or execution correctness;
custom caller extensions are not validated by this stock replay.

`statistics.pas` is a representative example. `tests/frontend_pascal.cpp`
exercises the actual parser and semantic pipeline, the lossless CST, declaration
resolution and type facts, the adapted graph, context isolation, syntax and
semantic errors, validated repairs and translation-state reset. The test links
against the actual `shiba30` library, not a mocked C ABI.
