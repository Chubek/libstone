# Initial implementation verification

Base Libstone master: `d3a1138cd17f5a642fe66e7fef18db296baf6c0a`.
GCC 14.2.0, CMake 3.31.6, Linux x86-64.

- POSIX Makefile entry points (GNU Make): build and both SDK/CLI test suites passed.
- Standalone CMake Release: 2/2 CTests passed.
- Root CMake opt-in with unrelated component builds disabled: 2/2 CTests passed.
- Relocated installed `Capsule::Capsule` package: independent C++ consumer
  linked and performed a real capture/replay; installed CLI version query passed.
- AddressSanitizer + UndefinedBehaviorSanitizer: both SDK/CLI suites passed
  with leak detection disabled because LeakSanitizer cannot operate in the
  sandbox's ptrace environment. (Sanitizer run preceded the final additional
  two-stage regression and inspector-only named diff refinement.)
- Test coverage includes SHA-256 known answers, source binding, canonical codec,
  binary blobs, content corruption and bundle tampering, strict registry identity,
  concurrent immutable publication, parent recipe/epoch invalidation, guard
  fallback, step budget and capability denials (including swallowed failures),
  forged evidence rejected on replay, wrong candidate counterexample, sampled
  versus exhaustive bounded evidence, full u8 oracle checks, proof acceptance,
  exact versus semantic replay, profile changes, and stale revision rejection.
- Seven repetitions each of four benchmark scenarios (28 total), perturbing
  process locale, timezone and thread environment settings. Each scenario
  produced exactly one capsule ID. Affine retain/fold outputs were 31/19 bytes;
  the nonlinear fold was refused under proof-only policy. Full capture timings
  include process launch, executable hashing and filesystem CAS overhead;
  `bench-results.json` records measured distribution and sizes for this environment.

This is not a full monorepo build, production external compiler sandbox,
security audit, cross-architecture binary reproducibility claim or language-wide
formal correctness proof. It establishes the documented reference profile and
transport/SDK contracts against actual compiled code.
