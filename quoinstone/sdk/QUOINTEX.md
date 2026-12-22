# QuoinTeX format SDK (0.3)

The C++20 public API is `<quoinstone/tex.hpp>`. Link
`Quoinstone::TeX` or `libquoinstone.a` plus `libquoinpsmath.a` and the
platform dynamic loading library. No QuoinLaTeX library is needed for
plain processing.

A format is an engine configuration. QuoinLaTeX is itself an example:
`<quoinstone/latex.hpp>` exposes `latex::install(engine)` and
`latex::make_engine()`. Link `Quoinstone::LaTeX` or
`libquoinlatex.a` before the engine archives when using it.

```cpp
#include <quoinstone/tex.hpp>
#include <iostream>

int main() {
    auto engine = quoinstone::tex::make_engine();
    engine.define_node("heading", "h1", 1);
    engine.define_node("b", "strong", 1);
    engine.register_environment("quotation", "blockquote");

    quoinstone::tex::Options options;
    options.format = quoinstone::tex::Format::html;
    auto output = engine.compile(R"(\heading{My format}
\begin{quotation}A \b{custom} document with $x^2$.\end{quotation})", options);
    if (!output) { std::cerr << output.error << '\n'; return 1; }
    std::cout << output.bytes;
}
```

- `define_node`: bind command name and arity to an existing semantic node.
- `define`, `define_extension`: LibMeta structural macro and AST extensions.
- `register_environment`: bind a paired environment to a semantic container.
- `register_class`, `set_default_class`, `enable_format_declarations`:
  define geometry through MetaClass and opt into document class/package syntax.
- `register_package`: register document-local package configurations.
- `ppx()`, `rewriter()`, `contract()`: programmable syntax and AST pipeline.
- `parse`, `compile`, `layout`, `render`: document processing interfaces.
- `<quoinstone/math.hpp>`: convert document formula nodes into QuoinPS
  semantic math trees, and enumerate them in source/document order.
- `<postscript/math.hpp>`: independent math box and MathML/PS record SDK.

The original C ABI under `sdk/quointex_sdk.h` belongs to the historical
DomTeX implementation, which remains an opt-in build. It is not the ABI
of the new C++ engine.
