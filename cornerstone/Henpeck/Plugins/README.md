# Henpeck generator plugins (v1)

The generator SDK is C++17 and uses checked Firestone HOL terms and proof
certificates. Include `Plugins/Generators.hpp`. The built-in
`henpeck::plugins::GeneratorRegistry::standard()` registers `DSLGen`,
`CCLog` and `QuoinTeX`. A generator returns an owning map of file names to
bytes, not an instruction to write files or execute tools. The registry
checks the caller's exact laws before invoking a native producer and
includes canonical theory, model and evidence. Reserved certificate paths
cannot be replaced or invented by a plugin. Native callbacks must be
trusted or run in a separate process.

## ProofGen

The [ProofGen SDK](../Extraction/ProofGen/README.md) is available through
`Plugins/ProofGen/Plugin.hpp`. It generates executable computational code from
checked constructive terms, exact equations and synthesis specifications,
with independently replayable IR transformations and extensible target
profiles. It is separate from the presentation/frontend generator registry.

## DSLGen

`CompiledLanguage` accepts a finite many-sorted constructor signature,
a designated root sort, and a typed denotation expression for each
constructor. Recursive syntax is a tree grammar: every sort must have a
finite inhabitant. Each constructor's field denotations and result are
Bool, mathematical Int or Nat. The body may contain literals, field
variables, Boolean connectives, equality, integer comparison,
addition/subtraction/multiplication/negation, and Nat successor, subject
to the existing LibProof sort rules. It is not a general imperative,
higher-order or computationally complete language synthesizer.

These denotations are closed Lambda definitions admitted to an exact HOL
theory. User laws are checked against that exact theory, with explicit
axiom policy and exact judgment comparison. A proved theorem about the
denotations does not prove a parser or generated interpreter correct.
Evidence records that distinction and lists the unresolved correspondence
and resource obligations.

The accepted concrete syntax is fixed: `Constructor(arg1,arg2)` with
case-sensitive ASCII identifier names and optional ASCII space/tab/LF/CR
around tokens. Nullary constructors require `Constructor()`. Scalars
are canonical decimal integers (no plus, leading zero, or negative zero),
natural numbers, or `true`/`false`. A scalar's type depends on the field
declaration. Sort checking happens during parsing, not via a guessed type
after evaluation.

Artifacts:
- ASDL structurally sorted AST schema; numeric and Boolean literal fields
  store canonical lexemes as strings, not native machine ints.
- `semantics.json` contains the exact typed constructor model.
- `run.py` is a standalone bounded Python 3 interpreter using exact
  integers and structural recursion on parsed syntax; it does not call
  Python `eval` or execute input as code.
- `theory.fst`, checked law `*.fsp`, and `evidence.json` preserve
  foundation, replay policy, claims, actual axiom dependencies and open obligations.

Native SDK evaluation via `DSLGen::evaluate` returns the denotation type,
exact integer/Boolean value and canonical source. `DSLGen::canonicalize`
and `python3 run.py --canonical` validate the same sorted syntax and emit
the constructor text with whitespace removed. This mode checks syntax and
literal limits without evaluating constructor bodies, so it can also
normalize an input whose denotation exceeds the arithmetic budget.

`from_definition` extracts a supported constructor body from an exact,
independently replayable checked definition equality. It rejects a theorem
that merely mentions the constructor or that needs extra assumptions.
`synthesize` implements bounded typed enumerative synthesis: give a
constructor skeleton, an ordinary result variable, a postcondition over
that result and fields, typed seeds and allowed operators. Each candidate
is installed into a fresh trial language/theory, the result variable is
substituted with its denotation call, and only an exact replayed
postcondition certificate admits it. Field variables are arbitrary typed
HOL variables. A forged solver certificate cannot admit an implementation.
The search returns Unknown or ResourceLimit when it cannot find/prove a
candidate. This is not a complete synthesis calculus; no optimality or
general extraction from classical existence theorems is claimed. Henpeck's
separate constructive extraction APIs handle checked dependent witnesses.

## CCLog

Produces the same ASDL schema, a real NeoTMG `.nt` grammar with deferred
translation delivering canonical constructor text, and a Tria grammar
plus Shiba30 derived-profile YAML and CCAMR Lua semantic model. The grammar
and semantic provider check fixed sorted constructor syntax. Lua requires a
single postorder program tree and checks node arity, allowed child categories,
literal lexemes, and syntax node/depth limits before publishing Bool/Int/Nat
frontend type facts. A resource-limited semantic pass reports `incomplete`.
Shiba30 does not execute denotations,
generate native code or prove compiler correctness. Numeric execution and
runtime resource checks remain the consumer's responsibility.

```sh
printf '%s\n' 'Plus(12,34)' | perl path/to/NeoTMG/bin/neotmg translate grammar.nt --full
printf '%s\n' 'Plus(12,34)' | shiba-front --manifest profile.yaml --require-checked
```

The latter requires a Shiba30 build with Tria and CCAMR scripts enabled.

CCLog also emits `frontend.llsynth` and `lowering.json`. The LLSynth
frontend imports `std.ArchIRGen` and yields sorted constructor tokens.
ArchML/ArchBE's bridge lowers the range-checked closed scalar subset to
generated typed TAC. The separate typed manifest preserves the original
proof evidence format. See the [integration guide](../../LLSynth/docs/archirgen.md)
for build instructions and limitations.

## QuoinTeX

The exporter verifies every exact proof before rendering and never
executes a tactic or document script. The result contains theorem
judgments, axiom dependencies, inference rules, premise/root references,
and evidence payload summaries. `proof-index.json` records the foundation
and replay policy alongside each law's actual dependencies. Certificate bytes remain independently
replayable; the TeX is a presentation, not a certificate. `proof.tex`
requires the actual QuoinTeX format extension:

```cpp
#include "Plugins/QuoinTeX/Extension.hpp"
auto engine = quoinstone::tex::make_engine();
henpeck::plugins::quointex::install(engine);
quoinstone::tex::Options options;
options.format = quoinstone::tex::Format::html;
auto result = engine.compile(proof_tex_bytes, options);
```

Link against Quoinstone::TeX and its normal dependencies. This registers
typed semantic nodes via the current public C++20 QuoinTeX format API.
`proof-portable.tex` uses normal LaTeX syntax (also accepted by the
QuoinLaTeX profile). Checked FSD1/FHI1 constructive terms use the separate
`constructive_document` overloads; they replay in their own foundation and
do not masquerade as HOL theorems. No full proof-tree mathematical layout,
natural-language proof reconstruction or PDF certification is claimed.

## Tests

| Feature | Status | Test scope |
|---|---|---|
| DSLGen evaluation and syntax-only canonicalization | IMPLEMENTED | SDK limits and generated Python; comparison with NeoTMG translation |
| CCLog sorted syntax and frontend type facts | IMPLEMENTED | Tria captures, CCAMR type facts, malformed tree and limit rejection |
| QuoinTeX proof presentation and replay metadata | IMPLEMENTED | Checked and axiom-dependent fixtures; optional QuoinTeX SDK and independent replay |
| Generated parser/evaluator correspondence and compiler correctness proofs | NOT IMPLEMENTED | Evidence indexes retain the open obligations |

From the repository root, one may compile the standalone generator test:

```sh
c++ -std=c++17 -I firestone -I headstone/SMTLIB2/include \
    cornerstone/Henpeck/Plugins/tests/generators.cpp -o /tmp/generators
/tmp/generators /tmp/generated
python3 cornerstone/Henpeck/Plugins/tests/artifacts.py /tmp/generated .
```

The Python driver checks the ordinary generated interpreter, actual
NeoTMG grammar analysis/translation, ASDL schema, and generated outputs.
Optional executable arguments exercise independent Tria and CCAMR,
actual Shiba30 CLI, QuoinTeX/QuoinLaTeX, and hencheck. The test source
`model_test.cpp` uses the real Tria tree and CCAMR interpreter with the
documented Shiba30 AST projection; it is not itself the Shiba30 CLI.
`quointex_test.cpp` links the actual Quoinstone::TeX SDK and checks
semantic HTML rendering from generated checked and axiom-dependent proofs.
