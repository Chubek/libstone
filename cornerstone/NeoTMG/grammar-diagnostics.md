# Optional Firestone diagnostics provider

The GrammarDiagnostics plugin turns the NeoTMG grammar compiler's original
source positions and structured linker errors into actual Firestone
LibDiag reports. It does not merely reformat the classic error message.

Build the C++17 bridge (from NeoTMG):

```sh
mkdir -p build
c++ -std=c++17 -I../../firestone bridges/diagnostics.cpp -o build/neo-diagnostics
```

Use the plugin as an ordinary typed artifact pass. The pass reads grammar
bytes from its input artifact, not from its optional argument; that
argument is the display-only source identity.

```sh
printf 'main: foobr; foobar: <x>;\n' |
  bin/neotmg pipe - --plugin plugins/GrammarDiagnostics/GrammarDiagnostics.pl \
    --pass grammar-diagnostics:example.t

printf 'main: foobr; foobar: <x>;\n' |
  bin/neotmg pipe - --plugin plugins/GrammarDiagnostics/GrammarDiagnostics.pl \
    --pass grammar-diagnostics-text:example.t
```

The first command returns LibDiag JSON; the second uses LibDiag's text
renderer. For both, the diagnose pass returns a successful report artifact
even when the grammar has compiler errors. Check report severities before
executing or deploying the grammar. Normal `translate` continues to reject
invalid grammars. The plugin works without modifying or executing grammar
semantic actions.

## Implementation and repair limits

The linked grammar compiler raises a string-compatible `TMG::LinkFailure`
exception carrying the original diagnostic array and rule signatures.
Syntax and directive errors without structured metadata are transported as
point locations. Source bytes and diagnostic metadata travel through a
bounded, hex-field protocol to the bridge. No shell is used.

The C++ bridge instantiates LibDiag's immutable in-memory SourceManager,
SourceSpan, DiagnosticEngine, diagnostic and information objects, and
JSON/text rendering. Original half-open byte offsets become source
locations through LibDiag, not through a duplicate renderer. For an
undefined rule whose span unambiguously contains its misspelled identifier,
the bridge uses LibRepair's actual `repair_typo` search. Candidate rule
names come from the compiler's rule table. Named Firestone IR function
types represent the known arity, enabling LibSema's exact conversion
check to exclude incompatible signatures when call arity is known.

Every proposed fix uses LibDiag's revisioned source edit and is previewed
against the immutable source snapshot. It remains **maybe-incorrect**:
similar spelling and matching arity do not establish the user's intent.
No source file is modified automatically. The provider does not suggest
replacement when the exact token span is ambiguous, nor claim semantic
equivalence or whole-grammar completeness.

This integration is optional. Override the bridge executable with
`NEOTMG_DIAGNOSTICS`. The plugin caps the grammar source at 8 MiB,
diagnostic report size at 1000 entries and typo candidate names at 4096;
LibRepair search also bounds states, edit cost, DP work and result count.
The bridge's raw transfer is capped at 32 MiB. The ordinary NeoTMG process
limits also apply. The test suite checks real JSON and text output, source
spans, incompatible candidate exclusion, expected/replacement edits,
candidate relinking through NeoTMG, typed pipeline contracts and CLI
integration.
