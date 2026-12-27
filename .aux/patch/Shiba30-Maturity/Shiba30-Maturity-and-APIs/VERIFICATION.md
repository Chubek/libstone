# Final verification

Base: 03200ff86af43acbb4ec7f1374e4f49204eab7cb
Final: d1a5f304092575e2f18a05a08d5a22eba504dad1

- Linux x86-64, GCC 14.2, CMake 3.31.6, libyaml 0.2.5.
- Full Shiba30 build, real native Xtl/CCAMR, Tria, Aurocks and NeoTMG:
  61/61 CTests passed. Includes tested foreign frontend stage, native
  scalar calls, DynIDL and real Lua XBind specification checks; real
  typed ASDL model and transformation; stage, handoff and CLI products.
- Expanded GCC differential corpus: 127 cases (9 preprocessor,
  12 syntax, 101 constraints, 5 switch-flow), zero failures, zero
  host skips. Includes the original seven confirmed false acceptances.
- Core-only build with all optional feature switches OFF succeeded,
  3/3 tests passed, including 263 deterministic mutation inputs.
  ShibaCore, Pascal and Scheme profiles listed; C23 absent.
- ASDL targeted native stdlib, typed AST and Mini logistics: 3/3 passed.
  Actual Aurocks + ASDL + Shiba30 TypedExpr CLI: input 1+2 transformed
  to checked Number(3), original CST text unchanged.
- Installed prefix: independent conventional SDK and semantic-model
  consumers built and executed, and the Tourchstone installed consumer
  invoked a real foreign scalar function returning 42.
- Installed LanguageX CLI produced a checked, structurally verified MLVM
  graph with source provenance and effects.
- Project and diagnostic standalone tests also passed ASan/UBSan
  (LeakSanitizer disabled because ptrace is restricted).
- Ten individual format-patch files applied sequentially with git am;
  aggregate combined.diff applied after git apply --check. Replayed
  from exact base blobs/modes, all 104 final changed files matched.
- git diff --check passed; clean final working tree. No remote push.
- Entire libstone monorepo, all ASDL suites, optional Rust execution,
  non-SysV architectures, and Clang libFuzzer CI were not run.

Logs and illustrative products are bundled under verification/.
