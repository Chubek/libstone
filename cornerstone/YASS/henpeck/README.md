# ChickenML proof strategy for joint SyGuS

Generated `joint_sygus` synthesizers can use Henpeck's ChickenML host to
choose a proof tactic for the first candidate that passes independent SMTLIB2
checking. The supplied `joint_tactic.sml` uses the actual goal snapshot to
choose a bounded conjunction split and an assumption-aware leaf tactic.
Splitting lets the bitvector prover work on individual constraints. If the
host or the tactic fails, YASS tries its native Henpeck proof portfolio.

The host runs an interpreted Standard ML subset over Shiba30's parser output.
It produces a `CHICKENML-PLAN/1` tactic recipe, not a theorem, certified
evaluator, or a candidate-evaluation result. Henpeck runs the recipe on the
exact goal and produces a LibProof certificate. YASS still checks grammar
membership and replays the certificate against the task and frozen theory;
both synthesis and replay retain independent SMTLIB2 checks. Replay never
needs ChickenML or the SML parser.

Opt in with `YASS_CHICKENML_PARSER`, pointing to the **trusted** Shiba30
Standard ML parser executable. A YASS profile cannot select an executable or
an ML program. The runtime and tactic come from the trusted source tree
located relative to `YASS_HOME`; Python 3 is selected by the host from `PATH`.
No new YASS profile declarations or artifact formats are needed.

From `cornerstone/YASS`, with the Tree-sitter development files installed:

```sh
make native
mkdir -p /tmp/opencode/yass-chicken
sml=../Shiba30/languages/standardml
cc -std=c11 -O2 -I"$sml/grammar/src" "$sml/tree.c" \
  "$sml/grammar/src/parser.c" "$sml/grammar/src/scanner.c" \
  -ltree-sitter -o /tmp/opencode/yass-chicken/sml-parser
python3 tests/check_henpeck_adapter.py build/yass-native \
  /tmp/opencode/yass-chicken/sml-parser
```

The optional process has a two-second timeout and 10,000 ML fuel, plus
Henpeck's native plan, output, and proof limits. Either way, joint search
retains the configured frontier product limit and its 512 solver-attempt cap
(plus one assumption-satisfiability check).

Dynamic SyGuS inputs are parsed and type-checked by Henpeck. Their ordered
targets, categories, rules and typed holes must match the frozen HGP1 grammar
structurally; the dynamic grammar is never enumerated. Changing only the
task's constraints or comments does not change the frozen grammar.
