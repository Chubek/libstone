# Henpeck standard libraries

The source libraries are installed under `share/henpeck/Stdlib` with the
default CMake installation paths. They are also runnable directly from this
directory.

## Loading libraries

- **HOL/IHOL (`.hen`):** Pass library files before your own theory to
  `henpeck check`. Use `--intuitionistic` for an IHOL workspace and load
  only IHOL modules in that workspace. A source `import` names a module
  already loaded in the workspace; it does not search for or open files.
  `check --out NEW-DIRECTORY` exports the checked theory and proof
  snapshots. Use `henpeck replay` to recheck a pair.
- **DTT (`.hdt`):** `henpeck dependent --out NEW-DIRECTORY FILE.hdt`
  checks the module and exports its `.fsd` or `.fhi` artifacts.
  Use `henpeck dtt` to replay an artifact in its own foundation.
- **ChickenML (`.sml`):** For a pure utility library, place the library
  declarations before the caller's declarations in a single input file.
  For a proof producer, select the module with `henpeck check --chicken`.
  The producer generates bounded plans; the native checker replays them
  against the original goal before admitting a proof.

## Checked theories

From the `Stdlib` directory, with `henpeck` on `PATH`:

```sh
henpeck check Logic.hen Arithmetic.hen NatLaws.hen IntegerLaws.hen
henpeck check --intuitionistic ConstructiveLogic.hen
henpeck dependent DependentLaws.hdt
```

`NatLaws.hen` provides zero/successor cases, successor congruence, and
one- and two-step induction. `IntegerLaws.hen` provides addition,
cancellation, and signed-order laws. Both modules stand alone.

`ConstructiveLogic.hen` provides intuitionistic quantifier, distribution,
negation, and witness-introduction laws over `PredicateDomain`.
`DependentLaws.hdt` provides dependent Pi and Sigma reasoning and identity
operations such as symmetry, transitivity, congruence, and transport.

For example, load `IntegerLaws.hen` before this client module:

```
theory Example : HOL {
    import IntegerLaws;
    theorem sum_swap : forall x:Int, forall y:Int, x+y=y+x
    proof { intro x; intro y; exact int_add_commutes with (x,y); }
}
```

## ChickenML

`ChickenCollections.sml` provides option and result combinators, short-circuiting
search and traversal, stable partition and deduplication, and association-list
operations. It supplies declarations; the client supplies the entry point:

```sh
{ cat ChickenCollections.sml; cat <<'EOF'
val main = optionGetOrElse 0 (assocLookup "count" [("count", 3)])
EOF
} > collections_demo.sml
python3 ../ChickenML/chickenml.py --parser "$parser" collections_demo.sml
```

`ChickenLogic.sml` provides bounded constructive proof search, including
introductions, conjunction splitting, disjunction injections, and cases.
Its public functions are documented at the top of the file. The built-in
entry point runs the six examples in `ChickenLogic.hen`:

```sh
henpeck check --intuitionistic --chicken logic ../ChickenML/chickenml.py \
  "$parser" ChickenLogic.sml --out logic_proofs ChickenLogic.hen
henpeck replay --no-classical logic_proofs/case_transport.fst logic_proofs/case_transport.fsp
```

Set `parser` to the path of the built or installed `chickenml-sml-parser`.

In the Henpeck build, the `henpeck.stdlib.*` CTests check the library files
and replay their exported proofs.
