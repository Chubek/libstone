# Scripted package and class examples

These are trusted-code examples for the native QuoinLaTeX document frontend.
From this directory, generate the board and compile the document:

```sh
lua chessvizz.lua position.chess > position.tex
quoinlatex --trusted-scripts -f pdf -o demo.pdf demo.tex
```

`fieldnotes.qlua` defines an A4, 12-point class and explicitly emits the
macro definitions in `fieldnotes.cls`. `labels.qtxl` defines a package from
`labels.sty`; `chessvizz.qlua` does likewise with `chessvizz.sty`. CCAMR is
the embedded Lua-like interpreter; the separate `chessvizz.lua` generator is
ordinary Lua. The native loader also supports `.cls` and `.sty` files in its
TeX macro subset. Trusted `.qlua` and `.qtxl` sidecars take precedence when
enabled and use `tex.input` / `tex::input` here to read those files.

The chess DSL accepts one `square piece` pair per line, comments starting with
`#`, and blank lines. Squares are `a1` through `h8`; uppercase `KQRBNP` are
white and lowercase `kqrbnp` black. Duplicate squares and malformed lines
are errors. The generator emits a vector board using `\qdraw`, with alternating
square colors, coordinate labels, and piece letters on light or dark tiles.
Use PDF or PostScript for the graphical board. For plain-text output, run
`lua chessvizz.lua --text position.chess > position.tex` to generate text rows.
The DSL describes positions only; it does not parse FEN or validate moves.

Only run scripts and generated TeX you trust. No script is enabled by default.
Embedded chunks do not retain interpreter globals across invocations, so the
standalone generator is not automatically invoked by `\usepackage` or TeX
macros. Library and input files must be available under the configured resource
policy; in this example all files are alongside `demo.tex`.

Run `python3 test_examples.py /path/to/quoinlatex` for generator checks and
end-to-end text, PDF, and PostScript checks. Omit the binary argument to run
only the generator checks.
