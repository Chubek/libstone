# P8CC

P8CC is the Mortarstone Pascal P8 toolchain namespace.

- [P8Code](P8Code/README.md): portable typed stack IR, codefile codec,
  verifier, Dynamo bridge and reference evaluator.
- [Pascal-P8](PascalP8/README.md): Pascal source dialect, typed compiler,
  high-level constructs mapped to P8Code, source CLI and C/C++ SDK.

Build and test both with make check. A full linker, AOT/native compiler,
legacy dialect translators and complete OS host runtime remain separate work.
