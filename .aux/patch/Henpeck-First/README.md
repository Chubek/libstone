# Henpeck + ChickenML 0.1: seven ordered Git patches

Base: Chubek/libstone master `db1a1b375bd1212158607075761d84060309a602`
(Implemented: new kernels for Millstone).

Result: 97 changed files; 7,936 insertions, 43 deletions.
Tree: `a830fe9b0ba3a683e767ef240f1b3f47f456dca1`.

## Apply

Unzip this archive into a directory outside the Libstone checkout, then:

```sh
cd /path/to/libstone
git status --short  # commit/stash unrelated changes first
git switch -c henpeck-development
git am /path/to/unzipped/000[1-7]-*.patch
```

All seven patches are ordered and have been replayed against the exact base
above. If your branch has advanced, rebase or review conflicts rather than
blindly applying them. No remote branch was modified.

## Patches

| # | Scope |
|---|---|
| 1 | Checked sessions, immutable theorem evidence and tactic registry |
| 2 | Typed HOL/IHOL frontend, theory workspace, script elaboration, CLI and standard theories |
| 3 | Constructive DTT frontend, mutual/indexed inductive signatures, eliminators and checked witness/executable Nat computation |
| 4 | Focused proofs, ground resolution/equality, RUP-producing DPLL, affine-SMT portfolio, Hoare VCs, IMALL, resource/finite temporal logics |
| 5 | DSLGen, CCLog, QuoinTeX, generator SDK, typed language source, bounded synthesis and artifact tests |
| 6 | C11 embedding/plugin ABI and C++ registry, actual CCAMR/Xtl bindings, CLI extension registration |
| 7 | ChickenML using genuine Shiba30 Standard ML AST, typed interpreter/host/replay/filter, root build, installed SDK, tests and docs |

## Build and run

```sh
cmake -S cornerstone/Henpeck -B build/henpeck
cmake --build build/henpeck --parallel 2
ctest --test-dir build/henpeck --output-on-failure
build/henpeck/henpeck --help
```

Install Tree-sitter >=0.25 development files or compile Shiba30's existing
`languages/standardml/parser.sh` parser executable, and pass
`-DCHICKENML_SML_PARSER=/absolute/path/to/parser` for the real ChickenML tests.
Enable Xtl with `-DHENPECK_EXTENSIONS_XTL=ON`.
Test rendering through an installed Quoinstone SDK with
`-DHENPECK_QUOINTEX_TEST=ON -DCMAKE_PREFIX_PATH=/path/to/quoinstone-sdk`.
Read `cornerstone/Henpeck/README.md` for examples and the coverage boundaries.

The patch series implements a working, extensible proof assistant and
language-tool generation system with explicit bounded profiles. It is not
a claim of full Lean/Isabelle/Rocq parity, full Standard ML, complete SMT/FOL,
or certified correctness of arbitrary generated target programs. Only replay
may admit a theorem; syntax and generated presentation do not convey proof
authority. See VERIFICATION.md for exactly what was tested.
