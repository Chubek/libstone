# SynthML: an alternative LLSynth syntax

SynthML is a brace-oriented concrete syntax for the same specifications that
`.llsynth` describes.  The compiler is a translator: it parses `.synthml`
into an ASDL AST and emits ordinary `.llsynth` text, which the existing
LLSynth driver compiles exactly as before.

The translator lives in `cornerstone/LLSynth/altsyn/`.  It uses Aurocks for
the scannerless grammar and ASDL for the typed syntax tree.

## Build

```sh
cmake -S cornerstone/LLSynth/altsyn -B build/llsynth-alt \
  -DSYNTHML_AUROCKS=/path/to/aurocks \
  -DSYNTHML_ASDLC=/path/to/asdlc
cmake --build build/llsynth-alt --parallel
```

If SynthML is configured inside a tree that already defines an `aurocks`
target (or `aurocks_compiler`) and an `ASDL::asdlc` (or `asdlc`) target, the
cache variables may be omitted.  Otherwise CMake also searches for `aurocks`
and `asdlc` in `build/aurocks`, `build/asdl`, and on `PATH`.

Typical prerequisite builds:

```sh
cmake -S cornerstone/Aurocks -B build/aurocks -DLIBSTONE_BUILD_TOOLS=ON
cmake --build build/aurocks --parallel
cmake -S cornerstone/ASDL -B build/asdl
cmake --build build/asdl --parallel
```

The `synthml` executable supports:

```text
synthml [--emit-llsynth FILE|-] INPUT
synthml --check INPUT
synthml --version
synthml --help
```

Unknown options exit 2.  Parse and emit errors exit 1 and are printed as
`file:line:column: message`.  `-` reads standard input.

## Using SynthML with LLSynth

```sh
# One step: translate and compile.  The wrapper forwards every LLSynth option.
cornerstone/LLSynth/scripts/synthml.pl --mode=interpret -T python3 \
  -o tiny.py tiny.synthml
printf '42\n' | python3 tiny.py

# The driver option is equivalent.
cornerstone/LLSynth/scripts/llsynth.pl --altsyn --mode=interpret \
  -T python3 -o tiny.py tiny.synthml

# Only translate.
cornerstone/LLSynth/scripts/synthml.pl --translate tiny.synthml -o tiny.llsynth
```

`--altsyn` translates the input to a temporary `.llsynth` file in the input's
directory (or a system temporary directory when reading stdin), then runs the
normal parser/compiler.  The temporary file is
removed after parsing.  Keeping it beside the input means relative `.include`
and `.import` paths behave as they do for a hand-written `.llsynth` file.

The driver locates the translator in this order:

1. `$SYNTHML`.
2. `build/llsynth-alt/synthml`, `build/altsyn/synthml`,
   `build/synthml/synthml`, `build/asdl-synthml/synthml` relative to the
   repository.
3. `build/*/synthml` and `build/*/altsyn/synthml`.
4. `synthml` on `PATH`.

Manifests and dependency files name the original `.synthml` source rather
than the temporary `.llsynth` file.  With `--diagnostics=json` or `sarif`,
LLSynth's own diagnostics retain their existing column-1 behavior.

## Syntax

A file is a sequence of declarations.  Top-level declarations may be wrapped
in a language, library, or module block:

```text
language "Tiny" {
  version "0.1";
  summary "Tiny integer language";
  start Start;

  skip /[ \t\n]+/;
  token NUMBER: Int = /[0-9]+/;
  literal PLUS = "+";

  import "std.Functional" as F;
  import qualified "Words" as W;

  option parser = "lalr1";
  precedence left PLUS;

  state @counter: Int = 0;
  symtbl #env: String -> Int;
  exception !Bad(value: Int) "bad {value}";

  type %IntList = Vec<Int>;
  product %Point { X: Int; Y: Int }
  sum %Expr { Atom: String; List: Vec<%Expr> }

  function square(x: Int) -> Int { return x * x; }
  macro twice(x) { return x + x; }

  rule Start {
    syntax: value:NUMBER EOF;
    semantics { return $value; }
    lower { return 0; }
  }

  init { @counter = 0; }
  ir Stack { op PUSH(x: Int): (Int) -> (Int); }
  raw { .alias %A__Thing %Box }
}
```

The equivalent library/module headers are:

```text
library "Numbers" { ... }
module Utilities { ... }
```

`language "Name";`, `library "Name";`, and `module Name;` without a block are
also accepted, but a block is usually clearer.

### Declarations

| SynthML | Emitted `.llsynth` |
| --- | --- |
| `language "N"` / `language "N" { ... }` | `.language "N"` |
| `version "V"` | `.version "V"` |
| `summary "S"` | `.summary "S"` |
| `start Start` | `.start Start` |
| `import "path" as A` | `.import "path" as A` |
| `import qualified "path" as A` | `.import qualified "path" as A` |
| `option parser = "lalr1"` | `.option parser = "lalr1"` |
| `precedence left PLUS` | `.precedence left PLUS` |
| `skip /re/` | `.skip /re/` |
| `token NAME: Type = /re/` | `.token NAME: Type = /re/` |
| `literal NAME = "text"` | `.literal NAME = "text"` |
| `state @name: Type = init` | `.state @name: Type = init` |
| `symtbl #name: Type` | `.symtbl #name: Type` |
| `exception !Name(params) "msg"` | `.exception !Name(params) "msg"` |
| `type %Name = Type` | `.type %Name = Type` |
| `product %Name { ... }` or `prodtype %Name { ... }` | `.prodtype %Name` ... `.end` |
| `sum %Name { ... }` or `sumtype %Name { ... }` | `.sumtype %Name` ... `.end` |
| `rule Name { ... }` | `.rule Name` ... `.end` |
| `function name(sig) -> T { ... }` | `.function name(sig) -> T` ... `.end` |
| `macro name(params) { ... }` | `.macro name(params)` ... `.end` |
| `template name(params) = expr;` | `.template name(params) = expr` |
| `init { ... }` | `.init` ... `.end` |
| `ir Name { op ...; }` | `.ir Name` ... `.end` |
| `raw { ... }` | verbatim text |

Product and sum member lines use `Name: Type` and may be separated by
semicolons or newlines.  A type may contain spaces, `<...>`, `%Name`, and
arrows.  A declaration that prints raw type text ends at `;` (for `type`,
`token`, `state`, `symtbl`, `option`, `precedence`, and `exception`) or at
the enclosing `}` (for type members).

### Rule facets

A rule may contain these facets, in any order:

* `syntax: grammar text ;` — raw LLSynth grammar text, terminated by `;` on
  the same line.  The emitted form is `'syntax: grammar text`.
* `semantics { ... }`, `lower { ... }`, `analyze { ... }`, `emit { ... }` —
  braced action bodies.  The outer braces are removed and the inner text is
  emitted after `'semantics:`, `'lower:`, etc.  Nested braces, double-quoted
  strings, single-quoted strings, `#` comments, and `//` comments are
  captured without terminating the body.

Action whitespace is normalized around braces and quoted strings.  Strings and
multi-character operators are preserved.

### Imports and libraries

SynthML translates one file at a time.  An imported library must already have
a `.llsynth` file next to the entry file or on `--module-path`:

```sh
cornerstone/LLSynth/scripts/synthml.pl --translate Numbers.synthml -o Numbers.llsynth
cornerstone/LLSynth/scripts/synthml.pl --mode=interpret -T python3 \
  -o double.py Double.synthml
```

Automatic translation of an imported `.synthml` file is not performed;
translate libraries explicitly or keep the imported unit in `.llsynth` form.

### Raw escape hatch

`raw { ... }` writes its contents verbatim.  Use it for declarations that
SynthML does not model, such as `.export`, `.alias`, `.extern`, `.vmgen`,
`.rewrite`, `.backend`, `.analysis`, `.pipeline`, and `.sandstone`:

```text
library "Numbers" {
  raw {
.export Number, @count, !Bad
.alias %N__Number %Box
  }
}
```

Balanced braces inside the raw text are required.  `#` and `//` line comments
are preserved as text, including any braces they contain.

## Comments, strings, and regular expressions

* `# comment` and `// comment` are line comments outside declarations.
* Strings are double-quoted and may contain backslash escapes.
* Token, skip, and literal regexes use `/.../`; a slash inside a regex is
  written `\/`.
* Declarations prefer a trailing `;`.  Semicolons after block declarations
  (`product`, `sum`, `rule`, `ir`, `init`, `raw`, `library`, `module`) are
  optional.

## Limitations

* Scalar declaration bodies are line-oriented.  A `type`, `token` type,
  `state` initializer, `option` value, `syntax` facet, or IR signature must
  fit on one line.
* `syntax:` facets are one line; use LLSynth's `|` alternatives on that line.
* Action bodies are re-emitted with outer braces removed and whitespace around
  nested braces/strings normalized.  Do not rely on column alignment.
* Template bodies written with `{ ... }` are flattened to one line for
  `.template name(params) = ...`.
* `.export`, `.alias`, `.extern`, `.rewrite`, `.backend`, `.analysis`,
  `.pipeline`, `.vmgen`, and similar directives require `raw`.
* A `library`/`module` block must be the first top-level declaration and may
  not be mixed with an entry-file `language` declaration.
* The generated C11 ASDL header contains one unused legacy helper that
  requires `-fpermissive` when included from C++.  The CMake build applies
  that flag only to the emitter on GCC/Clang.

## Tests

With the translator built:

```sh
python3 cornerstone/LLSynth/altsyn/tests/test_synthml.py \
  --synthml build/llsynth-alt/synthml \
  --driver cornerstone/LLSynth/scripts/llsynth.pl
```

Or through CMake:

```sh
ctest --test-dir build/llsynth-alt --output-on-failure
```
